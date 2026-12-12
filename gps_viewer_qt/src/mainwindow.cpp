// mainwindow.cpp — voir mainwindow.h
#include "mainwindow.h"
#include "chartwidget.h"
#include "colormap.h"
#include "dialogs.h"
#include "loracommon.h"
#include "loramonitor.h"
#include "lorathread.h"
#include "statspanel.h"
#include "view3d.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace {

// Sources de tuiles. data.geopf.fr = portail IGN open data (sans clé API).
// Les URL sont celles de la version Python (même clé de cache disque).
const QString IGN_BASE = QStringLiteral(
    "https://data.geopf.fr/wmts?SERVICE=WMTS&REQUEST=GetTile&VERSION=1.0.0"
    "&TILEMATRIXSET=PM&TILEMATRIX={z}&TILEROW={y}&TILECOL={x}&STYLE=normal");

struct TileSource {
    QString key, url, label, shortName;
    int maxZoom;
    bool userAgent;   // OSM / IGN exigent un User-Agent identifiant l'application
};

const QVector<TileSource> &tileSources()
{
    static const QVector<TileSource> s{
        {"osm", "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
         QStringLiteral("▦  OpenStreetMap"), "OSM", 19, true},
        {"esri", "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}",
         QStringLiteral("⊕  Satellite (Esri)"), "Satellite Esri", 18, false},
        {"ign_ortho", IGN_BASE + "&LAYER=ORTHOIMAGERY.ORTHOPHOTOS&FORMAT=image/jpeg",
         QStringLiteral("⊕  Orthophoto IGN"), "Orthophoto IGN", 19, true},
        {"ign_plan", IGN_BASE + "&LAYER=GEOGRAPHICALGRIDSYSTEMS.PLANIGNV2&FORMAT=image/png",
         QStringLiteral("⬡  Plan IGN"), "Plan IGN", 19, true},
    };
    return s;
}

double cacheSizeMb(qint64 *nFiles = nullptr)
{
    qint64 total = 0, n = 0;
    QDirIterator it(cfg::tileCacheDir(), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
        ++n;
    }
    if (nFiles) *nFiles = n;
    return total / 1048576.0;
}

QString elevInfo(const GpsData &g)
{
    return g.elevGain ? QStringLiteral("D+ %1 m  •  D− %2 m").arg(*g.elevGain, 0, 'f', 0).arg(*g.elevLoss, 0, 'f', 0)
                      : QString();
}

QString fmtCount(int n) { return QLocale(QLocale::English).toString(n); }

double round8(double v) { return std::round(v * 1e8) / 1e8; }

} // namespace

// ══════════════════════════════════════════════════════════════════════
//  Construction
// ══════════════════════════════════════════════════════════════════════

MainWindow::MainWindow(bool restoreSession)
{
    setWindowTitle(QStringLiteral("GPS Viewer"));
    resize(1380, 840);
    m_currentTrackPath = cfg::resolveStartupTrack();
    m_settings = cfg::loadSettings();
    buildUi();
    applySettingsToMap();
    buildMenus();
    // Entrée « Suivre la position LoRa Live » du menu Navigation (créée par
    // buildMenus, après la carte) : synchronisée avec le bouton
    connect(m_actFollowMenu, &QAction::toggled, m_map, &MapWidget::setLiveFollow);
    connect(m_map, &MapWidget::liveFollowChanged, m_actFollowMenu, &QAction::setChecked);
    // Graphiques rafraîchis toutes les 3 s pendant la réception live
    m_loraChartTimer.setInterval(3000);
    connect(&m_loraChartTimer, &QTimer::timeout, this, &MainWindow::updateLoraCharts);
    setAcceptDrops(true);
    if (restoreSession)
        restoreLastSession();
    else
        loadTrackJson();
    if (m_settings.rememberLayout) {
        cfg::Layout l;
        if (cfg::loadLayout(l) && l.width > 0 && l.height > 0)
            resize(l.width, l.height);
    }
}

MainWindow::~MainWindow()
{
    if (m_loraThread) {
        m_loraThread->stop();
        m_loraThread->wait(2000);
    }
}

void MainWindow::buildUi()
{
    buildToolbar();
    m_map = new MapWidget;
    m_chartAlt = new ChartWidget(QStringLiteral("Profil altimétrique"), colors::ALT);
    m_chartSpd = new ChartWidget(QStringLiteral("Vitesse (km/h)"), colors::SPD);
    m_stats = new StatsPanel;

    m_chartsSplit = new QSplitter(Qt::Horizontal);
    m_chartsSplit->addWidget(m_chartAlt);
    m_chartsSplit->addWidget(m_chartSpd);
    m_chartsSplit->setSizes({680, 680});
    m_chartsSplit->setMinimumHeight(160);

    m_vsplit = new QSplitter(Qt::Vertical);
    m_vsplit->addWidget(m_map);
    m_vsplit->addWidget(m_chartsSplit);
    m_vsplit->setHandleWidth(4);
    m_vsplit->setStyleSheet("QSplitter::handle { background: #ddd; }");
    m_loraLogPanel = buildLoraLogPanel();
    m_vsplit->addWidget(m_loraLogPanel);
    m_loraLogPanel->setVisible(false);

    auto *center = new QWidget;
    auto *h = new QHBoxLayout(center);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    h->addWidget(m_vsplit, 1);
    h->addWidget(m_stats);
    setCentralWidget(center);

    statusBar()->setStyleSheet("font-size:11px; color:#555;");
    m_tileProgress = new QProgressBar;
    m_tileProgress->setRange(0, 0);              // indéterminé = pulsation
    m_tileProgress->setFixedSize(140, 14);
    m_tileProgress->setTextVisible(false);
    m_tileProgress->setVisible(false);
    m_tileProgress->setStyleSheet(
        "QProgressBar { border:1px solid #ccc; border-radius:3px; background:#eee; }"
        "QProgressBar::chunk { background:#1a6fbf; border-radius:3px; }");
    statusBar()->addPermanentWidget(m_tileProgress);
    const double mb = cacheSizeMb();
    statusBar()->showMessage(QStringLiteral("Prêt — Ouvrir un fichier GPS pour commencer  •  %1")
                                 .arg(mb >= 0.01 ? QStringLiteral("%1 Mo en cache").arg(mb, 0, 'f', 1)
                                                 : QStringLiteral("cache vide")));

    // Connexions carte → fenêtre
    connect(m_map, &MapWidget::tileLoading, m_tileProgress, &QWidget::setVisible);
    connect(m_map, &MapWidget::measureUpdated, this, [this](const QString &m) { statusBar()->showMessage(m); });
    connect(m_map, &MapWidget::measureModeCancelled, this, [this]() { m_actMeas->setChecked(false); });
    connect(m_actMeas, &QAction::toggled, m_map, &MapWidget::setMeasureMode);
    connect(m_map, &MapWidget::photoRequested, this, &MainWindow::onPhotoRequested);
    connect(m_map, &MapWidget::photoModeChanged, m_actPhoto, &QAction::setChecked);
    connect(m_map, &MapWidget::photoClicked, this, &MainWindow::onPhotoClicked);
    connect(m_map, &MapWidget::photoEyeChanged, this, [this](int) { saveTrackJson(); });
    connect(m_actPhoto, &QAction::toggled, this, &MainWindow::onPhotoModeToggled);
    connect(m_map, &MapWidget::noteRequested, this, &MainWindow::onNoteRequested);
    connect(m_map, &MapWidget::noteModeChanged, m_actNote, &QAction::setChecked);
    connect(m_map, &MapWidget::noteClicked, this, &MainWindow::onNoteClicked);
    connect(m_actNote, &QAction::toggled, this, &MainWindow::onNoteModeToggled);
    connect(m_map, &MapWidget::playbackIndexChanged, this, &MainWindow::onHover);
    connect(m_actFollow, &QAction::toggled, m_map, &MapWidget::setLiveFollow);
    connect(m_map, &MapWidget::liveFollowChanged, m_actFollow, &QAction::setChecked);

    connect(m_chartAlt, &ChartWidget::hovered, this, &MainWindow::onHover);
    connect(m_chartSpd, &ChartWidget::hovered, this, &MainWindow::onHover);
    connect(m_chartAlt, &ChartWidget::clicked, m_map, &MapWidget::centerOnPoint);
    connect(m_chartSpd, &ChartWidget::clicked, m_map, &MapWidget::centerOnPoint);
    connect(m_chartAlt, &ChartWidget::legendClicked, this, &MainWindow::onLegendClicked);
    connect(m_chartSpd, &ChartWidget::legendClicked, this, &MainWindow::onLegendClicked);
    connect(m_map, &MapWidget::trackVisibilityChanged, this, &MainWindow::syncChartLegends);
}

