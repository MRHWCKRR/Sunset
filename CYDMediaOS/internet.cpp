#include "internet.hpp"
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>
#include <atomic>

namespace {
constexpr uint8_t MAX_NETWORKS=16;
WifiNetwork networks[MAX_NETWORKS]{};
WifiView view{};
bool radio=false,paused=false,rememberPending=false,joinPending=false,hasSession=false,startedSntp=false;
char sessionSsid[33]{},sessionPass[65]{};
uint32_t actionAt=0,lastPoll=0,syncAt=0,retryAt=0;
uint8_t retryCount=0;bool retryPending=false;
std::atomic<uint32_t> syncedEvent{0},staReason{0},staAssociated{0};
bool eventRegistered=false;
int lastStatus=-1;
uint32_t lastReportedReason=0;
void onWifiEvent(WiFiEvent_t event,WiFiEventInfo_t info){
  if(event==ARDUINO_EVENT_WIFI_STA_CONNECTED){staAssociated.store(1);staReason.store(0);}
  else if(event==ARDUINO_EVENT_WIFI_STA_DISCONNECTED){staAssociated.store(0);staReason.store(info.wifi_sta_disconnected.reason);}
}
const char *connectionFailure(uint32_t reason,bool associated,int status){
  if(associated)return "Connected to AP; no IP address";
  if(reason==15||reason==202||reason==204)return "Auth / password failed";
  if(reason==201)return "Network not found; rescan";
  if(reason==203)return "Router rejected association";
  if(reason==210||reason==211)return "Wi-Fi security incompatible";
  if(reason==200||reason==212)return "Signal too weak or lost";
  if(status==WL_CONNECT_FAILED)return "Wi-Fi authentication failed";
  if(status==WL_NO_SSID_AVAIL)return "Network not found; rescan";
  return "Connection timed out";
}
void changed(){++view.revision;}
void message(const char *s){snprintf(view.message,sizeof(view.message),"%s",s);changed();}
void state(WifiState s,const char *text){view.state=s;message(text);}
void copyText(char *out,size_t cap,const char *s){snprintf(out,cap,"%s",s?s:"");}
void onTime(struct timeval *){syncedEvent.store(1);}
void stopSync(){
  if(startedSntp){esp_sntp_stop();startedSntp=false;}
  view.syncing=false;
}
void stopRadio(){
  retryPending=false;
  stopSync();
  if(radio){WiFi.scanDelete();WiFi.disconnect(false,false);WiFi.mode(WIFI_OFF);radio=false;}
  view.ip[0]=0;view.count=0;
}
bool startRadio(){
  if(radio)return true;
  if(paused||!view.enabled)return false;
  if(!eventRegistered){WiFi.onEvent(onWifiEvent);eventRegistered=true;}
  WiFi.persistent(false);
  if(!WiFi.mode(WIFI_STA)){WiFi.mode(WIFI_OFF);state(WifiState::Failed,"Wi-Fi start failed");return false;}
  radio=true;WiFi.setAutoReconnect(false);return true;
}
void connectSession(){
  retryPending=false;
  if(!hasSession||!startRadio())return;
  WiFi.scanDelete();view.count=0;view.ip[0]=0;
  copyText(view.ssid,sizeof(view.ssid),sessionSsid);
  // Choose the strongest matching AP across channels. Open networks require
  // an explicit lower security threshold; protected networks retain WPA2+.
  WiFi.setMinSecurity(sessionPass[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  staReason.store(0);staAssociated.store(0);lastStatus=-1;lastReportedReason=0;
  view.disconnectReason=0;view.staStatus=0;view.associated=false;
  int beginStatus=int(WiFi.begin(sessionSsid,sessionPass[0]?sessionPass:nullptr));
  Serial.printf("WiFi: begin status=%d, heap=%u\n",beginStatus,ESP.getFreeHeap());
  actionAt=millis();state(WifiState::Connecting,"Connecting...");
}
void resumeRadio(){
  retryCount=0;retryPending=false;
  if(!view.enabled||paused)return;
  if(hasSession)connectSession();
  else state(WifiState::Idle,"Tap Scan to find Wi-Fi");
}
void scheduleRetry(){
  if(!hasSession||retryCount>=3)return;
  ++retryCount;retryPending=true;
  retryAt=millis()+uint32_t(3000UL<<(retryCount-1));
  state(WifiState::Failed,"Reconnecting shortly...");
  Serial.printf("WiFi: reconnect attempt %u scheduled\n",retryCount);
}
void finishScan(int n){
  view.count=0;
  if(n>=0){
    for(int i=0;i<n&&view.count<MAX_NETWORKS&&i<256;++i){
      String name=WiFi.SSID(i);if(!name.length())continue;
      bool duplicate=false;for(uint8_t j=0;j<view.count;++j)if(name==networks[j].ssid){duplicate=true;break;}
      if(duplicate)continue;
      auto &net=networks[view.count++];
      copyText(net.ssid,sizeof(net.ssid),name.c_str());
      net.rssi=int8_t(WiFi.RSSI(i));net.secure=WiFi.encryptionType(i)!=WIFI_AUTH_OPEN;
    }
    state(WifiState::Idle,view.count?"Select a network":"No networks found");
  }else state(WifiState::Failed,"Scan failed; retry");
  WiFi.scanDelete();
}
}
void wifiInit(){
  view.enabled=prefs.getBool("wifiEnabled",false);
  view.remembered=prefs.isKey("wifiSSID");
  view.autoTime=prefs.getBool("autoTime",true);
  view.utcMinutes=constrain(prefs.getShort("utcMinutes",600),-720,840);
  sntp_set_time_sync_notification_cb(onTime);
  if(view.remembered){
    String name=prefs.getString("wifiSSID",""),pass=prefs.getString("wifiPass","");
    copyText(sessionSsid,sizeof(sessionSsid),name.c_str());copyText(sessionPass,sizeof(sessionPass),pass.c_str());
    hasSession=sessionSsid[0]!=0;
  }
  if(view.enabled)resumeRadio();else state(WifiState::Off,"Wi-Fi off");
}
WifiView wifiView(){return view;}
void wifiSetEnabled(bool enabled){
  if(view.enabled==enabled)return;
  view.enabled=enabled;prefs.putBool("wifiEnabled",enabled);
  if(!enabled){stopRadio();state(WifiState::Off,"Wi-Fi off");}
  else if(paused)state(WifiState::Paused,"Paused for media / Bluetooth");
  else resumeRadio();
}
void wifiSetPaused(bool pause){
  if(paused==pause)return;paused=pause;
  if(!view.enabled)return;
  if(paused){stopRadio();state(WifiState::Paused,"Paused for media / Bluetooth");}
  else resumeRadio();
}
void wifiScan(){
  if(!view.enabled||paused||view.state==WifiState::Scanning||view.state==WifiState::Connecting||view.state==WifiState::Connected)return;
  if(!startRadio())return;
  retryPending=false;WiFi.scanDelete();view.count=0;view.disconnectReason=0;view.staStatus=0;view.associated=false;
  int n=WiFi.scanNetworks(true,false,false,200);
  if(n==WIFI_SCAN_RUNNING){actionAt=millis();state(WifiState::Scanning,"Scanning...");}
  else finishScan(n);
}
bool wifiNetwork(uint8_t index,WifiNetwork &out){if(index>=view.count)return false;out=networks[index];return true;}
bool wifiJoin(const char *ssid,const char *password,bool remember){
  if(!view.enabled||paused||!ssid||!ssid[0]||strlen(ssid)>32||!password||strlen(password)>64)return false;
  if(!startRadio())return false;
  copyText(sessionSsid,sizeof(sessionSsid),ssid);copyText(sessionPass,sizeof(sessionPass),password);
  hasSession=true;rememberPending=remember;joinPending=true;retryCount=0;connectSession();return true;
}
void wifiDisconnect(){
  stopRadio();hasSession=false;rememberPending=false;joinPending=false;retryCount=0;
  memset(sessionSsid,0,sizeof(sessionSsid));memset(sessionPass,0,sizeof(sessionPass));view.ssid[0]=0;
  state(!view.enabled?WifiState::Off:paused?WifiState::Paused:WifiState::Idle,"Disconnected");
}
bool wifiRetrySaved(){
  if(!view.enabled||paused||!view.remembered||view.state==WifiState::Connecting||view.state==WifiState::Scanning||view.state==WifiState::Connected)return false;
  String name=prefs.getString("wifiSSID",""),pass=prefs.getString("wifiPass","");
  if(!name.length())return false;
  copyText(sessionSsid,sizeof(sessionSsid),name.c_str());copyText(sessionPass,sizeof(sessionPass),pass.c_str());
  hasSession=true;joinPending=false;rememberPending=false;retryCount=0;connectSession();return true;
}
void wifiForget(){
  stopRadio();prefs.remove("wifiSSID");prefs.remove("wifiPass");
  view.remembered=false;rememberPending=false;joinPending=false;hasSession=false;memset(sessionSsid,0,sizeof(sessionSsid));memset(sessionPass,0,sizeof(sessionPass));view.ssid[0]=0;
  state(!view.enabled?WifiState::Off:paused?WifiState::Paused:WifiState::Idle,"Network forgotten");
}
void wifiSetAutoTime(bool enabled){
  view.autoTime=enabled;prefs.putBool("autoTime",enabled);
  if(enabled)wifiSyncTime();else stopSync();changed();
}
void wifiUseManualTime(){wifiSetAutoTime(false);view.timeValid=false;syncedEvent.store(0);changed();}
void wifiSetOffset(int minutes){view.utcMinutes=constrain(minutes,-720,840);prefs.putShort("utcMinutes",view.utcMinutes);changed();}
void wifiSyncTime(){
  if(view.state!=WifiState::Connected)return;
  syncedEvent.store(0);view.syncFailed=false;view.syncing=true;syncAt=millis();
  configTime(0,0,"pool.ntp.org","time.google.com");startedSntp=true;changed();
}
bool wifiLocalTime(int &minutes){
  if(!view.timeValid)return false;
  time_t now=time(nullptr);if(now<1700000000)return false;
  int64_t secs=int64_t(now)+int64_t(view.utcMinutes)*60;
  minutes=int((secs%86400)/60);return true;
}
void wifiTick(){
  const uint32_t now=millis();
  if(syncedEvent.exchange(0)){
    view.timeValid=true;view.syncing=false;view.syncFailed=false;changed();
    Serial.println("Sunset: internet time synchronized");
    if(!view.autoTime)stopSync();
  }
  if(view.syncing&&now-syncAt>20000){view.syncing=false;view.syncFailed=true;changed();if(!view.autoTime)stopSync();}
  if(retryPending&&view.enabled&&!paused&&int32_t(now-retryAt)>=0){connectSession();return;}
  if(!radio||now-lastPoll<150)return;lastPoll=now;
  if(view.state==WifiState::Scanning){
    int n=WiFi.scanComplete();
    if(n!=WIFI_SCAN_RUNNING)finishScan(n);
    else if(now-actionAt>18000){stopRadio();state(WifiState::Failed,"Scan timed out");}
  }else if(view.state==WifiState::Connecting){
    int currentStatus=int(WiFi.status());uint32_t reason=staReason.load();bool associated=staAssociated.load()!=0;
    if(currentStatus!=lastStatus||reason!=lastReportedReason||associated!=view.associated){
      Serial.printf("WiFi: status=%d reason=%u associated=%u heap=%u\n",currentStatus,reason,associated,ESP.getFreeHeap());
      lastStatus=currentStatus;lastReportedReason=reason;
      view.disconnectReason=uint16_t(reason);view.staStatus=uint8_t(currentStatus);view.associated=associated;
      changed();
    }
    if(currentStatus==WL_CONNECTED){
      copyText(view.ip,sizeof(view.ip),WiFi.localIP().toString().c_str());state(WifiState::Connected,"Connected");
      if(joinPending&&rememberPending){
        prefs.putString("wifiSSID",sessionSsid);prefs.putString("wifiPass",sessionPass);view.remembered=true;changed();
      }
      else if(joinPending){prefs.remove("wifiSSID");prefs.remove("wifiPass");view.remembered=false;changed();}
      joinPending=false;rememberPending=false;retryCount=0;retryPending=false;
      if(view.autoTime)wifiSyncTime();
    }else if(now-actionAt>35000||
             (now-actionAt>4000&&(reason==15||reason==202||reason==204||reason==210||reason==211))){
      Serial.printf("WiFi: join failed, status=%d reason=%u associated=%u\n",currentStatus,reason,associated);
      const char *failure=connectionFailure(reason,associated,currentStatus);
      WiFi.disconnect(false,false);bool retryable=!joinPending&&hasSession&&reason!=15&&reason!=202&&reason!=204&&reason!=210&&reason!=211&&retryCount<3;
      rememberPending=false;joinPending=false;
      if(retryable)scheduleRetry();else{hasSession=false;memset(sessionPass,0,sizeof(sessionPass));state(WifiState::Failed,failure);}
    }
  }else if(view.state==WifiState::Connected&&WiFi.status()!=WL_CONNECTED){
    stopSync();view.ip[0]=0;
    if(hasSession){retryCount=0;scheduleRetry();}else state(WifiState::Idle,"Disconnected");
  }
}
