# Firmware Arduino — émetteur et récepteur GPS LoRa

Système de suivi GPS en deux parties :

- **`emetteur_gps_lora/emetteur_gps_lora.ino`** — émetteur terrain : enregistre les trames NMEA sur carte SD et les transmet via LoRa en temps réel
- **`recepteur_lora_usb/recepteur_lora_usb.ino`** — récepteur base : reçoit les trames LoRa et les relaie vers le port Serial USB du PC

## Architecture

```
[Arduino Terrain]                    [Arduino Base]
  Module GPS (NMEA 1 Hz)               Serial USB → PC / GPS Viewer
       |                                      |
  emetteur_gps_lora.ino            recepteur_lora_usb.ino
       |                                      |
  SD : GPS00.txt (toutes trames)    Affiche $GPRMC + RSSI
       |                                      |
  LoRa TX -------- 434 MHz ------> LoRa RX
    $GPRMC toutes les 10 s
```

---

## `emetteur_gps_lora.ino` — Émetteur terrain

- Lit les trames NMEA depuis un module GPS
- Enregistre **toutes** les trames sur carte SD (`GPS00.txt` → `GPS99.txt`)
- Transmet les trames `$GPRMC`/`$GNRMC` au checksum valide via LoRa toutes les 10 secondes
- Fonctionne en mode SD seul si le module LoRa est absent

## Bibliothèques requises

| Bibliothèque | Auteur | Installation |
|---|---|---|
| SdFat | Bill Greiman | Arduino Library Manager |
| RadioHead (Grove LoRa) | Mike McCauley / Seeed | Version patchée fournie dans `libraries/Grove_LoRa_Radio/` (voir ci-dessous) |

> **Ne pas installer la bibliothèque Grove LoRa depuis le Library Manager** : la version originale
> (`Grove_-_LoRa_Radio_433MHz_868MHz`) ne compile pas sur AVR (Uno/Nano), `stdatomic.h` étant
> incompatible avec avr-g++ en mode C++. Copier la version corrigée de ce dépôt :
>
> ```bash
> cp -r arduino/libraries/Grove_LoRa_Radio \
>       ~/Arduino/libraries/Grove_-_LoRa_Radio_433MHz_868MHz
> ```
>
> Autre possibilité, sans copie : dans l'IDE Arduino, choisir le dossier `arduino/` de ce dépôt
> comme emplacement du carnet de croquis (Fichier → Préférences). `SdFat` est alors à installer
> depuis cet emplacement (Library Manager).
>
> Correctif appliqué (`RadioHead.h`, ligne ~818) : garde `#elif defined(__AVR__)` utilisant
> `<util/atomic.h>` (avr-libc) au lieu de `<stdatomic.h>`.

## Câblage

### Module GPS

| GPS | Arduino |
|-----|---------|
| TX | Pin 2 (RX) |
| RX | Pin 3 (TX) |
| VCC | 3.3 V ou 5 V selon le module |
| GND | GND |

### Module LoRa (interface UART)

