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
