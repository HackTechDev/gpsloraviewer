// appconfig.cpp — voir appconfig.h
#include "appconfig.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace cfg {

static QString home() { return QDir::homePath(); }

QString configDir()        { return home() + "/.config/gps_viewer"; }
QString recentFile()       { return configDir() + "/recent_tracks.json"; }
QString lastTrackFile()    { return configDir() + "/last_track.txt"; }
QString settingsFile()     { return configDir() + "/settings.json"; }
QString layoutFile()       { return configDir() + "/layout.json"; }
QString sessionFile()      { return configDir() + "/session.json"; }
QString tracksDir()
{
    const QByteArray env = qgetenv("GPSV_TRACKS_DIR");
    return QDir::cleanPath(env.isEmpty() ? QString(GPSV_TRACKS_DIR) : QString::fromLocal8Bit(env));
}
QString tracksImgDir()     { return tracksDir() + "/images"; }
QString tracksGpsDir()     { return tracksDir() + "/gps"; }
QString defaultTrackJson() { return tracksDir() + "/track.json"; }
QString tileCacheDir()     { return home() + "/.cache/gps_viewer/tiles"; }

static QJsonDocument readJson(const QString &path, bool *ok)
{
    QFile f(path);
    *ok = false;
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    *ok = err.error == QJsonParseError::NoError;
    return doc;
}

static bool writeBytes(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(data);
    return f.commit();
}

Settings loadSettings()
{
    Settings s;
    bool ok;
    const QJsonObject d = readJson(settingsFile(), &ok).object();
    if (!ok)
        return s;
    s.trackLinewidth = d.value("track_linewidth").toDouble(s.trackLinewidth);
    s.mapAlpha       = d.value("map_alpha").toDouble(s.mapAlpha);
    s.photoZoom      = d.value("photo_zoom").toDouble(s.photoZoom);
    s.photoCross     = d.value("photo_cross").toInt(s.photoCross);
    s.cursorDot      = d.value("cursor_dot").toInt(s.cursorDot);
    s.autopanMargin  = d.value("autopan_margin").toInt(s.autopanMargin);
    s.rememberLayout = d.value("remember_layout").toBool(s.rememberLayout);
    s.loraPeriodS    = std::max(1, d.value("lora_period_s").toInt(s.loraPeriodS));
    return s;
}

void saveSettings(const Settings &s)
{
    QJsonObject d{
        {"track_linewidth", s.trackLinewidth},
        {"map_alpha",       s.mapAlpha},
        {"photo_zoom",      s.photoZoom},
        {"photo_cross",     s.photoCross},
        {"cursor_dot",      s.cursorDot},
        {"autopan_margin",  s.autopanMargin},
        {"remember_layout", s.rememberLayout},
        {"lora_period_s",   s.loraPeriodS},
    };
    writeBytes(settingsFile(), QJsonDocument(d).toJson(QJsonDocument::Indented));
}

static QList<int> toIntList(const QJsonValue &v)
{
    QList<int> out;
    for (const auto &x : v.toArray())
        out.append(x.toInt());
    return out;
}

static QJsonArray fromIntList(const QList<int> &l)
{
    QJsonArray a;
    for (int x : l)
        a.append(x);
    return a;
}

bool loadLayout(Layout &out)
{
    bool ok;
    const QJsonObject d = readJson(layoutFile(), &ok).object();
    if (!ok)
        return false;
    out.width  = d.value("width").toInt();
    out.height = d.value("height").toInt();
    out.splitterCharts = toIntList(d.value("splitter_charts"));
    out.splitterV      = toIntList(d.value("splitter_v"));
    return true;
}

void saveLayout(const Layout &l)
{
    QJsonObject d{
        {"width", l.width}, {"height", l.height},
        {"splitter_charts", fromIntList(l.splitterCharts)},
        {"splitter_v", fromIntList(l.splitterV)},
    };
    writeBytes(layoutFile(), QJsonDocument(d).toJson(QJsonDocument::Compact));
}

bool loadSession(Session &out)
{
    bool ok;
    const QJsonObject d = readJson(sessionFile(), &ok).object();
    if (!ok)
        return false;
    out.trackJson = d.value("track_json").toString();
    out.gpsFiles.clear();
    for (const auto &v : d.value("gps_files").toArray())
        out.gpsFiles.append(v.toString());
    out.hidden    = toIntList(d.value("hidden"));
    out.selection = d.value("selection").toInt(-1);
    return true;
}

void saveSession(const Session &s)
{
    QJsonObject d{
        {"track_json", s.trackJson},
        {"gps_files", QJsonArray::fromStringList(s.gpsFiles)},
        {"hidden", fromIntList(s.hidden)},
        {"selection", s.selection},
    };
    writeBytes(sessionFile(), QJsonDocument(d).toJson(QJsonDocument::Indented));
}

QStringList loadRecent()
{
    bool ok;
    const QJsonArray a = readJson(recentFile(), &ok).array();
    QStringList out;
    if (ok)
        for (const auto &v : a)
            out.append(v.toString());
    return out;
}

void saveRecent(const QStringList &files)
{
    writeBytes(recentFile(),
               QJsonDocument(QJsonArray::fromStringList(files)).toJson(QJsonDocument::Indented));
}

QStringList addToRecent(const QString &filepath)
{
    QStringList files = loadRecent();
    const QString abs = QFileInfo(filepath).absoluteFilePath();
    files.removeAll(abs);
    files.prepend(abs);
    QStringList kept;
    for (const auto &f : files)
        if (QFileInfo::exists(f) && kept.size() < MAX_RECENT)
            kept.append(f);
    saveRecent(kept);
    return kept;
}

QString resolveStartupTrack()
{
    QFile f(lastTrackFile());
    if (f.open(QIODevice::ReadOnly)) {
        const QString p = QString::fromUtf8(f.readAll()).trimmed();
        if (!p.isEmpty() && QFileInfo::exists(p))
            return p;
    }
    return defaultTrackJson();
}

void persistTrackPath(const QString &path)
{
    writeBytes(lastTrackFile(), path.toUtf8());
}

QString toPortablePath(const QString &path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    const QString rel = QDir(home()).relativeFilePath(abs);
    if (rel.startsWith(".."))
        return path;                 // hors du répertoire utilisateur : inchangé
    return "~/" + rel;
}

QString fromPortablePath(const QString &path)
{
    if (path == "~")
        return home();
    if (path.startsWith("~/"))
        return home() + path.mid(1);
    return path;
}

} // namespace cfg