QWidget *MainWindow::buildLoraLogPanel()
{
    auto *panel = new QWidget;
    panel->setObjectName("loraLog");
    panel->setAttribute(Qt::WA_StyledBackground, true);
    panel->setMinimumHeight(90);
    panel->setMaximumHeight(200);
    panel->setStyleSheet("#loraLog { background:#131d2a; border-top:1px solid #2c3e55; }");
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(3);
    auto *header = new QHBoxLayout;
    header->setSpacing(6);
    auto *dot = new QLabel(QStringLiteral("⬤"));
    dot->setStyleSheet("color:#e67e22; font-size:10px;");
    header->addWidget(dot);
    auto *lbl = new QLabel(QStringLiteral("Log LoRa Live"));
    lbl->setStyleSheet("color:#9ab; font-size:11px; font-weight:bold;");
    header->addWidget(lbl);
    m_loraLogCountLbl = new QLabel(QStringLiteral("— aucun point reçu"));
    m_loraLogCountLbl->setStyleSheet("color:#5a7a9a; font-size:10px;");
    header->addWidget(m_loraLogCountLbl);
    header->addStretch();
    auto *btnClear = new QPushButton(QStringLiteral("Vider"));
    btnClear->setFixedSize(52, 20);
    btnClear->setStyleSheet("QPushButton { background:#2c3e55; color:#9ab; border:none;"
                            " border-radius:3px; font-size:10px; }"
                            "QPushButton:hover { background:#3d5a80; }");
    header->addWidget(btnClear);
    layout->addLayout(header);
    m_loraLog = new QPlainTextEdit;
    m_loraLog->setReadOnly(true);
    m_loraLog->setMaximumBlockCount(500);         // 500 dernières lignes
    m_loraLog->setStyleSheet("QPlainTextEdit { background:#0e1520; color:#7fbfff;"
                             " font-family: \"Courier New\", monospace; font-size:11px;"
                             " border:none; selection-background-color:#1a4a80; }");
    connect(btnClear, &QPushButton::clicked, m_loraLog, &QPlainTextEdit::clear);
    layout->addWidget(m_loraLog);
    return panel;
}

void MainWindow::buildToolbar()
{
    m_tb = new QToolBar(this);
    m_tb->setMovable(false);
    m_tb->setIconSize(QSize(18, 18));
    m_tb->setStyleSheet("QToolBar { spacing: 4px; padding: 3px 6px; background: #f0f0f0;"
                        " border-bottom: 1px solid #ccc; }");
    addToolBar(m_tb);

    // Les raccourcis Ctrl+O / Ctrl+R / Ctrl+G sont portés par les actions des
    // menus (deux actions au même raccourci seraient ambiguës pour Qt)
    auto *actOpen = m_tb->addAction(QStringLiteral("☰  Trace GPS"), this, &MainWindow::openDialog);
    actOpen->setToolTip(QStringLiteral("Ajouter une trace GPS NMEA (Ctrl+O)"));
    auto *actHome = m_tb->addAction(QStringLiteral("⌂  Recentrer"), this, [this]() { m_map->resetView(); });
    actHome->setToolTip(QStringLiteral("Revenir à la vue initiale (Ctrl+R)"));
    auto *actGoto = m_tb->addAction(QStringLiteral("◉  Coordonnées"), this, &MainWindow::gotoCoords);
    actGoto->setToolTip(QStringLiteral("Naviguer vers des coordonnées GPS (Ctrl+G)"));

    m_btnTiles = new QToolButton;
    m_btnTiles->setText(QStringLiteral("▦  Fond de carte"));
    m_btnTiles->setToolTip(QStringLiteral("Changer le fond de carte (Ctrl+T)"));
    m_btnTiles->setPopupMode(QToolButton::InstantPopup);
    m_btnTiles->setShortcut(QKeySequence("Ctrl+T"));
    auto *menuTiles = new QMenu(m_btnTiles);
    for (const auto &src : tileSources())
        menuTiles->addAction(src.label, this, [this, key = src.key]() { selectTiles(key); });
    m_btnTiles->setMenu(menuTiles);
    m_tb->addWidget(m_btnTiles);

    m_btnColor = new QToolButton;
    m_btnColor->setText(QStringLiteral("◆  Trace"));
    m_btnColor->setToolTip(QStringLiteral("Coloration de la trace"));
    m_btnColor->setPopupMode(QToolButton::InstantPopup);
    auto *menuColor = new QMenu(m_btnColor);
    menuColor->addAction(QStringLiteral("— Couleur unie"), this, [this]() { selectTrackMode(MapWidget::TrackMode::Flat); });
    menuColor->addAction(QStringLiteral("▲  Altitude"), this, [this]() { selectTrackMode(MapWidget::TrackMode::Altitude); });
    menuColor->addAction(QStringLiteral("⚡  Vitesse"), this, [this]() { selectTrackMode(MapWidget::TrackMode::Speed); });
    m_btnColor->setMenu(menuColor);
    m_tb->addWidget(m_btnColor);

    m_actMeas = m_tb->addAction(QStringLiteral("↔  Mesure"));
    m_actMeas->setCheckable(true);
    m_actMeas->setShortcut(QKeySequence("Ctrl+D"));
    m_actMeas->setToolTip(QStringLiteral("Mesure de distance clic-à-clic (Ctrl+D)  •  Échap pour annuler"));

    m_actPhoto = m_tb->addAction(QStringLiteral("◇  Photo"));
    m_actPhoto->setCheckable(true);
    m_actPhoto->setToolTip(QStringLiteral("Annoter la carte avec une photo (P)  •  Clic pour choisir la position"));

    m_actNote = m_tb->addAction(QStringLiteral("✎  Note"));
    m_actNote->setCheckable(true);
    m_actNote->setToolTip(QStringLiteral("Ajouter une note sur la carte (N)  •  Clic pour choisir la position"));

    auto *actGrid = m_tb->addAction(QStringLiteral("⊞  Grille"));
    actGrid->setCheckable(true);
    actGrid->setShortcut(QKeySequence("Ctrl+L"));
    actGrid->setToolTip(QStringLiteral("Afficher la grille lat/lon (Ctrl+L)"));
    connect(actGrid, &QAction::toggled, this, [this](bool v) { m_map->toggleGrid(v); });

    auto *actOv = m_tb->addAction(QStringLiteral("⬢  Miniature"));
    actOv->setCheckable(true);
    actOv->setShortcut(QKeySequence("Ctrl+M"));
    actOv->setToolTip(QStringLiteral("Afficher la miniature de localisation (Ctrl+M)"));
    connect(actOv, &QAction::toggled, this, [this](bool v) { m_map->toggleOverview(v); });

    auto *actContours = m_tb->addAction(QStringLiteral("▲  Courbes"));
    actContours->setCheckable(true);
    actContours->setToolTip(QStringLiteral("Afficher les courbes de niveau\n"
                                           "Premier affichage : téléchargement des données d'altitude"));
    connect(actContours, &QAction::toggled, this, [this](bool v) { m_map->toggleContours(v); });

    auto *act3d = m_tb->addAction(QStringLiteral("◈  Vue 3D"), this, &MainWindow::open3dView);
    act3d->setShortcut(QKeySequence("Ctrl+3"));
    act3d->setToolTip(QStringLiteral("Afficher la trace en 3D (altitude) (Ctrl+3)"));

    m_tb->addSeparator();
    m_actLora = m_tb->addAction(QStringLiteral("◎  LoRa Live"));
    m_actLora->setCheckable(true);
    m_actLora->setToolTip(QStringLiteral("Démarrer / arrêter la réception GPS en temps réel\n"
                                         "via le récepteur LoRa branché en USB"));
    connect(m_actLora, &QAction::toggled, this, &MainWindow::onLoraToggled);

    m_actFollow = m_tb->addAction(QStringLiteral("➤  Suivre position"));
    m_actFollow->setCheckable(true);
    m_actFollow->setChecked(true);
    m_actFollow->setToolTip(QStringLiteral("La carte suit la position reçue en direct (Ctrl+F)\n"
                                           "(désactivé automatiquement si vous déplacez la carte)"));
    m_actFollow->setVisible(false);

    m_lblLoraStatus = new QLabel;
    m_lblLoraStatus->setStyleSheet("color:#e67e22; padding:0 6px; font-size:11px; font-weight:bold;");
    m_tb->addWidget(m_lblLoraStatus)->setVisible(false);

    auto *selector = new QWidget;
    auto *sel = new QHBoxLayout(selector);
    sel->setContentsMargins(4, 0, 4, 0);
    sel->setSpacing(4);
    auto *lblSel = new QLabel(QStringLiteral("▧ Graphiques :"));
    lblSel->setStyleSheet("color:#555; font-size:12px;");
    m_trackCombo = new QComboBox;
    m_trackCombo->setFixedWidth(180);
    m_trackCombo->setToolTip(QStringLiteral("Choisir la trace affichée dans les graphiques et les statistiques"));
    connect(m_trackCombo, &QComboBox::currentIndexChanged, this, &MainWindow::onChartTrackChanged);
    sel->addWidget(lblSel);
    sel->addWidget(m_trackCombo);
    m_trackSelSep = m_tb->addSeparator();
    m_trackSelAction = m_tb->addWidget(selector);
    m_trackSelSep->setVisible(false);
    m_trackSelAction->setVisible(false);

    m_tb->addSeparator();
    m_lblTb = new QLabel(QStringLiteral("Aucun fichier chargé"));
    m_lblTb->setStyleSheet("color:#555; padding: 0 8px; font-size:12px;");
    m_tb->addWidget(m_lblTb);
}

