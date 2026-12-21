#pragma once
// Timing helpers of tuya_rf, free of ESPHome includes so they can be tested on
// the host (tests/test_timing.cpp).

#include <cstdint>

namespace esphome {
namespace tuya_rf {
namespace timing {

/// Whether `target` (a micros() value) has been reached at `now`. Correct across
/// the wrap of the 32-bit microsecond counter (every 2^32 us, about 71.6 min), as
/// long as the two are less than 2^31 us apart.
inline bool time_reached(uint32_t now, uint32_t target) { return static_cast<int32_t>(target - now) <= 0; }

}  // namespace timing
}  // namespace tuya_rf
}  // namespace esphome
