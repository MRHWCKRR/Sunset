#pragma once
#include "audio.hpp"
#include "link_protocol.hpp"
void remotePacket(const SunsetWire::Packet &p);
void remoteTick(bool selected);
BluetoothView remoteView();
bool remoteDevice(uint8_t i,HeadphoneDevice &out);
void remoteCommand(uint8_t cmd,uint8_t arg=0);
void remoteClose();
bool remoteOpen(const String &path,bool paused);
void remotePause(bool paused);
bool remoteSeek(uint32_t ms,bool resume);
uint32_t remotePosition();
uint32_t remoteDuration();
bool remoteEnded();
bool remoteActive();
