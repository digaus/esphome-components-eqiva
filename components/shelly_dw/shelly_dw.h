#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

#include "door_report.h"

#include <vector>

#ifdef USE_ESP32

namespace esphome {
namespace shelly_dw {

// Shelly BLU Door/Window: unencrypted BTHome v2 advertisements of one MAC (settable at runtime).
class ShellyDW : public Component, public esp32_ble_tracker::ESPBTDeviceListener {
 public:
  void set_address(uint64_t address);
  void set_mac_address(const std::string &text);  // "AA:BB:CC:DD:EE:FF", "" = none
  void set_door(binary_sensor::BinarySensor *door) { this->door_ = door; }
  void set_battery(sensor::Sensor *battery) { this->battery_ = battery; }
  void set_rotation(sensor::Sensor *rotation) { this->rotation_ = rotation; }
  // Any device the ESP connects to, see scan_paused_()
  void add_client(esp32_ble_tracker::ESPBTClient *client) { this->clients_.push_back(client); }
  void loop() override;
  void dump_config() override;
  // False while a report of the door may have been missed, see door_report.h
  bool door_current() const { return this->door_report_.current(); }
  // Called when door_current() becomes true again, after the state of the door has been published.
  template<typename F> void add_on_door_current_callback(F &&callback) {
    this->door_current_callback_.add(std::forward<F>(callback));
  }
  bool parse_device(const esp32_ble_tracker::ESPBTDevice &device) override;

 protected:
  void door_reported_();
  bool scan_running_() const;
  bool scan_paused_() const;

  uint64_t address_{0};
  int last_packet_id_{-1};
  bool warned_encrypted_{false};
  bool warned_unknown_{false};
  binary_sensor::BinarySensor *door_{nullptr};
  sensor::Sensor *battery_{nullptr};
  sensor::Sensor *rotation_{nullptr};
  std::vector<esp32_ble_tracker::ESPBTClient *> clients_;
  shelly_dw_report::DoorReport door_report_;
  LazyCallbackManager<void()> door_current_callback_;
};

template<typename... Ts> class SetMacAddressAction : public Action<Ts...>, public Parented<ShellyDW> {
 public:
  TEMPLATABLE_VALUE(std::string, mac_address)
  void play(const Ts &...x) override { this->parent_->set_mac_address(this->mac_address_.value(x...)); }
};

}  // namespace shelly_dw
}  // namespace esphome

#endif