Module utilisé : [Grove LoRa 113060007](https://www.gotronic.fr/art-module-grove-lora-113060007-25947.htm)

| LoRa | Arduino |
|------|---------|
| TX | Pin 5 (RX) |
| RX | Pin 6 (TX) |
| VCC | 3.3 V |
| GND | GND |

### Carte SD (SPI)

| SD | Arduino Uno/Nano |
|----|-----------------|
| CS | Pin 10 (SS) |
| MOSI | Pin 11 |
| MISO | Pin 12 |
| SCK | Pin 13 |

## Paramètres configurables

Dans `emetteur_gps_lora.ino` :

| Constante | Valeur par défaut | Description |
|-----------|-------------------|-------------|
| `GPS_RX_PIN` | 2 | Pin RX du GPS |
| `GPS_TX_PIN` | 3 | Pin TX du GPS |
| `GPS_BAUD` | 9600 | Vitesse du GPS |
| `USB_BAUD` | 115200 | Vitesse du moniteur série USB (doit rester bien supérieure à `GPS_BAUD`) |
| `SD_CS_PIN` | SS (10) | Chip Select SD |
| `FILE_BASE_NAME` | `"GPS"` | Préfixe des fichiers SD |
| `GPS_IDLE_MS` | 50 | Silence du GPS (ms) marquant la fin d'une salve ; le sync SD se fait à ce moment, environ une fois par seconde |
| `SYNC_MAX_MS` | 5000 | Sync SD forcé si le GPS n'a jamais de silence (ms) |
| `LORA_RX_PIN` | 5 | Pin RX du module LoRa |
| `LORA_TX_PIN` | 6 | Pin TX du module LoRa |
| `LORA_FREQ` | 434.0 | Fréquence LoRa (MHz) |
| `LORA_INTERVAL_MS` | 10000 | Intervalle minimum entre deux envois LoRa (ms) |
| `LORA_TX_TIMEOUT_MS` | 500 | Attente maximale de la fin d'un envoi (à augmenter si SF plus élevé) |
| `LORA_MAX_FAILS` | 3 | Échecs d'envoi de suite avant de passer en mode SD seul |

## LED de statut (pin 13)

| Comportement | Signification |
|---|---|
| Clignote rapidement | Initialisation en cours |
| Clignote lentement | Enregistrement SD OK |
| Allumée en continu | Erreur SD fatale |

## Notes

- **Duty cycle LoRa** : la fréquence 434 MHz est soumise à la règlementation EU (1 % duty cycle). L'intervalle de 10 s garantit le respect de cette limite pour des trames GPRMC de ~70 octets.
- **Deux SoftwareSerial sur AVR** : une seule instance peut écouter à la fois. Pendant l'envoi LoRa (~100 ms), les octets GPS entrants sont perdus. Cela est acceptable car le GPS émet à 1 Hz et les envois LoRa sont espacés de 10 s.
- **Dégradation gracieuse** : si le module LoRa ne répond pas au démarrage, le sketch continue en mode SD seul. De même s'il cesse de répondre en cours de route : après 3 envois sans réponse, l'émission est abandonnée jusqu'au prochain redémarrage et l'enregistrement SD continue.

---

## `recepteur_lora_usb.ino` — Récepteur base

À flasher sur un **Arduino dédié** (distinct de l'émetteur terrain). Reçoit les trames LoRa et les relaie vers le port Serial USB à 115200 baud.

### Câblage module LoRa (AVR Uno/Nano)

| LoRa | Arduino |
|------|---------|
| TX | Pin 5 (RX) — connecteur Grove D5, fil jaune |
| RX | Pin 6 (TX) — connecteur Grove D5, fil blanc |
| VCC | 3.3 V |
| GND | GND |

> Brochage défini par `SoftwareSerial SSerial(5, 6)` dans `recepteur_lora_usb.ino`. Le récepteur utilise
> la même bibliothèque RadioHead patchée que l'émetteur.

### Paramètre configurable

| Constante | Valeur | Description |
|-----------|--------|-------------|
| `LORA_FREQ` | 434.0 | Doit être identique à l'émetteur |

### Format de sortie Serial USB (115200 baud)

```
# GPS LoRa Receiver — en attente de trames...
# LoRa OK @ 434.00 MHz
$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A
# [1] RSSI: -67 dBm
$GPRMC,123529,A,4807.045,N,01131.012,E,021.9,084.4,230394,003.1,W*6B
# [2] RSSI: -68 dBm
```

Les lignes `#` sont des diagnostics ; un parseur NMEA standard les ignore.

### LED de statut (pin 13)

| Comportement | Signification |
|---|---|
| Flash 50 ms | Trame NMEA reçue et relayée |

---

## Contenu du dossier

```
arduino/
├── README.md
├── emetteur_gps_lora/
│   └── emetteur_gps_lora.ino  # Émetteur terrain (SD + LoRa TX)
├── recepteur_lora_usb/
│   └── recepteur_lora_usb.ino # Récepteur base (LoRa RX → Serial USB)
└── libraries/
    └── Grove_LoRa_Radio/      # Bibliothèque RadioHead patchée (AVR fix)
```
