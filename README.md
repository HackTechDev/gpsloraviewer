# GPS LoRa

Système complet de suivi GPS : acquisition sur le terrain via Arduino, transmission LoRa en temps réel, et visualisation desktop.

L'application de visualisation existe en deux versions aux fonctions identiques, qui partagent la configuration, le cache de tuiles et les parcours :

- **Python / PyQt5** (`gps_viewer/`) : version d'origine, lancée par `./runGPSLoRa.sh` ;
- **C++ / Qt 6** (`gps_viewer_qt/`) : portage natif, compilé par `./buildGPSLoRaQt.sh` et lancé par `./runGPSLoRaQt.sh`.

## Architecture du projet

```
gpsloraviewer/
├── gps_viewer/                    # Application desktop PyQt5
│   ├── gps_viewer.py              #   Point d'entrée principal (MainWindow)
│   ├── app_config.py              #   Chemins de config + persistance (préférences, mise en page, récents)
│   ├── app_menus.py               #   Barre d'outils + menus de la fenêtre principale
│   ├── app_annotations.py         #   Gestion des annotations photo / note (dialogues, copie des photos)
│   ├── gps_nmea.py                #   Parseur NMEA, checksum, formatage
│   ├── map_canvas.py              #   Widget carte (matplotlib + contextily)
│   ├── map_tiles.py               #   Cache/threads de tuiles (OSM, SRTM), Douglas-Peucker
│   ├── map_tools.py               #   Outils de la carte : mesure, annotations photo / note
│   ├── map_live.py                #   Trace temps réel LoRa Live (marqueur animé, cap, suivi)
│   ├── chart_canvas.py            #   Widget graphiques
│   ├── stats_panel.py             #   Panneau de statistiques
│   ├── dialogs.py                 #   Boîtes de dialogue
│   ├── view_3d.py                 #   Vue 3D (matplotlib 3D + OSM)
│   ├── gps_map.py                 #   Générateur carte HTML (Folium)
│   ├── lora_common.py             #   Détection de port, chemin de sortie LoRa (partagé)
│   ├── lora_receiver.py           #   Réception LoRa → fichier NMEA (ligne de commande, pyserial)
│   ├── lora_thread.py             #   Réception LoRa en direct (QThread, intégrée à l'appli)
│   ├── lora_monitor.py            #   Fenêtre « Données GPS reçues » (moniteur de réception LoRa)
│   └── tracks/                    #   Données utilisateur (non versionnées)
│       ├── gps/                   #     Traces NMEA brutes (GPS00.txt… LORA_*.txt)
│       ├── images/                #     Photos annotées + miniatures
│       └── *.json                 #     Fichiers de parcours
├── gps_viewer_qt/                 # Application desktop C++ / Qt 6 (mêmes fonctions)
│   ├── CMakeLists.txt             #   Configuration de compilation (CMake)
│   ├── README.md                  #   Compilation, organisation du code, différences avec Python
│   ├── src/                       #   Sources C++ (un module par fichier Python équivalent)
│   ├── tests/                     #   Tests unitaires QtTest
│   └── build/                     #   Répertoire de compilation (non versionné)
├── arduino/                       # Firmware Arduino
│   ├── README.md                  #   Câblage, installation, réglages
│   ├── emetteur_gps_lora/
│   │   └── emetteur_gps_lora.ino  #   Émetteur terrain (SD + LoRa TX)
│   ├── recepteur_lora_usb/
│   │   └── recepteur_lora_usb.ino #   Récepteur base (LoRa RX → Serial USB)
│   └── libraries/
│       └── Grove_LoRa_Radio/      #   Bibliothèque RadioHead patchée (AVR fix)
├── exemples/                      # Exemples de sketches Arduino
├── tests/                         # Suite pytest (parseur NMEA, géométrie, formatage, aide port série)
├── runGPSLoRa.sh                  # Lanceur de l'application Python (utilise .venv/ s'il existe)
├── buildGPSLoRaQt.sh              # Compilation de l'application C++ / Qt
├── runGPSLoRaQt.sh                # Lanceur de l'application C++ / Qt
├── runLoRaReceiver.sh             # Lanceur du récepteur LoRa en ligne de commande
├── requirements.txt               # Dépendances Python
├── requirements-dev.txt           # + pytest, pour lancer les tests
├── ARDUINO.md                     # Réglages des firmwares Arduino (période d'émission LoRa…)
├── FEATURES.md                    # Description détaillée des fonctionnalités
├── IMPROVEMENTS.md                # Pistes d'amélioration
├── TUTORIAL.md                    # Didacticiel pas à pas
└── USER_GUIDE.md                  # Guide utilisateur
```

