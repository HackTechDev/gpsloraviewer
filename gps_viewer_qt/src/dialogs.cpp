// dialogs.cpp — voir dialogs.h
#include "dialogs.h"
#include "exif.h"
#include "loracommon.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QTextEdit>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <cmath>

// ══════════════════════════════════════════════════════════════════════
//  Navigation par coordonnées
// ══════════════════════════════════════════════════════════════════════

// La politique d'usage de Nominatim impose un User-Agent identifiant
// l'application et au plus 1 requête/s (pas d'autocomplétion).
static const char *NOMINATIM_URL = "https://nominatim.openstreetmap.org/search";

int zoomFromBbox(const QList<double> &b)
{
    if (b.size() != 4)
        return 16;
    const double span = std::max(b[1] - b[0], b[3] - b[2]);
    if (span <= 0)
        return 17;
    return std::clamp(int(std::lround(std::log2(360.0 / span))), 3, 18);
}

CoordDialog::CoordDialog(QWidget *parent)
    : QDialog(parent), m_nam(new QNetworkAccessManager(this))
{
    setWindowTitle(QStringLiteral("Aller aux coordonnées"));
    setFixedWidth(440);
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(10);

    auto bold = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setStyleSheet("font-weight:bold; color:#444;");
        return l;
    };
    layout->addWidget(bold(QStringLiteral("Rechercher un lieu :")));
    auto *row = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Ex : Mont Sainte-Odile, Colmar…"));
    connect(m_search, &QLineEdit::returnPressed, this, &CoordDialog::doSearch);
    row->addWidget(m_search, 1);
    m_btnSearch = new QPushButton(QStringLiteral("Rechercher"));
    m_btnSearch->setAutoDefault(false);
    connect(m_btnSearch, &QPushButton::clicked, this, &CoordDialog::doSearch);
    row->addWidget(m_btnSearch);
    layout->addLayout(row);

    m_results = new QListWidget;
    m_results->setFixedHeight(110);
    m_results->setVisible(false);
    connect(m_results, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *cur, QListWidgetItem *) { onResultSelected(cur); });
    connect(m_results, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { accept(); });
    layout->addWidget(m_results);

    m_searchStatus = new QLabel;
    m_searchStatus->setStyleSheet("color:#999; font-size:10px;");
    m_searchStatus->setWordWrap(true);
    m_searchStatus->setVisible(false);
    layout->addWidget(m_searchStatus);

    layout->addWidget(bold(QStringLiteral("Coller des coordonnées (lat, lon) :")));
    m_paste = new QLineEdit;
    m_paste->setPlaceholderText(QStringLiteral("Ex : 48.8566, 2.3522"));
    connect(m_paste, &QLineEdit::textChanged, this, &CoordDialog::parsePaste);
    layout->addWidget(m_paste);

    auto *grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    grid->setVerticalSpacing(8);
    grid->addWidget(new QLabel(QStringLiteral("Latitude :")), 0, 0);
    m_lat = new QDoubleSpinBox;
    m_lat->setRange(-90, 90);
    m_lat->setDecimals(6);
    m_lat->setSingleStep(0.001);
    m_lat->setValue(48.8566);
    m_lat->setSuffix(QStringLiteral(" °"));
    grid->addWidget(m_lat, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("Longitude :")), 1, 0);
    m_lon = new QDoubleSpinBox;
    m_lon->setRange(-180, 180);
    m_lon->setDecimals(6);
    m_lon->setSingleStep(0.001);
    m_lon->setValue(2.3522);
    m_lon->setSuffix(QStringLiteral(" °"));
    grid->addWidget(m_lon, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("Zoom :")), 2, 0);
    m_zoom = new QSpinBox;
    m_zoom->setRange(1, 19);
    m_zoom->setValue(16);
    m_zoom->setToolTip(QStringLiteral("1 = monde entier · 10 = ville · 16 = rue · 19 = très détaillé"));
    grid->addWidget(m_zoom, 2, 1);
    layout->addLayout(grid);

    auto *ex = new QLabel(QStringLiteral(
        "Exemples : Paris 48.8566, 2.3522 · Strasbourg 48.5734, 7.7521 · Lyon 45.7640, 4.8357"));
    ex->setStyleSheet("color:#999; font-size:10px;");
    ex->setWordWrap(true);
    layout->addWidget(ex);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    btns->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Aller"));
    connect(btns, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(btns);
}

