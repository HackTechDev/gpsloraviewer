// gpsdata.cpp — voir gpsdata.h
#include "gpsdata.h"

#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QStringList>
#include <cmath>
#include <stdexcept>
#include <algorithm>

namespace nmea {

bool verifyChecksum(const QString &raw)
{
    const QString line = raw.trimmed();
    if (!line.startsWith('$'))
        return false;
    const int star = line.indexOf('*');
    if (star == -1 || star + 3 > line.size())
        return false;
    int checksum = 0;
    for (int i = 1; i < star; ++i)
        checksum ^= line.at(i).unicode();
    bool ok = false;
    const int expected = line.mid(star + 1, 2).toInt(&ok, 16);
    return ok && checksum == expected;
}

double toDecimal(const QString &coord, const QString &direction, bool *ok)
{
    const int dot = coord.indexOf('.');
    bool ok1 = false, ok2 = false;
    double v = 0.0;
    if (dot >= 2) {
        const int deg = coord.left(dot - 2).toInt(&ok1);
        const double minutes = coord.mid(dot - 2).toDouble(&ok2);
        // int('') lève une erreur en Python : degrés vides refusés
        if (dot - 2 == 0)
            ok1 = false;
        v = deg + minutes / 60.0;
    }
    if (ok)
        *ok = ok1 && ok2;
    return (direction == "S" || direction == "W") ? -v : v;
}

double haversineM(double lat1, double lon1, double lat2, double lon2)
{
    constexpr double R = 6371000.0;
    const double p1 = qDegreesToRadians(lat1), p2 = qDegreesToRadians(lat2);
    const double dp = qDegreesToRadians(lat2 - lat1);
    const double dl = qDegreesToRadians(lon2 - lon1);
    const double a = std::pow(std::sin(dp / 2), 2)
                   + std::cos(p1) * std::cos(p2) * std::pow(std::sin(dl / 2), 2);
    return 2 * R * std::asin(std::sqrt(a));
}

std::optional<double> parseTimeS(const QString &timeStr)
{
    QString t = timeStr;
    t.replace(" UTC", "");
    const QStringList parts = t.split(':');
    if (parts.size() != 3)
        return std::nullopt;
    bool ok1, ok2, ok3;
    const int h = parts[0].toInt(&ok1);
    const int m = parts[1].toInt(&ok2);
    const double s = parts[2].toDouble(&ok3);
    if (!ok1 || !ok2 || !ok3)
        return std::nullopt;
    return h * 3600 + m * 60 + s;
}

std::optional<double> speedKmhBetween(const GpsPoint &p0, const GpsPoint &p1)
{
    const auto t0 = parseTimeS(p0.time), t1 = parseTimeS(p1.time);
    if (!t0 || !t1)
        return std::nullopt;
    double dt = *t1 - *t0;
    if (dt < 0)
        dt += 86400;                 // passage de minuit UTC
    if (dt <= 0)
        return std::nullopt;
    return haversineM(p0.lat, p0.lon, p1.lat, p1.lon) / dt * 3.6;
}

QVector<std::optional<double>> smooth(const QVector<std::optional<double>> &data, int window)
{
    const int hw = window / 2;
    const int n = data.size();
    QVector<std::optional<double>> out;
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        double sum = 0.0;
        int cnt = 0;
        for (int j = std::max(0, i - hw); j < std::min(n, i + hw + 1); ++j) {
            if (data[j]) {
                sum += *data[j];
                ++cnt;
            }
        }
        out.append(cnt ? std::optional<double>(sum / cnt) : std::nullopt);
    }
    return out;
}

static QString fmtNmeaTime(const QString &raw)
{
    if (raw.size() >= 6)
        return QStringLiteral("%1:%2:%3 UTC").arg(raw.mid(0, 2), raw.mid(2, 2), raw.mid(4));
    return raw;
}

std::optional<GpsPoint> parseRmc(const QString &line)
{
    if (!verifyChecksum(line))
        return std::nullopt;
    const QStringList parts = line.trimmed().split(',');
    if (parts.size() < 7)
        return std::nullopt;
    if (parts[2] != "A" || parts[3].isEmpty() || parts[5].isEmpty())
        return std::nullopt;
    bool ok1, ok2;
    GpsPoint pt;
    pt.lat = toDecimal(parts[3], parts[4], &ok1);
    pt.lon = toDecimal(parts[5], parts[6], &ok2);
    if (!ok1 || !ok2)
        return std::nullopt;
    pt.time = fmtNmeaTime(parts[1]);
    return pt;
}

