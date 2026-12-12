// appconfig.h — Chemins de configuration / données et persistance
// (préférences, mise en page, fichiers récents, dernier parcours).
// Équivalent de app_config.py. Les fichiers sont les mêmes que ceux de la
// version Python (~/.config/gps_viewer/…) : les deux versions les partagent.
#pragma once

#include <QString>
#include <QStringList>
#include <QList>

namespace cfg {

QString configDir();        // ~/.config/gps_viewer
QString recentFile();
QString lastTrackFile();
QString settingsFile();
QString layoutFile();
QString sessionFile();
QString tracksDir();        // gps_viewer/tracks (partagé avec la version Python)
QString tracksImgDir();     // tracks/images
QString tracksGpsDir();     // tracks/gps
QString defaultTrackJson(); // tracks/track.json
QString tileCacheDir();     // ~/.cache/gps_viewer/tiles

constexpr int MAX_RECENT = 10;

struct Settings {
    double trackLinewidth = 2.5;
    double mapAlpha       = 1.0;
    double photoZoom      = 0.8;
    int    photoCross     = 16;
    int    cursorDot      = 12;
    int    autopanMargin  = 0;
    bool   rememberLayout = false;
    int    loraPeriodS    = 10;   // période d'émission LoRa attendue (s), voir ARDUINO.md
};

Settings loadSettings();
void     saveSettings(const Settings &s);

struct Layout {
    int width = 0, height = 0;
    QList<int> splitterCharts, splitterV;
};
bool loadLayout(Layout &out);
void saveLayout(const Layout &l);

// Traces affichées à la fermeture, rechargées au lancement suivant
struct Session {
    QString trackJson;          // parcours actif à la fermeture
    QStringList gpsFiles;
    QList<int> hidden;          // index des traces masquées par la légende
    int selection = -1;         // index du sélecteur « Graphiques » ; -1 = par défaut
};
bool loadSession(Session &out);
void saveSession(const Session &s);

QStringList loadRecent();
void        saveRecent(const QStringList &files);
QStringList addToRecent(const QString &filepath);   // retourne la nouvelle liste

QString resolveStartupTrack();
void    persistTrackPath(const QString &path);

// Chemins enregistrés dans les parcours JSON : relatifs au répertoire
// utilisateur ("~/…") pour rester valides si le projet est déplacé.
QString toPortablePath(const QString &path);
QString fromPortablePath(const QString &path);

} // namespace cfg
