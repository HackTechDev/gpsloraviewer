// lorathread.h — Thread de réception GPS série (LoRa / NMEA).
// Lit le port série (POSIX termios : Qt SerialPort n'est pas requis), émet
// un signal par point GPS valide et sauvegarde les trames NMEA au checksum
// valide dans un fichier. Équivalent de lora_thread.py.
#pragma once

#include "gpsdata.h"

#include <QThread>
#include <atomic>

class LoraThread : public QThread {
    Q_OBJECT
public:
    LoraThread(const QString &port, int baud, const QString &outputPath, QObject *parent = nullptr);
    ~LoraThread() override;

    QString outputPath() const { return m_outputPath; }
    void stop() { m_running = false; }

signals:
    void pointReceived(const GpsPoint &pt);
    void errorOccurred(const QString &msg);
    // Chaque ligne non vide reçue ; pour les trames '$', validité du checksum
    void lineReceived(const QString &line, bool valid);

protected:
    void run() override;

private:
    void handleLine(const QString &line, class QFile &out);

    QString m_port;
    int     m_baud;
    QString m_outputPath;
    std::atomic<bool> m_running{false};
};

Q_DECLARE_METATYPE(GpsPoint)