## Démarrage rapide

### Lancer l'application (version Python)

```bash
./runGPSLoRa.sh
# ou
python3 gps_viewer/gps_viewer.py
# ou avec un fichier JSON directement :
python3 gps_viewer/gps_viewer.py session.json
```

### Dépendances Python

```bash
# Dans un environnement virtuel (recommandé) :
python3 -m venv .venv
.venv/bin/pip install -r requirements.txt
# runGPSLoRa.sh détecte automatiquement .venv/ s'il existe.

# Ou directement sur le système :
pip install -r requirements.txt
```

### Version C++ / Qt

Dépendances : CMake, un compilateur C++17 et Qt 6 (`sudo apt install cmake ninja-build qt6-base-dev` sous Debian/Ubuntu). Ni Python, ni Qt SerialPort, ni Qt Charts ne sont nécessaires.

```bash
./buildGPSLoRaQt.sh                  # compile (Release) dans gps_viewer_qt/build/
./buildGPSLoRaQt.sh --test           # compile puis lance les tests unitaires
./buildGPSLoRaQt.sh --clean --debug  # recompile tout en mode Debug

./runGPSLoRaQt.sh                    # lance l'application (compile si l'exécutable est absent)
./runGPSLoRaQt.sh session.json       # avec un parcours JSON ou une trace NMEA
```

Détails (organisation du code, différences avec la version Python) : [gps_viewer_qt/README.md](gps_viewer_qt/README.md).

### Tests

Suite `pytest` sur les parties testables sans interface (parseur NMEA,
checksum, géométrie, formatage, modèle `GPSData`, aide aux erreurs de port
série) :

```bash
.venv/bin/pip install -r requirements-dev.txt
.venv/bin/python -m pytest tests/
```

L'essentiel de ces cas est repris en C++ (QtTest) : `./buildGPSLoRaQt.sh --test`.

---

## Système d'acquisition Arduino (`arduino/`)

### Émetteur terrain — `emetteur_gps_lora/emetteur_gps_lora.ino`

À flasher sur l'**Arduino terrain** (avec GPS + SD + module LoRa).

| Composant | Connexion |
|-----------|-----------|
| GPS TX | Pin 2 (RX) |
| GPS RX | Pin 3 (TX) |
| LoRa TX | Pin 5 (RX) |
| LoRa RX | Pin 6 (TX) |
| SD CS | Pin 10 (SS) |
| SD MOSI/MISO/SCK | Pins 11 / 12 / 13 |

**Bibliothèques :** SdFat (Bill Greiman), RadioHead — version patchée fournie dans `arduino/libraries/Grove_LoRa_Radio/`

> **Installation de la bibliothèque RadioHead patchée**
>
> La version originale de la bibliothèque Grove LoRa (`Grove_-_LoRa_Radio_433MHz_868MHz`) ne compile pas sur AVR (Uno/Nano) en raison d'une incompatibilité de `stdatomic.h` avec avr-g++. Une version corrigée est incluse dans ce dépôt.
>
> Copier le dossier dans le répertoire des bibliothèques Arduino :
> ```bash
> cp -r arduino/libraries/Grove_LoRa_Radio \
>       ~/Arduino/libraries/Grove_-_LoRa_Radio_433MHz_868MHz
> ```
> **Correctif appliqué** (`RadioHead.h`, ligne ~818) : ajout d'une garde `#elif defined(__AVR__)` pour utiliser `<util/atomic.h>` (avr-libc) au lieu de `<stdatomic.h>` (C11, non supporté par avr-g++ en mode C++).