void MainWindow::buildMenus()
{
    QMenuBar *mb = menuBar();
    QMenu *fm = mb->addMenu(QStringLiteral("Fichier"));
    auto *aNew = fm->addAction(QStringLiteral("Nouveau parcours…"), this, &MainWindow::newParcours);
    aNew->setShortcut(QKeySequence("Ctrl+N"));
    fm->addSeparator();
    fm->addAction(QStringLiteral("Ouvrir un parcours…"), this, &MainWindow::openTrackJson);
    auto *aGps = fm->addAction(QStringLiteral("Ajouter une trace GPS…"), this, &MainWindow::openDialog);
    aGps->setShortcut(QKeySequence("Ctrl+O"));
    fm->addSeparator();
    auto *aProps = fm->addAction(QStringLiteral("Propriétés du parcours…"), this, &MainWindow::editParcoursProps);
    aProps->setShortcut(QKeySequence("Ctrl+I"));
    fm->addSeparator();
    m_recentMenu = fm->addMenu(QStringLiteral("Fichiers récents JSON"));
    refreshRecentMenu();
    fm->addSeparator();
    auto *aSave = fm->addAction(QStringLiteral("Enregistrer"), this, &MainWindow::trackSave);
    aSave->setShortcut(QKeySequence("Ctrl+S"));
    auto *aSaveAs = fm->addAction(QStringLiteral("Enregistrer sous…"), this, &MainWindow::trackSaveAs);
    aSaveAs->setShortcut(QKeySequence("Ctrl+Shift+S"));
    fm->addSeparator();
    auto *aQuit = fm->addAction(QStringLiteral("Quitter"), this, &QWidget::close);
    aQuit->setShortcut(QKeySequence("Ctrl+Q"));

    QMenu *nm = mb->addMenu(QStringLiteral("Navigation"));
    nm->addAction(QStringLiteral("Aller aux coordonnées…"), this, &MainWindow::gotoCoords)
        ->setShortcut(QKeySequence("Ctrl+G"));
    nm->addAction(QStringLiteral("Recentrer la trace"), this, [this]() { m_map->resetView(); })
        ->setShortcut(QKeySequence("Ctrl+R"));
    // Même rôle que le bouton « ➤ Suivre position » de la barre d'outils,
    // accessible même quand celle-ci est tronquée ; grisé hors LoRa Live
    m_actFollowMenu = nm->addAction(QStringLiteral("Suivre la position LoRa Live"));
    m_actFollowMenu->setCheckable(true);
    m_actFollowMenu->setChecked(true);
    m_actFollowMenu->setShortcut(QKeySequence("Ctrl+F"));
    m_actFollowMenu->setToolTip(QStringLiteral("La carte suit la position reçue en direct (pendant LoRa Live)"));
    m_actFollowMenu->setEnabled(false);
    nm->addSeparator();
    m_actFullscreen = nm->addAction(QStringLiteral("Plein écran (carte)"));
    m_actFullscreen->setCheckable(true);
    m_actFullscreen->setShortcut(QKeySequence("F11"));
    connect(m_actFullscreen, &QAction::toggled, this, &MainWindow::setFullscreen);

    QMenu *vm = mb->addMenu(QStringLiteral("Affichage"));
    m_actPlayBar = vm->addAction(QStringLiteral("Cacher la barre de suivi du tracé"), this, &MainWindow::togglePlayBar);
    m_actPlayBar->setShortcut(QKeySequence("Ctrl+B"));

    QMenu *om = mb->addMenu(QStringLiteral("Outils"));
    om->addAction(QStringLiteral("Données GPS reçues (LoRa)…"), this, [this]() { showLoraMonitor(); })
        ->setShortcut(QKeySequence("Ctrl+Shift+L"));
    om->addSeparator();
    om->addAction(QStringLiteral("Informations sur le cache…"), this, &MainWindow::cacheInfo);
    om->addAction(QStringLiteral("Vider le cache de tuiles…"), this, &MainWindow::cacheClear);

    QMenu *pm = mb->addMenu(QStringLiteral("Paramétrage"));
    m_actCursorInfo = pm->addAction(QStringLiteral("Afficher distance parcourue / restante"));
    m_actCursorInfo->setCheckable(true);
    m_actCursorInfo->setChecked(true);
    m_actCursorInfo->setToolTip(QStringLiteral("Affiche la boîte distance parcouru / restant\n"
                                               "à côté du curseur sur la carte et les graphiques"));
    connect(m_actCursorInfo, &QAction::toggled, this, [this](bool v) {
        m_map->setShowCursorInfo(v);
        m_chartAlt->setShowCursorInfo(v);
        m_chartSpd->setShowCursorInfo(v);
    });
    pm->addSeparator();
    pm->addAction(QStringLiteral("Préférences…"), this, &MainWindow::onPrefs)->setShortcut(QKeySequence("Ctrl+,"));

    QMenu *hm = mb->addMenu(QStringLiteral("Aide"));
    hm->addAction(QStringLiteral("À propos"), this, &MainWindow::about);

    // En plein écran, menus et barre d'outils sont masqués et Qt désactive
    // alors les raccourcis de leurs actions : on les rattache à la fenêtre.
    QList<QAction *> all = m_tb->actions();
    for (QMenu *m : mb->findChildren<QMenu *>())
        all += m->actions();
    for (QAction *a : all)
        if (!a->shortcut().isEmpty())
            addAction(a);
}

void MainWindow::refreshRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = cfg::loadRecent();
    if (files.isEmpty()) {
        m_recentMenu->addAction(QStringLiteral("(aucun)"))->setEnabled(false);
        return;
    }
    for (const QString &fp : files) {
        auto *a = m_recentMenu->addAction(QFileInfo(fp).fileName(), this, [this, fp]() { applyTrackJson(fp); });
        a->setToolTip(fp);
    }
    m_recentMenu->addSeparator();
    m_recentMenu->addAction(QStringLiteral("Effacer la liste"), this, [this]() {
        cfg::saveRecent({});
        refreshRecentMenu();
    });
}

void MainWindow::showEvent(QShowEvent *ev)
{
    QMainWindow::showEvent(ev);
    if (!m_firstShow)
        return;
    m_firstShow = false;
    // Répartition initiale : 62 % carte / 38 % graphiques
    const int total = m_vsplit->height();
    m_vsplit->setSizes({int(total * 0.62), int(total * 0.38), 0});
    cfg::Layout l;
    if (m_settings.rememberLayout && cfg::loadLayout(l)) {
        if (!l.splitterCharts.isEmpty()) m_chartsSplit->setSizes(l.splitterCharts);
        if (!l.splitterV.isEmpty())      m_vsplit->setSizes(l.splitterV);
    }
    if (!m_map->photos().isEmpty() && !m_gps)
        m_map->centerOnPhotos();
}

void MainWindow::closeEvent(QCloseEvent *ev)
{
    QString liveFile;                             // réception en cours : trace affichée elle aussi
    if (m_loraThread) {
        if (m_loraRawPoints.size() >= 2)
            liveFile = m_loraOutputPath;
        m_loraChartTimer.stop();
        m_loraThread->stop();
        m_loraThread->wait(2000);
        delete m_loraThread;
        m_loraThread = nullptr;
    }
    saveSession(liveFile);
    m_map->shutdown();
    if (m_view3d)
        m_view3d->cancelFetch();
    if (m_settings.rememberLayout)
        cfg::saveLayout({width(), height(), m_chartsSplit->sizes(), m_vsplit->sizes()});
    ev->accept();
}

// ── Glisser-déposer ──────────────────────────────────────────────────

