#include "peer_audio.hpp"
#include "link_audio_protocol.hpp"
#include <atomic>
#include <initializer_list>
namespace { std::atomic<uint32_t> volumePercent{25}; }
#include <esp32-hal-bt.h>
#include <esp_err.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
// Arduino 4.x can reclaim unused Bluetooth memory before setup().
#if __has_include(<esp32-hal-alloc-bt-classic-mem.h>)
#include <esp32-hal-alloc-bt-classic-mem.h>
#define SUNSET_BT_CLASSIC_RESERVE 1
#else
#define SUNSET_BT_CLASSIC_RESERVE 0
#endif
#include <esp_bt.h>
#include <esp_bt_main.h>
#include <esp_idf_version.h>
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5,3,0)
#include <esp_bt_device.h>
#endif
#include <esp_gap_bt_api.h>
#include <esp_a2dp_api.h>

#if defined(CONFIG_BT_ENABLED) && defined(CONFIG_BLUEDROID_ENABLED) && defined(CONFIG_BT_CLASSIC_ENABLED)
namespace {
constexpr uint8_t MAX_DEVICES=16;
constexpr size_t DEFAULT_RING_BYTES=24576;
size_t ringCapacity=0;
constexpr uint32_t PCM_BYTES_PER_SECOND=176400;
constexpr uint32_t SAMPLE_RATE=44100;
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
HeadphoneDevice devices[MAX_DEVICES]{};
uint8_t count=0, selected[6]{};
bool initAttempted=false,enabled=false,ready=false,scanning=false,connecting=false,connected=false,streaming=false,pendingConnect=false;
bool audioPlaying=false,audioPaused=false,atEnd=false;
char status[64]="Bluetooth off";
uint32_t toneRemaining=0,tonePhase=0,lastCheck=0,connectStarted=0;
uint32_t streamSession=0,streamTotal=0,acceptedBytes=0,playedBytes=0;
bool completed=false;
uint8_t *ring=nullptr;
size_t head=0,tail=0,queued=0;
static void setStatus(const char *s){strncpy(status,s,sizeof(status)-1);status[sizeof(status)-1]=0;}
static bool selectedPeer(const uint8_t *address){
  portENTER_CRITICAL(&mux);
  bool ok=(connecting||connected)&&memcmp(selected,address,6)==0;
  portEXIT_CRITICAL(&mux);return ok;
}
static void gapCallback(esp_bt_gap_cb_event_t event,esp_bt_gap_cb_param_t *p){
  if(event==ESP_BT_GAP_DISC_RES_EVT){
    char name[48]{};
    for(int i=0;i<p->disc_res.num_prop;++i){
      auto &prop=p->disc_res.prop[i];
      if(prop.type==ESP_BT_GAP_DEV_PROP_BDNAME&&prop.val&&prop.len>0){
        memcpy(name,prop.val,min(size_t(prop.len),sizeof(name)-1));
      }else if(prop.type==ESP_BT_GAP_DEV_PROP_EIR&&prop.val&&!name[0]){
        uint8_t n=0;auto *eir=(uint8_t*)prop.val;
        auto *s=esp_bt_gap_resolve_eir_data(eir,ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME,&n);
        if(!s)s=esp_bt_gap_resolve_eir_data(eir,ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME,&n);
        if(s&&n)memcpy(name,s,min(size_t(n),sizeof(name)-1));
      }
    }
    portENTER_CRITICAL(&mux);
    if(scanning){
      uint8_t i=0;while(i<count&&memcmp(devices[i].address,p->disc_res.bda,6))++i;
      if(i<MAX_DEVICES){
        if(i==count){++count;memcpy(devices[i].address,p->disc_res.bda,6);devices[i].name[0]=0;}
        if(name[0])memcpy(devices[i].name,name,sizeof(name));
      }
    }
    portEXIT_CRITICAL(&mux);
  }else if(event==ESP_BT_GAP_DISC_STATE_CHANGED_EVT){
    portENTER_CRITICAL(&mux);
    scanning=p->disc_st_chg.state==ESP_BT_GAP_DISCOVERY_STARTED;
    if(!scanning&&!pendingConnect&&!connecting&&!connected)setStatus("Select your headphones");
    portEXIT_CRITICAL(&mux);
  }else if(event==ESP_BT_GAP_CFM_REQ_EVT){
    esp_bt_gap_ssp_confirm_reply(p->cfm_req.bda,selectedPeer(p->cfm_req.bda));
  }else if(event==ESP_BT_GAP_PIN_REQ_EVT){
    esp_bt_pin_code_t pin={'0','0','0','0'};
    bool ok=selectedPeer(p->pin_req.bda)&&!p->pin_req.min_16_digit;
    esp_bt_gap_pin_reply(p->pin_req.bda,ok,4,pin);
  }
}
static void a2dpCallback(esp_a2d_cb_event_t event,esp_a2d_cb_param_t *p){
  portENTER_CRITICAL(&mux);
  if(event==ESP_A2D_PROF_STATE_EVT){
    ready=p->a2d_prof_stat.init_state==ESP_A2D_INIT_SUCCESS;
    if(ready)setStatus("Ready to scan");
  }else if(event==ESP_A2D_CONNECTION_STATE_EVT){
    auto state=p->conn_stat.state;
    connected=state==ESP_A2D_CONNECTION_STATE_CONNECTED;
    connecting=state==ESP_A2D_CONNECTION_STATE_CONNECTING;
    if(connected)setStatus("Headphones connected");
    else if(connecting)setStatus("Connecting...");
    else if(state==ESP_A2D_CONNECTION_STATE_DISCONNECTING)setStatus("Disconnecting...");
    else{streaming=false;audioPlaying=false;audioPaused=false;toneRemaining=0;queued=0;setStatus("Disconnected");}
  }else if(event==ESP_A2D_AUDIO_STATE_EVT){
    streaming=p->audio_stat.state==ESP_A2D_AUDIO_STATE_STARTED;
    if(streaming&&connected)setStatus("Audio ready");
  }
  bool start=event==ESP_A2D_MEDIA_CTRL_ACK_EVT&&connected&&
    p->media_ctrl_stat.cmd==ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY&&p->media_ctrl_stat.status==ESP_A2D_MEDIA_CTRL_ACK_SUCCESS;
  portEXIT_CRITICAL(&mux);
  if(start)esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
}
static int32_t pcmCallback(uint8_t *data,int32_t len){
  if(!data||len<=0)return 0;
  memset(data,0,len);
  portENTER_CRITICAL(&mux);
  if(toneRemaining){
    // A quiet integer triangle wave; same signed sample in left/right channels.
    for(int32_t i=0;i+3<len&&toneRemaining;i+=4){
      uint32_t phase=tonePhase%SAMPLE_RATE;
      int32_t tri=phase<SAMPLE_RATE/2?int32_t(phase):int32_t(SAMPLE_RATE-phase);
      int16_t v=int16_t((tri*9600)/int32_t(SAMPLE_RATE/2)-4800);
      data[i]=data[i+2]=uint8_t(v);data[i+1]=data[i+3]=uint8_t(uint16_t(v)>>8);
      tonePhase=(tonePhase+440)%SAMPLE_RATE;--toneRemaining;
    }
  }else if(audioPlaying&&!audioPaused&&ring){
    size_t take=min(size_t(len)&~size_t(3),queued);
    size_t a=min(take,ringCapacity-tail);
    memcpy(data,ring+tail,a);memcpy(data+a,ring,take-a);
    tail=(tail+take)%ringCapacity;queued-=take;playedBytes+=take;
  }
  portEXIT_CRITICAL(&mux);
  const int gain=volumePercent.load();
  if(gain!=100)for(int32_t i=0;i+1<len;i+=2){int16_t sample=int16_t(uint16_t(data[i])|(uint16_t(data[i+1])<<8));int16_t scaled=int32_t(sample)*gain/100;data[i]=uint8_t(scaled);data[i+1]=uint8_t(uint16_t(scaled)>>8);}
  return len;
}
static bool btStep(const char *step,esp_err_t err){
  Serial.printf("Bluetooth: %s = %s (0x%X), heap %u, largest %u\n",step,esp_err_to_name(err),
    (unsigned)err,ESP.getFreeHeap(),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
  if(err==ESP_OK)return true;
  char msg[64];snprintf(msg,sizeof(msg),"BT %s: %s",step,esp_err_to_name(err));
  portENTER_CRITICAL(&mux);setStatus(msg);portEXIT_CRITICAL(&mux);
  return false;
}
static bool initBluetooth(){
  if(enabled)return true;
  if(initAttempted)return false;
  initAttempted=true;
  Serial.printf("Bluetooth: ESP-IDF %s, heap %u, controller %d, host %d\n",
    esp_get_idf_version(),ESP.getFreeHeap(),(int)esp_bt_controller_get_status(),(int)esp_bluedroid_get_status());
#if SUNSET_BT_CLASSIC_RESERVE
  Serial.println("Bluetooth: Classic memory reservation enabled");
  bool controllerStarted=btStartMode(BT_MODE_CLASSIC_BT);
#else
  Serial.println("Bluetooth: legacy Arduino controller startup");
  bool controllerStarted=btStart();
#endif
  if(!btStep("controller",controllerStarted?ESP_OK:ESP_FAIL))return false;
  if(esp_bluedroid_get_status()==ESP_BLUEDROID_STATUS_UNINITIALIZED &&
     !btStep("host init",esp_bluedroid_init()))return false;
  if(esp_bluedroid_get_status()!=ESP_BLUEDROID_STATUS_ENABLED &&
     !btStep("host enable",esp_bluedroid_enable()))return false;
  portENTER_CRITICAL(&mux);enabled=true;setStatus("Starting audio profile...");portEXIT_CRITICAL(&mux);
  uint8_t cap=ESP_BT_IO_CAP_NONE;
  esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE,&cap,sizeof(cap));
  #if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5,3,0)
  esp_bt_gap_set_device_name("Sunset Link");
  #else
  esp_bt_dev_set_device_name("Sunset Link");
  #endif
  esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE,ESP_BT_NON_DISCOVERABLE);
  if(!btStep("GAP callback",esp_bt_gap_register_callback(gapCallback))||
     !btStep("A2DP callback",esp_a2d_register_callback(a2dpCallback))||
     !btStep("source init",esp_a2d_source_init())||
     !btStep("PCM callback",esp_a2d_source_register_data_callback(pcmCallback))){
    portENTER_CRITICAL(&mux);enabled=false;portEXIT_CRITICAL(&mux);return false;
  }
  Serial.printf("Bluetooth: init requested, heap %u\n",ESP.getFreeHeap());
  return true;
}
static void beginScan(){
  portENTER_CRITICAL(&mux);
  if(!ready||scanning||connecting||connected){portEXIT_CRITICAL(&mux);return;}
  count=0;scanning=true;setStatus("Scanning - pairing mode");
  portEXIT_CRITICAL(&mux);
  if(esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY,8,0)!=ESP_OK){
    portENTER_CRITICAL(&mux);scanning=false;setStatus("Scan failed; tap Scan");portEXIT_CRITICAL(&mux);
  }
}
bool scanWhenReady=false;
}