- Enregistre **toutes** les trames NMEA sur SD (`GPS00.txt` → `GPS99.txt`)
- Transmet les trames `$GPRMC` via LoRa toutes les **10 s** — SF7 (défaut RadioHead), airtime ~140 ms, canal occupé ~1,4 % du temps ; pour changer cette période (`LORA_INTERVAL_MS`), voir [ARDUINO.md](ARDUINO.md)
- Fonctionne en mode SD seul si le module LoRa est absent

**LED (pin 13) :** clignote rapidement (init) · lentement (OK) · fixe (erreur SD) — indicatif : la pin 13 est aussi l'horloge SPI de la carte SD

### Récepteur base — `recepteur_lora_usb/recepteur_lora_usb.ino`

À flasher sur un **Arduino dédié** connecté au PC.

| Composant | Connexion (AVR) |
|-----------|-----------------|
| LoRa TX | Pin 5 — connecteur Grove D5, fil jaune |
| LoRa RX | Pin 6 — connecteur Grove D5, fil blanc |

- Reçoit les trames LoRa et les relaie vers le port Serial USB (115 200 baud)
- Affiche le RSSI sur des lignes `#` (ignorées par les parseurs NMEA)

**LED (pin 13) :** flash 50 ms à chaque trame reçue

### Réception PC — `lora_receiver.py`

Script Python à lancer sur le PC pour lire le port série du récepteur et enregistrer les trames dans un fichier exploitable par GPS Viewer.

```bash
./runLoRaReceiver.sh                                        # port auto-détecté
./runLoRaReceiver.sh --port /dev/ttyUSB0                    # port explicite
# ou directement :
python3 gps_viewer/lora_receiver.py --port /dev/ttyUSB0
```

- Détecte automatiquement `/dev/ttyUSB*` ou `/dev/ttyACM*`
- Affiche toutes les lignes en temps réel (trames NMEA + diagnostics RSSI)
- Écrit toute trame NMEA (`$...`) dans `gps_viewer/tracks/gps/LORA_YYYYMMDD_HHMMSS.txt` (en pratique `$GPRMC`, seule trame transmise par le firmware terrain)
- Le fichier est utilisable directement dans GPS Viewer
- Ctrl+C pour arrêter proprement

#### Erreur « Permission non accordée » sur `/dev/ttyUSB0`

```
[Errno 13] could not open port /dev/ttyUSB0: [Errno 13] Permission non accordée
```

Sous Linux, les ports série USB appartiennent au groupe `dialout` (Debian/Ubuntu ; `uucp` sur Arch) et ne sont accessibles qu'à ses membres. Ajoutez votre compte au groupe, **une seule fois** :

```bash
sudo usermod -aG dialout $USER
```

puis **fermez et rouvrez votre session** (ou redémarrez) : le nouveau groupe n'est pris en compte qu'à la connexion. Vérifiez avec `id -Gn` que `dialout` apparaît. Pour tester sans fermer la session : `sg dialout -c ./runGPSLoRa.sh` (ou `./runGPSLoRaQt.sh`, `./runLoRaReceiver.sh`).

> Évitez `sudo chmod 666 /dev/ttyUSB0` (perdu à chaque rebranchement) et le lancement de l'application avec `sudo` (configuration et cache créés au nom de root).

Les deux versions de l'application et `lora_receiver.py` détectent cette erreur et affichent ces instructions, adaptées au groupe réel du port et au fait que le compte soit déjà membre du groupe ou non. Ils guident aussi pour un port occupé par un autre programme (moniteur série de l'IDE Arduino…) ou absent.

---

## Application desktop (`gps_viewer/` et `gps_viewer_qt/`)

