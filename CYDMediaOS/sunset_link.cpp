#include "sunset_link.hpp"
#include "link_protocol.hpp"
#include "link_audio_protocol.hpp"
#include "remote_audio.hpp"
#include <HardwareSerial.h>

namespace {
using namespace SunsetWire;
HardwareSerial wire(2);
Parser parser;
LinkView view{};
LinkActivity activity=LinkActivity::Idle, acknowledgedActivity=LinkActivity::Idle;
bool waiting=false,needSync=true,probeLegacy=false;
uint8_t pendingType=0,pendingActivity=0;
uint32_t seq=0,pending=0,lastSend=0,lastReply=0,testStart=0;
constexpr uint32_t TEST_BYTES=32768;
uint8_t testData[MAX_PAYLOAD];
LinkScanView scan{}; LinkNetwork networks[WIFI_LIMIT];
bool scanStartPending=false; uint32_t scanStarted=0;

void transmit(uint8_t type){
  pending=++seq;pendingType=type;
  bool sent=false;
  if(type==DATA){
    for(uint16_t i=0;i<MAX_PAYLOAD;++i)testData[i]=uint8_t(i+pending);
    sent=send(wire,DATA,pending,testData,MAX_PAYLOAD);
  }else if(type==STATE_SYNC){
    pendingActivity=uint8_t(activity);
    uint8_t payload[]={PROTOCOL_VERSION,pendingActivity};
    sent=send(wire,STATE_SYNC,pending,payload,sizeof(payload));
  }else if(type==WIFI_START){sent=send(wire,type,pending);}
  else if(type==WIFI_POLL){uint8_t offset=scan.count;sent=send(wire,type,pending,&offset,1);}
  else sent=send(wire,PING,pending);
  lastSend=millis();waiting=sent;
  if(!sent){++parser.errors;if(view.testing){view.testing=false;view.rate=0;}if(type==WIFI_START||type==WIFI_POLL)scan.status=ScanStatus::Failed;}
}

void setConnection(bool connected,bool synced){
  if(view.connected!=connected||view.synced!=synced)
    Serial.printf("Sunset Link: %s; CYD services remain local\n",synced?"synced":connected?"peer needs firmware update":"offline");
  view.connected=connected;view.synced=synced;
  if(!synced){view.capabilities=0;if(scan.status==ScanStatus::Scanning)scan={ScanStatus::Failed,0,0};else if(scan.status==ScanStatus::Ready)scan={ScanStatus::Idle,0,0};}
}

void start(){
#if CYD_40
  if(view.enabled)return;
  view=LinkView{};
  wire.setRxBufferSize(2048);
  wire.setTxBufferSize(8192);
  wire.begin(BAUD,SERIAL_8N1,32,25);
  parser.reset();parser.errors=0;view.enabled=true;waiting=false;
  needSync=true;probeLegacy=false;lastReply=0;lastSend=millis()-1000;
  Serial.println("Sunset Link: optional peer enabled");
#endif
}
void stop(){
  if(!view.enabled)return;
  wire.end();pinMode(25,INPUT);pinMode(32,INPUT);
  view=LinkView{};waiting=false;parser.reset();scan=LinkScanView{};scanStartPending=false;
  Serial.println("Sunset Link: disabled, standalone");
}
}

