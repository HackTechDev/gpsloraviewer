# GPS Viewer — version C++ / Qt

Portage en C++17 / Qt 6 de l'application de bureau `gps_viewer/gps_viewer.py`
(PyQt5 + matplotlib). Mêmes fonctions, mêmes menus et raccourcis, mêmes
fichiers de données : les deux versions peuvent être utilisées l'une après
l'autre sur les mêmes parcours.

## Compilation et lancement

Dépendances : CMake ≥ 3.19, un compilateur C++17 et Qt 6 (modules Core, Gui,
Widgets, Network, Concurrent ; Test en option pour les tests unitaires).
Qt SerialPort et Qt Charts **ne sont pas nécessaires**.

```bash
# Debian / Ubuntu
sudo apt install cmake ninja-build qt6-base-dev

# Depuis la racine du dépôt
./buildGPSLoRaQt.sh                    # compile (Release)
./buildGPSLoRaQt.sh --test             # compile puis lance les tests
./buildGPSLoRaQt.sh --clean --debug    # recompile tout en mode Debug

./runGPSLoRaQt.sh                      # dernier parcours ouvert
./runGPSLoRaQt.sh mon_parcours.json    # un parcours
./runGPSLoRaQt.sh trace.txt            # une trace NMEA
```

`runGPSLoRaQt.sh` compile automatiquement si l'exécutable n'existe pas
encore ; après une modification du code, relancer `buildGPSLoRaQt.sh`.

Compilation manuelle :

```bash
cd gps_viewer_qt
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

Le répertoire des traces est par défaut `gps_viewer/tracks/` (partagé avec la
version Python). Il se change à la configuration
(`-DGPSV_TRACKS_DIR=/chemin`) ou à l'exécution (variable d'environnement
`GPSV_TRACKS_DIR`).

## Données partagées avec la version Python

| Donnée | Emplacement |
|---|---|
| Préférences, mise en page, fichiers récents, dernier parcours | `~/.config/gps_viewer/` |
| Cache de tuiles (même arborescence, même clé) | `~/.cache/gps_viewer/tiles/` |
| Parcours JSON, traces GPS, photos | `gps_viewer/tracks/` |

Le format JSON des parcours est identique. Les clés sont écrites dans l'ordre
alphabétique, ce qui ne change rien à la lecture.

## Organisation du code (`src/`)

| Fichier | Rôle | Équivalent Python |
|---|---|---|
| `gpsdata` | parsing NMEA, géométrie, modèle `GpsData` | `gps_nmea.py` |
| `appconfig` | chemins, préférences, récents | `app_config.py` |
| `tileloader` | tuiles XYZ : cache mémoire + disque, téléchargement | `map_tiles.py` |
| `elevation` | grille d'altitude, courbes de niveau | `map_tools.py` (SRTM) |
| `mapwidget` | carte 2D, outils, annotations, lecture, LoRa Live | `map_canvas.py`, `map_tools.py`, `map_live.py` |
| `chartwidget`, `statspanel` | graphiques et statistiques | `chart_canvas.py`, `stats_panel.py` |
| `view3d` | vue 3D | `view_3d.py` |
| `dialogs`, `exif` | boîtes de dialogue | `dialogs.py` |
| `lorathread`, `loracommon`, `loramonitor` | réception LoRa série | `lora_thread.py`, `lora_common.py`, `lora_monitor.py` |
| `mainwindow`, `main` | fenêtre principale, menus | `gps_viewer.py`, `app_menus.py`, `app_annotations.py` |

## Différences avec la version Python

- **Rendu** : carte, graphiques et vue 3D sont dessinés avec QPainter au lieu
  de matplotlib / contextily. La vue 3D utilise une projection orthographique
  avec rotation à la souris et zoom à la molette.
- **Courbes de niveau** : les altitudes viennent des *Terrain Tiles* AWS
  (format Terrarium, données SRTM et autres sources) au lieu du module Python
  `srtm`. Aucune installation n'est nécessaire et le cache de tuiles est
  réutilisé.
- **Port série** : lecture directe via termios (Linux), sans Qt SerialPort ni
  pyserial. Les messages d'aide en cas d'erreur sont identiques
  (droits / groupe `dialout`, port occupé, port absent).
- **« Aller aux coordonnées »** : les traces chargées restent affichées.
- **Vue 3D** :
  - Les altitudes manquantes (trames RMC) sont interpolées entre les points
    voisins au lieu d'être remplacées par la médiane, ce qui évite une trace
    en dents de scie.
  - Le fond OSM est recadré sur l'emprise de la scène.