CoordDialog::~CoordDialog()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
}

double CoordDialog::lat() const { return m_lat->value(); }
double CoordDialog::lon() const { return m_lon->value(); }
int CoordDialog::zoom() const { return m_zoom->value(); }

void CoordDialog::keyPressEvent(QKeyEvent *ev)
{
    // Entrée dans le champ de recherche : lance la recherche sans valider
    if ((ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) && m_search->hasFocus())
        return;
    QDialog::keyPressEvent(ev);
}

void CoordDialog::setSearchStatus(const QString &text)
{
    m_searchStatus->setText(text);
    m_searchStatus->setVisible(true);
    adjustSize();
}

void CoordDialog::doSearch()
{
    const QString query = m_search->text().trimmed();
    if (query.isEmpty() || m_reply)
        return;
    m_btnSearch->setEnabled(false);
    m_results->clear();
    m_results->setVisible(false);
    setSearchStatus(QStringLiteral("Recherche en cours…"));
    QUrl url(QString::fromLatin1(NOMINATIM_URL));
    QUrlQuery q;
    q.addQueryItem("q", query);
    q.addQueryItem("format", "jsonv2");
    q.addQueryItem("limit", "10");
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "GPS-Viewer/1.0");
    req.setRawHeader("Accept-Language", "fr");
    req.setTransferTimeout(10000);
    m_reply = m_nam->get(req);
    connect(m_reply, &QNetworkReply::finished, this, [this]() { onSearchFinished(m_reply); });
}

void CoordDialog::onSearchFinished(QNetworkReply *reply)
{
    reply->deleteLater();
    m_reply = nullptr;
    m_btnSearch->setEnabled(true);
    if (reply->error() != QNetworkReply::NoError) {
        setSearchStatus(QStringLiteral("Échec de la recherche : ") + reply->errorString());
        return;
    }
    const QJsonArray results = QJsonDocument::fromJson(reply->readAll()).array();
    if (results.isEmpty()) {
        setSearchStatus(QStringLiteral("Aucun lieu trouvé."));
        return;
    }
    for (const auto &v : results) {
        const QJsonObject r = v.toObject();
        bool ok1, ok2;
        const double la = r.value("lat").toString().toDouble(&ok1);
        const double lo = r.value("lon").toString().toDouble(&ok2);
        if (!ok1 || !ok2)
            continue;
        QList<double> bbox;
        for (const auto &b : r.value("boundingbox").toArray())
            bbox.append(b.toString().toDouble());
        const QString name = r.value("display_name").toString(
            QStringLiteral("%1, %2").arg(la, 0, 'f', 5).arg(lo, 0, 'f', 5));
        auto *item = new QListWidgetItem(name);
        item->setToolTip(QStringLiteral("%1\n%2, %3").arg(name).arg(la, 0, 'f', 6).arg(lo, 0, 'f', 6));
        item->setData(Qt::UserRole, QVariantList{la, lo, zoomFromBbox(bbox)});
        m_results->addItem(item);
    }
    m_results->setVisible(true);
    setSearchStatus(QStringLiteral("%1 résultat(s) — double-clic pour y aller  "
                                   "•  Données © contributeurs OpenStreetMap").arg(m_results->count()));
    m_results->setCurrentRow(0);
    adjustSize();
}

void CoordDialog::onResultSelected(QListWidgetItem *item)
{
    if (!item)
        return;
    const QVariantList d = item->data(Qt::UserRole).toList();
    m_lat->setValue(d.value(0).toDouble());
    m_lon->setValue(d.value(1).toDouble());
    m_zoom->setValue(d.value(2).toInt());
}

void CoordDialog::parsePaste(const QString &text)
{
    const QStringList parts = text.trimmed().replace(';', ',').split(',');
    if (parts.size() < 2)
        return;
    bool ok1, ok2;
    const double la = parts[0].trimmed().toDouble(&ok1);
    const double lo = parts[1].trimmed().toDouble(&ok2);
    if (ok1 && ok2 && la >= -90 && la <= 90 && lo >= -180 && lo <= 180) {
        m_lat->setValue(la);
        m_lon->setValue(lo);
    }
}

