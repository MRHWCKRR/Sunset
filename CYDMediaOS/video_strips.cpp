#include "video_strips.hpp"
#include <lgfx/utility/lgfx_tjpgd.h>
#include <esp_heap_caps.h>
#if CYD_JPEGDEC
#include <JPEGDEC.h>
#include <new>
#endif

namespace {
constexpr uint32_t WIDTH=320, HEIGHT=240, STRIP=16;
constexpr size_t PIXELS=WIDTH*STRIP;
static uint16_t *buffers=nullptr;
static uint8_t *pool=nullptr;
#if CYD_JPEGDEC
static JPEGDEC *fastDecoder=nullptr;
#endif
struct Job {
  const uint8_t *data;
  size_t length, pos;
  int x,y;
  uint32_t nextX=0,nextY=0,rows=0,slot=0;
  StripTiming timing;
};
uint32_t readJpeg(void *opaque,uint8_t *dst,uint32_t n){
  auto &j=*static_cast<Job*>(opaque);
  size_t count=min(size_t(n),j.length-j.pos);
  if(dst&&count)memcpy(dst,j.data+j.pos,count);
  j.pos+=count;return count;
}
void flushStrip(Job &j,uint32_t h){
  auto *strip=buffers+j.slot*PIXELS;
  uint32_t begin=micros();tft.waitDMA();j.timing.dmaWait+=micros()-begin;
  begin=micros();
  tft.pushImageDMA(j.x,j.y+j.nextY,WIDTH,h,reinterpret_cast<const lgfx::swap565_t*>(strip));
  j.timing.submit+=micros()-begin;
  j.nextY+=h;j.nextX=0;j.slot^=1;
}
uint32_t outputJpeg(void *opaque,void *pixels,JRECT *r){
  auto &j=*static_cast<Job*>(opaque);
  if(r->left!=j.nextX||r->top!=j.nextY||r->right<r->left||r->bottom<r->top||r->right>=WIDTH||r->bottom>=HEIGHT)return 0;
  uint32_t w=r->right-r->left+1,h=r->bottom-r->top+1;
  if(h>STRIP||(j.nextX&&h!=j.rows))return 0;
  j.rows=h;
  auto *src=static_cast<const uint8_t*>(pixels);
  auto *strip=buffers+j.slot*PIXELS;
  for(uint32_t row=0;row<h;++row){
    auto *dest=strip+row*WIDTH+r->left;
    for(uint32_t col=0;col<w;++col){
      // The decoder emits R,G,B; store RGB565 in LCD wire byte order.
      uint16_t rgb=(uint16_t(src[0]&0xf8)<<8)|(uint16_t(src[1]&0xfc)<<3)|(src[2]>>3);
      *dest++=uint16_t((rgb>>8)|(rgb<<8));src+=3;
    }
  }
  j.nextX+=w;
  if(j.nextX==WIDTH){
    // Previous strip can transmit while this buffer is filled. Never reuse
    // its memory until the previous transfer completes.
    flushStrip(j,h);
  }
  return 1;
}
#if CYD_JPEGDEC
int outputTurbo(JPEGDRAW *draw){
  if(!draw||!draw->pUser||!draw->pPixels)return 0;
  auto &j=*static_cast<Job*>(draw->pUser);
  int w=draw->iWidthUsed,h=draw->iHeight;
  if(draw->x<0||draw->y<0||w<=0||h<=0||w>draw->iWidth||h>int(STRIP)||
     uint32_t(draw->x)!=j.nextX||uint32_t(draw->y)!=j.nextY||
     j.nextX+uint32_t(w)>WIDTH||j.nextY+uint32_t(h)>HEIGHT||
     (j.nextX&&uint32_t(h)!=j.rows)||draw->iBpp!=16)return 0;
  j.rows=h;
  auto *strip=buffers+j.slot*PIXELS;
  // JPEGDEC writes wire-order RGB565 itself; only copy each output row.
  for(int row=0;row<h;++row)memcpy(strip+row*WIDTH+j.nextX,draw->pPixels+row*draw->iWidth,size_t(w)*2);
  j.nextX+=w;if(j.nextX==WIDTH)flushStrip(j,h);
  return 1;
}
#endif
}

void releaseVideoStrips(){
  if(buffers){tft.waitDMA();heap_caps_free(buffers);buffers=nullptr;}
  if(pool){free(pool);pool=nullptr;}
#if CYD_JPEGDEC
  delete fastDecoder;fastDecoder=nullptr;
#endif
}

bool drawNativeStrips(const uint8_t *jpeg,size_t length,int x,int y,StripTiming &timing){
  timing=StripTiming{};
  if(!jpeg||!length)return false;
  if(!buffers)buffers=static_cast<uint16_t*>(heap_caps_malloc(PIXELS*2*sizeof(uint16_t),MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL));
  if(!pool)pool=static_cast<uint8_t*>(malloc(3900));
  if(!buffers||!pool){releaseVideoStrips();return false;}
  Job j{};j.data=jpeg;j.length=length;j.x=x;j.y=y;
  lgfxJdec decoder{};
  if(lgfx_jd_prepare(&decoder,readJpeg,pool,3900,&j)!=JDR_OK||decoder.width!=WIDTH||decoder.height!=HEIGHT)return false;
  tft.startWrite();
  auto result=lgfx_jd_decomp(&decoder,outputJpeg,0);
  uint32_t begin=micros();tft.waitDMA();j.timing.dmaWait+=micros()-begin;
  tft.endWrite();
  j.timing.valid=result==JDR_OK&&j.nextY==HEIGHT&&j.nextX==0;
  timing=j.timing;return timing.valid;
}

bool drawTurboStrips(const uint8_t *jpeg,size_t length,int x,int y,StripTiming &timing){
  timing=StripTiming{};
#if CYD_JPEGDEC
  if(!jpeg||!length)return false;
  if(!buffers)buffers=static_cast<uint16_t*>(heap_caps_malloc(PIXELS*2*sizeof(uint16_t),MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL));
  if(!fastDecoder)fastDecoder=new(std::nothrow) JPEGDEC;
  if(!fastDecoder||!buffers)return false;
  if(!fastDecoder->openRAM(const_cast<uint8_t*>(jpeg),int(length),outputTurbo))return false;
  if(fastDecoder->getWidth()!=WIDTH||fastDecoder->getHeight()!=HEIGHT){fastDecoder->close();return false;}
  Job j{};j.data=jpeg;j.length=length;j.x=x;j.y=y;
  fastDecoder->setUserPointer(&j);fastDecoder->setPixelType(RGB565_BIG_ENDIAN);
  tft.startWrite();int result=fastDecoder->decode(0,0,0);
  uint32_t begin=micros();tft.waitDMA();j.timing.dmaWait+=micros()-begin;
  tft.endWrite();fastDecoder->close();
  j.timing.valid=result&&j.nextX==0&&j.nextY==HEIGHT;j.timing.fast=j.timing.valid;timing=j.timing;return timing.valid;
#else
  (void)jpeg;(void)length;(void)x;(void)y;return false;
#endif
}
