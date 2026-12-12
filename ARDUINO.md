# Arduino — réglages du firmware

Notes sur les paramètres modifiables des firmwares Arduino de `arduino/`.
Le câblage, les bibliothèques et l'installation sont décrits dans le
[README](README.md#système-dacquisition-arduino-arduino).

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
