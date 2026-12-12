// mapwidget.cpp — voir mapwidget.h
#include "mapwidget.h"
#include "colormap.h"
#include "tileloader.h"

#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numeric>

using nmea::toWebMerc;
using nmea::webMercToLatLon;

namespace {
constexpr int    MAX_TILES       = 120;    // garde-fou : tuiles par vue
constexpr int    PLAYBAR_H       = 56;
constexpr double GLIDE_S         = 1.0;    // glissement du marqueur live (s)
constexpr int    FRAME_MS        = 40;     // ~25 images/s
constexpr double MIN_MOVE_M      = 5.0;    // déplacement minimal pour le cap
constexpr double FOLLOW_MARGIN   = 0.2;    // recentre hors des 60 % centraux
constexpr double START_RADIUS_M  = 500;    // vue initiale autour du 1er point live
constexpr double MAX_START_SPAN  = 5000;   // au 1er point, zoome si la vue est plus large
const QString OSM_URL = QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png");

// Boîte de texte arrondie ; anchor = coin de référence selon les drapeaux
QRectF textBox(QPainter &p, const QString &text, QPointF anchor, Qt::Alignment align,
               const QColor &bg, const QColor &border, const QColor &fg,
               double pad = 4, double radius = 4, double borderW = 1.0)
{
    const QFontMetricsF fm(p.font());
    const QStringList lines = text.split('\n');
    double w = 0;
    for (const auto &l : lines)
        w = std::max(w, fm.horizontalAdvance(l));
    const double lh = fm.lineSpacing();
    const double h = lh * lines.size();
    QRectF r(0, 0, w + 2 * pad, h + 2 * pad);
    if (align & Qt::AlignHCenter)      r.moveLeft(anchor.x() - r.width() / 2);
    else if (align & Qt::AlignRight)   r.moveRight(anchor.x());
    else                               r.moveLeft(anchor.x());
    if (align & Qt::AlignVCenter)      r.moveTop(anchor.y() - r.height() / 2);
    else if (align & Qt::AlignBottom)  r.moveBottom(anchor.y());
    else                               r.moveTop(anchor.y());
    p.save();
    p.setPen(border.alpha() ? QPen(border, borderW) : Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(r, radius, radius);
    p.setPen(fg);
    double y = r.top() + pad + fm.ascent();
    for (const auto &l : lines) {
        p.drawText(QPointF(r.left() + pad, y), l);
        y += lh;
    }
    p.restore();
    return r;
}

QColor withAlpha(QColor c, double a) { c.setAlphaF(float(a)); return c; }

double niceStep(double span)
{
    static const double nice[] = {0.001, 0.002, 0.005, 0.01, 0.02, 0.05,
                                  0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 45};
    const double target = span / 5;
    for (double s : nice)
        if (s >= target)
            return s;
    return 45;
}
} // namespace

// ══════════════════════════════════════════════════════════════════════
//  Construction
// ══════════════════════════════════════════════════════════════════════

MapWidget::MapWidget(QWidget *parent)
    : QWidget(parent), m_tiles(new TileLoader(this)), m_elev(new ElevationFetcher(this))
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);
    setMinimumSize(200, 150);

    // OSM refuse les User-Agent génériques : il faut identifier l'application
    m_tiles->setSource(OSM_URL, {{"User-Agent", "GPS-Viewer/1.0"}}, 19);
    connect(m_tiles, &TileLoader::tileReady, this, &MapWidget::onTileReady);
    connect(m_tiles, &TileLoader::tileFailed, this, &MapWidget::onTileFailed);

    auto single = [this](QTimer &t, int ms, auto slot) {
        t.setSingleShot(true);
        t.setInterval(ms);
        connect(&t, &QTimer::timeout, this, slot);
    };
    single(m_tileTimer, 120, &MapWidget::reloadTiles);        // après le dernier cran de molette
    single(m_panTileTimer, 150, &MapWidget::requestTiles);    // au fil du glisser
    single(m_tileWatchdog, 20000, &MapWidget::onTileTimeout); // réseau bloqué
    single(m_contourTimer, 900, &MapWidget::requestContours);
    single(m_measTimer, 200, &MapWidget::measCommitPending);  // distingue clic / double-clic

    m_playTimer.setInterval(100);
    connect(&m_playTimer, &QTimer::timeout, this, &MapWidget::playbackTick);
    m_liveTimer.setInterval(FRAME_MS);
    connect(&m_liveTimer, &QTimer::timeout, this, &MapWidget::liveFrame);

    connect(m_elev, &ElevationFetcher::ready, this, &MapWidget::onContoursReady);
    connect(m_elev, &ElevationFetcher::failed, this, [this](const QString &msg, int) {
        emit tileLoading(false);
        emit measureUpdated(QStringLiteral("Courbes de niveau indisponibles : ") + msg);
    });

    m_playBar = buildPlayBar();
    m_playBar->setVisible(false);
}

MapWidget::~MapWidget() = default;

void MapWidget::shutdown()
{
    m_tiles->shutdown();
    m_elev->shutdown();
}

// ══════════════════════════════════════════════════════════════════════
//  Vue
// ══════════════════════════════════════════════════════════════════════

QPointF MapWidget::toScreen(double x, double y) const
{
    return {width() / 2.0 + (x - m_cx) / m_mpp, height() / 2.0 - (y - m_cy) / m_mpp};
}

QPointF MapWidget::toWorld(const QPointF &p) const
{
    return {m_cx + (p.x() - width() / 2.0) * m_mpp, m_cy - (p.y() - height() / 2.0) * m_mpp};
}

QRectF MapWidget::viewBounds() const
{
    const double w = width() * m_mpp, h = height() * m_mpp;
    return {m_cx - w / 2, m_cy - h / 2, w, h};
}

void MapWidget::fitBounds(double xmin, double xmax, double ymin, double ymax)
{
    m_fitBounds = QRectF(xmin, ymin, xmax - xmin, ymax - ymin);
    m_cx = (xmin + xmax) / 2;
    m_cy = (ymin + ymax) / 2;
    const double w = std::max(1, width()), h = std::max(1, height());
    m_mpp = std::max({(xmax - xmin) / w, (ymax - ymin) / h, 1e-3});
    m_hasView = true;
}

void MapWidget::setCenter(double x, double y)
{
    m_cx = x;
    m_cy = y;
    m_fitBounds.reset();
}

void MapWidget::viewChanged()
{
    m_fitBounds.reset();
}

void MapWidget::resizeEvent(QResizeEvent *)
{
    // Vue demandée par programme (chargement, recentrage…) : on la réajuste
    // à la nouvelle taille, comme matplotlib (aspect « equal », datalim)
    if (m_fitBounds) {
        const QRectF b = *m_fitBounds;
        fitBounds(b.left(), b.right(), b.top(), b.bottom());
        if (m_hasView)
            m_tileTimer.start();
    }
    layoutPlayBar();
}

QRectF MapWidget::tracksBounds(const GpsPtr &g, double marginFrac, double minMargin) const
{
    const auto [xmin, xmax] = std::minmax_element(g->xs.begin(), g->xs.end());
    const auto [ymin, ymax] = std::minmax_element(g->ys.begin(), g->ys.end());
    const double mg = std::max({minMargin, (*xmax - *xmin) * marginFrac, (*ymax - *ymin) * marginFrac});
    return {*xmin - mg, *ymin - mg, *xmax - *xmin + 2 * mg, *ymax - *ymin + 2 * mg};
}

void MapWidget::clearTransientState()
{
    m_measPts.clear();
    m_measDots.clear();
    m_measSegs.clear();
    m_measRubber.reset();
    m_measPending.reset();
    m_measTimer.stop();
    m_cursorIndex = -1;
    m_gotoMarker.reset();
    m_simplCache.clear();
}

// ══════════════════════════════════════════════════════════════════════
//  Traces
// ══════════════════════════════════════════════════════════════════════

void MapWidget::load(const GpsPtr &gps)
{
    clearTransientState();
    m_tracks = {gps};
    m_gps = gps;
    m_filterIdx = -1;
    m_hiddenTracks.clear();
    m_legendRows.clear();
    const QRectF b = tracksBounds(gps, 0.18, 100);
    m_defaultBounds = b;
    fitBounds(b.left(), b.right(), b.top(), b.bottom());
    clearContours();
    requestTiles();
    if (m_contoursEnabled)
        m_contourTimer.start();
    update();
    playbackShow(gps);
}

void MapWidget::addTrack(const GpsPtr &gps)
{
    if (m_tracks.isEmpty() || !m_hasView) {
        load(gps);
        return;
    }
    m_gps = gps;
    m_tracks.append(gps);
    // La vue « Recentrer » englobe la nouvelle trace (la vue courante est conservée)
    const QRectF b = tracksBounds(gps, 0.18, 100);
    m_defaultBounds = m_defaultBounds.isNull() ? b : m_defaultBounds.united(b);
    requestTiles();
    if (m_contoursEnabled)
        m_contourTimer.start();
    update();
    playbackShow(gps);
}

