#include "video_strips.hpp"
#include <lgfx/utility/lgfx_tjpgd.h>
#include <esp_heap_caps.h>
#if CYD_JPEGDEC
#include <JPEGDEC.h>
#include <new>
#endif

namespace {
constexpr uint32_t STRIP=16;
static size_t allocatedPixels=0;
static uint16_t *buffers=nullptr;
static uint8_t *pool=nullptr;
#if CYD_JPEGDEC
static JPEGDEC *fastDecoder=nullptr;
#endif
struct Job {
  const uint8_t *data;
  size_t length, pos;
  int x,y;
  uint32_t width,height,outWidth,outHeight,slotPixels;
  uint16_t xMap[480];
  uint32_t nextX=0,nextY=0,rows=0,slot=0;
  StripTiming timing;
};
uint32_t readJpeg(void *opaque,uint8_t *dst,uint32_t n){
  auto &j=*static_cast<Job*>(opaque);
  size_t count=min(size_t(n),j.length-j.pos);
  if(dst&&count)memcpy(dst,j.data+j.pos,count);
  j.pos+=count;return count;
}
// Destination boundaries use ceil so floor(dst * source / destination)
// selects precisely the source pixel owned by the current MCU.
uint32_t boundary(uint32_t v,uint32_t dest,uint32_t src){return (v*dest+src-1)/src;}
void flushStrip(Job &j,uint32_t h){
  auto *strip=buffers+j.slot*j.slotPixels;
  uint32_t y0=j.outHeight==j.height?j.nextY:boundary(j.nextY,j.outHeight,j.height);
  uint32_t y1=j.outHeight==j.height?j.nextY+h:boundary(j.nextY+h,j.outHeight,j.height);
  uint32_t begin=micros();tft.waitDMA();j.timing.dmaWait+=micros()-begin;
  begin=micros();
  tft.pushImageDMA(j.x,j.y+y0,j.outWidth,y1-y0,reinterpret_cast<const lgfx::swap565_t*>(strip));
  j.timing.submit+=micros()-begin;
  j.nextY+=h;j.nextX=0;j.slot^=1;
}
uint32_t outputJpeg(void *opaque,void *pixels,JRECT *r){
  auto &j=*static_cast<Job*>(opaque);
  if(r->left!=j.nextX||r->top!=j.nextY||r->right<r->left||r->bottom<r->top||r->right>=j.width||r->bottom>=j.height)return 0;
  uint32_t w=r->right-r->left+1,h=r->bottom-r->top+1;
  if(h>STRIP||(j.nextX&&h!=j.rows))return 0;
  j.rows=h;
  auto *src=static_cast<const uint8_t*>(pixels);
  auto *strip=buffers+j.slot*j.slotPixels;
  for(uint32_t row=0;row<h;++row){
    auto *dest=strip+row*j.width+r->left;
    for(uint32_t col=0;col<w;++col){
      // The decoder emits R,G,B; store RGB565 in LCD wire byte order.
      uint16_t rgb=(uint16_t(src[0]&0xf8)<<8)|(uint16_t(src[1]&0xfc)<<3)|(src[2]>>3);
      *dest++=uint16_t((rgb>>8)|(rgb<<8));src+=3;
    }
  }
  j.nextX+=w;
  if(j.nextX==j.width){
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
     j.nextX+uint32_t(w)>j.width||j.nextY+uint32_t(h)>j.height||
     (j.nextX&&uint32_t(h)!=j.rows)||draw->iBpp!=16)return 0;
  j.rows=h;
  auto *strip=buffers+j.slot*j.slotPixels;
  // Native pixels are already in LCD wire order. The old path stays a memcpy.
  if(j.outWidth==j.width&&j.outHeight==j.height){
    for(int row=0;row<h;++row)memcpy(strip+row*j.width+j.nextX,draw->pPixels+row*draw->iWidth,size_t(w)*2);
  }else{
    uint32_t left=boundary(j.nextX,j.outWidth,j.width),right=boundary(j.nextX+w,j.outWidth,j.width);
    uint32_t baseY=boundary(j.nextY,j.outHeight,j.height);
    for(int row=0;row<h;++row){
      uint32_t top=boundary(j.nextY+row,j.outHeight,j.height)-baseY;
      uint32_t bottom=boundary(j.nextY+row+1,j.outHeight,j.height)-baseY;
      auto *dest=strip+top*j.outWidth+left;
      auto *src=draw->pPixels+row*draw->iWidth;
      for(uint32_t dx=left;dx<right;++dx)*dest++=src[j.xMap[dx]-j.nextX];
      for(uint32_t dy=top+1;dy<bottom;++dy)
        memcpy(strip+dy*j.outWidth+left,strip+top*j.outWidth+left,size_t(right-left)*2);
    }
  }
  j.nextX+=w;if(j.nextX==j.width)flushStrip(j,h);
  return 1;
}
#endif
}

