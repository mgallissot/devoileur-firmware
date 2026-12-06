# Dévoileur — firmware

Firmware Arduino Nano du dévoileur de roue : trois capteurs de distance
VL6180X (gauche et droite de la jante pour le voile, un capteur radial pour le
saut).

L'application qui exploite ces mesures (vision ArUco, cartographie, calcul
des corrections rayon par rayon) se trouve dans
[mgallissot/devoileur](https://github.com/mgallissot/devoileur).

## Câblage

| Signal | Broche Nano |
|---|---|
| SDA des 3 capteurs | A4 |
| SCL des 3 capteurs | A5 |
| SHDN capteur de saut | D6 |
| SHDN capteur gauche | D9 |
| SHDN capteur droit | D4 |
| Bouton (vers GND) | D5 |

Les modules sont alimentés en 5 V (avec régulateur et adaptateur de niveau).
La broche GPIO des capteurs n'est pas branchée.

## Fonctionnement

Au démarrage, les trois capteurs ont la même adresse (0x29). Le firmware les
éteint tous avec SHDN, puis les rallume un par un pour leur donner une adresse
chacun : 0x30 pour le saut, 0x31 pour la gauche. Le capteur droit garde 0x29.
L'adresse n'est pas mémorisée par le capteur, d'où cette séquence à chaque
démarrage.

Les trois capteurs mesurent ensuite **en parallèle**. Chacun relance une
mesure dès que la précédente est lue, ce qui donne environ 80 à 100 lignes par
seconde sur le port série (115200 bauds) :

```
t:1653 g:80 d:22 s:26
```

* `t` : heure de l'Arduino (`millis()`, en ms) ;
* `g`, `d`, `s` : distances brutes en mm des capteurs gauche, droit et de
  saut. La valeur `-1` signale une mesure invalide.
* Les lignes qui commencent par `#` sont des messages d'information.
* `BOUTON` est envoyé à chaque appui sur le bouton D5.
* `# stats relances:<n> invalides:<n> i2c:<n>` arrive toutes les 10 s, pour
  le diagnostic.
* `# REINIT …` signale que les capteurs ont été réinitialisés après un blocage.

### Pourquoi pas le mode continu du VL6180X ?

Le mode continu impose une période fixe (10 ms au minimum). Or une mesure
difficile, sur une cible lointaine ou sombre, peut durer jusqu'à ~57 ms. Le
capteur finit alors par se figer, ce qui est arrivé avec le firmware v2.

La v3 lance donc les mesures une par une, en parallèle sur les trois capteurs,
et se protège contre tout blocage :

* la convergence est limitée à 12 ms : au-delà, la mesure est invalide ;
* un capteur muet depuis 40 ms est relancé ;
* chaque échange I2C est limité à 3 ms ;
* si plus rien ne répond pendant 0,5 s, les trois capteurs sont réinitialisés.

Une valeur qui n'a pas été renouvelée n'est jamais renvoyée : elle apparaît
en `-1`.

Il n'y a aucun lissage côté Arduino. L'application PC date chaque mesure et
moyenne celles qui sont prises au même angle de roue.

## Compilation et téléversement (PlatformIO)

```
pio run -e nanoatmega328 -t upload
pio device monitor
```

Pour diagnostiquer le bus I2C et les broches SHDN :

```
pio run -e diag -t upload -t monitor
```