void MainWindow::dragEnterEvent(QDragEnterEvent *ev)
{
    if (ev->mimeData()->hasUrls())
        ev->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *ev)
{
    const QList<QUrl> urls = ev->mimeData()->urls();
    if (urls.isEmpty())
        return;
    const QString path = urls.first().toLocalFile();
    if (path.endsWith(".json", Qt::CaseInsensitive))
        applyTrackJson(path);
    else
        loadGps(path);
}

// ══════════════════════════════════════════════════════════════════════
//  Chargement des traces
// ══════════════════════════════════════════════════════════════════════

void MainWindow::openDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Ouvrir un fichier GPS NMEA"), QDir::currentPath(),
        QStringLiteral("Fichiers GPS (*.txt *.nmea *.log);;Tous les fichiers (*)"));
    if (!path.isEmpty())
        loadGps(path);
}

void MainWindow::loadGps(const QString &filepath)
{
    if (!QFileInfo::exists(filepath)) {
        QMessageBox::critical(this, QStringLiteral("Erreur"), QStringLiteral("Fichier introuvable :\n") + filepath);
        return;
    }
    statusBar()->showMessage(QStringLiteral("Lecture de %1 …").arg(QFileInfo(filepath).fileName()));
    QApplication::processEvents();

    QVector<GpsPoint> points;
    try {
        points = nmea::loadPoints(filepath);
    } catch (const std::exception &e) {
        QMessageBox::critical(this, QStringLiteral("Erreur de lecture"),
                              QStringLiteral("Impossible de lire le fichier :\n") + QString::fromLocal8Bit(e.what()));
        statusBar()->showMessage(QStringLiteral("Erreur"));
        return;
    }
    if (points.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Aucune donnée"),
                             QStringLiteral("Aucune position GPS valide trouvée.\n"
                                            "(Toutes les trames GPGGA ont fix_quality = 0)"));
        statusBar()->showMessage(QStringLiteral("Aucune donnée GPS valide"));
        return;
    }

    auto gps = std::make_shared<GpsData>(points, QFileInfo(filepath).absoluteFilePath());
    m_gps = gps;
    if (m_gpsList.isEmpty())
        m_map->load(gps);                         // première trace : réinitialise la carte
    else
        m_map->addTrack(gps);
    m_gpsList.append(gps);

    showChartsFor(gps);
    refreshTrackCombo(m_gpsList.size() - 1);
    updateTrackTitle();

    const int n = m_gpsList.size();
    QString tb = QStringLiteral("<b>%1</b> &nbsp;|&nbsp; %2 points &nbsp;|&nbsp; %3 m")
                     .arg(gps->filename.toHtmlEscaped(), fmtCount(gps->count()))
                     .arg(gps->totalDist, 0, 'f', 0);
    if (gps->altMin)
        tb += QStringLiteral(" &nbsp;|&nbsp; Alt %1–%2 m").arg(*gps->altMin, 0, 'f', 0).arg(*gps->altMax, 0, 'f', 0);
    if (gps->elevGain)
        tb += QStringLiteral(" &nbsp;|&nbsp; D+ %1 m &nbsp; D− %2 m").arg(*gps->elevGain, 0, 'f', 0).arg(*gps->elevLoss, 0, 'f', 0);
    tb += QStringLiteral(" &nbsp;|&nbsp; Vmax %1 km/h").arg(gps->spdMax, 0, 'f', 1);
    if (n > 1)
        tb += QStringLiteral(" &nbsp;|&nbsp; <i>(%1 traces)</i>").arg(n);
    m_lblTb->setText(tb);

    QString msg = QStringLiteral("%1 — %2 positions valides  •  Distance : %3 m")
                      .arg(gps->filename, fmtCount(gps->count())).arg(gps->totalDist, 0, 'f', 1);
    if (gps->elevGain)
        msg += QStringLiteral("  •  D+ %1 m  D− %2 m").arg(*gps->elevGain, 0, 'f', 0).arg(*gps->elevLoss, 0, 'f', 0);
    msg += QStringLiteral("  •  Vmax : %1 km/h").arg(gps->spdMax, 0, 'f', 1);
    if (n > 1)
        msg += QStringLiteral("  •  %1 traces au total").arg(n);
    statusBar()->showMessage(msg);
}

void MainWindow::showChartsFor(const GpsPtr &g)
{
    const QStringList times = g->timeStrs();
    m_chartAlt->load(g->distances, g->alts, QStringLiteral("Altitude (m)"), elevInfo(*g), g->elapsedTimes, times);
    m_chartSpd->load(g->distances, g->speeds, QStringLiteral("Vitesse (km/h)"), QString(), g->elapsedTimes, times);
    m_stats->refresh(*g);
}

// ── Curseur synchronisé ──────────────────────────────────────────────

void MainWindow::onHover(int index)
{
    m_map->updateCursor(index);
    m_chartAlt->updateCursor(index);
    m_chartSpd->updateCursor(index);
    if (m_gps)
        m_stats->updateCursor(*m_gps, index);
}

// ── Sélection de la trace des graphiques ─────────────────────────────

void MainWindow::resetTrackCombo()
{
    m_trackCombo->blockSignals(true);
    m_trackCombo->clear();
    m_trackCombo->blockSignals(false);
    m_trackSelAction->setVisible(false);
    m_trackSelSep->setVisible(false);
}

void MainWindow::refreshTrackCombo(int selectIndex)
{
    const int n = m_gpsList.size();
    m_trackCombo->blockSignals(true);
    m_trackCombo->clear();
    for (const auto &g : m_gpsList)
        m_trackCombo->addItem(g->filename);
    if (n >= 2)
        m_trackCombo->addItem(QStringLiteral("— Toutes les traces GPS"));
    m_trackCombo->setCurrentIndex(std::max(0, selectIndex));
    m_trackCombo->blockSignals(false);
    m_trackSelAction->setVisible(n >= 2);
    m_trackSelSep->setVisible(n >= 2);
}

void MainWindow::onChartTrackChanged(int index)
{
    const int n = m_gpsList.size();
    if (n == 0)
        return;
    if (index == n) {                             // « Toutes les traces GPS »
        showAllTracksCharts();
        m_map->setTrackFilter(nullptr);
        return;
    }
    if (index < 0 || index >= n)
        return;
    m_gps = m_gpsList[index];
    m_map->setCursorTrack(m_gps);
    m_map->setTrackFilter(m_gps);
    showChartsFor(m_gps);
    QString msg = QStringLiteral("Graphiques : %1  •  %2 points  •  %3 m")
                      .arg(m_gps->filename, fmtCount(m_gps->count())).arg(m_gps->totalDist, 0, 'f', 0);
    if (m_gps->elevGain)
        msg += QStringLiteral("  •  D+ %1 m  D− %2 m").arg(*m_gps->elevGain, 0, 'f', 0).arg(*m_gps->elevLoss, 0, 'f', 0);
    msg += QStringLiteral("  •  Vmax %1 km/h").arg(m_gps->spdMax, 0, 'f', 1);
    statusBar()->showMessage(msg);
}

// Clic sur le nom d'une trace dans la légende d'un graphique
void MainWindow::onLegendClicked(int index)
{
    if (index >= 0 && index < m_gpsList.size())
        m_map->toggleTrackVisible(m_gpsList[index]);
}

// Grise dans les graphiques le nom des traces masquées sur la carte
void MainWindow::syncChartLegends()
{
    QSet<int> hidden;
    for (int i = 0; i < m_gpsList.size(); ++i)
        if (m_map->isTrackHidden(m_gpsList[i]))
            hidden.insert(i);
    m_chartAlt->setHiddenSeries(hidden);
    m_chartSpd->setHiddenSeries(hidden);
}

void MainWindow::showAllTracksCharts()
{
    QVector<ChartWidget::Series> alt, spd;
    for (int i = 0; i < m_gpsList.size(); ++i) {
        const GpsData &g = *m_gpsList[i];
        const QColor c = colors::track(i);
        const QString lblAlt = g.elevGain
            ? QStringLiteral("%1  (D+ %2 m  D− %3 m)").arg(g.filename).arg(*g.elevGain, 0, 'f', 0).arg(*g.elevLoss, 0, 'f', 0)
            : g.filename;
        alt.append({g.distances, g.alts, lblAlt, c});
        spd.append({g.distances, g.speeds, g.filename, c});
    }
    m_chartAlt->loadMulti(alt, QStringLiteral("Altitude (m)"));
    m_chartSpd->loadMulti(spd, QStringLiteral("Vitesse (km/h)"));
    m_gps = m_gpsList.first();                    // trace de référence du curseur carte
    m_map->setCursorTrack(m_gps);
    syncChartLegends();
    m_stats->clear();
    statusBar()->showMessage(QStringLiteral("Graphiques : %1 traces GPS superposées").arg(m_gpsList.size()));
}