// ══════════════════════════════════════════════════════════════════════
//  Visionneuse photo
// ══════════════════════════════════════════════════════════════════════

PhotoViewDialog::PhotoViewDialog(const QString &imagePath, double lat, double lon,
                                 const QString &titre, const QString &description,
                                 const QString &thumbPath, QWidget *parent)
    : QDialog(parent), m_path(imagePath), m_thumbPath(thumbPath)
{
    setWindowTitle(QFileInfo(imagePath).fileName());
    const QRect screen = QApplication::primaryScreen()->availableGeometry();
    m_maxW = int(screen.width() * 0.9);
    m_maxH = int(screen.height() * 0.85);
    m_orig = QImage(imagePath);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

    m_imgLabel = new QLabel;
    m_imgLabel->setAlignment(Qt::AlignCenter);
    if (!m_orig.isNull()) {
        updateImage();
        const QSize ps = m_imgLabel->pixmap().size();
        if (ps.width() > 1200 || ps.height() > 900) {
            auto *scroll = new QScrollArea;
            scroll->setWidget(m_imgLabel);
            scroll->setWidgetResizable(false);
            scroll->setAlignment(Qt::AlignCenter);
            layout->addWidget(scroll);
        } else {
            layout->addWidget(m_imgLabel);
        }
    } else {
        m_imgLabel->setText(QStringLiteral("Impossible de charger l'image :\n") + imagePath);
        layout->addWidget(m_imgLabel);
    }

    const ExifInfo exif = readExif(imagePath);
    if (!exif.isEmpty()) {
        QStringList parts;
        for (const QString &s : {exif.date, exif.model, exif.focal})
            if (!s.isEmpty()) parts << s;
        auto *l = new QLabel(parts.join(QStringLiteral("  |  ")));
        l->setStyleSheet("color:#888; font-size:10px;");
        layout->addWidget(l);
    }

    auto *info = new QLabel(QStringLiteral(
        "<span style=\"color:#555;\">%1° N &nbsp; %2° E</span>"
        "<br><span style=\"color:#aaa; font-size:10px;\">%3</span>")
                                .arg(lat, 0, 'f', 6).arg(lon, 0, 'f', 6).arg(imagePath.toHtmlEscaped()));
    info->setTextFormat(Qt::RichText);
    info->setWordWrap(true);
    layout->addWidget(info);

    if (!m_orig.isNull()) {
        auto *rot = new QHBoxLayout;
        rot->addWidget(new QLabel(QStringLiteral("Rotation :")));
        auto *ccw = new QPushButton(QStringLiteral("↶"));
        ccw->setFixedWidth(40);
        ccw->setToolTip(QStringLiteral("Rotation 90° vers la gauche"));
        connect(ccw, &QPushButton::clicked, this, [this]() { m_rotation = (m_rotation + 270) % 360; updateImage(); });
        rot->addWidget(ccw);
        auto *cw = new QPushButton(QStringLiteral("↷"));
        cw->setFixedWidth(40);
        cw->setToolTip(QStringLiteral("Rotation 90° vers la droite"));
        connect(cw, &QPushButton::clicked, this, [this]() { m_rotation = (m_rotation + 90) % 360; updateImage(); });
        rot->addWidget(cw);
        rot->addStretch();
        layout->addLayout(rot);
    }

    auto *form = new QFormLayout;
    form->setSpacing(6);
    form->setContentsMargins(0, 4, 0, 4);
    m_titre = new QLineEdit(titre);
    m_titre->setPlaceholderText(QStringLiteral("Titre de la photo…"));
    form->addRow(QStringLiteral("Titre :"), m_titre);
    m_desc = new QTextEdit;
    m_desc->setPlainText(description);
    m_desc->setPlaceholderText(QStringLiteral("Description…"));
    m_desc->setFixedHeight(m_desc->fontMetrics().lineSpacing() * 5 + 14);
    form->addRow(QStringLiteral("Description :"), m_desc);
    layout->addLayout(form);

    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch();
    auto *btnDel = new QPushButton(QStringLiteral("✕  Supprimer"));
    btnDel->setFixedWidth(130);
    btnDel->setStyleSheet(
        "QPushButton { color:white; background:#e74c3c; border-radius:4px; padding:4px 8px; }"
        "QPushButton:hover { background:#c0392b; }");
    connect(btnDel, &QPushButton::clicked, this, &PhotoViewDialog::onDelete);
    btnRow->addWidget(btnDel);
    btnRow->addSpacing(10);
    auto *btnClose = new QPushButton(QStringLiteral("Fermer"));
    btnClose->setFixedWidth(100);
    connect(btnClose, &QPushButton::clicked, this, &PhotoViewDialog::accept);
    btnRow->addWidget(btnClose);
    layout->addLayout(btnRow);
    adjustSize();
}

