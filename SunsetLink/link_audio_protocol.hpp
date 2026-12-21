#pragma once
#include "link_protocol.hpp"
namespace LinkAudio {
enum : uint8_t { CMD=10, DATA=11, POLL=12, STATUS=13 };
enum : uint8_t { SCAN=1, CONNECT, DISCONNECT, TONE, START, PAUSE, STOP, REBOOT };
constexpr uint8_t CAP=4;
constexpr uint16_t HEAD=16, FRAMES=960, PCM=FRAMES*4, STATUS_HEAD=85, DEVICE=54;
inline uint16_t get16(const uint8_t *p){return uint16_t(p[0])|uint16_t(p[1])<<8;}
inline void put16(uint8_t *p,uint16_t v){p[0]=v;p[1]=v>>8;}
inline int clamp(int v,int a,int b){return v<a?a:v>b?b:v;}
struct Codec {
  int pred=0, index=0;
  int step() const {
    static const uint16_t steps[]={7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
    return steps[index];
  }
  int decode(uint8_t n){
    int s=step(),d=s>>3;
    if(n&4)d+=s;if(n&2)d+=s>>1;if(n&1)d+=s>>2;
    pred=clamp(pred+((n&8)?-d:d),-32768,32767);
    static const int8_t change[]={-1,-1,-1,-1,2,4,6,8};
    index=clamp(index+change[n&7],0,88);return pred;
  }
  uint8_t encode(int sample){
    int d=sample-pred,s=step();uint8_t n=0;
    if(d<0){n=8;d=-d;}
    if(d>=s){n|=4;d-=s;}if(d>=s/2){n|=2;d-=s/2;}if(d>=s/4)n|=1;
    decode(n);return n;
  }
};
// Independent 22.05 kHz stereo IMA blocks, reconstructed to 44.1 kHz PCM.
inline uint16_t encode(uint8_t *out,const uint8_t *pcm,uint16_t frames,uint32_t session,uint32_t offset){
  if(!frames||frames>FRAMES)return 0;
  SunsetWire::put32(out,session);SunsetWire::put32(out+4,offset);put16(out+8,frames);
  Codec l,r;l.pred=int16_t(get16(pcm));r.pred=int16_t(get16(pcm+2));l.index=r.index=32;
  put16(out+10,l.pred);put16(out+12,r.pred);out[14]=l.index;out[15]=r.index;
  for(uint16_t i=0;i<frames;i+=2){
    int a=int16_t(get16(pcm+i*4)),b=int16_t(get16(pcm+i*4+2));
    if(i+1<frames){a=(a+int16_t(get16(pcm+(i+1)*4)))/2;b=(b+int16_t(get16(pcm+(i+1)*4+2)))/2;}
    out[HEAD+i/2]=l.encode(a)|(r.encode(b)<<4);
  }
  return HEAD+(frames+1)/2;
}
inline uint16_t decode(const uint8_t *in,uint16_t len,uint8_t *pcm){
  if(len<HEAD)return 0;
  uint16_t frames=get16(in+8);
  if(!frames||frames>FRAMES||len!=HEAD+(frames+1)/2||in[14]>88||in[15]>88)return 0;
  Codec l,r;l.pred=int16_t(get16(in+10));r.pred=int16_t(get16(in+12));l.index=in[14];r.index=in[15];
  for(uint16_t i=0;i<frames;i+=2){
    uint8_t n=in[HEAD+i/2];int a=l.decode(n&15),b=r.decode(n>>4);
    put16(pcm+i*4,a);put16(pcm+i*4+2,b);
    if(i+1<frames){put16(pcm+(i+1)*4,a);put16(pcm+(i+1)*4+2,b);}
  }
  return frames*4;
}
}
