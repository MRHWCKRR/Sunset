#pragma once
#include "audio.hpp"
BluetoothView localBluetoothView();
bool localBluetoothDevice(uint8_t index, HeadphoneDevice &out);
void localBluetoothScan();
void localBluetoothConnect(uint8_t index);
void localBluetoothDisconnect();
void localBluetoothTestTone();
void localBluetoothTick();
bool localBluetoothOpenAudio(const String &path,bool paused=false,bool lowMemory=false);
void localBluetoothSetPaused(bool paused);
uint32_t localBluetoothAudioPositionMs();
uint32_t localBluetoothAudioDurationMs();
bool localBluetoothAudioEnded();
bool localBluetoothSeekAudio(uint32_t ms,bool resume);
void localBluetoothCloseAudio();
void localBluetoothToggleAudio();
