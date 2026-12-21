#include "../CYDMediaOS/link_audio_protocol.hpp"
#include <cassert>
#include <initializer_list>
int main(){
  using namespace LinkAudio;
  uint8_t pcm[PCM]={},out[PCM]={},packet[SunsetWire::MAX_PAYLOAD]={};
  for(uint16_t i=0;i<FRAMES;i++){put16(pcm+4*i,1000);put16(pcm+4*i+2,-1000);}
  for(uint16_t n: {uint16_t(1),uint16_t(2),uint16_t(959),uint16_t(960)}){
    auto len=encode(packet,pcm,n,7,12);
    assert(len==HEAD+(n+1)/2&&len<=SunsetWire::MAX_PAYLOAD);
    assert(SunsetWire::get32(packet)==7&&SunsetWire::get32(packet+4)==12);
    assert(decode(packet,len,out)==n*4);
    assert(int16_t(get16(out))>0&&int16_t(get16(out+2))<0);
    assert(!decode(packet,len-1,out));
    packet[14]=89;assert(!decode(packet,len,out));
  }
  assert(!encode(packet,pcm,0,7,12));
  assert(!encode(packet,pcm,FRAMES+1,7,12));
}

