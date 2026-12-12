# Fonctionnalités — GPS Viewer

## Fichier de trace JSON

Le fichier de trace JSON est le document central de l'application. Il regroupe :
- les chemins vers une ou plusieurs traces GPS NMEA (enregistrés relatifs au répertoire
  utilisateur `~/...` pour rester valides si le projet est déplacé)
- toutes les annotations photo (position, miniature, titre, description, angle de vue)
- toutes les annotations note (position, titre, description)

**Opérations disponibles (menu Fichier) :**

| Action | Raccourci | Description |
|--------|-----------|-------------|
| Nouveau parcours… | Ctrl+N | Crée un nouveau fichier JSON vide (réinitialise la session) |
| Ouvrir… | — | Charge un fichier JSON existant (traces GPS + photos + notes) |
| Ajouter une trace GPS… | Ctrl+O | Ajoute une trace NMEA sur la carte courante |
| Enregistrer | Ctrl+S | Sauvegarde dans le fichier actif |
| Enregistrer sous… | Ctrl+Shift+S | Sauvegarde sous un nouveau nom |
| Propriétés du parcours… | Ctrl+I | Modifier le titre et la description du parcours |

- Au **démarrage**, un écran de démarrage (splash screen) s'affiche brièvement pendant le chargement. Un fichier `logo.png` dans le dossier `gps_viewer/` personnalise le logo.
- Au **démarrage** sans argument, le dernier fichier JSON utilisé est rouvert automatiquement (`~/.config/gps_viewer/last_track.txt`)
- **Reprise des dernières traces** : les traces GPS affichées à la fermeture sont rechargées au lancement suivant, même si elles n'ont pas été enregistrées dans le parcours, avec les traces masquées et la sélection du combo « Graphiques » (`~/.config/gps_viewer/session.json`, partagé par les deux versions) ; non appliqué si un fichier est passé en argument
- **Fichiers récents JSON** : menu Fichier → Fichiers récents JSON (10 derniers, persistés dans `~/.config/gps_viewer/recent_tracks.json`)
- **Glisser-déposer** d'un fichier `.txt` / `.nmea` / `.log` directement sur la fenêtre
- **Argument en ligne de commande** : `python3 gps_viewer/gps_viewer.py fichier.txt` (ajoute une trace) ou `python3 gps_viewer/gps_viewer.py parcours.json` (ouvre le parcours)
- La barre de titre indique : `GPS Viewer  [nom.json] — fichier.txt`
- En cas d'erreur au chargement d'un fichier JSON (JSON invalide, trace GPS référencée introuvable) : message détaillé à l'écran et trace complète dans la console, plutôt qu'un échec silencieux

### Format JSON

```json
{
  "gps_files": ["~/gpsloraviewer/gps_viewer/tracks/gps/GPS01.txt"],
  "photos": [
    {
      "lat": 48.123456, "lon": 7.654321,
      "file": "~/gpsloraviewer/gps_viewer/tracks/images/photo_20250101_001.jpg",
      "thumb": "~/gpsloraviewer/gps_viewer/tracks/images/photo_20250101_001_thumb.jpg",
      "titre": "Titre optionnel",
      "description": "Description optionnelle",
      "angle": 90.0
    }
  ],
  "notes": [
    {
      "lat": 48.123456, "lon": 7.654321,
      "titre": "Col de la Schlucht",
      "description": "Vue panoramique à 1 139 m"
    }
  ]
}
```

Les chemins (`gps_files`, `file`, `thumb`) sont enregistrés relatifs au répertoire
utilisateur (`~/...`) plutôt qu'en absolu, pour rester valides si le projet est déplacé
ou renommé. Un chemin situé en dehors de `$HOME` reste enregistré en absolu.

## Traces GPS

- **Plusieurs traces simultanées** : chaque fichier NMEA ajouté est affiché avec une couleur distincte (palette de 8 couleurs cycliques)
- Filtrage automatique des trames invalides (`fix_quality = 0`)
- **Validation du checksum NMEA** (`*XX` en fin de trame) : les trames corrompues sont rejetées silencieusement, avant même le test de validité du fix — protège notamment contre le bruit radio de la réception LoRa
- Chaque trace affiche un marqueur de **départ** (cercle) et d'**arrivée** (carré) dans sa couleur
- La légende indique le nom de chaque fichier ; **cliquer sur un nom** (légende de la carte ou des graphiques) masque ou réaffiche la trace sur la carte, le nom d'une trace masquée étant grisé

