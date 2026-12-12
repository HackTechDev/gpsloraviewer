// loramonitor.cpp — voir loramonitor.h
#include "loramonitor.h"
#include "loracommon.h"

#include <algorithm>

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

static const char *C_OK = "#27ae60", *C_WARN = "#e67e22", *C_BAD = "#c0392b", *C_IDLE = "#7f8c8d";
static constexpr int MAX_LINES = 200;

static const QList<QPair<QString, QString>> FIELDS{
    {"time", "Heure (UTC)"}, {"date", "Date"}, {"lat", "Latitude"}, {"lon", "Longitude"},
    {"alt", "Altitude"}, {"speed", "Vitesse"}, {"course", "Cap"}, {"sats", "Satellites"},
    {"hdop", "HDOP"}};

static QString plural(int n, const QString &word) { return word + (n > 1 ? "s" : ""); }

LoraMonitorWindow::LoraMonitorWindow(QWidget *parent) : QWidget(parent, Qt::Tool)
{
    setWindowTitle(QStringLiteral("Données GPS reçues"));
    resize(420, 680);
    auto *lay = new QVBoxLayout(this);
    lay->setSpacing(8);

    m_state = new QLabel;
    m_state->setStyleSheet("font-weight:bold; font-size:13px;");
    m_age = new QLabel;
    m_age->setStyleSheet("font-size:11px;");
    m_fix = new QLabel;
    m_fix->setStyleSheet("font-size:12px;");
    m_fix->setWordWrap(true);
    for (QLabel *w : {m_state, m_age, m_fix})
        lay->addWidget(w);

    auto *box = new QGroupBox(QStringLiteral("Dernière position décodée"));
    auto *form = new QFormLayout(box);
    form->setVerticalSpacing(3);
    QFont mono("monospace");
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSizeF(font().pointSizeF() * 0.95);
    for (const auto &[key, label] : FIELDS) {
        auto *v = new QLabel;
        v->setFont(mono);
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(label + " :", v);
        m_vals.insert(key, v);
    }
    lay->addWidget(box);

    auto *boxRx = new QGroupBox(QStringLiteral("Liaison radio"));
    auto *formRx = new QFormLayout(boxRx);
    formRx->setVerticalSpacing(3);
    m_rssiLbl = new QLabel;
    m_counts = new QLabel;
    m_counts->setWordWrap(true);
    formRx->addRow(QStringLiteral("Signal :"), m_rssiLbl);
    formRx->addRow(QStringLiteral("Trames :"), m_counts);
    lay->addWidget(boxRx);

    lay->addWidget(new QLabel(QStringLiteral("Trames brutes reçues :")));
    m_raw = new QPlainTextEdit;
    m_raw->setReadOnly(true);
    m_raw->setFont(mono);
    m_raw->setMaximumBlockCount(MAX_LINES);
    m_raw->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_raw->setMinimumHeight(150);
    m_raw->setStyleSheet("QPlainTextEdit { background:#131d2a; color:#cfe3f5; font-size:10px; }");
    lay->addWidget(m_raw, 1);

    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *btnClear = new QPushButton(QStringLiteral("Vider"));
    btnClear->setToolTip(QStringLiteral("Efface les trames brutes affichées"));
    connect(btnClear, &QPushButton::clicked, m_raw, &QPlainTextEdit::clear);
    auto *btnClose = new QPushButton(QStringLiteral("Fermer"));
    btnClose->setToolTip(QStringLiteral("Ferme la fenêtre (la réception continue)"));
    connect(btnClose, &QPushButton::clicked, this, &QWidget::close);
    row->addWidget(btnClear);
    row->addWidget(btnClose);
    lay->addLayout(row);

    m_ageTimer.setInterval(1000);
    connect(&m_ageTimer, &QTimer::timeout, this, &LoraMonitorWindow::refreshAge);
    reset();
}

void LoraMonitorWindow::reset()
{
    m_hasRx = false;
    m_nLines = m_nNmea = m_nBad = m_nFix = 0;
    for (QLabel *v : std::as_const(m_vals))
        v->setText(QStringLiteral("—"));
    m_raw->clear();
    m_fix->setText(QString());
    m_rssiLbl->setText(QStringLiteral("—"));
    refreshCounts();
    refreshAge();
}

void LoraMonitorWindow::receptionStarted(const QString &port, int baud)
{
    reset();
    m_active = true;
    m_portDesc = QStringLiteral("%1 @ %2 baud").arg(port).arg(baud);
    m_ageTimer.start();
    refreshAge();
}

void LoraMonitorWindow::receptionStopped()
{
    m_active = false;
    m_ageTimer.stop();
    refreshAge();
}

void LoraMonitorWindow::setPeriod(int seconds)
{
    m_periodS = std::max(1, seconds);
    refreshAge();
}

