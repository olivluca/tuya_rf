#pragma once
// Sign conventions of tuya_rf, kept free of ESPHome includes so they can be
// tested on the host (tests/test_polarity.cpp).
//
// remote_base convention: a positive timing is a mark (carrier on), a negative
// one a space (carrier off). Both directions must follow it, or codes encoded
// by remote_base (rc_switch, ...) go out inverted and dumps do not decode.

#include <cstdint>

namespace esphome {
namespace tuya_rf {
namespace polarity {

/// Transmit: whether the carrier is on for one remote_base timing.
inline bool tx_carrier_on(int32_t item) { return item > 0; }

/// Receive ISR: the level it sees is the inverted pin. An edge to `level` is
/// stored at `next_index` only when the index parity matches the level (odd
/// index: edge to level 1, even index: edge to level 0).
inline bool isr_accepts(bool level, uint32_t next_index) { return level == (next_index % 2 != 0); }

/// Receive: the sign of the interval that ends at `index`. An even index ends a
/// level-1 interval, which is carrier off on this hardware (the start and end
/// "pulses" the filter keys on are the long gaps between frames): a space.
inline int32_t rx_sign(uint32_t index) { return index % 2 == 0 ? -1 : 1; }

/// Receive: hands the intervals between the edges at `read_at` and `end_at`
/// (ring buffer of edge times, `size` entries) to `push` as remote_base
/// timings. Leaves `read_at` at `end_at` and returns the sign of the interval
/// that follows, for the synthetic end pulse.
template<typename Buffer, typename Push>
int32_t ring_to_timings(const Buffer &buffer, uint32_t size, uint32_t &read_at, uint32_t end_at, Push push) {
  uint32_t prev = read_at;
  read_at = (read_at + 1) % size;
  int32_t sign = rx_sign(read_at);
  while (prev != end_at) {
    const int32_t delta = static_cast<int32_t>(buffer[read_at] - buffer[prev]);
    push(sign * delta, prev, read_at);
    prev = read_at;
    read_at = (read_at + 1) % size;
    sign = -sign;
  }
  read_at = (size + read_at - 1) % size;
  return sign;
}

}  // namespace polarity
}  // namespace tuya_rf
}  // namespace esphome