void MapWidget::reset()
{
    m_contourTimer.stop();
    m_elev->cancel();
    clearContours();
    m_tiles->request({});                      // annule les tuiles en attente
    m_missing.clear();
    m_tileErrors.clear();
    m_mosaicZ = -1;
    m_tileWatchdog.stop();
    m_tileTimer.stop();
    m_panTileTimer.stop();
    if (m_loading) {
        m_loading = false;
        emit tileLoading(false);
    }
    m_tileError.clear();
    m_playTimer.stop();
    m_playing = false;
    m_playBar->setVisible(false);
    clearTransientState();
    m_measureMode = false;
    m_tracks.clear();
    m_gps.reset();
    m_filterIdx = -1;
    m_hiddenTracks.clear();
    m_legendRows.clear();
    m_hasView = false;
    m_fitBounds.reset();
    m_defaultBounds = QRectF();
    m_photos.clear();
    m_notes.clear();
    m_liveTimer.stop();
    m_livePts.clear();
    m_liveShown.reset();
    m_gliding = false;
    m_liveActive = false;
    update();
}

void MapWidget::resetView()
{
    if (!m_hasView || m_defaultBounds.isNull())
        return;
    fitBounds(m_defaultBounds.left(), m_defaultBounds.right(),
              m_defaultBounds.top(), m_defaultBounds.bottom());
    reloadTiles();
    update();
}

void MapWidget::gotoLatLon(double lat, double lon, int zoom)
{
    const QPointF c = toWebMerc(lat, lon);
    const double half = 20037508.34 / std::pow(2.0, std::clamp(zoom, 1, 19)) * 4;
    clearTransientState();
    m_gotoMarker = c;
    fitBounds(c.x() - half, c.x() + half, c.y() - half, c.y() + half);
    if (m_tracks.isEmpty())
        m_defaultBounds = QRectF(c.x() - half, c.y() - half, 2 * half, 2 * half);
    clearContours();
    reloadTiles();
    update();
}

void MapWidget::centerOnPhotos()
{
    if (m_photos.isEmpty())
        return;
    double xmin = 1e300, xmax = -1e300, ymin = 1e300, ymax = -1e300;
    for (const auto &e : m_photos) {
        xmin = std::min(xmin, e.xM); xmax = std::max(xmax, e.xM);
        ymin = std::min(ymin, e.yM); ymax = std::max(ymax, e.yM);
    }
    const double mg = std::max({500.0, (xmax - xmin) * 0.35, (ymax - ymin) * 0.35});
    clearTransientState();
    m_tracks.clear();
    m_gps.reset();
    m_filterIdx = -1;
    m_hiddenTracks.clear();
    m_legendRows.clear();
    m_defaultBounds = QRectF(xmin - mg, ymin - mg, xmax - xmin + 2 * mg, ymax - ymin + 2 * mg);
    fitBounds(xmin - mg, xmax + mg, ymin - mg, ymax + mg);
    clearContours();
    requestTiles();
    update();
}

void MapWidget::setTrackFilter(const GpsPtr &gps)
{
    m_filterIdx = gps ? int(m_tracks.indexOf(gps)) : -1;
    // Choisir explicitement une trace la rend visible, même masquée auparavant
    if (gps && m_hiddenTracks.remove(gps))
        emit trackVisibilityChanged();
    update();
}

void MapWidget::toggleTrackVisible(const GpsPtr &gps)
{
    if (!m_tracks.contains(gps))
        return;
    if (!m_hiddenTracks.remove(gps))
        m_hiddenTracks.insert(gps);
    emit trackVisibilityChanged();
    update();
}

bool MapWidget::isTrackDrawn(int i) const
{
    return (m_filterIdx == -1 || i == m_filterIdx) && !m_hiddenTracks.contains(m_tracks[i]);
}

void MapWidget::updateCursor(int index)
{
    m_cursorIndex = index;
    update();
}

void MapWidget::centerOnPoint(int index)
{
    if (!m_gps || index < 0 || index >= m_gps->count())
        return;
    setCenter(m_gps->xs[index], m_gps->ys[index]);
    requestTiles();
    update();
}

void MapWidget::setTrackMode(TrackMode mode)
{
    m_trackMode = mode;
    update();
}

// ── Paramètres ───────────────────────────────────────────────────────

void MapWidget::setShowCursorInfo(bool v) { m_showCursorInfo = v; update(); }
void MapWidget::setTrackLinewidth(double w) { m_trackLinewidth = w; update(); }
void MapWidget::setMapAlpha(double a) { m_mapAlpha = std::clamp(a, 0.0, 1.0); update(); }
void MapWidget::setCursorDotSize(int s) { m_cursorDotSize = s; update(); }

void MapWidget::setPhotoMarkerSize(double zoom, int cross)
{
    m_photoZoom = zoom;
    m_photoCross = cross;
    update();
}

void MapWidget::setTileSource(const QString &url, const QMap<QByteArray, QByteArray> &headers,
                              int maxZoom)
{
    m_tiles->setSource(url, headers, maxZoom);
    m_missing.clear();
    m_tileErrors.clear();
    m_mosaicZ = -1;
    if (m_hasView)
        reloadTiles();
    update();
}

// ══════════════════════════════════════════════════════════════════════
//  Tuiles
// ══════════════════════════════════════════════════════════════════════

int MapWidget::computeZoom() const
{
    // Résolution des tuiles = résolution de l'écran (1 pixel de tuile ≈ 1
    // pixel affiché) : ni flou, ni tuiles en trop
    const double dpr = devicePixelRatioF();
    int z = int(std::ceil(std::log2(tileSizeM(0) * dpr / (TILE_PX * m_mpp)) - 0.25));
    z = std::clamp(z, 2, m_tiles->maxZoom());
    const QRectF v = viewBounds();
    while (z > 2) {
        const TileRange r = tileRange(v.left(), v.right(), v.top(), v.bottom(), z);
        if ((r.x1 - r.x0 + 1) * (r.y1 - r.y0 + 1) <= MAX_TILES)
            break;
        --z;
    }
    return z;
}

void MapWidget::requestTiles()
{
    if (!m_hasView || width() <= 0 || height() <= 0)
        return;
    const int z = computeZoom();
    const QRectF v = viewBounds();
    const TileRange r = tileRange(v.left(), v.right(), v.top(), v.bottom(), z);
    m_mosaicZ = z;
    m_missing.clear();
    m_tileErrors.clear();
    QList<TileId> todo;
    for (int ty = r.y0; ty <= r.y1; ++ty)
        for (int tx = r.x0; tx <= r.x1; ++tx)
            if (m_tiles->cached(z, tx, ty).isNull()) {
                m_missing.insert({z, tx, ty});
                todo.append({z, tx, ty});
            }
    // Du centre de la vue vers les bords
    const double ts = tileSizeM(z);
    const double ctx = (m_cx + MERC_HALF) / ts - 0.5, cty = (MERC_HALF - m_cy) / ts - 0.5;
    std::sort(todo.begin(), todo.end(), [&](const TileId &a, const TileId &b) {
        return std::hypot(a.x - ctx, a.y - cty) < std::hypot(b.x - ctx, b.y - cty);
    });
    m_tileError.clear();
    if (todo.isEmpty()) {
        m_tiles->request({});
        m_tileWatchdog.stop();
        if (m_loading) {
            m_loading = false;
            emit tileLoading(false);
        }
        update();
        return;
    }
    if (!m_loading) {
        m_loading = true;
        emit tileLoading(true);
    }
    m_tileWatchdog.start();
    m_tiles->request(todo);
    update();
}

void MapWidget::reloadTiles()
{
    if (!m_hasView)
        return;
    requestTiles();
    if (m_contoursEnabled)
        m_contourTimer.start();
}

void MapWidget::onTileReady(const QString &src, int z, int x, int y)
{
    if (src != m_tiles->srcKey())
        return;
    if (z == m_mosaicZ && m_missing.remove({z, x, y})) {
        m_tileErrors.remove({z, x, y});
        m_tileWatchdog.start();                // progression : relance le délai de garde
        checkMosaicDone();
    }
    update();
}

void MapWidget::onTileFailed(const QString &src, int z, int x, int y, const QString &msg)
{
    if (src != m_tiles->srcKey() || z != m_mosaicZ || !m_missing.contains({z, x, y}))
        return;
    m_tileErrors.insert({z, x, y}, msg);
    checkMosaicDone();
}

void MapWidget::checkMosaicDone()
{
    if (!m_loading)
        return;
    for (const TileId &t : std::as_const(m_missing))
        if (!m_tileErrors.contains(t))
            return;                            // encore des tuiles en route
    if (!m_tileErrors.isEmpty()) {
        tilesFailed(QStringLiteral("%1 tuile(s) — %2").arg(m_tileErrors.size())
                        .arg(m_tileErrors.constBegin().value()));
        return;
    }
    m_tileWatchdog.stop();
    m_loading = false;
    emit tileLoading(false);
    update();
}

