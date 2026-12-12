/*
 * GPS Logger + LoRa Transmitter
 *
 * Lit les trames NMEA depuis un module GPS (SoftwareSerial pins 2/3),
 * les enregistre intégralement sur carte SD (SdFat) et transmet les
 * trames $GPRMC/$GNRMC en temps réel via LoRa (RadioHead RH_RF95,
 * SoftwareSerial pins 5/6).
 *
 * Si le module LoRa est absent ou cesse de répondre, l'enregistrement SD
 * continue normalement (dégradation gracieuse).
 *
 * Bibliothèques requises :
 *   - SdFat     (Bill Greiman)
 *   - RadioHead (Mike McCaulay)
 *
 * ── Câblage GPS ──────────────────────────────────────────────────────
 *   GPS TX  --> Arduino pin 2  (RX Arduino)
 *   GPS RX  --> Arduino pin 3  (TX Arduino)
 *   GPS VCC --> 3.3 V ou 5 V selon le module
 *   GPS GND --> GND
 *
 * ── Câblage module LoRa (interface UART) ─────────────────────────────
 *   LoRa TX --> Arduino pin 5  (RX Arduino)
 *   LoRa RX --> Arduino pin 6  (TX Arduino)
 *   LoRa VCC --> 3.3 V
 *   LoRa GND --> GND
 *
 * ── Câblage SD (SPI) ─────────────────────────────────────────────────
 *   SD CS   --> pin SS  (pin 10 sur Uno/Nano)
 *   SD MOSI --> pin 11
 *   SD MISO --> pin 12
 *   SD SCK  --> pin 13
 *
 * ── LED_BUILTIN (pin 13) ─────────────────────────────────────────────
 *   Indicatif seulement : sur Uno/Nano, la pin 13 est aussi l'horloge SPI
 *   de la carte SD, dont l'activité peut masquer ces états.
 *   Clignote rapidement : initialisation en cours
 *   Clignote lentement  : enregistrement SD OK
 *   Allumée en continu  : erreur SD fatale
 */

#include <SPI.h>
#include <SoftwareSerial.h>
#include "SdFat.h"
#include <RH_RF95.h>

// ── Moniteur USB ─────────────────────────────────────────────────────
// Nettement plus rapide que le GPS : à vitesse égale, l'écho bloque dès
// que son tampon est plein et le retard fait déborder celui du GPS.
#define USB_BAUD     115200

// ── Paramètres GPS ───────────────────────────────────────────────────
#define GPS_RX_PIN   2
#define GPS_TX_PIN   3
#define GPS_BAUD     9600

// ── Paramètres SD ────────────────────────────────────────────────────
#define SD_CS_PIN        SS
#define FILE_BASE_NAME   "GPS"   // max 6 caractères
#define NMEA_BUF_SIZE    96      // norme NMEA : max 82 car.
// Le sync SD (lent) se fait pendant le silence entre deux salves du GPS,
// soit une fois par seconde, pour ne pas faire déborder le tampon de
// réception (64 octets, ~66 ms à 9600 bauds).
#define GPS_IDLE_MS      50UL    // silence marquant la fin d'une salve
#define SYNC_MAX_MS      5000UL  // sync forcé si le GPS n'a jamais de silence

// ── Paramètres LoRa ──────────────────────────────────────────────────
#define LORA_RX_PIN      5
#define LORA_TX_PIN      6
#define LORA_BAUD        57600   // imposé par la bibliothèque (RHUartDriver::init)
#define LORA_FREQ        434.0   // MHz — bande EU433, Grove Ra-02 (SX1278)
// Période d'envoi LoRa (ms), mesurée de début d'envoi à début d'envoi.
// SF7, BW=125 kHz : airtime ≈ 140 ms pour une $GPRMC de 72 octets,
// soit un canal occupé ≈ 1,4 % du temps à 10 s.
// Limites réglementaires : voir ARDUINO.md.
#define LORA_INTERVAL_MS 10000UL
// Les $GPRMC arrivent chaque seconde, à quelques dizaines de ms près :
// sans cette marge, celle attendue à 10 s est souvent jugée trop tôt et
// l'envoi glisse à 11 s. Une demi-période du GPS.
#define LORA_MARGIN_MS   500UL
// Attente maximale de la fin d'un envoi (à augmenter si on passe à un SF
// plus élevé), et nombre d'échecs de suite avant de passer en SD seul.
#define LORA_TX_TIMEOUT_MS 500
#define LORA_MAX_FAILS     3

