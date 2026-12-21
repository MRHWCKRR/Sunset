#pragma once
#include "board.hpp"
enum class WifiState : uint8_t { Off, Idle, Scanning, Connecting, Connected, Failed, Paused };
struct WifiNetwork { char ssid[33]; int8_t rssi; bool secure; };
struct WifiView {
  WifiState state;
  bool enabled,remembered,autoTime,timeValid,syncing,syncFailed;
  uint8_t count;
  uint16_t disconnectReason; uint8_t staStatus; bool associated;
  int16_t utcMinutes;
  uint32_t revision;
  char ssid[33],ip[16],message[48];
};
void wifiInit();
void wifiTick();
void wifiSetEnabled(bool enabled);
void wifiSetPaused(bool paused);
void wifiScan();
bool wifiNetwork(uint8_t index,WifiNetwork &out);
bool wifiJoin(const char *ssid,const char *password,bool remember);
void wifiForget();
WifiView wifiView();
void wifiSetAutoTime(bool enabled);
void wifiSetOffset(int minutes);
void wifiSyncTime();
bool wifiLocalTime(int &minutes);
void wifiUseManualTime();
void wifiDisconnect();
bool wifiRetrySaved();
