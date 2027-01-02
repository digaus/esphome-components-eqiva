#pragma once

#include "esphome/core/defines.h"
#if defined(USE_MATTER_LOCK_DOOR) || defined(USE_MATTER_LOCK_DOORBELL)
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#include "esphome/components/lock/lock.h"
#ifdef USE_MATTER_LOCK_DOOR_SHELLY
#include "esphome/components/shelly_dw/shelly_dw.h"
#endif
#if defined(USE_MATTER_LOCK_CONTACT_BATTERY) || defined(USE_MATTER_LOCK_OUTLET_METER)
#include "esphome/components/sensor/sensor.h"
#endif
#if defined(USE_MATTER_LOCK_SWITCH) || defined(USE_MATTER_LOCK_OUTLET)
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

#include "auto_relock.h"
#include "battery.h"
#include "doorbell.h"
#include "matter_node.h"
#include "outlet.h"
#include "pending.h"

namespace esphome::matter_lock {

// Matter DoorLock LockDoor / UnlockDoor -> lock entity, lock entity state -> LockState,
// door contact (optional) -> DoorState and, on an endpoint of its own that can be hidden, a contact sensor.
// Also locks by itself after AutoRelockTime, see auto_relock.h, and reports the batteries (optional) of the lock and of
// the door contact, see battery.h, and the presses of a doorbell button (optional), see doorbell.h.
// An outlet (optional), e.g. of the plug that the ESP is part of, with its measured values: on/off in both directions.
class MatterLock : public Component {
 public:
  void set_lock(lock::Lock *lock) { this->lock_ = lock; }
#ifdef USE_MATTER_LOCK_DOOR
  void set_door_sensor(binary_sensor::BinarySensor *sensor) { this->door_sensor_ = sensor; }
#endif
#ifdef USE_MATTER_LOCK_DOOR_SHELLY
  // Where door_sensor_ comes from: knows whether a report may have been missed
  void set_door_shelly(shelly_dw::ShellyDW *shelly) { this->door_shelly_ = shelly; }
#endif
#ifdef USE_MATTER_LOCK_CONTACT
  // Whether controllers see the contact endpoint. May be called before setup().
  void set_contact_enabled(bool enabled);
  bool apply_contact_enabled();  // false: the queue of the CHIP thread is full
#endif
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  void set_low_battery(text_sensor::TextSensor *sensor) { this->low_battery_ = sensor; }
#endif
#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
  // Whether the battery of the lock also has an estimated percentage. May be called before setup().
  void set_battery_percent(bool enabled);
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  void set_contact_battery(sensor::Sensor *sensor) { this->contact_battery_ = sensor; }
#endif
  // Called on the CHIP thread, inside esp_matter::start()
  void create_batteries();
#ifdef USE_MATTER_LOCK_DOORBELL
  void set_doorbell(binary_sensor::BinarySensor *button) { this->doorbell_ = button; }
  // As set_contact_enabled, for the doorbell endpoint
  void set_doorbell_enabled(bool enabled);
  bool apply_doorbell_enabled();
#endif
#ifdef USE_MATTER_LOCK_OUTLET
  void set_outlet(switch_::Switch *outlet) { this->outlet_ = outlet; }
  // A light instead of an outlet, for the apps. Later than in setup() it only works after a restart.
  void set_outlet_light(bool light) { matter_lock::set_outlet_light(light); }
  // Called on the CHIP thread when a controller switches the outlet
  void handle_outlet(bool on);
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
  void set_outlet_meter(outlet::Meter meter, sensor::Sensor *sensor) { this->outlet_meters_[meter] = sensor; }
#endif
  // Matter UnlockDoor: open() instead of unlock()
  void set_pull_latch(bool pull_latch) { this->pull_latch_ = pull_latch; }
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // Called on the CHIP thread by the DoorLock command hooks
  bool handle_command(uint16_t endpoint, bool lock);
  // To be called on the main loop before anything else unlocks or opens the lock: AutoRelockTime starts again, and a
  // countdown just ending cannot replace the command. Not needed for commands from Matter.
  void unlock_requested();
  // While this returns false, the automatic locking waits at the end of its countdown.
  void set_auto_relock_condition(bool (*condition)()) { this->auto_relock_condition_ = condition; }
  // Called on the CHIP thread when AutoRelockTime has been loaded or written
  void set_auto_relock_time(uint32_t seconds);