// ─────────────────────────────────────────────────────────────────────

SoftwareSerial gpsSerial (GPS_RX_PIN,  GPS_TX_PIN);
SoftwareSerial loraSerial(LORA_RX_PIN, LORA_TX_PIN);

SdFat  sd;
SdFile logFile;

RH_RF95<SoftwareSerial> rf95(loraSerial);

// ── Buffer NMEA ──────────────────────────────────────────────────────
char     nmeaBuf[NMEA_BUF_SIZE];
uint8_t  nmeaIdx    = 0;
bool     inSentence = false;

// ── État SD ──────────────────────────────────────────────────────────
bool     sdDirty    = false;   // trames écrites mais pas encore synchronisées
uint32_t lastSync   = 0;
uint32_t lastGpsRx  = 0;       // dernier octet reçu du GPS

// ── État LoRa ────────────────────────────────────────────────────────
bool     loraOk      = false;
uint32_t lastLoraSend = 0;
uint8_t  loraFails    = 0;     // envois sans réponse, de suite

#define sdError(msg) sd.errorHalt(F(msg))

// ─────────────────────────────────────────────────────────────────────
// Retourne vrai si la trame est une $GPRMC ou $GNRMC.
// Ces phrases contiennent : heure, validité, lat, lon, vitesse, cap.
// ─────────────────────────────────────────────────────────────────────
static bool isPositionSentence(const char* buf) {
    return (strncmp(buf, "$GPRMC", 6) == 0 ||
            strncmp(buf, "$GNRMC", 6) == 0);
}

// ─────────────────────────────────────────────────────────────────────
// Vérifie le checksum « *XX » : XOR des octets entre '$' et '*'.
// ─────────────────────────────────────────────────────────────────────
static int8_t hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool checksumOk(const char* buf, uint8_t len) {
    uint8_t sum = 0;
    for (uint8_t i = 1; i < len; i++) {
        if (buf[i] == '*') {
            if (i + 2 >= len) return false;
            int8_t hi = hexVal(buf[i + 1]);
            int8_t lo = hexVal(buf[i + 2]);
            return hi >= 0 && lo >= 0 && sum == (uint8_t)(hi * 16 + lo);
        }
        sum ^= (uint8_t)buf[i];
    }
    return false;   // pas de '*' : trame tronquée
}

// ─────────────────────────────────────────────────────────────────────
// Envoie `len` octets de `buf` via LoRa, avec rate limiting.
// Gère le listen() : GPS écoute par défaut, on bascule sur LoRa
// uniquement pendant l'envoi, puis on revient au GPS.
// L'attente est bornée : un module débranché en route ne doit pas figer
// l'enregistrement SD.
// ─────────────────────────────────────────────────────────────────────
static void sendLoRa(const char* buf, uint8_t len) {
    if (!loraOk) return;

    uint32_t now = millis();
    if (now - lastLoraSend + LORA_MARGIN_MS < LORA_INTERVAL_MS) return;
    lastLoraSend = now;

    loraSerial.listen();
    rf95.send((uint8_t*)buf, len);
    if (rf95.waitPacketSent(LORA_TX_TIMEOUT_MS)) {
        loraFails = 0;
    } else {
        // Sans ce retour en veille, le send() suivant attendrait sans fin
        rf95.setModeIdle();
        if (++loraFails >= LORA_MAX_FAILS) {
            loraOk = false;
            Serial.println(F("LoRa ne repond plus : mode SD seul"));
        }
    }

    // Retour immédiat sur le GPS pour ne pas manquer les trames suivantes
    gpsSerial.listen();
}

// ─────────────────────────────────────────────────────────────────────
// Écrit physiquement sur la carte les trames en attente.
// ─────────────────────────────────────────────────────────────────────
static void syncSd() {
    if (!logFile.sync()) {
        digitalWrite(LED_BUILTIN, HIGH);
        sdError("Erreur sync SD");
    }
    sdDirty  = false;
    lastSync = millis();
    digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
}

