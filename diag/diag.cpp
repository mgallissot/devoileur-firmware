// Diagnostic I2C / SHDN pour les 3 VL6180X.
// Lancer avec : pio run -e diag -t upload -t monitor
#include <Arduino.h>
#include <Wire.h>

const int SHDN[3] = {6, 9, 4};
const char *NOM[3] = {"gauche", "saut", "droite"};  // D6, D9, D4

void scan(const __FlashStringHelper *titre) {
  Serial.print(titre); Serial.print(F(" -> "));
  int n = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { Serial.print(F("0x")); Serial.print(a, HEX); Serial.print(' '); n++; }
  }
  if (!n) Serial.print(F("rien"));
  Serial.println();
}

// I2C logiciel (open-drain : LOW = OUTPUT, HIGH = INPUT, les pull-ups des modules tirent)
int sSDA, sSCL;
void lo(int p) { pinMode(p, OUTPUT); digitalWrite(p, LOW); }
void hi(int p) { pinMode(p, INPUT); }
void envoiBit(bool b) { b ? hi(sSDA) : lo(sSDA); delayMicroseconds(10); hi(sSCL); delayMicroseconds(10); lo(sSCL); }
bool sondeSoft(uint8_t a) {
  hi(sSDA); hi(sSCL); delayMicroseconds(10);
  lo(sSDA); delayMicroseconds(10); lo(sSCL);              // START
  for (int i = 7; i >= 0; i--) envoiBit(((a << 1) >> i) & 1);  // adresse + W
  hi(sSDA); delayMicroseconds(10); hi(sSCL); delayMicroseconds(5);
  bool ack = digitalRead(sSDA) == LOW;
  lo(sSCL); lo(sSDA); delayMicroseconds(10);
  hi(sSCL); delayMicroseconds(10); hi(sSDA);              // STOP
  return ack;
}
void scanSoft(int sda, int scl, const __FlashStringHelper *titre) {
  sSDA = sda; sSCL = scl;
  Serial.print(titre); Serial.print(F(" -> "));
  int n = 0;
  for (uint8_t a = 1; a < 127; a++) if (sondeSoft(a)) { Serial.print(F("0x")); Serial.print(a, HEX); Serial.print(' '); n++; }
  if (!n) Serial.print(F("rien"));
  Serial.println();
}

void toutEteindre() { for (int i = 0; i < 3; i++) { pinMode(SHDN[i], OUTPUT); digitalWrite(SHDN[i], LOW); } delay(10); }

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println(F("=== DIAGNOSTIC ==="));
  for (int i = 0; i < 3; i++) pinMode(SHDN[i], INPUT);
  pinMode(A4, INPUT); pinMode(A5, INPUT); delay(20);
  Serial.print(F("Tension SDA (A4) sans pull-up Nano : ")); Serial.print(analogRead(A4) * 5.0 / 1023); Serial.println(F(" V"));
  Serial.print(F("Tension SCL (A5) sans pull-up Nano : ")); Serial.print(analogRead(A5) * 5.0 / 1023); Serial.println(F(" V"));
  scanSoft(A4, A5, F("Soft I2C SDA=A4 SCL=A5 (normal)  "));
  scanSoft(A5, A4, F("Soft I2C SDA=A5 SCL=A4 (inverse) "));
  hi(A4); hi(A5);
  Wire.begin();
  Wire.setWireTimeout(3000, true);

  for (int i = 0; i < 3; i++) pinMode(SHDN[i], INPUT);
  delay(20);
  scan(F("Tous SHDN en l'air (INPUT)"));

  toutEteindre();
  scan(F("Tous SHDN a LOW         "));

  for (int i = 0; i < 3; i++) {
    toutEteindre();
    pinMode(SHDN[i], INPUT); delay(20);
    Serial.print(F("Seul ")); Serial.print(NOM[i]); Serial.print(F(" (D")); Serial.print(SHDN[i]); Serial.print(F(") INPUT       "));
    scan(F(""));
    pinMode(SHDN[i], INPUT_PULLUP); delay(20);
    Serial.print(F("Seul ")); Serial.print(NOM[i]); Serial.print(F(" (D")); Serial.print(SHDN[i]); Serial.print(F(") INPUT_PULLUP"));
    scan(F(""));
  }
  toutEteindre();
  Serial.println(F("=== FIN ==="));
}

void loop() {}
