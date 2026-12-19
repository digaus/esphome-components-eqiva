#pragma once

#include <string>

// Relative include: resolves on the host (components/eqiva_access/../eqiva_key_ble) and in the
// ESPHome build (src/esphome/components/eqiva_access/../eqiva_key_ble).
#include "../eqiva_key_ble/eQ3_admin.h"

// Pure helpers of eqiva_access (no ESPHome includes, host-tested).
namespace esphome::eqiva_access {

// Does `week` allow minute `minute` (0..1439) of weekday `day` (0 = Monday)? Periods are
// [from, until): the end minute is exclusive.
bool allowedAt(const eq3admin::DayProgram week[eq3admin::DAYS], int day, int minute);

// Access key: 1-31 characters of A-Z a-z 0-9 _ . : @ - (no ';', '=' or spaces: they separate
// the sensor formats).
bool validKey(const std::string &key);

// For events and logs: every character outside the key alphabet becomes '?', cut to 31 characters.
// A valid key is returned unchanged.
std::string sanitizeKey(const std::string &key);

}  // namespace esphome::eqiva_access