### Sélecteur de trace (Graphiques)

Dès que deux traces ou plus sont chargées, un sélecteur **▧ Graphiques :** apparaît dans la barre d'outils :

| Choix | Effet |
|-------|-------|
| Nom d'une trace | Affiche uniquement cette trace sur la carte OSM ; graphiques et statistiques la concernent |
| **Toutes les traces GPS** | Toutes les traces sont visibles sur la carte ; les graphiques superposent les profils de chaque trace avec légende et couleurs distinctes |

## Carte

- Affichage des traces GPS sur une carte interactive rendue nativement (matplotlib + contextily)
- **Zoom à la molette** centré sur le pointeur
- **Pan** par clic gauche + glisser
- **Recentrage** sur toutes les traces : bouton `⌂ Recentrer` (Ctrl+R)

### Fonds de carte disponibles

| Source | Description |
|--------|-------------|
| OpenStreetMap | Carte standard (défaut) |
| Satellite Esri | Vue satellite mondiale |
| Orthophoto IGN | Photographies aériennes IGN France |
| Plan IGN | Cartographie topographique IGN France |

Changement via le bouton `▦ Fond de carte` dans la barre d'outils.

Le chargement des tuiles est asynchrone (ne bloque pas l'interface) et se fait
tuile par tuile : les tuiles apparaissent au fur et à mesure, du centre de la vue vers
les bords, et l'image précédente reste affichée dessous jusqu'à ce que la nouvelle vue
soit complète. Il est protégé par un délai de garde de 20 s sans progression : en cas
de réseau indisponible ou trop lent, le message « Chargement des tuiles… » est remplacé
par une indication d'erreur au lieu de rester affiché indéfiniment.

### Coloration de la trace

Sélectionnable via le bouton `◆ Trace` :

| Mode | Description |
|------|-------------|
| Couleur unie | Couleur de palette par trace (défaut) |
| Altitude | Gradient bleu → vert → jaune → rouge selon l'altitude |
| Vitesse | Gradient vert → orange → rouge selon la vitesse instantanée |

Une colorbar est affichée en incrustation pour les modes dégradés.

### Outils cartographiques

- **Grille de coordonnées** (Ctrl+L) : quadrillage lat/lon adaptatif avec étiquettes, recalculé à chaque zoom/pan
- **Miniature de localisation** (Ctrl+M) : inset en bas à droite affichant la trace complète et un rectangle rouge indiquant la vue courante
- **Mesure de distance** (Ctrl+D) : outil clic-à-clic en mode croix
  - Chaque clic pose un point et affiche le segment ainsi que le cumul total
  - Ligne rubber-band animée avec la distance live entre deux clics
  - Double-clic pour figer la mesure (les segments restent affichés) et démarrer une nouvelle
  - Plusieurs mesures simultanées possibles ; Échap pour tout effacer
  - Distances affichées en mètres (< 1 km) ou kilomètres (3 décimales)

## Curseur rouge et barre de lecture

### Curseur rouge

Le curseur rouge (point) se déplace sur la trace GPS lors du survol des graphiques ou pendant la lecture automatique. À côté du curseur une **boîte d'informations** affiche :

| Ligne | Contenu |
|-------|---------|
| ↑ | Distance parcourue depuis le départ |
| ↓ | Distance restante jusqu'à l'arrivée |
| Δ | Temps écoulé depuis le départ (min ou h min) |
| ◷ | Heure GPS au point courant (HH:MM) |

La boîte est masquable via **Paramétrage → Afficher distance parcourue / restante**.

La même information apparaît dans les annotations des deux graphiques (profil altimétrique et vitesse).

### Barre de lecture « Suivre »

Visible en bas de la carte dès qu'une trace GPS est chargée ; menu **Affichage → Cacher / Afficher la barre de suivi du tracé** (`Ctrl+B`), la cacher met la lecture en pause :

| Contrôle | Description |
|----------|-------------|
| « | Retour au début |
| ▶ / ‖ | Lecture / pause |
| Compteur | Index du point courant / total |
| × 1 / × 2 / × 5 / × 10 | Vitesse de lecture |
| **Scrubber** | Glissière pleine largeur sous les contrôles — clic ou glisser pour se positionner librement ; suspend la lecture en cours et la reprend au relâchement |

- **Pan automatique** : si le curseur sort de la zone visible (ou de la marge configurée), la carte se recentre automatiquement en conservant le niveau de zoom.
- L'émission du signal `playback_index_changed` synchronise le curseur des graphiques et le panneau statistiques en temps réel.

## Annotations photo

- **Mode photo** : bouton `◇ Photo` ou touche `P` — le curseur devient une croix
- Clic sur la carte → sélecteur de fichier image (JPG, PNG, BMP, GIF, TIFF, WebP)
- L'image originale est copiée dans `gps_viewer/tracks/images/`, une miniature 80×80 px est générée
- Chaque annotation affiche une croix rouge et la miniature reliée par une flèche
- **Clic sur la croix ou la miniature** → visionneuse plein format avec :
  - Affichage de l'image (jusqu'à 90 % de l'écran)
  - Coordonnées GPS et chemin du fichier
  - Métadonnées **EXIF** : date de prise, modèle d'appareil, focale
  - Boutons de **rotation** ↶ ↷ (−90° / +90°) sans quitter l'application
  - Champs titre et description éditables
  - Bouton Supprimer (supprime les fichiers + l'entrée JSON)
- **Indicateur de direction** (œil) : survoler une annotation puis :
  - `V` — affiche / masque l'indicateur
  - `W` — tourne de +15°
  - `X` — tourne de −15°
- Les annotations et leurs paramètres sont sauvegardés dans le fichier JSON actif

## Annotations note

- **Mode note** : bouton `✎ Note` ou touche `N` — le curseur devient une croix
- Clic sur la carte → boîte de dialogue avec champ **Titre** et champ **Description**
- Chaque note s'affiche sur la carte sous forme d'un **marqueur orange** (cercle ⌀ 14 px) avec le titre affiché au-dessus dans une étiquette jaune pâle
- **Clic sur le marqueur** → dialogue d'édition pré-rempli avec :
  - Champs Titre et Description modifiables
  - Bouton **✕ Supprimer** pour retirer la note
- Les modes Photo et Note sont **mutuellement exclusifs** : activer l'un désactive l'autre automatiquement
- `Échap` ou re-clic sur le bouton quitte le mode note
- Les notes sont sauvegardées dans le fichier JSON actif (clé `"notes"`) et rechargées au démarrage

## Graphiques

- **Profil altimétrique** : altitude en mètres en fonction de la distance parcourue ; une boîte de texte indique le D+ et le D− de la trace sélectionnée
- **Profil de vitesse** : vitesse en km/h calculée par différentiel Haversine entre trames successives, lissée sur 5 points
- **Mode multi-traces** : quand « Toutes les traces GPS » est sélectionné, les deux graphiques superposent les profils de toutes les traces avec une légende et des couleurs distinctes
- Curseur rouge synchronisé : survoler un graphique déplace le repère sur la carte et réciproquement
- **Annotation curseur** : boîte flottante sur chaque graphique avec distance parcouru/restant, temps écoulé et heure GPS

## Panneau de statistiques

Affiché en permanence à droite de la carte :

| Statistique | Description |
|-------------|-------------|
| Fichier | Nom du fichier GPS actif |
| Points GPS | Nombre de positions valides |
| Distance | Distance totale parcourue (mètres) |
| Durée | Durée de l'enregistrement (h/min/s) |
| Altitude min / max / moyenne | En mètres |
| D+ montée | Dénivelé positif cumulé (seuil 3 m) |
| D− descente | Dénivelé négatif cumulé (seuil 3 m) |
| Vitesse max | En km/h |
| Vitesse moy. | En km/h |

**Bloc curseur** : au survol d'un graphique, affiche en temps réel l'heure, la latitude, la longitude, l'altitude, la vitesse, la distance et le nombre de satellites pour le point courant.

La barre d'état (bas de fenêtre) et la barre d'outils (haut) affichent également le D+ et le D−.

## Réception LoRa en temps réel (LoRa Live)

- Bouton bascule `◎ LoRa Live` dans la barre d'outils : démarre / arrête la réception GPS en direct via un récepteur LoRa branché en USB, sans passer par un fichier intermédiaire
- Boîte de dialogue de connexion : port série (détection automatique `/dev/ttyUSB*` / `/dev/ttyACM*`, saisie manuelle possible) et vitesse (9600 à 115 200 bauds)
- Trames reconnues : `$GPGGA`/`$GNGGA` et `$GPRMC`/`$GNRMC`, checksum vérifié avant écriture sur disque
- **Fenêtre « Données GPS reçues »** (`lora_monitor.py`, ouverte au démarrage de la réception, **Outils → Données GPS reçues (LoRa)…** / `Ctrl+Shift+L`) : petite fenêtre flottante non modale montrant l'âge de la dernière trame (code couleur selon la période d'émission, 10 s par défaut, réglable dans **Préférences → LoRa Live**), l'état du fix GPS, la dernière position décodée (heure/date UTC, lat/lon, vitesse, cap, altitude/satellites/HDOP si GGA) — y compris les trames sans fix, pour vérifier la liaison radio avant d'avoir une position —, le RSSI et le numéro de paquet (lignes `#` du récepteur) avec appréciation bon/moyen/faible, les compteurs de trames (valides, avec fix, rejetées) et les 200 dernières lignes brutes ; la fermer n'arrête pas la réception
- **Panneau Log LoRa Live** (sous les graphiques) : historique des 500 dernières positions reçues (heure, latitude, longitude, altitude, satellites, HDOP), bouton **Vider**
- **Visualisation du déplacement en temps réel** (`map_live.py`) : la trace s'allonge à chaque réception ; le marqueur **glisse** en 1 s de l'ancienne position vers la nouvelle (animation par *blitting* : seuls les éléments live sont redessinés, ~25 images/s sans rendu complet de la carte) et devient une **flèche orientée dans le sens de la marche** dès le 2ᵉ point (cap conservé si le déplacement est < 5 m, bruit GPS) ; étiquette **vitesse** (calculée entre deux réceptions) et **heure UTC** du dernier point
- **Suivi de la position** : bouton `➤ Suivre position` (barre d'outils, visible pendant LoRa Live) ou menu **Navigation → Suivre la position LoRa Live** (`Ctrl+F`, grisé hors réception) ; la carte se recentre quand le mobile sort des 60 % centraux de la vue ; désactivé automatiquement quand on déplace la carte à la main, recocher le bouton recentre sur la dernière position ; au premier point reçu, zoom sur la position (~1 km) si la vue est plus large que 5 km
- Graphiques et statistiques se rafraîchissent toutes les 3 s
- Chaque position reçue est enregistrée dans `tracks/gps/LORA_YYYYMMDD_HHMMSS.txt`
- À l'arrêt de la réception : propose de charger la trace enregistrée sur la carte (si au moins 2 positions valides ont été reçues)
- **Aide en cas d'échec d'ouverture du port** (appli et `lora_receiver.py`, `lora_common.serial_error_hint`) : permission refusée → commande `usermod` pour le groupe réel du port (`dialout`, `uucp`…) ou, si le compte en est déjà membre, rappel de rouvrir la session et commande `sg` pour tester tout de suite ; port occupé par un autre programme ; port introuvable

## Navigation par coordonnées

- Menu **Navigation → Aller aux coordonnées…** (Ctrl+G) ou bouton `◉ Coordonnées`
- **Recherche de lieu par nom** (API Nominatim d'OpenStreetMap) : saisir un nom puis Entrée ou **Rechercher** ; jusqu'à 10 résultats listés, la sélection remplit latitude / longitude et un zoom adapté à l'étendue du lieu, double-clic pour y aller directement (requête en arrière-plan, sans autocomplétion conformément à la politique d'usage de Nominatim)
- Saisie de la latitude et longitude avec 6 décimales
- Champ de collage rapide : coller `48.8566, 2.3522` remplit automatiquement les champs
- Sélecteur de niveau de zoom (1 à 19)
- Un repère rouge est affiché à la position choisie
- Zoom, pan et changement de couche restent fonctionnels après navigation

## Plein écran (F11)

- Menu **Navigation → Plein écran (carte)** ou touche `F11` : la fenêtre passe en plein écran et seule la carte reste affichée (barres de menus / outils / statut, graphiques et panneau de statistiques masqués)
- `F11` à nouveau restaure l'affichage précédent (fenêtre maximisée ou non, panneaux visibles ou non)
- Les raccourcis clavier restent actifs en plein écran

## Vue 3D (Ctrl+3)

Fenêtre indépendante (non bloquante) affichant toutes les traces GPS chargées en trois dimensions.

- Axes **Est / Nord** en mètres (coordonnées Web Mercator centrées sur le centroïde), axe **Altitude** en mètres
- Marqueurs départ (●) et arrivée (■) pour chaque trace
- **Projection horizontale** : chaque trace est également projetée sur le plan du sol (z_floor) avec la même couleur, alpha 0,65 — donne une lecture « vue du dessus » sans changer l'angle de caméra
- **Barre de statistiques** en bas de la fenêtre 3D : nom, distance, D+, D−, altitude min–max pour chaque trace
- Trois **modes de coloration** :

| Mode | Description |
|------|-------------|
| Couleur unie | Couleur fixe par trace (palette cyclique) |
| ▲ Altitude | Gradient de couleur selon l'altitude (colorbar affichée) |
| ⚡ Vitesse | Gradient de couleur selon la vitesse (colorbar affichée) |

- **Courbes de niveau SRTM** : bouton `▲ Courbes` — calcule et affiche les courbes de niveau issues des données SRTM (toutes les 50 m par défaut), avec étiquettes d'altitude
- **Fond de carte OSM** : tuiles OpenStreetMap affichées comme plan horizontal à la base de la scène, téléchargées en arrière-plan (`QThread`) sans bloquer l'interface
  - Bouton toggle `▦ Fond OSM` pour afficher / masquer
  - **Sélecteur de résolution** : Basse (64 px / 4 096 polygones), Moyenne (128 px), Haute (256 px) — changement instantané sans re-téléchargement
  - La surface OSM est automatiquement masquée pendant la rotation pour garantir la fluidité, et réaffichée au relâchement
- **Rotation fluide** : la caméra ne peut pas passer sous le plan horizontal (élévation clampée à ≥ 0°)
- **Zoom à la molette** dans la vue 3D
- Bouton `⌂ Réinitialiser la vue` pour revenir à l'angle par défaut (élev 25°, azim −60°)
- La fenêtre se met à jour automatiquement lors de l'ajout d'une nouvelle trace

### Animation du parcours 3D

Une **barre de lecture** (fond sombre) est affichée sous le canvas 3D :

| Contrôle | Description |
|----------|-------------|
| « | Retour au point de départ |
| ▶ Animer / ‖ Pause | Démarrer ou suspendre l'animation |
| Compteur | `point N / total  │  ↑ dist  │  ↓ dist  │  Δ temps  │  ◷ heure` |
| × 1 / × 2 / × 5 / × 10 | Nombre de points avancés par tick de 100 ms |
| **Scrubber** | Glissière pleine largeur pour se positionner librement |

Pour chaque trace, l'animation affiche trois éléments solidaires :

- **Point 3D** (cercle blanc, bordure couleur de trace) se déplaçant sur la trace en altitude
- **Shadow au sol** (disque couleur de trace, semi-transparent) projeté sur le plan horizontal
- **Ligne verticale pointillée** reliant le point 3D à son ombre au sol, longueur = altitude relative

Le compteur affiche en permanence la distance parcourue, la distance restante, le temps écoulé depuis le départ et l'heure GPS (basés sur la première trace chargée).

## Menu Paramétrage

### Afficher distance parcourue / restante

Bascule (coché par défaut) : affiche ou masque la boîte sombre à côté du curseur rouge sur la carte et dans les deux graphiques.

### Préférences… (Ctrl+,)

Boîte de dialogue avec **application immédiate** de chaque paramètre :

**Carte**

| Paramètre | Valeur par défaut | Description |
|-----------|-------------------|-------------|
| Épaisseur de la trace | 2,5 px | Épaisseur du trait GPS sur la carte |
| Opacité du fond de carte | 100 % | Transparence des tuiles cartographiques (0 = invisible, 100 % = opaque) |
| Taille icônes photo | 0,8 | Facteur de zoom des miniatures photo sur la carte |
| Taille croix photo | 16 px | Taille de la croix rouge marquant chaque photo |
| Taille curseur rouge | 12 px | Diamètre du point rouge se déplaçant sur la trace |
| Marge auto-pan | 0 px | Distance au bord (en pixels) déclenchant le recentrage automatique pendant la lecture (0 = recentrage dès que le curseur sort de la vue) |

**LoRa Live**

| Paramètre | Valeur par défaut | Description |
|-----------|-------------------|-------------|
| Période de réception | 10 s | Intervalle attendu entre deux trames de l'émetteur terrain (`LORA_INTERVAL_MS`) ; seuils de couleur de l'âge de la dernière trame dans la fenêtre « Données GPS reçues » (orange au-delà de 1,5 ×, rouge au-delà de 3 ×) |

**Général**

| Paramètre | Description |
|-----------|-------------|
| Mémoriser la mise en page | Sauvegarde et restaure la taille de la fenêtre et la position des séparateurs entre sessions |

Les préférences sont persistées dans `~/.config/gps_viewer/settings.json`.

## Performances

- **Chargement des tuiles tuile par tuile** (`map_tiles.TileLoader`) : téléchargements en parallèle sur des connexions HTTP keep-alive (2 connexions pour OpenStreetMap, conformément à sa politique d'usage ; 6 pour les autres sources), affichage progressif du centre vers les bords ; les traces sont immédiatement visibles pendant que les tuiles se chargent
- **Repli IPv6 → IPv4 rapide** : sur un réseau où l'IPv6 est annoncé mais ne passe pas, chaque adresse est essayée 1 s au plus en alternant IPv6/IPv4, puis la famille qui répond est mémorisée par serveur (évitait ~40 s d'attente sur le fond Satellite Esri)
- **Réactivité au zoom / pan** : tuiles demandées 120 ms après le dernier cran de molette et au fil du glisser ; les demandes pour des vues déjà quittées sont annulées ; rendus regroupés (au plus un toutes les 60 ms pendant le chargement)
- **Barre de progression** : indicateur pulsé dans la barre de statut pendant le téléchargement
- **Cache LRU en mémoire** : 400 dernières tuiles décodées conservées en RAM — revenir sur une zone ou un niveau de zoom déjà vu est instantané
- **Cache persistant de tuiles** : `~/.cache/gps_viewer/tiles/xyz/` réutilisé entre les sessions (lecture disque dans un pool de threads dédié)
- **Zoom adaptatif** : niveau de zoom calculé depuis la résolution de l'écran (1 pixel de tuile ≈ 1 pixel affiché), plafonné au zoom max de la source et à 120 tuiles par vue
- **Simplification Douglas-Peucker** : epsilon ≈ 1,5 pixel, recalculé à chaque zoom/pan ; activé pour les traces ≥ 500 points

## Cache de tuiles

- Tuiles stockées dans `~/.cache/gps_viewer/tiles/` entre les sessions
- **Outils → Informations sur le cache** : chemin, taille (Mo), nombre de fichiers
- **Outils → Vider le cache** : suppression avec confirmation et affichage de la taille libérée

## Visualisation HTML (gps_viewer/gps_map.py)

- Génère une page HTML autonome avec Folium (Leaflet.js)
- Trace GPS colorée sur OpenStreetMap
- Deux graphiques Chart.js côte à côte : altitude (bleu) et vitesse (vert)
- Curseur synchronisé entre la carte et les graphiques au survol
- Panneau d'informations résumant les statistiques du parcours

## Version C++ / Qt 6 (`gps_viewer_qt/`)

Portage natif de l'application de bureau, avec les mêmes fonctions, menus et raccourcis que la version Python (hors visualisation HTML `gps_map.py` et script en ligne de commande `lora_receiver.py`, qui restent en Python).

- **Compilation / lancement** : `./buildGPSLoRaQt.sh` (options `--test`, `--debug`, `--clean`) puis `./runGPSLoRaQt.sh [parcours.json | trace.txt]`
- **Dépendances réduites** : Qt 6 (Core, Gui, Widgets, Network, Concurrent) ; pas de Python, de matplotlib, de pyserial, de Qt SerialPort ni de Qt Charts
- **Données partagées** avec la version Python : `~/.config/gps_viewer/`, cache `~/.cache/gps_viewer/tiles/` (même arborescence) et parcours JSON au même format
- **Rendu** : carte, graphiques et vue 3D dessinés avec QPainter (projection orthographique pour la 3D)
- **Courbes de niveau** : altitudes lues dans les *Terrain Tiles* AWS (format Terrarium) au lieu du module `srtm`, sans installation
- **Port série LoRa** : accès direct via termios (Linux) ; mêmes messages d'aide en cas d'erreur d'ouverture
- **Tests unitaires** QtTest reprenant l'essentiel des cas de `tests/` (parseur NMEA, `GpsData`, lignes RSSI, aide port série)

Différences de comportement : voir [gps_viewer_qt/README.md](gps_viewer_qt/README.md).

## Système d'acquisition Arduino (`arduino/`)

### Émetteur terrain (`emetteur_gps_lora/emetteur_gps_lora.ino`)

- Lecture des trames NMEA via SoftwareSerial (pins 2/3, 9600 baud)
- Enregistrement de **toutes** les trames sur carte SD via SdFat (CS = pin SS)
- Nommage automatique des fichiers : `GPS00.txt` → `GPS99.txt`
- Synchronisation SD une fois par seconde, entre deux salves du GPS, pour éviter les pertes en cas de coupure
- **Transmission LoRa** : envoi des trames `$GPRMC`/`$GNRMC` via RadioHead RH_RF95 (SoftwareSerial pins 5/6, 434 MHz, SF7)
  - Portée estimée : 2–5 km (SF7, BW=125 kHz, 13 dBm)
  - Un envoi toutes les 10 s — airtime ~140 ms, canal occupé ~1,4 % du temps (limites réglementaires : voir [ARDUINO.md](ARDUINO.md))
  - Filtrage : seules les trames de position sont transmises, toutes sont écrites sur SD
  - Dégradation gracieuse : si le module LoRa est absent, l'enregistrement SD continue normalement
- Indicateur LED : clignotement rapide (init), lent (enregistrement OK), fixe (erreur SD) ; indicatif, car la pin 13 est aussi l'horloge SPI de la carte SD
- Écho des trames sur le port série USB pour surveillance en temps réel

### Récepteur base (`recepteur_lora_usb/recepteur_lora_usb.ino`)

- À flasher sur un **Arduino dédié** (distinct de l'émetteur terrain)
- Reçoit les trames LoRa et les relaie vers le port Serial USB (115200 baud)
- Validation minimale : seuls les paquets commençant par `$` sont relayés
- Affiche le RSSI (corrigé pour la bande 433 MHz) et un compteur de paquets sur des lignes `#` (ignorées par les parseurs NMEA)
- Compatible multi-plateformes : AVR, RP2040, ESP32, SAMD, STM32, nRF52840
- Indicateur LED : flash 50 ms à chaque trame reçue
- **Câblage AVR** : connecteur Grove D5 — LoRa TX → pin 5 (fil jaune), LoRa RX → pin 6 (fil blanc)

### Script de réception PC (`gps_viewer/lora_receiver.py`)

- Lit le port série de l'Arduino récepteur (115 200 baud) via **pyserial**
- Détecte automatiquement le port `/dev/ttyUSB*` ou `/dev/ttyACM*`
- Affiche toutes les lignes en temps réel (trames NMEA + diagnostics RSSI `#`)
- Écrit toute trame NMEA (`$...`) au checksum valide dans `tracks/gps/LORA_YYYYMMDD_HHMMSS.txt` (en pratique `$GPRMC`, seule trame transmise par le firmware terrain) ; affiche le nombre de trames rejetées à l'arrêt
- `flush()` à chaque trame — le fichier est lisible en direct dans GPS Viewer
- Ctrl+C arrête proprement et affiche le nombre de trames enregistrées
- Dépendance : `pip install pyserial`
- Lanceur : `./runLoRaReceiver.sh` (passe tous les arguments au script Python)

### Bibliothèque RadioHead patchée (`arduino/libraries/Grove_LoRa_Radio/`)

La bibliothèque Grove LoRa originale ne compile pas sur AVR (Uno/Nano) : `stdatomic.h` incompatible avec avr-g++ en mode C++. Une version corrigée est versionnée dans le dépôt.

Correctif appliqué dans `RadioHead.h` (~ligne 818) :
- Ajout de `#elif defined(__AVR__)` → utilise `<util/atomic.h>` (avr-libc) au lieu de `<stdatomic.h>`

Installation :
```bash
cp -r arduino/libraries/Grove_LoRa_Radio \
      ~/Arduino/libraries/Grove_-_LoRa_Radio_433MHz_868MHz
```
