#include "sunset_link.hpp"
#include "link_protocol.hpp"
#include <HardwareSerial.h>

namespace {
using namespace SunsetWire;
HardwareSerial wire(2);
Parser parser;
LinkView view{};
bool active=false,waiting=false;
uint32_t seq=0,pending=0,lastSend=0,lastReply=0,testStart=0;
constexpr uint32_t TEST_BYTES=32768;
uint8_t testData[MAX_PAYLOAD];
void transmit(){
  pending=++seq;
  if(view.testing){
    for(uint16_t i=0;i<MAX_PAYLOAD;++i)testData[i]=uint8_t(i+pending);
    send(wire,DATA,pending,testData,MAX_PAYLOAD);
  }else send(wire,PING,pending);
  lastSend=millis();waiting=true;
}
}
void linkStart(){
#if CYD_40
  if(active)return;
  wire.setRxBufferSize(2048);
  wire.begin(BAUD,SERIAL_8N1,32,25);
  parser.reset();parser.errors=0;view=LinkView{};active=true;waiting=false;
  lastReply=0;lastSend=millis()-1000;
  Serial.println("Sunset Link: UART2 RX32 TX25 @ 921600");
#endif
}
void linkStop(){
  if(!active)return;
  wire.end();pinMode(25,INPUT);pinMode(32,INPUT);view=LinkView{};active=false;waiting=false;
}
LinkView linkView(){return view;}
void linkTest(){
  if(!active||!view.connected||view.testing)return;
  view.testing=true;view.verifiedBytes=0;view.rate=0;view.errors=0;parser.errors=0;testStart=0;
  waiting=false;
}
void linkTick(){
  if(!active)return;
  uint32_t now=millis();
  if(view.testing&&!waiting){testStart=now;transmit();}
  while(wire.available()){
    if(!parser.push(uint8_t(wire.read())))continue;
    auto &p=parser.packet;
    if(!waiting||p.seq!=pending||p.len!=4)continue;
    if((view.testing&&p.type!=ACK)||(!view.testing&&p.type!=PONG))continue;
    waiting=false;lastReply=millis();view.connected=true;view.heap=get32(p.payload);view.rttMs=lastReply-lastSend;
    if(view.testing){
      view.verifiedBytes+=MAX_PAYLOAD;
      if(view.verifiedBytes>=TEST_BYTES){
        view.testing=false;
        view.rate=uint64_t(view.verifiedBytes)*1000/max(uint32_t(1),lastReply-testStart);
        Serial.printf("Sunset Link: %u verified bytes, %u bytes/s, %u CRC errors\n",view.verifiedBytes,view.rate,parser.errors);
      }else transmit();
    }
  }
  now=millis();
  if(waiting&&now-lastSend>1000){
    waiting=false;if(view.testing){view.testing=false;view.rate=0;Serial.println("Sunset Link: transfer timed out");}
  }
  view.errors=parser.errors;
  if(view.connected&&now-lastReply>3000)view.connected=false;
  if(!waiting&&!view.testing&&now-lastSend>=1000)transmit();
}