Les fonctions ci-dessous sont communes aux versions Python et C++ / Qt.

### Carte interactive

- Traces GPS multi-fichiers sur fond de carte (OpenStreetMap, Satellite Esri, IGN)
- Zoom molette, pan, recentrage `⌂` (Ctrl+R)
- Coloration de la trace : couleur unie / altitude / vitesse (gradients + colorbar)
- Grille de coordonnées (Ctrl+L), miniature de localisation (Ctrl+M)
- Outil de mesure de distance clic-à-clic (Ctrl+D)

### Vue 3D (Ctrl+3)

- Traces GPS en 3D (axes Est / Nord / Altitude)
- Fond de carte OSM comme plan horizontal (téléchargement asynchrone)
- Sélecteur de résolution : Basse (64 px) / Moyenne (128 px) / Haute (256 px)
- Caméra bloquée au-dessus du plan horizontal

### Annotations photo

- Clic sur la carte → ajout d'une photo géolocalisée avec miniature, titre, description
- Visionneuse plein format, indicateur de direction orientable

### Graphiques et statistiques

- Profil altimétrique et profil de vitesse synchronisés avec la carte
- Panneau de statistiques : distance, durée, altitude, vitesse
- Bloc curseur temps réel au survol des graphiques

### Fichier de trace JSON

```json
{
  "gps_files": ["~/gpsloraviewer/gps_viewer/tracks/gps/GPS01.txt"],
  "photos": [
    {
      "lat": 48.123456, "lon": 7.654321,
      "file": "~/gpsloraviewer/gps_viewer/tracks/images/photo_001.jpg",
      "thumb": "~/gpsloraviewer/gps_viewer/tracks/images/photo_001_thumb.jpg",
      "titre": "Titre", "description": "...", "angle": 90.0
    }
  ]
}
```

Les chemins sont enregistrés relatifs au répertoire utilisateur (`~/...`) plutôt qu'en
absolu, pour rester valides si le projet est déplacé ou renommé. Un chemin situé en
dehors de `$HOME` reste enregistré en absolu.

### Raccourcis clavier

| Raccourci | Action |
|-----------|--------|
| Ctrl+N | Nouveau parcours |
| Ctrl+O | Ajouter une trace GPS |
| Ctrl+S | Enregistrer |
| Ctrl+Shift+S | Enregistrer sous… |
| Ctrl+I | Propriétés du parcours |
| Ctrl+R | Recentrer sur la trace |
| Ctrl+L | Grille de coordonnées |
| Ctrl+M | Miniature de localisation |
| Ctrl+D | Outil de mesure |
| Ctrl+G | Naviguer vers des coordonnées / rechercher un lieu |
| F11 | Plein écran (carte seule) |
| Ctrl+B | Afficher / cacher la barre de suivi du tracé |
| Ctrl+Shift+L | Fenêtre « Données GPS reçues » (LoRa) |
| Ctrl+F | Suivre la position LoRa Live (pendant la réception) |
| Ctrl+3 | Vue 3D |
| P | Mode annotation photo |
| Échap | Effacer les mesures |

### Fichiers de configuration

| Fichier | Contenu |
|---------|---------|
| `~/.config/gps_viewer/last_track.txt` | Dernier fichier JSON ouvert |
| `~/.config/gps_viewer/recent_tracks.json` | 10 derniers fichiers JSON |
| `~/.config/gps_viewer/session.json` | Traces GPS affichées à la dernière fermeture |
| `~/.config/gps_viewer/settings.json` | Préférences |
| `~/.config/gps_viewer/layout.json` | Mise en page (si « mémoriser la mise en page » est coché) |
| `~/.cache/gps_viewer/tiles/` | Cache persistant des tuiles |

Ces fichiers sont communs aux deux versions de l'application.

### Visualisation HTML (version Python uniquement)

```bash
python3 gps_viewer/gps_map.py gps_viewer/tracks/gps/GPS02.txt
# Génère GPS02_map.html et l'ouvre dans le navigateur
```