std::optional<GpsPoint> parseGga(const QString &line)
{
    if (!verifyChecksum(line))
        return std::nullopt;
    const QStringList parts = line.trimmed().split(',');
    if (parts.size() < 10)
        return std::nullopt;
    bool ok = true;
    auto toI = [&ok](const QString &s) { if (s.isEmpty()) return 0; bool o; int v = s.toInt(&o); ok &= o; return v; };
    auto toD = [&ok](const QString &s) -> std::optional<double> {
        if (s.isEmpty()) return std::nullopt;
        bool o; double v = s.toDouble(&o); ok &= o; return v; };
    const int fix = toI(parts[6]);
    GpsPoint pt;
    pt.sats = toI(parts[7]);
    pt.hdop = toD(parts[8]);
    pt.alt  = toD(parts[9]);
    if (!ok || fix == 0 || parts[2].isEmpty() || parts[4].isEmpty())
        return std::nullopt;
    bool ok1, ok2;
    pt.lat = toDecimal(parts[2], parts[3], &ok1);
    pt.lon = toDecimal(parts[4], parts[5], &ok2);
    if (!ok1 || !ok2)
        return std::nullopt;
    pt.time = fmtNmeaTime(parts[1]);
    return pt;
}

std::optional<NmeaFields> decodeFields(const QString &raw)
{
    if (!verifyChecksum(raw))
        return std::nullopt;
    const QString line = raw.trimmed();
    const QString body = line.mid(1, line.indexOf('*') - 1);
    const QStringList parts = body.split(',');
    const QString kind = parts[0].size() == 5 ? parts[0].mid(2) : QString();
    if (kind != "RMC" && kind != "GGA")
        return std::nullopt;
    NmeaFields out;
    out.type = kind;
    auto at = [&parts](int i) { return i < parts.size() ? parts[i] : QString(); };
    auto dbl = [](const QString &s) -> std::optional<double> {
        if (s.isEmpty()) return std::nullopt;
        bool ok; double v = s.toDouble(&ok);
        return ok ? std::optional<double>(v) : std::nullopt; };
    auto latlon = [&](int i) {
        if (at(i).isEmpty() || at(i + 2).isEmpty())
            return;
        bool ok1, ok2;
        const double la = toDecimal(at(i), at(i + 1), &ok1);
        const double lo = toDecimal(at(i + 2), at(i + 3), &ok2);
        if (ok1 && ok2) { out.lat = la; out.lon = lo; }
    };
    const QString t = at(1);
    if (t.size() >= 6)
        out.time = QStringLiteral("%1:%2:%3").arg(t.mid(0, 2), t.mid(2, 2), t.mid(4, 2));
    if (kind == "RMC") {
        out.fix = at(2) == "A";
        latlon(3);
        if (auto v = dbl(at(7))) out.speedKmh = *v * 1.852;
        out.course = dbl(at(8));
        const QString d = at(9);
        bool ok;
        const int yy = d.mid(4, 2).toInt(&ok);
        if (d.size() == 6 && ok)
            out.date = QStringLiteral("%1/%2/%3").arg(d.mid(0, 2), d.mid(2, 2))
                           .arg(yy < 80 ? 2000 + yy : 1900 + yy);
    } else {
        bool ok;
        const int fixq = at(6).isEmpty() ? 0 : at(6).toInt(&ok);
        out.fix = fixq > 0;
        latlon(2);
        if (!at(7).isEmpty()) { const int s = at(7).toInt(&ok); if (ok) out.sats = s; }
        out.hdop = dbl(at(8));
        out.alt  = dbl(at(9));
    }
    return out;
}

QVector<GpsPoint> loadPoints(const QString &filepath)
{
    QFile f(filepath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        throw std::runtime_error(f.errorString().toStdString());
    QVector<GpsPoint> pts;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine());
        std::optional<GpsPoint> pt;
        if (line.startsWith("$GPGGA") || line.startsWith("$GNGGA"))
            pt = parseGga(line);
        else if (line.startsWith("$GPRMC") || line.startsWith("$GNRMC"))
            pt = parseRmc(line);
        if (pt)
            pts.append(*pt);
    }
    return pts;
}

QString fmtDist(double d)
{
    return d >= 1000 ? QString::number(d / 1000, 'f', 1) + " km"
                     : QString::number(d, 'f', 0) + " m";
}

QString fmtElapsed(double s)
{
    const int m = int(std::floor(s / 60));
    const int h = m / 60;
    return h ? QStringLiteral("%1h %2min").arg(h).arg(m % 60, 2, 10, QChar('0'))
             : QStringLiteral("%1 min").arg(m);
}

QString fmtMeasure(double m)
{
    return m < 1000 ? QString::number(m, 'f', 0) + " m"
                    : QString::number(m / 1000, 'f', 3) + " km";
}

QPointF toWebMerc(double lat, double lon)
{
    const double x = qDegreesToRadians(lon) * WEB_MERC_R;
    const double y = std::log(std::tan(qDegreesToRadians(lat) / 2 + M_PI / 4)) * WEB_MERC_R;
    return {x, y};
}

QPointF webMercToLatLon(double x, double y)
{
    const double lon = qRadiansToDegrees(x / WEB_MERC_R);
    const double lat = qRadiansToDegrees(2 * std::atan(std::exp(y / WEB_MERC_R)) - M_PI / 2);
    return {lat, lon};
}

