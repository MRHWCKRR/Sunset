#pragma once
#include "board.hpp"
enum class LinkActivity : uint8_t { Idle=0, Video=1, Audio=2 };
struct LinkView {
  bool enabled,connected,synced,testing;
  uint8_t capabilities;
  uint32_t heap,rttMs,verifiedBytes,rate,errors;
};
void linkInit();
void linkSetEnabled(bool enabled);
void linkSetActivity(LinkActivity activity);
void linkTick();
void linkTest();
void linkCancelTest();
LinkView linkView();

struct LinkNetwork { char ssid[33]; int8_t rssi; uint8_t channel; bool secured; };
enum class ScanStatus : uint8_t { Idle, Scanning, Ready, Failed };
struct LinkScanView { ScanStatus status; uint8_t count,total; };
bool linkCanScan();
bool linkCanAudio();
bool linkAudioWritable(uint16_t len);
bool linkAudioSend(uint8_t type,const uint8_t *data,uint16_t len);
bool linkScanStart();
void linkScanCancel();
LinkScanView linkScanView();
bool linkNetwork(uint8_t i,LinkNetwork &out);
