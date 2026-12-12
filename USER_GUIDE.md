# Guide d'utilisation — GPS Viewer

## Table des matières

1. [Présentation](#1-présentation)
2. [Démarrage](#2-démarrage)
3. [Créer un nouveau parcours](#3-créer-un-nouveau-parcours)
4. [Ouvrir un parcours existant](#4-ouvrir-un-parcours-existant)
5. [Ajouter des traces GPS](#5-ajouter-des-traces-gps)
6. [La carte interactive](#6-la-carte-interactive)
7. [La barre de lecture « Suivre »](#7-la-barre-de-lecture--suivre-)
8. [Les graphiques](#8-les-graphiques)
9. [Le panneau de statistiques](#9-le-panneau-de-statistiques)
10. [Les annotations photo](#10-les-annotations-photo)
11. [Les annotations note](#11-les-annotations-note)
12. [Outils cartographiques](#12-outils-cartographiques)
13. [La vue 3D](#13-la-vue-3d)
14. [Le menu Paramétrage](#14-le-menu-paramétrage)
15. [Enregistrer et gérer les fichiers](#15-enregistrer-et-gérer-les-fichiers)
16. [Raccourcis clavier](#16-raccourcis-clavier)
17. [Maintenance](#17-maintenance)
18. [Réception LoRa en temps réel](#18-réception-lora-en-temps-réel)

---

## 1. Présentation

GPS Viewer est une application desktop de visualisation de traces GPS. Elle permet de :

- charger une ou plusieurs traces GPS au format NMEA (`.txt`) sur une carte interactive ;
- comparer les profils altimétriques et de vitesse de chaque trace ;
- suivre automatiquement un parcours avec la barre de lecture ;
- annoter la carte avec des photos géolocalisées et des notes textuelles ;
- visualiser le parcours en trois dimensions avec courbes de niveau ;
- sauvegarder l'ensemble (traces + annotations) dans un fichier **parcours** (`.json`).

### Concept de « parcours »

Un **parcours** est un fichier `.json` qui regroupe :
- le titre et la description de la session ;
- les chemins vers les fichiers de traces GPS NMEA ;
- les annotations photo (position, image, titre, description, angle de vue).

C'est le document central de l'application. Les chemins vers les fichiers `.txt` et les photos sont enregistrés relatifs à votre répertoire utilisateur (`~/...`), pour rester valides si le dossier du projet est déplacé ou renommé (un chemin situé en dehors de `$HOME` reste enregistré en absolu). Le parcours peut être partagé ou archivé ; il suffit de conserver les fichiers `.txt` et les photos au même emplacement relatif à `$HOME`.

---

## 2. Démarrage

```bash
# Lancement simple (depuis la racine du projet)
./runGPSLoRa.sh

# Ou directement
python3 gps_viewer/gps_viewer.py

# Avec un fichier JSON en argument
python3 gps_viewer/gps_viewer.py mon_parcours.json
```

### Version C++ / Qt

L'application existe aussi en version native C++ / Qt 6 (`gps_viewer_qt/`), aux fonctions et à l'interface identiques. Elle ne nécessite pas Python : il faut seulement la compiler une fois (CMake, compilateur C++17, Qt 6).

```bash
./buildGPSLoRaQt.sh                  # compilation (à refaire après une mise à jour du code)
./runGPSLoRaQt.sh                    # lancement
./runGPSLoRaQt.sh mon_parcours.json  # avec un parcours ou une trace NMEA
```

Les deux versions partagent les préférences, la liste des fichiers récents, le cache de tuiles et les parcours : on peut passer de l'une à l'autre sans rien convertir. Les quelques différences (source des altitudes des courbes de niveau, rendu de la vue 3D) sont décrites dans [gps_viewer_qt/README.md](gps_viewer_qt/README.md).

Au démarrage sans argument, l'application rouvre automatiquement le **dernier parcours utilisé** et recharge les **traces GPS affichées à la dernière fermeture**, même si vous ne les aviez pas enregistrées dans le parcours. Les traces masquées le restent et la sélection du combo **▧ Graphiques :** est conservée. Le fichier du parcours n'est pas modifié : utilisez `Ctrl+S` pour y ajouter définitivement les traces.

Un écran de démarrage s'affiche brièvement pendant le chargement. Pour personnaliser le logo, placez un fichier `logo.png` (carré, idéalement 96 × 96 px ou plus) dans le dossier `gps_viewer/` (utilisé par les deux versions).

---

## 3. Créer un nouveau parcours

**Fichier → Nouveau parcours…** (`Ctrl+N`)

1. Une fenêtre de sélection de fichier s'ouvre — choisissez l'emplacement et le nom du fichier `.json` à créer.
2. Une boîte de dialogue vous propose de saisir un **titre** et une **description** (optionnels).
3. L'application se réinitialise : carte vide, graphiques vides, statistiques vides.
4. Le nouveau parcours est enregistré immédiatement et ajouté aux fichiers récents.

Vous pouvez ensuite ajouter des traces GPS et des annotations photo.

### Modifier le titre et la description

**Fichier → Propriétés du parcours…** (`Ctrl+I`) à tout moment pour modifier le titre et la description. Le titre apparaît dans la barre de titre de la fenêtre.

---

## 4. Ouvrir un parcours existant

**Fichier → Ouvrir…**

Sélectionnez un fichier `.json` existant. Les traces GPS et les annotations photo sont chargées automatiquement.

### Fichiers récents

**Fichier → Fichiers récents JSON** liste les 10 derniers parcours utilisés pour un accès rapide.

### Glisser-déposer

Il est possible de **glisser-déposer** un fichier `.txt` ou `.json` directement sur la fenêtre pour le charger.

---

## 5. Ajouter des traces GPS

### Ajouter une trace

**Fichier → Ajouter une trace GPS…** (`Ctrl+O`) ou bouton **☰ Trace GPS** dans la barre d'outils.

Sélectionnez un fichier NMEA (`.txt`, `.nmea`, `.log`). La trace s'affiche immédiatement sur la carte en attendant le chargement des tuiles de fond.

- Seules les trames `$GPGGA` avec un fix GPS valide sont lues.
- Les points sans fix (`fix_quality = 0`) sont automatiquement filtrés.

### Plusieurs traces simultanées

Répétez l'opération autant de fois que nécessaire. Chaque trace est affichée dans une couleur différente (palette de 8 couleurs cycliques). Un marqueur **●** indique le départ et un marqueur **■** indique l'arrivée de chaque trace.

Une **légende** apparaît en haut à gauche de la carte avec le nom de chaque fichier.

**Cliquez sur un nom** dans la légende pour masquer la trace sur la carte (le nom devient grisé) ; cliquez à nouveau pour la réafficher. Les noms de la légende des graphiques, en mode **Toutes les traces GPS**, fonctionnent de la même façon ; les profils restent affichés dans les graphiques. Sélectionner une trace masquée dans le combo **▧ Graphiques :** la réaffiche.

### Sélectionner la trace analysée

Dès que deux traces ou plus sont chargées, un sélecteur **▧ Graphiques :** apparaît dans la barre d'outils :

| Choix | Effet sur la carte | Effet sur les graphiques |
|-------|-------------------|--------------------------|
| Nom d'une trace | Seule cette trace est visible | Profils altimétrique et vitesse de cette trace uniquement |
| **Toutes les traces GPS** | Toutes les traces sont affichées | Les profils de toutes les traces sont superposés avec légende |

---

## 6. La carte interactive

### Navigation

| Geste | Action |
|-------|--------|
| Molette souris | Zoom avant / arrière centré sur le pointeur |
| Clic-glisser | Déplacer la vue (pan) |
| Bouton **⌂ Recentrer** (`Ctrl+R`) | Revenir à la vue initiale centrée sur toutes les traces |

### Fonds de carte

Le bouton **▦ Fond de carte** dans la barre d'outils permet de choisir parmi :

| Source | Description |
|--------|-------------|
| OpenStreetMap | Carte standard avec routes et bâtiments (défaut) |
| Satellite (Esri) | Vue satellite mondiale |
| Orthophoto IGN | Photographies aériennes IGN (France) |
| Plan IGN | Cartographie topographique IGN (France) |

Les tuiles s'affichent au fur et à mesure de leur arrivée, en commençant par le centre de la vue ; pendant un zoom, l'image précédente reste visible (agrandie ou réduite) jusqu'à ce que les nouvelles tuiles soient là. Les tuiles téléchargées sont mises en **cache** en mémoire (retour instantané sur une zone déjà vue) et sur le disque (`~/.cache/gps_viewer/tiles/`), où elles sont réutilisées lors des sessions suivantes.

> Si le message « Chargement des tuiles… » persiste plus de 20 secondes, l'application
> affiche « Tuiles indisponibles » à la place — cela indique un problème réseau (pas de
> connexion, serveur injoignable). La carte reste utilisable (trace, graphiques,
> annotations) même sans fond de carte.

### Coloration de la trace

Le bouton **◆ Trace** dans la barre d'outils propose trois modes de coloration :

| Mode | Description |
|------|-------------|
| Couleur unie | Couleur fixe par trace (comportement par défaut) |
| ▲ Altitude | Gradient bleu → vert → jaune → rouge selon l'altitude |
| ⚡ Vitesse | Gradient vert → orange → rouge selon la vitesse |

### Boîte d'informations du curseur

Lorsque le curseur rouge se déplace sur la trace (via les graphiques ou la barre de lecture), une **boîte sombre** apparaît à côté du point rouge et affiche :

| Icône | Information |
|-------|-------------|
| ↑ | Distance parcourue depuis le départ |
| ↓ | Distance restante jusqu'à l'arrivée |
| Δ | Temps écoulé depuis le départ (ex : `42 min` ou `1h 07min`) |
| ◷ | Heure GPS au point courant (HH:MM) |

Cette boîte est masquable via **Paramétrage → Afficher distance parcourue / restante**.

---

## 7. La barre de lecture « Suivre »

La barre de lecture apparaît **automatiquement** en bas de la carte dès qu'une trace GPS est chargée.

Pour libérer la carte, **Affichage → Cacher la barre de suivi du tracé** (`Ctrl+B`) ; l'entrée devient alors **Afficher la barre de suivi du tracé**. Cacher la barre met la lecture en pause.

### Contrôles

| Élément | Description |
|---------|-------------|
| « | Revenir au point de départ |
| ▶ | Démarrer la lecture (le bouton devient ‖) |
| ‖ | Mettre en pause |
| Compteur | Affiche la position courante / nombre total de points |
| × 1 / × 2 / × 5 / × 10 | Sélectionner la vitesse de lecture |
| **Scrubber** (barre de progression) | Cliquer ou glisser pour se positionner librement sur la trace |

### Scrubber

La barre de progression sous les boutons représente l'intégralité de la trace. La tête bleue indique la position courante.

- **Clic** sur la barre → saute immédiatement à ce point ; le curseur rouge, les graphiques et la boîte d'informations se mettent à jour instantanément.
- **Glisser** → scrubbing continu ; le curseur suit en temps réel pendant le glissement.
- **Pendant la lecture** : glisser suspend automatiquement le timer et le reprend au relâchement depuis la nouvelle position.

### Pan automatique

Pendant la lecture, si le curseur rouge sort de la zone visible (ou dépasse la marge configurée), la carte se **recentre automatiquement** sur le curseur en conservant le niveau de zoom.

La marge de déclenchement est configurable dans **Paramétrage → Préférences…** (paramètre *Marge auto-pan*, en pixels).

### Synchronisation

Pendant la lecture, le curseur des deux graphiques et les valeurs du panneau statistiques (bloc CURSEUR) sont mis à jour en temps réel.

---

## 8. Les graphiques

### Profil altimétrique et profil de vitesse

Les deux graphiques en bas de fenêtre affichent respectivement :
- l'**altitude** (en mètres) en fonction de la distance parcourue ; une boîte de texte indique le D+ et le D−
- la **vitesse** (en km/h, lissée sur 5 points) en fonction de la distance

### Curseur synchronisé

Survolez un graphique avec la souris : un **trait rouge vertical** se déplace simultanément sur le graphique et le curseur rouge se positionne sur la trace GPS dans la carte. Le panneau de statistiques à droite affiche les valeurs en temps réel.

Une **boîte d'annotation** flottante s'affiche sur chaque graphique avec la même information que la boîte de la carte (distance parcourue, distance restante, temps écoulé, heure GPS).

### Mode multi-traces

Quand **Toutes les traces GPS** est sélectionné dans le combo **▧ Graphiques :**, les deux graphiques superposent les profils de toutes les traces avec une légende et des couleurs distinctes. Le curseur n'est pas actif dans ce mode.

### Changer la trace affichée

Utilisez le sélecteur **▧ Graphiques :** dans la barre d'outils (visible avec 2+ traces) pour choisir quelle trace est analysée dans les graphiques et les statistiques.

---

## 9. Le panneau de statistiques

Le panneau à droite affiche deux blocs :

**STATISTIQUES** — valeurs globales de la trace sélectionnée :

| Champ | Description |
|-------|-------------|
| Fichier | Nom du fichier NMEA |
| Points GPS | Nombre de positions valides |
| Distance | Distance totale en mètres |
| Durée | Durée totale de l'enregistrement |
| Altitude min / max | Altitudes extrêmes |
| Alt. moyenne | Altitude moyenne |
| D+ montée | Dénivelé positif cumulé (seuil 3 m) |
| D− descente | Dénivelé négatif cumulé (seuil 3 m) |
| Vitesse max | Vitesse maximale enregistrée |
| Vitesse moy. | Vitesse moyenne |

**CURSEUR** — valeurs en temps réel lors du survol d'un graphique ou pendant la lecture :
heure GPS, latitude, longitude, altitude, vitesse, distance cumulée, nombre de satellites.

> Le D+ et le D− sont également affichés dans la **barre d'outils** (en haut) et dans la **barre d'état** (en bas de fenêtre).

---

## 10. Les annotations photo

### Placer une photo

1. Activez le **mode photo** : bouton **◇ Photo** dans la barre d'outils, ou touche `P`.
   Le curseur de la carte prend la forme d'une croix.
2. **Cliquez** à l'endroit souhaité sur la carte.
3. Un sélecteur de fichier s'ouvre — choisissez votre image (JPG, PNG, BMP, GIF, TIFF, WebP).
4. L'image est copiée dans `tracks/images/` et une miniature 80 × 80 px est générée.
5. Une **croix rouge** et la miniature apparaissent sur la carte, reliées par une flèche.

### Consulter et modifier une annotation

Cliquez sur la croix rouge ou la miniature d'une annotation pour ouvrir la **visionneuse** :
- aperçu de la photo en plein format ;
- **métadonnées EXIF** : date de prise, modèle d'appareil, focale (si disponibles) ;
- boutons de **rotation** ↶ (−90°) et ↷ (+90°) pour corriger l'orientation de la photo ;
- champs **Titre** et **Description** éditables ;
- bouton **Supprimer** pour retirer l'annotation (les fichiers image sont également supprimés).

### Indicateur de direction (œil)

L'indicateur de direction matérialise l'angle de vue au moment de la prise de photo.

| Action | Touche |
|--------|--------|
| Survoler une annotation | — (hover) |
| Afficher / masquer l'indicateur | `V` |
| Tourner de +15° | `W` |
| Tourner de −15° | `X` |

---

## 11. Les annotations note

### Placer une note

1. Activez le **mode note** : bouton **✎ Note** dans la barre d'outils, ou touche `N`.
   Le curseur de la carte prend la forme d'une croix.
2. **Cliquez** à l'endroit souhaité sur la carte.
3. Une boîte de dialogue s'ouvre — saisissez un **Titre** et une **Description** (optionnelle).
4. Cliquez **Enregistrer** : un **marqueur orange** apparaît sur la carte avec le titre affiché au-dessus dans une étiquette jaune pâle.

> Les modes Photo et Note sont **mutuellement exclusifs** : activer l'un désactive l'autre automatiquement.
> `Échap` ou re-clic sur le bouton **✎ Note** quitte le mode note.

### Modifier ou supprimer une note

Cliquez sur le **marqueur orange** d'une note pour ouvrir le dialogue d'édition :
- champs **Titre** et **Description** pré-remplis et modifiables ;
- bouton **✕ Supprimer** pour retirer définitivement la note.

### Sauvegarde

Les notes sont automatiquement sauvegardées dans le fichier parcours JSON (clé `"notes"`) et rechargées à la prochaine ouverture du parcours.

---

## 12. Outils cartographiques

### Grille de coordonnées (`Ctrl+L`)

Affiche / masque un quadrillage latitude / longitude adaptatif avec étiquettes de coordonnées. Le pas s'ajuste automatiquement au niveau de zoom.

### Miniature de localisation (`Ctrl+M`)

Affiche une vue d'ensemble de la trace dans un coin de la carte. Un rectangle rouge indique la portion actuellement visible.

### Mesure de distance (`Ctrl+D`)

Outil de mesure clic-à-clic :

1. Activez l'outil (bouton **↔ Mesure** ou `Ctrl+D`).
2. **Premier clic** : pose le point A.
3. **Déplacez** la souris : une ligne animée et la distance live s'affichent dans la barre de statut.
4. **Deuxième clic** : fige la mesure (la distance s'affiche sur la carte).
5. Vous pouvez enchaîner plusieurs mesures indépendantes.
6. Appuyez sur `Échap` pour effacer toutes les mesures.

### Navigation par coordonnées (`Ctrl+G`)

**Navigation → Aller aux coordonnées…** ou bouton **◉ Coordonnées**.

Saisissez une latitude et une longitude décimales (ou collez `48.8566, 2.3522`), choisissez le niveau de zoom, et la carte se centre sur ce point avec un repère rouge.

Vous pouvez aussi **rechercher un lieu par son nom** (champ *Rechercher un lieu*, puis Entrée ou **Rechercher**) : la recherche utilise le service Nominatim d'OpenStreetMap (connexion Internet requise). Cliquez sur un résultat pour remplir les coordonnées et le zoom, ou double-cliquez pour y aller directement.

### Plein écran (`F11`)

**Navigation → Plein écran (carte)** ou `F11` : affiche uniquement la carte en plein écran. Appuyez de nouveau sur `F11` pour revenir à l'affichage normal.

---

## 13. La vue 3D

**Navigation → Vue 3D** (`Ctrl+3`) ouvre une fenêtre 3D indépendante et non bloquante.

- La fenêtre affiche toutes les traces GPS chargées avec les axes Est / Nord (en mètres) et l'axe Altitude.
- Les marqueurs **●** (départ) et **■** (arrivée) sont visibles pour chaque trace.
- Chaque trace est aussi **projetée sur le plan du sol** (vue du dessus) avec la même couleur, permettant de lire le trajet à plat sans changer l'angle de caméra.
- Une **barre de statistiques** en bas indique pour chaque trace : distance, D+, D−, altitude min–max.

### Modes de coloration

Sélectionnables via les boutons en haut de la fenêtre :

| Mode | Description |
|------|-------------|
| Couleur unie | Couleur fixe par trace |
| ▲ Altitude | Gradient selon l'altitude, colorbar affichée |
| ⚡ Vitesse | Gradient selon la vitesse, colorbar affichée |

### Fond de carte OSM

Le bouton **▦ Fond OSM** ajoute un plan OpenStreetMap en base de la scène 3D :
- Masqué automatiquement pendant la rotation pour la fluidité, réaffiché au relâchement.
- Trois résolutions disponibles : **Basse** (64 px), **Moyenne** (128 px), **Haute** (256 px).

### Courbes de niveau SRTM

Le bouton **▲ Courbes** calcule et affiche les courbes de niveau issues des données d'altitude SRTM, espacées de 50 m, avec étiquettes d'altitude sur la carte.

### Animation du parcours

Une **barre de lecture** (fond sombre) sous le canvas 3D permet de rejouer le parcours :

| Contrôle | Description |
|----------|-------------|
| « | Retour au point de départ |
| ▶ Animer | Démarrer l'animation (devient ‖ Pause) |
| ‖ Pause | Suspendre l'animation |
| × 1 / × 2 / × 5 / × 10 | Vitesse de lecture (points par tick de 100 ms) |
| **Scrubber** | Glissière pleine largeur — cliquer ou glisser pour se positionner |

Pendant l'animation, trois éléments se déplacent en synchronisation pour chaque trace :

| Élément | Description |
|---------|-------------|
| **Point 3D** | Cercle blanc avec bordure colorée, positionné à l'altitude réelle |
| **Shadow** | Disque de la couleur de la trace, projeté sur le plan du sol |
| **Ligne verticale** | Trait pointillé reliant le point 3D à son ombre — longueur = altitude relative |

Le compteur affiche en permanence :

```
point 42 / 1 247  │  ↑ 1,3 km  ↓ 5,8 km  │  Δ 23 min  │  ◷ 09:42
```

> Les indicateurs ↑ ↓ Δ ◷ sont basés sur la première trace chargée.
> Glisser le scrubber pendant la lecture suspend le timer et le reprend au relâchement.

### Navigation 3D

| Geste | Action |
|-------|--------|
| Clic-glisser | Rotation de la caméra |
| Molette | Zoom avant / arrière |
| Bouton **⌂ Réinitialiser la vue** | Retour à l'angle par défaut (élév. 25°, azim. −60°) |

> La caméra ne peut pas passer sous le plan horizontal (élévation ≥ 0°).

---

## 14. Le menu Paramétrage

### Afficher distance parcourue / restante

Bascule cochée par défaut. Décochez pour masquer la **boîte d'informations** (distance, temps, heure) à côté du curseur rouge sur la carte et dans les graphiques.

### Préférences… (`Ctrl+,`)

La boîte de dialogue Préférences applique chaque modification **immédiatement** (pas besoin de valider).

**Paramètres Carte**

| Paramètre | Valeur par défaut | Description |
|-----------|-------------------|-------------|
| Épaisseur de la trace | 2,5 px | Épaisseur du trait GPS sur la carte |
| Opacité fond de carte | 100 % | Transparence des tuiles (glissière 0–100 %) |
| Taille icônes photo | 0,8 | Facteur de zoom des miniatures sur la carte |
| Taille croix photo | 16 px | Taille de la croix rouge des annotations photo |
| Taille curseur rouge | 12 px | Diamètre du point rouge se déplaçant sur la trace |
| Marge auto-pan | 0 px | Distance au bord déclenchant le recentrage automatique pendant la lecture (0 = seulement quand le curseur sort de la vue) |

**Paramètre LoRa Live**

| Paramètre | Défaut | Description |
|-----------|--------|-------------|
| Période de réception | 10 s | Intervalle attendu entre deux trames de l'émetteur terrain (`LORA_INTERVAL_MS` du firmware, voir [ARDUINO.md](ARDUINO.md)). Sert au code couleur « Dernière trame il y a … s » de la fenêtre « Données GPS reçues » : vert jusqu'à 1,5 × la période, orange jusqu'à 3 ×, rouge au-delà |

**Paramètre Général**

| Paramètre | Description |
|-----------|-------------|
| Mémoriser la mise en page | Si coché, la taille de la fenêtre et la position des séparateurs sont restaurées à la prochaine ouverture |

> Les préférences sont enregistrées dans `~/.config/gps_viewer/settings.json`.
> La mise en page est enregistrée dans `~/.config/gps_viewer/layout.json`.

---

## 15. Enregistrer et gérer les fichiers

| Action | Raccourci | Description |
|--------|-----------|-------------|
| **Enregistrer** | `Ctrl+S` | Sauvegarde dans le fichier parcours actif |
| **Enregistrer sous…** | `Ctrl+Shift+S` | Sauvegarde dans un nouveau fichier |
| **Nouveau parcours…** | `Ctrl+N` | Réinitialise et crée un nouveau fichier |
| **Ouvrir…** | — | Charge un fichier parcours existant |

L'application **sauvegarde automatiquement** après chaque ajout ou modification d'annotation photo.

La **barre de titre** affiche toujours le fichier parcours actif et la trace GPS chargée :
```
GPS Viewer  [mon_parcours.json]  Mon titre  — GPS03.txt
```

---

## 16. Raccourcis clavier

| Raccourci | Action |
|-----------|--------|
| `Ctrl+N` | Nouveau parcours |
| `Ctrl+O` | Ajouter une trace GPS |
| `Ctrl+S` | Enregistrer |
| `Ctrl+Shift+S` | Enregistrer sous… |
| `Ctrl+I` | Propriétés du parcours (titre / description) |
| `Ctrl+R` | Recentrer la carte sur la trace |
| `Ctrl+T` | Changer le fond de carte |
| `Ctrl+L` | Afficher / masquer la grille de coordonnées |
| `Ctrl+M` | Afficher / masquer la miniature |
| `Ctrl+D` | Activer / désactiver l'outil de mesure |
| `Ctrl+G` | Naviguer vers des coordonnées / rechercher un lieu |
| `F11` | Plein écran (carte seule) |
| `Ctrl+B` | Afficher / cacher la barre de suivi du tracé |
| `Ctrl+Shift+L` | Fenêtre « Données GPS reçues » (LoRa) |
| `Ctrl+F` | Suivre la position LoRa Live (pendant la réception) |
| `Ctrl+3` | Ouvrir / fermer la vue 3D |
| `Ctrl+,` | Ouvrir les Préférences |
| `Ctrl+Q` | Quitter |
| `P` | Activer / désactiver le mode annotation photo |
| `N` | Activer / désactiver le mode annotation note |
| `V` | Afficher / masquer l'indicateur de direction (œil) |
| `W` | Tourner l'indicateur de +15° |
| `X` | Tourner l'indicateur de −15° |
| `Échap` | Quitter le mode photo / note / mesure (ou effacer les mesures) |

---

## 17. Maintenance

### Cache de tuiles

Les tuiles cartographiques sont stockées dans `~/.cache/gps_viewer/tiles/`.

- **Outils → Informations sur le cache** : affiche le chemin, la taille en Mo et le nombre de fichiers.
- **Outils → Vider le cache** : supprime toutes les tuiles (confirmation demandée). Les tuiles seront re-téléchargées à la prochaine utilisation.

### Fichiers de configuration

| Fichier | Contenu |
|---------|---------|
| `~/.config/gps_viewer/last_track.txt` | Chemin du dernier parcours ouvert |
| `~/.config/gps_viewer/recent_tracks.json` | Liste des 10 derniers parcours utilisés |
| `~/.config/gps_viewer/session.json` | Traces GPS affichées à la dernière fermeture |
| `~/.config/gps_viewer/settings.json` | Préférences (épaisseur trace, opacité, tailles, marge auto-pan…) |
| `~/.config/gps_viewer/layout.json` | Mise en page (taille fenêtre, position des séparateurs) |
| `~/.cache/gps_viewer/tiles/` | Cache persistant des tuiles cartographiques |

### Structure des fichiers du projet

```
gpsloraviewer/
├── gps_viewer/
│   ├── gps_viewer.py      # Fenêtre principale + point d'entrée
│   ├── app_config.py      # Config + persistance (préférences, mise en page, récents)
│   ├── app_menus.py       # Barre d'outils + menus
│   ├── app_annotations.py # Annotations photo / note côté fenêtre (dialogues)
│   ├── map_canvas.py      # Widget carte (matplotlib + contextily)
│   ├── map_tiles.py       # Cache/threads de tuiles (OSM, SRTM), Douglas-Peucker
│   ├── map_tools.py       # Outils de la carte : mesure, photos, notes
│   ├── map_live.py        # Trace temps réel LoRa Live (marqueur animé, suivi)
│   ├── chart_canvas.py    # Graphiques altitude / vitesse
│   ├── stats_panel.py     # Panneau de statistiques
│   ├── gps_nmea.py        # Parseur NMEA, checksum, modèle de données GPS
│   ├── dialogs.py         # Boîtes de dialogue (coordonnées, photo, parcours, préférences)
│   ├── view_3d.py         # Vue 3D (matplotlib mpl_toolkits)
│   ├── gps_map.py         # Générateur de carte HTML autonome (Folium)
│   ├── lora_common.py     # Détection de port, chemin de sortie LoRa (partagé)
│   ├── lora_receiver.py   # Réception LoRa → fichier NMEA (ligne de commande)
│   ├── lora_thread.py     # Réception LoRa en direct (QThread, intégrée à l'appli)
│   ├── lora_monitor.py    # Fenêtre « Données GPS reçues » (moniteur LoRa)
│   ├── logo.png           # Logo du splash screen (à créer)
│   └── tracks/            # Données utilisateur (non versionnées)
│       ├── gps/           # Traces NMEA brutes
│       ├── images/        # Photos annotées et leurs miniatures
│       └── *.json         # Fichiers de parcours
├── gps_viewer_qt/         # Même application en C++ / Qt 6
│   ├── src/               # Sources C++
│   ├── tests/             # Tests unitaires QtTest
│   └── build/             # Répertoire de compilation (non versionné)
├── arduino/               # Firmware Arduino
│   ├── emetteur_gps_lora/ # Émetteur terrain (GPS + SD + LoRa)
│   ├── recepteur_lora_usb/ # Récepteur base (LoRa → USB)
│   └── libraries/         # Bibliothèque RadioHead patchée
├── runGPSLoRa.sh          # Lanceur de l'application Python (racine du projet)
├── buildGPSLoRaQt.sh      # Compilation de l'application C++ / Qt
├── runGPSLoRaQt.sh        # Lanceur de l'application C++ / Qt
├── runLoRaReceiver.sh     # Lanceur du récepteur LoRa en ligne de commande
└── requirements.txt       # Dépendances Python
```

---

## 18. Réception LoRa en temps réel

En plus du script en ligne de commande `lora_receiver.py` (voir le README du projet),
l'application peut recevoir et afficher les positions GPS **directement dans son
interface**, sans fichier intermédiaire.

### Démarrer la réception

1. Branchez l'Arduino récepteur LoRa en USB.
2. Cliquez sur le bouton bascule **◎ LoRa Live** dans la barre d'outils.
3. Une boîte de dialogue s'ouvre :
   - **Port série** : détecté automatiquement (`/dev/ttyUSB*` / `/dev/ttyACM*`) ou saisi manuellement.
   - **Vitesse (baud)** : 115200 par défaut (doit correspondre au firmware Arduino).
4. Cliquez **Connecter**.

**Ce que vous devez voir :**
- Un panneau **Log LoRa Live** apparaît sous les graphiques, listant chaque position reçue (heure, latitude, longitude, altitude, satellites, HDOP).
- La trace s'affiche en direct sur la carte au fur et à mesure des réceptions : le marqueur **glisse** vers chaque nouvelle position et se transforme en **flèche** orientée dans le sens de la marche ; une étiquette indique la **vitesse** et l'**heure UTC** du dernier point.
- La carte **suit la position** (bouton **➤ Suivre position** coché dans la barre d'outils) : elle se recentre quand le mobile approche du bord, et zoome sur lui au premier point reçu si elle affichait une vue très large. Déplacer la carte à la main désactive le suivi, pour regarder ailleurs sans être ramené ; recochez **➤ Suivre position** pour revenir sur le mobile. Le même réglage est accessible par le menu **Navigation → Suivre la position LoRa Live** ou le raccourci `Ctrl+F`, pratique si la fenêtre est trop étroite pour afficher le bouton (il se retrouve alors derrière la flèche **»** au bout de la barre d'outils).
- Les graphiques et le panneau de statistiques se rafraîchissent toutes les 3 secondes.
- La barre d'outils affiche `⬤  LoRa Live — N pts`.

### Fenêtre « Données GPS reçues »

Au démarrage de la réception, une petite fenêtre flottante **Données GPS reçues** s'ouvre en haut à droite. Elle montre en direct ce qu'envoie le récepteur, **même quand le GPS n'a pas encore de fix** : c'est le moyen de vérifier que la liaison radio fonctionne avant que les positions n'apparaissent sur la carte.

- **État** : port utilisé, temps écoulé depuis la dernière trame (vert tant qu'il reste proche de la période d'émission — 10 s par défaut, réglable dans **Préférences → LoRa Live** —, orange puis rouge si les trames n'arrivent plus) et état du **fix GPS** (valide, ou « pas de fix — l'émetteur attend les satellites »).
- **Dernière position décodée** : heure et date UTC, latitude, longitude, vitesse, cap ; altitude, satellites et HDOP si des trames GGA sont reçues. Sans fix, les champs de position affichent `—` plutôt qu'une ancienne position.
- **Liaison radio** : RSSI du dernier paquet (bon ≥ −90 dBm, moyen jusqu'à −110 dBm, faible en dessous) et numéro de paquet, lus sur les lignes de diagnostic `#` du récepteur ; compteurs de trames NMEA valides, avec fix et rejetées (checksum invalide).
- **Trames brutes reçues** : les 200 dernières lignes, diagnostics compris ; les trames corrompues sont marquées `✕`. Bouton **Vider**.

Fermer la fenêtre **n'arrête pas** la réception. Pour la rouvrir : **Outils → Données GPS reçues (LoRa)…** (`Ctrl+Shift+L`). Après l'arrêt de la réception, elle indique « Réception arrêtée » et garde les dernières données affichées.

### Arrêter la réception

Re-cliquez sur **◎ LoRa Live**. Si au moins deux positions valides ont été reçues, l'application propose de charger la trace enregistrée (`tracks/gps/LORA_YYYYMMDD_HHMMSS.txt`) sur la carte, comme n'importe quelle autre trace GPS.

> Le bouton **Vider** du panneau de log efface l'historique affiché sans arrêter la réception.

### Dépannage : « Permission non accordée » sur le port série

Si la connexion échoue avec `[Errno 13] … Permission non accordée: '/dev/ttyUSB0'`, votre compte n'a pas le droit d'ouvrir le port : sous Linux, les ports série USB sont réservés au groupe `dialout` (Debian/Ubuntu ; `uucp` sur Arch).

1. Ajoutez votre compte au groupe (une seule fois) :
   ```bash
   sudo usermod -aG dialout $USER
   ```
2. **Fermez puis rouvrez votre session** (ou redémarrez) : l'appartenance au groupe n'est prise en compte qu'à la connexion. `id -Gn` doit alors lister `dialout`.
3. Pour tester sans fermer la session : `sg dialout -c ./runGPSLoRa.sh` (version C++ : `sg dialout -c ./runGPSLoRaQt.sh`).

Le message d'erreur de l'application indique directement la marche à suivre : il nomme le groupe réel du port et précise, si vous êtes déjà membre du groupe, qu'il ne reste qu'à rouvrir la session. Il guide aussi pour un port **déjà utilisé** (moniteur série de l'IDE Arduino, `lora_receiver.py` lancé en parallèle…) ou **introuvable** (Arduino débranché, câble USB d'alimentation seule).

> N'utilisez pas `sudo ./runGPSLoRa.sh` ni `sudo chmod 666 /dev/ttyUSB0` : le premier crée configuration et cache au nom de root, le second est perdu à chaque rebranchement.
