#include "sunset_link.hpp"
#include "link_protocol.hpp"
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
  }else sent=send(wire,PING,pending);
  lastSend=millis();waiting=sent;
  if(!sent){++parser.errors;if(view.testing){view.testing=false;view.rate=0;}}
}

void setConnection(bool connected,bool synced){
  if(view.connected!=connected||view.synced!=synced)
    Serial.printf("Sunset Link: %s; CYD services remain local\n",synced?"synced":connected?"peer needs firmware update":"offline");
  view.connected=connected;view.synced=synced;
  if(!synced)view.capabilities=0;
}

void start(){
#if CYD_40
  if(view.enabled)return;
  view=LinkView{};
  wire.setRxBufferSize(512);
  wire.begin(BAUD,SERIAL_8N1,32,25);
  parser.reset();parser.errors=0;view.enabled=true;waiting=false;
  needSync=true;probeLegacy=false;lastReply=0;lastSend=millis()-1000;
  Serial.println("Sunset Link: optional peer enabled");
#endif
}
void stop(){
  if(!view.enabled)return;
  wire.end();pinMode(25,INPUT);pinMode(32,INPUT);
  view=LinkView{};waiting=false;parser.reset();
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
  if(enabled)start();else stop();
  prefs.putBool("linkEnabled",view.enabled);
#endif
}
void linkSetActivity(LinkActivity next){
  if(activity!=next){activity=next;needSync=true;}
}
LinkView linkView(){return view;}
void linkTest(){
  if(!view.enabled||!view.synced||view.testing)return;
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
  for(int budget=128;budget>0&&wire.available();--budget){
    if(!parser.push(uint8_t(wire.read())))continue;
    auto &p=parser.packet;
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
  if(waiting&&now-lastSend>1000){
    waiting=false;
    if(view.testing){view.testing=false;view.rate=0;needSync=true;Serial.println("Sunset Link: transfer timed out");}
    if(view.synced)setConnection(false,false);
    parser.reset();
  }
  view.errors=parser.errors;
  if(view.connected&&now-lastReply>3000)setConnection(false,false);
  if(!waiting&&!view.testing&&(now-lastSend>=1000||(needSync&&view.synced))){
    // Legacy v1 firmware can answer PING but cannot synchronize. Never use it
    // for jobs; alternate discovery probes until a compatible peer returns.
    if(view.synced){transmit(STATE_SYNC);}
    else{transmit(probeLegacy?PING:STATE_SYNC);probeLegacy=!probeLegacy;}
  }
}
