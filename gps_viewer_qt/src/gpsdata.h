// gpsdata.h — Parsing NMEA, utilitaires géographiques, modèle GpsData.
// Équivalent de gps_nmea.py (aucune dépendance graphique).
#pragma once

#include <QString>
#include <QVector>
#include <QPointF>
#include <optional>

constexpr double WEB_MERC_R = 6378137.0;

// Point GPS décodé d'une trame GGA ou RMC valide
struct GpsPoint {
    QString time;                    // "HH:MM:SS[.ss] UTC"
    double  lat = 0.0;
    double  lon = 0.0;
    std::optional<double> alt;
    int     sats = 0;
    std::optional<double> hdop;
};

// Champs d'une trame RMC/GGA décodée même sans fix (moniteur de réception)
struct NmeaFields {
    QString type;                    // "RMC" ou "GGA"
    QString time;                    // "HH:MM:SS"
    QString date;                    // "JJ/MM/AAAA"
    bool    fix = false;
    std::optional<double> lat, lon, speedKmh, course, alt, hdop;
    std::optional<int>    sats;
};

namespace nmea {

bool    verifyChecksum(const QString &line);
double  toDecimal(const QString &coord, const QString &direction, bool *ok = nullptr);
double  haversineM(double lat1, double lon1, double lat2, double lon2);
std::optional<double> parseTimeS(const QString &timeStr);
std::optional<double> speedKmhBetween(const GpsPoint &p0, const GpsPoint &p1);
QVector<std::optional<double>> smooth(const QVector<std::optional<double>> &data, int window = 5);

std::optional<GpsPoint> parseRmc(const QString &line);
std::optional<GpsPoint> parseGga(const QString &line);
std::optional<NmeaFields> decodeFields(const QString &line);

// Lit un fichier NMEA ; lève std::runtime_error si illisible
QVector<GpsPoint> loadPoints(const QString &filepath);

QString fmtDist(double m);           // "1.2 km" / "850 m"
QString fmtElapsed(double s);        // "1h 05min" / "12 min"
QString fmtMeasure(double m);        // "850 m" / "1.234 km" (outil de mesure)

QPointF toWebMerc(double lat, double lon);
QPointF webMercToLatLon(double x, double y);   // (lat, lon)

// Simplification Douglas-Peucker : masque des points conservés
QVector<bool> douglasPeuckerMask(const QVector<double> &xs, const QVector<double> &ys, double epsilon);

} // namespace nmea

// Modèle de données d'une trace (équivalent de la classe GPSData)
class GpsData {
public:
    GpsData(const QVector<GpsPoint> &points, const QString &filepath);

    QString filepath;
    QString filename;
    QVector<GpsPoint> points;

    QVector<double> distances;       // cumul (m)
    double totalDist = 0.0;

    QVector<std::optional<double>> alts;
    std::optional<double> altMin, altMax, altAvg;
    std::optional<double> elevGain, elevLoss;   // D+ / D− (seuil 3 m)

    QVector<std::optional<double>> speeds;      // km/h, lissées sur 5 points
    double spdMax = 0.0;
    double spdAvg = 0.0;

    std::optional<double> durationS;
    QVector<std::optional<double>> elapsedTimes;

    QVector<double> xs, ys;          // Web Mercator (m)

    int count() const { return points.size(); }
    // Heure "HH:MM" de chaque point
    QStringList timeStrs() const;
};
