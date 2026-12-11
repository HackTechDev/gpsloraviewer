// Tests de loracommon (lignes RSSI, conseils d'erreur de port série).
// Équivalent C++ de tests/test_lora_common.py.
#include "loracommon.h"

#include <QTest>
#include <cerrno>

class TestLoraCommon : public QObject {
    Q_OBJECT
private slots:
    void rssiLine()
    {
        QCOMPARE(*lora::parseRssiLine("# [12] RSSI: -71 dBm"), std::make_pair(12, -71));
        QCOMPARE(*lora::parseRssiLine("# [3] RSSI: -113 dBm\r"), std::make_pair(3, -113));
        for (const char *l : {"# LoRa OK @ 433.0 MHz", "# recv failed",
                              "$GPRMC,000243.800,V,,,,,0.00,0.00,060180,,,N*4F"})
            QVERIFY(!lora::parseRssiLine(l));
    }

    void rssiQuality()
    {
        QCOMPARE(lora::rssiQuality(-60), QStringLiteral("bon"));
        QCOMPARE(lora::rssiQuality(-90), QStringLiteral("bon"));
        QCOMPARE(lora::rssiQuality(-91), QStringLiteral("moyen"));
        QCOMPARE(lora::rssiQuality(-110), QStringLiteral("moyen"));
        QCOMPARE(lora::rssiQuality(-111), QStringLiteral("faible"));
    }

    void errorHints()
    {
        QVERIFY(lora::serialErrorHint(EBUSY, "/dev/ttyUSB0").contains(QStringLiteral("déjà utilisé")));
        QVERIFY(lora::serialErrorHint(ENOENT, "/dev/ttyUSB0").contains(QStringLiteral("n'existe pas")));
        QVERIFY(lora::serialErrorHint(EIO, "/dev/ttyUSB0").isEmpty());
        // Port inexistant → groupe par défaut « dialout » ; la commande est reprise
        const QString h = lora::serialErrorHint(EACCES, "/dev/nexistepas", "./x.sh");
        QVERIFY(h.contains(QStringLiteral("dialout")));
        QVERIFY(h.contains(QStringLiteral("sg dialout -c ./x.sh")));
    }
};

QTEST_GUILESS_MAIN(TestLoraCommon)
#include "test_loracommon.moc"
