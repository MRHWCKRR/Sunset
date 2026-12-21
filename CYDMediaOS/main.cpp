#include <Arduino.h>
#include "board.hpp"
#include "video.hpp"
#include "audio.hpp"
#include "version.hpp"
#include "sunset_link.hpp"
#include "internet.hpp"
#include "ui.hpp"
#include <math.h>
#include <vector>

enum class Screen { Home, Videos, Files, Player, Clock, Calculator, Settings, Calibrate, Bluetooth, Audio, Link, Extensions, WifiExplorer, WifiNetworks, WifiPassword, Quick, Music, FileActions, FileName, FileDelete };
static Screen screen = Screen::Home;
static UiCanvas ui;
static Screen audioReturn=Screen::Music;
static Screen playerReturn = Screen::Videos, linkReturn=Screen::Settings;
static const uint16_t BG=0x10A4, CARD=0x1948, LINE=0x2A2C, WHITE=0xF7DF, MUTED=0xA533, ACCENT=0xFC49, OK=0x7EAC;
static bool touchDown = false, bootDown = false, calibrationFromSettings=false;
static bool cardChecked = false;
static uint32_t lastActivity=0,shadeLast=0; static uint8_t sleepChoice=3; static bool screenSleeping=false,shadeTracking=false; static int shadeStartY=0;
static constexpr uint16_t sleepSeconds[]={0,30,60,120,300};
static const char *sleepLabels[]={"Never","30 sec","1 min","2 min","5 min"};
static bool playerControls = false, scrubbing = false, resumeAfterScrub = false;
static uint32_t scrubFrame=0, lastControlAction=0, lastTimelineDraw=0, lastScrubRead=0;
static uint32_t lastClock = 0;
static String folder = "/", currentVideo, notice, currentAudio;
static uint8_t btPage=0;
static uint32_t lastBtDraw=0;
static BluetoothView lastBtView{};
struct Entry { String name, path; bool dir; };
static std::vector<Entry> entries;
static size_t page = 0;
static std::vector<String> musicQueue;
static bool shuffleMusic=false,repeatMusic=false,musicActive=false;
static bool audioScrub=false,audioResume=false;
static uint32_t audioScrubMs=0,lastAudioDraw=0;
static bool manageFiles=false,moveClipboard=false,makeFolder=false;
static String selectedFile,clipboardPath,fileInput;
static bool selectedDir=false;
static File copySource,copyDest;
static String copyTarget;
static uint32_t copySize=0,copyWritten=0,lastCopyDraw=0;
static bool copying=false;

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
static bool isAudio(String s){s.toLowerCase();return (s.endsWith(".pcm")&&!s.endsWith(".audio.pcm"))||s.endsWith(".wav")||s.endsWith(".mp3");}
static bool isVideo(String s) { s.toLowerCase(); return s.endsWith(".mjpeg"); }
static String parentFolder(const String &path) { int p=path.lastIndexOf('/'); return p<=0?String("/"):path.substring(0,p); }
static int timeMinutes() { int internetMinutes;if(wifiLocalTime(internetMinutes))return internetMinutes; return (clockBaseMinutes + (millis()-clockBaseMs)/60000UL)%1440; }
static String timeString() { int m=timeMinutes(); char buf[8]; snprintf(buf,sizeof(buf),"%02d:%02d",m/60,m%60); return String(buf); }
static uint32_t lastHomeSignature=0;
static uint32_t homeSignature(){
  auto w=wifiView();auto l=linkView();auto b=bluetoothView();
  return uint32_t(timeMinutes()) | uint32_t(clockSet||w.timeValid)<<11 | uint32_t(w.state)<<12 |
         uint32_t(b.enabled)<<16 | uint32_t(b.connected)<<17 | uint32_t(l.enabled)<<18 |
         uint32_t(l.synced)<<19 | uint32_t(sdReady)<<20 | uint32_t(cardChecked)<<21 | uint32_t(musicActive)<<23;
}
static void statusItem(int x,const char *name,bool active,bool pending=false){
  ui.fillCircle(x,13,3,active?OK:pending?ACCENT:MUTED);label(name,x+7,9,active?WHITE:MUTED);
}
static void drawStatusBar(){
  auto w=wifiView();auto b=bluetoothView();auto l=linkView();
  ui.fillRect(0,0,320,26,CARD);
  label((clockSet||w.timeValid)?timeString():"--:--",12,9,WHITE);
  statusItem(138,"WiFi",w.state==WifiState::Connected,w.enabled);
  statusItem(184,"BT",b.connected,b.enabled);
  statusItem(219,"Link",l.synced,l.enabled);
  statusItem(270,"SD",sdReady,cardChecked&&!sdReady);
  ui.fillRoundRect(151,22,18,2,1,MUTED);
  lastHomeSignature=homeSignature();
}
static void appIcon(int id,int cx,int cy,uint16_t color){
  ui.fillRoundRect(cx-19,cy-19,38,38,8,color);
  switch(id){
    case 0:
      ui.fillRoundRect(cx-12,cy-9,24,18,3,BG);ui.fillTriangle(cx-4,cy-6,cx-4,cy+6,cx+7,cy,WHITE);break;
    case 1:
      ui.fillRoundRect(cx-13,cy-9,12,7,2,BG);ui.fillRoundRect(cx-13,cy-5,26,15,3,BG);ui.drawFastHLine(cx-10,cy-2,20,WHITE);break;
    case 2:
      ui.fillCircle(cx,cy,12,BG);ui.drawFastVLine(cx,cy-8,9,WHITE);ui.drawFastHLine(cx,cy,7,WHITE);break;
    case 3:
      ui.fillRoundRect(cx-10,cy-13,20,26,3,BG);ui.fillRect(cx-7,cy-10,14,6,WHITE);
      for(int r=0;r<3;++r)for(int c=0;c<3;++c)ui.fillRoundRect(cx-7+c*5,cy-1+r*4,4,3,1,WHITE);break;
    case 4:
      for(int i=0;i<8;++i){const int dx[]={0,7,10,7,0,-7,-10,-7},dy[]={-10,-7,0,7,10,7,0,-7};ui.fillCircle(cx+dx[i],cy+dy[i],4,BG);}
      ui.fillCircle(cx,cy,10,BG);ui.fillCircle(cx,cy,5,color);break;
    case 5:
      for(int r=0;r<2;++r)for(int c=0;c<2;++c)ui.fillRoundRect(cx-12+c*13,cy-12+r*13,11,11,3,BG);break;
    case 7:
      ui.fillCircle(cx-6,cy+7,5,BG);ui.fillCircle(cx+7,cy+4,5,BG);ui.fillRect(cx-2,cy-11,3,19,BG);ui.fillRect(cx+11,cy-12,3,17,BG);ui.fillRect(cx,cy-12,13,3,BG);break;
    case 6: // Wi-Fi explorer
      ui.drawCircle(cx,cy,13,BG);ui.drawCircle(cx,cy,8,BG);ui.fillCircle(cx,cy,3,BG);ui.drawFastHLine(cx-14,cy,28,BG);break;
  }
}
static void drawHome(){
  ui.fillScreen(BG);drawStatusBar();
  label("Sunset",12,36,WHITE,2);label(SUNSET_VERSION,97,42,MUTED);
  const char *titles[]={"Videos","Music","Files","Clock","Calculator","Settings","Extensions"};
  const int icons[]={0,7,1,2,3,4,5};
  const uint16_t colors[]={0xFD0D,0xD59B,0xE66D,0x6E5C,0xB39D,0xAEBB,0x76D1};
  for(int i=0;i<7;++i){
    int x=6+(i%4)*78,y=65+(i/4)*76;
    ui.fillRoundRect(x,y,74,70,9,CARD);
    appIcon(icons[i],x+37,y+25,colors[i]);center(titles[i],x+37,y+57,WHITE);
  }
  label(musicActive?"Music playing":sdReady?"SD ready":cardChecked?"No SD card":"SD not checked",12,222,MUTED);
  label("Swipe down for controls",172,222,MUTED);
}
static uint32_t quickSignature=0;
static uint32_t controlSignature(){return homeSignature() ^ (uint32_t(brightness)<<22) ^ (uint32_t(audioVolume())*2654435761UL);}
static void drawQuick(){
  header("Quick controls");
  auto w=wifiView();auto b=bluetoothView();auto l=linkView();
  label((clockSet||w.timeValid)?timeString():"--:--",272,18,MUTED);
  button(12,52,145,42,w.state==WifiState::Connected?"Wi-Fi connected":w.enabled?"Wi-Fi on":"Wi-Fi off",w.enabled?LINE:CARD);
  button(163,52,145,42,b.connected?"Headphones connected":b.enabled?"Bluetooth on":"Bluetooth off",b.enabled?LINE:CARD);
  button(12,100,145,38,l.synced?"Link synced":l.enabled?"Link on":"Link off",l.enabled?LINE:CARD);
  button(163,100,145,38,"Settings");
  label("Brightness",12,150);label(String(brightness*100/255)+"%",270,150,MUTED);
  button(12,165,44,26,"-");button(264,165,44,26,"+");
  ui.fillRoundRect(64,176,192,5,2,LINE);ui.fillRoundRect(64,176,max(1,int(brightness)*192/255),5,2,ACCENT);
  label("Volume",12,198);label(String(audioVolume())+"%",270,198,MUTED);
  button(12,211,44,24,"-");button(264,211,44,24,"+");
  ui.fillRoundRect(64,220,192,5,2,LINE);if(audioVolume())ui.fillRoundRect(64,220,max(1,int(audioVolume())*192/100),5,2,ACCENT);
  quickSignature=controlSignature();
}
static void loadFolder() {
  entries.clear(); page=0; truncated=false;
  if(!sdReady) return;
  File dir=SD.open(folder); if(!dir || !dir.isDirectory()) { if(dir) dir.close(); return; }
  while(true) {
    File f=dir.openNextFile(); if(!f) break;
    String n=f.name(); int slash=n.lastIndexOf('/'); if(slash>=0) n=n.substring(slash+1);
    bool isDir=f.isDirectory(); bool allowed=screen==Screen::Files || isDir || (screen==Screen::Music?isAudio(n):isVideo(n));
    if(allowed && n.length() && !n.startsWith(".")) {
      if(entries.size()>=120) { truncated=true; f.close(); break; }
      String path=(folder=="/"?String("/"):folder+"/")+n; entries.push_back({n,path,isDir});
    }
    f.close();
  }
  dir.close();
}
static void drawBrowser() {
  header(screen==Screen::Videos?"Videos":screen==Screen::Music?"Music":"Files");
  button(260,7,51,30,"Retry");
  if(screen==Screen::Files)button(190,7,65,30,manageFiles?"Done":"Manage",manageFiles?ACCENT:CARD);
  if(screen==Screen::Music&&currentAudio.length())button(180,7,74,30,"Now playing");
  label(shortName(folder,36),13,50,MUTED);
  if(!sdReady) { center("No SD card mounted",160,106); center("Insert FAT32 card and tap Retry",160,132,MUTED); return; }
  int rows=screen==Screen::Files&&manageFiles?3:4;
  if(entries.empty()) { center("No files found",160,109); center(screen==Screen::Videos?"Copy .mjpeg files to /videos":screen==Screen::Music?"Copy MP3, WAV or PCM to /music":"This folder is empty",160,132,MUTED); }
  for(int i=0;i<rows;i++) { size_t at=page*rows+i; if(at>=entries.size()) break; int y=67+i*33;
    ui.fillRoundRect(10,y,300,29,5,CARD); label(entries[at].dir?"[DIR]":"FILE",18,y+10,ACCENT);
    label(shortName(entries[at].name,38),66,y+10); }
  if(screen==Screen::Files&&manageFiles){
    button(10,169,96,28,"New folder");button(111,169,96,28,clipboardPath.length()?"Paste":"No clipboard");
    button(212,169,98,28,clipboardPath.length()?"Clear":"Select file");
  }
  button(10,204,70,28,"Up"); button(84,204,65,28,"Prev"); button(170,204,65,28,"Next");
  label(String(page+1)+"/"+String(max(size_t(1),(entries.size()+rows-1)/rows)),239,212,MUTED);
  if(truncated) label("120+",278,50,MUTED);
  if(notice.length()){ui.fillRect(8,49,304,15,BG);center(shortName(notice,46),160,56,ACCENT);}
}
static String timeMs(uint32_t ms){uint32_t sec=ms/1000;char b[20];if(sec>=3600)snprintf(b,sizeof(b),"%lu:%02lu:%02lu",(unsigned long)(sec/3600),(unsigned long)(sec/60%60),(unsigned long)(sec%60));else snprintf(b,sizeof(b),"%lu:%02lu",(unsigned long)(sec/60),(unsigned long)(sec%60));return String(b);}
static String mediaTime(uint32_t frames) {
  uint32_t s=frames/videoFps;char buf[20];
  if(s>=3600 || totalFrames/videoFps>=3600) snprintf(buf,sizeof(buf),"%lu:%02lu:%02lu",(unsigned long)(s/3600),(unsigned long)(s/60%60),(unsigned long)(s%60));
  else snprintf(buf,sizeof(buf),"%lu:%02lu",(unsigned long)(s/60),(unsigned long)(s%60));
  return String(buf);
}
static uint32_t shownFrame(){return scrubbing?scrubFrame:videoPositionFrame();}
static int timelineX=-1;
static uint32_t timelineSeconds=UINT32_MAX;
static bool timelineScrubbing=false;
static void drawTimelineBar(int x){
  ui.fillRoundRect(16,181,288,5,2,LINE);
  if(totalFrames){if(x>16)ui.fillRoundRect(16,181,x-16,5,2,ACCENT);ui.fillCircle(x,183,scrubbing?6:4,WHITE);}
}
static void drawPlayerTimeline(bool full=true){
  uint32_t at=shownFrame(),seconds=at/videoFps;int x=16;
  if(totalFrames)x+=int(uint64_t(min(at,totalFrames))*288/totalFrames);
  full=full||timelineX<0||timelineScrubbing!=scrubbing;
  if(full){ui.fillRect(0,160,320,46,BG);drawTimelineBar(x);}
  else if(x!=timelineX&&totalFrames){
    // The old code erased the entire bottom timeline every 300 ms, then
    // repainted the bar/text. Only restore the pixels around the moved dot.
    int left=max(0,min(timelineX,x)-9),right=min(320,max(timelineX,x)+10);
    ui.setClipRect(left,176,right-left,15);ui.fillRect(left,176,right-left,15,BG);
    drawTimelineBar(x);ui.clearClipRect();
  }
  if(full||(scrubbing&&(x!=timelineX||seconds!=timelineSeconds))){
    if(!full&&scrubbing){int old=constrain(timelineX,38,282);int tx=constrain(x,38,282);int left=min(old,tx)-35,right=max(old,tx)+35;ui.fillRect(left,162,right-left,16,BG);}
  if(scrubbing){int tx=constrain(x,38,282);ui.fillRoundRect(tx-35,162,70,16,4,CARD);center(mediaTime(scrubFrame),tx,170,WHITE);}
  else if(playback==Playback::Error)center(shortName(String(videoError),38),160,170,WHITE);
  else if(!canSeekVideo())center("Seeking unavailable",160,170,MUTED);
  }
  if(full||seconds!=timelineSeconds){
    if(!full&&seconds<timelineSeconds)ui.fillRect(16,192,126,14,BG);
    ui.setTextDatum(lgfx::textdatum_t::top_left);ui.setTextColor(MUTED,BG);ui.setTextSize(1);ui.drawString(mediaTime(at).c_str(),16,192);
  }
  if(full){String end=totalFrames?mediaTime(totalFrames):String("--:--");ui.setTextDatum(lgfx::textdatum_t::top_right);ui.setTextColor(MUTED,BG);ui.setTextSize(1);ui.drawString(end.c_str(),304,192);}
  timelineX=x;timelineSeconds=seconds;timelineScrubbing=scrubbing;
  lastTimelineDraw=millis();
}
static void drawPlayerFps(){
  ui.fillRect(253,207,67,30,BG);
  uint16_t fps=videoRenderedFpsTenths();
  String value=fps?String(fps/10)+"."+String(fps%10)+" FPS":String("-- FPS");
  center(value,286,215,WHITE);center(String("of ")+String(videoFps),286,230,MUTED);
}
static void drawPlayerOverlay() {
  playerControls=true;setVideoOverlay(true);
  ui.fillRect(0,0,320,34,BG);button(6,4,38,26,"<",CARD);
  String name=currentVideo.substring(currentVideo.lastIndexOf('/')+1);if(isVideo(name))name.remove(name.length()-6);
  center(shortName(name,23),160,17,WHITE);button(257,4,59,26,videoModeLabel(),CARD);
  drawPlayerTimeline();ui.fillRect(0,206,320,34,BG);
  ui.fillRoundRect(80,207,42,30,7,CARD);ui.fillTriangle(111,214,111,230,96,222,WHITE);ui.fillRect(91,214,3,16,WHITE);
  ui.fillRoundRect(140,207,40,30,7,ACCENT);
  if(playback==Playback::Playing){ui.fillRect(153,214,4,16,BG);ui.fillRect(163,214,4,16,BG);}
  else ui.fillTriangle(155,213,155,231,169,222,BG);
  ui.fillRoundRect(198,207,42,30,7,CARD);ui.fillTriangle(209,214,209,230,224,222,WHITE);ui.fillRect(226,214,3,16,WHITE);
  center(videoSpeedLabel(),36,222,MUTED);if(videoHasAudio())center("BT audio",36,233,OK);drawPlayerFps();
}
static void hidePlayerOverlay(){playerControls=false;setVideoOverlay(false);}
static bool indexingProgress(uint32_t at,uint32_t bytes){
  uint32_t pct=bytes?uint64_t(at)*100/bytes:0;
  ui.fillRect(8,83,304,77,BG);center("Preparing seek timeline",160,98,WHITE,2);
  ui.fillRoundRect(30,124,260,8,4,LINE);if(pct)ui.fillRoundRect(30,124,int(pct*260/100),8,4,ACCENT);
  center(String(pct)+"%  -  BOOT to skip",160,146,MUTED);
  return digitalRead(0)!=LOW;
}
static void drawClock() {
  header("Clock"); center(timeString(),160,95,WHITE,4);
  center(wifiView().timeValid?"Internet time":clockSet?"Local time (manual)":"Set local time below",160,131,MUTED);
  button(15,158,70,42,"Hour +"); button(90,158,70,42,"Hour -"); button(165,158,70,42,"Min +"); button(240,158,65,42,"Min -");
  center("Time sync: Settings > Date & time",160,222,MUTED);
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
enum class SettingsTab : uint8_t { Display, WiFi, Bluetooth, Storage, DateTime, Extensions };
static SettingsTab settingsTab=SettingsTab::Display;
static uint32_t settingsWifiRevision=0,settingsLastDraw=0;
static bool settingsLinkSynced=false,settingsLinkEnabled=false,settingsBtConnected=false;
static String utcLabel(){
  int mins=wifiView().utcMinutes;char text[24];
  snprintf(text,sizeof(text),"UTC%c%02d:%02d",mins<0?'-':'+',abs(mins)/60,abs(mins)%60);
  return String(text);
}
static void drawSettings(){
  header("Settings");
  const char *tabs[]={"Display","Wi-Fi","Bluetooth","Storage","Date & time","Extensions"};
  ui.fillRect(0,46,96,194,CARD);ui.drawFastVLine(96,46,194,LINE);
  for(int i=0;i<6;++i){
    int y=50+i*31;
    if(i==int(settingsTab))ui.fillRoundRect(4,y,88,28,5,LINE);
    label(tabs[i],10,y+10,i==int(settingsTab)?ACCENT:MUTED);
  }
  auto w=wifiView();auto l=linkView();auto b=bluetoothView();
  switch(settingsTab){
    case SettingsTab::Display:
      label("Brightness",107,57);label(String(brightness*100/255)+"%",276,57,MUTED);
      button(107,76,37,28,"-");button(270,76,38,28,"+");
      ui.fillRoundRect(150,87,114,6,3,LINE);ui.fillRoundRect(150,87,max(1,int(brightness)*114/255),6,3,ACCENT);
      button(107,116,201,28,String("LCD: ")+videoSpeedLabel());
      button(107,152,201,30,"Calibrate touch");
      button(107,190,201,32,String("Screen sleep: ")+sleepLabels[sleepChoice]);break;
    case SettingsTab::WiFi:
      label("On-device Wi-Fi",107,57,WHITE);
      button(107,75,201,28,w.enabled?"Wi-Fi: ON":"Wi-Fi: OFF",w.enabled?LINE:CARD);
      label(shortName(String(w.message),32),107,113,MUTED);
      if(w.state==WifiState::Connected){label(shortName(String(w.ssid),30),107,131);label(String("IP: ")+w.ip,107,148,MUTED);}
      button(107,169,201,29,w.state==WifiState::Connected?"Network details":"Choose network");
      button(107,204,201,27,"Forget saved network",w.remembered?CARD:LINE);break;
    case SettingsTab::Bluetooth:
      label("Headphone audio",107,58);
      label(shortName(String(b.status),32),107,82,MUTED);
      button(107,109,201,32,"Manage headphones");
      button(107,153,201,32,String("Video delay: ")+String(videoAudioDelay())+" ms");
      label("Adjust for headphone latency",107,193,MUTED);
      label("Wi-Fi pauses during Bluetooth",107,212,MUTED);break;
    case SettingsTab::Storage:
      label(sdReady?"SD card mounted":"SD card not mounted",107,58,sdReady?ACCENT:MUTED);
      if(sdReady)label(String("SD clock: ")+String(sdClockHz/1000000)+" MHz",107,81,MUTED);
      button(107,107,201,33,sdFastMode?"SD mode: Fast":"SD mode: Safe");
      button(107,154,201,33,"Retry SD card");break;
    case SettingsTab::DateTime:
      label("Internet time",107,55);
      button(107,72,201,29,w.autoTime?"Auto sync: ON":"Auto sync: OFF",w.autoTime?LINE:CARD);
      label(w.syncing?"Synchronising...":w.syncFailed?"Time sync failed":w.timeValid?"Time synced":"Not synced",107,109,MUTED);
      button(107,125,201,29,"Sync now",w.state==WifiState::Connected?CARD:LINE);
      label("Time zone (fixed offset)",107,165,MUTED);
      button(107,179,36,30,"-");center(utcLabel(),207,194);button(272,179,36,30,"+");
      label("30-minute steps",107,219,MUTED);break;
    case SettingsTab::Extensions:
      label("Sunset Link",107,58);
      label(l.synced?"DevKit synced":l.enabled?"Searching for module":"Standalone",107,82,l.synced?ACCENT:MUTED);
      button(107,105,201,32,l.enabled?"Optional helper: ON":"Optional helper: OFF",l.enabled?LINE:CARD);
      button(107,153,201,32,"Link diagnostics");break;
  }
  settingsWifiRevision=w.revision;settingsLinkSynced=l.synced;settingsLinkEnabled=l.enabled;settingsBtConnected=b.connected;settingsLastDraw=millis();
}
static uint8_t wifiPage=0;
static uint32_t wifiPageRevision=0;
static char joinSsid[33]{},joinPass[65]{};
static bool joinSecure=false,joinRemember=false,keyboardUpper=false,keyboardSymbols=false,joinReveal=false;
static const char *keyboardRows[3][4]={
  {"1234567890","qwertyuiop","asdfghjkl","zxcvbnm"},
  {"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},
  {"!@#$%^&*()","-_=+[]{}|\\",";:'\",.<>/?","~`"}
};
static void drawWifiNetworks(){
  auto w=wifiView();header("Wi-Fi networks");
  label(shortName(String(w.message),32),13,51,MUTED);
  if(w.state==WifiState::Connected){
    center(shortName(String(w.ssid),30),160,100,WHITE,2);
    center(String("IP: ")+w.ip,160,136,MUTED);
    button(13,183,143,33,"Disconnect");button(164,183,143,33,"Forget network"); 
  }else if(w.state==WifiState::Off||w.state==WifiState::Paused){
    center(w.state==WifiState::Off?"Enable Wi-Fi in Settings":"Wi-Fi paused for media / Bluetooth",160,117,MUTED);
  }else{
    button(236,49,70,25,w.state==WifiState::Scanning?"Scanning":"Scan",w.state==WifiState::Scanning||w.state==WifiState::Connecting?LINE:CARD);
    if(w.state==WifiState::Failed){
      center(shortName(String(w.message),44),160,110,WHITE);
      center(String("Status ")+String(w.staStatus)+" / reason "+String(w.disconnectReason),160,135,MUTED);
      center("Scan to retry",160,161,MUTED);
    }else if(w.state==WifiState::Connecting){
      center(w.associated?"Waiting for IP address...":"Joining network...",160,110,WHITE);
      center(String("Status ")+String(w.staStatus)+" / reason "+String(w.disconnectReason),160,135,MUTED);
    }
    for(uint8_t row=0;row<4;++row){
      WifiNetwork net;if(!wifiNetwork(wifiPage*4+row,net))break;
      int y=79+row*29;ui.fillRoundRect(10,y,300,26,5,CARD);
      label(shortName(String(net.ssid),29),16,y+4);label(String(int(net.rssi))+" dBm",244,y+4,MUTED);
      label(net.secure?"Secured":"Open",16,y+15,MUTED);
    }
    button(10,205,70,27,"Prev");button(240,205,70,27,"Next");
    if(w.remembered&&!w.count&&w.state!=WifiState::Scanning&&w.state!=WifiState::Connecting)button(88,205,144,27,"Retry saved");else center(String(wifiPage+1)+"/"+String(max(1,(int(w.count)+3)/4)),160,218,MUTED);
  }
  wifiPageRevision=w.revision;
}
static int keyboardMode(){return keyboardSymbols?2:keyboardUpper?1:0;}
static void drawWifiPassword(){
  header("Join Wi-Fi");
  button(224,9,87,26,joinRemember?"Save: ON":"Save: OFF",joinRemember?LINE:CARD);
  label(notice.length()?shortName(notice,40):shortName(String(joinSsid),32),12,49,notice.length()?ACCENT:MUTED);
  String masked;for(size_t i=0;i<strlen(joinPass)&&i<30;++i)masked+='*';
  String shown=joinReveal?String(joinPass):masked;
  if(shown.length()>32)shown=shown.substring(shown.length()-32);
  ui.fillRoundRect(10,62,238,22,4,CARD);label(shown.length()?shown:joinSecure?"Enter password":"Open network",16,69);
  button(250,62,60,22,joinReveal?"Hide":"Show");label(String(strlen(joinPass))+"/64",273,49,MUTED);

  const auto &rows=keyboardRows[keyboardMode()];
  for(int r=0;r<4;++r)for(int c=0;rows[r][c];++c){char key[2]={rows[r][c],0};button(6+c*31,88+r*28,29,26,key);}
  button(6,202,48,30,keyboardUpper?"abc":"ABC");button(56,202,47,30,keyboardSymbols?"ABC":"#+=");
  button(105,202,76,30,"Space");button(183,202,54,30,"Del");button(239,202,75,30,"Join",ACCENT,BG);
}
static uint32_t lastLinkDraw=0;
static LinkView lastLinkView{};
static void drawLink(){
  auto v=linkView();header("Sunset Link");
  const char *status=!v.enabled?"Off - standalone":v.synced?"DevKit synced":v.connected?"Update DevKit firmware":"Searching - standalone";
  center(status,160,50,v.synced?ACCENT:MUTED,1);
  button(13,67,294,30,v.enabled?"Optional helper: ON":"Optional helper: OFF",v.enabled?ACCENT:CARD);
  label("Processing: CYD (local)",14,108);
  label(String("DevKit RAM: ")+(v.connected?String(v.heap/1024)+" KB":"--"),14,125);
  label(String("Round trip: ")+(v.connected?String(v.rttMs)+" ms":"--"),14,142);
  label(String("Verified: ")+String(v.verifiedBytes/1024)+" / 32 KB",14,159);
  label(String("Rate: ")+String(v.rate/1024)+" KB/s  Errors: "+String(v.errors),14,176);
  button(13,197,294,31,v.testing?"Testing...":"Test transfer",v.synced?CARD:LINE);
  lastLinkDraw=millis();lastLinkView=v;
}
static uint8_t extPage=0;
static uint32_t lastExtDraw=0;
static LinkScanView lastExtScan{};
static bool lastExtEnabled=false,lastExtConnected=false,lastExtSynced=false,lastExtCap=false;
static void drawExtensions(){
  header("Extensions");
  auto v=linkView();label(v.synced?"DevKit connected":v.enabled?"Searching for module":"Module off",12,52,v.synced?ACCENT:MUTED);
  button(226,48,82,25,"Link");
  // Add future extension app tiles here; each has its own screen and capability.
  ui.fillRoundRect(12,83,142,86,8,CARD);
  appIcon(6,83,105,linkCanScan()?0x76D1:MUTED);
  center("Wi-Fi Explorer",83,141,WHITE);
  center(linkCanScan()?"Available":"Module required",83,156,MUTED);
  lastExtDraw=millis();lastExtEnabled=v.enabled;lastExtConnected=v.connected;lastExtSynced=v.synced;lastExtCap=linkCanScan();
}
static void drawWifiExplorer(){
  auto v=linkView();auto scan=linkScanView();bool available=linkCanScan();
  header("Wi-Fi Explorer");
  if(!v.enabled){
    center("Optional modules are off",160,83,MUTED);
    center("Sunset works independently",160,106,WHITE);
    button(13,144,294,35,"Enable Sunset Link");
  }else if(!v.synced){
    center(v.connected?"Update DevKit firmware":"Searching for a module...",160,83,WHITE);
    center("Sunset remains standalone",160,106,MUTED);
    button(13,144,294,35,"Link settings");
  }else if(!available){
    center("Module connected",160,77,ACCENT);
    center("Wi-Fi tool requires updated firmware",160,106,MUTED);
    button(13,144,294,35,"Link settings");
  }else{
    label("2.4 GHz / DevKit",12,52,MUTED);
    button(226,48,82,25,scan.status==ScanStatus::Scanning?"Scanning":"Scan",scan.status==ScanStatus::Scanning?LINE:CARD);
    if(scan.status==ScanStatus::Idle)center("Tap Scan to discover networks",160,119,MUTED);
    else if(scan.status==ScanStatus::Scanning)center("Listening for nearby access points...",160,119,MUTED);
    else if(scan.status==ScanStatus::Failed)center("Scan failed. Tap Scan to retry.",160,119,MUTED);
    else if(!scan.count)center("No networks found",160,119,MUTED);
    if(scan.status==ScanStatus::Ready&&scan.count){
      for(uint8_t row=0;row<4;++row){
        LinkNetwork net;uint8_t index=extPage*4+row;if(!linkNetwork(index,net))break;
        int y=81+row*29;
        ui.fillRoundRect(10,y,300,26,5,CARD);
        label(shortName(String(net.ssid),28),16,y+3,WHITE);
        label(String("CH ")+String(net.channel)+"   "+String(int(net.rssi))+" dBm   "+(net.secured?"Secured":"Open"),16,y+14,MUTED);
      }
      button(10,205,70,27,"Prev");button(240,205,70,27,"Next");
      center(String(extPage+1)+"/"+String((scan.count+3)/4)+"  ("+String(scan.count)+")",160,218,MUTED);
    }
  }
  lastExtDraw=millis();lastExtScan=scan;lastExtEnabled=v.enabled;lastExtConnected=v.connected;lastExtSynced=v.synced;lastExtCap=available;
}
static void drawBluetooth(){
  auto v=bluetoothView();header("Bluetooth");
  center(shortName(String(v.status),46),160,56,ACCENT);
  if(v.connected){
    center("Bluetooth Classic audio",160,90,WHITE,1);
    button(13,110,294,33,"Play test tone");
    button(13,150,294,33,"Disconnect");
    button(13,190,294,33,"Turn off (restart)");
  }else{
    button(13,68,142,27,v.scanning?"Scanning...":"Scan");
    button(161,68,146,27,"Off (restart)");
    if(v.count==0)center(v.scanning?"Put headphones in pairing mode":"Tap Scan to find headphones",160,131,MUTED);
    for(uint8_t row=0;row<4;++row){
      HeadphoneDevice d;if(!bluetoothDevice(btPage*4+row,d))break;
      char mac[20];snprintf(mac,sizeof(mac),"%02X:%02X:%02X:%02X:%02X:%02X",d.address[0],d.address[1],d.address[2],d.address[3],d.address[4],d.address[5]);
      button(13,99+row*27,294,25,shortName(d.name[0]?String(d.name):String(mac),40));
    }
    button(13,211,75,24,"Prev");button(232,211,75,24,"Next");
    center(String(btPage+1)+"/"+String(max(1,(int(v.count)+3)/4)),160,223,MUTED);
  }
  lastBtView=v;lastBtDraw=millis();
}
static void drawAudioTimeline(){
  uint32_t duration=bluetoothAudioDurationMs(),at=audioScrub?audioScrubMs:bluetoothAudioPositionMs();
  at=min(at,duration);
  ui.fillRect(10,128,300,34,BG);ui.fillRoundRect(16,135,288,5,2,LINE);
  int x=16+(duration?uint64_t(at)*288/duration:0);if(x>16)ui.fillRoundRect(16,135,x-16,5,2,ACCENT);ui.fillCircle(x,137,4,WHITE);
  label(timeMs(at),16,149,MUTED);center(timeMs(duration),278,153,MUTED);
  lastAudioDraw=millis();
}
static void drawAudio(){
  header("Music");auto v=bluetoothView();
  center(shortName(currentAudio.substring(currentAudio.lastIndexOf('/')+1),40),160,58,WHITE);
  bool art=false;String cover=currentAudio.substring(0,currentAudio.lastIndexOf('.'))+".jpg";
  File jpg;if(currentAudio.length())jpg=SD.open(cover);if(jpg&&!jpg.isDirectory()&&jpg.size()>0&&jpg.size()<=16384){
    size_t size=jpg.size();uint8_t *data=(uint8_t*)malloc(size);
    if(data){if(jpg.read(data,size)==size)art=tft.drawJpg(data,size,tft.width()*137/320,uiPhysicalY(69),tft.width()*46/320,uiPhysicalY(44),0,0,0.5f,0.5f);free(data);}
  }if(jpg)jpg.close();if(!art)appIcon(7,160,91,ACCENT);
  center(v.audioPlaying?(v.audioPaused?"Paused":"Bluetooth audio"):bluetoothAudioEnded()?"Finished":"Stopped",160,119,MUTED);
  drawAudioTimeline();
  button(10,168,57,32,"Prev");button(73,168,82,32,v.audioPlaying?(v.audioPaused?"Resume":"Pause"):"Play",ACCENT,BG);
  button(161,168,75,32,"Stop");button(242,168,68,32,"Next");
  button(10,207,80,26,shuffleMusic?"Shuffle ON":"Shuffle OFF",shuffleMusic?LINE:CARD);
  button(95,207,80,26,repeatMusic?"Repeat ON":"Repeat OFF",repeatMusic?LINE:CARD);
  button(180,207,38,26,"-");center(String(audioVolume())+"%",246,220,MUTED);button(272,207,38,26,"+");
  lastBtView=v;lastBtDraw=millis();
}
static bool startMusic(const String &path){
  if(!bluetoothView().connected)return false;
  String lower=path;lower.toLowerCase();if(lower.endsWith(".mp3")){ui.fillRect(0,45,320,195,BG);center("Preparing MP3...",160,108,WHITE,2);center("Building seek timeline",160,135,MUTED);}
  if(!bluetoothOpenAudio(path))return false;
  currentAudio=path;musicActive=true;return true;
}
static bool stepMusic(int direction){
  if(musicQueue.empty())return false;
  int n=musicQueue.size(),at=-1;for(int i=0;i<n;++i)if(musicQueue[i]==currentAudio){at=i;break;}
  if(shuffleMusic&&n>1&&direction>0){int k=(at+1+random(n-1)+n)%n;return startMusic(musicQueue[k]);}
  int next=(at+direction+n)%n;return startMusic(musicQueue[next]);
}
static String baseName(const String &path){return path.substring(path.lastIndexOf('/')+1);}
static String childPath(const String &name){return (folder=="/"?String("/"):folder+"/")+name;}
static bool safeName(const String &n){
  if(!n.length()||n.length()>64||n.startsWith(".")||n.endsWith(".")||n.endsWith(" "))return false;
  for(size_t i=0;i<n.length();++i){char c=n[i];if(c<32||strchr("/\\:*?\"<>|",c))return false;}return true;
}
static bool samePath(String a,String b){a.toLowerCase();b.toLowerCase();return a==b;}
static bool insidePath(String p,String root){p.toLowerCase();root.toLowerCase();return p==root||p.startsWith(root+"/");}
static void drawFileActions(){
  header("File actions");center(shortName(baseName(selectedFile),42),160,57);
  button(12,77,146,38,"Open");button(162,77,146,38,"Rename");
  button(12,121,146,38,selectedDir?"Copy unavailable":"Copy");button(162,121,146,38,"Move");
  button(12,165,296,38,"Delete",LINE);
  center("Operations affect this item only",160,224,MUTED);
}
static void drawFileName(){
  header(makeFolder?"New folder":"Rename");
  ui.fillRoundRect(9,51,302,31,5,CARD);label(shortName(fileInput,44),15,61);
  for(int r=0;r<4;++r){const char *row=keyboardRows[keyboardMode()][r];for(int c=0;c<int(strlen(row));++c)button(6+c*31,88+r*28,29,25,String(row[c]));}
  button(6,202,48,30,"Aa");button(59,202,46,30,"123");button(110,202,69,30,"Space");button(184,202,50,30,"Del");button(239,202,75,30,"Save",ACCENT,BG);
}
static void drawFileDelete(){header("Delete item");center(shortName(baseName(selectedFile),42),160,88);center(selectedDir?"Only empty folders can be deleted":"This cannot be undone",160,116,MUTED);button(15,164,142,40,"Cancel");button(163,164,142,40,"Delete",ACCENT,BG);}
static void finishCopy(bool success,const char *message){
  if(copySource)copySource.close();if(copyDest)copyDest.close();
  if(!success&&copyTarget.length())SD.remove(copyTarget);
  copying=false;copyTarget="";notice=message;if(success)clipboardPath="";loadFolder();drawBrowser();
}
static void drawCopy(){header("Copying");center(shortName(baseName(copyTarget),40),160,90);uint32_t percent=copySize?uint64_t(copyWritten)*100/copySize:100;center(String(percent)+"%",160,127,ACCENT,2);button(80,169,160,38,"Cancel");}
static void pasteFile(){
  if(!clipboardPath.length()){notice="Select Copy or Move first";return;}
  String dest=childPath(baseName(clipboardPath));
  if(insidePath(dest,clipboardPath)||SD.exists(dest)){notice="Destination already exists or is invalid";return;}
  if(moveClipboard){if(SD.rename(clipboardPath,dest)){clipboardPath="";loadFolder();notice="Moved";}else notice="Move failed";return;}
  copySource=SD.open(clipboardPath);if(!copySource||copySource.isDirectory()){if(copySource)copySource.close();notice="Cannot copy this item";return;}
  copyDest=SD.open(dest,FILE_WRITE);
  if(!copyDest){copySource.close();notice="Cannot create destination";return;}
  copyTarget=dest;copySize=copySource.size();copyWritten=0;copying=true;drawCopy();
}
static void tickCopy(){
  uint8_t buf[2048];
  if(copyWritten>=copySize){copyDest.flush();copyDest.close();File check=SD.open(copyTarget);bool ok=check&&check.size()==copySize;if(check)check.close();finishCopy(ok,ok?"Copied":"Copy incomplete; partial removed");return;}
  size_t want=min(sizeof(buf),size_t(copySize-copyWritten));size_t n=copySource.read(buf,want);
  if(n!=want||copyDest.write(buf,n)!=n){finishCopy(false,"Copy failed; partial removed");return;}
  copyWritten+=n;if(millis()-lastCopyDraw>=400){lastCopyDraw=millis();drawCopy();}
}
static void drawCalibrate() {
  ui.fillScreen(BG); center("Touch the cross with your stylus",160,120,WHITE);
  center(String(calStep+1)+" / 3",160,145,MUTED);
  int x=targetX[calStep],y=targetY[calStep]; ui.drawCircle(x,y,11,ACCENT); ui.drawFastHLine(x-16,y,33,ACCENT);ui.drawFastVLine(x,y-16,33,ACCENT);
}
static void changeScreen(Screen next) {
  if(screen==Screen::Player && next!=Screen::Player)closeVideo();
  if(screen==Screen::Audio&&next!=Screen::Audio)audioScrub=false;
  if(screen==Screen::Link&&next!=Screen::Link)linkCancelTest();
  if(screen==Screen::WifiExplorer&&next!=Screen::WifiExplorer)linkScanCancel();
  if(screen==Screen::WifiPassword&&next!=Screen::WifiPassword){memset(joinPass,0,sizeof(joinPass));joinReveal=false;}
  screen=next;notice="";
  switch(screen) {
    case Screen::Home:drawHome();break;
    case Screen::Quick:drawQuick();break;
    case Screen::Videos:if(!cardChecked){cardChecked=true;mountCard();}folder="/videos";loadFolder();drawBrowser();break;
    case Screen::Music:if(!cardChecked){cardChecked=true;mountCard();}folder="/music";loadFolder();drawBrowser();break;
    case Screen::Files:manageFiles=false;if(!cardChecked){cardChecked=true;mountCard();}folder="/";loadFolder();drawBrowser();break;
    case Screen::Clock:drawClock();break;
    case Screen::Calculator:drawCalculator();break;
    case Screen::Settings:drawSettings();break;
    case Screen::Bluetooth:wifiSetPaused(true);btPage=0;drawBluetooth();break;
    case Screen::Link:drawLink();break;
    case Screen::Extensions:drawExtensions();break;
    case Screen::WifiExplorer:extPage=0;drawWifiExplorer();break;
    case Screen::WifiNetworks:wifiPage=0;drawWifiNetworks();break;
    case Screen::WifiPassword:drawWifiPassword();break;
    case Screen::Audio:drawAudio();break;
    case Screen::Calibrate:calStep=0;drawCalibrate();break;
    default:break;
  }
}
static void playSelected(const String &path) {
  if(screen!=Screen::Player)playerReturn=screen;
  bluetoothCloseAudio();musicActive=false;wifiSetPaused(true);currentVideo=path;screen=Screen::Player;scrubbing=false;playerControls=false;
  ui.fillScreen(TFT_BLACK);
  bool ok=openVideo(path,indexingProgress);lastControlAction=millis();
  if(!ok)drawPlayerOverlay();
  // The BOOT key can skip a legacy scan; do not also interpret it as Home.
  if(digitalRead(0)==LOW)bootDown=true;
}
static void stepVideo(int direction){
  if(entries.empty())return;
  int start=-1;for(size_t i=0;i<entries.size();++i)if(entries[i].path==currentVideo){start=int(i);break;}
  int n=int(entries.size());if(start<0)start=direction>0?n-1:0;
  for(int i=1;i<=n;++i){int k=(start+direction*i+n)%n;if(!entries[k].dir&&isVideo(entries[k].name)){
    String next=entries[k].path;page=size_t(k)/(playerReturn==Screen::Files&&manageFiles?3:4);playSelected(next);drawPlayerOverlay();return;}}
}
static void updateScrub(int x){
  uint32_t next=uint64_t(constrain(x,16,304)-16)*totalFrames/288;
  if(scrubFrame!=next){scrubFrame=next;drawPlayerTimeline(false);}
}
static void onTap(int x,int y) {
  if(screen==Screen::Player) {
    lastControlAction=millis();
    if(!playerControls){drawPlayerOverlay();return;}
    if(y<34&&x<50){closeVideo();screen=playerReturn;playerControls=scrubbing=false;drawBrowser();return;}
    if(y<34&&x>=253&&playback!=Playback::Error){cycleVideoMode();drawPlayerOverlay();return;}
    if(y>=170&&y<193&&x>=8&&x<=312&&canSeekVideo()&&playback!=Playback::Error){
      scrubbing=true;resumeAfterScrub=playback==Playback::Playing;setPaused(true);scrubFrame=uint64_t(constrain(x,16,304)-16)*totalFrames/288;drawPlayerOverlay();return;
    }
    if(y>=204){
      if(x>=70&&x<=130)stepVideo(-1);
      else if(x>=131&&x<=189){
        if(playback==Playback::Playing)setPaused(true);
        else if(playback==Playback::Paused)setPaused(false);
        else if(playback==Playback::Ended&&totalFrames){if(!seekVideo(0,true))playSelected(currentVideo);}
        else playSelected(currentVideo);
        drawPlayerOverlay();
      }else if(x>=190&&x<=250)stepVideo(1);
    }else if(y>=34&&y<160&&(playback==Playback::Playing||playback==Playback::Paused))hidePlayerOverlay();
    return;
  }
  if(copying){if(y>=169&&y<207)finishCopy(false,"Copy cancelled");return;}
  if(screen==Screen::FileActions||screen==Screen::FileDelete||screen==Screen::FileName){
    if(y<43&&x<51){screen=Screen::Files;drawBrowser();return;}
    if(screen==Screen::FileActions){
      if(y>=77&&y<115&&x<160){screen=Screen::Files;if(selectedDir){folder=selectedFile;loadFolder();drawBrowser();}else if(isVideo(selectedFile))playSelected(selectedFile);else if(isAudio(selectedFile)&&startMusic(selectedFile)){musicQueue={selectedFile};audioReturn=Screen::Files;changeScreen(Screen::Audio);}else{notice="Cannot open item";drawBrowser();}return;}
      if(musicActive){notice="Stop music before file operations";screen=Screen::Files;drawBrowser();return;}bluetoothCloseAudio();
      if(y>=77&&y<115){makeFolder=false;fileInput=baseName(selectedFile);keyboardUpper=keyboardSymbols=false;screen=Screen::FileName;drawFileName();}
      else if(y>=121&&y<159){if(x>=160||!selectedDir){clipboardPath=selectedFile;moveClipboard=x>=160;notice=moveClipboard?"Move: choose destination":"Copy: choose destination";}else notice="Folder copy unavailable";screen=Screen::Files;drawBrowser();}
      else if(y>=165&&y<203){screen=Screen::FileDelete;drawFileDelete();}return;
    }
    if(screen==Screen::FileDelete){if(y>=164&&y<204){if(x>=160){bool ok=selectedDir?SD.rmdir(selectedFile):SD.remove(selectedFile);notice=ok?"Deleted":"Delete failed (folder must be empty)";if(ok&&samePath(clipboardPath,selectedFile))clipboardPath="";loadFolder();}screen=Screen::Files;drawBrowser();}return;}
    if(y>=88&&y<200&&x>=6&&x<316){int r=(y-88)/28,c=(x-6)/31;const char *row=keyboardRows[keyboardMode()][r];if(c<int(strlen(row))&&fileInput.length()<64)fileInput+=row[c];}
    else if(y>=202&&y<232){if(x<54){keyboardUpper=!keyboardUpper;keyboardSymbols=false;}else if(x<104)keyboardSymbols=!keyboardSymbols;else if(x<182&&fileInput.length()<64)fileInput+=' ';else if(x<239&&x>=183&&fileInput.length())fileInput.remove(fileInput.length()-1);else if(x>=239){
      if(!safeName(fileInput)){notice="Invalid filename";screen=Screen::Files;drawBrowser();return;}
      String dest=childPath(fileInput);bool ok=!SD.exists(dest)&&(makeFolder?SD.mkdir(dest):SD.rename(selectedFile,dest));
      if(ok&&!makeFolder&&samePath(clipboardPath,selectedFile))clipboardPath=dest;
      notice=ok?"Saved":"Name exists or operation failed";screen=Screen::Files;loadFolder();drawBrowser();return;
    }}drawFileName();return;
  }
  if(screen!=Screen::Home&&y<43&&x<51){
    if(screen==Screen::Bluetooth){settingsTab=SettingsTab::Bluetooth;changeScreen(Screen::Settings);}
    else if(screen==Screen::Link)changeScreen(linkReturn);
    else if(screen==Screen::WifiNetworks){settingsTab=SettingsTab::WiFi;changeScreen(Screen::Settings);}
    else if(screen==Screen::WifiPassword)changeScreen(Screen::WifiNetworks);
    else if(screen==Screen::WifiExplorer)changeScreen(Screen::Extensions);
    else if(screen==Screen::Audio){screen=audioReturn;audioScrub=false;drawBrowser();}
    else changeScreen(Screen::Home);
    return;
  }
  if(screen==Screen::Home) { if(y<26){changeScreen(Screen::Quick);return;}if(y>=216&&x<150&&musicActive){audioReturn=Screen::Music;folder="/music";changeScreen(Screen::Music);changeScreen(Screen::Audio);return;} if(x<6||y<65||y>=211)return;int col=(x-6)/78,row=(y-65)/76;if(col>3||row>1||(x-6)%78>=74||(y-65)%76>=70)return;
    const Screen apps[]={Screen::Videos,Screen::Music,Screen::Files,Screen::Clock,Screen::Calculator,Screen::Settings,Screen::Extensions};int i=row*4+col;if(i<7)changeScreen(apps[i]);return; }
  if(screen==Screen::Quick){
    if(y>=52&&y<94){if(x<157)wifiSetEnabled(!wifiView().enabled);else if(x>=163){settingsTab=SettingsTab::Bluetooth;changeScreen(Screen::Bluetooth);return;}}
    else if(y>=100&&y<138){if(x<157)linkSetEnabled(!linkView().enabled);else if(x>=163){changeScreen(Screen::Settings);return;}}
    else if(y>=165&&y<191){if(x<56)setBrightness(max(25,int(brightness)-25));else if(x>=264)setBrightness(min(255,int(brightness)+25));else if(x>=64&&x<=256)setBrightness(constrain(25+(x-64)*230/192,25,255));}
    else if(y>=211&&y<235){if(x<56)audioSetVolume(max(0,int(audioVolume())-5));else if(x>=264)audioSetVolume(min(100,int(audioVolume())+5));else if(x>=64&&x<=256)audioSetVolume((x-64)*100/192);}
    drawQuick();return;
  }
  if(screen==Screen::Files||screen==Screen::Videos||screen==Screen::Music) {
    if(y<43&&x>=260){bluetoothCloseAudio();musicActive=false;cardChecked=true;mountCard();loadFolder();drawBrowser();return;}
    if(y<43&&x>=180&&x<260){if(screen==Screen::Music&&currentAudio.length()){audioReturn=screen;changeScreen(Screen::Audio);return;}if(screen==Screen::Files){manageFiles=!manageFiles;page=0;drawBrowser();return;}}
    int rows=screen==Screen::Files&&manageFiles?3:4;
    if(y>=204){if(x<80){if(folder!="/"){folder=parentFolder(folder);loadFolder();}}else if(x<150&&page>0)--page;else if(x>=170&&x<235&&(page+1)*rows<entries.size())++page;notice="";drawBrowser();return;}
    if(manageFiles&&screen==Screen::Files&&y>=169&&y<198){if(musicActive){notice="Stop music before file operations";drawBrowser();return;}bluetoothCloseAudio();
      if(x<107){makeFolder=true;fileInput="";keyboardUpper=keyboardSymbols=false;screen=Screen::FileName;drawFileName();return;}
      if(x<210){pasteFile();if(copying)return;}else clipboardPath="";drawBrowser();return;}
    if(y>=67&&y<67+rows*33){size_t index=page*rows+(y-67)/33;if(index>=entries.size())return; Entry e=entries[index];
      if(screen==Screen::Files&&manageFiles){selectedFile=e.path;selectedDir=e.dir;screen=Screen::FileActions;drawFileActions();return;}
      if(e.dir){folder=e.path;loadFolder();drawBrowser();}else if(isVideo(e.name)){playSelected(e.path);}
      else if(isAudio(e.name)){
        if(!bluetoothView().connected){notice="Connect headphones in Settings";drawBrowser();}
        else if(startMusic(e.path)){musicQueue.clear();for(auto &entry:entries)if(!entry.dir&&isAudio(entry.name))musicQueue.push_back(entry.path);audioReturn=screen;changeScreen(Screen::Audio);}
        else{notice="Audio open failed; try converted WAV";drawBrowser();}
      }else{notice="Supported media: MJPEG, MP3, WAV, PCM";drawBrowser();}}return;
  }
  if(screen==Screen::Clock&&y>=158&&y<200) {int offset=x<87?60:x<163?-60:x<238?1:-1;clockBaseMinutes=(timeMinutes()+offset+1440)%1440;wifiUseManualTime();clockBaseMs=millis();clockSet=true;prefs.putInt("clock",clockBaseMinutes);drawClock();return;}
  if(screen==Screen::Calculator&&x>=10&&x<314&&y>=95&&y<235){int r=(y-95)/35,c=(x-10)/76;if(r<4&&c<4){calcKey(keys[r][c][0]);drawCalculator();}return;}
  if(screen==Screen::Settings){
    if(x<96&&y>=50&&y<236){settingsTab=SettingsTab((y-50)/31);drawSettings();return;}
    if(x<107||x>=309)return;
    auto w=wifiView();
    switch(settingsTab){
      case SettingsTab::Display:
        if(y>=76&&y<104){if(x<145)setBrightness(max(25,int(brightness)-25));else if(x>=270)setBrightness(min(255,int(brightness)+25));}
        else if(y>=116&&y<144)cycleVideoSpeed();
        else if(y>=152&&y<182){calibrationFromSettings=true;changeScreen(Screen::Calibrate);return;}
        else if(y>=190&&y<222){sleepChoice=(sleepChoice+1)%5;prefs.putUChar("screenSleep",sleepChoice);}break;
      case SettingsTab::WiFi:
        if(y>=75&&y<103)wifiSetEnabled(!w.enabled);
        else if(y>=169&&y<198){if(w.enabled){if(w.count==0&&w.state!=WifiState::Connected)wifiScan();changeScreen(Screen::WifiNetworks);return;}}
        else if(y>=204&&y<231&&w.remembered)wifiForget();break;
      case SettingsTab::Bluetooth:
        if(y>=109&&y<141){changeScreen(Screen::Bluetooth);return;}else if(y>=153&&y<185)cycleVideoAudioDelay();break;
      case SettingsTab::Storage:
        if(y>=107&&y<140){bluetoothCloseAudio();musicActive=false;sdFastMode=!sdFastMode;cardChecked=true;mountCard();}
        else if(y>=154&&y<187){bluetoothCloseAudio();musicActive=false;cardChecked=true;mountCard();}break;
      case SettingsTab::DateTime:
        if(y>=72&&y<101)wifiSetAutoTime(!w.autoTime);
        else if(y>=125&&y<154)wifiSyncTime();
        else if(y>=179&&y<209){if(x<144)wifiSetOffset(w.utcMinutes-30);else if(x>=272)wifiSetOffset(w.utcMinutes+30);}break;
      case SettingsTab::Extensions:
        if(y>=105&&y<137)linkSetEnabled(!linkView().enabled);
        else if(y>=153&&y<185){linkReturn=Screen::Settings;changeScreen(Screen::Link);return;}break;
    }
    drawSettings();return;
  }
  if(screen==Screen::WifiNetworks){
    auto w=wifiView();
    if(w.state==WifiState::Connected&&y>=183&&y<216){if(x<160)wifiDisconnect();else wifiForget();drawWifiNetworks();return;}
    if(w.state==WifiState::Off||w.state==WifiState::Paused||w.state==WifiState::Connected)return;
    if(x>=236&&y>=49&&y<74){wifiPage=0;wifiScan();drawWifiNetworks();return;}
    if(y>=79&&y<195&&w.state!=WifiState::Scanning&&w.state!=WifiState::Connecting){
      WifiNetwork net;if(wifiNetwork(wifiPage*4+(y-79)/29,net)){
        memcpy(joinSsid,net.ssid,sizeof(joinSsid));memset(joinPass,0,sizeof(joinPass));
        joinSecure=net.secure;joinRemember=false;keyboardUpper=false;keyboardSymbols=false;joinReveal=false;
        changeScreen(Screen::WifiPassword);
      }return;
    }
    if(y>=205&&y<232){
      if(x>=88&&x<232&&w.remembered&&!w.count){wifiRetrySaved();drawWifiNetworks();return;}
      if(x<80&&wifiPage>0)--wifiPage;else if(x>=240&&(wifiPage+1)*4<w.count)++wifiPage;
      drawWifiNetworks();
    }return;
  }
  if(screen==Screen::WifiPassword){
    notice="";
    if(x>=224&&y>=9&&y<35)joinRemember=!joinRemember;
    else if(x>=250&&y>=62&&y<84)joinReveal=!joinReveal;
    else if(y>=88&&y<200&&x>=6&&x<316){
      int r=(y-88)/28,c=(x-6)/31;const char *row=keyboardRows[keyboardMode()][r];size_t n=strlen(joinPass);
      if(c<int(strlen(row))&&n<64){joinPass[n]=row[c];joinPass[n+1]=0;}
    }else if(y>=202&&y<232){
      size_t n=strlen(joinPass);
      if(x<54){keyboardUpper=!keyboardUpper;keyboardSymbols=false;}
      else if(x<104)keyboardSymbols=!keyboardSymbols;
      else if(x<182&&n<64){joinPass[n]=' ';joinPass[n+1]=0;}
      else if(x<238&&x>=183&&n)joinPass[n-1]=0;
      else if(x>=239){
        if(joinSecure&&n<8)notice="At least 8 characters required";
        else if(wifiJoin(joinSsid,joinSecure?joinPass:"",joinRemember)){changeScreen(Screen::WifiNetworks);return;}
        else notice="Unable to start connection";
      }
    }
    drawWifiPassword();return;
  }
  if(screen==Screen::Extensions){
    if(x>=226&&y>=48&&y<73){linkReturn=Screen::Extensions;changeScreen(Screen::Link);}
    else if(x>=12&&x<154&&y>=83&&y<169)changeScreen(Screen::WifiExplorer);
    return;
  }
  if(screen==Screen::WifiExplorer){
    auto v=linkView();auto scan=linkScanView();
    if(!v.enabled&&y>=144&&y<179){linkSetEnabled(true);drawWifiExplorer();}
    else if(!linkCanScan()&&y>=144&&y<179){linkReturn=Screen::WifiExplorer;changeScreen(Screen::Link);}
    else if(linkCanScan()&&x>=226&&y>=48&&y<73){if(linkScanStart())extPage=0;drawWifiExplorer();}
    else if(linkCanScan()&&scan.status==ScanStatus::Ready&&y>=205&&y<232){
      if(x<80&&extPage>0)--extPage;
      else if(x>=240&&(extPage+1)*4<scan.count)++extPage;
      drawWifiExplorer();
    }return;
  }
  if(screen==Screen::Link){if(y>=67&&y<97)linkSetEnabled(!linkView().enabled);else if(y>=197&&y<228)linkTest();else return;drawLink();return;}
  if(screen==Screen::Bluetooth){
    auto v=bluetoothView();
    if(v.connected){
      if(y>=110&&y<143)bluetoothTestTone();
      else if(y>=150&&y<183)bluetoothDisconnect();
      else if(y>=190&&y<223)ESP.restart();
    }else{
      if(y>=68&&y<95){if(x<156){btPage=0;bluetoothScan();}else ESP.restart();}
      else if(y>=99&&y<207)bluetoothConnect(btPage*4+(y-99)/27);
      else if(y>=211){if(x<90&&btPage>0)--btPage;else if(x>230&&(btPage+1)*4<v.count)++btPage;}
    }
    drawBluetooth();return;
  }
  if(screen==Screen::Audio){
    if(y>=128&&y<163&&bluetoothAudioDurationMs()&&bluetoothView().audioPlaying){audioScrub=true;audioResume=!bluetoothView().audioPaused;bluetoothSetPaused(true);audioScrubMs=uint64_t(constrain(x,16,304)-16)*bluetoothAudioDurationMs()/288;drawAudioTimeline();return;}
    if(y>=168&&y<200){if(x<70)stepMusic(-1);else if(x<160){if(bluetoothView().audioPlaying)bluetoothToggleAudio();else startMusic(currentAudio);}else if(x<240){bluetoothCloseAudio();musicActive=false;}else stepMusic(1);drawAudio();return;}
    if(y>=207&&y<235){if(x<94)shuffleMusic=!shuffleMusic;else if(x<177)repeatMusic=!repeatMusic;else if(x<221)audioSetVolume(max(0,int(audioVolume())-5));else if(x>=270)audioSetVolume(min(100,int(audioVolume())+5));drawAudio();return;}
  }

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
  saveTouchMap(m);if(calibrationFromSettings){calibrationFromSettings=false;changeScreen(Screen::Settings);}else changeScreen(Screen::Home);
}
void setup() {
  randomSeed(micros());
  Serial.begin(115200);delay(100);Serial.println("Sunset OS " SUNSET_VERSION " booting");initBoard();initVideoSettings();audioInitVolume();sleepChoice=constrain(prefs.getUChar("screenSleep",3),0,4);clockSet=prefs.isKey("clock");clockBaseMinutes=constrain(prefs.getInt("clock",0),0,1439);clockBaseMs=millis();
#if CYD_40
  Serial.println("Touch: reusing existing LCD SPI bus (no reinitialization)");
  tft.initSharedTouch();
  Serial.println("LCD: GREEN after touch initialization");
  tft.fillScreen(TFT_GREEN);delay(1200);
#endif
  changeScreen(prefs.getBytesLength("touch")==sizeof(touchMap)?Screen::Home:Screen::Calibrate);
  Serial.println("UI: first screen drawn");
  setBacklightLevel(brightness);lastActivity=millis();
  linkInit();wifiInit();
  Serial.println("SD: deferred until Files or Videos opens");
  Serial.printf("CYD OS ready: %u free heap\n",ESP.getFreeHeap());
}
void loop() {
  bluetoothTick();
  if(musicActive&&!bluetoothView().audioPlaying){
    if(bluetoothAudioEnded()){bool more=repeatMusic||(musicQueue.size()>1&&(shuffleMusic||currentAudio!=musicQueue.back()));if(more&&(repeatMusic?startMusic(currentAudio):stepMusic(1))){if(screen==Screen::Audio)drawAudio();}else musicActive=false;}
    else musicActive=false;
  }
  if(copying){tickCopy();if(digitalRead(0)==LOW&&copying){finishCopy(false,"Copy cancelled");bootDown=true;}}
  wifiSetPaused(screen==Screen::Player||screen==Screen::Bluetooth||screen==Screen::Audio||bluetoothView().enabled);
  wifiTick();
  linkSetActivity(screen==Screen::Player?LinkActivity::Video:(screen==Screen::Audio||musicActive)?LinkActivity::Audio:LinkActivity::Idle);
  linkTick();
  const bool physicalDown=digitalRead(36)==LOW,boot=digitalRead(0)==LOW;
  if(screenSleeping){
    if(physicalDown||boot){
      screenSleeping=false;setBacklightLevel(brightness);lastActivity=millis();
      touchDown=physicalDown;bootDown=boot;shadeTracking=false;
      Serial.println("Sunset: display awake");
    }
    delay(15);return;
  }
  if(physicalDown||boot)lastActivity=millis();
  bool activeWork=copying||screen==Screen::FileName||screen==Screen::Player||screen==Screen::Audio||screen==Screen::Calibrate||screen==Screen::WifiPassword;
  if(!activeWork){auto idleWifi=wifiView();auto idleBt=bluetoothView();
    activeWork=idleBt.scanning||idleBt.connecting||idleWifi.state==WifiState::Scanning||idleWifi.state==WifiState::Connecting||
      linkView().testing||linkScanView().status==ScanStatus::Scanning;}
  if(activeWork)lastActivity=millis();
  if(sleepChoice&&!activeWork&&!physicalDown&&!boot&&millis()-lastActivity>=uint32_t(sleepSeconds[sleepChoice])*1000){
    setBacklightLevel(0);screenSleeping=true;shadeTracking=false;Serial.println("Sunset: display asleep");delay(15);return;
  }
  if(screen==Screen::Link&&!linkView().testing&&millis()-lastLinkDraw>=350){
    auto v=linkView();auto &old=lastLinkView;
    if(v.enabled!=old.enabled||v.connected!=old.connected||v.synced!=old.synced||
       v.testing!=old.testing||v.heap/1024!=old.heap/1024||v.rttMs!=old.rttMs||
       v.verifiedBytes!=old.verifiedBytes||v.rate!=old.rate||v.errors!=old.errors)drawLink();
    else lastLinkDraw=millis();
  }
  if((screen==Screen::Extensions||screen==Screen::WifiExplorer)&&millis()-lastExtDraw>=350){
    auto v=linkView();auto scan=linkScanView();
    if(v.enabled!=lastExtEnabled||v.connected!=lastExtConnected||v.synced!=lastExtSynced||linkCanScan()!=lastExtCap||
       (screen==Screen::WifiExplorer&&(scan.status!=lastExtScan.status||scan.count!=lastExtScan.count))){if(screen==Screen::WifiExplorer)drawWifiExplorer();else drawExtensions();}
    else lastExtDraw=millis();
  }
  if(screen==Screen::Settings&&millis()-settingsLastDraw>=350){
    auto w=wifiView();auto l=linkView();auto b=bluetoothView();
    if(w.revision!=settingsWifiRevision||l.synced!=settingsLinkSynced||l.enabled!=settingsLinkEnabled||b.connected!=settingsBtConnected)drawSettings();
    else settingsLastDraw=millis();
  }
  if(screen==Screen::WifiNetworks&&wifiPageRevision!=wifiView().revision)drawWifiNetworks();
  if((screen==Screen::Bluetooth||screen==Screen::Audio)&&millis()-lastBtDraw>=500){
    auto v=bluetoothView();
    bool changed=v.count!=lastBtView.count||v.scanning!=lastBtView.scanning||v.connected!=lastBtView.connected||
      v.audioPlaying!=lastBtView.audioPlaying||v.audioPaused!=lastBtView.audioPaused||strcmp(v.status,lastBtView.status);
    lastBtDraw=millis();
    if(changed){if(screen==Screen::Bluetooth)drawBluetooth();else drawAudio();}
  }
  if(boot&&!bootDown&&!copying){
    if(screen==Screen::Calibrate){calibrationFromSettings=false;changeScreen(Screen::Home);}
    else if(screen==Screen::Home){calibrationFromSettings=false;changeScreen(Screen::Calibrate);}
    else changeScreen(Screen::Home);
  }bootDown=boot;
  RawTouch raw;
  if(physicalDown&&!touchDown&&readRawTouch(raw)){
    touchDown=true;
    if(screen==Screen::Calibrate)calibrationTap(raw);
    else{
      int x,y;mapTouch(raw,x,y);
      if((screen==Screen::Home&&y<26)||(screen==Screen::Quick&&y>=235)){
        shadeTracking=true;shadeStartY=y;shadeLast=millis();
      }else{
        if(screen!=Screen::WifiPassword)Serial.printf("Touch: raw %d, %d -> %d, %d\n",raw.a,raw.b,x,y);
        onTap(x,y);
      }
    }
  }
  if(physicalDown&&shadeTracking&&millis()-shadeLast>=35){
    shadeLast=millis();
    if(readRawTouch(raw)){int x,y;mapTouch(raw,x,y);
      if(screen==Screen::Home&&y-shadeStartY>=25){shadeTracking=false;changeScreen(Screen::Quick);}
      else if(screen==Screen::Quick&&shadeStartY-y>=25){shadeTracking=false;changeScreen(Screen::Home);}
    }
  }
  if(screen==Screen::Audio&&audioScrub&&physicalDown&&millis()-lastScrubRead>=40){lastScrubRead=millis();if(readRawTouch(raw)){int x,y;mapTouch(raw,x,y);audioScrubMs=uint64_t(constrain(x,16,304)-16)*bluetoothAudioDurationMs()/288;drawAudioTimeline();}}
  if(screen==Screen::Audio&&!audioScrub&&millis()-lastAudioDraw>=500)drawAudioTimeline();
  if(screen==Screen::Player&&scrubbing&&physicalDown&&millis()-lastScrubRead>=40){lastScrubRead=millis();if(readRawTouch(raw)){int x,y;mapTouch(raw,x,y);updateScrub(x);}}
  if(!physicalDown){
    if(screen==Screen::Audio&&audioScrub){audioScrub=false;bluetoothSeekAudio(audioScrubMs,audioResume);drawAudio();}
    touchDown=false;
    if(shadeTracking){shadeTracking=false;if(screen==Screen::Home)changeScreen(Screen::Quick);}
    if(screen==Screen::Player&&scrubbing){scrubbing=false;seekVideo(scrubFrame,resumeAfterScrub);lastControlAction=millis();drawPlayerOverlay();}
  }
  if(screen==Screen::Player){
    if(playback==Playback::Playing){tickVideo();if(playback==Playback::Ended||playback==Playback::Error){lastControlAction=millis();drawPlayerOverlay();}}
    if(playerControls&&!scrubbing && playback==Playback::Playing){if(millis()-lastControlAction>=4500)hidePlayerOverlay();else if(millis()-lastTimelineDraw>=300)drawPlayerTimeline(false);}
  }
  if((screen==Screen::Clock||screen==Screen::Home||screen==Screen::Quick)&&millis()-lastClock>500){
    lastClock=millis();static int lastMinute=-1;static bool lastNetTime=false;
    if(screen==Screen::Home){if(homeSignature()!=lastHomeSignature){if((homeSignature()^lastHomeSignature)&(1UL<<23))drawHome();else drawStatusBar();}}
    else if(screen==Screen::Quick){if(controlSignature()!=quickSignature)drawQuick();}
    else{int m=timeMinutes();bool netTime=wifiView().timeValid;if(m!=lastMinute||netTime!=lastNetTime){lastMinute=m;lastNetTime=netTime;drawClock();}}
  }
  delay(screen==Screen::Player&&playback==Playback::Playing?1:3);
}