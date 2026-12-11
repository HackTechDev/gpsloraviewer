// elevation.cpp — voir elevation.h
#include "elevation.h"
#include "gpsdata.h"

#include <limits>

static const char *TERRARIUM_URL =
    "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png";
static constexpr int TERRARIUM_MAX_Z = 14;
static constexpr int MAX_ELEV_TILES  = 16;

bool ElevGrid::range(double &lo, double &hi) const
{
    lo = std::numeric_limits<double>::infinity();
    hi = -lo;
    for (double e : elev)
        if (!std::isnan(e)) { lo = std::min(lo, e); hi = std::max(hi, e); }
    return lo <= hi;
}

ElevationFetcher::ElevationFetcher(QObject *parent)
    : QObject(parent), m_loader(new TileLoader(this, 64))
{
    qRegisterMetaType<ElevGrid>("ElevGrid");
    m_loader->setSource(QString::fromLatin1(TERRARIUM_URL), {}, TERRARIUM_MAX_Z);
    connect(m_loader, &TileLoader::tileReady, this, &ElevationFetcher::onTile);
    connect(m_loader, &TileLoader::tileFailed, this, &ElevationFetcher::onTileFailed);
}

void ElevationFetcher::cancel()
{
    m_active = false;
    m_pending.clear();
    m_loader->request({});
}

void ElevationFetcher::fetch(double latMin, double latMax, double lonMin, double lonMax,
                             int n, int reqId)
{
    m_reqId = reqId;
    m_grid = ElevGrid{};
    m_grid.nx = m_grid.ny = n;
    m_grid.latMin = latMin; m_grid.latMax = latMax;
    m_grid.lonMin = lonMin; m_grid.lonMax = lonMax;
    m_errors = 0;
    m_lastError.clear();

    const QPointF sw = nmea::toWebMerc(latMin, lonMin);
    const QPointF ne = nmea::toWebMerc(latMax, lonMax);
    const double spacing = std::max(ne.x() - sw.x(), ne.y() - sw.y()) / std::max(1, n - 1);
    // Résolution des tuiles ≈ espacement de la grille
    int z = int(std::ceil(std::log2(tileSizeM(0) / (TILE_PX * std::max(spacing, 1.0)))));
    z = std::max(1, std::min(z, TERRARIUM_MAX_Z));
    TileRange r{};
    for (;; --z) {
        r = tileRange(sw.x(), ne.x(), sw.y(), ne.y(), z);
        if ((r.x1 - r.x0 + 1) * (r.y1 - r.y0 + 1) <= MAX_ELEV_TILES || z <= 1)
            break;
    }
    m_z = z;
    m_pending.clear();
    QList<TileId> tiles;
    for (int ty = r.y0; ty <= r.y1; ++ty)
        for (int tx = r.x0; tx <= r.x1; ++tx) {
            tiles.append({z, tx, ty});
            m_pending.insert({z, tx, ty});
        }
    m_active = true;
    m_loader->request(tiles);          // peut livrer immédiatement (cache mémoire)
    checkDone();
}

void ElevationFetcher::onTile(const QString &, int z, int x, int y)
{
    if (m_active && m_pending.remove({z, x, y}))
        checkDone();
}

void ElevationFetcher::onTileFailed(const QString &, int z, int x, int y, const QString &msg)
{
    if (m_active && m_pending.remove({z, x, y})) {
        ++m_errors;
        m_lastError = msg;
        checkDone();
    }
}

void ElevationFetcher::checkDone()
{
    if (!m_active || !m_pending.isEmpty())
        return;
    m_active = false;
    ElevGrid g = m_grid;
    g.elev.fill(std::numeric_limits<double>::quiet_NaN(), g.nx * g.ny);
    const double ts = tileSizeM(m_z);
    int found = 0;
    for (int i = 0; i < g.ny; ++i) {
        for (int j = 0; j < g.nx; ++j) {
            const QPointF w = nmea::toWebMerc(g.lat(i), g.lon(j));
            const double fx = (w.x() + MERC_HALF) / ts;
            const double fy = (MERC_HALF - w.y()) / ts;
            const int tx = int(std::floor(fx)), ty = int(std::floor(fy));
            const QImage img = m_loader->cached(m_z, tx, ty);
            if (img.isNull())
                continue;
            const int px = std::min(TILE_PX - 1, int((fx - tx) * TILE_PX));
            const int py = std::min(TILE_PX - 1, int((fy - ty) * TILE_PX));
            const QRgb c = img.pixel(px, py);
            g.elev[i * g.nx + j] = qRed(c) * 256.0 + qGreen(c) + qBlue(c) / 256.0 - 32768.0;
            ++found;
        }
    }
    if (found == 0) {
        emit failed(m_lastError.isEmpty() ? QStringLiteral("aucune donnée d'altitude") : m_lastError,
                     m_reqId);
        return;
    }
    emit ready(g, m_reqId);
}

// ── Marching squares ─────────────────────────────────────────────────

QVector<Segment> marchingSquares(const QVector<double> &xs, const QVector<double> &ys,
                                 const QVector<double> &z, double level)
{
    QVector<Segment> out;
    const int nx = xs.size(), ny = ys.size();
    auto Z = [&](int i, int j) { return z[i * nx + j]; };
    auto interp = [&](double x0, double y0, double v0, double x1, double y1, double v1) {
        const double t = (v1 == v0) ? 0.5 : (level - v0) / (v1 - v0);
        return QPointF(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
    };
    for (int i = 0; i + 1 < ny; ++i) {
        for (int j = 0; j + 1 < nx; ++j) {
            // coins : a (i,j) b (i,j+1) c (i+1,j+1) d (i+1,j)
            const double a = Z(i, j), b = Z(i, j + 1), c = Z(i + 1, j + 1), d = Z(i + 1, j);
            if (std::isnan(a) || std::isnan(b) || std::isnan(c) || std::isnan(d))
                continue;
            const int idx = (a > level ? 1 : 0) | (b > level ? 2 : 0)
                          | (c > level ? 4 : 0) | (d > level ? 8 : 0);
            if (idx == 0 || idx == 15)
                continue;
            const double x0 = xs[j], x1 = xs[j + 1], y0 = ys[i], y1 = ys[i + 1];
            const QPointF eAB = interp(x0, y0, a, x1, y0, b);   // bas  (i)
            const QPointF eBC = interp(x1, y0, b, x1, y1, c);   // droite
            const QPointF eDC = interp(x0, y1, d, x1, y1, c);   // haut (i+1)
            const QPointF eAD = interp(x0, y0, a, x0, y1, d);   // gauche
            const double center = (a + b + c + d) / 4;
            switch (idx) {
            case 1: case 14: out.append({eAD, eAB}); break;
            case 2: case 13: out.append({eAB, eBC}); break;
            case 3: case 12: out.append({eAD, eBC}); break;
            case 4: case 11: out.append({eBC, eDC}); break;
            case 6: case 9:  out.append({eAB, eDC}); break;
            case 7: case 8:  out.append({eAD, eDC}); break;
            case 5:          // selle : a et c au-dessus
                if (center > level) { out.append({eAD, eDC}); out.append({eAB, eBC}); }
                else                { out.append({eAD, eAB}); out.append({eBC, eDC}); }
                break;
            case 10:         // selle : b et d au-dessus
                if (center > level) { out.append({eAD, eAB}); out.append({eBC, eDC}); }
                else                { out.append({eAD, eDC}); out.append({eAB, eBC}); }
                break;
            }
        }
    }
    return out;
}
