#include <Arduino.h>
#include <HardwareSerial.h>
#include "link_protocol.hpp"

using namespace SunsetWire;
HardwareSerial wire(2);
Parser parser;
uint32_t total=0,lastReport=0,lastSync=0;
bool synced=false;
uint8_t activity=0;
void setup(){
  Serial.begin(115200);
  wire.setRxBufferSize(2048);
  wire.begin(BAUD,SERIAL_8N1,16,17);
  Serial.println("Sunset Link v2: optional helper, UART2 RX16 TX17");
}
void loop(){
  while(wire.available()){
    if(!parser.push(uint8_t(wire.read())))continue;
    auto &p=parser.packet;
    uint8_t heap[4];put32(heap,ESP.getFreeHeap());
    if(p.type==STATE_SYNC&&p.len==2&&p.payload[0]==PROTOCOL_VERSION&&p.payload[1]<=2){
      if(!synced||activity!=p.payload[1])
        Serial.printf("Sunset Link: synced, CYD activity=%u (0 idle, 1 video, 2 audio)\n",p.payload[1]);
      activity=p.payload[1];lastSync=millis();synced=true;
      uint8_t reply[7]={PROTOCOL_VERSION,activity,CAP_DIAGNOSTICS};
      put32(reply+3,ESP.getFreeHeap());
      send(wire,STATE_SYNC_ACK,p.seq,reply,sizeof(reply));
    }else if(p.type==PING&&p.len==0){
      send(wire,PONG,p.seq,heap,sizeof(heap));
    }else if(p.type==DATA&&p.len==MAX_PAYLOAD){
      bool valid=true;
      for(uint16_t i=0;i<p.len;++i){if(p.payload[i]!=uint8_t(i+p.seq)){valid=false;break;}}
      if(valid){total+=p.len;send(wire,ACK,p.seq,heap,sizeof(heap));}else ++parser.errors;
    }
  }
  if(synced&&millis()-lastSync>4000){
    synced=false;activity=0;
    Serial.println("Sunset Link: CYD unavailable; helper idle");
  }
  if(millis()-lastReport>=5000){
    lastReport=millis();
    Serial.printf("Sunset Link: synced=%u, verified bytes=%u, CRC/data errors=%u, free heap=%u\n",synced,total,parser.errors,ESP.getFreeHeap());
  }
  delay(1);
}
