// Dévoileur de roue – 3 x VL6180X sur Arduino Nano V3
// Bibliothèque : "Adafruit_VL6180X" (déclarée dans platformio.ini)
//
// Câblage :
//   SDA des 3 capteurs -> A4           SCL des 3 capteurs -> A5
//   VIN -> 5V (modules avec régulateur/adaptateur de niveau) GND -> GND
//   SHDN saut -> D6   SHDN gauche -> D9   SHDN droite -> D4
//   Broche GPIO des capteurs : non branchée
//   Bouton "zéro" : bouton poussoir entre D5 et GND
//
// Sortie : moniteur série ou traceur série (115200 bauds)
//   saut  : écart radial en mm (+ = la jante s'éloigne du capteur)
//   voile : écart latéral en mm (+ = la jante part vers le capteur droit)
//   sautPP / voilePP : écart max-min depuis le dernier zéro (faire 1 tour de roue)

#include <Wire.h>
#include <Adafruit_VL6180X.h>

const int SHDN_SAUT = 6, SHDN_GAUCHE = 9, SHDN_DROITE = 4;
const int PIN_ZERO = 5;

// Lissage : 0.05 = très stable mais lent, 0.5 = réactif mais bruité
const float ALPHA = 0.15;

Adafruit_VL6180X capSaut, capGauche, capDroite;

float fSaut = NAN, fG = NAN, fD = NAN;      // distances lissées (mm)
float refSaut = 0, refVoile = 0;            // références du zéro
float minSaut = 0, maxSaut = 0, minVoile = 0, maxVoile = 0;

void eteindre(int pin) { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
void allumer(int pin)  { pinMode(pin, INPUT); delay(10); }  // le pull-up du module fait le HIGH

bool demarrer(Adafruit_VL6180X &cap, int pinShdn, uint8_t adresse, const char *nom) {
  allumer(pinShdn);
  if (!cap.begin(&Wire)) {
    Serial.print(F("ERREUR : capteur ")); Serial.print(nom); Serial.println(F(" introuvable"));
    return false;
  }
  if (adresse != 0x29) cap.setAddress(adresse);
  Serial.print(F("Capteur ")); Serial.print(nom);
  Serial.print(F(" OK (adresse 0x")); Serial.print(adresse, HEX); Serial.println(')');
  return true;
}

// Lit un capteur et met à jour sa valeur lissée. false si mesure invalide.
bool lire(Adafruit_VL6180X &cap, float &filtre) {
  uint8_t mm = cap.readRange();
  if (cap.readRangeStatus() != VL6180X_ERROR_NONE) return false;
  filtre = isnan(filtre) ? mm : filtre + ALPHA * (mm - filtre);
  return true;
}

void mettreAZero() {
  refSaut = fSaut;
  refVoile = (fG - fD) / 2.0;
  minSaut = maxSaut = minVoile = maxVoile = 0;
  Serial.println("--- ZERO ---");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_ZERO, INPUT_PULLUP);

  // Tout éteindre, puis allumer un par un pour donner une adresse à chacun
  eteindre(SHDN_SAUT); eteindre(SHDN_GAUCHE); eteindre(SHDN_DROITE);
  delay(10);
  Wire.begin();  // A4 = SDA, A5 = SCL
  Wire.setClock(400000);

  bool ok = demarrer(capSaut,   SHDN_SAUT,   0x30, "saut")
          & demarrer(capGauche, SHDN_GAUCHE, 0x31, "gauche")
          & demarrer(capDroite, SHDN_DROITE, 0x29, "droite");
  if (!ok) { Serial.println("Vérifie le câblage puis redémarre."); while (true) delay(1000); }

  // Laisse le filtre se stabiliser puis fait le zéro
  for (int i = 0; i < 40; i++) { lire(capSaut, fSaut); lire(capGauche, fG); lire(capDroite, fD); }
  mettreAZero();
}

void loop() {
  bool ok = lire(capSaut, fSaut) & lire(capGauche, fG) & lire(capDroite, fD);
  if (!ok) return;  // mesure ratée (trou de rayon, valve, reflet...) : on l'ignore

  if (digitalRead(PIN_ZERO) == LOW) { mettreAZero(); delay(300); }

  float saut  = fSaut - refSaut;
  float voile = (fG - fD) / 2.0 - refVoile;

  minSaut  = min(minSaut, saut);   maxSaut  = max(maxSaut, saut);
  minVoile = min(minVoile, voile); maxVoile = max(maxVoile, voile);

  Serial.print(F("saut:"));     Serial.print(saut);
  Serial.print(F(" voile:"));   Serial.print(voile);
  Serial.print(F(" sautPP:"));  Serial.print(maxSaut - minSaut);
  Serial.print(F(" voilePP:")); Serial.println(maxVoile - minVoile);
}