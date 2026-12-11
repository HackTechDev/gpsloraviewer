// loramonitor.h — Fenêtre flottante « Données GPS reçues » : dernière
// position décodée (même sans fix), signal radio, compteurs et trames
// brutes. La fermer n'arrête pas la réception. Équivalent de lora_monitor.py.
#pragma once

#include "gpsdata.h"

#include <QElapsedTimer>
#include <QMap>
#include <QTimer>
#include <QWidget>

class QLabel;
class QPlainTextEdit;

// L'émetteur terrain transmet une trame toutes les 10 s (gps_lora_logger.ino,
// LORA_INTERVAL_MS) — à garder en phase, voir ARDUINO.md
constexpr int LORA_PERIOD_S = 10;

class LoraMonitorWindow : public QWidget {
    Q_OBJECT
public:
    explicit LoraMonitorWindow(QWidget *parent = nullptr);
    void reset();
    void receptionStarted(const QString &port, int baud);
    void receptionStopped();

public slots:
    void onLine(const QString &line, bool valid);

private:
    void showFields(const NmeaFields &f);
    void showRssi();
    void refreshCounts();
    void refreshAge();

    QLabel *m_state, *m_age, *m_fix, *m_rssiLbl, *m_counts;
    QMap<QString, QLabel *> m_vals;
    QPlainTextEdit *m_raw;
    QTimer m_ageTimer;
    QElapsedTimer m_lastRx;
    bool m_hasRx = false;
    bool m_active = false;
    QString m_portDesc;
    int m_nLines = 0, m_nNmea = 0, m_nBad = 0, m_nFix = 0;
    int m_rssiPkt = 0, m_rssi = 0;
};
