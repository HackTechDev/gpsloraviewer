// view3d.cpp — voir view3d.h
#include "view3d.h"
#include "colormap.h"
#include "tileloader.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {
const QColor BG("#1a2535"), PANE("#1e2c3a"), PANE_EDGE("#2c3e55"), TXT("#8ab4d8");

QVector<double> niceTicks(double lo, double hi, int target = 5)
{
    QVector<double> out;
    if (!(hi > lo))
        return out;
    const double raw = (hi - lo) / target;
    const double mag = std::pow(10, std::floor(std::log10(raw)));
    double step = 10 * mag;
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (m * mag >= raw) { step = m * mag; break; }
    for (double v = std::ceil(lo / step) * step; v <= hi + step * 1e-9; v += step)
        out.append(std::abs(v) < step * 1e-9 ? 0.0 : v);
    return out;
}

// Valeurs manquantes interpolées linéairement entre les voisines connues
// (valeur la plus proche aux extrémités ; toutes manquantes → 0).
// La version Python remplace par la médiane, ce qui fait « zigzaguer » la
// trace 3D quand les trames RMC (sans altitude) alternent avec les GGA.
QVector<double> fillNone(const QVector<std::optional<double>> &v)
{
    const int n = v.size();
    QVector<double> out(n, 0.0);
    int prev = -1;
    for (int i = 0; i < n; ++i) {
        if (!v[i])
            continue;
        out[i] = *v[i];
        if (prev < 0) {
            for (int k = 0; k < i; ++k) out[k] = *v[i];
        } else {
            for (int k = prev + 1; k < i; ++k)
                out[k] = *v[prev] + (*v[i] - *v[prev]) * (k - prev) / double(i - prev);
        }
        prev = i;
    }
    if (prev >= 0)
        for (int k = prev + 1; k < n; ++k) out[k] = *v[prev];
    return out;
}
} // namespace

// ══════════════════════════════════════════════════════════════════════
//  Fenêtre
// ══════════════════════════════════════════════════════════════════════

View3DWindow::View3DWindow(const QVector<GpsPtr> &gpsList, QWidget *parent)
    : QDialog(parent), m_gpsList(gpsList), m_tiles(new TileLoader(this, 64)),
      m_elevFetch(new ElevationFetcher(this))
{
    setWindowTitle(QStringLiteral("Vue 3D — GPS Viewer"));
    resize(960, 680);
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint | Qt::WindowMinimizeButtonHint);
    setAttribute(Qt::WA_DeleteOnClose, false);

    m_tiles->setSource(QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"),
                       {{"User-Agent", "GPS-Viewer/1.0"}}, 19);
    connect(m_tiles, &TileLoader::tileReady, this, &View3DWindow::onTileReady);
    connect(m_tiles, &TileLoader::tileFailed, this, &View3DWindow::onTileFailed);
    connect(m_elevFetch, &ElevationFetcher::ready, this, &View3DWindow::onSrtmReady);

    m_animTimer.setInterval(100);
    connect(&m_animTimer, &QTimer::timeout, this, &View3DWindow::animTick);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *tb = new QToolBar;
    tb->setMovable(false);
    tb->setIconSize(QSize(18, 18));
    tb->setStyleSheet("QToolBar { background:#f0f0f0; border-bottom:1px solid #ccc; spacing:4px; padding:3px 6px; }");
    auto *lbl = new QLabel(QStringLiteral("Coloration :"));
    lbl->setStyleSheet("font-size:12px; color:#555; padding:0 4px;");
    tb->addWidget(lbl);
    m_combo = new QComboBox;
    m_combo->addItems({QStringLiteral("— Couleur unie"), QStringLiteral("▲  Altitude"), QStringLiteral("⚡  Vitesse")});
    m_combo->setFixedWidth(170);
    m_combo->setToolTip(QStringLiteral("Mode de coloration de la trace"));
    connect(m_combo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_mode = Mode(i);
        rebuild();
    });
    tb->addWidget(m_combo);
    tb->addSeparator();

    m_actMap = new QAction(QStringLiteral("▦  Fond OSM"), this);
    m_actMap->setCheckable(true);
    m_actMap->setChecked(true);
    m_actMap->setToolTip(QStringLiteral("Afficher / masquer le fond de carte OpenStreetMap"));
    connect(m_actMap, &QAction::triggered, this, [this](bool on) {
        m_showMap = on;
        m_resCombo->setEnabled(on);
        rebuild();
    });
    tb->addAction(m_actMap);
    auto *lblRes = new QLabel(QStringLiteral("  Résolution :"));
    lblRes->setStyleSheet("font-size:12px; color:#555; padding:0 4px;");
    tb->addWidget(lblRes);
    m_resCombo = new QComboBox;
    m_resCombo->addItems({QStringLiteral("Basse (64)"), QStringLiteral("Moyenne (128)"), QStringLiteral("Haute (256)")});
    m_resCombo->setFixedWidth(120);
    m_resCombo->setToolTip(QStringLiteral("Résolution du fond de carte OSM"));
    connect(m_resCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_resPx = QVector<int>{64, 128, 256}.value(i, 64);
        applyResolution();                   // sans re-téléchargement
    });
    tb->addWidget(m_resCombo);
    tb->addSeparator();

    m_actContours = new QAction(QStringLiteral("▲  Courbes 3D"), this);
    m_actContours->setCheckable(true);
    m_actContours->setToolTip(QStringLiteral("Afficher les courbes de niveau en 3D\n"
                                             "Premier affichage : téléchargement des données d'altitude"));
    connect(m_actContours, &QAction::triggered, this, [this](bool on) {
        m_showContours = on;
        if (!on) {
            m_contours.clear();
            m_canvas->update();
        } else if (m_srtm) {
            buildContours();
        } else {
            launchSrtmFetch();
        }
    });
    tb->addAction(m_actContours);
    tb->addSeparator();
    auto *actReset = new QAction(QStringLiteral("⌂  Réinitialiser la vue"), this);
    actReset->setToolTip(QStringLiteral("Revenir à l'angle de vue par défaut"));
    connect(actReset, &QAction::triggered, this, [this]() {
        m_azim = -60;
        m_elev = 25;
        m_zoom = 1;
        m_canvas->update();
    });
    tb->addAction(actReset);
    root->addWidget(tb);

    m_canvas = new Canvas3D(this);
    root->addWidget(m_canvas, 1);
    root->addWidget(buildPlayBar());

    m_statsLbl = new QLabel;
    m_statsLbl->setStyleSheet("background:#1e2d40; color:#9ab; font-size:11px; padding:3px 10px;"
                              " border-top:1px solid #2c3e55;");
    m_statsLbl->setFixedHeight(24);
    root->addWidget(m_statsLbl);
    refreshStatsLabel();

    QTimer::singleShot(0, this, &View3DWindow::rebuild);
}

