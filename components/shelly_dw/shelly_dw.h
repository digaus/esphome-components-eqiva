#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"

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
  void dump_config() override;
  bool parse_device(const esp32_ble_tracker::ESPBTDevice &device) override;

 protected:
  uint64_t address_{0};
  int last_packet_id_{-1};
  bool warned_encrypted_{false};
  bool warned_unknown_{false};
  binary_sensor::BinarySensor *door_{nullptr};
  sensor::Sensor *battery_{nullptr};
  sensor::Sensor *rotation_{nullptr};
};

template<typename... Ts> class SetMacAddressAction : public Action<Ts...>, public Parented<ShellyDW> {
 public:
  TEMPLATABLE_VALUE(std::string, mac_address)
  void play(const Ts &...x) override { this->parent_->set_mac_address(this->mac_address_.value(x...)); }
};

}  // namespace shelly_dw
}  // namespace esphome

#endif