// ─────────────────────────────────────────────────────────────────────
void setup() {
    pinMode(LED_BUILTIN, OUTPUT);

    Serial.begin(USB_BAUD);

    // Le GPS doit écouter en priorité
    gpsSerial.begin(GPS_BAUD);
    gpsSerial.listen();

    // Clignotement rapide pendant l'init
    for (uint8_t i = 0; i < 6; i++) {
        digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
        delay(150);
    }

    Serial.println(F("=== GPS Logger + LoRa ==="));

    // ── Init SD ──────────────────────────────────────────────────────
    if (!sd.begin(SD_CS_PIN, SD_SCK_MHZ(50))) {
        digitalWrite(LED_BUILTIN, HIGH);
        sd.initErrorHalt();
    }

    // Trouver un nom de fichier disponible : GPS00.txt → GPS99.txt
    const uint8_t BASE_LEN = sizeof(FILE_BASE_NAME) - 1;
    char fileName[13];
    memcpy(fileName, FILE_BASE_NAME, BASE_LEN);
    fileName[BASE_LEN]     = '0';
    fileName[BASE_LEN + 1] = '0';
    fileName[BASE_LEN + 2] = '.';
    fileName[BASE_LEN + 3] = 't';
    fileName[BASE_LEN + 4] = 'x';
    fileName[BASE_LEN + 5] = 't';
    fileName[BASE_LEN + 6] = '\0';

    while (sd.exists(fileName)) {
        if (fileName[BASE_LEN + 1] != '9') {
            fileName[BASE_LEN + 1]++;
        } else if (fileName[BASE_LEN] != '9') {
            fileName[BASE_LEN + 1] = '0';
            fileName[BASE_LEN]++;
        } else {
            digitalWrite(LED_BUILTIN, HIGH);
            sdError("Plus de noms de fichiers disponibles (GPS00-GPS99 existent)");
        }
    }

    if (!logFile.open(fileName, O_WRONLY | O_CREAT | O_EXCL)) {
        digitalWrite(LED_BUILTIN, HIGH);
        sdError("Impossible d'ouvrir le fichier");
    }

    Serial.print(F("Fichier SD : "));
    Serial.println(fileName);

    // ── Init LoRa ─────────────────────────────────────────────────────
    // On bascule sur loraSerial le temps de l'init, puis retour GPS.
    loraSerial.begin(LORA_BAUD);
    loraSerial.listen();

    if (rf95.init()) {
        rf95.setFrequency(LORA_FREQ);
        loraOk = true;
        Serial.print(F("LoRa OK @ "));
        Serial.print(LORA_FREQ);
        Serial.println(F(" MHz"));
    } else {
        Serial.println(F("LoRa ERREUR — mode SD seul"));
    }

    gpsSerial.listen();

    Serial.println(F("Enregistrement en cours..."));
    lastSync = millis();
}

// ─────────────────────────────────────────────────────────────────────
void loop() {
    while (gpsSerial.available()) {
        char c = (char)gpsSerial.read();
        lastGpsRx = millis();

        // Écho USB pour surveillance
        Serial.write(c);

        // ── Accumulation de la trame NMEA ──
        if (c == '$') {
            nmeaIdx    = 0;
            inSentence = true;
        }

        if (inSentence) {
            if (nmeaIdx < NMEA_BUF_SIZE - 1) {
                nmeaBuf[nmeaIdx++] = c;
            } else {
                // Buffer plein sans '\n' : trame invalide
                inSentence = false;
                nmeaIdx    = 0;
            }

            if (c == '\n') {
                // ── Écriture SD (toutes les trames) ──
                logFile.write((uint8_t*)nmeaBuf, nmeaIdx);
                sdDirty = true;

                // ── Envoi LoRa (GPRMC/GNRMC intactes, rate-limité) ──
                if (isPositionSentence(nmeaBuf) && checksumOk(nmeaBuf, nmeaIdx)) {
                    sendLoRa(nmeaBuf, nmeaIdx);
                }

                inSentence = false;
                nmeaIdx    = 0;
            }
        }
    }

    // ── Sync SD pendant le silence entre deux salves ──
    if (sdDirty && (millis() - lastGpsRx >= GPS_IDLE_MS ||
                    millis() - lastSync  >= SYNC_MAX_MS)) {
        syncSd();
    }
}