View3DWindow::~View3DWindow()
{
    cancelFetch();
}

void View3DWindow::closeEvent(QCloseEvent *ev)
{
    m_animTimer.stop();
    cancelFetch();
    QDialog::closeEvent(ev);
}

void View3DWindow::cancelFetch()
{
    m_tilePending.clear();
    m_tiles->request({});
    m_elevFetch->cancel();
}

void View3DWindow::refresh(const QVector<GpsPtr> &gpsList)
{
    m_gpsList = gpsList;
    m_srtm.reset();                          // nouvelles traces → nouvelles altitudes
    refreshStatsLabel();
    rebuild();
}

void View3DWindow::refreshStatsLabel()
{
    QStringList parts;
    for (const auto &g : m_gpsList) {
        QString s = QStringLiteral("%1  —  %2 m").arg(g->filename).arg(g->totalDist, 0, 'f', 0);
        if (g->elevGain)
            s += QStringLiteral("  •  D+ %1 m  D− %2 m").arg(*g->elevGain, 0, 'f', 0).arg(*g->elevLoss, 0, 'f', 0);
        if (g->altMin)
            s += QStringLiteral("  •  Alt %1–%2 m").arg(*g->altMin, 0, 'f', 0).arg(*g->altMax, 0, 'f', 0);
        parts << s;
    }
    m_statsLbl->setText(parts.isEmpty() ? QStringLiteral("—") : parts.join(QStringLiteral("     │     ")));
}

// ── Construction de la scène ─────────────────────────────────────────

