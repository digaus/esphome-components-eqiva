#pragma once

#include "esphome/core/defines.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#include "esphome/core/automation.h"
#include "esphome/core/component.h"

#include <cstdint>
#include <string>

// Based on esphome-matter (https://github.com/DavidvtWout/esphome-matter), Apache License 2.0, see LICENSE-APACHE-2.0.
// Changed: reduced to one door lock over Wi-Fi or Ethernet, with the endpoints below.

namespace esphome::matter_lock {

// Fixed: apps recognize an endpoint by its number, so it must not depend on which options are used
static constexpr uint16_t ENDPOINT_LOCK = 1;
static constexpr uint16_t ENDPOINT_CONTACT = 2;
static constexpr uint16_t ENDPOINT_DOORBELL = 3;
static constexpr uint16_t ENDPOINT_OUTLET = 4;
static constexpr uint16_t ENDPOINT_METER = 5;   // the measured values of the outlet
static constexpr uint16_t ENDPOINT_LIGHT = 6;   // the outlet, if it is to be a light

#ifdef USE_MATTER_LOCK_OUTLET
// Where the outlet is: ENDPOINT_OUTLET or ENDPOINT_LIGHT. Decided when Matter starts.
uint16_t outlet_endpoint();
void set_outlet_light(bool light);
#endif

// The Matter device (node): creates the endpoints, starts the SDK and handles pairing. What happens on the endpoints is
// the job of MatterLock.
class MatterNode : public Component {
 public:
#ifdef USE_BINARY_SENSOR
  void set_commissioning_window_sensor(binary_sensor::BinarySensor *sensor) { this->window_sensor_ = sensor; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_qr_code_sensor(text_sensor::TextSensor *sensor) { this->qr_code_sensor_ = sensor; }
  void set_pairing_code_sensor(text_sensor::TextSensor *sensor) { this->pairing_code_sensor_ = sensor; }
#endif
  void setup() override;
  void dump_config() override;
  // After Wi-Fi, Ethernet and mDNS of ESPHome, which Matter shares
  float get_setup_priority() const override { return setup_priority::AFTER_CONNECTION - 5.0f; }

  void factory_reset();
  void open_commissioning_window();

  // Called on the CHIP thread
  void on_window_change();
  void on_fabric_change();

 protected:
  void publish_window_();

  std::string qr_code_;
  std::string pairing_code_;  // as 0000-000-0000
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *window_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *qr_code_sensor_{nullptr};
  text_sensor::TextSensor *pairing_code_sensor_{nullptr};
#endif
};

template<typename... Ts> class FactoryResetAction : public Action<Ts...>, public Parented<MatterNode> {
 public:
  void play(const Ts &...x) override { this->parent_->factory_reset(); }
};

template<typename... Ts> class OpenCommissioningWindowAction : public Action<Ts...>, public Parented<MatterNode> {
 public:
  void play(const Ts &...x) override { this->parent_->open_commissioning_window(); }
};

}  // namespace esphome::matter_lock
