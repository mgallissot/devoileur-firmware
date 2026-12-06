// Dévoileur de roue – 3 x VL6180X sur Arduino Nano V3 – firmware v3 (mesures en parallèle, robuste)
// Bibliothèque : "Adafruit_VL6180X" (déclarée dans platformio.ini), utilisée pour
// l'initialisation ; la boucle de mesure pilote les registres directement.
//
// Câblage :
//   SDA des 3 capteurs -> A4           SCL des 3 capteurs -> A5
//   VIN -> 5V (modules avec régulateur/adaptateur de niveau) GND -> GND
//   SHDN saut -> D9   SHDN gauche -> D6   SHDN droite -> D4
//   Broche GPIO des capteurs : non branchée
//   Bouton : bouton poussoir entre D5 et GND
//
// Fonctionnement
//   Les trois capteurs mesurent EN PARALLÈLE, chacun relancé dès que sa mesure
//   précédente est lue (~100 lignes/s sur une jante proche). On n'utilise PAS le
//   mode continu du VL6180X : sa période fixe (10 ms) est plus courte que la
//   durée d'une mesure difficile (cible loin ou sombre, jusqu'à ~57 ms), ce qui
//   fige le capteur au bout d'un moment (firmware v2).
//
//   Protections contre les blocages :
//   - durée maximale de convergence limitée (CONVERGENCE_MAX_MS) : une cible
//     trop loin donne une mesure invalide (-1) au lieu d'une mesure interminable ;
//   - aucune attente sans fin : un capteur qui ne répond pas dans
//     DELAI_MESURE_MS est relancé ;
//   - délai maximal sur le bus I2C (Wire.setWireTimeout) ;
//   - si aucune mesure n'aboutit pendant DELAI_REINIT_MS, les trois capteurs
//     sont réinitialisés (coupure SHDN + nouvelles adresses), avec le message
//     « # REINIT … ».
//
// Sortie série (115200 bauds), une ligne par jeu de mesures :
//   t:<ms> g:<mm> d:<mm> s:<mm>
//   g = capteur gauche, d = capteur droit, s = capteur de saut ; mm entiers bruts,
//   -1 = mesure invalide (trou, reflet, hors portée). Pas de lissage : c'est
//   l'application PC (projet « devoileur ») qui moyenne les mesures par angle.
//   « # ... » : messages d'information.   « BOUTON » : appui sur le bouton D5.
//   Toutes les 10 s : « # stats relances:<n> invalides:<n> i2c:<n> » (diagnostic).

#include <Wire.h>
#include <Adafruit_VL6180X.h>

const int SHDN_SAUT = 9, SHDN_GAUCHE = 6, SHDN_DROITE = 4;
const int PIN_BOUTON = 5;

const uint8_t  CONVERGENCE_MAX_MS = 12;   // au-delà, mesure abandonnée (invalide)
const uint16_t DELAI_MESURE_MS    = 40;   // une mesure dure ~8 ms ; au-delà, on relance
const uint16_t ATTENTE_MAX_MS     = 30;   // ligne envoyée même si un capteur traîne
const uint16_t DELAI_REINIT_MS    = 500;  // plus aucune mesure : réinitialisation

// Registres du VL6180X (fiche technique ST)
const uint16_t REG_SYSRANGE_START         = 0x018;
const uint16_t REG_SYSRANGE_MAX_CONV_TIME = 0x01C;
const uint16_t REG_SYSTEM_INTERRUPT_CLEAR = 0x015;
const uint16_t REG_RESULT_RANGE_STATUS    = 0x04D;
const uint16_t REG_RESULT_INTERRUPT_GPIO  = 0x04F;
const uint16_t REG_RESULT_RANGE_VAL       = 0x062;

struct Capteur {
  Adafruit_VL6180X vl;
  const char *nom;
  int pinShdn;
  uint8_t adresse;
  int valeur;             // dernière distance (mm), -1 = invalide
  bool nouveau;           // mesure reçue depuis la dernière ligne envoyée
  unsigned long debut;    // début de la mesure en cours (ms)

  Capteur(const char *n, int pin, uint8_t adr)
    : nom(n), pinShdn(pin), adresse(adr), valeur(-1), nouveau(false), debut(0) {}
};

// Ordre d'allumage important : tous démarrent à l'adresse 0x29, chacun reçoit
// sa nouvelle adresse dès qu'il est allumé ; celui qui garde 0x29 passe en dernier.
Capteur capteurs[3] = {
  Capteur("saut",   SHDN_SAUT,   0x30),
  Capteur("gauche", SHDN_GAUCHE, 0x31),
  Capteur("droite", SHDN_DROITE, 0x29),
};
Capteur &capS = capteurs[0], &capG = capteurs[1], &capD = capteurs[2];

unsigned long nbRelances = 0, nbInvalides = 0, nbErreursI2C = 0;

// --- Accès registres (16 bits d'adresse), sans boucle d'attente ------------------
void ecrire8(uint8_t adr, uint16_t reg, uint8_t val) {
  Wire.beginTransmission(adr);
  Wire.write(reg >> 8); Wire.write(reg & 0xFF); Wire.write(val);
  if (Wire.endTransmission() != 0) nbErreursI2C++;
}

// Renvoie -1 en cas d'erreur I2C.
int lire8(uint8_t adr, uint16_t reg) {
  Wire.beginTransmission(adr);
  Wire.write(reg >> 8); Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) { nbErreursI2C++; return -1; }
  if (Wire.requestFrom(adr, (uint8_t)1) != 1) { nbErreursI2C++; return -1; }
  return Wire.read();
}

