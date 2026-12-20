#include "board.hpp"

BoardDisplay tft;
Preferences prefs;
bool sdReady = false;
uint8_t brightness = 180;
TouchMap touchMap{250, 3800, 3800, 250, false};

// The touch controller's separate physical bus is bit-banged so the LCD (HSPI)
// and SD (VSPI) can keep their hardware SPI buses simultaneously.
static uint8_t spiByte(uint8_t value) {
  uint8_t out = 0;
  for (int i = 7; i >= 0; --i) {
    digitalWrite(32, (value >> i) & 1); digitalWrite(25, HIGH);
    out = (out << 1) | digitalRead(39); digitalWrite(25, LOW);
  }
  return out;
}
static int sample(uint8_t cmd) {
  digitalWrite(33, LOW); spiByte(cmd); uint16_t v = uint16_t(spiByte(0)) << 8; v |= spiByte(0);
  digitalWrite(33, HIGH); return (v >> 3) & 0xfff;
}
bool readRawTouch(RawTouch &p) {
#if CYD_40
  int x, y;
  if (!tft.getTouchRaw(&x, &y)) return false;
  p = {x, y}; return true;
#else
  if (digitalRead(36) != LOW) return false;
  sample(0xd0); int a = sample(0xd0), b = sample(0x90);
  int a2 = sample(0xd0), b2 = sample(0x90);
  if (abs(a-a2) > 240 || abs(b-b2) > 240 || a < 40 || b < 40 || a > 4055 || b > 4055) return false;
  p = {(a+a2)/2, (b+b2)/2}; return true;
#endif
}
void mapTouch(const RawTouch &p, int &x, int &y) {
  const int a = touchMap.swap ? p.b : p.a, b = touchMap.swap ? p.a : p.b;
  x = constrain(map(a, touchMap.x0, touchMap.x1, 0, 319), 0, 319);
  y = constrain(map(b, touchMap.y0, touchMap.y1, 0, 239), 0, 239);
}
void saveTouchMap(const TouchMap &m) {
  touchMap = m; prefs.putBytes("touch", &touchMap, sizeof(touchMap));
}
void setBrightness(uint8_t value) {
  brightness = value;
#if CYD_40
  analogWrite(27, value);
#else
  tft.setBrightness(value);
#endif
  prefs.putUChar("brightness", value);
}
bool mountCard() {
  Serial.println("SD: mount started");
  SD.end(); digitalWrite(5, HIGH);
  SPI.begin(18, 19, 23, 5);
  sdReady = SD.begin(5, SPI, 16000000);
  Serial.println(sdReady ? "SD: ready" : "SD: unavailable"); return sdReady;
}
void initBoard() {
  Serial.println("Board: configuring GPIO");
#if CYD_40
  pinMode(27, OUTPUT); digitalWrite(27, HIGH);
#endif
  pinMode(33, OUTPUT); digitalWrite(33, HIGH); pinMode(36, INPUT);
#if !CYD_40
  pinMode(25, OUTPUT); digitalWrite(25, LOW); pinMode(32, OUTPUT); pinMode(39, INPUT);
#endif
  pinMode(5, OUTPUT); digitalWrite(5, HIGH);
  pinMode(CYD_40 ? 21 : 27, OUTPUT); digitalWrite(CYD_40 ? 21 : 27, HIGH);
  pinMode(4, OUTPUT); digitalWrite(4, HIGH); // ESP32-32E amp off
  pinMode(0, INPUT_PULLUP);
  Serial.println("Board: opening settings");
  prefs.begin(CYD_40 ? "cydos40" : "cydos", false);
  brightness = constrain(prefs.getUChar("brightness", 180), 25, 255);
  if (prefs.getBytesLength("touch") == sizeof(touchMap)) {
    TouchMap saved; prefs.getBytes("touch", &saved, sizeof(saved));
    if (abs(saved.x1-saved.x0) > 300 && abs(saved.y1-saved.y0) > 300) touchMap = saved;
  }
  Serial.println("LCD: initializing display only");
  tft.init(); tft.setRotation(1);
#if CYD_40
  // Match the proven diagnostic: GPIO27 high, no LovyanGFX PWM during boot.
  digitalWrite(27, HIGH); brightness = 255;
  Serial.println("LCD: BLUE before touch initialization");
  tft.fillScreen(TFT_BLUE); delay(1200);
#else
  tft.setBrightness(brightness);
#endif
  Serial.printf("LCD: ready (%d x %d)\n",tft.width(),tft.height());
}
