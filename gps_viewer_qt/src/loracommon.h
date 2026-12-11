// loracommon.h — Utilitaires LoRa partagés : détection des ports série,
// chemin de sortie, lignes RSSI du récepteur, aide aux erreurs de port.
// Équivalent de lora_common.py.
#pragma once

#include <QString>
#include <QStringList>
#include <optional>
#include <utility>

namespace lora {

constexpr int BAUD_RATE_DEFAULT = 115200;

QStringList detectSerialPorts();            // /dev/ttyUSB*, /dev/ttyACM*
QString     defaultOutputPath();            // tracks/gps/LORA_AAAAMMJJ_HHMMSS.txt

// « # [12] RSSI: -71 dBm » → (n° de paquet, RSSI dBm)
std::optional<std::pair<int, int>> parseRssiLine(const QString &line);
QString rssiQuality(int rssi);              // "bon" / "moyen" / "faible"

// Conseil de résolution pour une erreur d'ouverture du port série (errno),
// ou chaîne vide si l'erreur n'est pas d'un type connu.
QString serialErrorHint(int err, const QString &port,
                        const QString &command = QStringLiteral("./runGPSLoRaQt.sh"));

} // namespace lora
