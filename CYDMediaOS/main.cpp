#include <Arduino.h>
#include "board.hpp"
#include "video.hpp"
#include "ui.hpp"
#include <math.h>
#include <vector>

enum class Screen { Home, Videos, Files, Player, Clock, Calculator, Settings, Calibrate };
static Screen screen = Screen::Home;
static UiCanvas ui;
static Screen playerReturn = Screen::Videos;
static const uint16_t BG=0x0862, CARD=0x1927, LINE=0x29CA, WHITE=0xF79E, MUTED=0x9D14, ACCENT=0x5DFF;
static bool touchDown = false, bootDown = false;
static bool cardChecked = false;
static uint32_t lastClock = 0;
static String folder = "/", currentVideo, notice;
struct Entry { String name, path; bool dir; };
static std::vector<Entry> entries;
static size_t page = 0;
static bool truncated = false;
static int clockBaseMinutes = 0;
static uint32_t clockBaseMs = 0;
static bool clockSet = false;
static String calcInput = "0";
static double calcLeft = 0;
static char calcOp = 0;
static bool calcFresh = true;
static RawTouch calPoints[3];
static int calStep = 0;
static const int targetX[3] = {25, 294, 25}, targetY[3] = {25, 25, 214};

static void label(const String &s, int x, int y, uint16_t color = WHITE, uint8_t size = 1) {
  ui.setTextDatum(lgfx::textdatum_t::top_left); ui.setTextColor(color); ui.setTextSize(size); ui.drawString(s.c_str(), x, y);
}
static void center(const String &s, int x, int y, uint16_t color = WHITE, uint8_t size = 1) {
  ui.setTextDatum(lgfx::textdatum_t::middle_center); ui.setTextColor(color); ui.setTextSize(size); ui.drawString(s.c_str(), x, y);
}
static void button(int x,int y,int w,int h,const String &s,uint16_t fill=CARD,uint16_t color=WHITE) {
  ui.fillRoundRect(x,y,w,h,8,fill); center(s,x+w/2,y+h/2,color,1);
}
static void header(const char *title) {
  ui.fillScreen(BG); button(9,7,40,30,"<"); label(title,59,13,WHITE,2); ui.drawFastHLine(0,45,320,LINE);
}
static String shortName(const String &s, unsigned maxChars=30) {
  return s.length() <= maxChars ? s : s.substring(0,maxChars-3)+"...";
}
static bool isVideo(String s) { s.toLowerCase(); return s.endsWith(".mjpeg"); }
static String parentFolder(const String &path) { int p=path.lastIndexOf('/'); return p<=0?String("/"):path.substring(0,p); }
static int timeMinutes() { return (clockBaseMinutes + (millis()-clockBaseMs)/60000UL)%1440; }
static String timeString() { int m=timeMinutes(); char buf[8]; snprintf(buf,sizeof(buf),"%02d:%02d",m/60,m%60); return String(buf); }
static void drawHome() {
  ui.fillScreen(BG); label("CYD OS",14,12,WHITE,2); label("0.1",108,17,MUTED);
  label(clockSet?timeString():"--:--",268,17,MUTED); ui.drawFastHLine(12,42,296,LINE);
  const char *titles[]={"Videos","Files","Clock","Calculator","Settings"};
  const char *icons[]={">","=","O","+","*"};
  for(int i=0;i<5;i++) { int x=12+(i%3)*100,y=53+(i/3)*88; ui.fillRoundRect(x,y,96,78,9,CARD);
    center(icons[i],x+48,y+28,ACCENT,3); center(titles[i],x+48,y+61,WHITE); }
  label(sdReady?"SD ready":cardChecked?"No SD card":"SD not checked",14,218,MUTED); label("Media OS",245,218,MUTED);
}
static void loadFolder() {
  entries.clear(); page=0; truncated=false;
  if(!sdReady) return;
  File dir=SD.open(folder); if(!dir || !dir.isDirectory()) { if(dir) dir.close(); return; }
  while(true) {
    File f=dir.openNextFile(); if(!f) break;
    String n=f.name(); int slash=n.lastIndexOf('/'); if(slash>=0) n=n.substring(slash+1);
    bool isDir=f.isDirectory(); bool allowed=screen==Screen::Files || isDir || isVideo(n);
    if(allowed && n.length() && !n.startsWith(".")) {
      if(entries.size()>=120) { truncated=true; f.close(); break; }
      String path=(folder=="/"?String("/"):folder+"/")+n; entries.push_back({n,path,isDir});
    }
    f.close();
  }
  dir.close();
}
static void drawBrowser() {
  header(screen==Screen::Videos?"Videos":"Files");
  button(260,7,51,30,"Retry"); label(shortName(folder,36),13,50,MUTED);
  if(!sdReady) { center("No SD card mounted",160,106); center("Insert FAT32 card and tap Retry",160,132,MUTED); return; }
  if(entries.empty()) { center("No files found",160,109); center(screen==Screen::Videos?"Copy .mjpeg files to /videos":"This folder is empty",160,132,MUTED); }
  for(size_t i=0;i<4;i++) { size_t at=page*4+i; if(at>=entries.size()) break; int y=67+i*33;
    ui.fillRoundRect(10,y,300,29,5,CARD); label(entries[at].dir?"[DIR]":"FILE",18,y+10,ACCENT);
    label(shortName(entries[at].name,38),66,y+10); }
  button(10,204,70,28,"Up"); button(84,204,65,28,"Prev"); button(170,204,65,28,"Next");
  label(String(page+1)+"/"+String(max(size_t(1),(entries.size()+3)/4)),239,212,MUTED);
  if(truncated) label("120+",278,50,MUTED);
  if(notice.length()) { ui.fillRect(0,181,320,22,BG); center(shortName(notice,45),160,192,ACCENT); }
}
static void drawPlayerOverlay() {
  ui.fillRoundRect(28,74,264,92,9,CARD);
  center(playback==Playback::Paused?"Paused":String(videoError),160,91,WHITE,1);
  button(42,112,105,42,"Back",LINE);
  button(173,112,105,42,playback==Playback::Paused?"Resume":"Replay",ACCENT,BG);
}
static void drawClock() {
  header("Clock"); center(timeString(),160,95,WHITE,4);
  center(clockSet?"Local time (manual)":"Set local time below",160,131,MUTED);
  button(15,158,70,42,"Hour +"); button(90,158,70,42,"Hour -"); button(165,158,70,42,"Min +"); button(240,158,65,42,"Min -");
  center("Clock resets to last setting on restart",160,222,MUTED);
}
const char* keys[4][4]={{"7","8","9","/"},{"4","5","6","*"},{"1","2","3","-"},{"C","0","=","+"}};
static void drawCalculator() {
  header("Calculator"); ui.fillRoundRect(10,53,300,35,6,CARD); label(shortName(calcInput,21),19,62,WHITE,2);
  for(int r=0;r<4;r++) for(int c=0;c<4;c++)button(10+c*76,95+r*35,72,31,keys[r][c],c==3?LINE:CARD);
}
static void calcKey(char k) {
  if(k=='C') {calcInput="0";calcOp=0;calcFresh=true;return;}
  if(k>='0'&&k<='9') { if(calcFresh||calcInput=="0"||calcInput=="Error")calcInput=String(k);else if(calcInput.length()<15)calcInput+=k;calcFresh=false;return; }
  if(calcInput=="Error") {calcOp=0;return;}
  double val=calcInput.toDouble();
  if(calcOp&&!calcFresh) { if(calcOp=='/'&&val==0){calcInput="Error";calcOp=0;calcFresh=true;return;}
    if(calcOp=='+') val=calcLeft+val; else if(calcOp=='-')val=calcLeft-val; else if(calcOp=='*')val=calcLeft*val; else val=calcLeft/val;
    if(!isfinite(val)) {calcInput="Error";calcOp=0;calcFresh=true;return;}
    calcInput=String(val,4); while(calcInput.endsWith("0"))calcInput.remove(calcInput.length()-1);if(calcInput.endsWith("."))calcInput.remove(calcInput.length()-1);
  }
  calcLeft=val;calcOp=k=='='?0:k;calcFresh=true;
}
static void drawSettings() {
  header("Settings"); label("Brightness",13,59); button(13,76,45,38,"-"); button(262,76,45,38,"+");
  ui.fillRoundRect(66,85,188,20,6,CARD); ui.fillRoundRect(66,85,max(5,int(brightness)*188/255),20,6,ACCENT);
  button(13,123,294,36,"Calibrate touch"); button(13,166,294,36,"Retry SD card");
  center(CYD_40?"ESP32-32E / ST7796 / 4.0":CYD_ST7789?"ESP32-32E / ST7789":"ESP32-32E / ILI9341",160,218,MUTED);
}
static void drawCalibrate() {
  ui.fillScreen(BG); center("Touch the cross with your stylus",160,120,WHITE);
  center(String(calStep+1)+" / 3",160,145,MUTED);
  int x=targetX[calStep],y=targetY[calStep]; ui.drawCircle(x,y,11,ACCENT); ui.drawFastHLine(x-16,y,33,ACCENT);ui.drawFastVLine(x,y-16,33,ACCENT);
}
static void changeScreen(Screen next) {
  if(screen==Screen::Player && next!=Screen::Player)closeVideo(); screen=next;notice="";
  switch(screen) {
    case Screen::Home:drawHome();break;
    case Screen::Videos:if(!cardChecked){cardChecked=true;mountCard();}folder="/videos";loadFolder();drawBrowser();break;
    case Screen::Files:if(!cardChecked){cardChecked=true;mountCard();}folder="/";loadFolder();drawBrowser();break;
    case Screen::Clock:drawClock();break;
    case Screen::Calculator:drawCalculator();break;
    case Screen::Settings:drawSettings();break;
    case Screen::Calibrate:calStep=0;drawCalibrate();break;
    default:break;
  }
}
static void playSelected(const String &path) { if(screen!=Screen::Player) playerReturn=screen;currentVideo=path;screen=Screen::Player; if(!openVideo(path))drawPlayerOverlay(); }
static void onTap(int x,int y) {
  if(screen==Screen::Player) {
    if(playback==Playback::Playing) {setPaused(true);drawPlayerOverlay();return;}
    if(y>=108&&y<=165) {if(x>=35&&x<=150){closeVideo();screen=playerReturn;drawBrowser();return;}
      if(x>=169&&x<=290){if(playback==Playback::Paused){setPaused(false);ui.fillScreen(TFT_BLACK);}else playSelected(currentVideo);}}
    return;
  }
  if(screen!=Screen::Home&&y<43&&x<51){changeScreen(Screen::Home);return;}
  if(screen==Screen::Home) { if(x<12||y<53||y>=219)return; int col=(x-12)/100,row=(y-53)/88; if(col>2||row>1)return;
    const Screen apps[]={Screen::Videos,Screen::Files,Screen::Clock,Screen::Calculator,Screen::Settings};int i=row*3+col;if(i<5)changeScreen(apps[i]);return; }
  if(screen==Screen::Files||screen==Screen::Videos) {
    if(y<43&&x>=260){cardChecked=true;mountCard();loadFolder();drawBrowser();return;}
    if(y>=204){if(x<80){if(folder!="/"){folder=parentFolder(folder);loadFolder();}}else if(x<150&&page>0)--page;else if(x>=170&&x<235&&(page+1)*4<entries.size())++page;notice="";drawBrowser();return;}
    if(y>=67&&y<199){size_t index=page*4+(y-67)/33;if(index>=entries.size())return; Entry e=entries[index];
      if(e.dir){folder=e.path;loadFolder();drawBrowser();}else if(isVideo(e.name)){playSelected(e.path);}else{notice="Only .mjpeg playback in v0.1";drawBrowser();}}return;
  }
  if(screen==Screen::Clock&&y>=158&&y<200) {int offset=x<87?60:x<163?-60:x<238?1:-1;clockBaseMinutes=(timeMinutes()+offset+1440)%1440;clockBaseMs=millis();clockSet=true;prefs.putInt("clock",clockBaseMinutes);drawClock();return;}
  if(screen==Screen::Calculator&&x>=10&&x<314&&y>=95&&y<235){int r=(y-95)/35,c=(x-10)/76;if(r<4&&c<4){calcKey(keys[r][c][0]);drawCalculator();}return;}
  if(screen==Screen::Settings) {if(y>=76&&y<114){if(x<60)setBrightness(max(25,int(brightness)-25));else if(x>260)setBrightness(min(255,int(brightness)+25));drawSettings();}
    else if(y>=123&&y<159)changeScreen(Screen::Calibrate);else if(y>=166&&y<202){cardChecked=true;mountCard();drawSettings();}return;}
}
static int extrapolate(int raw0,int raw1,int p0,int p1,int edge) { return raw0+(raw1-raw0)*(edge-p0)/(p1-p0); }
static void calibrationTap(const RawTouch &raw) {
  Serial.printf("Touch: raw %d, %d\n",raw.a,raw.b);
  calPoints[calStep++]=raw;if(calStep<3){drawCalibrate();return;}
  int da=calPoints[1].a-calPoints[0].a, db=calPoints[1].b-calPoints[0].b; bool swap=abs(db)>abs(da);
  int a0=swap?calPoints[0].b:calPoints[0].a, a1=swap?calPoints[1].b:calPoints[1].a;
  int b0=swap?calPoints[0].a:calPoints[0].b, b1=swap?calPoints[2].a:calPoints[2].b;
  if(abs(a1-a0)<600||abs(b1-b0)<600){calStep=0;drawCalibrate();return;}
  TouchMap m{int16_t(extrapolate(a0,a1,25,294,0)),int16_t(extrapolate(a0,a1,25,294,319)),int16_t(extrapolate(b0,b1,25,214,0)),int16_t(extrapolate(b0,b1,25,214,239)),swap};
  saveTouchMap(m);changeScreen(Screen::Home);
}
void setup() {
  Serial.begin(115200);delay(100);Serial.println("CYD OS 0.1.4 booting");initBoard();clockSet=prefs.isKey("clock");clockBaseMinutes=constrain(prefs.getInt("clock",0),0,1439);clockBaseMs=millis();
#if CYD_40
  Serial.println("Touch: reusing existing LCD SPI bus (no reinitialization)");
  tft.initSharedTouch();
  Serial.println("LCD: GREEN after touch initialization");
  tft.fillScreen(TFT_GREEN);delay(1200);
#endif
  changeScreen(prefs.getBytesLength("touch")==sizeof(touchMap)?Screen::Home:Screen::Calibrate);
  Serial.println("UI: first screen drawn");
  Serial.println("SD: deferred until Files or Videos opens");
  Serial.printf("CYD OS ready: %u free heap\n",ESP.getFreeHeap());
}
void loop() {
  bool boot=digitalRead(0)==LOW;if(boot&&!bootDown){if(screen==Screen::Calibrate)changeScreen(Screen::Home);else if(screen==Screen::Home)changeScreen(Screen::Calibrate);else changeScreen(Screen::Home);}bootDown=boot;
  RawTouch raw;bool physicalDown=digitalRead(36)==LOW;
  if(physicalDown&&!touchDown&&readRawTouch(raw)) {touchDown=true;if(screen==Screen::Calibrate)calibrationTap(raw);else {int x,y;mapTouch(raw,x,y);Serial.printf("Touch: raw %d, %d -> %d, %d\n",raw.a,raw.b,x,y);onTap(x,y);}}
  if(!physicalDown)touchDown=false;
  if(screen==Screen::Player && playback==Playback::Playing){tickVideo();if(playback==Playback::Ended||playback==Playback::Error)drawPlayerOverlay();}
  if((screen==Screen::Clock||screen==Screen::Home)&&millis()-lastClock>1000){lastClock=millis();static int lastMinute=-1;int m=timeMinutes();if(m!=lastMinute){lastMinute=m;if(screen==Screen::Clock)drawClock();else drawHome();}}
  delay(3);
}
