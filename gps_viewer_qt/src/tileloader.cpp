// tileloader.cpp — voir tileloader.h
#include "tileloader.h"
#include "appconfig.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QtConcurrent>
#include <cmath>

// Politique d'usage des tuiles OSM : 2 connexions simultanées au plus
// (https://operations.osmfoundation.org/policies/tiles/)
static constexpr int OSM_WORKERS   = 2;
static constexpr int OTHER_WORKERS = 6;
static constexpr int DISK_WORKERS  = 4;

TileRange tileRange(double xmin, double xmax, double ymin, double ymax, int z)
{
    const double ts = tileSizeM(z);
    const int n = 1 << z;
    auto clamp = [n](int v) { return std::max(0, std::min(n - 1, v)); };
    return {clamp(int(std::floor((xmin + MERC_HALF) / ts))),
            clamp(int(std::floor((xmax + MERC_HALF) / ts))),
            clamp(int(std::floor((MERC_HALF - ymax) / ts))),     // rangée 0 = nord
            clamp(int(std::floor((MERC_HALF - ymin) / ts)))};
}

QImage decodeTile(const QByteArray &data)
{
    QImage img = QImage::fromData(data);
    if (img.isNull())
        return img;
    if (img.size() != QSize(TILE_PX, TILE_PX))
        img = img.scaled(TILE_PX, TILE_PX, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return img.convertToFormat(QImage::Format_RGB32);
}

TileLoader::TileLoader(QObject *parent, int memTiles)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)), m_mem(memTiles)
{
    m_diskPool.setMaxThreadCount(DISK_WORKERS);
    m_nam->setTransferTimeout(10000);
}

TileLoader::~TileLoader()
{
    shutdown();
    m_diskPool.waitForDone(2000);
}

QString TileLoader::setSource(const QString &urlTemplate,
                              const QMap<QByteArray, QByteArray> &headers, int maxZoom)
{
    m_template = urlTemplate;
    m_headers  = headers;
    m_maxZoom  = maxZoom;
    m_srcKey   = QString::fromLatin1(
        QCryptographicHash::hash(urlTemplate.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
    m_workers  = urlTemplate.contains("openstreetmap.org") ? OSM_WORKERS : OTHER_WORKERS;
    // Abandonne les demandes de l'ancienne source (celles en cours se terminent)
    m_wanted.clear();
    m_wantedSet.clear();
    m_netQueue.clear();
    m_onDisk.clear();
    m_netActive.clear();
    return m_srcKey;
}

QString TileLoader::memKey(const QString &src, int z, int x, int y) const
{
    return QStringLiteral("%1/%2/%3/%4").arg(src).arg(z).arg(x).arg(y);
}

QImage TileLoader::cached(int z, int x, int y) const
{
    if (const QImage *img = m_mem.object(memKey(m_srcKey, z, x, y)))
        return *img;
    return {};
}

QString TileLoader::diskPath(const QString &srcKey, int z, int x, int y)
{
    return QStringLiteral("%1/xyz/%2/%3/%4/%5.tile")
        .arg(cfg::tileCacheDir(), srcKey).arg(z).arg(x).arg(y);
}

void TileLoader::request(const QList<TileId> &tiles)
{
    if (m_closing)
        return;
    m_wanted = tiles;
    m_wantedSet = QSet<TileId>(tiles.begin(), tiles.end());

    // File réseau : ne garde que les tuiles encore voulues, dans le nouvel ordre
    QSet<TileId> queued(m_netQueue.begin(), m_netQueue.end());
    m_netQueue.clear();
    for (const TileId &t : tiles)
        if (queued.contains(t))
            m_netQueue.append(t);

    const QString src = m_srcKey;
    for (const TileId &t : tiles) {
        if (m_onDisk.contains(t) || m_netActive.contains(t) || queued.contains(t))
            continue;
        if (!cached(t.z, t.x, t.y).isNull()) {
            emit tileReady(src, t.z, t.x, t.y);
            continue;
        }
        m_onDisk.insert(t);
        const QString path = diskPath(src, t.z, t.x, t.y);
        QPointer<TileLoader> self(this);
        auto future = QtConcurrent::run(&m_diskPool, [path]() -> QImage {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly))
                return {};
            return decodeTile(f.readAll());
        });
        auto *watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, src, t]() {
            const QImage img = watcher->result();
            watcher->deleteLater();
            onDiskResult(src, t, img);
        });
        watcher->setFuture(future);
    }
    pumpNetwork();
}

void TileLoader::onDiskResult(const QString &src, TileId t, const QImage &img)
{
    if (src == m_srcKey)
        m_onDisk.remove(t);
    if (m_closing)
        return;
    if (!img.isNull()) {
        deliver(src, t, img);
        return;
    }
    // Absente du disque (ou corrompue) : téléchargement si toujours voulue
    if (src != m_srcKey || !m_wantedSet.contains(t))
        return;
    m_netQueue.append(t);
    // conserve l'ordre de priorité de la dernière demande
    std::stable_sort(m_netQueue.begin(), m_netQueue.end(), [this](const TileId &a, const TileId &b) {
        return m_wanted.indexOf(a) < m_wanted.indexOf(b);
    });
    pumpNetwork();
}

void TileLoader::pumpNetwork()
{
    while (!m_closing && m_netActive.size() < m_workers && !m_netQueue.isEmpty()) {
        const TileId t = m_netQueue.takeFirst();
        QString url = m_template;
        url.replace("{z}", QString::number(t.z))
           .replace("{x}", QString::number(t.x))
           .replace("{y}", QString::number(t.y));
        QNetworkRequest req{QUrl(url)};
        for (auto it = m_headers.constBegin(); it != m_headers.constEnd(); ++it)
            req.setRawHeader(it.key(), it.value());
        req.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
        QNetworkReply *reply = m_nam->get(req);
        m_netActive.insert(t);
        m_replies.insert(reply);
        const QString src = m_srcKey;
        connect(reply, &QNetworkReply::finished, this, [this, reply, src, t]() { onReply(reply, src, t); });
    }
}

void TileLoader::onReply(QNetworkReply *reply, const QString &src, TileId t)
{
    reply->deleteLater();
    m_replies.remove(reply);
    if (src == m_srcKey)
        m_netActive.remove(t);
    if (m_closing)
        return;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || (status && status >= 400)) {
        QString msg = reply->errorString();
        if (status >= 400)
            msg = QStringLiteral("%1 Error: %2 for url: %3")
                      .arg(status)
                      .arg(reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString(),
                           reply->url().toString());
        emit tileFailed(src, t.z, t.x, t.y, msg);
    } else {
        const QByteArray data = reply->readAll();
        const QImage img = decodeTile(data);          // valide avant de cacher
        if (img.isNull()) {
            emit tileFailed(src, t.z, t.x, t.y, QStringLiteral("image invalide"));
        } else {
            const QString path = diskPath(src, t.z, t.x, t.y);
            QDir().mkpath(QFileInfo(path).absolutePath());
            QSaveFile f(path);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(data);
                f.commit();
            }
            deliver(src, t, img);
        }
    }
    pumpNetwork();
}

void TileLoader::deliver(const QString &src, TileId t, const QImage &img)
{
    m_mem.insert(memKey(src, t.z, t.x, t.y), new QImage(img));
    emit tileReady(src, t.z, t.x, t.y);
}

void TileLoader::shutdown()
{
    m_closing = true;
    m_netQueue.clear();
    m_diskPool.clear();
    const QSet<QNetworkReply *> replies = m_replies;   // abort() rappelle onReply
    m_replies.clear();
    for (QNetworkReply *r : replies)
        r->abort();
}