// ══════════════════════════════════════════════════════════════════════
//  Outils
// ══════════════════════════════════════════════════════════════════════

void MainWindow::open3dView()
{
    if (m_gpsList.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Vue 3D"),
                                 QStringLiteral("Chargez au moins une trace GPS avant d'ouvrir la vue 3D."));
        return;
    }
    if (!m_view3d || !m_view3d->isVisible()) {
        if (m_view3d)
            m_view3d->deleteLater();
        m_view3d = new View3DWindow(m_gpsList, this);
        m_view3d->show();
    } else {
        m_view3d->refresh(m_gpsList);
        m_view3d->raise();
        m_view3d->activateWindow();
    }
}

void MainWindow::selectTiles(const QString &key)
{
    for (const auto &s : tileSources()) {
        if (s.key != key)
            continue;
        QMap<QByteArray, QByteArray> headers;
        if (s.userAgent)
            headers.insert("User-Agent", "GPS-Viewer/1.0");
        m_map->setTileSource(s.url, headers, s.maxZoom);
        m_btnTiles->setText(QStringLiteral("▦  ") + s.shortName);
    }
}

void MainWindow::selectTrackMode(MapWidget::TrackMode mode)
{
    const QString label = mode == MapWidget::TrackMode::Altitude ? QStringLiteral("Trace ▲alt")
                        : mode == MapWidget::TrackMode::Speed    ? QStringLiteral("Trace ⚡vit")
                                                                 : QStringLiteral("Trace");
    m_btnColor->setText(QStringLiteral("◆  ") + label);
    m_map->setTrackMode(mode);
}

void MainWindow::togglePlayBar()
{
    m_playBarShown = !m_playBarShown;
    m_map->setPlayBarEnabled(m_playBarShown);
    m_actPlayBar->setText(m_playBarShown ? QStringLiteral("Cacher la barre de suivi du tracé")
                                         : QStringLiteral("Afficher la barre de suivi du tracé"));
}

void MainWindow::setFullscreen(bool on)
{
    if (on == isFullScreen())
        return;
    if (on) {
        m_fsSaved.maximized = isMaximized();
        m_fsSaved.widgets.clear();
        for (QWidget *w : {static_cast<QWidget *>(menuBar()), static_cast<QWidget *>(m_tb),
                           static_cast<QWidget *>(m_chartsSplit), m_loraLogPanel,
                           static_cast<QWidget *>(m_stats), static_cast<QWidget *>(statusBar())})
            m_fsSaved.widgets.insert(w, w->isVisible());
        for (auto it = m_fsSaved.widgets.begin(); it != m_fsSaved.widgets.end(); ++it)
            it.key()->setVisible(false);
        showFullScreen();
    } else {
        for (auto it = m_fsSaved.widgets.begin(); it != m_fsSaved.widgets.end(); ++it)
            it.key()->setVisible(it.value());
        if (m_fsSaved.maximized)
            showMaximized();
        else
            showNormal();
    }
}

void MainWindow::gotoCoords()
{
    CoordDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const double lat = dlg.lat(), lon = dlg.lon();
    const int zoom = dlg.zoom();
    statusBar()->showMessage(QStringLiteral("Navigation vers (%1°, %2°) …").arg(lat, 0, 'f', 5).arg(lon, 0, 'f', 5));
    m_map->gotoLatLon(lat, lon, zoom);
    statusBar()->showMessage(QStringLiteral("Position : %1° N   %2° E   — Zoom %3")
                                 .arg(lat, 0, 'f', 6).arg(lon, 0, 'f', 6).arg(zoom));
}

void MainWindow::cacheInfo()
{
    qint64 n = 0;
    const double mb = cacheSizeMb(&n);
    QMessageBox::information(this, QStringLiteral("Cache de tuiles"),
        QStringLiteral("<b>Répertoire :</b><br><code>%1</code><br><br>"
                       "<b>Taille :</b> %2 Mo<br><b>Fichiers :</b> %3<br><br>"
                       "Les tuiles téléchargées sont réutilisées entre les sessions,<br>"
                       "ce qui évite de les re-télécharger à chaque ouverture.")
            .arg(cfg::tileCacheDir()).arg(mb, 0, 'f', 2).arg(QLocale(QLocale::English).toString(n)));
}