void View3DWindow::rebuild()
{
    if (m_gpsList.isEmpty())
        return;
    m_animTimer.stop();
    m_animPlaying = false;
    m_animIndex = 0;
    cancelFetch();
    ++m_drawId;
    m_rawMap = QImage();
    m_map = QImage();
    m_contours.clear();

    // Référence commune : centroïde de toutes les traces
    double sx = 0, sy = 0;
    int n = 0;
    double axMin = 1e300, axMax = -1e300, ayMin = 1e300, ayMax = -1e300;
    double zMin = 1e300, zMax = -1e300;
    for (const auto &g : m_gpsList) {
        for (int i = 0; i < g->count(); ++i) {
            sx += g->xs[i]; sy += g->ys[i]; ++n;
            axMin = std::min(axMin, g->xs[i]); axMax = std::max(axMax, g->xs[i]);
            ayMin = std::min(ayMin, g->ys[i]); ayMax = std::max(ayMax, g->ys[i]);
        }
        for (double z : fillNone(g->alts)) { zMin = std::min(zMin, z); zMax = std::max(zMax, z); }
    }
    m_xRef = sx / n;
    m_yRef = sy / n;
    m_zFloor = zMin - std::max((zMax - zMin) * 0.1, 5.0);

    m_traces.clear();
    m_vmin = 1e300;
    m_vmax = -1e300;
    int maxCount = 0;
    for (int i = 0; i < m_gpsList.size(); ++i) {
        const GpsData &g = *m_gpsList[i];
        Trace t;
        t.color = colors::track(i);
        t.name = g.filename;
        for (int k = 0; k < g.count(); ++k) {
            t.xs.append(g.xs[k] - m_xRef);
            t.ys.append(g.ys[k] - m_yRef);
        }
        t.zs = fillNone(g.alts);
        t.vals = m_mode == Mode::Speed ? fillNone(g.speeds) : t.zs;
        for (double v : t.vals) { m_vmin = std::min(m_vmin, v); m_vmax = std::max(m_vmax, v); }
        maxCount = std::max(maxCount, g.count());
        m_traces.append(t);
    }
    if (m_vmax <= m_vmin)
        m_vmax = m_vmin + 1;

    m_xmin = axMin - m_xRef; m_xmax = axMax - m_xRef;
    m_ymin = ayMin - m_yRef; m_ymax = ayMax - m_yRef;
    if (m_showMap) {
        // Emprise du fond OSM incluse d'emblée : la vue ne saute pas à son arrivée
        const double pad = std::max(std::max(axMax - axMin, ayMax - ayMin) * 0.08, 200.0);
        m_xmin -= pad; m_xmax += pad; m_ymin -= pad; m_ymax += pad;
    }
    if (m_xmax - m_xmin < 1) { m_xmin -= 1; m_xmax += 1; }
    if (m_ymax - m_ymin < 1) { m_ymin -= 1; m_ymax += 1; }
    m_zmin = m_zFloor;
    m_zmax = std::max(zMax, m_zFloor + 1);

    m_animMax = maxCount;
    m_animBtn->blockSignals(true);
    m_animBtn->setChecked(false);
    m_animBtn->setText(QStringLiteral("▶  Animer"));
    m_animBtn->blockSignals(false);
    m_scrubber->blockSignals(true);
    m_scrubber->setRange(0, std::max(0, maxCount - 1));
    m_scrubber->setValue(0);
    m_scrubber->blockSignals(false);
    m_animLbl->setText(fmtAnimInfo(0));

    if (m_showContours) {
        if (m_srtm) buildContours();
        else        launchSrtmFetch();
    }
    if (m_showMap)
        startTileFetch();
    m_canvas->update();
}

// ── Fond OSM ─────────────────────────────────────────────────────────

void View3DWindow::startTileFetch()
{
    const double x0 = m_xmin + m_xRef, x1 = m_xmax + m_xRef;
    const double y0 = m_ymin + m_yRef, y1 = m_ymax + m_yRef;
    const double span = std::max(x1 - x0, y1 - y0);
    int z = int(std::floor(std::log2(tileSizeM(0) * 1024 / (TILE_PX * span))));
    z = std::clamp(z, 1, 18);
    TileRange r{};
    for (;; --z) {
        r = tileRange(x0, x1, y0, y1, z);
        if ((r.x1 - r.x0 + 1) * (r.y1 - r.y0 + 1) <= 36 || z <= 1)
            break;
    }
    m_tileZ = z;
    m_tx0 = r.x0; m_tx1 = r.x1; m_ty0 = r.y0; m_ty1 = r.y1;
    QList<TileId> tiles;
    m_tilePending.clear();
    for (int ty = r.y0; ty <= r.y1; ++ty)
        for (int tx = r.x0; tx <= r.x1; ++tx) {
            tiles.append({z, tx, ty});
            m_tilePending.insert({z, tx, ty});
        }
    m_tiles->request(tiles);
}

void View3DWindow::onTileReady(const QString &, int z, int x, int y)
{
    if (m_tilePending.remove({z, x, y}) && m_tilePending.isEmpty())
        composeMap();
}

void View3DWindow::onTileFailed(const QString &, int z, int x, int y, const QString &)
{
    if (m_tilePending.remove({z, x, y}) && m_tilePending.isEmpty())
        composeMap();                        // tuiles manquantes laissées en gris
}

void View3DWindow::composeMap()
{
    const int nx = m_tx1 - m_tx0 + 1, ny = m_ty1 - m_ty0 + 1;
    QImage img(nx * TILE_PX, ny * TILE_PX, QImage::Format_RGB32);
    img.fill(QColor("#d0d0d0"));
    QPainter p(&img);
    for (int ty = m_ty0; ty <= m_ty1; ++ty)
        for (int tx = m_tx0; tx <= m_tx1; ++tx) {
            const QImage t = m_tiles->cached(m_tileZ, tx, ty);
            if (!t.isNull())
                p.drawImage((tx - m_tx0) * TILE_PX, (ty - m_ty0) * TILE_PX, t);
        }
    p.end();
    const double ts = tileSizeM(m_tileZ);
    const double left = m_tx0 * ts - MERC_HALF - m_xRef;
    const double right = (m_tx1 + 1) * ts - MERC_HALF - m_xRef;
    const double top = MERC_HALF - m_ty0 * ts - m_yRef;
    const double bottom = MERC_HALF - (m_ty1 + 1) * ts - m_yRef;
    // Recadrage sur l'emprise de la scène (bbox + marge) : le sol reste dans
    // la boîte des axes et les graduations ne chevauchent pas la carte
    const double ppm = TILE_PX / ts;                     // pixels par mètre
    const double cx0 = std::max(m_xmin, left), cx1 = std::min(m_xmax, right);
    const double cy0 = std::max(m_ymin, bottom), cy1 = std::min(m_ymax, top);
    const QRect crop(int(std::floor((cx0 - left) * ppm)), int(std::floor((top - cy1) * ppm)),
                     std::max(1, int(std::ceil((cx1 - cx0) * ppm))), std::max(1, int(std::ceil((cy1 - cy0) * ppm))));
    m_mapExt = QRectF(QPointF(cx0, cy0), QPointF(cx1, cy1));   // y croissant vers le nord
    m_rawMap = img.copy(crop);
    applyResolution();
}

