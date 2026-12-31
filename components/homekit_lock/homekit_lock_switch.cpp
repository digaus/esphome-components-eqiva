#include "homekit_lock_switch.h"
#ifdef USE_SWITCH

#include "esphome/core/log.h"

namespace esphome::homekit_lock {

static const char *const TAG = "homekit_lock.switch";

void SettingSwitch::setup() { this->control(this->get_initial_state_with_restore_mode().value_or(false)); }

void SettingSwitch::dump_config() { LOG_SWITCH("", "HomeKit Lock Switch", this); }

void SettingSwitch::write_state(bool state) {
  // Published first: applying the setting may write the preferences to the flash, together with this state
  this->publish_state(state);
  this->apply_(state);
}

}  // namespace esphome::homekit_lock

#endif
