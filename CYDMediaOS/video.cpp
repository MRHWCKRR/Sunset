#include "audio.hpp"
#include "video.hpp"
#include "playback_clock.hpp"
#include "video_strips.hpp"
#include "sunset_link.hpp"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

Playback playback = Playback::Idle;
const char *videoError = "";
uint32_t frameCount = 0, totalFrames = 0;
uint8_t videoFps = 15;
static File file, seekIndex;
static constexpr size_t FRAME_MAX = 65536;
static constexpr size_t WINDOW_SIZE = 16384;
static constexpr uint32_t INDEX_HEADER = 16, LEGACY_CAP = 2048;
static uint32_t legacyOffsets[LEGACY_CAP], legacyCount = 0, legacyStride = 16;
static uint8_t *frame = nullptr;
static size_t frameCapacity=0;
static bool memoryLimited=false,frameMemoryFailed=false,compactBuffers=false;
// Keep the 64 KiB format limit, but allocate only the JPEG bytes we need.
static bool ensureFrameCapacity(size_t needed){
  if(needed<=frameCapacity)return true;
  if(needed>FRAME_MAX)return false;
  size_t capacity=min(FRAME_MAX,(needed+1023)&~size_t(1023));
  auto *next=static_cast<uint8_t*>(realloc(frame,capacity));
  if(!next){frameMemoryFailed=true;Serial.printf("Video: JPEG buffer %u bytes unavailable, heap %u, largest %u\n",(unsigned)capacity,ESP.getFreeHeap(),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));return false;}
  frame=next;frameCapacity=capacity;return true;
}
static uint8_t *readWindow=nullptr;
static uint32_t windowStart=0,windowLen=0,videoBytes=0,indexBytes=0;
static uint8_t input[2048];
static size_t pos = 0, used = 0, lastLen = 0;
static PlaybackClock mediaClock;
static bool videoAudio=false;
static String audioSidecar;
static uint32_t audioLastFrame=0,audioStartFrame=0;
static uint16_t audioDelayMs=0;
uint16_t videoAudioDelay(){return audioDelayMs;}
void cycleVideoAudioDelay(){audioDelayMs=(audioDelayMs+50)%450;prefs.putUShort("avDelay",audioDelayMs);}
bool videoHasAudio(){return videoAudio;}
static uint32_t currentFrameClock(uint32_t now){
  if(videoAudio){
    auto v=bluetoothView();
    if(v.connected&&(v.audioPlaying||bluetoothAudioEnded())){
      uint32_t ms=bluetoothAudioPositionMs();
      audioLastFrame=max(audioStartFrame,uint32_t(uint64_t(ms>audioDelayMs?ms-audioDelayMs:0)*videoFps/1000));
      if(!bluetoothAudioEnded())return audioLastFrame;
    }
    videoAudio=false;bluetoothCloseAudio();mediaClock.start(audioLastFrame,videoFps,now,playback==Playback::Playing);
  }
  return mediaClock.frame(now);
}
static uint32_t droppedFrames=0, renderedFrames=0, lastTimingLog=0;
static uint32_t indexCacheStart=0, indexCacheCount=0;
static uint8_t indexCache[512];
static bool overlay = false;
static bool indexedVideo=false;
static int sourceWidth=320,sourceHeight=240;
// Keep the known-good boot clock. Faster SPI settings are session-only.
static constexpr uint32_t safeClock = CYD_40 ? 20000000 : 40000000;
static const uint32_t videoClocks[] = {20000000, 26000000, 40000000, 80000000};
static const char *speedLabels[] = {"20 MHz", "26 MHz", "40 MHz", "80 MHz"};
static constexpr uint8_t defaultVideoSpeed=3, experimentalVideoSpeed=3;
static uint8_t videoMode=CYD_JPEGDEC?8:5, videoSpeed=defaultVideoSpeed;
static uint16_t measuredFps=0;
static uint32_t sampleStart=0, sampleFrames=0;
struct ReadTiming { uint32_t index=0,seek=0,io=0,bytes=0,forwardBytes=0; };
static uint64_t readUs=0, waitUs=0, drawUs=0, jpegBytes=0,indexUs=0,seekUs=0,ioUs=0,sdBytes=0,forwardBytes=0;
static uint64_t stripWaitUs=0,stripSubmitUs=0,stripCpuUs=0;
static uint32_t stripSamples=0,fastSamples=0,forwardSamples=0;
static StripTiming latestStripTiming;
static uint32_t prefetchedSamples=0, estimatedDrawUs=50000;
static bool stripFailed=false,turboFailed=false,boostFailed=false;
static uint8_t *prefetchBuffer=nullptr;
static SemaphoreHandle_t readRequest=nullptr, readReady=nullptr;
static bool readPending=false, prefetchDisabled=false;
static uint32_t prefetchTarget=0, prefetchReadUs=0;
static int prefetchResult=0;
static ReadTiming prefetchTiming;
static void drainPrefetch();
static bool boostMode(){return videoMode==8;}
static bool parallelMode(){return videoMode==5||videoMode==7||boostMode();}
struct VideoRect { int x,y,w,h; float scale; };
static VideoRect videoRect(){
  float fit=min(float(tft.width())/sourceWidth,float(tft.height())/sourceHeight);
  float scale=(videoMode==0||boostMode())?fit:min(fit,videoMode==3?0.5f:videoMode==2?0.75f:1.0f);
  int w=min(int(tft.width()),max(1,int(sourceWidth*scale+0.5f)));
  int h=min(int(tft.height()),max(1,int(sourceHeight*scale+0.5f)));
  return {(tft.width()-w)/2,(tft.height()-h)/2,w,h,scale};
}
static void resetSample(bool clear){sampleStart=millis();sampleFrames=0;readUs=waitUs=drawUs=jpegBytes=indexUs=seekUs=ioUs=sdBytes=forwardBytes=stripWaitUs=stripSubmitUs=stripCpuUs=0;prefetchedSamples=stripSamples=fastSamples=forwardSamples=0;if(clear)measuredFps=0;}
static void sampleFrame(uint32_t readTime,uint32_t waitTime,uint32_t drawTime,bool prefetched,const ReadTiming &timing){
  // Overlay clipping renders fewer pixels; report only unobscured playback.
  if(overlay)return;
  ++sampleFrames;readUs+=readTime;waitUs+=waitTime;drawUs+=drawTime;jpegBytes+=lastLen;if(prefetched)++prefetchedSamples;
  indexUs+=timing.index;seekUs+=timing.seek;ioUs+=timing.io;sdBytes+=timing.bytes;forwardBytes+=timing.forwardBytes;if(timing.forwardBytes)++forwardSamples;
  if(latestStripTiming.valid){
    ++stripSamples;if(latestStripTiming.fast)++fastSamples;stripWaitUs+=latestStripTiming.dmaWait;stripSubmitUs+=latestStripTiming.submit;
    uint32_t spent=latestStripTiming.dmaWait+latestStripTiming.submit;
    stripCpuUs+=drawTime>spent?drawTime-spent:0;
  }
  uint32_t elapsed=millis()-sampleStart;
  if(elapsed>=2000){
    measuredFps=uint16_t(uint64_t(sampleFrames)*10000/elapsed);
    Serial.printf("PERF: %s %s %u.%u FPS | read %u us (index %u seek %u IO %u) | wait %u us | decode+LCD %u us | JPEG %u bytes | prefetch %u/%u | SD %u MHz | %s\n",videoModeLabel(),videoSpeedLabel(),measuredFps/10,measuredFps%10,(unsigned)(readUs/sampleFrames),(unsigned)(indexUs/sampleFrames),(unsigned)(seekUs/sampleFrames),(unsigned)(ioUs/sampleFrames),(unsigned)(waitUs/sampleFrames),(unsigned)(drawUs/sampleFrames),(unsigned)(jpegBytes/sampleFrames),(unsigned)prefetchedSamples,(unsigned)sampleFrames,sdClockHz/1000000,indexedVideo?"indexed":"legacy");
    if(indexedVideo)Serial.printf("SDIO: %s | file read %u bytes/frame | JPEG %u bytes/frame | forward discard %u bytes/frame (%u/%u)\n",boostMode()?"forward/direct":"window",(unsigned)(sdBytes/sampleFrames),(unsigned)(jpegBytes/sampleFrames),(unsigned)(forwardBytes/sampleFrames),(unsigned)forwardSamples,(unsigned)sampleFrames);
    if(stripSamples)Serial.printf("STRIP: %u MHz | CPU+other %u us | DMA wait %u us | submit %u us | %u/%u frames | JPEGDEC %u/%u\n",videoClocks[videoSpeed]/1000000,(unsigned)(stripCpuUs/stripSamples),(unsigned)(stripWaitUs/stripSamples),(unsigned)(stripSubmitUs/stripSamples),(unsigned)stripSamples,(unsigned)sampleFrames,(unsigned)fastSamples,(unsigned)stripSamples);
    resetSample(false);
  }
}
const char *videoModeLabel(){return videoMode==0?"Normal":videoMode==7||videoMode==4?"Middle":"Best";}
const char *videoSpeedLabel(){return speedLabels[videoSpeed];}
static void applyVideoClock(){
  uint32_t hz=videoClocks[videoSpeed];
  // UI and clipped overlay rendering stay at <=40 MHz even if full-frame
  // playback uses 80 MHz. Publish the selected video clock, not UI speed.
  if(overlay&&hz>40000000)hz=40000000;
  tft.waitDMA();tft.setDisplayClock(hz);
}
uint16_t videoRenderedFpsTenths(){return measuredFps;}
static void clearVideoMargins(){
  VideoRect r=videoRect();tft.clearClipRect();
  if(r.y>0)tft.fillRect(0,0,tft.width(),r.y,TFT_BLACK);
  if(r.y+r.h<tft.height())tft.fillRect(0,r.y+r.h,tft.width(),tft.height()-r.y-r.h,TFT_BLACK);
  if(r.x>0)tft.fillRect(0,r.y,r.x,r.h,TFT_BLACK);
  if(r.x+r.w<tft.width())tft.fillRect(r.x+r.w,r.y,tft.width()-r.x-r.w,r.h,TFT_BLACK);
}
void cycleVideoMode(){
  drainPrefetch();
  // Keep the existing renderer paths, only simplify the user-facing choices.
  if(videoMode==0)videoMode=CYD_JPEGDEC?7:4;
  else if(videoMode==7||videoMode==4)videoMode=CYD_JPEGDEC?8:5;
  else videoMode=0;
  estimatedDrawUs=50000;
  resetSample(true);clearVideoMargins();redrawVideo();
}
void initVideoSettings(){audioDelayMs=min(uint16_t(400),prefs.getUShort("avDelay",0));videoSpeed=min(uint8_t(3),prefs.getUChar("lcdSpeed",defaultVideoSpeed));}
void cycleVideoSpeed(){
  drainPrefetch();estimatedDrawUs=50000;
  videoSpeed=(videoSpeed+1)%(sizeof(videoClocks)/sizeof(videoClocks[0]));
  prefs.putUChar("lcdSpeed",videoSpeed);
  if(file)applyVideoClock();
  Serial.printf("Video: LCD clock requested %s%s\n",videoSpeedLabel(),videoSpeed==experimentalVideoSpeed?" (experimental; BOOT/RESET to recover)":"");
  resetSample(true);redrawVideo();
}

