#include <Arduino.h>
#include <HardwareSerial.h>
#include "link_protocol.hpp"

using namespace SunsetWire;
HardwareSerial wire(2);
Parser parser;
uint32_t total=0,lastReport=0;
void setup(){
  Serial.begin(115200);
  wire.setRxBufferSize(2048);
  wire.begin(BAUD,SERIAL_8N1,16,17);
  Serial.println("Sunset Link v1: UART2 RX16 TX17, 921600 baud");
}
void loop(){
  while(wire.available()){
    if(!parser.push(uint8_t(wire.read())))continue;
    auto &p=parser.packet;
    uint8_t heap[4];put32(heap,ESP.getFreeHeap());
    if(p.type==PING&&p.len==0){
      send(wire,PONG,p.seq,heap,sizeof(heap));
    }else if(p.type==DATA&&p.len==MAX_PAYLOAD){
      bool valid=true;
      for(uint16_t i=0;i<p.len;++i){if(p.payload[i]!=uint8_t(i+p.seq)){valid=false;break;}}
      if(valid){total+=p.len;send(wire,ACK,p.seq,heap,sizeof(heap));}else ++parser.errors;
    }
  }
  if(millis()-lastReport>=5000){
    lastReport=millis();
    Serial.printf("Sunset Link: verified bytes=%u, CRC/data errors=%u, free heap=%u\n",total,parser.errors,ESP.getFreeHeap());
  }
  delay(1);
}