void MapWidget::onTileTimeout()
{
    tilesFailed(QStringLiteral("délai dépassé — vérifier la connexion réseau"));
}

void MapWidget::tilesFailed(const QString &msg)
{
    m_tileWatchdog.stop();
    if (m_loading) {
        m_loading = false;
        emit tileLoading(false);
    }
    m_tileError = QStringLiteral("Tuiles indisponibles : ") + msg;
    update();
}

// ══════════════════════════════════════════════════════════════════════
//  Courbes de niveau
// ══════════════════════════════════════════════════════════════════════

void MapWidget::toggleContours(bool v)
{
    m_contoursEnabled = v;
    if (v) {
        if (m_hasView)
            requestContours();
    } else {
        m_contourTimer.stop();
        ++m_contourReq;
        m_elev->cancel();
        clearContours();
        update();
    }
}

void MapWidget::requestContours()
{
    if (!m_hasView || !m_contoursEnabled)
        return;
    clearContours();
    ++m_contourReq;
    const QRectF v = viewBounds();
    const double dx = v.width() * 0.05, dy = v.height() * 0.05;
    const QPointF sw = webMercToLatLon(v.left() - dx, v.top() - dy);
    const QPointF ne = webMercToLatLon(v.right() + dx, v.bottom() + dy);
    emit tileLoading(true);
    m_elev->fetch(sw.x(), ne.x(), sw.y(), ne.y(), 80, m_contourReq);
}

void MapWidget::clearContours()
{
    m_contours.clear();
}

void MapWidget::onContoursReady(const ElevGrid &g, int reqId)
{
    emit tileLoading(m_loading);
    if (reqId != m_contourReq || !m_contoursEnabled)
        return;
    double eMin, eMax;
    if (!g.range(eMin, eMax))
        return;
    const double range = eMax - eMin;
    const int interval = range < 150 ? 25 : range < 500 ? 50 : 100;
    const int first = int(std::floor(eMin / interval)) * interval;
    const int last  = int(std::ceil(eMax / interval)) * interval + interval;

    QVector<double> xs, ys;
    for (int j = 0; j < g.nx; ++j) xs.append(toWebMerc(0, g.lon(j)).x());
    for (int i = 0; i < g.ny; ++i) ys.append(toWebMerc(g.lat(i), 0).y());

    m_contours.clear();
    for (int level = first; level < last; level += interval) {
        ContourLine cl;
        cl.level = level;
        cl.major = level % (interval * 5) == 0;
        cl.segs = marchingSquares(xs, ys, g.elev, level);
        if (!cl.segs.isEmpty())
            m_contours.append(cl);
    }
    update();
}

// ══════════════════════════════════════════════════════════════════════
//  Dessin
// ══════════════════════════════════════════════════════════════════════

void MapWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    if (!m_hasView) {
        p.fillRect(rect(), QColor("#2b2b2b"));
        QFont f("monospace");
        f.setStyleHint(QFont::Monospace);
        f.setPointSize(13);
        p.setFont(f);
        p.setPen(QColor("#888"));
        p.drawText(rect(), Qt::AlignCenter,
                   QStringLiteral("Ajouter une trace GPS\n(Fichier → Ajouter une trace GPS  ou  Ctrl+O)"));
        return;
    }

    p.fillRect(rect(), m_tileError.isEmpty() ? QColor(Qt::white) : QColor("#d9e8f5"));
    drawTiles(p);
    drawContours(p);
    drawTracks(p);
    if (m_gridVisible)
        drawGrid(p);
    drawMeasure(p);
    drawPhotos(p);
    drawNotes(p);
    drawLive(p);
    if (m_gotoMarker) {
        const QPointF s = toScreen(*m_gotoMarker);
        QPainterPath tri;
        tri.moveTo(s + QPointF(-14, -12));
        tri.lineTo(s + QPointF(14, -12));
        tri.lineTo(s + QPointF(0, 14));
        tri.closeSubpath();
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(QColor("#e74c3c"));
        p.drawPath(tri);
        p.drawEllipse(s, 5, 5);
    }
    drawCursor(p);
    drawLegend(p);
    drawColorbar(p);
    drawOverview(p);
    drawStatusText(p);
}

void MapWidget::drawTiles(QPainter &p)
{
    const int z = computeZoom();
    const QRectF v = viewBounds();
    const TileRange r = tileRange(v.left(), v.right(), v.top(), v.bottom(), z);
    const double ts = tileSizeM(z);
    p.save();
    p.setOpacity(m_mapAlpha);
    for (int ty = r.y0; ty <= r.y1; ++ty) {
        for (int tx = r.x0; tx <= r.x1; ++tx) {
            const QPointF tl = toScreen(tx * ts - MERC_HALF, MERC_HALF - ty * ts);
            const QPointF br = toScreen((tx + 1) * ts - MERC_HALF, MERC_HALF - (ty + 1) * ts);
            // bords arrondis au pixel : pas de jointures visibles entre tuiles
            const QRectF target(QPointF(std::round(tl.x()), std::round(tl.y())),
                                QPointF(std::round(br.x()), std::round(br.y())));
            QImage img = m_tiles->cached(z, tx, ty);
            if (!img.isNull()) {
                p.drawImage(target, img);
                continue;
            }
            // Tuile pas encore là : agrandit un niveau moins détaillé déjà en
            // mémoire (la vue précédente reste visible pendant le chargement)
            for (int dz = 1; dz <= 6 && z - dz >= 0; ++dz) {
                const int part = TILE_PX >> dz;
                if (part < 2)
                    break;
                img = m_tiles->cached(z - dz, tx >> dz, ty >> dz);
                if (img.isNull())
                    continue;
                const QRectF src((tx - ((tx >> dz) << dz)) * part, (ty - ((ty >> dz) << dz)) * part,
                                 part, part);
                p.drawImage(target, img, src);
                break;
            }
        }
    }
    p.restore();
}

void MapWidget::drawContours(QPainter &p)
{
    if (m_contours.isEmpty())
        return;
    p.save();
    QVector<QPointF> labelPos;
    QFont f = p.font();
    f.setPointSizeF(6.5);
    p.setFont(f);
    for (const auto &cl : m_contours) {
        p.setPen(QPen(cl.major ? withAlpha(QColor("#5C3D0A"), 0.75) : withAlpha(QColor("#8B6914"), 0.55),
                      cl.major ? 1.1 : 0.6));
        QVector<QLineF> lines;
        lines.reserve(cl.segs.size());
        for (const auto &s : cl.segs)
            lines.append(QLineF(toScreen(s[0]), toScreen(s[1])));
        p.drawLines(lines);
        if (!cl.major)
            continue;
        // Étiquettes « 500 m » espacées d'au moins 140 px
        for (int k = 0; k < lines.size(); k += 7) {
            const QPointF mid = lines[k].center();
            if (!rect().contains(mid.toPoint()))
                continue;
            bool clash = false;
            for (const auto &q : labelPos)
                if (QLineF(q, mid).length() < 140) { clash = true; break; }
            if (clash)
                continue;
            labelPos.append(mid);
            textBox(p, QStringLiteral("%1 m").arg(cl.level), mid, Qt::AlignCenter,
                    withAlpha(Qt::white, 0.6), Qt::transparent, QColor("#3E2800"), 1, 2);
        }
    }
    p.restore();
}

const QVector<int> &MapWidget::simplified(int i)
{
    const GpsData *g = m_tracks[i].get();
    auto it = m_simplCache.find(g);
    if (it != m_simplCache.end() && it->first == m_mpp)
        return it->second;
    QVector<int> idx;
    if (g->count() < 500) {
        idx.resize(g->count());
        std::iota(idx.begin(), idx.end(), 0);
    } else {
        // Douglas-Peucker, tolérance ≈ 1,5 pixel
        const QVector<bool> mask = nmea::douglasPeuckerMask(g->xs, g->ys, m_mpp * 1.5);
        for (int k = 0; k < mask.size(); ++k)
            if (mask[k]) idx.append(k);
    }
    m_simplCache.insert(g, {m_mpp, idx});
    return m_simplCache[g].second;
}

QVector<double> MapWidget::modeValues(const GpsData &g) const
{
    QVector<double> v;
    v.reserve(g.count());
    for (int i = 0; i < g.count(); ++i) {
        const auto &o = m_trackMode == TrackMode::Altitude ? g.alts[i] : g.speeds[i];
        v.append(o.value_or(0.0));
    }
    return v;
}