 protected:
  // All updates of Matter go through update_, on the main loop. hand_over_ queues one for the CHIP thread with its
  // current value and returns false if the queue is full; loop() then tries it again, see pending.h.
  void update_(pending::Item item);
  bool hand_over_(pending::Item item);
  void report_(lock::LockState state);
  void update_relock_();
  void loop_relock_();
  void handle_relock_(auto_relock::Change change);
#ifdef USE_MATTER_LOCK_DOOR
  void report_door_(optional<bool> open, bool send_event);
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  void report_doorbell_();
#endif

#ifdef USE_MATTER_LOCK_OUTLET_METER
  void report_meter_(outlet::Meter meter);
#endif

  lock::Lock *lock_{nullptr};
  pending::Updates pending_;  // main loop only
  uint8_t lock_state_{0};  // last one for LockState
  bool lock_automatic_{false};  // whether that was the automatic locking
  auto_relock::AutoRelock relock_;  // main loop only
  uint32_t auto_relock_time_{0};  // s, main loop only
  bool (*auto_relock_condition_)(){nullptr};
  bool auto_relock_waiting_{false};  // for the log
#ifdef USE_MATTER_LOCK_DOOR
  binary_sensor::BinarySensor *door_sensor_{nullptr};
  bool door_event_{false};  // whether DoorState is to be written with an event
#endif
#ifdef USE_MATTER_LOCK_DOOR_SHELLY
  shelly_dw::ShellyDW *door_shelly_{nullptr};
#endif
#ifdef USE_MATTER_LOCK_CONTACT
  bool contact_enabled_{true};  // without a switch: always
#endif
  // Last values handed over to Matter, see battery.h. UNKNOWN is also what the clusters start with.
#ifdef USE_MATTER_LOCK_LOW_BATTERY
  text_sensor::TextSensor *low_battery_{nullptr};
  uint8_t low_battery_reported_{battery::UNKNOWN};
#endif
#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
  bool battery_percent_{false};
  optional<bool> battery_percent_reported_{};  // battery_percent_ as last handed over, always together with the value
  uint32_t low_battery_time_{0};  // ms, of the last report
#endif
#ifdef USE_MATTER_LOCK_CONTACT_BATTERY
  sensor::Sensor *contact_battery_{nullptr};
  uint32_t contact_battery_time_{0};  // ms, of the last report
  bool contact_applied_{true};  // contact_enabled_ as last handed over; esp_matter starts with all endpoints enabled
  uint8_t contact_battery_reported_{battery::UNKNOWN};
#endif
#ifdef USE_MATTER_LOCK_DOORBELL
  binary_sensor::BinarySensor *doorbell_{nullptr};
  doorbell::Button doorbell_button_;  // main loop only
  bool doorbell_enabled_{true};  // without a switch: always
#endif
#ifdef USE_MATTER_LOCK_OUTLET
  switch_::Switch *outlet_{nullptr};
#endif
#ifdef USE_MATTER_LOCK_OUTLET_METER
  sensor::Sensor *outlet_meters_[outlet::METER_COUNT]{};
  uint8_t outlet_changed_{0};  // bits of the meters that Matter has not reported yet
#endif
  bool pull_latch_{false};
  bool started_{false};
};

#ifdef USE_MATTER_LOCK_SWITCH
// Restored in setup(), long before Matter starts (setup priority of MatterNode).
class MatterLockSwitch : public switch_::Switch, public Component, public Parented<MatterLock> {
 public:
  void setup() override { this->restore(false); }
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
};

#ifdef USE_MATTER_LOCK_CONTACT
class DoorSensorSwitch : public MatterLockSwitch {
 protected:
  void write_state(bool state) override {
    this->parent_->set_contact_enabled(state);
    this->publish_state(state);
  }
};
#endif

#ifdef USE_MATTER_LOCK_DOORBELL
class DoorbellSwitch : public MatterLockSwitch {
 protected:
  void write_state(bool state) override {
    this->parent_->set_doorbell_enabled(state);
    this->publish_state(state);
  }
};
#endif

class PullLatchSwitch : public MatterLockSwitch {
 protected:
  void write_state(bool state) override {
    this->parent_->set_pull_latch(state);
    this->publish_state(state);
  }
};

#ifdef USE_MATTER_LOCK_BATTERY_PERCENT
class BatteryPercentSwitch : public MatterLockSwitch {
 protected:
  void write_state(bool state) override {
    this->parent_->set_battery_percent(state);
    this->publish_state(state);
  }
};
#endif
#endif

}  // namespace esphome::matter_lock