void linkInit(){
#if CYD_40
  if(prefs.getBool("linkEnabled",false))start();
#endif
}
void linkSetEnabled(bool enabled){
#if CYD_40
  if(enabled==view.enabled)return;
  if(enabled)start();else {if(linkCanAudio())remoteCommand(LinkAudio::DISCONNECT);stop();}
  prefs.putBool("linkEnabled",view.enabled);
#endif
}
void linkSetActivity(LinkActivity next){
  if(activity!=next){activity=next;needSync=true;}
}
LinkView linkView(){return view;}
bool linkCanAudio(){return view.synced&&(view.capabilities&LinkAudio::CAP);}
bool linkAudioWritable(uint16_t len){return linkCanAudio()&&wire.availableForWrite()>=len+15;}
bool linkAudioSend(uint8_t type,const uint8_t *data,uint16_t len){return linkCanAudio()&&send(wire,type,++seq,data,len);}
bool linkCanScan(){return view.synced&&(view.capabilities&CAP_WIFI_SCAN);}
LinkScanView linkScanView(){return scan;}
bool linkNetwork(uint8_t i,LinkNetwork &out){if(i>=scan.count)return false;out=networks[i];return true;}
bool linkScanStart(){
  if(remoteActive()||!linkCanScan()||view.testing||scan.status==ScanStatus::Scanning)return false;
  scan={ScanStatus::Scanning,0,0};scanStartPending=true;scanStarted=millis();return true;
}
void linkScanCancel(){
  if(scan.status==ScanStatus::Scanning)scan={ScanStatus::Idle,0,0};
  scanStartPending=false;
  if(waiting&&(pendingType==WIFI_START||pendingType==WIFI_POLL)){waiting=false;needSync=true;}
}
void linkTest(){
  if(remoteActive()||!view.enabled||!view.synced||view.testing||scan.status==ScanStatus::Scanning)return;
  view.testing=true;view.verifiedBytes=0;view.rate=0;view.errors=0;
  parser.errors=0;testStart=0;waiting=false;
}
void linkCancelTest(){
  if(!view.testing)return;
  view.testing=false;view.rate=0;waiting=false;needSync=true;
}
void linkTick(){
  if(!view.enabled)return;
  uint32_t now=millis();
  if(view.testing&&!waiting){testStart=now;transmit(DATA);}
  // Bound receive processing so the optional peer cannot monopolize the UI.
  for(int budget=1024;budget>0&&wire.available();--budget){
    if(!parser.push(uint8_t(wire.read())))continue;
    auto &p=parser.packet;
    if(p.type==LinkAudio::STATUS&&linkCanAudio()){remotePacket(p);continue;}
    if(!waiting||p.seq!=pending)continue;
    if(pendingType==STATE_SYNC&&p.type==STATE_SYNC_ACK&&p.len==7&&
       p.payload[0]==PROTOCOL_VERSION&&p.payload[1]==pendingActivity){
      waiting=false;lastReply=millis();view.heap=get32(p.payload+3);
      view.rttMs=lastReply-lastSend;view.capabilities=p.payload[2];
      acknowledgedActivity=LinkActivity(pendingActivity);
      needSync=acknowledgedActivity!=activity;
      setConnection(true,true);
    }else if(pendingType==PING&&p.type==PONG&&p.len==4){
      waiting=false;lastReply=millis();view.heap=get32(p.payload);
      view.rttMs=lastReply-lastSend;setConnection(true,false);
    }else if((pendingType==WIFI_START||pendingType==WIFI_POLL)&&p.type==WIFI_RESULT&&p.len>=4&&scan.status==ScanStatus::Scanning){
      const uint8_t status=p.payload[0],total=p.payload[1],offset=p.payload[2],count=p.payload[3];
      waiting=false;lastReply=millis();
      if(status==SCAN_ERROR){scan.status=ScanStatus::Failed;}
      else if(status==SCAN_BUSY&&p.len==4&&count==0){}
      else if(status==SCAN_READY&&total<=WIFI_LIMIT&&offset==scan.count&&(!offset||total==scan.total)&&count<=WIFI_BATCH&&
              offset+count<=total&&(count||offset==total)&&p.len==4+count*WIFI_RECORD){
        scan.total=total;
        for(uint8_t i=0;i<count;++i){
          const uint8_t *r=p.payload+4+i*WIFI_RECORD;auto &net=networks[scan.count++];
          memcpy(net.ssid,r,32);net.ssid[32]=0;for(char &c:net.ssid){if(c&&uint8_t(c)<32)c=32;}net.rssi=int8_t(r[32]);net.channel=r[33];net.secured=r[34]!=0;
        }
        if(scan.count==scan.total)scan.status=ScanStatus::Ready;
      }else scan.status=ScanStatus::Failed;
      if(scan.status!=ScanStatus::Scanning)needSync=true;
    }else if(pendingType==DATA&&view.testing&&p.type==ACK&&p.len==4){
      waiting=false;lastReply=millis();view.heap=get32(p.payload);
      view.verifiedBytes+=MAX_PAYLOAD;
      if(view.verifiedBytes>=TEST_BYTES){
        view.testing=false;needSync=true;
        uint32_t elapsed=lastReply-testStart;
        view.rate=uint64_t(view.verifiedBytes)*1000/(elapsed?elapsed:1);
        Serial.printf("Sunset Link: %u verified bytes, %u bytes/s\n",view.verifiedBytes,view.rate);
      }else transmit(DATA);
    }
  }
  now=millis();
  if(waiting&&now-lastSend>(pendingType==WIFI_START?3000UL:1000UL)){
    waiting=false;
    if(view.testing){view.testing=false;view.rate=0;needSync=true;Serial.println("Sunset Link: transfer timed out");}
    if(view.synced)setConnection(false,false);
    parser.reset();
  }
  view.errors=parser.errors;
  if(view.connected&&now-lastReply>3000)setConnection(false,false);
  if(scan.status==ScanStatus::Scanning&&now-scanStarted>20000){
    linkScanCancel();scan.status=ScanStatus::Failed;
  }
  if(!waiting&&scan.status==ScanStatus::Scanning){
    if(scanStartPending){scanStartPending=false;transmit(WIFI_START);}
    else if(now-lastSend>=300)transmit(WIFI_POLL);
    return;
  }
  if(!waiting&&!view.testing&&(now-lastSend>=1000||(needSync&&view.synced))){
    // Legacy v1 firmware can answer PING but cannot synchronize. Never use it
    // for jobs; alternate discovery probes until a compatible peer returns.
    if(view.synced){transmit(STATE_SYNC);}
    else{transmit(probeLegacy?PING:STATE_SYNC);probeLegacy=!probeLegacy;}
  }
}