void releaseVideoStrips(){
  if(buffers){tft.waitDMA();heap_caps_free(buffers);buffers=nullptr;allocatedPixels=0;}
  if(pool){free(pool);pool=nullptr;}
#if CYD_JPEGDEC
  delete fastDecoder;fastDecoder=nullptr;
#endif
}

bool drawNativeStrips(const uint8_t *jpeg,size_t length,int x,int y,int width,int height,StripTiming &timing){
  timing=StripTiming{};
  if(!jpeg||!length||width<1||width>480||height<1||height>480)return false;
  size_t pixels=size_t(width)*STRIP;
  if(buffers&&allocatedPixels!=pixels)releaseVideoStrips();
  if(!buffers){buffers=static_cast<uint16_t*>(heap_caps_malloc(pixels*2*sizeof(uint16_t),MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL));if(buffers)allocatedPixels=pixels;}
  if(!pool)pool=static_cast<uint8_t*>(malloc(3900));
  if(!buffers||!pool){releaseVideoStrips();return false;}
  Job j{};j.data=jpeg;j.length=length;j.x=x;j.y=y;j.width=width;j.height=height;j.outWidth=width;j.outHeight=height;j.slotPixels=pixels;
  lgfxJdec decoder{};
  if(lgfx_jd_prepare(&decoder,readJpeg,pool,3900,&j)!=JDR_OK||decoder.width!=width||decoder.height!=height)return false;
  tft.startWrite();
  auto result=lgfx_jd_decomp(&decoder,outputJpeg,0);
  uint32_t begin=micros();tft.waitDMA();j.timing.dmaWait+=micros()-begin;
  tft.endWrite();
  j.timing.valid=result==JDR_OK&&j.nextY==height&&j.nextX==0;
  timing=j.timing;return timing.valid;
}

bool drawTurboStrips(const uint8_t *jpeg,size_t length,int x,int y,int width,int height,StripTiming &timing){
  return drawTurboScaled(jpeg,length,x,y,width,height,width,height,timing);
}

bool drawTurboScaled(const uint8_t *jpeg,size_t length,int x,int y,int width,int height,int outWidth,int outHeight,StripTiming &timing){
  timing=StripTiming{};
#if CYD_JPEGDEC
  if(!jpeg||!length||width<1||width>480||height<1||height>480)return false;
  if(outWidth<width||outHeight<height||outWidth>480||outHeight>480||outWidth>width*2||outHeight>height*2)return false;
  size_t pixels=size_t(outWidth)*boundary(STRIP,outHeight,height);
  if(buffers&&allocatedPixels!=pixels)releaseVideoStrips();
  if(!buffers){buffers=static_cast<uint16_t*>(heap_caps_malloc(pixels*2*sizeof(uint16_t),MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL));if(buffers)allocatedPixels=pixels;}
  if(!fastDecoder)fastDecoder=new(std::nothrow) JPEGDEC;
  if(!fastDecoder||!buffers){
    Serial.printf("JPEGDEC: allocation unavailable (decoder %u bytes, strips %u bytes, decoder=%u strips=%u), heap %u, largest %u, DMA largest %u\n",
      (unsigned)sizeof(JPEGDEC),(unsigned)(pixels*2*sizeof(uint16_t)),fastDecoder!=nullptr,buffers!=nullptr,ESP.getFreeHeap(),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL));
    return false;
  }
  if(!fastDecoder->openRAM(const_cast<uint8_t*>(jpeg),int(length),outputTurbo)){Serial.println("JPEGDEC: openRAM failed");return false;}
  if(fastDecoder->getWidth()!=width||fastDecoder->getHeight()!=height){fastDecoder->close();return false;}
  Job j{};j.data=jpeg;j.length=length;j.x=x;j.y=y;j.width=width;j.height=height;
  j.outWidth=outWidth;j.outHeight=outHeight;j.slotPixels=pixels;
  if(outWidth!=width||outHeight!=height)for(int dx=0;dx<outWidth;++dx)j.xMap[dx]=uint32_t(dx)*width/outWidth;
  fastDecoder->setUserPointer(&j);fastDecoder->setPixelType(RGB565_BIG_ENDIAN);
  tft.startWrite();int result=fastDecoder->decode(0,0,0);
  uint32_t begin=micros();tft.waitDMA();j.timing.dmaWait+=micros()-begin;
  tft.endWrite();fastDecoder->close();
  j.timing.valid=result&&j.nextX==0&&j.nextY==height;j.timing.fast=j.timing.valid;timing=j.timing;
  if(!timing.valid)Serial.printf("JPEGDEC: decode failed, result %d, position %u/%u, %u/%u\n",result,(unsigned)j.nextX,(unsigned)j.width,(unsigned)j.nextY,(unsigned)j.height);
  return timing.valid;
#else
  (void)jpeg;(void)length;(void)x;(void)y;(void)width;(void)height;(void)outWidth;(void)outHeight;return false;
#endif
}
