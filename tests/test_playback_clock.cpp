#include "../CYDMediaOS/playback_clock.hpp"
#include <cassert>

int main() {
  PlaybackClock clock;
  clock.start(0, 15, 1000);
  assert(clock.frame(1000) == 0);
  assert(clock.frame(1066) == 0);
  assert(clock.frame(1067) == 1);
  assert(clock.frame(2000) == 15);

  // A renderer that takes 100 ms per image at 15 fps must jump frames,
  // but exactly 150 media frames elapse over ten seconds.
  uint32_t next = 0, rendered = 0, dropped = 0;
  for (uint32_t t = 1000; t < 11000; t += 100) {
    uint32_t target = clock.frame(t);
    assert(target >= next);
    dropped += target - next;
    next = target + 1;
    ++rendered;
  }
  assert(rendered == 100 && dropped == 49);
  assert(clock.frame(11000) == 150);

  // 24 fps remains exact across an hour; scrubbing and pause preserve time.
  clock.start(0, 24, 0);
  assert(clock.frame(3600000) == 86400);
  clock.pause(1050);
  assert(clock.frame(3000) == 25);
  clock.resume(3000);
  assert(clock.frame(3034) == 26);
  clock.start(900, 15, 4000, false);
  assert(clock.frame(9000) == 900);
  clock.resume(9000);
  assert(clock.frame(10000) == 915);

  // The unsigned elapsed-time subtraction tolerates millis() rollover.
  clock.start(0, 15, 0xfffffff0u);
  assert(clock.frame(0x000003d8u) == 15);
}
