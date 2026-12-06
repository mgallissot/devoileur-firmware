// Dévoileur de roue – 3 x VL6180X sur Arduino Nano V3 – firmware v2 (mesure continue)
// Bibliothèque : "Adafruit_VL6180X" (déclarée dans platformio.ini)
//
// Câblage :
//   SDA des 3 capteurs -> A4           SCL des 3 capteurs -> A5
//   VIN -> 5V (modules avec régulateur/adaptateur de niveau) GND -> GND
//   SHDN saut -> D6   SHDN gauche -> D9   SHDN droite -> D4
//   Broche GPIO des capteurs : non branchée
//   Bouton : bouton poussoir entre D5 et GND
//
// Fonctionnement
//   Les trois capteurs mesurent EN PARALLÈLE en mode continu (une mesure toutes
//   les PERIODE_MS), au lieu d'une mesure à la fois l'un après l'autre :
//   ~100 lignes/s au lieu de ~22.
//   Les distances sont envoyées BRUTES (mm entiers), datées par millis() :
//   aucun lissage, donc aucun retard. L'application PC (projet « devoileur »)
//   date précisément chaque mesure, la place sur la roue grâce à la caméra et
//   moyenne toutes les mesures prises au même angle : c'est là qu'on gagne la
//   précision sous le millimètre.
//
// Sortie série (115200 bauds), une ligne par jeu de mesures :
//   t:<ms> g:<mm> d:<mm> s:<mm>
//   g = capteur gauche, d = capteur droit, s = capteur de saut ; -1 = mesure
//   invalide (trou, reflet, hors portée). Compatible avec le traceur série.
//   « # ... » : messages d'information.   « BOUTON » : appui sur le bouton D5
//   (l'application s'en sert pour valider l'étape en cours, mains libres).

#include <Wire.h>
#include <Adafruit_VL6180X.h>

const int SHDN_SAUT = 6, SHDN_GAUCHE = 9, SHDN_DROITE = 4;
const int PIN_BOUTON = 5;

// Période de mesure continue. 10 ms est le minimum du VL6180X ; la mesure
// elle-même dure ~5 à 8 ms sur une jante proche et réfléchissante.
const uint16_t PERIODE_MS = 10;
// Si un capteur ne répond plus, on envoie quand même la ligne après ce délai.
const uint16_t ATTENTE_MAX_MS = 30;

struct Capteur {
  Adafruit_VL6180X vl;
  const char *nom;
  int pinShdn;
  uint8_t adresse;
  int valeur;           // dernière distance (mm), -1 = invalide
  bool nouveau;         // mesure reçue depuis la dernière ligne envoyée

  Capteur(const char *n, int pin, uint8_t adr)
    : nom(n), pinShdn(pin), adresse(adr), valeur(-1), nouveau(false) {}
};

// Ordre d'allumage important : tous démarrent à l'adresse 0x29, chacun reçoit
// sa nouvelle adresse dès qu'il est allumé ; celui qui garde 0x29 passe en dernier.
Capteur capteurs[3] = {
  Capteur("saut",   SHDN_SAUT,   0x30),
  Capteur("gauche", SHDN_GAUCHE, 0x31),
  Capteur("droite", SHDN_DROITE, 0x29),
};
Capteur &capS = capteurs[0], &capG = capteurs[1], &capD = capteurs[2];

void eteindre(int pin) { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
void allumer(int pin)  { pinMode(pin, INPUT); delay(10); }  // le pull-up du module fait le HIGH

bool demarrer(Capteur &c) {
  allumer(c.pinShdn);
  if (!c.vl.begin(&Wire)) {
    Serial.print(F("# ERREUR : capteur ")); Serial.print(c.nom); Serial.println(F(" introuvable"));
    return false;
  }
  if (c.adresse != 0x29) c.vl.setAddress(c.adresse);
  Serial.print(F("# capteur ")); Serial.print(c.nom);
  Serial.print(F(" OK (adresse 0x")); Serial.print(c.adresse, HEX); Serial.println(')');
  return true;
}

// Relève la mesure d'un capteur si elle est prête (sans attendre).
void relever(Capteur &c) {
  if (!c.vl.isRangeComplete()) return;
  uint8_t statut = c.vl.readRangeStatus();   // à lire avant d'acquitter la mesure
  uint8_t mm = c.vl.readRangeResult();       // lit et acquitte
  c.valeur = (statut == VL6180X_ERROR_NONE) ? mm : -1;
  c.nouveau = true;
}

void envoyer(unsigned long t) {
  Serial.print(F("t:")); Serial.print(t);
  Serial.print(F(" g:")); Serial.print(capG.valeur);
  Serial.print(F(" d:")); Serial.print(capD.valeur);
  Serial.print(F(" s:")); Serial.println(capS.valeur);
  for (Capteur &c : capteurs) c.nouveau = false;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOUTON, INPUT_PULLUP);
  Serial.println(F("# devoileur firmware v2 - mesure continue, sortie brute"));

  // Tout éteindre, puis allumer un par un pour donner une adresse à chacun
  for (Capteur &c : capteurs) eteindre(c.pinShdn);
  delay(10);
  Wire.begin();  // A4 = SDA, A5 = SCL
  Wire.setClock(400000);

  bool ok = true;
  for (Capteur &c : capteurs) ok &= demarrer(c);
  if (!ok) { Serial.println(F("# Verifie le cablage puis redemarre.")); while (true) delay(1000); }

  for (Capteur &c : capteurs) c.vl.startRangeContinuous(PERIODE_MS);
  Serial.print(F("# mesure continue toutes les ")); Serial.print(PERIODE_MS); Serial.println(F(" ms"));
}

void loop() {
  static unsigned long derniereLigne = 0;
  static bool boutonAvant = false;

  for (Capteur &c : capteurs) relever(c);

  unsigned long t = millis();
  bool tous = capG.nouveau && capD.nouveau && capS.nouveau;
  bool unAuMoins = capG.nouveau || capD.nouveau || capS.nouveau;
  if (tous || (unAuMoins && t - derniereLigne >= ATTENTE_MAX_MS)) {
    envoyer(t);
    derniereLigne = t;
  }

  // Bouton : un message par appui (anti-rebond 50 ms)
  static unsigned long changement = 0;
  bool appui = digitalRead(PIN_BOUTON) == LOW;
  if (appui != boutonAvant && t - changement > 50) {
    changement = t;
    boutonAvant = appui;
    if (appui) Serial.println(F("BOUTON"));
  }
}
