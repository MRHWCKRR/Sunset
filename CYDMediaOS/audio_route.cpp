#include "local_audio.hpp"
#include "remote_audio.hpp"
#include "sunset_link.hpp"
#include "link_audio_protocol.hpp"
namespace {
uint8_t route=0;
bool initialized=false,lastRemote=false;
bool useRemote(){return route==1||(route==2&&linkCanAudio()&&!localBluetoothView().enabled);}
void initRoute(){if(!initialized){route=prefs.getUChar("audioRoute",0)%3;initialized=true;}}
bool remote(){initRoute();return useRemote();}
}
const char *audioRouteLabel(){initRoute();return route==0?"CYD":route==1?"Sunset Link":"Auto";}
bool audioUsesLink(){return remote();}
bool audioLocalBluetoothEnabled(){return localBluetoothView().enabled;}
void audioCycleRoute(){
  initRoute();remoteClose();localBluetoothDisconnect();
  if(linkCanAudio())remoteCommand(LinkAudio::DISCONNECT);
  route=(route+1)%3;prefs.putUChar("audioRoute",route);
}
BluetoothView bluetoothView(){return remote()?remoteView():localBluetoothView();}
bool bluetoothDevice(uint8_t i,HeadphoneDevice &out){return remote()?remoteDevice(i,out):localBluetoothDevice(i,out);}
void bluetoothScan(){if(remote())remoteCommand(LinkAudio::SCAN);else localBluetoothScan();}
void bluetoothConnect(uint8_t i){if(remote())remoteCommand(LinkAudio::CONNECT,i);else localBluetoothConnect(i);}
void bluetoothDisconnect(){if(remote())remoteCommand(LinkAudio::DISCONNECT);else localBluetoothDisconnect();}
void bluetoothTestTone(){if(remote())remoteCommand(LinkAudio::TONE);else localBluetoothTestTone();}
void bluetoothTick(){
  bool r=remote();
  if(lastRemote&&!r){remoteClose();if(linkCanAudio())remoteCommand(LinkAudio::DISCONNECT);}
  lastRemote=r;localBluetoothTick();remoteTick(r);
}
bool bluetoothOpenAudio(const String &path,bool paused,bool lowMemory){
  bluetoothCloseAudio();return remote()?remoteOpen(path,paused):localBluetoothOpenAudio(path,paused,lowMemory);
}
void bluetoothSetPaused(bool pause){if(remote())remotePause(pause);else localBluetoothSetPaused(pause);}
uint32_t bluetoothAudioPositionMs(){return remote()?remotePosition():localBluetoothAudioPositionMs();}
uint32_t bluetoothAudioDurationMs(){return remote()?remoteDuration():localBluetoothAudioDurationMs();}
bool bluetoothAudioEnded(){return remote()?remoteEnded():localBluetoothAudioEnded();}
bool bluetoothSeekAudio(uint32_t ms,bool resume){return remote()?remoteSeek(ms,resume):localBluetoothSeekAudio(ms,resume);}
void bluetoothCloseAudio(){remoteClose();localBluetoothCloseAudio();}
void bluetoothToggleAudio(){bluetoothSetPaused(!bluetoothView().audioPaused);}

void audioRestartBluetooth(){
  bluetoothCloseAudio();
  if(remote()){remoteCommand(LinkAudio::REBOOT);return;}
  ESP.restart();
}
