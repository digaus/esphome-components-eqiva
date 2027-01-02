#pragma once

#include "esphome/core/defines.h"
#ifdef USE_MATTER_LOCK_OUTLET_METER

#include "outlet.h"

#include <esp_matter.h>

namespace esphome::matter_lock {

// The measured values of the outlet as an electrical sensor: a device type of its own, here on an endpoint of its own, as
// plugs on the market have it.

// Main loop, before the endpoint is created: this value exists.
void enable_meter(outlet::Meter meter);
// Main loop: the value that Matter reads from now on. Returns false if it is not new.
bool set_meter(outlet::Meter meter, int32_t steps);

esp_err_t add_meters(esp_matter::endpoint_t *endpoint);

// CHIP thread: tell the controllers. context = endpoint << 8 | bits of the changed meters
void report_power(intptr_t context);
void report_energy(intptr_t context);

}  // namespace esphome::matter_lock
#endif
