#pragma once

#include <cmath>
#include <cstdint>

// The measured values of an outlet in the units of Matter. No ESPHome and no Matter in here, so that it can be tested on
// the host: tests/matter_lock.
namespace outlet {

enum Meter : uint8_t { POWER, VOLTAGE, CURRENT, ENERGY, METER_COUNT };

// Kept as a number of steps, which fits into 32 bits also for the energy. So another thread can read it at any time.
static constexpr int32_t UNKNOWN = INT32_MIN;

struct Unit {
  float steps;       // per W, V, A or Wh
  int32_t matter;    // mW, mV, mA or mWh of one step
  int32_t minimum;   // in steps
  int32_t maximum;
};

// Power may be negative: something that feeds into the grid is plugged in.
static constexpr Unit UNITS[METER_COUNT] = {
    {10, 100, -40000, 40000},    // 0.1 W up to 4000 W
    {10, 100, 0, 3000},          // 0.1 V up to 300 V
    {100, 10, 0, 1600},          // 0.01 A up to 16 A
    {10, 100, 0, 2000000000},    // 0.1 Wh up to 200 MWh
};

// How often Matter hears of changes. Reading gives the newest value at any time.
static constexpr uint32_t POWER_INTERVAL_MS = 5000;    // also voltage and current
static constexpr uint32_t ENERGY_INTERVAL_MS = 60000;  // each time also an event, which pushes others out of the log

// `value` in W, V, A or Wh, NAN while it is not known
inline int32_t to_steps(Meter meter, float value) {
  if (!std::isfinite(value))
    return UNKNOWN;
  const Unit &unit = UNITS[meter];
  const float steps = roundf(value * unit.steps);
  if (steps <= static_cast<float>(unit.minimum))
    return unit.minimum;
  if (steps >= static_cast<float>(unit.maximum))
    return unit.maximum;
  return static_cast<int32_t>(steps);
}

inline int64_t to_matter(Meter meter, int32_t steps) { return static_cast<int64_t>(steps) * UNITS[meter].matter; }

}  // namespace outlet
