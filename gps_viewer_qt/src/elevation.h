// elevation.h — Grille d'altitude pour les courbes de niveau, et calcul
// des isolignes (marching squares).
//
// La version Python utilise le paquet srtm.py. Ici, les altitudes viennent
// des tuiles « Terrarium » du jeu de données public Terrain Tiles (AWS Open
// Data, données SRTM/GMTED/…, sans clé d'API) : PNG dont chaque pixel code
// l'altitude (R×256 + G + B/256 − 32768). Elles passent par le même cache
// disque que les tuiles de fond de carte.
#pragma once

#include <QObject>
#include <QPointF>
#include <QSet>
#include <QVector>
#include <array>
#include <cmath>

#include "tileloader.h"

struct ElevGrid {
    int nx = 0, ny = 0;                       // colonnes (lon) × lignes (lat)
    double latMin = 0, latMax = 0, lonMin = 0, lonMax = 0;
    QVector<double> elev;                     // ny × nx, NaN si inconnue

    bool isValid() const { return nx > 1 && ny > 1 && elev.size() == nx * ny; }
    double lat(int i) const { return latMin + (latMax - latMin) * i / (ny - 1); }
    double lon(int j) const { return lonMin + (lonMax - lonMin) * j / (nx - 1); }
    double at(int i, int j) const { return elev[i * nx + j]; }
    bool range(double &lo, double &hi) const;  // min / max hors NaN
};
Q_DECLARE_METATYPE(ElevGrid)

class ElevationFetcher : public QObject {
    Q_OBJECT
public:
    explicit ElevationFetcher(QObject *parent = nullptr);

    // Lance le calcul d'une grille n × n ; un nouvel appel annule le précédent
    void fetch(double latMin, double latMax, double lonMin, double lonMax, int n, int reqId);
    void cancel();
    void shutdown() { m_loader->shutdown(); }

signals:
    void ready(const ElevGrid &grid, int reqId);
    void failed(const QString &msg, int reqId);

private:
    void onTile(const QString &src, int z, int x, int y);
    void onTileFailed(const QString &src, int z, int x, int y, const QString &msg);
    void checkDone();

    TileLoader *m_loader;
    ElevGrid m_grid;
    int m_z = 0;
    int m_reqId = -1;
    bool m_active = false;
    QSet<TileId> m_pending;
    QString m_lastError;
    int m_errors = 0;
};

using Segment = std::array<QPointF, 2>;

// Isoligne `level` d'un champ défini sur une grille régulière (xs : nx
// abscisses, ys : ny ordonnées, z : ny × nx, NaN = trou). Segments en
// coordonnées (x, y) de la grille.
QVector<Segment> marchingSquares(const QVector<double> &xs, const QVector<double> &ys,
                                 const QVector<double> &z, double level);