QString PhotoViewDialog::titre() const { return m_titre->text().trimmed(); }
QString PhotoViewDialog::description() const { return m_desc->toPlainText().trimmed(); }

void PhotoViewDialog::updateImage()
{
    if (m_orig.isNull())
        return;
    const QImage img = m_orig.transformed(QTransform().rotate(m_rotation));
    m_imgLabel->setPixmap(QPixmap::fromImage(img).scaled(m_maxW, m_maxH, Qt::KeepAspectRatio,
                                                         Qt::SmoothTransformation));
    m_imgLabel->adjustSize();
}

void PhotoViewDialog::accept()
{
    if (!m_orig.isNull() && rotationApplied() && !m_deletion) {
        const QImage rotated = m_orig.transformed(QTransform().rotate(m_rotation));
        const QString ext = QFileInfo(m_path).suffix().toLower();
        const bool ok = (ext == "jpg" || ext == "jpeg") ? rotated.save(m_path, "JPEG", 95)
                                                        : rotated.save(m_path);
        bool thumbOk = true;
        if (!m_thumbPath.isEmpty() && QFileInfo::exists(m_thumbPath))
            thumbOk = rotated.scaled(80, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                          .convertToFormat(QImage::Format_RGB32)
                          .save(m_thumbPath, "JPEG", 85);
        if (!ok || !thumbOk)
            QMessageBox::warning(this, QStringLiteral("Erreur rotation"),
                                 QStringLiteral("Impossible de sauvegarder la rotation :\n") + m_path);
    }
    QDialog::accept();
}

void PhotoViewDialog::onDelete()
{
    if (QMessageBox::question(this, QStringLiteral("Supprimer la photo"),
                              QStringLiteral("Supprimer définitivement cette photo et sa miniature\n"
                                             "ainsi que sa référence sur la carte ?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        m_deletion = true;
        accept();
    }
}

// ══════════════════════════════════════════════════════════════════════
//  Propriétés du parcours
// ══════════════════════════════════════════════════════════════════════

ParcoursPropDialog::ParcoursPropDialog(const QString &titre, const QString &description, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Propriétés du parcours"));
    setMinimumWidth(440);
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    m_titre = new QLineEdit(titre);
    m_titre->setPlaceholderText(QStringLiteral("Nom du parcours…"));
    form->addRow(QStringLiteral("Titre :"), m_titre);
    m_desc = new QTextEdit;
    m_desc->setPlainText(description);
    m_desc->setPlaceholderText(QStringLiteral("Description du parcours…"));
    m_desc->setFixedHeight(120);
    form->addRow(QStringLiteral("Description :"), m_desc);
    layout->addLayout(form);
    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    btns->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Enregistrer"));
    connect(btns, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(btns);
}

QString ParcoursPropDialog::titre() const { return m_titre->text().trimmed(); }
QString ParcoursPropDialog::description() const { return m_desc->toPlainText().trimmed(); }

// ══════════════════════════════════════════════════════════════════════
//  Préférences
// ══════════════════════════════════════════════════════════════════════

SettingsDialog::SettingsDialog(const cfg::Settings &s, std::function<void(const cfg::Settings &)> onChanged,
                               QWidget *parent)
    : QDialog(parent), m_s(s), m_onChanged(std::move(onChanged))
{
    setWindowTitle(QStringLiteral("Préférences"));
    setMinimumWidth(360);
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(10);

    auto *grpMap = new QGroupBox(QStringLiteral("Carte"));
    auto *form = new QFormLayout(grpMap);
    form->setSpacing(8);

    auto *lw = new QDoubleSpinBox;
    lw->setRange(0.5, 10.0);
    lw->setSingleStep(0.5);
    lw->setSuffix(QStringLiteral(" px"));
    lw->setValue(s.trackLinewidth);
    connect(lw, &QDoubleSpinBox::valueChanged, this, [this](double v) { m_s.trackLinewidth = v; emitChange(); });
    form->addRow(QStringLiteral("Épaisseur de la trace :"), lw);

    auto *alpha = new QSlider(Qt::Horizontal);
    alpha->setRange(0, 100);
    alpha->setValue(int(std::lround(s.mapAlpha * 100)));
    m_lblAlpha = new QLabel(QStringLiteral("%1 %").arg(alpha->value()));
    m_lblAlpha->setFixedWidth(38);
    connect(alpha, &QSlider::valueChanged, this, [this](int v) {
        m_lblAlpha->setText(QStringLiteral("%1 %").arg(v));
        m_s.mapAlpha = v / 100.0;
        emitChange();
    });
    auto *rowAlpha = new QHBoxLayout;
    rowAlpha->addWidget(alpha, 1);
    rowAlpha->addWidget(m_lblAlpha);
    form->addRow(QStringLiteral("Opacité fond de carte :"), rowAlpha);

    auto *pz = new QDoubleSpinBox;
    pz->setRange(0.2, 3.0);
    pz->setSingleStep(0.1);
    pz->setValue(s.photoZoom);
    connect(pz, &QDoubleSpinBox::valueChanged, this, [this](double v) { m_s.photoZoom = v; emitChange(); });
    form->addRow(QStringLiteral("Taille icônes photo :"), pz);

    auto *pc = new QSpinBox;
    pc->setRange(4, 64);
    pc->setSuffix(QStringLiteral(" px"));
    pc->setValue(s.photoCross);
    connect(pc, &QSpinBox::valueChanged, this, [this](int v) { m_s.photoCross = v; emitChange(); });
    form->addRow(QStringLiteral("Taille croix photo :"), pc);

    auto *cd = new QSpinBox;
    cd->setRange(4, 40);
    cd->setSuffix(QStringLiteral(" px"));
    cd->setValue(s.cursorDot);
    connect(cd, &QSpinBox::valueChanged, this, [this](int v) { m_s.cursorDot = v; emitChange(); });
    form->addRow(QStringLiteral("Taille curseur rouge :"), cd);

    auto *ap = new QSpinBox;
    ap->setRange(0, 400);
    ap->setSuffix(QStringLiteral(" px"));
    ap->setToolTip(QStringLiteral("0 = pan dès que le curseur sort de la vue"));
    ap->setValue(s.autopanMargin);
    connect(ap, &QSpinBox::valueChanged, this, [this](int v) { m_s.autopanMargin = v; emitChange(); });
    form->addRow(QStringLiteral("Marge auto-pan :"), ap);
    layout->addWidget(grpMap);

    auto *grpLora = new QGroupBox(QStringLiteral("LoRa Live"));
    auto *formLora = new QFormLayout(grpLora);
    formLora->setSpacing(8);
    auto *lp = new QSpinBox;
    lp->setRange(1, 3600);
    lp->setSuffix(QStringLiteral(" s"));
    lp->setToolTip(QStringLiteral(
        "Intervalle entre deux trames envoyées par l'émetteur terrain\n"
        "(LORA_INTERVAL_MS d'emetteur_gps_lora.ino, 10 s par défaut).\n"
        "Fenêtre « Données GPS reçues » : l'âge de la dernière trame\n"
        "passe à l'orange au-delà de 1,5 × cette période, au rouge au-delà de 3 ×."));
    lp->setValue(s.loraPeriodS);
    connect(lp, &QSpinBox::valueChanged, this, [this](int v) { m_s.loraPeriodS = v; emitChange(); });
    formLora->addRow(QStringLiteral("Période de réception :"), lp);
    layout->addWidget(grpLora);

    auto *grpGen = new QGroupBox(QStringLiteral("Général"));
    auto *formGen = new QFormLayout(grpGen);
    auto *chk = new QCheckBox(QStringLiteral("Mémoriser la mise en page"));
    chk->setChecked(s.rememberLayout);
    connect(chk, &QCheckBox::toggled, this, [this](bool v) { m_s.rememberLayout = v; emitChange(); });
    formGen->addRow(chk);
    layout->addWidget(grpGen);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(btns);
}

void SettingsDialog::emitChange()
{
    if (m_onChanged)
        m_onChanged(m_s);
}

// ══════════════════════════════════════════════════════════════════════
//  Note
// ══════════════════════════════════════════════════════════════════════

NoteDialog::NoteDialog(QWidget *parent, const QString &titre, const QString &description, bool editMode)
    : QDialog(parent)
{
    setWindowTitle(editMode ? QStringLiteral("Modifier la note") : QStringLiteral("Nouvelle note"));
    setMinimumWidth(380);
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(10);
    auto *form = new QFormLayout;
    form->setSpacing(8);
    m_titre = new QLineEdit(titre);
    m_titre->setPlaceholderText(QStringLiteral("Titre de la note…"));
    form->addRow(QStringLiteral("Titre :"), m_titre);
    m_desc = new QTextEdit;
    m_desc->setPlainText(description);
    m_desc->setPlaceholderText(QStringLiteral("Description (optionnelle)…"));
    m_desc->setFixedHeight(110);
    form->addRow(QStringLiteral("Description :"), m_desc);
    layout->addLayout(form);

    auto *row = new QHBoxLayout;
    if (editMode) {
        auto *del = new QPushButton(QStringLiteral("✕  Supprimer"));
        del->setStyleSheet("color:#c0392b;");
        connect(del, &QPushButton::clicked, this, [this]() { m_deleted = true; accept(); });
        row->addWidget(del);
    }
    row->addStretch();
    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    btns->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Enregistrer"));
    connect(btns, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    row->addWidget(btns);
    layout->addLayout(row);
}

QString NoteDialog::titre() const { return m_titre->text().trimmed(); }
QString NoteDialog::description() const { return m_desc->toPlainText().trimmed(); }

// ══════════════════════════════════════════════════════════════════════
//  Connexion LoRa
// ══════════════════════════════════════════════════════════════════════

LoraConnectDialog::LoraConnectDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Réception GPS LoRa — Connexion"));
    setMinimumWidth(420);
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(12);

    auto *info = new QLabel(QStringLiteral(
        "Connectez l'Arduino récepteur LoRa, sélectionnez le port série\n"
        "et cliquez sur Connecter. La trace GPS s'affichera en temps réel."));
    info->setWordWrap(true);
    info->setStyleSheet("color:#555; font-size:11px; padding:4px 0;");
    layout->addWidget(info);

    auto *form = new QFormLayout;
    form->setSpacing(10);
    const QStringList candidates = lora::detectSerialPorts();
    m_port = new QComboBox;
    m_port->setEditable(true);
    m_port->addItems(candidates);
    if (candidates.isEmpty())
        m_port->lineEdit()->setPlaceholderText(
            QStringLiteral("Aucun port détecté — saisir manuellement (ex: /dev/ttyUSB0)"));
    m_port->setToolTip(QStringLiteral("Port série de l'Arduino récepteur LoRa.\n"
                                      "Détection automatique de /dev/ttyUSB* et /dev/ttyACM*."));
    form->addRow(QStringLiteral("Port série :"), m_port);

    m_baud = new QComboBox;
    m_baud->addItems({"9600", "19200", "38400", "57600", "115200"});
    m_baud->setCurrentText("115200");
    m_baud->setToolTip(QStringLiteral("Vitesse du port série (doit correspondre au firmware Arduino)."));
    form->addRow(QStringLiteral("Vitesse (baud) :"), m_baud);
    layout->addLayout(form);

    if (candidates.size() > 1) {
        auto *warn = new QLabel(QStringLiteral("⚠  %1 ports détectés — vérifiez le bon port.").arg(candidates.size()));
        warn->setStyleSheet("color:#c07d10; font-size:10px;");
        layout->addWidget(warn);
    }

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Connecter"));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!candidates.isEmpty());
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);
    // Active Connecter dès qu'un port est saisi manuellement
    if (candidates.isEmpty())
        connect(m_port, &QComboBox::editTextChanged, this, [this](const QString &t) {
            m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!t.trimmed().isEmpty());
        });
}

QString LoraConnectDialog::port() const { return m_port->currentText().trimmed(); }

int LoraConnectDialog::baud() const
{
    bool ok;
    const int b = m_baud->currentText().toInt(&ok);
    return ok ? b : lora::BAUD_RATE_DEFAULT;
}