void View3DWindow::applyResolution()
{
    if (m_rawMap.isNull())
        return;
    // Rendu « par cellules » comme la version matplotlib (plot_surface),
    // mais chaque cellule est la moyenne de ses pixels (pas un échantillon)
    m_map = m_rawMap.width() > m_resPx || m_rawMap.height() > m_resPx
                ? m_rawMap.scaled(m_resPx, m_resPx, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                : m_rawMap;
    m_canvas->update();
}

// ── Courbes de niveau 3D ─────────────────────────────────────────────

void View3DWindow::launchSrtmFetch()
{
    double xmin = 1e300, xmax = -1e300, ymin = 1e300, ymax = -1e300;
    for (const auto &g : m_gpsList)
        for (int i = 0; i < g->count(); ++i) {
            xmin = std::min(xmin, g->xs[i]); xmax = std::max(xmax, g->xs[i]);
            ymin = std::min(ymin, g->ys[i]); ymax = std::max(ymax, g->ys[i]);
        }
    const double px = (xmax - xmin) * 0.15, py = (ymax - ymin) * 0.15;
    const QPointF sw = nmea::webMercToLatLon(xmin - px, ymin - py);
    const QPointF ne = nmea::webMercToLatLon(xmax + px, ymax + py);
    m_elevFetch->fetch(sw.x(), ne.x(), sw.y(), ne.y(), 60, m_drawId);
}

void View3DWindow::onSrtmReady(const ElevGrid &g, int reqId)
{
    if (reqId != m_drawId || !m_showContours)
        return;
    m_srtm = g;
    buildContours();
}

void View3DWindow::buildContours()
{
    m_contours.clear();
    if (!m_srtm)
        return;
    ElevGrid g = *m_srtm;
    double eMin, eMax;
    if (!g.range(eMin, eMax))
        return;
    // Trous remplacés par la médiane
    QVector<double> valid;
    for (double e : g.elev) if (!std::isnan(e)) valid.append(e);
    std::sort(valid.begin(), valid.end());
    const double med = valid[valid.size() / 2];
    for (double &e : g.elev) if (std::isnan(e)) e = med;

    const int interval = std::max(10, int(std::lround((eMax - eMin) / 12 / 10)) * 10);
    QVector<double> xs, ys;
    for (int j = 0; j < g.nx; ++j) xs.append(nmea::toWebMerc(0, g.lon(j)).x() - m_xRef);
    for (int i = 0; i < g.ny; ++i) ys.append(nmea::toWebMerc(g.lat(i), 0).y() - m_yRef);
    for (int lv = int(std::ceil(eMin / interval)) * interval; lv < int(eMax) + interval; lv += interval) {
        Contour3D c{marchingSquares(xs, ys, g.elev, lv), double(lv), lv % (interval * 4) == 0};
        if (!c.segs.isEmpty())
            m_contours.append(c);
    }
    m_canvas->update();
}

// ── Projection orthographique ────────────────────────────────────────

QVector3D View3DWindow::viewDir() const
{
    const double a = qDegreesToRadians(m_azim), e = qDegreesToRadians(m_elev);
    return QVector3D(float(std::cos(e) * std::cos(a)), float(std::cos(e) * std::sin(a)), float(std::sin(e)));
}

QVector3D View3DWindow::norm(double x, double y, double z) const
{
    // Boîte 4:4:3 comme Axes3D de matplotlib (axes à l'échelle indépendante)
    return QVector3D(float((x - (m_xmin + m_xmax) / 2) / ((m_xmax - m_xmin) / 2)),
                     float((y - (m_ymin + m_ymax) / 2) / ((m_ymax - m_ymin) / 2)),
                     float((z - (m_zmin + m_zmax) / 2) / ((m_zmax - m_zmin) / 2) * 0.75));
}

QPointF View3DWindow::project(double x, double y, double z) const
{
    const QVector3D n = norm(x, y, z);
    const double a = qDegreesToRadians(m_azim), e = qDegreesToRadians(m_elev);
    const QVector3D right(float(-std::sin(a)), float(std::cos(a)), 0);
    const QVector3D up(float(-std::sin(e) * std::cos(a)), float(-std::sin(e) * std::sin(a)), float(std::cos(e)));
    const double scale = std::min(m_canvasW, m_canvasH) * 0.34 * m_zoom;
    return {m_canvasW / 2.0 + QVector3D::dotProduct(n, right) * scale,
            m_canvasH / 2.0 - QVector3D::dotProduct(n, up) * scale};
}

// ══════════════════════════════════════════════════════════════════════
//  Rendu
// ══════════════════════════════════════════════════════════════════════

Canvas3D::Canvas3D(View3DWindow *win) : QWidget(win), m_win(win)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(300, 200);
    setCursor(Qt::OpenHandCursor);
}