// --- Capteurs ---------------------------------------------------------------------------
void eteindre(int pin) { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
void allumer(int pin)  { pinMode(pin, INPUT); delay(10); }  // le pull-up du module fait le HIGH

void lancer(Capteur &c) {
  ecrire8(c.adresse, REG_SYSTEM_INTERRUPT_CLEAR, 0x07);
  ecrire8(c.adresse, REG_SYSRANGE_START, 0x01);           // une mesure
  c.debut = millis();
}

bool demarrer(Capteur &c) {
  allumer(c.pinShdn);
  if (!c.vl.begin(&Wire)) {
    Serial.print(F("# ERREUR : capteur ")); Serial.print(c.nom); Serial.println(F(" introuvable"));
    return false;
  }
  if (c.adresse != 0x29) c.vl.setAddress(c.adresse);
  ecrire8(c.adresse, REG_SYSRANGE_MAX_CONV_TIME, CONVERGENCE_MAX_MS);
  Serial.print(F("# capteur ")); Serial.print(c.nom);
  Serial.print(F(" OK (adresse 0x")); Serial.print(c.adresse, HEX); Serial.println(')');
  return true;
}

// Coupe les trois capteurs puis les rallume un par un (nouvelles adresses).
bool initialiser() {
  for (Capteur &c : capteurs) eteindre(c.pinShdn);
  delay(10);
  bool ok = true;
  for (Capteur &c : capteurs) ok &= demarrer(c);
  for (Capteur &c : capteurs) { c.valeur = -1; c.nouveau = false; lancer(c); }
  return ok;
}

// Relève la mesure d'un capteur si elle est prête, puis relance aussitôt.
// Ne bloque jamais : au pire, la mesure est relancée après DELAI_MESURE_MS.
void relever(Capteur &c, unsigned long t) {
  int irq = lire8(c.adresse, REG_RESULT_INTERRUPT_GPIO);
  if (irq >= 0 && (irq & 0x07) == 0x04) {                  // nouvelle mesure prête
    int statut = lire8(c.adresse, REG_RESULT_RANGE_STATUS);
    int mm = lire8(c.adresse, REG_RESULT_RANGE_VAL);
    bool valide = statut >= 0 && mm >= 0 && (statut >> 4) == 0;
    if (!valide) nbInvalides++;
    c.valeur = valide ? mm : -1;
    c.nouveau = true;
    lancer(c);
  } else if (t - c.debut > DELAI_MESURE_MS) {               // capteur muet : on relance
    nbRelances++;
    lancer(c);
  }
}

void envoyer(unsigned long t) {
  Serial.print(F("t:")); Serial.print(t);
  Serial.print(F(" g:")); Serial.print(capG.nouveau ? capG.valeur : -1);
  Serial.print(F(" d:")); Serial.print(capD.nouveau ? capD.valeur : -1);
  Serial.print(F(" s:")); Serial.println(capS.nouveau ? capS.valeur : -1);
  for (Capteur &c : capteurs) c.nouveau = false;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOUTON, INPUT_PULLUP);
  Serial.println(F("# devoileur firmware v3 - mesures paralleles, sortie brute"));

  Wire.begin();  // A4 = SDA, A5 = SCL
  Wire.setClock(400000);
  Wire.setWireTimeout(3000, true);   // 3 ms max par transaction, bus réinitialisé si bloqué

  if (!initialiser()) {
    Serial.println(F("# Verifie le cablage puis redemarre."));
    while (true) delay(1000);
  }
}

void loop() {
  static unsigned long derniereLigne = 0, derniereMesure = 0, derniereStat = 0;
  static bool boutonAvant = false;
  static unsigned long changement = 0;

  unsigned long t = millis();
  for (Capteur &c : capteurs) relever(c, t);

  // Une ligne quand les trois ont mesuré ; avec -1 pour un capteur en retard.
  // Une valeur qui n'a pas été renouvelée n'est jamais renvoyée (pas de valeur figée).
  bool tous = capG.nouveau && capD.nouveau && capS.nouveau;
  bool unAuMoins = capG.nouveau || capD.nouveau || capS.nouveau;
  if (unAuMoins) derniereMesure = t;
  if (tous || (unAuMoins && t - derniereLigne >= ATTENTE_MAX_MS)) {
    envoyer(t);
    derniereLigne = t;
  }

  // Plus rien ne répond : on repart de zéro.
  if (t - derniereMesure > DELAI_REINIT_MS) {
    Serial.println(F("# REINIT : aucun capteur ne repond, reinitialisation"));
    if (Wire.getWireTimeoutFlag()) Wire.clearWireTimeoutFlag();
    initialiser();
    derniereMesure = millis();
  }

  if (t - derniereStat >= 10000) {
    derniereStat = t;
    Serial.print(F("# stats relances:")); Serial.print(nbRelances);
    Serial.print(F(" invalides:")); Serial.print(nbInvalides);
    Serial.print(F(" i2c:")); Serial.println(nbErreursI2C);
  }

  // Bouton : un message par appui (anti-rebond 50 ms)
  bool appui = digitalRead(PIN_BOUTON) == LOW;
  if (appui != boutonAvant && t - changement > 50) {
    changement = t;
    boutonAvant = appui;
    if (appui) Serial.println(F("BOUTON"));
  }
}
