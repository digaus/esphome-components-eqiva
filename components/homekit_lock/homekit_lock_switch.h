#pragma once

#include "esphome/core/defines.h"
#ifdef USE_SWITCH

#include "esphome/components/switch/switch.h"

#include "homekit_lock.h"

namespace esphome::homekit_lock {

// A setting of the HomeKit lock that can be changed at runtime.
class SettingSwitch : public switch_::Switch, public Component, public Parented<HomeKitLock> {
 public:
  // Before the setup() of the HomeKit lock, which already needs the restored state (configuration number)
  float get_setup_priority() const override { return setup_priority::DATA; }
  void setup() override;
  void dump_config() override;

 protected:
  void write_state(bool state) override;
  virtual void apply_(bool state) = 0;
};

class EnabledSwitch : public SettingSwitch {
 protected:
  void apply_(bool state) override { this->parent_->set_enabled(state); }
};

class DoorSensorSwitch : public SettingSwitch {
 protected:
  void apply_(bool state) override { this->parent_->set_service_shown(SERVICE_DOOR_SENSOR, state); }
};

class DoorbellSwitch : public SettingSwitch {
 protected:
  void apply_(bool state) override { this->parent_->set_service_shown(SERVICE_DOORBELL, state); }
};

class PullLatchSwitch : public SettingSwitch {
 protected:
  void apply_(bool state) override { this->parent_->set_pull_latch(state); }
};

}  // namespace esphome::homekit_lock

#endif
