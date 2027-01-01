#pragma once

#include <cmath>
#include <cstdint>
#include <string>

// What the Matter Power Source cluster (0x002F, core spec 11.7) says about a battery. No ESPHome and no Matter in here,
// so that it can be tested on the host: tests/matter_lock.
//
// A battery is one byte, which fits into the context of the work for the CHIP thread:
//   0 ... 200      remaining charge in half percent, the unit of BatPercentRemaining
//   FLAG_LOW       low, and FLAG_NOT_LOW: not low; there is no percentage
//   UNKNOWN        no value (yet)
namespace battery {

static constexpr uint8_t UNKNOWN = 0xFF;
static constexpr uint8_t FLAG_NOT_LOW = 0xFE;
static constexpr uint8_t FLAG_LOW = 0xFD;
static constexpr uint8_t FULL = 200;

// A battery with a percentage is low from here on down.
static constexpr uint8_t LOW_PERCENT = 20;
// What a low battery without a percentage is estimated as: 10 %
static constexpr uint8_t ESTIMATE_LOW = 20;
// BatPercentRemaining must not be reported more often, except from and to null (11.7.7.13).
static constexpr uint32_t REPORT_INTERVAL_MS = 10000;

// low_battery of eqiva_key_ble: "true", "false", and empty before the first status of the lock
inline uint8_t from_text(const std::string &low) {
  if (low == "true")
    return FLAG_LOW;
  return low == "false" ? FLAG_NOT_LOW : UNKNOWN;
}

// For apps that only understand a percentage: if `enabled`, 100 % instead of not low and 10 % instead of low. This is
// an estimate, the lock does not measure it. Unknown stays unknown.
inline uint8_t estimate_percent(uint8_t value, bool enabled) {
  if (!enabled || (value != FLAG_LOW && value != FLAG_NOT_LOW))
    return value;
  return value == FLAG_LOW ? ESTIMATE_LOW : FULL;
}

// NAN and everything else that is not a percentage: unknown, not empty
inline uint8_t from_percent(float percent) {
  if (!(percent >= 0.0f && percent <= 100.0f))
    return UNKNOWN;
  return static_cast<uint8_t>(std::lround(percent * 2.0f));
}

inline bool has_percent(uint8_t value) { return value <= FULL; }

inline bool is_low(uint8_t value) { return value == FLAG_LOW || value <= LOW_PERCENT * 2; }

// How long `value` still has to wait if `last` was reported `elapsed` ms ago
inline uint32_t report_delay(uint8_t last, uint8_t value, uint32_t elapsed) {
  if (!has_percent(last) || !has_percent(value) || elapsed >= REPORT_INTERVAL_MS)
    return 0;
  return REPORT_INTERVAL_MS - elapsed;
}

}  // namespace battery
