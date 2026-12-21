#include "mp3_stream.hpp"
#include <new>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"

namespace {
constexpr size_t MP3_INPUT_BYTES=8192, INDEX_CAP=256;
struct IndexEntry {uint32_t offset, output;};
struct Decoder {
  File *file=nullptr;
  mp3dec_t dec{};
  uint8_t input[MP3_INPUT_BYTES];
  int16_t samples[MINIMP3_MAX_SAMPLES_PER_FRAME];
  // Lowest supported MPEG sample rate is 8 kHz: 576 samples -> 3176 at 44.1kHz.
  uint32_t used=0,offset=0,base=0,outputAt=0,outputEnd=0;
  uint32_t rendered=0,frameNumber=0,stride=64,indexCount=0,total=0;
  int hz=0,channels=0,decoded=0;
  uint32_t resampled=0;
  IndexEntry index[INDEX_CAP];
};
Decoder *d=nullptr;
bool reset(uint32_t offset,uint32_t output){
  if(!d->file->seek(offset))return false;
  d->used=0;d->offset=offset;d->outputAt=d->outputEnd=0;d->rendered=output;mp3dec_init(&d->dec);return true;
}
bool frame(bool scan){
  for(int attempt=0;attempt<16;++attempt){
    if(d->used<MP3_INPUT_BYTES){
      size_t n=d->file->read(d->input+d->used,MP3_INPUT_BYTES-d->used);
      if(n>MP3_INPUT_BYTES-d->used)return false;d->used+=n;
    }
    if(d->used<4)return false;
    mp3dec_frame_info_t info{};
    int count=mp3dec_decode_frame(&d->dec,d->input,d->used,scan?nullptr:d->samples,&info);
    if(info.frame_bytes<=0||uint32_t(info.frame_bytes)>d->used)return false;
    uint32_t frameOffset=d->offset+info.frame_offset;
    // A missing bit reservoir can prevent decoding the initial frame.
    // Emit the expected number of silent samples rather than changing the timeline.
    if(!scan&&count==0&&info.hz>0&&info.layer==3&&info.frame_offset>=0&&uint32_t(info.frame_offset)+3<d->used){
      count=(d->input[info.frame_offset+1]&0x18)==0x18?1152:576;
      memset(d->samples,0,sizeof(d->samples));
    }
    d->offset+=info.frame_bytes;d->used-=info.frame_bytes;memmove(d->input,d->input+info.frame_bytes,d->used);
    if(count<=0||info.layer!=3||info.hz<8000||info.hz>48000||(info.channels!=1&&info.channels!=2))continue;
    d->hz=info.hz;d->channels=info.channels;d->decoded=count;
    d->resampled=(uint32_t(count)*44100+info.hz/2)/info.hz;
    if(scan){
      if(d->frameNumber%d->stride==0){
        if(d->indexCount==INDEX_CAP){
          for(size_t i=0;i<INDEX_CAP/2;++i)d->index[i]=d->index[i*2];
          d->indexCount=INDEX_CAP/2;d->stride*=2;
        }
        if(d->frameNumber%d->stride==0)d->index[d->indexCount++]={frameOffset,d->rendered};
      }
      ++d->frameNumber;
    }
    d->outputAt=0;d->outputEnd=d->resampled*4;return true;
  }
  return false;
}
}
void mp3Close(){delete d;d=nullptr;free(sunset_mp3_scratch);sunset_mp3_scratch=nullptr;}
bool mp3Open(File &source,uint32_t &bytes){
  mp3Close();
  d=new(std::nothrow) Decoder;
  sunset_mp3_scratch=(mp3dec_scratch_t*)malloc(sizeof(mp3dec_scratch_t));
  if(!d||!sunset_mp3_scratch){mp3Close();return false;}
  d->file=&source;
  uint8_t id[10];size_t n=source.read(id,10);
  if(n==10&&!memcmp(id,"ID3",3)){
    d->base=10+(uint32_t(id[6]&127)<<21)+(uint32_t(id[7]&127)<<14)+(uint32_t(id[8]&127)<<7)+(id[9]&127);
    if(id[5]&16)d->base+=10;
  }
  if(d->base>=source.size()||!reset(d->base,0)){mp3Close();return false;}
  while(frame(true)){
    if(UINT32_MAX-d->rendered<d->outputEnd){mp3Close();return false;}
    d->rendered+=d->outputEnd;
    if(d->frameNumber%64==0)delay(1);
  }
  d->total=d->rendered;bytes=d->total;
  if(!bytes||!d->indexCount||!reset(d->index[0].offset,0)){mp3Close();return false;}
  Serial.printf("MP3: %u decoded PCM bytes, %u seek points\n",bytes,d->indexCount);return true;
}
size_t mp3Read(uint8_t *dest,size_t bytes){
  if(!d)return 0;
  size_t written=0;bytes&=~size_t(3);
  while(written<bytes&&d->rendered<d->total){
    if(d->outputAt>=d->outputEnd&&!frame(false))break;
    uint32_t outFrame=d->outputAt/4;
    uint32_t inFrame=min(uint32_t(d->decoded-1),uint32_t(outFrame*d->hz/44100));
    int16_t l=d->samples[inFrame*d->channels],r=d->channels==2?d->samples[inFrame*2+1]:l;
    if(dest){dest[written]=uint8_t(l);dest[written+1]=uint8_t(uint16_t(l)>>8);dest[written+2]=uint8_t(r);dest[written+3]=uint8_t(uint16_t(r)>>8);}
    d->outputAt+=4;d->rendered+=4;written+=4;
  }
  return written;
}
bool mp3Seek(uint32_t bytes){
  if(!d||bytes>=d->total)return false;
  bytes&=~uint32_t(3);uint32_t preroll=bytes>35280?bytes-35280:0;
  size_t slot=0;for(size_t i=1;i<d->indexCount&&d->index[i].output<=preroll;++i)slot=i;
  auto at=d->index[slot];
  if(!reset(at.offset,at.output))return false;
  while(d->rendered<bytes){size_t n=mp3Read(nullptr,min(uint32_t(4096),bytes-d->rendered));if(!n)return false;delay(1);}
  return true;
}