BluetoothView bluetoothView(){
  BluetoothView v{};
  portENTER_CRITICAL(&mux);
  v.enabled=enabled;v.ready=ready;v.scanning=scanning;v.connecting=connecting;v.connected=connected;v.streaming=streaming;
  v.audioPlaying=audioPlaying;v.audioPaused=audioPaused;v.count=count;memcpy(v.status,status,sizeof(status));
  portEXIT_CRITICAL(&mux);return v;
}
bool bluetoothDevice(uint8_t i,HeadphoneDevice &out){
  portENTER_CRITICAL(&mux);bool ok=i<count;if(ok)out=devices[i];portEXIT_CRITICAL(&mux);return ok;
}
void bluetoothScan(){
  if(!initBluetooth())return;
  if(!bluetoothView().ready)scanWhenReady=true;else beginScan();
}
void bluetoothConnect(uint8_t index){
  portENTER_CRITICAL(&mux);
  if(index>=count||connected||connecting||pendingConnect||!ready){portEXIT_CRITICAL(&mux);return;}
  memcpy(selected,devices[index].address,6);pendingConnect=true;connecting=true;connectStarted=0;
  bool cancel=scanning;setStatus("Connecting...");
  portEXIT_CRITICAL(&mux);
  if(cancel)esp_bt_gap_cancel_discovery();
}
void bluetoothDisconnect(){
  bluetoothCloseAudio();
  auto view=bluetoothView();
  if(view.scanning){scanWhenReady=false;esp_bt_gap_cancel_discovery();}
  if(view.connected||view.connecting){
    portENTER_CRITICAL(&mux);pendingConnect=false;setStatus("Disconnecting...");portEXIT_CRITICAL(&mux);
    esp_a2d_source_disconnect(selected);
  }
}
void bluetoothTestTone(){
  if(!bluetoothView().connected)return;
  bluetoothCloseAudio();
  portENTER_CRITICAL(&mux);toneRemaining=SAMPLE_RATE*2;tonePhase=0;portEXIT_CRITICAL(&mux);
}
void bluetoothCloseAudio(){
  portENTER_CRITICAL(&mux);
  audioPlaying=audioPaused=completed=false;head=tail=queued=0;
  streamSession=streamTotal=acceptedBytes=playedBytes=0;toneRemaining=0;
  uint8_t *old=ring;ring=nullptr;ringCapacity=0;
  portEXIT_CRITICAL(&mux);free(old);
}
void bluetoothTick(){
  auto v=bluetoothView();
  if(scanWhenReady&&v.ready){scanWhenReady=false;beginScan();}
  bool doConnect=false;
  portENTER_CRITICAL(&mux);
  if(pendingConnect&&!scanning){pendingConnect=false;doConnect=true;}
  portEXIT_CRITICAL(&mux);
  if(doConnect){
    connectStarted=millis();
    if(esp_a2d_source_connect(selected)!=ESP_OK){
      portENTER_CRITICAL(&mux);connecting=false;setStatus("Connect failed; scan again");portEXIT_CRITICAL(&mux);
    }
  }
  if(v.connecting&&!v.scanning&&connectStarted&&millis()-connectStarted>30000){
    esp_a2d_source_disconnect(selected);
    connectStarted=0;portENTER_CRITICAL(&mux);connecting=false;pendingConnect=false;setStatus("Connection timed out");portEXIT_CRITICAL(&mux);
  }
  if(v.connected&&!v.streaming&&millis()-lastCheck>=1000){lastCheck=millis();esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);}

  portENTER_CRITICAL(&mux);
  if(audioPlaying&&acceptedBytes==streamTotal&&queued==0&&playedBytes==streamTotal){
    audioPlaying=false;audioPaused=false;completed=true;
  }
  portEXIT_CRITICAL(&mux);
}
void peerAudioLost(){bluetoothDisconnect();}
void peerAudioPacket(HardwareSerial &wire,const SunsetWire::Packet &p){
  using namespace LinkAudio;
  using SunsetWire::get32;using SunsetWire::put32;
  if(p.type==CMD&&p.len){
    const uint8_t *b=p.payload;
    if(b[0]==REBOOT&&p.len==1){bluetoothDisconnect();ESP.restart();}
    else if(b[0]==SCAN&&p.len==1)bluetoothScan();
    else if(b[0]==CONNECT&&p.len==2)bluetoothConnect(b[1]);
    else if(b[0]==DISCONNECT&&p.len==1)bluetoothDisconnect();
    else if(b[0]==TONE&&p.len==1)bluetoothTestTone();
    else if(b[0]==STOP&&p.len==5&&get32(b+1)==streamSession)bluetoothCloseAudio();
    else if(b[0]==PAUSE&&p.len==6&&get32(b+1)==streamSession){
      portENTER_CRITICAL(&mux);audioPaused=b[5]!=0;portEXIT_CRITICAL(&mux);
    }else if(b[0]==START&&p.len==13){
      uint32_t id=get32(b+1),at=get32(b+5),total=get32(b+9);
      if(!id||at>=total||((at|total)&3)||!bluetoothView().connected)return;
      bluetoothCloseAudio();
      uint8_t *buf=nullptr;size_t cap=0;
      for(size_t n: {size_t(49152),size_t(32768),size_t(24576)}){buf=(uint8_t*)malloc(n);if(buf){cap=n;break;}}
      if(!buf){portENTER_CRITICAL(&mux);setStatus("Helper PCM allocation failed");portEXIT_CRITICAL(&mux);return;}
      portENTER_CRITICAL(&mux);ring=buf;ringCapacity=cap;streamSession=id;streamTotal=total;
      acceptedBytes=playedBytes=at;audioPlaying=true;audioPaused=true;portEXIT_CRITICAL(&mux);
      Serial.printf("Link audio: session %u, PCM ring %u bytes, heap %u\n",id,(unsigned)cap,ESP.getFreeHeap());
    }
  }else if(p.type==DATA&&p.len>=HEAD){
    if(get32(p.payload)!=streamSession||get32(p.payload+4)!=acceptedBytes)return;
    uint16_t frames=get16(p.payload+8);if(!frames||frames>FRAMES)return;
    static uint8_t decoded[PCM];uint16_t n=decode(p.payload,p.len,decoded);if(!n)return;
    portENTER_CRITICAL(&mux);
    if(ring&&audioPlaying&&n<=ringCapacity-queued&&n<=streamTotal-acceptedBytes){
      size_t a=min(size_t(n),ringCapacity-head);memcpy(ring+head,decoded,a);memcpy(ring,decoded+a,n-a);
      head=(head+n)%ringCapacity;queued+=n;acceptedBytes+=n;
    }
    portEXIT_CRITICAL(&mux);
  }else if(p.type==POLL&&p.len==2){
    volumePercent.store(min(uint8_t(100),p.payload[1]));
    uint8_t b[STATUS_HEAD+4*DEVICE]={};auto v=bluetoothView();
    b[0]=v.enabled|v.ready<<1|v.scanning<<2|v.connecting<<3|v.connected<<4|v.streaming<<5|v.audioPlaying<<6|v.audioPaused<<7;
    b[1]=v.count;b[2]=p.payload[0];
    portENTER_CRITICAL(&mux);put32(b+4,streamSession);put32(b+8,playedBytes);put32(b+12,acceptedBytes);put32(b+16,ringCapacity-queued);b[20]=completed;portEXIT_CRITICAL(&mux);
    memcpy(b+21,v.status,64);
    for(uint8_t i=b[2];i<v.count&&b[3]<4;++i){HeadphoneDevice d;if(!bluetoothDevice(i,d))break;uint8_t *row=b+STATUS_HEAD+b[3]++*DEVICE;memcpy(row,d.address,6);memcpy(row+6,d.name,48);}
    SunsetWire::send(wire,STATUS,p.seq,b,STATUS_HEAD+b[3]*DEVICE);
  }
}
#else
BluetoothView bluetoothView(){BluetoothView v{};strcpy(v.status,"Classic Bluetooth unavailable");return v;}
void bluetoothTick(){}
void peerAudioLost(){}
void peerAudioPacket(HardwareSerial &,const SunsetWire::Packet &){}
#endif