void MainWindow::cacheClear()
{
    const double mb = cacheSizeMb();
    if (mb < 0.01) {
        QMessageBox::information(this, QStringLiteral("Cache de tuiles"), QStringLiteral("Le cache est déjà vide."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Vider le cache"),
                              QStringLiteral("Le cache occupe <b>%1 Mo</b>.<br>Supprimer toutes les tuiles en cache ?")
                                  .arg(mb, 0, 'f', 1),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QDir(cfg::tileCacheDir()).removeRecursively();
    QDir().mkpath(cfg::tileCacheDir());
    statusBar()->showMessage(QStringLiteral("Cache de tuiles vidé."));
}

void MainWindow::applySettingsToMap()
{
    m_map->setTrackLinewidth(m_settings.trackLinewidth);
    m_map->setMapAlpha(m_settings.mapAlpha);
    m_map->setPhotoMarkerSize(m_settings.photoZoom, m_settings.photoCross);
    m_map->setCursorDotSize(m_settings.cursorDot);
    m_map->setAutopanMargin(m_settings.autopanMargin);
}

void MainWindow::onPrefs()
{
    SettingsDialog dlg(m_settings, [this](const cfg::Settings &s) {
        m_settings = s;                           // application immédiate
        applySettingsToMap();
        if (m_loraMonitor)
            m_loraMonitor->setPeriod(m_settings.loraPeriodS);
    }, this);
    dlg.exec();
    cfg::saveSettings(m_settings);
}

void MainWindow::about()
{
    QMessageBox::about(this, QStringLiteral("À propos — GPS Viewer"),
        QStringLiteral("<b>GPS Viewer</b> (version C++ / Qt)<br>"
                       "Visualisation de traces GPS NMEA<br><br>"
                       "<b>Technologies :</b><br>"
                       "· Qt %1 — interface et rendu (QPainter)<br>"
                       "· tuiles OpenStreetMap, Esri, IGN<br>"
                       "· altitudes : Terrain Tiles (AWS Open Data)<br><br>"
                       "<small>Données cartographiques<br>"
                       "© OpenStreetMap contributors (ODbL)</small>").arg(QString::fromLatin1(qVersion())));
}

// ══════════════════════════════════════════════════════════════════════
//  Parcours JSON
// ══════════════════════════════════════════════════════════════════════

void MainWindow::saveTrackJson()
{
    QJsonArray photos, notes, gpsFiles;
    for (const auto &e : m_map->photos())
        photos.append(QJsonObject{
            {"lat", round8(e.lat)}, {"lon", round8(e.lon)},
            {"file", cfg::toPortablePath(e.origPath)}, {"thumb", cfg::toPortablePath(e.thumbPath)},
            {"titre", e.titre}, {"description", e.description},
            {"angle", e.angle ? QJsonValue(*e.angle) : QJsonValue(QJsonValue::Null)}});
    for (const auto &n : m_map->notes())
        notes.append(QJsonObject{{"lat", round8(n.lat)}, {"lon", round8(n.lon)},
                                 {"titre", n.titre}, {"description", n.description}});
    for (const auto &g : m_gpsList)
        gpsFiles.append(cfg::toPortablePath(g->filepath));
    const QJsonObject data{{"titre", m_parcoursTitre}, {"description", m_parcoursDescription},
                           {"gps_files", gpsFiles}, {"photos", photos}, {"notes", notes}};
    QDir().mkpath(QFileInfo(m_currentTrackPath).absolutePath());
    QSaveFile f(m_currentTrackPath);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(data).toJson(QJsonDocument::Indented)) < 0
        || !f.commit()) {
        QMessageBox::critical(this, QStringLiteral("Erreur d'enregistrement"),
                              QStringLiteral("Impossible d'écrire :\n%1\n\n%2").arg(m_currentTrackPath, f.errorString()));
        return;
    }
    cfg::persistTrackPath(m_currentTrackPath);
    updateTrackTitle();
}

QString MainWindow::resolveMediaPath(const QString &pathStr) const
{
    // Ordre : ~/… ou absolu, relatif au JSON, relatif au répertoire courant
    if (pathStr.isEmpty())
        return {};
    const QString p = cfg::fromPortablePath(pathStr);
    if (QFileInfo(p).isAbsolute())
        return QFileInfo::exists(p) ? p : QString();
    const QString pj = QFileInfo(m_currentTrackPath).absoluteDir().filePath(p);
    if (QFileInfo::exists(pj))
        return QFileInfo(pj).canonicalFilePath();
    if (QFileInfo::exists(p))
        return QFileInfo(p).canonicalFilePath();
    return {};
}

QStringList MainWindow::loadGpsFiles(const QStringList &files)
{
    m_missingGps.clear();
    for (const QString &gf : files) {
        const QString resolved = cfg::fromPortablePath(gf);
        if (QFileInfo::exists(resolved)) {
            qInfo().noquote() << "[JSON]   trace GPS :" << resolved;
            loadGps(resolved);
        } else {
            qInfo().noquote() << "[JSON]   trace GPS introuvable, ignorée :" << resolved;
            m_missingGps.append(resolved);
        }
    }
    return m_missingGps;
}

// ── Session : traces affichées à la dernière fermeture ───────────────
// Les parcours JSON ne sont pas modifiés : une trace ajoutée sans être
// enregistrée est seulement notée dans session.json.

void MainWindow::saveSession(const QString &liveFile)
{
    cfg::Session s;
    s.trackJson = QFileInfo(m_currentTrackPath).absoluteFilePath();
    for (int i = 0; i < m_gpsList.size(); ++i) {
        s.gpsFiles.append(cfg::toPortablePath(m_gpsList[i]->filepath));
        if (m_map->isTrackHidden(m_gpsList[i]))
            s.hidden.append(i);
    }
    const int sel = m_trackCombo->currentIndex();
    if (m_map->hasTrackFilter() || (sel >= 0 && sel == m_gpsList.size()))
        s.selection = sel;
    if (!liveFile.isEmpty()) {
        if (s.selection == m_gpsList.size())
            ++s.selection;                        // « Toutes les traces » : une de plus
        s.gpsFiles.append(cfg::toPortablePath(liveFile));
    }
    // Conservées : le disque ou la clé USB peut revenir au prochain lancement
    for (const QString &f : m_missingGps)
        s.gpsFiles.append(cfg::toPortablePath(f));
    cfg::saveSession(s);
}

void MainWindow::restoreLastSession()
{
    cfg::Session s;
    if (!cfg::loadSession(s) || s.gpsFiles.isEmpty()
        || s.trackJson != QFileInfo(m_currentTrackPath).absoluteFilePath()) {
        loadTrackJson();                          // pas de session pour ce parcours
        return;
    }
    loadTrackJson(s.gpsFiles);
    const int n = m_gpsList.size();
    if (n > 1)
        m_map->resetView();                       // vue englobant toutes les traces
    if (n != s.gpsFiles.size())
        return;                                   // trace manquante : index décalés
    if (s.selection >= 0 && s.selection < m_trackCombo->count()) {
        m_trackCombo->blockSignals(true);
        m_trackCombo->setCurrentIndex(s.selection);
        m_trackCombo->blockSignals(false);
        onChartTrackChanged(s.selection);
    }
    for (int i : s.hidden)
        if (i >= 0 && i < n && !m_map->isTrackHidden(m_gpsList[i]))
            m_map->toggleTrackVisible(m_gpsList[i]);
}

// sessionGps : traces à charger à la place de celles du parcours
void MainWindow::loadTrackJson(const QStringList &sessionGps)
{
    if (!QFileInfo::exists(m_currentTrackPath)) {
        qInfo().noquote() << "[JSON] Fichier introuvable :" << m_currentTrackPath;
        statusBar()->showMessage(QStringLiteral("Fichier introuvable : ") + m_currentTrackPath);
        loadGpsFiles(sessionGps);                 // parcours jamais enregistré
        return;
    }
    qInfo().noquote() << "[JSON] Ouverture de" << m_currentTrackPath;
    QFile f(m_currentTrackPath);
    QJsonParseError err{};
    QJsonDocument doc;
    if (f.open(QIODevice::ReadOnly))
        doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (!f.isOpen() || err.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString why = !f.isOpen() ? f.errorString()
                          : err.error != QJsonParseError::NoError ? err.errorString() + QStringLiteral(" (position %1)").arg(err.offset)
                                                                  : QStringLiteral("le document n'est pas un objet JSON");
        qWarning().noquote() << "[JSON] Échec du chargement de" << m_currentTrackPath << ":" << why;
        statusBar()->showMessage(QStringLiteral("Erreur lors du chargement du fichier JSON : ") + why);
        QMessageBox::critical(this, QStringLiteral("Erreur de chargement"),
                              QStringLiteral("Impossible de charger le fichier de trace :\n%1\n\n%2")
                                  .arg(m_currentTrackPath, why));
        return;
    }
    const QJsonObject data = doc.object();
    m_parcoursTitre = data.value("titre").toString();
    m_parcoursDescription = data.value("description").toString();

    // Rétro-compatibilité : ancien format 'gps_file' singulier
    QStringList gpsFiles;
    for (const auto &v : data.value("gps_files").toArray())
        gpsFiles.append(v.toString());
    if (gpsFiles.isEmpty() && !data.value("gps_file").toString().isEmpty())
        gpsFiles.append(data.value("gps_file").toString());
    if (!sessionGps.isEmpty())
        gpsFiles = sessionGps;

    // Annotations chargées AVANT les traces (dessinées dès le chargement GPS)
    QVector<PhotoEntry> photos;
    for (const auto &v : data.value("photos").toArray()) {
        const QJsonObject it = v.toObject();
        PhotoEntry e;
        e.lat = it.value("lat").toDouble();
        e.lon = it.value("lon").toDouble();
        const QPointF w = nmea::toWebMerc(e.lat, e.lon);
        e.xM = w.x();
        e.yM = w.y();
        e.thumbPath = resolveMediaPath(it.value("thumb").toString());
        e.origPath = resolveMediaPath(it.value("file").toString());
        if (e.origPath.isEmpty())
            e.origPath = cfg::fromPortablePath(it.value("file").toString());
        e.titre = it.value("titre").toString();
        e.description = it.value("description").toString();
        if (it.value("angle").isDouble())
            e.angle = it.value("angle").toDouble();
        if (!e.thumbPath.isEmpty())
            photos.append(e);
    }
    m_map->loadPhotoData(photos);

    QVector<NoteEntry> notes;
    for (const auto &v : data.value("notes").toArray()) {
        const QJsonObject it = v.toObject();
        NoteEntry n;
        n.lat = it.value("lat").toDouble();
        n.lon = it.value("lon").toDouble();
        const QPointF w = nmea::toWebMerc(n.lat, n.lon);
        n.xM = w.x();
        n.yM = w.y();
        n.titre = it.value("titre").toString();
        n.description = it.value("description").toString();
        notes.append(n);
    }
    m_map->loadNoteData(notes);

    m_gpsList.clear();
    m_gps.reset();
    resetTrackCombo();

    const QStringList missing = loadGpsFiles(gpsFiles);
    qInfo().noquote() << QStringLiteral("[JSON] OK — %1 trace(s) référencée(s), %2 introuvable(s), %3 photo(s), %4 note(s)")
                             .arg(gpsFiles.size()).arg(missing.size()).arg(photos.size()).arg(notes.size());

    if (sessionGps.isEmpty() && !missing.isEmpty() && missing.size() == gpsFiles.size()) {
        statusBar()->showMessage(QStringLiteral("Aucune trace GPS trouvée — chemins introuvables (%1), voir la console.")
                                     .arg(missing.size()));
        QMessageBox::warning(this, QStringLiteral("Traces GPS introuvables"),
            QStringLiteral("Le fichier de trace ne référence aucun fichier GPS accessible à cet emplacement "
                           "(chemins absolus obsolètes ou fichiers déplacés) :\n\n")
                + missing.mid(0, 10).join('\n') + (missing.size() > 10 ? QStringLiteral("\n…") : QString()));
    } else if (!missing.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("%1 trace(s) GPS introuvable(s), voir la console.").arg(missing.size()));
    }
}

void MainWindow::applyTrackJson(const QString &path)
{
    m_currentTrackPath = QFileInfo(path).absoluteFilePath();
    cfg::persistTrackPath(m_currentTrackPath);
    cfg::addToRecent(m_currentTrackPath);
    refreshRecentMenu();
    if (m_gpsList.isEmpty() && m_map->hasView() == false) {
        // rien à réinitialiser
    } else {
        // Nouveau parcours : la carte repart de zéro (traces, annotations)
        m_map->reset();
        m_chartAlt->clear();
        m_chartSpd->clear();
        m_stats->clear();
        m_lblTb->setText(QStringLiteral("Aucun fichier chargé"));
    }
    loadTrackJson();
    if (!m_gps)
        m_map->centerOnPhotos();
    updateTrackTitle();
    const int n = m_map->photos().size();
    statusBar()->showMessage(QStringLiteral("Trace ouverte : %1  •  %2 annotation%3")
                                 .arg(QFileInfo(m_currentTrackPath).fileName()).arg(n).arg(n > 1 ? "s" : ""));
}

