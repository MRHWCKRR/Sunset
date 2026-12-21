#include "board.hpp"

BoardDisplay tft;
Preferences prefs;
bool sdReady = false;
bool sdFastMode = true;
bool videoPortrait = false;
uint32_t sdClockHz = 0;
uint8_t brightness = 255;
TouchMap touchMap{250, 3800, 3800, 250, false};
static SPIClass sdBus(VSPI);
static constexpr int SD_CS = 5;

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
void setVideoPortrait(bool portrait) {
  if(videoPortrait==portrait)return;
  tft.waitDMA();videoPortrait=portrait;
  tft.setRotation(portrait?0:1);tft.clearClipRect();
}
int uiPhysicalY(int y) {
  if(!videoPortrait)return y*tft.height()/240;
  if(y<=34)return y;
  if(y>=160)return tft.height()-240+y;
  return 34+(y-34)*(tft.height()-114)/126;
}
int uiLogicalY(int y) {
  if(!videoPortrait)return y*240/tft.height();
  if(y<=34)return y;
  if(y>=tft.height()-80)return 240-tft.height()+y;
  return 34+(y-34)*126/(tft.height()-114);
}
void mapTouch(const RawTouch &p, int &x, int &y) {
  const int a = touchMap.swap ? p.b : p.a, b = touchMap.swap ? p.a : p.b;
  x = constrain(map(a, touchMap.x0, touchMap.x1, 0, 319), 0, 319);
  y = constrain(map(b, touchMap.y0, touchMap.y1, 0, 239), 0, 239);
  if(videoPortrait){
    int oldX=x;
    x=map(y,0,239,319,0);
    y=uiLogicalY(map(oldX,0,319,0,tft.height()-1));
  }
}
void saveTouchMap(const TouchMap &m) {
  touchMap = m; prefs.putBytes("touch", &touchMap, sizeof(touchMap));
}
void setBacklightLevel(uint8_t value) {
#if CYD_40
  analogWrite(27, value);
#else
  tft.setBrightness(value);
#endif
}
void setBrightness(uint8_t value) { brightness = value; setBacklightLevel(value); prefs.putUChar("brightness",value);
}
// A read-only protocol check (CMD0 resets the card's SPI state, not its data).
// R1=0x01 means the card is responding before FAT32 is even involved.
static uint8_t probeCard() {
  const uint8_t cmd0[] = {0x40,0,0,0,0,0x95};
  uint8_t r1 = 0xff;
  sdBus.beginTransaction(SPISettings(250000, MSBFIRST, SPI_MODE0));
  for (int attempt=0; attempt<3; ++attempt) {
    digitalWrite(SD_CS,HIGH);
    for (int i=0;i<12;++i) sdBus.transfer(0xff);
    digitalWrite(SD_CS,LOW);
    for (uint8_t b:cmd0) sdBus.transfer(b);
    for (int i=0;i<16;++i) {
      r1=sdBus.transfer(0xff);
      if (!(r1&0x80)) break;
    }
    digitalWrite(SD_CS,HIGH); sdBus.transfer(0xff);
    if (r1==0x01) break;
    delay(20);
  }
  sdBus.endTransaction();
  return r1;
}
bool mountCard() {
  Serial.println("SD: mount started (VSPI, SCK18 MISO19 MOSI23 CS5)");
  SD.end(); sdReady=false;sdClockHz=0;
  sdBus.end();
  pinMode(SD_CS,OUTPUT); digitalWrite(SD_CS,HIGH);
#if CYD_40
  pinMode(21,OUTPUT); digitalWrite(21,HIGH); // Other device on this bus stays deselected.
#endif
  sdBus.begin(18,19,23,-1); // Manual chip select; no hardware SS ownership.
  delay(150);
  uint8_t r1=probeCard();
  Serial.printf("SD: CMD0 response 0x%02X (%s)\n",r1,r1==0x01?"card responding":"no valid idle response");
  const uint32_t speeds[] = {20000000,8000000,4000000,1000000};
  for (uint32_t hz:speeds) {
    if(!sdFastMode&&hz>8000000)continue;
    Serial.printf("SD: trying %u Hz\n",hz);
    // Explicitly disable formatting if the filesystem cannot be read.
    if (SD.begin(SD_CS,sdBus,hz,"/sd",5,false) && SD.cardType()!=CARD_NONE) {
      File root=SD.open("/");
      if (root && root.isDirectory()) {
        root.close(); sdReady=true;sdClockHz=hz;
        Serial.printf("SD: ready at %u Hz, %llu MiB\n",hz,(unsigned long long)(SD.cardSize()/(1024ULL*1024ULL)));
        return true;
      }
      if (root) root.close();
    }
    SD.end(); digitalWrite(SD_CS,HIGH); delay(100);
  }
  Serial.println("SD: unavailable; check CMD0 response and mount log");
  return false;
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
  brightness = constrain(prefs.getUChar("brightness", 255), 25, 255);
  if (prefs.getBytesLength("touch") == sizeof(touchMap)) {
    TouchMap saved; prefs.getBytes("touch", &saved, sizeof(saved));
    if (abs(saved.x1-saved.x0) > 300 && abs(saved.y1-saved.y0) > 300) touchMap = saved;
  }
  Serial.println("LCD: initializing display only");
  Serial.printf("LCD: DMA %s\n",(!CYD_40||CYD_LCD_DMA)?"enabled":"disabled");
  tft.init(); tft.setRotation(1);
#if CYD_40
  // Match the proven diagnostic: GPIO27 high, no LovyanGFX PWM during boot.
  digitalWrite(27, HIGH);
  Serial.println("LCD: BLUE before touch initialization");
  tft.fillScreen(TFT_BLUE); delay(1200);
#else
  tft.setBrightness(brightness);
#endif
  Serial.printf("LCD: ready (%d x %d)\n",tft.width(),tft.height());
}