void MapWidget::drawTracks(QPainter &p)
{
    p.save();
    for (int i = 0; i < m_tracks.size(); ++i) {
        if (!isTrackDrawn(i))
            continue;
        const GpsData &g = *m_tracks[i];
        const QColor color = colors::track(i);
        const QVector<int> &idx = simplified(i);
        if (m_trackMode == TrackMode::Flat) {
            QPolygonF poly;
            poly.reserve(idx.size());
            for (int k : idx)
                poly.append(toScreen(g.xs[k], g.ys[k]));
            p.setPen(QPen(color, m_trackLinewidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(poly);
        } else {
            const QVector<double> vals = modeValues(g);
            double vmin = 1e300, vmax = -1e300;
            for (int k : idx) { vmin = std::min(vmin, vals[k]); vmax = std::max(vmax, vals[k]); }
            if (vmin == vmax) vmax = vmin + 1;
            const auto &cmap = m_trackMode == TrackMode::Altitude ? colors::cmapAlt() : colors::cmapSpd();
            for (int s = 0; s + 1 < idx.size(); ++s) {
                const int a = idx[s], b = idx[s + 1];
                const double t = ((vals[a] + vals[b]) / 2 - vmin) / (vmax - vmin);
                p.setPen(QPen(cmap.at(t), m_trackLinewidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawLine(toScreen(g.xs[a], g.ys[a]), toScreen(g.xs[b], g.ys[b]));
            }
        }
    }
    // Marqueurs départ (cercle) / arrivée (carré)
    for (int i = 0; i < m_tracks.size(); ++i) {
        if (!isTrackDrawn(i))
            continue;
        const GpsData &g = *m_tracks[i];
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(colors::track(i));
        p.drawEllipse(toScreen(g.xs.first(), g.ys.first()), 7.5, 7.5);
        const QPointF e = toScreen(g.xs.last(), g.ys.last());
        p.drawRect(QRectF(e.x() - 6.5, e.y() - 6.5, 13, 13));
    }
    p.restore();
}

void MapWidget::drawGrid(QPainter &p)
{
    const QRectF v = viewBounds();
    const QPointF sw = webMercToLatLon(v.left(), v.top());
    const QPointF ne = webMercToLatLon(v.right(), v.bottom());
    const double latS = sw.x(), lonW = sw.y(), latN = ne.x(), lonE = ne.y();
    const double stepLat = niceStep(latN - latS), stepLon = niceStep(lonE - lonW);
    p.save();
    p.setPen(QPen(withAlpha(QColor("#444"), 0.55), 0.8, Qt::DashLine));
    QFont f = p.font();
    f.setPointSizeF(7);
    p.setFont(f);
    for (double lat = std::ceil(latS / stepLat) * stepLat; lat <= latN + stepLat * 0.01; lat += stepLat) {
        const QPointF a = toScreen(toWebMerc(lat, lonW)), b = toScreen(toWebMerc(lat, lonE));
        p.setPen(QPen(withAlpha(QColor("#444"), 0.55), 0.8, Qt::DashLine));
        p.drawLine(a, b);
        textBox(p, QString::number(lat, 'g', 4) + "°N", QPointF(width() * 0.005, a.y()),
                Qt::AlignLeft | Qt::AlignVCenter, withAlpha(Qt::white, 0.6), Qt::transparent,
                QColor("#333"), 1, 0);
    }
    for (double lon = std::ceil(lonW / stepLon) * stepLon; lon <= lonE + stepLon * 0.01; lon += stepLon) {
        const QPointF a = toScreen(toWebMerc(latS, lon)), b = toScreen(toWebMerc(latN, lon));
        p.setPen(QPen(withAlpha(QColor("#444"), 0.55), 0.8, Qt::DashLine));
        p.drawLine(a, b);
        p.save();
        p.translate(a.x(), height() * 0.995 - (m_playBar->isVisible() ? PLAYBAR_H : 0));
        p.rotate(-90);
        textBox(p, QString::number(lon, 'g', 4) + "°E", QPointF(0, 0),
                Qt::AlignLeft | Qt::AlignVCenter, withAlpha(Qt::white, 0.6), Qt::transparent,
                QColor("#333"), 1, 0);
        p.restore();
    }
    p.restore();
}

void MapWidget::drawMeasure(QPainter &p)
{
    p.save();
    const QColor orange("#e67e22");
    QFont f = p.font();
    f.setPointSizeF(8);
    p.setFont(f);
    for (const auto &s : m_measSegs) {
        p.setPen(QPen(orange, 1.8, Qt::DashLine));
        p.drawLine(toScreen(s.a), toScreen(s.b));
    }
    for (const auto &d : m_measDots) {
        p.setPen(QPen(Qt::white, 1.5));
        p.setBrush(orange);
        p.drawEllipse(toScreen(d), 6, 6);
    }
    for (const auto &s : m_measSegs)
        textBox(p, s.label, (toScreen(s.a) + toScreen(s.b)) / 2, Qt::AlignCenter,
                withAlpha(QColor("#fff8dc"), 0.92), orange, QColor("#222"), 3, 4, 0.8);
    if (m_measRubber && !m_measPts.isEmpty()) {
        const QPointF a = toScreen(m_measPts.last()), b = toScreen(*m_measRubber);
        p.setPen(QPen(withAlpha(orange, 0.75), 1.3, Qt::DotLine));
        p.drawLine(a, b);
        textBox(p, "  " + nmea::fmtMeasure(measDistM(m_measPts.last(), *m_measRubber)), b,
                Qt::AlignLeft | Qt::AlignBottom, withAlpha(Qt::white, 0.78), Qt::transparent,
                QColor("#c0392b"), 2, 3);
    }
    p.restore();
}

void MapWidget::drawEye(QPainter &p, const PhotoEntry &e)
{
    // Rayon : 3,5 % de la largeur de la vue
    const double R = width() * 0.035;
    const double th = qDegreesToRadians(*e.angle);
    const QPointF c = toScreen(e.xM, e.yM);
    p.setPen(QPen(QColor("#3498db"), 1.6, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, R, R);
    const QPointF eye(c.x() + R * std::cos(th), c.y() - R * std::sin(th));
    const double rEye = R * 0.22;
    p.setPen(QPen(QColor("#2c3e50"), 1.4));
    p.setBrush(Qt::white);
    p.drawEllipse(eye, rEye, rEye);
    // Pupille décalée vers la croix (l'œil regarde la photo)
    const QPointF d = c - eye;
    const double dist = std::hypot(d.x(), d.y());
    const QPointF pupil = dist > 0 ? eye + d / dist * rEye * 0.42 : eye;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#1a252f"));
    p.drawEllipse(pupil, rEye * 0.44, rEye * 0.44);
    p.setBrush(Qt::white);
    p.drawEllipse(pupil + QPointF(rEye * 0.14, -rEye * 0.14), rEye * 0.13, rEye * 0.13);
}

void MapWidget::drawPhotos(QPainter &p)
{
    m_photoThumbRects.resize(m_photos.size());
    p.save();
    const QColor red("#e74c3c");
    for (int i = 0; i < m_photos.size(); ++i) {
        const PhotoEntry &e = m_photos[i];
        if (e.angle)
            drawEye(p, e);
        const QPointF c = toScreen(e.xM, e.yM);
        const double h = m_photoCross / 2.0;
        p.setPen(QPen(red, 2.5));
        p.drawLine(c + QPointF(-h, 0), c + QPointF(h, 0));
        p.drawLine(c + QPointF(0, -h), c + QPointF(0, h));
        m_photoThumbRects[i] = QRectF();
        if (e.thumb.isNull())
            continue;
        // Miniature au-dessus du point, reliée par une flèche
        const QSizeF sz = QSizeF(e.thumb.size()) * m_photoZoom * 1.25;
        const QPointF boxCenter = c + QPointF(0, -76);
        QRectF box(boxCenter.x() - sz.width() / 2 - 4, boxCenter.y() - sz.height() / 2 - 4,
                   sz.width() + 8, sz.height() + 8);
        const QPointF tip = c + QPointF(0, -3);
        if (box.bottom() < tip.y()) {
            p.setPen(QPen(red, 1.5));
            p.drawLine(QPointF(c.x(), box.bottom()), tip);
            p.drawLine(tip, tip + QPointF(-4, -7));
            p.drawLine(tip, tip + QPointF(4, -7));
        }
        p.setPen(QPen(red, 1.5));
        p.setBrush(withAlpha(Qt::white, 0.92));
        p.drawRect(box);
        p.drawImage(box.adjusted(4, 4, -4, -4), e.thumb);
        m_photoThumbRects[i] = box;
    }
    p.restore();
}

void MapWidget::drawNotes(QPainter &p)
{
    p.save();
    for (const auto &n : m_notes) {
        const QPointF c = toScreen(n.xM, n.yM);
        p.setPen(QPen(QColor("#c07d10"), 1.5));
        p.setBrush(QColor("#f39c12"));
        p.drawEllipse(c, 9, 9);
        QFont f = p.font();
        f.setPointSizeF(8);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRectF(c.x() - 9, c.y() - 9, 18, 18), Qt::AlignCenter, QStringLiteral("♣"));
        const QString shortT = n.titre.size() > 22 ? n.titre.left(22) + "…" : n.titre;
        textBox(p, shortT.isEmpty() ? QStringLiteral("(sans titre)") : shortT, c + QPointF(0, -21),
                Qt::AlignHCenter | Qt::AlignBottom, withAlpha(QColor("#fffde7"), 0.92),
                QColor("#f39c12"), QColor("#333"), 3, 4);
    }
    p.restore();
}

void MapWidget::drawCursor(QPainter &p)
{
    if (!m_gps || m_cursorIndex < 0 || m_cursorIndex >= m_gps->count() || isTrackHidden(m_gps))
        return;
    const int i = m_cursorIndex;
    const QPointF s = toScreen(m_gps->xs[i], m_gps->ys[i]);
    p.save();
    p.setPen(QPen(Qt::white, 1.5));
    p.setBrush(colors::CURSOR);
    const double r = m_cursorDotSize / 2.0 + 1;
    p.drawEllipse(s, r, r);
    if (m_showCursorInfo) {
        const double dist = m_gps->distances[i];
        QStringList lines{QStringLiteral("↑ ") + nmea::fmtDist(dist),
                          QStringLiteral("↓ ") + nmea::fmtDist(m_gps->totalDist - dist)};
        if (const auto el = m_gps->elapsedTimes[i])
            lines << QStringLiteral("Δ ") + nmea::fmtElapsed(*el);
        const QStringList parts = QString(m_gps->points[i].time).replace(" UTC", "").split(':');
        if (parts.size() >= 2)
            lines << QStringLiteral("◷ %1:%2").arg(parts[0], parts[1]);
        QFont f = p.font();
        f.setPointSizeF(8.5);
        p.setFont(f);
        textBox(p, lines.join('\n'), s + QPointF(19, -11), Qt::AlignLeft | Qt::AlignBottom,
                withAlpha(QColor("#1a2535"), 0.92), colors::CURSOR, Qt::white, 5, 5);
    }
    p.restore();
}

QPointF MapWidget::livePos() const
{
    return m_liveShown ? *m_liveShown : (m_livePts.isEmpty() ? QPointF() : m_livePts.last());
}

void MapWidget::drawLive(QPainter &p)
{
    if (!m_liveActive || m_livePts.isEmpty())
        return;
    p.save();
    const QPointF pos = livePos();
    QPolygonF poly;
    const int n = m_livePts.size();
    for (int k = 0; k < n - (m_gliding ? 1 : 0); ++k)
        poly.append(toScreen(m_livePts[k]));
    if (m_gliding)
        poly.append(toScreen(pos));            // la trace s'allonge avec le marqueur
    p.setPen(QPen(m_liveColor, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(poly);

    const QPointF s = toScreen(pos);
    p.setPen(QPen(Qt::white, 2));
    p.setBrush(m_liveColor);
    if (m_liveHeading) {
        // Flèche orientée dans le sens de la marche
        static const QPointF arrow[] = {{0, 1}, {0.62, -0.75}, {0, -0.35}, {-0.62, -0.75}};
        const double th = qDegreesToRadians(*m_liveHeading - 90);
        const double sz = 14;
        QPolygonF poly2;
        for (const QPointF &u : arrow) {
            const double rx = u.x() * std::cos(th) - u.y() * std::sin(th);
            const double ry = u.x() * std::sin(th) + u.y() * std::cos(th);
            poly2.append(s + QPointF(rx, -ry) * sz);
        }
        p.drawPolygon(poly2);
    } else {
        p.drawEllipse(s, 9, 9);
    }
    if (!m_liveLabel.isEmpty()) {
        QFont f = p.font();
        f.setPointSizeF(8);
        p.setFont(f);
        textBox(p, m_liveLabel, s + QPointF(18, -16), Qt::AlignLeft | Qt::AlignBottom,
                withAlpha(Qt::white, 0.88), m_liveColor, QColor("#222"), 3, 4, 0.8);
    }
    p.restore();
}

void MapWidget::drawLegend(QPainter &p)
{
    m_legendRows.clear();
    const bool showTracks = m_filterIdx == -1 && m_tracks.size() > 1;
    if (!showTracks && !m_liveActive)
        return;
    struct Entry { QColor color; QString label; int track; };   // track -1 = LoRa Live
    QVector<Entry> entries;
    if (showTracks || m_liveActive)
        for (int i = 0; i < m_tracks.size(); ++i)
            if (m_filterIdx == -1 || i == m_filterIdx)
                entries.append({colors::track(i), m_tracks[i]->filename, i});
    if (m_liveActive)
        entries.append({m_liveColor, QStringLiteral("◎ LoRa Live"), -1});
    if (entries.isEmpty())
        return;
    p.save();
    QFont f = p.font();
    f.setPointSizeF(9);
    p.setFont(f);
    const QFontMetricsF fm(f);
    double w = 0;
    for (const auto &e : entries)
        w = std::max(w, fm.horizontalAdvance(e.label));
    const double lh = fm.lineSpacing() + 4;
    const QRectF box(8, 8, w + 46, lh * entries.size() + 8);
    p.setPen(QPen(QColor("#cccccc"), 1));
    p.setBrush(withAlpha(Qt::white, 0.85));
    p.drawRoundedRect(box, 4, 4);
    double y = box.top() + 4 + lh / 2;
    for (const auto &e : entries) {
        const bool hidden = e.track >= 0 && isTrackHidden(m_tracks[e.track]);
        if (e.track >= 0)
            m_legendRows.append({QRectF(box.left(), y - lh / 2, box.width(), lh), e.track});
        if (e.track < 0) {
            p.setPen(QPen(e.color, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(box.left() + 8, y), QPointF(box.left() + 30, y));
        } else {
            // Trace masquée : pastille vide et nom grisé
            p.setPen(hidden ? QPen(withAlpha(e.color, 0.6), 1.5) : QPen(Qt::white, 1.5));
            p.setBrush(hidden ? QBrush(Qt::NoBrush) : QBrush(e.color));
            p.drawEllipse(QPointF(box.left() + 19, y), 5.5, 5.5);
        }
        p.setPen(QColor(hidden ? "#aaa" : "#222"));
        p.drawText(QPointF(box.left() + 38, y + fm.ascent() / 2 - 1), e.label);
        y += lh;
    }
    p.restore();
}

int MapWidget::legendTrackAt(const QPointF &pos) const
{
    for (const auto &row : m_legendRows)
        if (row.rect.contains(pos))
            return row.track;
    return -1;
}

// Main pointée sur les noms cliquables de la légende, curseur du mode sinon
void MapWidget::updateHoverCursor(const QPointF &pos)
{
    const bool hover = !m_panStart && legendTrackAt(pos) >= 0;
    if (hover)
        setCursor(Qt::PointingHandCursor);
    else if (m_legendHover)
        setCursor(m_measureMode || m_photoMode || m_noteMode ? Qt::CrossCursor : Qt::OpenHandCursor);
    m_legendHover = hover;
}

void MapWidget::drawColorbar(QPainter &p)
{
    if (m_trackMode == TrackMode::Flat || m_tracks.isEmpty())
        return;
    const GpsPtr g = m_gps ? m_gps : m_tracks.first();
    const QVector<double> vals = modeValues(*g);
    double vmin = *std::min_element(vals.begin(), vals.end());
    double vmax = *std::max_element(vals.begin(), vals.end());
    if (vmin == vmax) vmax = vmin + 1;
    const auto &cmap = m_trackMode == TrackMode::Altitude ? colors::cmapAlt() : colors::cmapSpd();
    const QString label = m_trackMode == TrackMode::Altitude ? QStringLiteral("Alt (m)")
                                                             : QStringLiteral("Vit (km/h)");
    const QRectF bar(width() * 0.015, height() * 0.52, std::max(10.0, width() * 0.018), height() * 0.30);
    p.save();
    QLinearGradient grad(bar.bottomLeft(), bar.topLeft());
    for (int k = 0; k <= 10; ++k)
        grad.setColorAt(k / 10.0, cmap.at(k / 10.0));
    p.setPen(QPen(QColor("#888"), 1));
    p.setBrush(grad);
    p.drawRect(bar);
    QFont f = p.font();
    f.setPointSizeF(7);
    p.setFont(f);
    // Graduations « rondes »
    const double raw = (vmax - vmin) / 5;
    const double mag = std::pow(10, std::floor(std::log10(raw)));
    double step = mag;
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (m * mag >= raw) { step = m * mag; break; }
    for (double v = std::ceil(vmin / step) * step; v <= vmax + 1e-9; v += step) {
        const double y = bar.bottom() - (v - vmin) / (vmax - vmin) * bar.height();
        p.setPen(QColor("#888"));
        p.drawLine(QPointF(bar.right(), y), QPointF(bar.right() + 3, y));
        textBox(p, QString::number(v, 'f', step < 1 ? 1 : 0), QPointF(bar.right() + 5, y),
                Qt::AlignLeft | Qt::AlignVCenter, withAlpha(Qt::white, 0.6), Qt::transparent,
                QColor("#555"), 1, 2);
    }
    p.translate(bar.left() - 4, bar.center().y());
    p.rotate(-90);
    textBox(p, label, QPointF(0, 0), Qt::AlignHCenter | Qt::AlignBottom, withAlpha(Qt::white, 0.6),
            Qt::transparent, QColor("#555"), 1, 2);
    p.restore();
}

void MapWidget::drawOverview(QPainter &p)
{
    if (!m_ovVisible || !m_gps)
        return;
    const double bottom = height() - (m_playBar->isVisible() ? PLAYBAR_H : 0) - height() * 0.02;
    const QRectF inset(width() * 0.72, bottom - height() * 0.22, width() * 0.265, height() * 0.22);
    const QRectF tb = tracksBounds(m_gps, 0.06, 100);
    const double scale = std::max(tb.width() / inset.width(), tb.height() / inset.height());
    const QPointF tc = tb.center();
    auto map = [&](double x, double y) {
        return QPointF(inset.center().x() + (x - tc.x()) / scale, inset.center().y() - (y - tc.y()) / scale);
    };
    p.save();
    p.setPen(QPen(QColor("#aaa"), 0.8));
    p.setBrush(withAlpha(QColor("#f5f5f5"), 0.82));
    p.drawRect(inset);
    p.setClipRect(inset);
    QPolygonF poly;
    for (int k = 0; k < m_gps->count(); ++k)
        poly.append(map(m_gps->xs[k], m_gps->ys[k]));
    p.setPen(QPen(QColor("#7f8c8d"), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPolyline(poly);
    p.setPen(Qt::NoPen);
    p.setBrush(colors::START);
    p.drawEllipse(poly.first(), 3, 3);
    p.setBrush(colors::END);
    p.drawRect(QRectF(poly.last() - QPointF(3, 3), QSizeF(6, 6)));
    const QRectF v = viewBounds();
    const QRectF vr = QRectF(map(v.left(), v.bottom()), map(v.right(), v.top()));
    p.setPen(QPen(QColor("#e74c3c"), 1.2));
    p.setBrush(withAlpha(QColor("#e74c3c"), 0.18));
    p.drawRect(vr);
    p.restore();
}

void MapWidget::drawStatusText(QPainter &p)
{
    const double bottom = height() - (m_playBar->isVisible() ? PLAYBAR_H : 0) - 6;
    p.save();
    if (m_loading) {
        QFont f("monospace");
        f.setStyleHint(QFont::Monospace);
        f.setPointSizeF(9);
        p.setFont(f);
        textBox(p, QStringLiteral("Chargement des tuiles…"), QPointF(width() / 2.0, bottom),
                Qt::AlignHCenter | Qt::AlignBottom, withAlpha(Qt::white, 0.75), Qt::transparent,
                QColor("#555"), 3, 4);
    } else if (!m_tileError.isEmpty()) {
        QFont f = p.font();
        f.setPointSizeF(8);
        p.setFont(f);
        textBox(p, m_tileError, QPointF(width() / 2.0, bottom), Qt::AlignHCenter | Qt::AlignBottom,
                withAlpha(Qt::white, 0.6), Qt::transparent, QColor("#cc0000"), 2, 3);
    }
    p.restore();
}

// ══════════════════════════════════════════════════════════════════════
//  Interaction souris / clavier
// ══════════════════════════════════════════════════════════════════════

void MapWidget::wheelEvent(QWheelEvent *ev)
{
    if (!m_hasView)
        return;
    const double steps = ev->angleDelta().y() / 120.0;
    if (steps == 0)
        return;
    const double factor = std::pow(steps > 0 ? 0.65 : 1.55, std::abs(steps));
    const QPointF pos = ev->position();
    const QPointF w = toWorld(pos);
    m_mpp = std::clamp(m_mpp * factor, 0.005, 200000.0);
    m_cx = w.x() - (pos.x() - width() / 2.0) * m_mpp;
    m_cy = w.y() + (pos.y() - height() / 2.0) * m_mpp;
    viewChanged();
    if (m_contoursEnabled) {
        ++m_contourReq;                        // invalide tout calcul en cours
        clearContours();
    }
    update();
    m_tileTimer.start();                       // tuiles 120 ms après le dernier cran
}

void MapWidget::mousePressEvent(QMouseEvent *ev)
{
    if (ev->button() != Qt::LeftButton || !m_hasView)
        return;
    const int track = legendTrackAt(ev->position());
    if (track >= 0) {
        toggleTrackVisible(m_tracks[track]);
        return;
    }
    const QPointF w = toWorld(ev->position());
    if (m_photoMode) {
        emit photoRequested(w.x(), w.y());
        return;
    }
    if (m_noteMode) {
        emit noteRequested(w.x(), w.y());
        return;
    }
    if (m_measureMode) {
        // Simple clic : mis en attente 200 ms (un double-clic l'annule)
        m_measPending = w;
        m_measTimer.start();
        return;
    }
    const int note = findNoteAt(ev->position());
    if (note >= 0) {
        emit noteClicked(note);
        return;
    }
    const int photo = findPhotoAt(ev->position(), true);
    if (photo >= 0) {
        emit photoClicked(photo);
        return;
    }
    m_panStart = ev->position();
    m_panCenter = QPointF(m_cx, m_cy);
    setCursor(Qt::ClosedHandCursor);
}

void MapWidget::mouseDoubleClickEvent(QMouseEvent *ev)
{
    if (ev->button() == Qt::LeftButton && legendTrackAt(ev->position()) >= 0) {
        mousePressEvent(ev);                   // clics rapprochés : chacun bascule la trace
        return;
    }
    if (ev->button() == Qt::LeftButton && m_measureMode) {
        m_measTimer.stop();
        m_measPending.reset();
        measFinalize();
    }
}

void MapWidget::mouseMoveEvent(QMouseEvent *ev)
{
    const QPointF pos = ev->position();
    if (!m_panStart)
        updateHoverCursor(pos);
    if (m_measureMode) {
        if (!m_measPts.isEmpty() && m_hasView) {
            m_measRubber = toWorld(pos);
            update();
        }
        return;
    }
    if (!hasFocus())
        setFocus();                            // touches P/N/V/W/X sans clic préalable
    if (!m_photoMode)
        m_hoveredPhoto = findPhotoAt(pos, false);
    if (!m_panStart || !m_hasView)
        return;
    const QPointF d = pos - *m_panStart;
    m_cx = m_panCenter.x() - d.x() * m_mpp;
    m_cy = m_panCenter.y() + d.y() * m_mpp;
    viewChanged();
    update();
    if (!m_panTileTimer.isActive())
        m_panTileTimer.start();                // tuiles au fil du glisser
}

void MapWidget::mouseReleaseEvent(QMouseEvent *ev)
{
    if (ev->button() != Qt::LeftButton || !m_panStart)
        return;
    const bool moved = QPointF(m_cx, m_cy) != m_panCenter;
    m_panStart.reset();
    if (!m_photoMode && !m_noteMode && !m_measureMode)
        setCursor(Qt::OpenHandCursor);
    if (!moved)
        return;
    liveUserPanned();
    if (m_contoursEnabled) {
        ++m_contourReq;
        clearContours();
    }
    reloadTiles();
}

void MapWidget::leaveEvent(QEvent *)
{
    m_hoveredPhoto = -1;
}

void MapWidget::keyPressEvent(QKeyEvent *ev)
{
    if (ev->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        QWidget::keyPressEvent(ev);
        return;
    }
    switch (ev->key()) {
    case Qt::Key_Escape:
        if (m_measureMode)      emit measureModeCancelled();
        else if (m_photoMode)   emit photoModeChanged(false);
        else if (m_noteMode)    emit noteModeChanged(false);
        break;
    case Qt::Key_P: emit photoModeChanged(!m_photoMode); break;
    case Qt::Key_N: emit noteModeChanged(!m_noteMode); break;
    case Qt::Key_V: case Qt::Key_W: case Qt::Key_X: handleEyeKey(ev->key()); break;
    default: QWidget::keyPressEvent(ev);
    }
}

// ══════════════════════════════════════════════════════════════════════
//  Grille / miniature
// ══════════════════════════════════════════════════════════════════════

void MapWidget::toggleGrid(bool v) { m_gridVisible = v; update(); }
void MapWidget::toggleOverview(bool v) { m_ovVisible = v; update(); }

// ══════════════════════════════════════════════════════════════════════
//  Mesure de distance
// ══════════════════════════════════════════════════════════════════════

void MapWidget::setMeasureMode(bool active)
{
    m_measureMode = active;
    m_measTimer.stop();
    m_measPending.reset();
    m_measPts.clear();
    m_measDots.clear();
    m_measSegs.clear();
    m_measRubber.reset();
    if (active) {
        setCursor(Qt::CrossCursor);
        emit measureUpdated(QStringLiteral("Mesure : cliquez pour placer le point A  •  Échap pour annuler"));
    } else {
        setCursor(Qt::OpenHandCursor);
        emit measureUpdated(QString());
    }
    update();
}

double MapWidget::measDistM(const QPointF &a, const QPointF &b)
{
    const QPointF la = webMercToLatLon(a.x(), a.y()), lb = webMercToLatLon(b.x(), b.y());
    return nmea::haversineM(la.x(), la.y(), lb.x(), lb.y());
}

void MapWidget::measCommitPending()
{
    if (m_measPending) {
        const QPointF w = *m_measPending;
        m_measPending.reset();
        measAddPoint(w);
    }
}

void MapWidget::measAddPoint(const QPointF &w)
{
    m_measRubber.reset();
    m_measDots.append(w);
    if (!m_measPts.isEmpty()) {
        const QPointF prev = m_measPts.last();
        const double seg = measDistM(prev, w);
        double total = seg;
        for (int i = 0; i + 1 < m_measPts.size(); ++i)
            total += measDistM(m_measPts[i], m_measPts[i + 1]);
        QString txt = nmea::fmtMeasure(seg);
        if (m_measPts.size() >= 2)
            txt += QStringLiteral("\n∑ ") + nmea::fmtMeasure(total);
        m_measSegs.append({prev, w, txt});
        emit measureUpdated(QStringLiteral("Segment : %1  •  Total : %2  •  Cliquez pour continuer  •  Échap pour annuler")
                                .arg(nmea::fmtMeasure(seg), nmea::fmtMeasure(total)));
    } else {
        emit measureUpdated(QStringLiteral("Point A posé  •  Cliquez pour placer le point B  •  Échap pour annuler"));
    }
    m_measPts.append(w);
    update();
}

void MapWidget::measFinalize()
{
    m_measRubber.reset();
    QString msg;
    if (m_measPts.size() >= 2) {
        double total = 0;
        for (int i = 0; i + 1 < m_measPts.size(); ++i)
            total += measDistM(m_measPts[i], m_measPts[i + 1]);
        msg = QStringLiteral("Mesure figée — Total : %1  •  Cliquez pour une nouvelle mesure  •  Échap pour tout effacer")
                  .arg(nmea::fmtMeasure(total));
    } else {
        msg = QStringLiteral("Cliquez pour démarrer une mesure  •  Échap pour annuler");
    }
    m_measPts.clear();
    emit measureUpdated(msg);
    update();
}

// ══════════════════════════════════════════════════════════════════════
//  Annotations photo / note
// ══════════════════════════════════════════════════════════════════════

void MapWidget::setPhotoMode(bool active)
{
    m_photoMode = active;
    if (active)
        setCursor(Qt::CrossCursor);
    else if (!m_measureMode)
        setCursor(Qt::OpenHandCursor);
}

void MapWidget::setNoteMode(bool active)
{
    m_noteMode = active;
    if (active)
        setCursor(Qt::CrossCursor);
    else if (!m_measureMode && !m_photoMode)
        setCursor(Qt::OpenHandCursor);
}

void MapWidget::loadPhotoData(const QVector<PhotoEntry> &entries)
{
    m_photos = entries;
    reloadPhotoAnnotations();
}

void MapWidget::addPhotoAnnotation(double xM, double yM, double lat, double lon,
                                   const QString &orig, const QString &thumb)
{
    PhotoEntry e;
    e.xM = xM; e.yM = yM; e.lat = lat; e.lon = lon;
    e.origPath = orig;
    e.thumbPath = thumb;
    e.thumb = QImage(thumb);
    m_photos.append(e);
    update();
}

void MapWidget::reloadPhotoAnnotations()
{
    for (auto &e : m_photos)
        e.thumb = QImage(e.thumbPath);
    update();
}

void MapWidget::removePhoto(int index)
{
    if (index >= 0 && index < m_photos.size())
        m_photos.removeAt(index);
    m_hoveredPhoto = -1;
    update();
}

int MapWidget::findPhotoAt(const QPointF &pos, bool checkThumbnail) const
{
    for (int i = 0; i < m_photos.size(); ++i) {
        const QPointF s = toScreen(m_photos[i].xM, m_photos[i].yM);
        if (QLineF(s, pos).length() <= 48)
            return i;
        if (checkThumbnail && i < m_photoThumbRects.size() && m_photoThumbRects[i].contains(pos))
            return i;
    }
    return -1;
}

void MapWidget::handleEyeKey(int key)
{
    const int idx = m_hoveredPhoto;
    if (idx < 0 || idx >= m_photos.size())
        return;
    auto &angle = m_photos[idx].angle;
    if (key == Qt::Key_V) {
        if (angle) angle.reset();             // masque l'œil
        else       angle = 90.0;              // l'œil au nord regarde vers la croix
    } else if (!angle) {
        return;
    } else {
        angle = std::fmod(*angle + (key == Qt::Key_W ? 15 : -15) + 360, 360);
    }
    update();
    emit photoEyeChanged(idx);
}

void MapWidget::loadNoteData(const QVector<NoteEntry> &entries)
{
    m_notes = entries;
    update();
}

void MapWidget::addNoteAnnotation(double xM, double yM, double lat, double lon,
                                  const QString &titre, const QString &description)
{
    m_notes.append({xM, yM, lat, lon, titre, description});
    update();
}

void MapWidget::deleteNote(int index)
{
    if (index >= 0 && index < m_notes.size())
        m_notes.removeAt(index);
    update();
}

void MapWidget::updateNote(int index, const QString &titre, const QString &description)
{
    if (index >= 0 && index < m_notes.size()) {
        m_notes[index].titre = titre;
        m_notes[index].description = description;
    }
    update();
}

int MapWidget::findNoteAt(const QPointF &pos) const
{
    for (int i = 0; i < m_notes.size(); ++i)
        if (QLineF(toScreen(m_notes[i].xM, m_notes[i].yM), pos).length() <= 18)
            return i;
    return -1;
}

// ══════════════════════════════════════════════════════════════════════
//  Barre de lecture
// ══════════════════════════════════════════════════════════════════════

QWidget *MapWidget::buildPlayBar()
{
    auto *bar = new QWidget(this);
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setObjectName("playBar");
    bar->setStyleSheet(
        "#playBar { background: rgba(20,30,45,210); border-top:1px solid #2c3e55; }"
        "QPushButton { background:#2c3e55; color:#cde; border:none; border-radius:4px;"
        "  padding:3px 10px; font-size:12px; }"
        "QPushButton:hover { background:#3d5a80; }"
        "QPushButton:checked { background:#1a6fbf; color:white; }"
        "QLabel { background:transparent; color:#9ab; font-size:11px; }"
        "QComboBox { background:#2c3e55; color:#cde; border:none; border-radius:4px;"
        "  padding:2px 6px; font-size:11px; }"
        "QSlider::groove:horizontal { height:4px; background:#2c3e55; border-radius:2px; }"
        "QSlider::sub-page:horizontal { background:#1a6fbf; border-radius:2px; }"
        "QSlider::handle:horizontal { width:12px; height:12px; margin:-4px 0;"
        "  background:#4fa3e0; border-radius:6px; }");
    bar->setFixedHeight(PLAYBAR_H);
    auto *outer = new QVBoxLayout(bar);
    outer->setContentsMargins(8, 3, 8, 2);
    outer->setSpacing(2);
    auto *ctrl = new QHBoxLayout;
    ctrl->setSpacing(6);

    auto *btnReset = new QPushButton(QStringLiteral("«"));
    btnReset->setFixedWidth(30);
    btnReset->setToolTip(QStringLiteral("Retour au début"));
    btnReset->setFocusPolicy(Qt::NoFocus);
    connect(btnReset, &QPushButton::clicked, this, &MapWidget::playbackReset);
    ctrl->addWidget(btnReset);

    m_playBtn = new QPushButton(QStringLiteral("▶  Suivre"));
    m_playBtn->setFixedWidth(90);
    m_playBtn->setCheckable(true);
    m_playBtn->setFocusPolicy(Qt::NoFocus);
    m_playBtn->setToolTip(QStringLiteral("Lancer / mettre en pause la lecture automatique"));
    connect(m_playBtn, &QPushButton::toggled, this, &MapWidget::playbackToggle);
    ctrl->addWidget(m_playBtn);

    m_playLbl = new QLabel(QStringLiteral("—"));
    ctrl->addWidget(m_playLbl, 1);
    ctrl->addWidget(new QLabel(QStringLiteral("Vitesse :")));
    m_playSpeedCombo = new QComboBox;
    m_playSpeedCombo->addItems({"×1", "×2", "×5", "×10"});
    m_playSpeedCombo->setFixedWidth(60);
    m_playSpeedCombo->setFocusPolicy(Qt::NoFocus);
    m_playSpeedCombo->setToolTip(QStringLiteral("Nombre de points sautés par tick (100 ms)"));
    connect(m_playSpeedCombo, &QComboBox::currentIndexChanged, this,
            [this](int i) { m_playSpeed = QVector<int>{1, 2, 5, 10}.value(i, 1); });
    ctrl->addWidget(m_playSpeedCombo);
    outer->addLayout(ctrl);

    m_scrubber = new QSlider(Qt::Horizontal);
    m_scrubber->setRange(0, 0);
    m_scrubber->setFocusPolicy(Qt::NoFocus);
    m_scrubber->setToolTip(QStringLiteral("Glisser pour se positionner sur la trace"));
    connect(m_scrubber, &QSlider::sliderPressed, this, [this]() {
        m_scrubWasPlaying = m_playing;
        if (m_playing)
            m_playTimer.stop();
    });
    connect(m_scrubber, &QSlider::valueChanged, this, [this](int value) {
        if (!m_gps)
            return;
        m_playIndex = value;
        updateCursor(value);
        m_playLbl->setText(QStringLiteral("point %1 / %2").arg(value + 1).arg(m_gps->count()));
        emit playbackIndexChanged(value);
    });
    connect(m_scrubber, &QSlider::sliderReleased, this, [this]() {
        if (m_scrubWasPlaying)
            m_playTimer.start();
    });
    outer->addWidget(m_scrubber);
    return bar;
}

void MapWidget::layoutPlayBar()
{
    m_playBar->setGeometry(0, height() - PLAYBAR_H, width(), PLAYBAR_H);
}

void MapWidget::playbackShow(const GpsPtr &gps)
{
    m_playTimer.stop();
    m_playing = false;
    m_playIndex = 0;
    m_playBtn->blockSignals(true);
    m_playBtn->setChecked(false);
    m_playBtn->setText(QStringLiteral("▶  Suivre"));
    m_playBtn->blockSignals(false);
    m_playLbl->setText(QStringLiteral("point 1 / %1").arg(gps->count()));
    m_scrubber->blockSignals(true);
    m_scrubber->setRange(0, gps->count() - 1);
    m_scrubber->setValue(0);
    m_scrubber->blockSignals(false);
    m_playBar->setVisible(m_playBarEnabled);
    layoutPlayBar();
    m_playBar->raise();
}

void MapWidget::setPlayBarEnabled(bool on)
{
    m_playBarEnabled = on;
    if (!on)
        m_playBtn->setChecked(false);          // pas de lecture sans bouton Pause
    m_playBar->setVisible(on && m_gps);        // sans trace : apparaîtra au chargement
    layoutPlayBar();
    m_playBar->raise();
    update();
}

void MapWidget::playbackToggle(bool checked)
{
    if (checked) {
        if (!m_gps) {
            m_playBtn->setChecked(false);
            return;
        }
        if (m_playIndex >= m_gps->count() - 1)
            m_playIndex = 0;
        m_playing = true;
        m_playBtn->setText(QStringLiteral("‖  Pause"));
        m_playTimer.start();
    } else {
        m_playing = false;
        m_playBtn->setText(QStringLiteral("▶  Suivre"));
        m_playTimer.stop();
    }
}

void MapWidget::playbackReset()
{
    m_playTimer.stop();
    m_playing = false;
    m_playBtn->setChecked(false);
    m_playBtn->setText(QStringLiteral("▶  Suivre"));
    m_playIndex = 0;
    if (m_gps) {
        m_playLbl->setText(QStringLiteral("point 1 / %1").arg(m_gps->count()));
        m_scrubber->blockSignals(true);
        m_scrubber->setValue(0);
        m_scrubber->blockSignals(false);
        updateCursor(0);
        emit playbackIndexChanged(0);
    }
}

void MapWidget::playbackTick()
{
    if (!m_gps) {
        m_playBtn->setChecked(false);
        return;
    }
    m_playIndex = std::min(m_playIndex + m_playSpeed, m_gps->count() - 1);
    updateCursor(m_playIndex);
    m_playLbl->setText(QStringLiteral("point %1 / %2").arg(m_playIndex + 1).arg(m_gps->count()));
    m_scrubber->blockSignals(true);
    m_scrubber->setValue(m_playIndex);
    m_scrubber->blockSignals(false);
    emit playbackIndexChanged(m_playIndex);
    autopanToCursor();
    if (m_playIndex >= m_gps->count() - 1)
        m_playBtn->setChecked(false);
}

void MapWidget::autopanToCursor()
{
    if (!m_gps || m_playIndex >= m_gps->count())
        return;
    const double x = m_gps->xs[m_playIndex], y = m_gps->ys[m_playIndex];
    bool outside;
    if (m_autopanMarginPx > 0) {
        const QPointF s = toScreen(x, y);
        const int m = m_autopanMarginPx;
        outside = s.x() < m || s.x() > width() - m || s.y() < m || s.y() > height() - m;
    } else {
        outside = !viewBounds().contains(x, y);
    }
    if (outside) {
        setCenter(x, y);
        reloadTiles();
    }
}

// ══════════════════════════════════════════════════════════════════════
//  LoRa Live
// ══════════════════════════════════════════════════════════════════════

void MapWidget::startLiveTrack(const QColor &color)
{
    m_liveTimer.stop();
    m_liveColor = color;
    m_livePts.clear();
    m_liveShown.reset();
    m_liveHeading.reset();
    m_liveLabel.clear();
    m_gliding = false;
    m_liveActive = true;
    setLiveFollow(true);
    update();
}

void MapWidget::appendLivePoint(double xM, double yM, std::optional<double> speedKmh,
                                const QString &timeStr)
{
    m_livePts.append({xM, yM});
    if (!m_hasView) {
        // Carte vide : vue centrée sur le premier point
        const double r = START_RADIUS_M;
        m_defaultBounds = QRectF(xM - r, yM - r, 2 * r, 2 * r);
        fitBounds(xM - r, xM + r, yM - r, yM + r);
        requestTiles();
    } else if (m_livePts.size() == 1 && m_liveFollow) {
        // Carte déjà affichée (vue régionale…) : zoome sur la position reçue,
        // sinon le déplacement serait imperceptible
        if (viewBounds().width() > MAX_START_SPAN) {
            const double r = START_RADIUS_M;
            fitBounds(xM - r, xM + r, yM - r, yM + r);
            reloadTiles();
        }
    }

    liveUpdateHeading();
    QStringList parts;
    if (speedKmh)
        parts << QString::number(*speedKmh, 'f', 1) + " km/h";
    if (!timeStr.isEmpty())
        parts << timeStr;
    m_liveLabel = parts.join(QStringLiteral("  ·  "));

    if (m_liveFollow)
        liveKeepInView(xM, yM);

    const QPointF target(xM, yM);
    if (!m_liveShown || *m_liveShown == target) {
        m_gliding = false;
        m_liveShown = target;
    } else {
        m_glide = {*m_liveShown, target};
        m_gliding = true;
        m_glideClock.start();
        m_liveTimer.start();
    }
    update();
}

void MapWidget::liveFrame()
{
    if (!m_gliding) {
        m_liveTimer.stop();
        return;
    }
    const double t = std::min(1.0, m_glideClock.elapsed() / (GLIDE_S * 1000));
    const double e = t * t * (3 - 2 * t);       // accélère puis ralentit
    m_liveShown = m_glide.from + (m_glide.to - m_glide.from) * e;
    if (t >= 1.0) {
        m_gliding = false;
        m_liveTimer.stop();
    }
    update();
}

void MapWidget::liveUpdateHeading()
{
    const int n = m_livePts.size();
    if (n < 2)
        return;
    const QPointF a = m_livePts[n - 2], b = m_livePts[n - 1];
    // Web Mercator dilate les distances de 1/cos(lat) : ramène en mètres réels
    const double lat = webMercToLatLon(b.x(), b.y()).x();
    if (std::hypot(b.x() - a.x(), b.y() - a.y()) * std::cos(qDegreesToRadians(lat)) < MIN_MOVE_M)
        return;                                 // immobile : cap inchangé
    m_liveHeading = qRadiansToDegrees(std::atan2(b.y() - a.y(), b.x() - a.x()));
}

void MapWidget::setLiveFollow(bool on)
{
    if (on == m_liveFollow)
        return;
    m_liveFollow = on;
    emit liveFollowChanged(on);
    if (on && m_liveActive && !m_livePts.isEmpty())
        liveCenterOn(m_livePts.last().x(), m_livePts.last().y());
}

void MapWidget::liveKeepInView(double x, double y)
{
    const QRectF v = viewBounds();
    const double mx = v.width() * FOLLOW_MARGIN, my = v.height() * FOLLOW_MARGIN;
    if (!(v.left() + mx <= x && x <= v.right() - mx && v.top() + my <= y && y <= v.bottom() - my))
        liveCenterOn(x, y);
}

void MapWidget::liveCenterOn(double x, double y)
{
    setCenter(x, y);
    m_tileTimer.start();
    update();
}

void MapWidget::liveUserPanned()
{
    if (m_liveActive && m_liveFollow)
        setLiveFollow(false);
}

void MapWidget::stopLiveTrack()
{
    m_liveTimer.stop();
    m_gliding = false;
    m_livePts.clear();
    m_liveShown.reset();
    m_liveActive = false;
    update();
}
