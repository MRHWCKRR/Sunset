#pragma once
#include "board.hpp"
struct LinkView {
  bool connected,testing;
  uint32_t heap,rttMs,verifiedBytes,rate,errors;
};
void linkStart();
void linkStop();
void linkTick();
void linkTest();
LinkView linkView();
