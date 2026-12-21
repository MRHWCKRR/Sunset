#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// 921600 baud, 8N1. Separate from USB Serial (UART0).
namespace SunsetWire {
constexpr uint32_t BAUD=921600;
constexpr uint16_t MAX_PAYLOAD=512;
enum : uint8_t { PING=1, PONG=2, DATA=3, ACK=4, STATE_SYNC=5, STATE_SYNC_ACK=6, WIFI_START=7, WIFI_POLL=8, WIFI_RESULT=9 };
constexpr uint8_t PROTOCOL_VERSION=2;
constexpr uint8_t CAP_DIAGNOSTICS=1, CAP_WIFI_SCAN=2;
constexpr uint8_t WIFI_LIMIT=24, WIFI_BATCH=4, WIFI_RECORD=35;
enum : uint8_t { SCAN_BUSY=0, SCAN_READY=1, SCAN_ERROR=2 };
static inline uint32_t get32(const uint8_t *p){
  return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;
}
static inline void put32(uint8_t *p,uint32_t n){
  for(int i=0;i<4;++i)p[i]=uint8_t(n>>(i*8));
}
static inline uint32_t crc32(const uint8_t *p,size_t len,uint32_t c=0xffffffff){
  while(len--){c^=*p++;for(int i=0;i<8;++i)c=(c>>1)^((c&1)?0xedb88320UL:0);}
  return c;
}
constexpr uint8_t MAGIC[4]={'S','N','L','1'};
struct Packet { uint8_t type=0; uint32_t seq=0; uint16_t len=0; uint8_t payload[MAX_PAYLOAD]; };
class Parser {
  uint8_t sync=0;
  uint16_t pos=0,need=7;
  uint8_t body[7+MAX_PAYLOAD+4];
public:
  Packet packet;
  uint32_t errors=0;
  void reset(){sync=0;pos=0;need=7;}
  bool push(uint8_t b){
    if(sync<4){if(b==MAGIC[sync])++sync;else sync=b==MAGIC[0]?1:0;return false;}
    body[pos++]=b;
    if(pos==7){
      uint16_t len=uint16_t(body[1])|(uint16_t(body[2])<<8);
      if(len>MAX_PAYLOAD){++errors;reset();return false;}
      need=7+len+4;
    }
    if(pos<need||pos==7)return false;
    uint32_t expected=get32(body+need-4);
    if((crc32(body,need-4)^0xffffffff)!=expected){++errors;reset();return false;}
    packet.type=body[0];packet.len=need-11;packet.seq=get32(body+3);
    if(packet.len)memcpy(packet.payload,body+7,packet.len);
    reset();return true;
  }
};
template<class Port>
bool send(Port &port,uint8_t type,uint32_t seq,const uint8_t *data=nullptr,uint16_t len=0){
  if(len>MAX_PAYLOAD||(!data&&len))return false;
  uint8_t header[11],tail[4];
  memcpy(header,MAGIC,4);header[4]=type;header[5]=uint8_t(len);header[6]=uint8_t(len>>8);put32(header+7,seq);
  uint32_t c=crc32(header+4,7);if(len)c=crc32(data,len,c);put32(tail,c^0xffffffff);
  return port.write(header,sizeof(header))==sizeof(header)&&(!len||port.write(data,len)==len)&&port.write(tail,4)==4;
}
}
