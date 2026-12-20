#pragma once
#include <stdint.h>

// A frame's presentation time is determined by the media clock, not by
// the duration of the last JPEG decode. Units are 1/1000 of a frame so
// 24 fps does not accumulate rounding error and pause retains fractions.
class PlaybackClock {
  uint64_t units = 0;
  uint32_t anchor = 0;
  uint8_t fps = 15;
  bool running = false;
  uint64_t value(uint32_t now) const {
    return units + (running ? uint64_t(uint32_t(now - anchor))*fps : 0);
  }
public:
  void start(uint32_t frame, uint8_t rate, uint32_t now, bool play = true) {
    units = uint64_t(frame)*1000; fps = rate; anchor = now; running = play;
  }
  void pause(uint32_t now) { units = value(now); anchor = now; running = false; }
  void resume(uint32_t now) { if (!running) { anchor = now; running = true; } }
  uint32_t frame(uint32_t now) const { return uint32_t(value(now)/1000); }
};
