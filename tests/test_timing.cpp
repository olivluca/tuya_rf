// Host test for tuya_rf's transmit timing (components/tuya_rf/tuya_rf_timing.h).
// Run by tests/run_tests.sh.
//
// micros() wraps every 2^32 us (about 71.6 min). The old wait,
// `while (target_time_ > micros())`, stopped waiting as soon as the target
// wrapped past zero while micros() had not: every remaining edge of that send
// went out at once.

#include "tuya_rf_timing.h"

#include <cstdint>
#include <cstdio>

using esphome::tuya_rf::timing::time_reached;

static int failures = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                  \
    }                                                              \
  } while (0)

// How long the transmitter's busy wait (await_target_time_) waits for `target`
// when it starts at `now`, with a clock advancing 1 us per poll.
static uint32_t waited(uint32_t now, uint32_t target) {
  uint32_t t = now;
  while (!time_reached(t, target) && t - now < 1000000u)
    t++;
  return t - now;
}

int main() {
  // Plain cases.
  CHECK(!time_reached(1000, 1500));
  CHECK(time_reached(1500, 1500));
  CHECK(time_reached(1501, 1500));

  // Across the wrap: the target lies past zero, the clock just before it.
  const uint32_t near_wrap = 0xFFFFFF00u;
  const uint32_t target = near_wrap + 750;  // wraps to 0x000001EE
  CHECK(target < near_wrap);                // the case the old `target > now` got wrong
  CHECK(!time_reached(near_wrap, target));
  CHECK(time_reached(target, target));
  CHECK(waited(near_wrap, target) == 750);

  // A frame of edges straddling the wrap keeps every interval.
  const uint32_t items[] = {7750, 250, 750, 750, 250};
  uint32_t now = 0xFFFFE000u, tgt = now;
  for (uint32_t d : items) {
    tgt += d;
    const uint32_t w = waited(now, tgt);
    CHECK(w == d);
    now += w;
  }

  // A target already behind (an edge that is late) does not wait at all.
  CHECK(waited(0x10u, 0xFFFFFFF0u) == 0);

  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("timing: all checks passed\n");
  return 0;
}