void MainWindow::newParcours()
{
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Nouveau parcours — choisir un emplacement"),
        QFileInfo(m_currentTrackPath).absolutePath(),
        QStringLiteral("Fichiers JSON (*.json);;Tous les fichiers (*)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".json", Qt::CaseInsensitive))
        path = QFileInfo(path).absolutePath() + "/" + QFileInfo(path).completeBaseName() + ".json";

    m_gps.reset();
    m_gpsList.clear();
    m_missingGps.clear();
    m_parcoursTitre.clear();
    m_parcoursDescription.clear();
    m_map->reset();
    m_chartAlt->clear();
    m_chartSpd->clear();
    m_stats->clear();
    m_lblTb->setText(QStringLiteral("Aucun fichier chargé"));
    resetTrackCombo();
    m_currentTrackPath = path;

    ParcoursPropDialog dlg(QString(), QString(), this);
    if (dlg.exec() == QDialog::Accepted) {
        m_parcoursTitre = dlg.titre();
        m_parcoursDescription = dlg.description();
    }
    saveTrackJson();
    cfg::addToRecent(path);
    refreshRecentMenu();
    updateTrackTitle();
    statusBar()->showMessage(QStringLiteral("Nouveau parcours créé : ") + QFileInfo(path).fileName());
}

void MainWindow::openTrackJson()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Ouvrir une trace…"), QFileInfo(m_currentTrackPath).absolutePath(),
        QStringLiteral("Fichiers JSON (*.json);;Tous les fichiers (*)"));
    if (!path.isEmpty())
        applyTrackJson(path);
}

void MainWindow::trackSave()
{
    saveTrackJson();
    statusBar()->showMessage(QStringLiteral("Trace enregistrée : ") + QFileInfo(m_currentTrackPath).fileName());
}

void MainWindow::trackSaveAs()
{
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Enregistrer la trace sous…"), m_currentTrackPath,
        QStringLiteral("Fichiers JSON (*.json);;Tous les fichiers (*)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".json", Qt::CaseInsensitive))
        path = QFileInfo(path).absolutePath() + "/" + QFileInfo(path).completeBaseName() + ".json";
    m_currentTrackPath = path;
    saveTrackJson();
    cfg::addToRecent(path);
    refreshRecentMenu();
    statusBar()->showMessage(QStringLiteral("Trace enregistrée sous : ") + QFileInfo(path).fileName());
}

void MainWindow::updateTrackTitle()
{
    const int n = m_gpsList.size();
    const QString gpsPart = n == 0 ? QString()
                          : n == 1 ? QStringLiteral(" — ") + m_gpsList.first()->filename
                                   : QStringLiteral(" — %1 traces GPS").arg(n);
    const QString trackPart = QFileInfo(m_currentTrackPath).fileName();
    if (!m_parcoursTitre.isEmpty())
        setWindowTitle(QStringLiteral("GPS Viewer  [%1]  %2%3").arg(trackPart, m_parcoursTitre, gpsPart));
    else
        setWindowTitle(QStringLiteral("GPS Viewer  [%1]%2").arg(trackPart, gpsPart));
}

void MainWindow::editParcoursProps()
{
    ParcoursPropDialog dlg(m_parcoursTitre, m_parcoursDescription, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (dlg.titre() != m_parcoursTitre || dlg.description() != m_parcoursDescription) {
        m_parcoursTitre = dlg.titre();
        m_parcoursDescription = dlg.description();
        saveTrackJson();
    }
}

// ══════════════════════════════════════════════════════════════════════
//  Annotations photo / note
// ══════════════════════════════════════════════════════════════════════

bool MainWindow::savePhoto(const QString &src, QString &origOut, QString &thumbOut, QString &err)
{
    const QString dir = cfg::tracksImgDir();
    QDir().mkpath(dir);
    const QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    QString ext = QFileInfo(src).suffix().toLower();
    ext = ext.isEmpty() ? QStringLiteral(".jpg") : "." + ext;
    int i = 1;
    auto name = [&](int k) { return QStringLiteral("%1/photo_%2_%3").arg(dir, ts).arg(k, 3, 10, QChar('0')); };
    while (QFileInfo::exists(name(i) + ext))
        ++i;
    origOut = name(i) + ext;
    thumbOut = name(i) + "_thumb.jpg";
    const QImage img(src);
    if (img.isNull()) {
        err = QStringLiteral("format d'image non reconnu : ") + src;
        return false;
    }
    if (!QFile::copy(src, origOut)) {
        err = QStringLiteral("copie impossible vers ") + origOut;
        return false;
    }
    if (!img.convertToFormat(QImage::Format_RGB32)
             .scaled(80, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)
             .save(thumbOut, "JPEG", 85)) {
        err = QStringLiteral("miniature impossible à écrire : ") + thumbOut;
        return false;
    }
    return true;
}

void MainWindow::onPhotoRequested(double xM, double yM)
{
    const QPointF ll = nmea::webMercToLatLon(xM, yM);
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Choisir une photo"), QDir::currentPath(),
        QStringLiteral("Images (*.jpg *.jpeg *.png *.bmp *.gif *.tiff *.webp);;Tous les fichiers (*)"));
    if (path.isEmpty())
        return;
    QString orig, thumb, err;
    if (!savePhoto(path, orig, thumb, err)) {
        QMessageBox::critical(this, QStringLiteral("Erreur photo"), QStringLiteral("Impossible de traiter la photo :\n") + err);
        return;
    }
    m_map->addPhotoAnnotation(xM, yM, ll.x(), ll.y(), orig, thumb);
    saveTrackJson();
    statusBar()->showMessage(QStringLiteral("Photo ajoutée : %1  •  %2° N  %3° E")
                                 .arg(QFileInfo(orig).fileName()).arg(ll.x(), 0, 'f', 6).arg(ll.y(), 0, 'f', 6));
}

void MainWindow::onPhotoClicked(int index)
{
    auto &photos = m_map->photos();
    if (index < 0 || index >= photos.size())
        return;
    const PhotoEntry entry = photos[index];
    if (!QFileInfo::exists(entry.origPath)) {
        QMessageBox::warning(this, QStringLiteral("Fichier introuvable"),
                             QStringLiteral("La photo originale est introuvable :\n") + entry.origPath);
        return;
    }
    PhotoViewDialog dlg(entry.origPath, entry.lat, entry.lon, entry.titre, entry.description,
                        entry.thumbPath, this);
    dlg.exec();
    if (dlg.deletionRequested()) {
        deletePhoto(index);
        return;
    }
    const bool changed = dlg.titre() != entry.titre || dlg.description() != entry.description;
    if (changed) {
        photos[index].titre = dlg.titre();
        photos[index].description = dlg.description();
        saveTrackJson();
    }
    if (dlg.rotationApplied()) {
        m_map->reloadPhotoAnnotations();
        statusBar()->showMessage(QStringLiteral("Photo pivotée et miniature mise à jour."));
    } else if (changed) {
        statusBar()->showMessage(QStringLiteral("Annotations photo mises à jour."));
    }
}

void MainWindow::deletePhoto(int index)
{
    auto &photos = m_map->photos();
    if (index < 0 || index >= photos.size())
        return;
    const PhotoEntry entry = photos[index];
    QFile::remove(entry.origPath);
    QFile::remove(entry.thumbPath);
    m_map->removePhoto(index);
    saveTrackJson();
    statusBar()->showMessage(QStringLiteral("Photo supprimée : ") + QFileInfo(entry.origPath).fileName());
}

void MainWindow::onPhotoModeToggled(bool active)
{
    // Modes photo et note mutuellement exclusifs
    if (active && m_actNote->isChecked()) {
        m_actNote->blockSignals(true);
        m_actNote->setChecked(false);
        m_actNote->blockSignals(false);
        m_map->setNoteMode(false);
    }
    m_map->setPhotoMode(active);
}

void MainWindow::onNoteModeToggled(bool active)
{
    if (active && m_actPhoto->isChecked()) {
        m_actPhoto->blockSignals(true);
        m_actPhoto->setChecked(false);
        m_actPhoto->blockSignals(false);
        m_map->setPhotoMode(false);
    }
    m_map->setNoteMode(active);
}

void MainWindow::onNoteRequested(double xM, double yM)
{
    const QPointF ll = nmea::webMercToLatLon(xM, yM);
    NoteDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted || (dlg.titre().isEmpty() && dlg.description().isEmpty()))
        return;
    m_map->addNoteAnnotation(xM, yM, ll.x(), ll.y(), dlg.titre(), dlg.description());
    saveTrackJson();
    statusBar()->showMessage(QStringLiteral("Note ajoutée : %1  •  %2° N  %3° E")
                                 .arg(dlg.titre().isEmpty() ? QStringLiteral("(sans titre)") : dlg.titre())
                                 .arg(ll.x(), 0, 'f', 6).arg(ll.y(), 0, 'f', 6));
}

