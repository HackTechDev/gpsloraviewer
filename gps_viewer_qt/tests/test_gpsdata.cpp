// Tests de gpsdata (parseur NMEA, géométrie, formatage, GpsData).
// Équivalent C++ de tests/test_gps_nmea.py.
#include "gpsdata.h"

#include <QTemporaryDir>
#include <QTest>

namespace {
const QString GOOD_RMC = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A";
const QString GOOD_GGA = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";

// Remplace le checksum par la valeur correcte (pour isoler un cas de test)
QString withChecksum(const QString &line)
{
    const int star = line.indexOf('*');
    int cs = 0;
    for (QChar c : line.mid(1, star - 1))
        cs ^= c.toLatin1();
    return line.left(star) + QStringLiteral("*%1").arg(cs, 2, 16, QChar('0')).toUpper();
}

GpsPoint pt(double lat, double lon, double alt, const QString &t)
{
    GpsPoint p;
    p.lat = lat; p.lon = lon; p.alt = alt; p.time = t; p.sats = 6; p.hdop = 1.0;
    return p;
}
} // namespace

class TestGpsData : public QObject {
    Q_OBJECT
private slots:
    void checksum()
    {
        QVERIFY(nmea::verifyChecksum(GOOD_RMC));
        QVERIFY(nmea::verifyChecksum(GOOD_GGA));
        QVERIFY(!nmea::verifyChecksum(GOOD_RMC.chopped(2) + "00"));
        QVERIFY(!nmea::verifyChecksum("$GPRMC,123519,A,4807.038,N,01131.000,E"));
        QVERIFY(!nmea::verifyChecksum("GPRMC,123519,A*6A"));
        QVERIFY(nmea::verifyChecksum(GOOD_RMC + "\r\n"));
    }

    void geo()
    {
        QVERIFY(qAbs(nmea::toDecimal("4807.038", "N") - 48.1173) < 1e-4);
        QVERIFY(qAbs(nmea::toDecimal("4807.038", "S") + 48.1173) < 1e-4);
        QCOMPARE(nmea::haversineM(48.85, 2.35, 48.85, 2.35), 0.0);
        const double d = nmea::haversineM(48.8566, 2.3522, 45.7640, 4.8357);
        QVERIFY(d > 390000 && d < 393000);
        const QPointF w = nmea::toWebMerc(48.8566, 2.3522);
        const QPointF ll = nmea::webMercToLatLon(w.x(), w.y());
        QVERIFY(qAbs(ll.x() - 48.8566) < 1e-9);
        QVERIFY(qAbs(ll.y() - 2.3522) < 1e-9);
    }

    void time()
    {
        QCOMPARE(*nmea::parseTimeS("12:35:19 UTC"), 12 * 3600 + 35 * 60 + 19.0);
        QVERIFY(!nmea::parseTimeS("pas une heure"));
    }

    void smooth()
    {
        const auto r = nmea::smooth({1.0, 2.0, 3.0, 4.0, 5.0}, 3);
        const QVector<double> exp{1.5, 2.0, 3.0, 4.0, 4.5};
        for (int i = 0; i < 5; ++i)
            QVERIFY(qAbs(*r[i] - exp[i]) < 1e-12);
        QVERIFY(qAbs(*nmea::smooth({1.0, std::nullopt, 3.0}, 3)[1] - 2.0) < 1e-12);
        const auto none = nmea::smooth({std::nullopt, std::nullopt}, 3);
        QVERIFY(!none[0] && !none[1]);
    }

    void format_data()
    {
        QTest::addColumn<double>("m");
        QTest::addColumn<QString>("exp");
        QTest::newRow("500") << 500.0 << "500 m";
        QTest::newRow("999") << 999.0 << "999 m";
        QTest::newRow("1000") << 1000.0 << "1.0 km";
        QTest::newRow("12345") << 12345.0 << "12.3 km";
    }
    void format()
    {
        QFETCH(double, m);
        QFETCH(QString, exp);
        QCOMPARE(nmea::fmtDist(m), exp);
    }

    void elapsed()
    {
        QCOMPARE(nmea::fmtElapsed(59), QStringLiteral("0 min"));
        QCOMPARE(nmea::fmtElapsed(600), QStringLiteral("10 min"));
        QCOMPARE(nmea::fmtElapsed(3661), QStringLiteral("1h 01min"));
        QCOMPARE(nmea::fmtElapsed(7384), QStringLiteral("2h 03min"));
    }

    void parseRmc()
    {
        const auto p = nmea::parseRmc(GOOD_RMC);
        QVERIFY(p);
        QVERIFY(qAbs(p->lat - 48.1173) < 1e-4);
        QVERIFY(qAbs(p->lon - 11.516666) < 1e-4);
        QCOMPARE(p->time, QStringLiteral("12:35:19 UTC"));
        QVERIFY(!nmea::parseRmc(GOOD_RMC.chopped(2) + "00"));
        QVERIFY(!nmea::parseRmc(withChecksum(QString(GOOD_RMC).replace(",A,", ",V,"))));
        QVERIFY(!nmea::parseRmc("$GPRMC,123519*00"));
    }

