// tileloader.h — Chargement de tuiles XYZ tuile par tuile : cache LRU en
// mémoire → cache disque persistant (~/.cache/gps_viewer/tiles/xyz/…,
// même arborescence que la version Python) → réseau, en parallèle.
// Équivalent de TileLoader (map_tiles.py).
#pragma once

#include <QCache>
#include <QHash>
#include <QImage>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>
#include <QThreadPool>

class QNetworkAccessManager;
class QNetworkReply;

constexpr int TILE_PX = 256;
constexpr double MERC_HALF = M_PI * 6378137.0;     // demi-circonférence (m)
constexpr double MERC_EXTENT = 2 * MERC_HALF;

inline double tileSizeM(int z) { return MERC_EXTENT / double(1 << z); }

struct TileRange { int x0, x1, y0, y1; };
// Tuiles couvrant [xmin,xmax]×[ymin,ymax] (m Web Mercator), bornées au monde
TileRange tileRange(double xmin, double xmax, double ymin, double ymax, int z);

struct TileId {
    int z, x, y;
    bool operator==(const TileId &o) const { return z == o.z && x == o.x && y == o.y; }
};
inline size_t qHash(const TileId &t, size_t seed = 0)
{ return ::qHash((quint64(t.z) << 48) ^ (quint64(t.x) << 24) ^ quint64(t.y), seed); }

class TileLoader : public QObject {
    Q_OBJECT
public:
    explicit TileLoader(QObject *parent = nullptr, int memTiles = 400);
    ~TileLoader() override;

    // urlTemplate : « …{z}/{x}/{y}… » ; retourne la clé de source (préfixe du cache)
    QString setSource(const QString &urlTemplate, const QMap<QByteArray, QByteArray> &headers,
                      int maxZoom = 19);
    QString srcKey() const { return m_srcKey; }
    int maxZoom() const { return m_maxZoom; }

    // Tuile décodée si présente en mémoire (sans I/O), sinon image nulle
    QImage cached(int z, int x, int y) const;
    // Demande les tuiles dans l'ordre de priorité donné ; les demandes
    // précédentes absentes de la liste et pas encore parties sont abandonnées
    void request(const QList<TileId> &tiles);
    void shutdown();

    static QString diskPath(const QString &srcKey, int z, int x, int y);

signals:
    void tileReady(const QString &srcKey, int z, int x, int y);
    void tileFailed(const QString &srcKey, int z, int x, int y, const QString &msg);

private:
    QString memKey(const QString &src, int z, int x, int y) const;
    void onDiskResult(const QString &src, TileId t, const QImage &img);
    void pumpNetwork();
    void onReply(QNetworkReply *reply, const QString &src, TileId t);
    void deliver(const QString &src, TileId t, const QImage &img);

    QNetworkAccessManager *m_nam;
    QThreadPool m_diskPool;
    mutable QCache<QString, QImage> m_mem;

    QString m_srcKey;
    QString m_template;
    QMap<QByteArray, QByteArray> m_headers;
    int m_maxZoom = 19;
    int m_workers = 2;
    bool m_closing = false;

    QList<TileId> m_wanted;          // dernière demande (ordre de priorité)
    QSet<TileId>  m_wantedSet;
    QSet<TileId>  m_onDisk;          // lecture disque en cours
    QList<TileId> m_netQueue;        // en attente de téléchargement
    QSet<TileId>  m_netActive;       // téléchargements en cours
    QSet<QNetworkReply *> m_replies;
};

QImage decodeTile(const QByteArray &data);