void MainWindow::onNoteClicked(int index)
{
    if (index < 0 || index >= m_map->notes().size())
        return;
    const NoteEntry n = m_map->notes()[index];
    NoteDialog dlg(this, n.titre, n.description, true);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (dlg.deleted()) {
        m_map->deleteNote(index);
        saveTrackJson();
        statusBar()->showMessage(QStringLiteral("Note supprimée."));
    } else {
        m_map->updateNote(index, dlg.titre(), dlg.description());
        saveTrackJson();
        statusBar()->showMessage(QStringLiteral("Note mise à jour."));
    }
}

// ══════════════════════════════════════════════════════════════════════
//  Réception LoRa en temps réel
// ══════════════════════════════════════════════════════════════════════

void MainWindow::onLoraToggled(bool checked)
{
    if (checked)
        startLora();
    else
        stopLora();
}

void MainWindow::startLora()
{
    LoraConnectDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) {
        m_actLora->blockSignals(true);            // annulé : décoche sans déclencher le slot
        m_actLora->setChecked(false);
        m_actLora->blockSignals(false);
        return;
    }
    const QString port = dlg.port();
    const int baud = dlg.baud();
    m_loraRawPoints.clear();
    m_loraOutputPath = lora::defaultOutputPath();

    m_loraThread = new LoraThread(port, baud, m_loraOutputPath, this);
    connect(m_loraThread, &LoraThread::pointReceived, this, &MainWindow::onLoraPoint);
    connect(m_loraThread, &LoraThread::errorOccurred, this, &MainWindow::onLoraError);
    LoraMonitorWindow *monitor = showLoraMonitor();
    monitor->receptionStarted(port, baud);
    connect(m_loraThread, &LoraThread::lineReceived, monitor, &LoraMonitorWindow::onLine);
    m_loraThread->start();

    m_map->startLiveTrack();
    m_actFollow->setVisible(true);
    m_actFollowMenu->setEnabled(true);
    m_loraChartTimer.start();

    m_loraLog->clear();
    m_loraLogCountLbl->setText(QStringLiteral("— en attente du premier point…"));
    m_loraLogPanel->setVisible(true);
    // 55 % carte / 30 % graphiques / 15 % log
    QList<int> sizes = m_vsplit->sizes();
    int total = 0;
    for (int s : sizes) total += s;
    if (total == 0) total = m_vsplit->height();
    const int logH = std::max(110, int(total * 0.15));
    const int rest = total - logH;
    m_vsplit->setSizes({int(rest * 0.62), int(rest * 0.38), logH});

    m_lblLoraStatus->setText(QStringLiteral("⬤  LoRa Live — 0 pts"));
    for (QAction *a : m_tb->actions())
        if (m_tb->widgetForAction(a) == m_lblLoraStatus)
            a->setVisible(true);
    statusBar()->showMessage(QStringLiteral("◎ Réception LoRa active — Port : %1 @ %2 baud  •  Fichier : %3")
                                 .arg(port).arg(baud).arg(QFileInfo(m_loraOutputPath).fileName()));
}

void MainWindow::stopLora(bool askLoad)
{
    m_loraChartTimer.stop();
    if (m_loraThread) {
        m_loraThread->stop();
        m_loraThread->wait(2000);
        m_loraThread->deleteLater();
        m_loraThread = nullptr;
    }
    m_map->stopLiveTrack();
    m_actFollow->setVisible(false);
    m_actFollowMenu->setEnabled(false);
    if (m_loraMonitor)
        m_loraMonitor->receptionStopped();

    m_loraLogPanel->setVisible(false);
    const QList<int> sizes = m_vsplit->sizes();
    const int rest = sizes.value(0) + sizes.value(1);
    if (rest > 0)
        m_vsplit->setSizes({int(rest * 0.62), int(rest * 0.38), 0});

    for (QAction *a : m_tb->actions())
        if (m_tb->widgetForAction(a) == m_lblLoraStatus)
            a->setVisible(false);
    m_actLora->blockSignals(true);
    m_actLora->setChecked(false);
    m_actLora->blockSignals(false);

    const int n = m_loraRawPoints.size();
    if (n < 2) {
        statusBar()->showMessage(QStringLiteral("Réception LoRa arrêtée — aucune position GPS valide reçue."));
        return;
    }
    if (askLoad && !m_loraOutputPath.isEmpty() && QFileInfo::exists(m_loraOutputPath)) {
        if (QMessageBox::question(this, QStringLiteral("Réception LoRa terminée"),
                                  QStringLiteral("<b>%1 positions GPS</b> reçues et enregistrées dans :<br>"
                                                 "<code>%2</code><br><br>Charger la trace sur la carte ?")
                                      .arg(n).arg(m_loraOutputPath),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes)
            loadGps(m_loraOutputPath);
    } else {
        statusBar()->showMessage(QStringLiteral("Réception LoRa arrêtée — %1 positions enregistrées%2")
                                     .arg(n).arg(m_loraOutputPath.isEmpty() ? QString()
                                                 : QStringLiteral(" dans ") + QFileInfo(m_loraOutputPath).fileName()));
    }
}

void MainWindow::onLoraPoint(const GpsPoint &pt)
{
    const QPointF w = nmea::toWebMerc(pt.lat, pt.lon);
    const std::optional<double> speed = m_loraRawPoints.isEmpty()
        ? std::nullopt : nmea::speedKmhBetween(m_loraRawPoints.last(), pt);
    m_loraRawPoints.append(pt);

    // "HH:MM:SS.ss UTC" → "HH:MM:SS"
    QString tStr = pt.time;
    tStr.replace(" UTC", "");
    tStr = tStr.section('.', 0, 0);
    m_map->appendLivePoint(w.x(), w.y(), speed,
                           tStr.isEmpty() ? QString() : tStr + (pt.time.endsWith("UTC") ? " UTC" : ""));

    const int n = m_loraRawPoints.size();
    const QString altS = pt.alt ? QString::asprintf("%7.1f m", *pt.alt) : QStringLiteral("       —");
    const QString hdopS = pt.hdop ? QString::asprintf("HDOP %.1f", *pt.hdop) : QString();
    m_loraLog->appendPlainText(QString::asprintf("%s  Lat %+10.6f°  Lon %+11.6f°  Alt %s  Sats %2d  %s",
                                                 qPrintable(tStr.isEmpty() ? QStringLiteral("—:—:—") : tStr),
                                                 pt.lat, pt.lon, qPrintable(altS), pt.sats, qPrintable(hdopS)));
    m_loraLogCountLbl->setText(QStringLiteral("%1 point%2 reçu%2").arg(n).arg(n > 1 ? "s" : ""));
    m_lblLoraStatus->setText(QStringLiteral("⬤  LoRa Live — %1 pts").arg(n));
    if (n % 10 == 0)
        statusBar()->showMessage(QStringLiteral("◎ LoRa Live — %1 positions GPS  •  %2")
                                     .arg(n).arg(QFileInfo(m_loraOutputPath).fileName()));
}

void MainWindow::updateLoraCharts()
{
    if (m_loraRawPoints.size() < 2)
        return;
    const GpsData g(m_loraRawPoints, m_loraOutputPath.isEmpty() ? QStringLiteral("LoRa Live") : m_loraOutputPath);
    const QStringList times = g.timeStrs();
    m_chartAlt->load(g.distances, g.alts, QStringLiteral("Altitude (m)"), elevInfo(g), g.elapsedTimes, times);
    m_chartSpd->load(g.distances, g.speeds, QStringLiteral("Vitesse (km/h)"), QString(), g.elapsedTimes, times);
    m_stats->refresh(g);
}

LoraMonitorWindow *MainWindow::showLoraMonitor()
{
    if (!m_loraMonitor) {
        m_loraMonitor = new LoraMonitorWindow(this);
        m_loraMonitor->setPeriod(m_settings.loraPeriodS);
        // En haut à droite de la fenêtre principale
        const QRect geo = frameGeometry();
        m_loraMonitor->move(std::max(geo.left(), geo.right() - m_loraMonitor->width() - 40), geo.top() + 90);
    }
    m_loraMonitor->show();
    m_loraMonitor->raise();
    return m_loraMonitor;
}

void MainWindow::onLoraError(const QString &msg)
{
    stopLora(true);
    QMessageBox::critical(this, QStringLiteral("Erreur de réception LoRa"),
                          QStringLiteral("La connexion série a échoué :\n\n") + msg);
}
