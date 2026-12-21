#pragma once
#include <Arduino.h>
#include <HardwareSerial.h>
#include "link_protocol.hpp"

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
void bluetoothCloseAudio();
void peerAudioPacket(HardwareSerial &wire,const SunsetWire::Packet &p);
void peerAudioLost();