static int getByte() {
  if (pos == used) { int n = file.read(input, sizeof(input)); if (n <= 0) return -1; used = n; pos = 0; }
  return input[pos++];
}
static uint32_t offset() { return uint32_t(file.position() - used + pos); }
static bool jump(uint32_t at) { pos = used = 0; return file.seek(at); }
static uint32_t le32(const uint8_t *b) { return uint32_t(b[0]) | uint32_t(b[1])<<8 | uint32_t(b[2])<<16 | uint32_t(b[3])<<24; }
static bool indexOffset(uint32_t at, uint32_t &out) {
  if(!seekIndex || uint64_t(INDEX_HEADER)+uint64_t(at)*4+4>indexBytes)return false;
  if(at<indexCacheStart || at-indexCacheStart>=indexCacheCount){
    indexCacheStart=at/128*128;indexCacheCount=0;
    uint32_t position=INDEX_HEADER+indexCacheStart*4;
    size_t bytes=min(size_t(sizeof(indexCache)),size_t(indexBytes-position));
    if(!seekIndex.seek(position)||seekIndex.read(indexCache,bytes)!=bytes)return false;
    indexCacheCount=bytes/4;
  }
  out=le32(indexCache+(at-indexCacheStart)*4);return out<videoBytes;
}
static bool openIndex(const String &path) {
  seekIndex=SD.open(path);
  indexBytes=seekIndex?uint32_t(seekIndex.size()):0;
  uint8_t h[INDEX_HEADER];
  if (!seekIndex || seekIndex.isDirectory() || seekIndex.read(h,sizeof(h))!=sizeof(h) ||
      memcmp(h,"CYI1",4)!=0 || le32(h+4)!=videoBytes || le32(h+8)!=videoFps) {
    if(seekIndex)seekIndex.close(); return false;
  }
  uint32_t count=le32(h+12), first=0,last=0;
  if (!count || uint64_t(INDEX_HEADER)+uint64_t(count)*4 != indexBytes ||
      !indexOffset(0,first) || first!=0 || !indexOffset(count-1,last) ||
      (count>1 && last==0) || videoBytes-last>FRAME_MAX) {
    seekIndex.close(); return false;
  }
  totalFrames=count; return true;
}
// The converter already validates JPEG boundaries when creating CYI1.
// For indexed videos, read the exact frame in one bulk operation instead
// of reparsing every byte; reject corrupt offsets and missing SOI/EOI.
// Avoid costly FAT seeks for nearby forward skips. Read a rolling window of
// compressed bytes sequentially; copy only the selected JPEG into its buffer.
// Long or backward seeks still jump directly to the indexed byte offset.
static bool readIndexedBytes(uint32_t at,uint8_t *dest,size_t len,ReadTiming &timing){
  if(boostMode()||!readWindow){
    // A short skipped-frame gap is often cheaper to read sequentially
    // than to make FAT traverse its cluster chain again. The destination
    // is exclusively owned by this read, so reuse it as discard scratch.
    // Only Best mode at a fast SD clock uses this bounded experiment.
    constexpr uint32_t MAX_FORWARD=24576;
    uint32_t here=uint32_t(file.position());
    if(boostMode()&&sdClockHz>=8000000&&here<at&&at-here<=MAX_FORWARD){
      size_t gap=at-here;
      // When both fit, a single bulk read avoids an extra SD transaction.
      if(compactBuffers&&gap+len<=frameCapacity){
        uint32_t begin=micros();size_t got=file.read(dest,gap+len);timing.io+=micros()-begin;
        if(got<=gap+len){timing.bytes+=got;timing.forwardBytes+=min(gap,got);}
        if(got==gap+len){memmove(dest,dest+gap,len);return true;}
        // Short read: fall through to a normal seek/read of the exact JPEG.
      }else{
        while(gap){
          size_t chunk=min(gap,len);
          uint32_t begin=micros();size_t got=file.read(dest,chunk);timing.io+=micros()-begin;
          if(got>chunk)break;
          timing.bytes+=got;timing.forwardBytes+=got;
          if(got!=chunk)break;
          gap-=got;
        }
      }
    }
    uint32_t begin=micros();if(file.position()!=at&&!jump(at))return false;timing.seek+=micros()-begin;
    begin=micros();size_t got=file.read(dest,len);timing.io+=micros()-begin;if(got<=len)timing.bytes+=got;
    if(got==len)return true;
    // A short direct read gets one retry through the original cache.
    if(!readWindow)return false;
    windowLen=0;
  }
  while(len){
    uint32_t end=windowStart+windowLen;
    if(at<windowStart||at>=end){
      uint32_t start=at;
      if(windowLen&&at>=end&&at-end<WINDOW_SIZE)start=end;
      uint32_t begin=micros();if(file.position()!=start&&!jump(start))return false;timing.seek+=micros()-begin;
      windowStart=start;windowLen=0;
      size_t count=min(WINDOW_SIZE,size_t(videoBytes-start));
      begin=micros();size_t got=file.read(readWindow,count);timing.io+=micros()-begin;timing.bytes+=got;
      if(got!=count||!got)return false;
      windowLen=got;
      if(at>=windowStart+windowLen)continue;
    }
    size_t take=min(len,size_t(windowStart+windowLen-at));
    memcpy(dest,readWindow+(at-windowStart),take);at+=take;dest+=take;len-=take;
  }
  return true;
}
static int readIndexedFrame(uint32_t target,uint8_t *dest,ReadTiming &timing){
  timing=ReadTiming{};
  if(target>=totalFrames)return 0;
  uint32_t t=micros(),begin=0,end=videoBytes;
  if(!indexOffset(target,begin)||(target+1<totalFrames&&!indexOffset(target+1,end)))return -1;
  timing.index=micros()-t;
  if(end<=begin||end-begin<4||end-begin>FRAME_MAX)return -1;
  size_t len=end-begin;
  if(compactBuffers&&len>frameCapacity)return -1;
  if(dest==frame){if(!ensureFrameCapacity(len))return -1;dest=frame;}
  if(!readIndexedBytes(begin,dest,len,timing)||dest[0]!=0xff||dest[1]!=0xd8||dest[len-2]!=0xff||dest[len-1]!=0xd9)return -1;
  return int(len);
}
// The worker exclusively owns the SD file and index during a request. The
// player can read or close them only after taking the completion semaphore.
// LCD operations never run on the worker. The two buffers exchange roles
// only after completion, preventing the decoder from seeing partially read data.
static void prefetchTask(void *){
  for(;;){
    xSemaphoreTake(readRequest,portMAX_DELAY);
    uint32_t begin=micros();
    prefetchResult=readIndexedFrame(prefetchTarget,prefetchBuffer,prefetchTiming);
    prefetchReadUs=micros()-begin;
    xSemaphoreGive(readReady);
  }
}
static void drainPrefetch(){
  if(readPending){xSemaphoreTake(readReady,portMAX_DELAY);readPending=false;}
}
static bool preparePrefetch(){
#if !CYD_VIDEO_PREFETCH || defined(CONFIG_FREERTOS_UNICORE) && CONFIG_FREERTOS_UNICORE
  return false;
#else
  if(memoryLimited||prefetchDisabled||!indexedVideo||!parallelMode()||overlay)return false;
  // Reserve the actual maximum indexed JPEG length
  // for each buffer instead of two 64 KiB allocations. Let the first fast
  // render allocate its decoder and DMA strips before the worker competes.
  if(compactBuffers&&!prefetchBuffer){
    if(!latestStripTiming.valid)return false;
    if(ESP.getFreeHeap()<frameCapacity+12288){prefetchDisabled=true;Serial.println("Video: compact prefetch skipped (heap reserve)");return false;}
  }
  if(!prefetchBuffer){
    size_t capacity=compactBuffers?frameCapacity:FRAME_MAX;
    prefetchBuffer=static_cast<uint8_t*>(malloc(capacity));
    if(prefetchBuffer&&compactBuffers)Serial.printf("Video: compact prefetch %u bytes, heap %u\n",(unsigned)capacity,ESP.getFreeHeap());
  }
  if(!prefetchBuffer){prefetchDisabled=true;Serial.println("Video: prefetch unavailable (memory)");return false;}
  if(!readRequest){
    readRequest=xSemaphoreCreateBinary();readReady=xSemaphoreCreateBinary();
    if(!readRequest||!readReady||xTaskCreatePinnedToCore(prefetchTask,"VideoSD",4096,nullptr,1,nullptr,xPortGetCoreID()==0?1:0)!=pdPASS){
      if(readRequest)vSemaphoreDelete(readRequest);
      if(readReady)vSemaphoreDelete(readReady);
      readRequest=readReady=nullptr;free(prefetchBuffer);prefetchBuffer=nullptr;
      prefetchDisabled=true;Serial.println("Video: prefetch unavailable (worker)");return false;
    }
  }
  return true;
#endif
}
static void startPrefetch(uint32_t target){
  if(readPending||target>=totalFrames||!preparePrefetch())return;
  prefetchTarget=target;readPending=true;xSemaphoreGive(readRequest);
}
void closeVideo() {
  if(videoAudio)bluetoothCloseAudio();videoAudio=false;audioSidecar="";
  drainPrefetch();free(prefetchBuffer);prefetchBuffer=nullptr;prefetchDisabled=false;indexedVideo=false;estimatedDrawUs=50000;
  free(readWindow);readWindow=nullptr;windowStart=windowLen=videoBytes=indexBytes=0;
  releaseVideoStrips();stripFailed=turboFailed=boostFailed=false;latestStripTiming=StripTiming{};
  if(file)file.close(); if(seekIndex)seekIndex.close();
  free(frame); frame=nullptr;frameCapacity=0;memoryLimited=frameMemoryFailed=compactBuffers=false; pos=used=lastLen=0; frameCount=totalFrames=legacyCount=0;
  indexCacheCount=0;droppedFrames=renderedFrames=0;mediaClock.start(0,15,millis(),false);
  playback=Playback::Idle; overlay=false; tft.clearClipRect();
  // User-selected playback clock persists; menus still use the safe bus clock.
  tft.setDisplayClock(safeClock);setVideoPortrait(false);sourceWidth=320;sourceHeight=240;resetSample(true);
}
static void fail(const char *message) {
  closeVideo(); playback=Playback::Error; videoError=message;
}
// Read exactly one JPEG, respecting segment lengths and stuffed entropy bytes.
// 0 = clean EOF, -1 = malformed/truncated frame, positive = bytes in frame.
static int readFrame() {
  int first=getByte(); if(first<0)return 0;
  int second=getByte(); if(first!=0xff||second!=0xd8)return -1;
  if(!ensureFrameCapacity(2))return -1;
  frame[0]=0xff; frame[1]=0xd8;
  size_t len=2; bool entropy=false;
  auto take=[&]()->int { if(len>=FRAME_MAX||!ensureFrameCapacity(len+1))return -1; int c=getByte();if(c>=0)frame[len++]=c;return c; };
  while(len<FRAME_MAX) {
    int c=take();if(c<0)break;
    if(entropy){if(c!=0xff)continue;}else if(c!=0xff)break;
    do{c=take();}while(c==0xff);
    if(c<0)break;
    if(entropy&&(c==0||(c>=0xd0&&c<=0xd7)))continue;
    if(entropy&&c==0xd9)return int(len);
    if(c==0||c==0xd8||c==0xd9||(c>=0xd0&&c<=0xd7))break;
    int hi=take(),lo=take();if(hi<0||lo<0)break;
    int segment=(hi<<8)|lo;if(segment<2||len+segment-2>FRAME_MAX)break;
    bool complete=true;for(int i=2;i<segment;++i){if(take()<0){complete=false;break;}}
    if(!complete)break;entropy=c==0xda;
  }
  return -1;
}
// Old two-file videos still work: scan once on open, using an adaptive
// sparse index capped at 8 KiB, and never write or modify the user's card.
static bool buildLegacy(IndexProgress progress) {
  legacyCount=0; legacyStride=16; uint32_t count=0, lastUpdate=0;
  for(;;){
    uint32_t at=offset();
    if(progress && (count==0 || millis()-lastUpdate>=200)) {
      lastUpdate=millis(); if(!progress(at,file.size())){legacyCount=0;return false;}
    }
    int len=readFrame();
    if(len==0)break;
    if(len<0){legacyCount=0;return false;}
    if(count%legacyStride==0) {
      if(legacyCount==LEGACY_CAP){
        for(uint32_t i=0;i<LEGACY_CAP/2;++i)legacyOffsets[i]=legacyOffsets[i*2];
        legacyCount=LEGACY_CAP/2;legacyStride*=2;
      }
      if(count%legacyStride==0)legacyOffsets[legacyCount++]=at;
    }
    ++count;
    if(count%16==0)delay(1);
  }
  totalFrames=count;return count!=0;
}
// Dimensions from the first baseline JPEG. The converter keeps them constant.
static bool jpegDimensions(const uint8_t *data,size_t len,int &w,int &h){
  if(len<4||data[0]!=0xff||data[1]!=0xd8)return false;
  size_t p=2;
  while(p<len){
    if(data[p++]!=0xff)return false;
    while(p<len&&data[p]==0xff)++p;
    if(p>=len)return false;
    uint8_t marker=data[p++];
    if(marker==0xda||marker==0xd9||p+2>len)return false;
    size_t n=(size_t(data[p])<<8)|data[p+1];
    if(n<2||n>len-p)return false;
    if(marker==0xc0||marker==0xc1||marker==0xc2){
      if(n<8)return false;
      h=(int(data[p+3])<<8)|data[p+4];
      w=(int(data[p+5])<<8)|data[p+6];
      return w>0&&h>0&&w<=480&&h<=480;
    }
    p+=n;
  }
  return false;
}
bool openVideo(const String &path,IndexProgress progress) {
  closeVideo();bluetoothCloseAudio();videoError="";
  if(!sdReady){fail("SD card unavailable");return false;}
  String stem=path.substring(0,path.lastIndexOf('.'));
  File rate=SD.open(stem+".fps");videoFps=15;
  if(rate){char buf[8]={};size_t n=rate.readBytes(buf,sizeof(buf)-1);rate.close();buf[n]=0;if(atoi(buf)==24)videoFps=24;}
  file=SD.open(path);
  if(!file||file.isDirectory()||!file.size()||file.size()>UINT32_MAX){fail("Cannot open video");return false;}
  videoBytes=uint32_t(file.size());
  memoryLimited=audioLocalBluetoothEnabled();
  indexedVideo=openIndex(stem+".idx");
  compactBuffers=indexedVideo||linkView().enabled;
  if(!memoryLimited&&!compactBuffers&&!ensureFrameCapacity(FRAME_MAX)){memoryLimited=true;frameMemoryFailed=false;}
  prefetchDisabled=memoryLimited;
  if(indexedVideo&&(memoryLimited||compactBuffers)){
    // Measure the largest indexed frame up front, so audio cannot fragment
    // the heap before a larger frame is encountered later in playback.
    uint32_t previous=0,next=0;size_t largest=0;
    for(uint32_t i=0;i<totalFrames;++i){
      next=videoBytes;
      if((i+1<totalFrames&&!indexOffset(i+1,next))||next<=previous||next-previous<4||next-previous>FRAME_MAX){fail("Invalid video index");return false;}
      largest=max(largest,size_t(next-previous));previous=next;
      if(i%128==0){bluetoothTick();linkTick();delay(1);}
    }
    if(!ensureFrameCapacity(largest)){fail("JPEG too large for available RAM");return false;}
  }
  if(indexedVideo&&!memoryLimited&&(!compactBuffers||!boostMode())){readWindow=static_cast<uint8_t*>(malloc(WINDOW_SIZE));Serial.printf("Video: sequential cache %u bytes\n",readWindow?(unsigned)WINDOW_SIZE:0);}
  if(!indexedVideo){
    Serial.println("Video: building legacy seek index");
    if(!buildLegacy(progress))Serial.println("Video: legacy seeking unavailable");
    if(frameMemoryFailed){fail("JPEG too large for available RAM");return false;}
    if(!jump(0)){fail("Cannot rewind video");return false;}
  }
  ReadTiming firstTiming;
  int firstLen=indexedVideo?readIndexedFrame(0,frame,firstTiming):readFrame();
  if(firstLen<=0||!jpegDimensions(frame,firstLen,sourceWidth,sourceHeight)){
    fail(frameMemoryFailed?"JPEG too large for available RAM":"Invalid video dimensions");return false;
  }
  if(!indexedVideo&&!jump(0)){fail("Cannot rewind video");return false;}
  Serial.printf("Video: %s memory mode, JPEG buffer %u bytes, heap %u, largest %u\n",memoryLimited?"reduced":"normal",(unsigned)frameCapacity,ESP.getFreeHeap(),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
  if(compactBuffers)Serial.printf("Video: compact buffers enabled, JPEG capacity %u, cache %u, heap %u\n",(unsigned)frameCapacity,readWindow?(unsigned)WINDOW_SIZE:0,ESP.getFreeHeap());
  setVideoPortrait(sourceHeight>sourceWidth);
  Serial.printf("Video: %u frames at %u fps, %dx%d (%s)\n",totalFrames,videoFps,sourceWidth,sourceHeight,videoPortrait?"portrait":"landscape");
  audioSidecar=stem+".audio.pcm";audioLastFrame=audioStartFrame=0;
  if(bluetoothView().connected&&SD.exists(audioSidecar)){
    // Bluetooth consumes substantial heap; prefer one JPEG buffer and
    // synchronous SD reads when audio is enabled.
    free(readWindow);readWindow=nullptr;windowLen=0;
    videoAudio=bluetoothOpenAudio(audioSidecar,true,true);
    prefetchDisabled=memoryLimited||videoAudio;
    Serial.printf("Video: Bluetooth sidecar %s, free heap %u\n",videoAudio?"ready":"unavailable",ESP.getFreeHeap());
  }
  tft.setDisplayClock(videoClocks[videoSpeed]);tft.fillScreen(TFT_BLACK);mediaClock.start(0,videoFps,millis());if(videoAudio)bluetoothSetPaused(false);lastTimingLog=millis();resetSample(true);playback=Playback::Playing;return true;
}
// Decoder and DMA allocations always take priority over optional prefetch.
static bool dropCompactPrefetch(){
  if(!compactBuffers||!prefetchBuffer)return false;
  drainPrefetch();free(prefetchBuffer);prefetchBuffer=nullptr;prefetchDisabled=true;
  releaseVideoStrips();Serial.println("Video: retrying fast renderer without prefetch");
  return true;
}
bool redrawVideo() {
  latestStripTiming=StripTiming{};
  if(!frame||!lastLen)return false;
  if(overlay) {
    int top=uiPhysicalY(34), bottom=uiPhysicalY(160);
    tft.setClipRect(0,top,tft.width(),bottom-top);
  }
  VideoRect r=videoRect();
  // Boost also scales small JPEGs with nearest-neighbor strip DMA.
  // Preserve the old Turbo+ path for native resolution comparisons.
  if(!memoryLimited&&boostMode()&&!overlay&&!boostFailed&&r.scale>=1.0f&&r.scale<=2.0f){
    if(drawTurboScaled(frame,lastLen,r.x,r.y,sourceWidth,sourceHeight,r.w,r.h,latestStripTiming))return true;
    if(dropCompactPrefetch()&&drawTurboScaled(frame,lastLen,r.x,r.y,sourceWidth,sourceHeight,r.w,r.h,latestStripTiming))return true;
    boostFailed=true;releaseVideoStrips();Serial.println("Video: Boost renderer unavailable; using normal renderer");
  }
  // Only full, unclipped Native+ frames use strip DMA; normal Native and
  // the overlay use the tested original renderer for comparison and safety.
  if(!memoryLimited&&videoMode>=4&&r.scale==1.0f&&!overlay&&!stripFailed){
    if(videoMode>=6&&!turboFailed){
      if(drawTurboStrips(frame,lastLen,r.x,r.y,sourceWidth,sourceHeight,latestStripTiming))return true;
      if(dropCompactPrefetch()&&drawTurboStrips(frame,lastLen,r.x,r.y,sourceWidth,sourceHeight,latestStripTiming))return true;
      turboFailed=true;releaseVideoStrips();Serial.println("Video: JPEGDEC unavailable; using original strip decoder");
    }
    if(drawNativeStrips(frame,lastLen,r.x,r.y,sourceWidth,sourceHeight,latestStripTiming))return true;
    stripFailed=true;releaseVideoStrips();Serial.println("Video: Native+ unavailable; using original JPEG renderer");
  }
  bool ok=tft.drawJpg(frame,lastLen,r.x,r.y,r.w,r.h,0,0,r.scale,r.scale);
  tft.clearClipRect();return ok;
}
void setVideoOverlay(bool visible) {
  if(overlay==visible)return;
  drainPrefetch();
  overlay=visible;
  if(visible){if(file)applyVideoClock();}
  else{clearVideoMargins();if(file)applyVideoClock();redrawVideo();resetSample(false);}
}
void setPaused(bool paused) {
  if(paused&&playback==Playback::Playing){mediaClock.pause(millis());if(videoAudio)bluetoothSetPaused(true);drainPrefetch();playback=Playback::Paused;}
  if(!paused&&playback==Playback::Paused){mediaClock.resume(millis());if(videoAudio)bluetoothSetPaused(false);playback=Playback::Playing;resetSample(false);}
}
uint32_t videoPositionFrame(){
  if(playback==Playback::Ended)return totalFrames;
  if(playback==Playback::Idle||playback==Playback::Error)return 0;
  uint32_t at=currentFrameClock(millis());return totalFrames?min(at,totalFrames):at;
}
bool canSeekVideo(){return totalFrames && (indexedVideo || legacyCount);}
bool seekVideo(uint32_t target,bool resume) {
  drainPrefetch();if(!file||!frame||!canSeekVideo())return false;
  target=min(target,totalFrames-1);
  uint32_t at=0,start=target;
  int len=0;
  if(indexedVideo) {
    ReadTiming timing;len=readIndexedFrame(target,frame,timing);
  } else {
    if(!legacyCount)return false;
    uint32_t slot=target/legacyStride;if(slot>=legacyCount)return false;
    at=legacyOffsets[slot];start=slot*legacyStride;
    if(!jump(at)){fail("Seek failed");return false;}
    for(uint32_t i=start;i<target;++i){if(readFrame()<=0){fail("Seek frame invalid");return false;}if(i%16==0)delay(1);}
    len=readFrame();
  }
  if(len<=0){fail(frameMemoryFailed?"JPEG too large for available RAM":"Seek frame invalid");return false;}
  lastLen=len;frameCount=target+1;
  if(!redrawVideo()){fail("JPEG decode failed");return false;}
  if(!videoAudio&&bluetoothView().connected&&audioSidecar.length()&&SD.exists(audioSidecar)){
    memoryLimited=audioLocalBluetoothEnabled();if(memoryLimited)releaseVideoStrips();drainPrefetch();free(prefetchBuffer);prefetchBuffer=nullptr;free(readWindow);readWindow=nullptr;windowLen=0;
    videoAudio=bluetoothOpenAudio(audioSidecar,true,true);prefetchDisabled=memoryLimited||videoAudio;
  }
  if(videoAudio){audioLastFrame=audioStartFrame=target;if(!bluetoothSeekAudio(uint64_t(target)*1000/videoFps,resume)){bluetoothCloseAudio();videoAudio=false;}}
  mediaClock.start(target,videoFps,millis(),resume);playback=resume?Playback::Playing:Playback::Paused;resetSample(false);
  return true;
}
static void finishVideo(){
  drainPrefetch();
  if(!totalFrames)totalFrames=frameCount;
  mediaClock.pause(millis());if(videoAudio){bluetoothCloseAudio();videoAudio=false;}playback=Playback::Ended;videoError="End of video";
  Serial.printf("Video: playback ended; rendered %u, skipped %u frames\n",renderedFrames,droppedFrames);
}
bool tickVideo() {
  if(playback!=Playback::Playing)return false;
  uint32_t now=millis(), due=currentFrameClock(now);
  if(totalFrames&&frameCount>=totalFrames){if(due>=totalFrames){finishVideo();return true;}return false;}
  uint32_t target=totalFrames?min(due,totalFrames-1):due;
  if(target<frameCount)return false;
  // A predicted frame may be slightly ahead of the clock; don't show it
  // early. Keep it ready until due instead of skipping the clock forward.
  if(readPending&&prefetchTarget>target)return false;
  uint32_t readStart=micros(), actualReadUs=0;
  ReadTiming timing;
  bool prefetched=false;

  // MJPEG frames are independent. Jump straight to the frame now due, never
  // slow the media clock to compensate for display/SD decoding time.
  if(indexedVideo){
    int len=0;
    if(readPending){
      drainPrefetch();
      // Allow at most one source frame of lateness to avoid discarding usable
      // data when a JPEG or SD access takes slightly longer than predicted.
      if(prefetchResult<=0){prefetchDisabled=true;Serial.println("Video: prefetch failed; retrying synchronously");}
      if(prefetchResult>0&&prefetchTarget>=frameCount&&target-prefetchTarget<=1){
        target=prefetchTarget;len=prefetchResult;actualReadUs=prefetchReadUs;prefetched=true;timing=prefetchTiming;
        auto *previous=frame;frame=prefetchBuffer;prefetchBuffer=previous;
      }
    }
    if(!prefetched){uint32_t begin=micros();len=readIndexedFrame(target,frame,timing);actualReadUs=micros()-begin;}
    if(len<=0){fail(frameMemoryFailed?"JPEG too large for available RAM":"Invalid indexed JPEG frame");return true;}
    droppedFrames+=target-frameCount;frameCount=target+1;lastLen=len;
  }else{
  if(target>frameCount && legacyCount){
    uint32_t slot=target/legacyStride,start=slot*legacyStride;
    if(slot<legacyCount&&start>frameCount){
      if(!jump(legacyOffsets[slot])){fail("Playback seek failed");return true;}
      droppedFrames+=start-frameCount;frameCount=start;
    }
  }

  // Without a complete index, read overdue frames without JPEG decoding.
  // Bound work per iteration so touch input stays responsive. The last
  // successfully read frame is always rendered with its own correct length.
  uint32_t reads=0, begin=millis(); bool fresh=false;
  for(;;){
    int len=readFrame();
    if(len<0){fail(frameMemoryFailed?"JPEG too large for available RAM":"Invalid or oversized JPEG frame");return true;}
    if(!len){
      if(!frameCount){fail("No JPEG frames");return true;}
      if(fresh&&!redrawVideo()){fail("JPEG decode failed");return true;}
      if(fresh)++renderedFrames;
      finishVideo();return true;
    }
    if(fresh)++droppedFrames;
    lastLen=len;fresh=true;++reads;++frameCount;
    if(frameCount>target || reads>=8 || millis()-begin>=24)break;
  }
  }
  uint32_t waitTime=micros()-readStart;
  if(!indexedVideo)actualReadUs=waitTime;
  // Estimate when the current draw will finish. Read that frame in parallel
  // on the other core; bias slightly early to avoid waiting for a future frame.
  if(indexedVideo&&frameCount<totalFrames&&parallelMode()&&!overlay&&!videoAudio&&!memoryLimited){
    uint32_t leadMs=estimatedDrawUs/1000;
    uint32_t next=max(frameCount,mediaClock.frame(millis()+(leadMs>4?leadMs-4:0)));
    startPrefetch(min(next,totalFrames-1));
  }
  uint32_t drawStart=micros();
  if(!redrawVideo()){fail("JPEG decode failed");return true;}
  uint32_t drawTime=micros()-drawStart;
  if(parallelMode()&&!overlay)estimatedDrawUs=(estimatedDrawUs*3+min(drawTime,uint32_t(200000)))/4;
  ++renderedFrames;sampleFrame(actualReadUs,waitTime,drawTime,prefetched,timing);
  if(millis()-lastTimingLog>=5000){
    lastTimingLog=millis();Serial.printf("Video: %s / %s, full-frame %u.%u FPS (source %u), clock frame %u, next %u, rendered %u, skipped %u\n",videoModeLabel(),videoSpeedLabel(),measuredFps/10,measuredFps%10,videoFps,currentFrameClock(lastTimingLog),frameCount,renderedFrames,droppedFrames);
  }
  if(totalFrames&&frameCount>=totalFrames&&currentFrameClock(millis())>=totalFrames)finishVideo();
  return true;
}
