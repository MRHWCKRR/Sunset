#include <Arduino.h>
#include <HardwareSerial.h>
#include <WiFi.h>
#include "link_protocol.hpp"
#include "link_audio_protocol.hpp"
#include "peer_audio.hpp"

using namespace SunsetWire;
HardwareSerial wire(2);
Parser parser;
uint32_t total=0,lastReport=0,lastSync=0;
bool synced=false;
uint8_t activity=0;
uint8_t scanRows[WIFI_LIMIT][WIFI_RECORD];
uint8_t scanCount=0,scanState=SCAN_ERROR;
uint32_t scanStarted=0;
bool radioActive=false;
void stopRadio(){
  if(!radioActive)return;
  WiFi.scanDelete();WiFi.mode(WIFI_OFF);radioActive=false;
}
void updateScan(){
  if(scanState!=SCAN_BUSY)return;
  int n=WiFi.scanComplete();
  if(n==WIFI_SCAN_RUNNING&&millis()-scanStarted<16000)return;
  if(n<0){scanState=SCAN_ERROR;stopRadio();return;}
  scanCount=uint8_t(n>WIFI_LIMIT?WIFI_LIMIT:n);
  memset(scanRows,0,sizeof(scanRows));
  for(uint8_t i=0;i<scanCount;++i){
    String name=WiFi.SSID(i);size_t len=name.length();if(len>32)len=32;
    memcpy(scanRows[i],name.c_str(),len);
    scanRows[i][32]=uint8_t(int8_t(WiFi.RSSI(i)));
    scanRows[i][33]=uint8_t(WiFi.channel(i));
    scanRows[i][34]=WiFi.encryptionType(i)!=WIFI_AUTH_OPEN;
  }
  scanState=SCAN_READY;stopRadio();
  Serial.printf("Sunset Link: Wi-Fi scan complete, %u results\n",scanCount);
}
void startScan(){
  if(scanState==SCAN_BUSY)return;
  if(bluetoothView().enabled){scanState=SCAN_ERROR;return;}
  scanCount=0;scanState=SCAN_ERROR;
  WiFi.persistent(false);WiFi.setAutoReconnect(false);
  if(!WiFi.mode(WIFI_STA))return;
  radioActive=true;WiFi.disconnect(false,false);
  // Passive, asynchronous discovery; no association or packet injection.
  int n=WiFi.scanNetworks(true,false,true,200);
  if(n==WIFI_SCAN_RUNNING||n>=0){scanStarted=millis();scanState=SCAN_BUSY;updateScan();}
  else stopRadio();
}
void replyScan(uint32_t seq,uint8_t offset){
  uint8_t reply[4+WIFI_BATCH*WIFI_RECORD]={scanState,0,0,0};
  if(scanState==SCAN_READY){
    if(offset>scanCount){reply[0]=SCAN_ERROR;}
    else{
      uint8_t remaining=scanCount-offset,count=remaining>WIFI_BATCH?WIFI_BATCH:remaining;
      reply[1]=scanCount;reply[2]=offset;reply[3]=count;
      if(count)memcpy(reply+4,scanRows[offset],count*WIFI_RECORD);
    }
  }
  send(wire,WIFI_RESULT,seq,reply,4+reply[3]*WIFI_RECORD);
}
void setup(){
  Serial.begin(115200);
  wire.setRxBufferSize(8192);
  wire.setTxBufferSize(2048);
  wire.begin(BAUD,SERIAL_8N1,16,17);
  Serial.println("Sunset Link v2: Wi-Fi + audio expansion, UART2 RX16 TX17");
}
void loop(){
  updateScan();bluetoothTick();
  while(wire.available()){
    if(!parser.push(uint8_t(wire.read())))continue;
    auto &p=parser.packet;
    uint8_t heap[4];put32(heap,ESP.getFreeHeap());
    if(p.type==STATE_SYNC&&p.len==2&&p.payload[0]==PROTOCOL_VERSION&&p.payload[1]<=2){
      if(!synced||activity!=p.payload[1])
        Serial.printf("Sunset Link: synced, CYD activity=%u (0 idle, 1 video, 2 audio)\n",p.payload[1]);
      activity=p.payload[1];lastSync=millis();synced=true;
      uint8_t reply[7]={PROTOCOL_VERSION,activity,uint8_t(CAP_DIAGNOSTICS|CAP_WIFI_SCAN|LinkAudio::CAP)};
      put32(reply+3,ESP.getFreeHeap());
      send(wire,STATE_SYNC_ACK,p.seq,reply,sizeof(reply));
    }else if(synced&&(p.type==LinkAudio::CMD||p.type==LinkAudio::DATA||p.type==LinkAudio::POLL)){
      lastSync=millis();if(p.type==LinkAudio::CMD&&p.len&&p.payload[0]==LinkAudio::SCAN){stopRadio();scanState=SCAN_ERROR;}peerAudioPacket(wire,p);
    }else if(synced&&p.type==WIFI_START&&p.len==0){
      lastSync=millis();startScan();replyScan(p.seq,0);
    }else if(synced&&p.type==WIFI_POLL&&p.len==1){
      lastSync=millis();replyScan(p.seq,p.payload[0]);
    }else if(p.type==PING&&p.len==0){
      send(wire,PONG,p.seq,heap,sizeof(heap));
    }else if(p.type==DATA&&p.len==MAX_PAYLOAD){
      bool valid=true;
      for(uint16_t i=0;i<p.len;++i){if(p.payload[i]!=uint8_t(i+p.seq)){valid=false;break;}}
      if(valid){total+=p.len;send(wire,ACK,p.seq,heap,sizeof(heap));}else ++parser.errors;
    }
  }
  if(synced&&millis()-lastSync>4000){
    synced=false;activity=0;scanState=SCAN_ERROR;scanCount=0;stopRadio();peerAudioLost();
    Serial.println("Sunset Link: CYD unavailable; helper idle");
  }
  if(millis()-lastReport>=5000){
    lastReport=millis();
    Serial.printf("Sunset Link: synced=%u, verified bytes=%u, CRC/data errors=%u, free heap=%u\n",synced,total,parser.errors,ESP.getFreeHeap());
  }
  delay(1);
}
