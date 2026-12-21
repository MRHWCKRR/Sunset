#pragma once
#include "board.hpp"

struct HeadphoneDevice { uint8_t address[6]; char name[48]; };
struct BluetoothView {
  bool enabled, ready, scanning, connecting, connected, streaming;
  bool audioPlaying, audioPaused;
  uint8_t count;
  char status[64];
};
BluetoothView bluetoothView();
bool bluetoothDevice(uint8_t index, HeadphoneDevice &out);
void bluetoothScan();
void bluetoothConnect(uint8_t index);
void bluetoothDisconnect();
void bluetoothTestTone();
void bluetoothTick();
bool bluetoothOpenAudio(const String &path,bool paused=false,bool lowMemory=false);
void bluetoothSetPaused(bool paused);
uint32_t bluetoothAudioPositionMs();
uint32_t bluetoothAudioDurationMs();
bool bluetoothAudioEnded();
bool bluetoothSeekAudio(uint32_t ms,bool resume);
void bluetoothCloseAudio();
void bluetoothToggleAudio();
const char *audioRouteLabel();
bool audioUsesLink();
bool audioLocalBluetoothEnabled();
void audioCycleRoute();
void audioRestartBluetooth();
void audioInitVolume();
uint8_t audioVolume();
void audioSetVolume(uint8_t value);