void Canvas3D::paintEvent(QPaintEvent *)
{
    View3DWindow &w = *m_win;
    w.m_canvasW = width();
    w.m_canvasH = height();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), BG);
    if (w.m_traces.isEmpty())
        return;

    const QVector3D d = w.viewDir();
    const double xb = d.x() > 0 ? w.m_xmin : w.m_xmax;   // panneaux du fond
    const double yb = d.y() > 0 ? w.m_ymin : w.m_ymax;
    const double xf = d.x() > 0 ? w.m_xmax : w.m_xmin;   // arêtes de devant
    const double yf = d.y() > 0 ? w.m_ymax : w.m_ymin;
    const double z0 = w.m_zmin, z1 = w.m_zmax;
    auto P = [&w](double x, double y, double z) { return w.project(x, y, z); };
    const QVector<double> xt = niceTicks(w.m_xmin, w.m_xmax), yt = niceTicks(w.m_ymin, w.m_ymax),
                          zt = niceTicks(z0, z1);

    // ── Panneaux + grille ────────────────────────────────────────────
    auto pane = [&](QPolygonF poly) {
        p.setPen(QPen(PANE_EDGE, 1));
        p.setBrush(PANE);
        p.drawPolygon(poly);
    };
    pane({P(xb, w.m_ymin, z0), P(xb, w.m_ymax, z0), P(xb, w.m_ymax, z1), P(xb, w.m_ymin, z1)});
    pane({P(w.m_xmin, yb, z0), P(w.m_xmax, yb, z0), P(w.m_xmax, yb, z1), P(w.m_xmin, yb, z1)});
    const bool mapShown = w.m_showMap && !w.m_map.isNull();
    if (!mapShown)
        pane({P(w.m_xmin, w.m_ymin, z0), P(w.m_xmax, w.m_ymin, z0), P(w.m_xmax, w.m_ymax, z0),
              P(w.m_xmin, w.m_ymax, z0)});
    p.setPen(QPen(PANE_EDGE, 0.5));
    for (double x : xt) {
        p.drawLine(P(x, yb, z0), P(x, yb, z1));
        if (!mapShown) p.drawLine(P(x, w.m_ymin, z0), P(x, w.m_ymax, z0));
    }
    for (double y : yt) {
        p.drawLine(P(xb, y, z0), P(xb, y, z1));
        if (!mapShown) p.drawLine(P(w.m_xmin, y, z0), P(w.m_xmax, y, z0));
    }
    for (double z : zt) {
        p.drawLine(P(xb, w.m_ymin, z), P(xb, w.m_ymax, z));
        p.drawLine(P(w.m_xmin, yb, z), P(w.m_xmax, yb, z));
    }

    // ── Fond OSM au sol (projection orthographique → transformation affine)
    if (mapShown) {
        const QImage &img = w.m_map;
        const QRectF &e = w.m_mapExt;
        const QPointF o = P(e.left(), e.bottom(), w.m_zFloor);     // coin nord-ouest (pixel 0,0)
        const QPointF px = P(e.right(), e.bottom(), w.m_zFloor);
        const QPointF py = P(e.left(), e.top(), w.m_zFloor);
        const QTransform t((px.x() - o.x()) / img.width(), (px.y() - o.y()) / img.width(),
                           (py.x() - o.x()) / img.height(), (py.y() - o.y()) / img.height(),
                           o.x(), o.y());
        p.save();
        p.setTransform(t, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(0, 0, img);
        p.restore();
    }

    // ── Courbes de niveau à leur altitude réelle ─────────────────────
    QFont small = font();
    small.setPointSizeF(6.5);
    QVector<QPointF> labelPos;
    for (const auto &c : w.m_contours) {
        p.setPen(QPen(c.major ? QColor(0x5C, 0x3D, 0x0A, 204) : QColor(0x8B, 0x69, 0x14, 128),
                      c.major ? 0.9 : 0.5));
        for (const auto &s : c.segs)
            p.drawLine(P(s[0].x(), s[0].y(), c.level), P(s[1].x(), s[1].y(), c.level));
        if (!c.major)
            continue;
        p.setFont(small);
        for (int k = 0; k < c.segs.size(); k += 25) {
            const QPointF m = P((c.segs[k][0].x() + c.segs[k][1].x()) / 2,
                                (c.segs[k][0].y() + c.segs[k][1].y()) / 2, c.level);
            if (std::any_of(labelPos.begin(), labelPos.end(),
                            [&m](const QPointF &q) { return QLineF(q, m).length() < 90; }))
                continue;
            labelPos.append(m);
            p.setPen(QColor("#d9b36b"));
            p.drawText(m, QStringLiteral("%1 m").arg(c.level, 0, 'f', 0));
        }
    }

    const auto &cmap = w.m_mode == View3DWindow::Mode::Speed ? colors::cmapSpd() : colors::cmapAlt();

    // ── Projection des traces au sol ─────────────────────────────────
    for (const auto &t : w.m_traces) {
        QPolygonF poly;
        for (int i = 0; i < t.xs.size(); ++i)
            poly.append(P(t.xs[i], t.ys[i], w.m_zFloor));
        QColor c = t.color;
        c.setAlphaF(0.65f);
        p.setPen(QPen(c, 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(poly);
    }

    // ── Traces 3D ────────────────────────────────────────────────────
    for (const auto &t : w.m_traces) {
        if (w.m_mode == View3DWindow::Mode::Flat) {
            QPolygonF poly;
            for (int i = 0; i < t.xs.size(); ++i)
                poly.append(P(t.xs[i], t.ys[i], t.zs[i]));
            QColor c = t.color;
            c.setAlphaF(0.9f);
            p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(poly);
        } else {
            for (int i = 0; i + 1 < t.xs.size(); ++i) {
                QColor c = cmap.at((t.vals[i] - w.m_vmin) / (w.m_vmax - w.m_vmin));
                c.setAlphaF(0.9f);
                p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(P(t.xs[i], t.ys[i], t.zs[i]), P(t.xs[i + 1], t.ys[i + 1], t.zs[i + 1]));
            }
        }
        p.setPen(QPen(Qt::white, 1.2));
        p.setBrush(t.color);
        p.drawEllipse(P(t.xs.first(), t.ys.first(), t.zs.first()), 5, 5);
        p.drawRect(QRectF(P(t.xs.last(), t.ys.last(), t.zs.last()) - QPointF(4.5, 4.5), QSizeF(9, 9)));
    }

    // ── Points animés : point 3D, ombre au sol, ligne verticale ──────
    for (const auto &t : w.m_traces) {
        const int i = std::min(w.m_animIndex, int(t.xs.size()) - 1);
        const QPointF top = P(t.xs[i], t.ys[i], t.zs[i]);
        const QPointF ground = P(t.xs[i], t.ys[i], w.m_zFloor);
        QColor c = t.color;
        c.setAlphaF(0.7f);
        p.setPen(QPen(c, 1.2, Qt::DashLine));
        p.drawLine(ground, top);
        c.setAlphaF(0.55f);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(ground, 3.5, 3.5);
        p.setPen(QPen(t.color, 2.5));
        p.setBrush(Qt::white);
        p.drawEllipse(top, 5.5, 5.5);
    }

    // ── Graduations et titres d'axes ─────────────────────────────────
    QFont tick = font();
    tick.setPointSizeF(7.5);
    p.setFont(tick);
    p.setPen(TXT);
    const QPointF center = P((w.m_xmin + w.m_xmax) / 2, (w.m_ymin + w.m_ymax) / 2, z0);
    auto label = [&](const QPointF &at, const QString &text, double push) {
        QPointF dir = at - center;
        const double len = std::hypot(dir.x(), dir.y());
        if (len > 0) dir /= len;
        const QPointF c = at + dir * push;
        const QFontMetricsF fm(p.font());
        p.drawText(QPointF(c.x() - fm.horizontalAdvance(text) / 2, c.y() + fm.ascent() / 2), text);
    };
    for (double x : xt) label(P(x, yf, z0), QString::number(x, 'f', 0), 14);
    for (double y : yt) label(P(xf, y, z0), QString::number(y, 'f', 0), 14);
    const QPointF zAxisDir = P(xf, yb, z0) - P(xb, yb, z0);
    for (double z : zt) {
        const QPointF at = P(xf, yb, z);
        const double len = std::hypot(zAxisDir.x(), zAxisDir.y());
        const QPointF off = len > 0 ? zAxisDir / len * 18 : QPointF(18, 0);
        const QFontMetricsF fm(p.font());
        const QString s = QString::number(z, 'f', 0);
        p.drawText(at + off - QPointF(fm.horizontalAdvance(s) / 2, -fm.ascent() / 2), s);
    }
    QFont axisF = font();
    axisF.setPointSizeF(9);
    p.setFont(axisF);
    label(P((w.m_xmin + w.m_xmax) / 2, yf, z0), QStringLiteral("Est (m)"), 42);
    label(P(xf, (w.m_ymin + w.m_ymax) / 2, z0), QStringLiteral("Nord (m)"), 42);
    {
        const QPointF at = P(xf, yb, (z0 + z1) / 2);
        const double len = std::hypot(zAxisDir.x(), zAxisDir.y());
        const QPointF off = len > 0 ? zAxisDir / len * 48 : QPointF(48, 0);
        p.save();
        p.translate(at + off);
        p.rotate(-90);
        const QFontMetricsF fm(axisF);
        p.drawText(QPointF(-fm.horizontalAdvance("Altitude (m)") / 2, 0), QStringLiteral("Altitude (m)"));
        p.restore();
    }

    // ── Légende ──────────────────────────────────────────────────────
    QFont lf = font();
    lf.setPointSizeF(8);
    p.setFont(lf);
    const QFontMetricsF fm(lf);
    double lw = 0;
    for (const auto &t : w.m_traces) lw = std::max(lw, fm.horizontalAdvance(t.name));
    const double lh = fm.lineSpacing() + 3;
    const QRectF box(10, 10, lw + 40, lh * w.m_traces.size() + 8);
    p.setPen(QPen(PANE_EDGE, 1));
    p.setBrush(QColor(0x1e, 0x2c, 0x3a, 217));
    p.drawRoundedRect(box, 3, 3);
    double y = box.top() + 4 + lh / 2;
    for (const auto &t : w.m_traces) {
        p.setPen(QPen(t.color, 2));
        p.drawLine(QPointF(box.left() + 8, y), QPointF(box.left() + 28, y));
        p.setPen(QColor("#c8d8e8"));
        p.drawText(QPointF(box.left() + 33, y + fm.ascent() / 2 - 1), t.name);
        y += lh;
    }

    // ── Barre de couleurs ────────────────────────────────────────────
    if (w.m_mode != View3DWindow::Mode::Flat) {
        const QRectF bar(width() - 70, height() * 0.22, 14, height() * 0.55);
        QLinearGradient g(bar.bottomLeft(), bar.topLeft());
        for (int k = 0; k <= 10; ++k)
            g.setColorAt(k / 10.0, cmap.at(k / 10.0));
        p.setPen(QPen(PANE_EDGE, 1));
        p.setBrush(g);
        p.drawRect(bar);
        p.setPen(TXT);
        p.setFont(tick);
        for (double v : niceTicks(w.m_vmin, w.m_vmax)) {
            const double yy = bar.bottom() - (v - w.m_vmin) / (w.m_vmax - w.m_vmin) * bar.height();
            p.drawLine(QPointF(bar.right(), yy), QPointF(bar.right() + 3, yy));
            p.drawText(QPointF(bar.right() + 5, yy + 4), QString::number(v, 'f', 0));
        }
        p.save();
        p.translate(bar.left() - 6, bar.center().y());
        p.rotate(-90);
        p.setFont(axisF);
        const QString lbl = w.m_mode == View3DWindow::Mode::Altitude ? QStringLiteral("Altitude (m)")
                                                                     : QStringLiteral("Vitesse (km/h)");
        p.drawText(QPointF(-QFontMetricsF(axisF).horizontalAdvance(lbl) / 2, 0), lbl);
        p.restore();
    }
}

void Canvas3D::mousePressEvent(QMouseEvent *ev)
{
    if (ev->button() != Qt::LeftButton)
        return;
    m_dragging = true;
    m_dragStart = ev->position();
    m_azim0 = m_win->m_azim;
    m_elev0 = m_win->m_elev;
    setCursor(Qt::ClosedHandCursor);
}

void Canvas3D::mouseMoveEvent(QMouseEvent *ev)
{
    if (!m_dragging)
        return;
    const QPointF d = ev->position() - m_dragStart;
    m_win->m_azim = m_azim0 - d.x() * 0.4;
    // La caméra ne passe pas sous le plan horizontal
    m_win->m_elev = std::clamp(m_elev0 + d.y() * 0.4, 0.0, 90.0);
    update();
}

void Canvas3D::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void Canvas3D::wheelEvent(QWheelEvent *ev)
{
    const double steps = ev->angleDelta().y() / 120.0;
    if (steps == 0)
        return;
    m_win->m_zoom = std::clamp(m_win->m_zoom * std::pow(steps > 0 ? 1 / 0.85 : 1 / 1.18, std::abs(steps)),
                               0.2, 20.0);
    update();
}

// ══════════════════════════════════════════════════════════════════════
//  Animation
// ══════════════════════════════════════════════════════════════════════

QWidget *View3DWindow::buildPlayBar()
{
    auto *bar = new QWidget;
    bar->setObjectName("bar3d");
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setStyleSheet(
        "#bar3d { background:#1e2d40; border-top:1px solid #2c3e55; }"
        "QPushButton { background:#2c3e55; color:#cde; border:none; border-radius:4px; padding:3px 10px; font-size:12px; }"
        "QPushButton:hover { background:#3d5a80; }"
        "QPushButton:checked { background:#1a6fbf; color:white; }"
        "QLabel { background:transparent; color:#9ab; font-size:11px; }"
        "QComboBox { background:#2c3e55; color:#cde; border:none; border-radius:4px; padding:2px 6px; font-size:11px; }"
        "QSlider::groove:horizontal { height:4px; background:#2c3e55; border-radius:2px; }"
        "QSlider::sub-page:horizontal { background:#1a6fbf; border-radius:2px; }"
        "QSlider::handle:horizontal { width:12px; height:12px; margin:-4px 0; background:#4fa3e0; border-radius:6px; }");
    bar->setFixedHeight(56);
    auto *outer = new QVBoxLayout(bar);
    outer->setContentsMargins(8, 3, 8, 2);
    outer->setSpacing(2);
    auto *ctrl = new QHBoxLayout;
    ctrl->setSpacing(6);
    auto *btnReset = new QPushButton(QStringLiteral("«"));
    btnReset->setFixedWidth(30);
    btnReset->setToolTip(QStringLiteral("Revenir au début de la trace"));
    connect(btnReset, &QPushButton::clicked, this, &View3DWindow::animReset);
    ctrl->addWidget(btnReset);
    m_animBtn = new QPushButton(QStringLiteral("▶  Animer"));
    m_animBtn->setCheckable(true);
    m_animBtn->setFixedWidth(100);
    m_animBtn->setToolTip(QStringLiteral("Démarrer / mettre en pause l'animation"));
    connect(m_animBtn, &QPushButton::toggled, this, &View3DWindow::animToggle);
    ctrl->addWidget(m_animBtn);
    m_animLbl = new QLabel(QStringLiteral("point — / —"));
    ctrl->addWidget(m_animLbl, 1);
    ctrl->addWidget(new QLabel(QStringLiteral("Vitesse :")));
    auto *speed = new QComboBox;
    speed->addItems({"×1", "×2", "×5", "×10"});
    speed->setFixedWidth(60);
    speed->setToolTip(QStringLiteral("Points avancés par tick de 100 ms"));
    connect(speed, &QComboBox::currentIndexChanged, this,
            [this](int i) { m_animSpeed = QVector<int>{1, 2, 5, 10}.value(i, 1); });
    ctrl->addWidget(speed);
    outer->addLayout(ctrl);
    m_scrubber = new QSlider(Qt::Horizontal);
    m_scrubber->setRange(0, 0);
    m_scrubber->setToolTip(QStringLiteral("Glisser pour se positionner dans la trace"));
    connect(m_scrubber, &QSlider::sliderPressed, this, [this]() {
        m_scrubWasPlaying = m_animPlaying;
        if (m_animPlaying) m_animTimer.stop();
    });
    connect(m_scrubber, &QSlider::valueChanged, this, &View3DWindow::animSeek);
    connect(m_scrubber, &QSlider::sliderReleased, this, [this]() {
        if (m_scrubWasPlaying) m_animTimer.start();
    });
    outer->addWidget(m_scrubber);
    return bar;
}

void View3DWindow::animToggle(bool checked)
{
    if (checked) {
        if (m_animMax == 0) {
            m_animBtn->blockSignals(true);
            m_animBtn->setChecked(false);
            m_animBtn->blockSignals(false);
            return;
        }
        if (m_animIndex >= m_animMax - 1) {      // déjà à la fin : rebobine
            m_animIndex = 0;
            m_scrubber->blockSignals(true);
            m_scrubber->setValue(0);
            m_scrubber->blockSignals(false);
        }
        m_animBtn->setText(QStringLiteral("‖  Pause"));
        m_animPlaying = true;
        m_animTimer.start();
    } else {
        m_animBtn->setText(QStringLiteral("▶  Animer"));
        m_animPlaying = false;
        m_animTimer.stop();
    }
    m_canvas->update();
}

void View3DWindow::animReset()
{
    m_animTimer.stop();
    m_animPlaying = false;
    m_animBtn->blockSignals(true);
    m_animBtn->setChecked(false);
    m_animBtn->setText(QStringLiteral("▶  Animer"));
    m_animBtn->blockSignals(false);
    m_animIndex = 0;
    m_scrubber->blockSignals(true);
    m_scrubber->setValue(0);
    m_scrubber->blockSignals(false);
    if (m_animMax)
        m_animLbl->setText(fmtAnimInfo(0));
    m_canvas->update();
}

void View3DWindow::animTick()
{
    if (m_animMax == 0) {
        m_animTimer.stop();
        return;
    }
    int next = m_animIndex + m_animSpeed;
    if (next >= m_animMax) {
        next = m_animMax - 1;
        m_animTimer.stop();
        m_animPlaying = false;
        m_animBtn->blockSignals(true);
        m_animBtn->setChecked(false);
        m_animBtn->setText(QStringLiteral("▶  Animer"));
        m_animBtn->blockSignals(false);
    }
    m_animIndex = next;
    m_scrubber->blockSignals(true);
    m_scrubber->setValue(next);
    m_scrubber->blockSignals(false);
    m_animLbl->setText(fmtAnimInfo(next));
    m_canvas->update();
}

void View3DWindow::animSeek(int value)
{
    m_animIndex = value;
    m_animLbl->setText(fmtAnimInfo(value));
    m_canvas->update();
}

QString View3DWindow::fmtAnimInfo(int index) const
{
    QStringList parts{QStringLiteral("point %1 / %2").arg(index + 1).arg(m_animMax)};
    if (m_gpsList.isEmpty())
        return parts.first();
    const GpsData &g = *m_gpsList.first();
    const int i = std::min(index, g.count() - 1);
    const double done = g.distances[i];
    parts << QStringLiteral("↑ %1  ↓ %2").arg(nmea::fmtDist(done), nmea::fmtDist(g.totalDist - done));
    if (g.elapsedTimes[i])
        parts << QStringLiteral("Δ ") + nmea::fmtElapsed(*g.elapsedTimes[i]);
    const QString t = g.points[i].time;
    if (t.size() >= 5)
        parts << QStringLiteral("◷ ") + t.left(5);
    return parts.join(QStringLiteral("  │  "));
}
