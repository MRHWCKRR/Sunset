#include "remote_audio.hpp"
#include "link_audio_protocol.hpp"
#include "sunset_link.hpp"
#include "mp3_stream.hpp"
#include <esp_system.h>
namespace {
using namespace LinkAudio;
using SunsetWire::get32;using SunsetWire::put32;
BluetoothView state{};
HeadphoneDevice devices[16]{};
File audioFile;
uint32_t dataStart=0,dataSize=0,sent=0,played=0,accepted=0,credit=0,session=0,reportedSession=0;
uint32_t lastStatus=0,lastPoll=0,lastProgress=0,started=0,lastLog=0;
uint8_t page=0;
bool mp3Mode=false,active=false,completed=false,wantPause=false,buffering=false;
uint8_t *scratch=nullptr;
#include "remote_audio_source.hpp"
void control(uint8_t op,bool value=false){
  uint8_t b[6]={op};put32(b+1,session);b[5]=value;
  linkAudioSend(CMD,b,op==PAUSE?6:5);
}
bool begin(uint32_t at,bool paused){
  session=esp_random();if(!session)session=1;
  uint8_t b[13]={START};put32(b+1,session);put32(b+5,at);put32(b+9,dataSize);
  if(!linkAudioSend(CMD,b,sizeof(b)))return false;
  sent=played=accepted=at;credit=0;reportedSession=0;active=true;completed=false;wantPause=paused;buffering=true;
  started=lastProgress=lastStatus=millis();lastPoll=started-45;return true;
}
}
void remotePacket(const SunsetWire::Packet &p){
  if(p.len<STATUS_HEAD)return;
  auto *b=p.payload;
  if(b[1]>16||b[3]>4||p.len!=STATUS_HEAD+b[3]*DEVICE||(b[3]&&(b[2]>=16||b[2]+b[3]>b[1])))return;
  lastStatus=millis();uint8_t f=b[0];
  state.enabled=f&1;state.ready=f&2;state.scanning=f&4;state.connecting=f&8;state.connected=f&16;state.streaming=f&32;
  state.audioPlaying=f&64;state.audioPaused=f&128;state.count=b[1];memcpy(state.status,b+21,64);state.status[63]=0;
  for(uint8_t i=0;i<b[3];++i){auto &d=devices[b[2]+i];const uint8_t *r=b+STATUS_HEAD+i*DEVICE;memcpy(d.address,r,6);memcpy(d.name,r+6,48);d.name[47]=0;}
  if(b[3])page=b[2]+b[3]>=state.count?0:b[2]+b[3];else page=0;
  if(!active||get32(b+4)!=session)return;
  uint32_t a=get32(b+12),pos=get32(b+8);
  if(a<accepted||a>sent||pos<played||pos>a)return;
  if(a!=accepted||pos!=played)lastProgress=millis();
  reportedSession=session;accepted=a;played=pos;credit=get32(b+16);
  if(b[20]&&played==dataSize){completed=true;active=false;if(mp3Mode)mp3Close();mp3Mode=false;if(audioFile)audioFile.close();free(scratch);scratch=nullptr;}
}
BluetoothView remoteView(){
  if(!linkCanAudio()||!lastStatus||millis()-lastStatus>1800){BluetoothView v{};strcpy(v.status,linkCanAudio()?"Waiting for helper":"Link audio unavailable");return v;}
  auto v=state;
  v.audioPlaying=active;v.audioPaused=active&&wantPause;
  if(active&&buffering)strcpy(v.status,"Buffering Link audio...");
  return v;
}
bool remoteDevice(uint8_t i,HeadphoneDevice &out){if(i>=remoteView().count)return false;out=devices[i];return true;}
void remoteCommand(uint8_t cmd,uint8_t arg){
  if(cmd==DISCONNECT||cmd==TONE)remoteClose();
  uint8_t b[2]={cmd,arg};linkAudioSend(CMD,b,cmd==CONNECT?2:1);
}
void remoteClose(){
  if(active||completed)control(STOP);
  active=completed=buffering=false;
  if(mp3Mode)mp3Close();mp3Mode=false;
  if(audioFile)audioFile.close();free(scratch);scratch=nullptr;dataSize=0;
}
bool remoteOpen(const String &path,bool paused){
  remoteClose();
  if(!remoteView().connected||!sdReady)return false;
  audioFile=SD.open(path);
  if(!audioFile||audioFile.isDirectory()||audioFile.size()>UINT32_MAX||!audioData(path)){remoteClose();return false;}
  scratch=(uint8_t*)malloc(PCM);
  if(!scratch||!begin(0,paused)){remoteClose();return false;}
  Serial.printf("Link audio: sender scratch %u bytes; heap %u\n",PCM,ESP.getFreeHeap());return true;
}
void remotePause(bool pause){
  wantPause=pause;lastProgress=millis();
  if(active&&reportedSession==session&&(!buffering||pause))control(PAUSE,pause);
}
bool remoteSeek(uint32_t ms,bool resume){
  if(!audioFile||!active)return false;
  uint32_t at=min(uint64_t(dataSize-4),uint64_t(ms)*176400/1000)&~uint32_t(3);
  control(PAUSE,true);
  if(!(mp3Mode?mp3Seek(at):audioFile.seek(dataStart+at))||!begin(at,!resume)){remoteClose();return false;}
  return true;
}
uint32_t remotePosition(){return uint64_t(played)*1000/176400;}
uint32_t remoteDuration(){return uint64_t(dataSize)*1000/176400;}
bool remoteEnded(){return completed;}
bool remoteActive(){return active;}
void remoteTick(bool selected){
  uint32_t now=millis();
  if(!linkCanAudio()){if(active)remoteClose();lastStatus=0;state=BluetoothView{};return;}
  if(!selected&&!active)return;
  if(now-lastPoll>=(active?45U:(state.scanning||state.connecting?200U:350U))){
    uint8_t b[]={uint8_t(active?255:page),audioVolume()};
    if(linkAudioWritable(sizeof(b))&&linkAudioSend(POLL,b,sizeof(b)))lastPoll=now;
  }
  if(!active)return;
  if((reportedSession!=session&&now-started>1800)||(!wantPause&&now-lastProgress>1800)||!state.connected||now-lastStatus>1800){
    Serial.println("Link audio: stream timeout or disconnected");remoteClose();return;
  }
  if(reportedSession!=session)return;
  if(now-lastLog>=5000){lastLog=now;Serial.printf("Link audio: sent %u, accepted %u, played %u, helper free %u, heap %u\n",sent,accepted,played,credit,ESP.getFreeHeap());}
  for(int i=0;i<10&&sent<dataSize;++i){
    uint32_t n=min(uint32_t(PCM),dataSize-sent),pending=sent-accepted;
    if(credit<pending||credit-pending<n||!linkAudioWritable(HEAD+(n/4+1)/2))break;
    size_t got=mp3Mode?mp3Read(scratch,n):audioFile.read(scratch,n);
    if(got!=n){Serial.println("Link audio: source read failed");remoteClose();return;}
    uint8_t payload[SunsetWire::MAX_PAYLOAD];
    uint16_t len=encode(payload,scratch,n/4,session,sent);
    if(!len||!linkAudioSend(DATA,payload,len)){remoteClose();return;}
    sent+=n;
  }
  // Resume only after the helper has acknowledged enough buffered samples (or all of a short clip).
  if(buffering&&(accepted-played>=19200||accepted==dataSize)){
    buffering=false;if(!wantPause)control(PAUSE,false);
  }
}

