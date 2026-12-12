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

// Période d'émission par défaut de l'émetteur terrain (emetteur_gps_lora.ino,
// LORA_INTERVAL_MS) ; réglable dans Paramétrage → Préférences → LoRa Live
constexpr int LORA_DEFAULT_PERIOD_S = 10;

class LoraMonitorWindow : public QWidget {
    Q_OBJECT
public:
    explicit LoraMonitorWindow(QWidget *parent = nullptr);
    void reset();
    void receptionStarted(const QString &port, int baud);
    void receptionStopped();
    void setPeriod(int seconds);   // période d'émission attendue (seuils de couleur)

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
    int m_periodS = LORA_DEFAULT_PERIOD_S;
    QString m_portDesc;
    int m_nLines = 0, m_nNmea = 0, m_nBad = 0, m_nFix = 0;
    int m_rssiPkt = 0, m_rssi = 0;
};
