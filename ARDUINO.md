# Arduino — installation de l'IDE et réglages du firmware

Installation de l'IDE Arduino sous Linux, cartes et câblage de l'émetteur et
du récepteur, et paramètres modifiables des firmwares de `arduino/`. Les bibliothèques et le
câblage général sont décrits dans le
[README](README.md#système-dacquisition-arduino-arduino).

## Installer l'IDE Arduino (Ubuntu)

Procédure pour l'AppImage de l'IDE Arduino 2 (téléchargée depuis
[arduino.cc](https://www.arduino.cc/en/software)), sous Ubuntu 26.04. Adapter le
nom du fichier à la version téléchargée.

```bash
chmod +x arduino-ide_2.3.11_Linux_64bit.AppImage
./arduino-ide_2.3.11_Linux_64bit.AppImage
```

### Erreur `error loading libfuse.so.2`

L'AppImage a besoin de FUSE 2, alors qu'Ubuntu n'installe que FUSE 3 :

```bash
sudo apt install libfuse2t64
```

Ne pas installer le paquet `fuse`, souvent conseillé en ligne : il peut remplacer
`fuse3`, dont le bureau a besoin.

### Erreur `The SUID sandbox helper binary was found, but is not configured correctly`

Ubuntu restreint les espaces de noms utilisateur, dont l'IDE se sert pour son
bac à sable. Le conseil du message (`chrome-sandbox` en mode 4755) n'est pas
applicable : ce fichier est dans un dossier temporaire en lecture seule, recréé à
chaque lancement. Deux solutions :

- **Simple** — lancer l'IDE sans bac à sable. Cela désactive une protection
  interne de l'IDE : à réserver à une AppImage venant d'arduino.cc.

  ```bash
  ./arduino-ide_2.3.11_Linux_64bit.AppImage --no-sandbox
  ```

- **Plus propre** (non testée) — autoriser uniquement cette application dans
  AppArmor, en adaptant le chemin de l'AppImage, puis la lancer sans option :

  ```bash
  sudo tee /etc/apparmor.d/arduino-ide >/dev/null <<'EOF'
  abi <abi/4.0>,
  include <tunables/global>

  profile arduino-ide /home/UTILISATEUR/ARDUINO/arduino-ide_*.AppImage flags=(unconfined) {
    userns,
    include if exists <local/arduino-ide>
  }
  EOF
  sudo apparmor_parser -r /etc/apparmor.d/arduino-ide
  ```

  Pour l'annuler :

  ```bash
  sudo apparmor_parser -R /etc/apparmor.d/arduino-ide
  sudo rm /etc/apparmor.d/arduino-ide
  ```

Éviter `sysctl kernel.apparmor_restrict_unprivileged_userns=0` : cette commande
lève la protection pour tous les programmes.

L'avertissement `zenity` / `GLib-WARNING` affiché au lancement est sans gravité.

### Préparer l'IDE pour ce projet

1. **Fichier → Préférences** : choisir le dossier `arduino/` de ce dépôt comme
   emplacement du carnet de croquis. La bibliothèque LoRa corrigée
   (`arduino/libraries/Grove_LoRa_Radio/`) est alors trouvée sans copie.
2. **Gestionnaire de cartes** : installer **Arduino AVR Boards**.
3. **Gestionnaire de bibliothèques** : installer **SdFat** (Bill Greiman), après
   l'étape 1 pour qu'elle aille dans `arduino/libraries/SdFat/` (ignoré par git).
   Ne pas installer la bibliothèque Grove LoRa proposée : elle ne compile pas sur
   Uno/Nano.
4. Ouvrir `emetteur_gps_lora.ino` ou `recepteur_lora_usb.ino`, choisir la carte
   (voir ci-dessous : Lotus pour l'émetteur, Seeeduino v3.0 pour le récepteur) et
   le port, puis **Vérifier** (✓) et **Téléverser** (→).

Si le port série est refusé, ajouter le compte au groupe `dialout`, puis rouvrir la
session :

```bash
sudo usermod -aG dialout $USER
```

Avant de flasher le récepteur, arrêter LoRa Live dans GPS Viewer : un seul
programme peut utiliser le port à la fois. Le moniteur série se règle sur
**115200 bauds** pour les deux programmes.

## Carte de l'émetteur : Seeeduino Lotus v1.1

L'émetteur utilise une [Seeeduino Lotus v1.1](https://wiki.seeedstudio.com/Seeeduino_Lotus)
(Seeed Studio), compatible avec l'Arduino Uno : ATmega328P à 5 V, 32 Ko de
mémoire programme, 2 Ko de RAM, connecteurs Grove intégrés. Le firmware
fonctionne sans modification des pins.

### Réglages de l'IDE

- **Carte** : Arduino AVR Boards → **Arduino Uno**.
- **Port** : `/dev/ttyUSB0` en général (convertisseur USB CP2102N). Si le
  récepteur est aussi branché, le débrancher pour ne pas les confondre.

Mémoire utilisée, compilé pour Arduino Uno (AVR Boards 1.8.8, SdFat 2.3.0) :

| Programme | Mémoire programme | RAM | RAM libre |
|-----------|-------------------|-----|-----------|
| `emetteur_gps_lora` | 16 078 octets (49 %) | 1 447 octets (70 %) | 601 octets |
| `recepteur_lora_usb` | 6 038 octets (18 %) | 633 octets (30 %) | 1 415 octets |

La RAM libre de l'émetteur est limitée : éviter d'y ajouter de gros tampons.

### Câblage

| Module | Branchement sur la Lotus | Pins |
|--------|--------------------------|------|
| GPS | connecteur Grove **D2** | TX du GPS → 2, RX du GPS → 3 |
| LoRa | connecteur Grove **D5** | TX du module → 5, RX du module → 6 |
| Carte SD | barrettes latérales | CS 10, MOSI 11, MISO 12, SCK 13 (+ alimentation et GND) |

Un connecteur Grove numérique porte deux pins consécutives (D2 : 2 et 3 ; D5 :
5 et 6). C'est la convention Grove habituelle, à contrôler sur la carte si un
module ne répond pas. Laisser libres les connecteurs **D3, D4 et D6**, qui
partagent une pin avec le GPS ou le LoRa.

### Tensions

La Lotus fonctionne en **5 V** :

- **Carte SD** : utiliser un module avec adaptateur de niveau 5 V → 3,3 V. Un
  simple support relié directement aux pins peut abîmer la carte.
- **GPS** : vérifier que le module accepte le 5 V, en alimentation et sur sa
  pin RX.
- **LoRa** : le module Grove 113060007 est vendu pour 3,3 V ou 5 V.

Brancher l'antenne LoRa **avant** la mise sous tension : émettre sans antenne
peut endommager le module.

## Carte du récepteur : Seeeduino v3.0

Le récepteur utilise une [Seeeduino v3.0](https://wiki.seeedstudio.com/Seeeduino_v3.0/)
(Seeed Studio) : ATmega328 à 16 MHz, 32 Ko de mémoire programme, 2 Ko de RAM,
convertisseur USB FTDI FT232R. Le firmware fonctionne sans modification, mais la
carte se règle et se câble autrement que la Lotus.

### Interrupteurs de la carte

| Interrupteur | Position | Raison |
|--------------|----------|--------|
| `3V3_VCC_5V` | **5V** | tension normale pour un ATmega328 à 16 MHz |
| `M_RST_AUTO` | **AUTO** | l'IDE peut redémarrer la carte pour téléverser |

### Réglages de l'IDE

- **Carte** : Arduino AVR Boards → **Arduino Duemilanove or Diecimila**, et non
  Arduino Uno : le programme de démarrage (bootloader) communique à 57600 bauds
  au lieu de 115200.
- **Processeur** : **ATmega328P**.
- **Port** : `/dev/ttyUSB0` en général.

Mémoire utilisée par `recepteur_lora_usb` : 6 038 octets de programme (19 %) et
633 octets de RAM (30 %).

### Câblage

Seul le module LoRa est à brancher, **sur les barrettes**, avec un câble Grove
vers fils mâles ou des fils séparés :

| Module LoRa | Seeeduino v3.0 |
|-------------|----------------|
| TX (fil jaune) | pin **5** |
| RX (fil blanc) | pin **6** |
| VCC (fil rouge) | 5V |
| GND (fil noir) | GND |

Ne pas utiliser les deux connecteurs Grove de la carte : l'un est en I2C (A4 et
A5), l'autre en UART, normalement relié aux pins 0 et 1 déjà prises par l'USB.

Câbler la carte débranchée, et brancher l'antenne LoRa avant la mise sous
tension.

## Vérifier l'émetteur au moniteur série

Régler le moniteur série sur **115200 bauds**, puis appuyer sur RESET. Si la
carte SD et le module LoRa répondent, on obtient :

```
=== GPS Logger + LoRa ===
Fichier SD : GPSxx.txt
LoRa OK @ 434.00 MHz
Enregistrement en cours...
$GPGGA,...
```

- `LoRa ERREUR — mode SD seul` : le module LoRa ne répond pas, vérifier son
  branchement.
- Texte lisible à 9600 bauds mais pas à 115200 : la carte contient encore
  l'ancien firmware. **Vérifier** (✓) ne fait que compiler, il faut
  **Téléverser** (→).

### Le GPS ne capte aucun satellite

Trames reçues dans ce cas :

```
$GPGGA,001608.799,,,,,0,0,,,M,,M,,*40
$GPGSA,A,1,,,,,,,,,,,,,,,*1E
$GPGSV,1,1,00*79
$GPRMC,001608.799,V,,,,,0.00,0.00,060180,,,N*4A
```

Si les trames défilent ainsi, la liaison entre le GPS et l'Arduino fonctionne :
c'est la réception des satellites qui manque.

| Champ | Signification |
|-------|---------------|
| `V` dans `$GPRMC` | position non valide (`A` = valide) |
| `00` à la fin de `$GPGSV,1,1,00` | aucun satellite visible |
| `060180` dans `$GPRMC` | 6 janvier 1980, date par défaut : le GPS n'a pas encore reçu la date |
| `001608.799` | heure non réglée, probablement comptée depuis l'allumage (ici 16 min) |

Que faire :

1. Aller dehors, à ciel dégagé, loin des murs : à l'intérieur, un GPS ne capte
   souvent rien.
2. Vérifier l'antenne : face céramique vers le ciel, ou connecteur bien enfoncé
   si elle est séparée. L'éloigner du module LoRa et de son antenne.
3. Laisser le GPS allumé sans le déplacer pendant 5 minutes, voire 15 la
   première fois.

Le nombre de satellites de `$GPGSV` monte en premier, puis `$GPRMC` passe de `V`
à `A` et les coordonnées apparaissent. Si `$GPGSV` reste à `00` après 15 minutes
dehors, vérifier l'antenne, l'alimentation, puis le module GPS lui-même.

## Vérifier le récepteur au moniteur série

Moniteur série à **115200 bauds**, émetteur allumé à quelques mètres :

```
# GPS LoRa Receiver — en attente de trames...
# LoRa OK @ 434.00 MHz
$GPRMC,001608.799,V,,,,,0.00,0.00,060180,,,N*4A
# [1] RSSI: -60 dBm
```

Une trame arrive toutes les 10 s environ. Le test fonctionne aussi à
l'intérieur : l'émetteur envoie les trames même sans position valide (`V`).

- `not in sync` au téléversement : vérifier l'interrupteur `M_RST_AUTO` et la
  carte choisie. Si le message persiste, essayer Arduino Uno, au cas où le
  bootloader aurait été remplacé.
- `# ERREUR : init LoRa echouee` : vérifier les fils des pins 5 et 6, souvent
  inversés, puis l'alimentation du module.
- `LoRa OK` mais aucune trame : vérifier que l'émetteur affiche aussi `LoRa OK`
  au démarrage et que `LORA_FREQ` est identique dans les deux programmes.

Fermer le moniteur série avant de lancer LoRa Live dans GPS Viewer.

## Période d'émission LoRa (`LORA_INTERVAL_MS`)

L'émetteur terrain (`arduino/emetteur_gps_lora/emetteur_gps_lora.ino`) enregistre sur la
carte SD **toutes** les trames du GPS (une par seconde), mais n'en envoie par
LoRa qu'**une toutes les 10 secondes** : la fenêtre « Données GPS reçues » et
la trace LoRa Live de GPS Viewer se mettent donc à jour toutes les 10 s.

La période est fixée par une constante, ligne 76 :

```c
#define LORA_INTERVAL_MS 10000UL   // en millisecondes
```

`sendLoRa()` ignore toute trame `$GPRMC` arrivant moins de `LORA_INTERVAL_MS`
après le début du dernier envoi, avec une tolérance de 0,5 s (`LORA_MARGIN_MS`).
Sans elle, la trame attendue à 10 s arrivait souvent juste trop tôt : la période
réelle de l'ancien firmware était de 11 à 12 s. Si la `$GPRMC` attendue est
abîmée, c'est la suivante qui est envoyée, une seconde plus tard.

### Modifier la valeur

1. Dans `arduino/emetteur_gps_lora/emetteur_gps_lora.ino`, changer la valeur, par exemple
   pour 5 s :
   ```c
   #define LORA_INTERVAL_MS 5000UL
   ```
   Mettre aussi à jour le commentaire au-dessus (lignes 72-75), qui justifie
   la valeur par le taux d'occupation du canal.
2. Dans GPS Viewer, **Paramétrage → Préférences… → LoRa Live**, régler
   **Période de réception** à la même valeur en secondes (ici 5 s). Le réglage
   est enregistré dans `~/.config/gps_viewer/settings.json` (clé
   `lora_period_s`) et partagé par les versions Python et C++ / Qt.
   La fenêtre « Données GPS reçues » s'en sert pour colorer « Dernière trame
   il y a … s » (vert jusqu'à 1,5 × la période, orange jusqu'à 3 ×, rouge
   au-delà). Si on l'oublie, l'indicateur passe à l'orange trop tard (ou trop
   tôt).
3. **Reflasher l'Arduino terrain** (émetteur GPS + SD + LoRa) depuis l'IDE
   Arduino. Le récepteur branché au PC (`recepteur_lora_usb.ino`) n'est pas concerné :
   il relaie ce qu'il reçoit, quel que soit le rythme.
4. Mettre à jour la documentation qui cite la période : README (section
   « Émetteur terrain »), FEATURES.md (section LoRa) et USER_GUIDE.md (§18,
   fenêtre « Données GPS reçues »).

### Contraintes à prendre en compte

**Occupation du canal radio.** Chaque envoi occupe le canal environ 140 ms
(SF7, BW 125 kHz, CR 4/5, trame `$GPRMC` de 72 octets + 4 octets d'en-tête
RadioHead). Le taux d'occupation vaut `140 ms / période` :

| Période | Occupation du canal | Remarque |
|---------|---------------------|----------|
| 14 s | ≈ 1,0 % | minimum pour un duty cycle de 1 % |
| 10 s (actuel) | ≈ 1,4 % | |
| 5 s | ≈ 2,8 % | |
| 2 s | ≈ 7 % | |
| 1,4 s | ≈ 10 % | minimum pour un duty cycle de 10 % |
| 1 s | ≈ 14 % | toutes les trames du GPS |

La limite réglementaire dépend de la sous-bande (433,05–434,79 MHz ici), de la
puissance et du pays. La recommandation européenne ERC 70-03 est généralement
citée avec **10 mW PAR (10 dBm) et 10 % d'occupation** dans cette bande, mais
les tableaux publiés diffèrent : **vérifier l'édition en vigueur** (ERC/REC
70-03 annexe 1, ETSI EN 300 220, réglementation nationale) avant de raccourcir
la période.

**Puissance d'émission.** Le firmware ne la règle pas : la bibliothèque
applique 13 dBm (20 mW) par défaut. La puissance rayonnée dépend ensuite de
l'antenne. Pour la réduire, ajouter `rf95.setTxPower(10);` après
`rf95.setFrequency(LORA_FREQ);` dans `setup()`, au prix d'une portée plus
faible.

**Trames abîmées sur la carte SD.** Le tampon de réception du GPS ne contient
que 64 octets (~66 ms à 9600 bauds). Tout ce qui retarde la lecture plus
longtemps pendant une salve fait perdre des caractères, surtout en fin de
salve, là où se trouve la `$GPRMC`. Deux causes possibles :

- l'écho USB et les écritures SD. Avec l'ancien firmware (USB à 9600 bauds,
  sync SD à chaque trame), seules 8 à 14 % des secondes avaient une `$GPRMC`
  valide dans trois enregistrements sur quatre. Le firmware actuel passe l'USB
  à 115200 bauds et fait le sync SD entre deux salves ; l'amélioration reste à
  mesurer sur un nouvel enregistrement ;
- l'envoi LoRa : l'Arduino n'écoute qu'un port `SoftwareSerial` à la fois et
  n'entend plus le GPS pendant l'envoi (~150 à 200 ms). L'envoi suit la
  `$GPRMC`, dernière trame de la salve, et tombe donc normalement dans le
  silence du GPS. Un module GPS qui envoie d'autres trames après la `$GPRMC`
  en perdrait une partie à chaque envoi.

Les trames abîmées sont rejetées par le contrôle de checksum de GPS Viewer, et
ne sont pas envoyées par LoRa.

**Valeur minimale utile.** Le GPS produit une trame `$GPRMC` par seconde : une
période inférieure à 1 000 ms n'apporte rien (toutes les trames sont déjà
envoyées).

## Correction du RSSI (`RSSI_CORRECTION_DB`)

Le récepteur (`arduino/recepteur_lora_usb/recepteur_lora_usb.ino`) affiche la
puissance du signal reçu sur les lignes `#`. La bibliothèque Grove la calcule
par `registre - 137`, alors que la formule de Semtech pour les SX1276/77/78/79
est `registre - 164` en bande basse (433 MHz) et `registre - 157` en bande
haute (868/915 MHz). Le sketch ajoute donc **-27 dB** (mettre **-20** pour un
module 868/915 MHz).

Sans cette correction, un signal réel de -117 dBm, proche de la limite de
réception en SF7 (environ -123 dBm), était affiché à -90 dBm et jugé « bon ».
Après reflashage du récepteur, les valeurs sont donc **27 dB plus basses**
qu'avant à signal égal : ne pas les comparer à d'anciens relevés. Il s'agit
d'une valeur indicative, à quelques dB près.