    void parseGga()
    {
        const auto p = nmea::parseGga(GOOD_GGA);
        QVERIFY(p);
        QVERIFY(qAbs(*p->alt - 545.4) < 1e-9);
        QCOMPARE(p->sats, 8);
        QVERIFY(qAbs(*p->hdop - 0.9) < 1e-9);
        QVERIFY(!nmea::parseGga(GOOD_GGA.chopped(2) + "00"));
        QVERIFY(!nmea::parseGga(withChecksum(QString(GOOD_GGA).replace(",1,08,", ",0,08,"))));
    }

    void loadPoints()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("trace.txt");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write((QStringList{GOOD_GGA, GOOD_GGA.chopped(2) + "00", GOOD_RMC,
                             "# ligne de diagnostic RSSI, pas une trame NMEA"}.join('\n') + '\n').toUtf8());
        f.close();
        QCOMPARE(nmea::loadPoints(path).size(), 2);
    }

    void gpsDataStats()
    {
        GpsData g({pt(48.8566, 2.3522, 100, "12:00:00 UTC"), pt(48.8576, 2.3522, 110, "12:00:10 UTC"),
                   pt(48.8586, 2.3522, 95, "12:00:20 UTC")},
                  "/tmp/fake.txt");
        QCOMPARE(g.count(), 3);
        QCOMPARE(g.filename, QStringLiteral("fake.txt"));
        QVERIFY(g.totalDist > 0);
        QCOMPARE(*g.altMin, 95.0);
        QCOMPARE(*g.altMax, 110.0);
        QCOMPARE(*g.durationS, 20.0);
    }

    void elevationThreshold()
    {
        GpsData g({pt(48.85, 2.35, 100, "12:00:00 UTC"), pt(48.86, 2.35, 110, "12:00:10 UTC"),
                   pt(48.87, 2.35, 95, "12:00:20 UTC")},
                  "/tmp/fake.txt");
        QVERIFY(qAbs(*g.elevGain - 10.0) < 1e-9);
        QVERIFY(qAbs(*g.elevLoss - 15.0) < 1e-9);
    }

    void emptyGpsData()
    {
        GpsData g({}, "/tmp/vide.txt");
        QCOMPARE(g.count(), 0);
        QCOMPARE(g.totalDist, 0.0);
    }

    void decodeFields()
    {
        const auto nofix = nmea::decodeFields("$GPRMC,000243.800,V,,,,,0.00,0.00,060180,,,N*4F");
        QVERIFY(nofix);
        QCOMPARE(nofix->type, QStringLiteral("RMC"));
        QVERIFY(!nofix->fix);
        QCOMPARE(nofix->time, QStringLiteral("00:02:43"));
        QCOMPARE(nofix->date, QStringLiteral("06/01/1980"));
        QVERIFY(!nofix->lat && !nofix->lon);

        const auto rmc = nmea::decodeFields(GOOD_RMC);
        QVERIFY(rmc && rmc->fix);
        QVERIFY(qAbs(*rmc->lat - 48.1173) < 1e-4);
        QVERIFY(qAbs(*rmc->lon - 11.516667) < 1e-6);
        QVERIFY(qAbs(*rmc->speedKmh - 22.4 * 1.852) < 1e-9);
        QVERIFY(qAbs(*rmc->course - 84.4) < 1e-9);
        QCOMPARE(rmc->date, QStringLiteral("23/03/1994"));

        const auto gga = nmea::decodeFields(GOOD_GGA);
        QVERIFY(gga && gga->fix);
        QCOMPARE(gga->type, QStringLiteral("GGA"));
        QCOMPARE(*gga->sats, 8);
        QVERIFY(qAbs(*gga->hdop - 0.9) < 1e-9);
        QVERIFY(qAbs(*gga->alt - 545.4) < 1e-9);

        for (const QString &l : {QStringLiteral("$GPRMC,000116.7"), GOOD_RMC.chopped(2) + "00",
                                 QStringLiteral("$GPGSV,3,1,11,03,03,111,00,04,15,270,00,06,01,010,00,13,06,292,00*74"),
                                 QStringLiteral("# [3] RSSI: -71 dBm")})
            QVERIFY2(!nmea::decodeFields(l), qPrintable(l));
    }

    void speedBetween()
    {
        GpsPoint p0, p1;
        p0.lat = 48.0; p0.lon = 7.0; p0.time = "12:00:00.00 UTC";
        p1.lat = 48.0 + 100 / 111195.0; p1.lon = 7.0; p1.time = "12:00:10.00 UTC";
        QVERIFY(qAbs(*nmea::speedKmhBetween(p0, p1) / 36.0 - 1) < 1e-3);
        p0.time = "23:59:55 UTC";
        p1.time = "00:00:05 UTC";
        QVERIFY(qAbs(*nmea::speedKmhBetween(p0, p1) / 36.0 - 1) < 1e-3);   // passage de minuit
        p0.time = "12:00:00 UTC";
        for (const char *t : {"12:00:00 UTC", "", "n/a"}) {
            p1.time = t;
            p1.lat = 48.1;
            QVERIFY(!nmea::speedKmhBetween(p0, p1));
        }
    }
};

QTEST_GUILESS_MAIN(TestGpsData)
#include "test_gpsdata.moc"
