// statspanel.cpp — voir statspanel.h
#include "statspanel.h"
#include "gpsdata.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QVBoxLayout>

static const char *FIELDS[] = {"Fichier", "Points GPS", "Distance", "Durée",
                               "Altitude min", "Altitude max", "Alt. moyenne",
                               "D+ montée", "D− descente", "Vitesse max", "Vitesse moy."};

StatsPanel::StatsPanel(QWidget *parent) : QFrame(parent)
{
    setObjectName("StatsPanel");
    setFrameShape(QFrame::StyledPanel);
    setFixedWidth(210);
    setStyleSheet("#StatsPanel { background:#fafafa; border-left:1px solid #ddd; }");

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 14, 12, 10);
    root->setSpacing(0);

    auto title = [](const QString &t) {
        auto *l = new QLabel(t);
        QFont f("Arial", 8, QFont::Bold);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
        l->setFont(f);
        l->setStyleSheet("color:#777;");
        return l;
    };
    root->addWidget(title(QStringLiteral("STATISTIQUES")));
    root->addSpacing(6);

    for (const char *k : FIELDS) {
        const QString key = QString::fromUtf8(k);
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 2, 0, 2);
        auto *lk = new QLabel(key);
        lk->setFont(QFont("Arial", 9));
        lk->setStyleSheet("color:#999;");
        lk->setFixedWidth(90);
        lk->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto *lv = new QLabel(QStringLiteral("—"));
        lv->setFont(QFont("Arial", 9, QFont::Bold));
        lv->setStyleSheet("color:#222;");
        lv->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        lv->setWordWrap(true);
        row->addWidget(lk);
        row->addSpacing(6);
        row->addWidget(lv, 1);
        root->addLayout(row);
        m_vals.insert(key, lv);
    }

    root->addSpacing(10);
    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("background:#e0e0e0; max-height:1px;");
    root->addWidget(sep);
    root->addSpacing(8);

    root->addWidget(title(QStringLiteral("CURSEUR")));
    root->addSpacing(6);

    m_hover = new QLabel(QStringLiteral("—\n\n\n\n\n"));
    QFont mono("Courier", 9);
    mono.setStyleHint(QFont::Monospace);
    m_hover->setFont(mono);
    m_hover->setStyleSheet("color:#333;");
    m_hover->setWordWrap(true);
    m_hover->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    root->addWidget(m_hover);
    root->addStretch();

    auto *credits = new QLabel(QStringLiteral("© OpenStreetMap contributors"));
    credits->setFont(QFont("Arial", 7));
    credits->setStyleSheet("color:#bbb;");
    credits->setAlignment(Qt::AlignCenter);
    root->addWidget(credits);
}

void StatsPanel::clear()
{
    for (QLabel *l : std::as_const(m_vals))
        l->setText(QStringLiteral("—"));
    m_hover->setText(QStringLiteral("—"));
}

void StatsPanel::set(const QString &key, const QString &val)
{
    if (QLabel *l = m_vals.value(key))
        l->setText(val);
}

void StatsPanel::refresh(const GpsData &g)
{
    QString dur = QStringLiteral("—");
    if (g.durationS) {
        const int d = int(*g.durationS);
        const int h = d / 3600, mn = (d % 3600) / 60, s = d % 60;
        dur = h ? QStringLiteral("%1h %2min %3s").arg(h).arg(mn, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'))
                : QStringLiteral("%1min %2s").arg(mn).arg(s, 2, 10, QChar('0'));
    }
    auto m1 = [](const std::optional<double> &v) {
        return v ? QString::number(*v, 'f', 1) + " m" : QStringLiteral("—");
    };
    set("Fichier", g.filename);
    set("Points GPS", QLocale(QLocale::English).toString(g.count()));
    set("Distance", QString::number(g.totalDist, 'f', 1) + " m");
    set("Durée", dur);
    set("Altitude min", m1(g.altMin));
    set("Altitude max", m1(g.altMax));
    set("Alt. moyenne", m1(g.altAvg));
    set("D+ montée", g.elevGain ? "+" + QString::number(*g.elevGain, 'f', 0) + " m" : QStringLiteral("—"));
    set(QStringLiteral("D− descente"),
        g.elevLoss ? QStringLiteral("−") + QString::number(*g.elevLoss, 'f', 0) + " m" : QStringLiteral("—"));
    set("Vitesse max", QString::number(g.spdMax, 'f', 1) + " km/h");
    set("Vitesse moy.", QString::number(g.spdAvg, 'f', 1) + " km/h");
    m_hover->setText(QStringLiteral("—"));
}

void StatsPanel::updateCursor(const GpsData &g, int index)
{
    if (index < 0 || index >= g.count()) {
        m_hover->setText(QStringLiteral("—"));
        return;
    }
    const GpsPoint &p = g.points[index];
    const auto &spd = g.speeds[index];
    QStringList lines{
        QStringLiteral("Heure : ") + p.time,
        QStringLiteral("Lat   : %1°").arg(p.lat, 0, 'f', 5),
        QStringLiteral("Lon   : %1°").arg(p.lon, 0, 'f', 5),
        QStringLiteral("Alt   : ") + (p.alt ? QString::number(*p.alt, 'f', 1) + " m" : QStringLiteral("—")),
        QStringLiteral("Vit   : ") + (spd ? QString::number(*spd, 'f', 1) + " km/h" : QStringLiteral("—")),
        QStringLiteral("Dist  : %1 m").arg(g.distances[index], 0, 'f', 0),
        QStringLiteral("Sats  : %1").arg(p.sats),
    };
    m_hover->setText(lines.join('\n'));
}