QVector<bool> douglasPeuckerMask(const QVector<double> &xs, const QVector<double> &ys, double epsilon)
{
    const int n = xs.size();
    if (n <= 2)
        return QVector<bool>(n, true);
    QVector<bool> mask(n, false);
    mask[0] = mask[n - 1] = true;
    QVector<QPair<int, int>> stack{{0, n - 1}};
    while (!stack.isEmpty()) {
        const auto [start, end] = stack.takeLast();
        if (end - start <= 1)
            continue;
        const double dx = xs[end] - xs[start];
        const double dy = ys[end] - ys[start];
        const double len = std::hypot(dx, dy);
        if (len < 1e-10)
            continue;
        double best = -1.0;
        int bestIdx = -1;
        for (int i = start + 1; i < end; ++i) {
            const double d = std::abs((ys[i] - ys[start]) * dx - (xs[i] - xs[start]) * dy) / len;
            if (d > best) { best = d; bestIdx = i; }
        }
        if (best > epsilon) {
            mask[bestIdx] = true;
            stack.append({start, bestIdx});
            stack.append({bestIdx, end});
        }
    }
    return mask;
}

} // namespace nmea

// ══════════════════════════════════════════════════════════════════════
//  GpsData
// ══════════════════════════════════════════════════════════════════════

GpsData::GpsData(const QVector<GpsPoint> &pts, const QString &path)
    : filepath(path), filename(QFileInfo(path).fileName()), points(pts)
{
    const int n = points.size();
    if (n == 0)
        return;                      // l'appelant refuse les traces vides

    distances.reserve(n);
    distances.append(0.0);
    for (int i = 1; i < n; ++i)
        distances.append(distances.last() + nmea::haversineM(
            points[i - 1].lat, points[i - 1].lon, points[i].lat, points[i].lon));
    totalDist = distances.last();

    // Altitudes
    QVector<double> valid;
    for (const auto &p : points) {
        alts.append(p.alt);
        if (p.alt) valid.append(*p.alt);
    }
    if (!valid.isEmpty()) {
        altMin = *std::min_element(valid.begin(), valid.end());
        altMax = *std::max_element(valid.begin(), valid.end());
        double s = 0; for (double a : valid) s += a;
        altAvg = s / valid.size();

        // D+ / D− avec seuil de 3 m (bruit GPS)
        constexpr double THRESH = 3.0;
        double dp = 0, dm = 0;
        std::optional<double> ref = alts[0];
        for (int i = 1; i < n; ++i) {
            if (!alts[i]) continue;
            if (!ref) { ref = alts[i]; continue; }
            const double diff = *alts[i] - *ref;
            if (diff >= THRESH) { dp += diff; ref = alts[i]; }
            else if (diff <= -THRESH) { dm += -diff; ref = alts[i]; }
        }
        elevGain = dp;
        elevLoss = dm;
    }

    // Vitesses (km/h) lissées
    QVector<std::optional<double>> raw{std::nullopt};
    for (int i = 1; i < n; ++i) {
        const auto t1 = nmea::parseTimeS(points[i - 1].time);
        const auto t2 = nmea::parseTimeS(points[i].time);
        const double dd = distances[i] - distances[i - 1];
        if (t1 && t2) {
            double dt = *t2 - *t1;
            if (dt < 0) dt += 86400;
            raw.append(dt > 0 ? std::optional<double>(dd / dt * 3.6) : std::nullopt);
        } else {
            raw.append(std::nullopt);
        }
    }
    speeds = nmea::smooth(raw, 5);
    double sSum = 0; int sCnt = 0;
    for (const auto &s : speeds) {
        if (!s) continue;
        spdMax = sCnt ? std::max(spdMax, *s) : *s;
        sSum += *s; ++sCnt;
    }
    spdAvg = sCnt ? sSum / sCnt : 0.0;

    // Durée + temps écoulé par point
    const auto t0 = nmea::parseTimeS(points.first().time);
    const auto tN = nmea::parseTimeS(points.last().time);
    if (t0 && tN) {
        const double d = *tN - *t0;
        durationS = d < 0 ? d + 86400 : d;
    }
    for (const auto &p : points) {
        const auto t = nmea::parseTimeS(p.time);
        if (!t0 || !t) {
            elapsedTimes.append(std::nullopt);
        } else {
            const double e = *t - *t0;
            elapsedTimes.append(e < 0 ? e + 86400 : e);
        }
    }

    xs.reserve(n); ys.reserve(n);
    for (const auto &p : points) {
        const QPointF w = nmea::toWebMerc(p.lat, p.lon);
        xs.append(w.x());
        ys.append(w.y());
    }
}

QStringList GpsData::timeStrs() const
{
    QStringList out;
    for (const auto &p : points) {
        QString t = p.time;
        t.replace(" UTC", "");
        const QStringList parts = t.split(':');
        out.append(parts.size() >= 2 ? parts[0] + ':' + parts[1] : QString());
    }
    return out;
}