void LoraMonitorWindow::onLine(const QString &line, bool valid)
{
    m_lastRx.start();
    m_hasRx = true;
    ++m_nLines;
    const bool isNmea = line.startsWith('$');
    if (isNmea && !valid) {
        ++m_nBad;
        m_raw->appendPlainText(QStringLiteral("✕ %1   (checksum invalide)").arg(line));
    } else {
        m_raw->appendPlainText(line);
    }
    if (isNmea && valid) {
        ++m_nNmea;
        if (const auto f = nmea::decodeFields(line))
            showFields(*f);
    }
    if (const auto r = lora::parseRssiLine(line)) {
        m_rssiPkt = r->first;
        m_rssi = r->second;
        showRssi();
    }
    refreshCounts();
    refreshAge();
}

void LoraMonitorWindow::showFields(const NmeaFields &f)
{
    if (f.fix) {
        ++m_nFix;
        m_fix->setText(QStringLiteral("<span style=\"color:%1\">●</span> Fix GPS valide").arg(C_OK));
    } else {
        m_fix->setText(QStringLiteral("<span style=\"color:%1\">●</span> Pas de fix GPS — "
                                      "l'émetteur attend les satellites (trames reçues sans position)")
                           .arg(C_WARN));
    }

    if (!f.time.isEmpty()) m_vals["time"]->setText(f.time);
    if (!f.date.isEmpty()) m_vals["date"]->setText(f.date);
    // Sans fix : ne pas laisser une ancienne position passer pour actuelle
    struct Pos { const char *key; std::optional<double> v; QString (*fmt)(double); };
    const Pos pos[] = {
        {"lat", f.lat, [](double v) { return QString::asprintf("%+.6f°", v); }},
        {"lon", f.lon, [](double v) { return QString::asprintf("%+.6f°", v); }},
        {"speed", f.speedKmh, [](double v) { return QString::number(v, 'f', 1) + " km/h"; }},
        {"course", f.course, [](double v) { return QString::number(v, 'f', 0) + "°"; }},
    };
    for (const auto &p : pos) {
        if (!f.fix)
            m_vals[p.key]->setText(QStringLiteral("—"));
        else if (p.v)
            m_vals[p.key]->setText(p.fmt(*p.v));
    }
    // Champs absents de cette trame (ex. altitude dans une RMC) : on garde la dernière valeur
    if (f.alt)  m_vals["alt"]->setText(QString::number(*f.alt, 'f', 1) + " m");
    if (f.sats) m_vals["sats"]->setText(QString::number(*f.sats));
    if (f.hdop) m_vals["hdop"]->setText(QString::number(*f.hdop, 'f', 1));
}

void LoraMonitorWindow::showRssi()
{
    const QString q = lora::rssiQuality(m_rssi);
    const char *color = q == "bon" ? C_OK : q == "moyen" ? C_WARN : C_BAD;
    m_rssiLbl->setText(QStringLiteral("<b style=\"color:%1\">%2 dBm</b> (%3)  •  paquet n° %4")
                           .arg(color).arg(m_rssi).arg(q).arg(m_rssiPkt));
}

void LoraMonitorWindow::refreshCounts()
{
    m_counts->setText(QStringLiteral("%1 NMEA %2  •  %3 avec fix  •  %4 %5 (checksum)  •  %6 %7 au total")
                          .arg(m_nNmea).arg(plural(m_nNmea, "valide"))
                          .arg(m_nFix)
                          .arg(m_nBad).arg(plural(m_nBad, QStringLiteral("rejetée")))
                          .arg(m_nLines).arg(plural(m_nLines, "ligne")));
}

void LoraMonitorWindow::refreshAge()
{
    if (!m_active) {
        m_state->setText(QStringLiteral("<span style=\"color:%1\">●</span> Réception arrêtée").arg(C_IDLE));
        m_age->setText(m_hasRx ? QString()
                               : QStringLiteral("Démarrez la réception avec le bouton « ◎ LoRa Live »."));
        return;
    }
    m_state->setText(QStringLiteral("<span style=\"color:%1\">●</span> Réception active — %2")
                         .arg(C_OK, m_portDesc));
    if (!m_hasRx) {
        m_age->setText(QStringLiteral("<span style=\"color:%1\">En attente de la première trame…</span>")
                           .arg(C_IDLE));
        return;
    }
    const double age = m_lastRx.elapsed() / 1000.0;
    const char *color = age <= m_periodS * 1.5 ? C_OK : age <= m_periodS * 3 ? C_WARN : C_BAD;
    m_age->setText(QStringLiteral("<span style=\"color:%1\">Dernière trame il y a %2 s</span>"
                                  "  (émission toutes les %3 s)")
                       .arg(color).arg(age, 0, 'f', 0).arg(m_periodS));
}
