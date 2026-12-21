// Host test for tuya_rf's sign conventions (components/tuya_rf/tuya_rf_polarity.h).
//
//   tests/run_tests.sh
//
// remote_base: positive = mark (carrier on), negative = space (carrier off).
// A frame encoded that way is sent through the transmit mapping, a model of the
// receiver hardware, the ISR's acceptance rule and the receive decoding; it
// must come back unchanged. Flipping either direction fails it.
//
// Hardware model: the receiver ISR sees carrier on as level 0 and carrier off
// as level 1. Confirmed on a Tuya S11 (T1-U + SH4): before the fix, dumps
// replayed only with their own signs, and an rc_switch frame sent by
// remote_base reached the device only with every sign flipped.

#include "tuya_rf_polarity.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace esphome::tuya_rf::polarity;

static int failures = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                  \
    }                                                              \
  } while (0)

// The ISR (tuya_rf_libretiny.cpp, gpio_intr) without the pin and the clock.
struct IsrModel {
  std::vector<uint32_t> buffer;
  uint32_t write_at;
  uint32_t read_at;
  IsrModel(uint32_t size, uint32_t start) : buffer(size, 0), write_at(start), read_at(start) {}
  void edge(bool level, uint32_t now) {
    const uint32_t next = (write_at + 1) % buffer.size();
    if (!isr_accepts(level, next))
      return;
    if (next == read_at)
      return;
    buffer[write_at = next] = now;
  }
};

static bool rx_level(bool carrier_on) { return !carrier_on; }

// remote_base frame as tuya_rf captures it: the start gap, 24 bits of a
// fixed-code remote (base 250 us, zero = 1:3, one = 3:1), the last mark.
static std::vector<int32_t> capture_frame() {
  const char *code = "011001110101011000011000";
  std::vector<int32_t> f{-7750};
  for (const char *c = code; *c; c++) {
    if (*c == '1') {
      f.push_back(750);
      f.push_back(-250);
    } else {
      f.push_back(250);
      f.push_back(-750);
    }
  }
  f.pop_back();  // the last bit's space merges into the end gap
  return f;
}

// Transmit `frame`, receive it into a ring buffer starting at `start`, decode
// it as loop() does from the edge that starts the start gap to the edge that
// starts the end gap.
static std::vector<int32_t> round_trip(const std::vector<int32_t> &frame, uint32_t size, uint32_t start,
                                       int32_t *end_sign) {
  IsrModel isr(size, start);
  // Idle on a mark (level 0, as set_receiver() aligns the indexes), then the frame.
  uint32_t now = 1000;
  std::vector<uint32_t> edge_index;
  for (int32_t item : frame) {
    isr.edge(rx_level(tx_carrier_on(item)), now);
    edge_index.push_back(isr.write_at);
    now += static_cast<uint32_t>(std::abs(item));
  }
  isr.edge(rx_level(false), now);  // the end gap starts
  edge_index.push_back(isr.write_at);

  std::vector<int32_t> out;
  uint32_t read_at = edge_index.front();
  *end_sign = ring_to_timings(isr.buffer, size, read_at, edge_index.back(),
                              [&](int32_t t, uint32_t, uint32_t) { out.push_back(t); });
  CHECK(read_at == edge_index.back());
  return out;
}

int main() {
  // Transmit: positive keys the carrier.
  CHECK(tx_carrier_on(250));
  CHECK(!tx_carrier_on(-250));

  // Receive: the start gap ends on an even index and is a space.
  CHECK(rx_sign(2) == -1);
  CHECK(rx_sign(3) == 1);

  const std::vector<int32_t> frame = capture_frame();
  // An even start index means the last stored edge went to level 0 (a mark), as
  // set_receiver() aligns it. 62: the frame wraps around the 64-entry ring.
  for (uint32_t start : {0u, 62u}) {
    int32_t end_sign = 0;
    const std::vector<int32_t> got = round_trip(frame, 64, start, &end_sign);
    CHECK(got == frame);
    CHECK(!got.empty() && got.front() < 0);  // a capture starts with the (negative) gap
    CHECK(end_sign == -1);                   // the synthetic end pulse is a gap too
  }

  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("polarity: all checks passed\n");
  return 0;
}
