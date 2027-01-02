#include "shelly_dw.h"
#include "shelly_dw_parse.h"
#include "esphome/core/log.h"

#include <cmath>
#include <cstdio>

#ifdef USE_ESP32

namespace esphome {
namespace shelly_dw {

static const char *const TAG = "shelly_dw";

static std::string macText(uint64_t a) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned) ((a >> 40) & 0xFF), (unsigned) ((a >> 32) & 0xFF),
           (unsigned) ((a >> 24) & 0xFF), (unsigned) ((a >> 16) & 0xFF), (unsigned) ((a >> 8) & 0xFF), (unsigned) (a & 0xFF));
  return buf;
}

void ShellyDW::set_address(uint64_t address) {
  if (address == this->address_) return;
  this->address_ = address;
  this->last_packet_id_ = -1;
  this->warned_encrypted_ = false;
  this->warned_unknown_ = false;
  // Another (or no) sensor: the old values no longer apply ("unknown" until its next frame).
  if (this->door_ != nullptr && this->door_->has_state()) this->door_->invalidate_state();
  if (this->battery_ != nullptr && this->battery_->has_state()) this->battery_->publish_state(NAN);
  if (this->rotation_ != nullptr && this->rotation_->has_state()) this->rotation_->publish_state(NAN);
}

void ShellyDW::set_mac_address(const std::string &text) {
  uint64_t address = 0;
  if (!shelly_dw_parse::parseMac(text, address)) {
    ESP_LOGE(TAG, "Invalid MAC address '%s' (expected AA:BB:CC:DD:EE:FF), keeping %s", text.c_str(),
             this->address_ ? macText(this->address_).c_str() : "none");
    return;
  }
  if (address != this->address_) {
    ESP_LOGI(TAG, "Door sensor MAC: %s", address ? macText(address).c_str() : "none");
  }
  this->set_address(address);
}

bool ShellyDW::scan_running_() const {
  return this->parent_->get_scanner_state() == esp32_ble_tracker::ScannerState::RUNNING;
}

// The tracker only stops the scan for a connect that it starts itself. eqiva_key_ble.connect and ble_client.connect
// start it directly, the tracker then goes on.
bool ShellyDW::scan_paused_() const {
  using esp32_ble_tracker::ClientState;
  if (this->parent_->get_scanner_state() == esp32_ble_tracker::ScannerState::STOPPING)
    return true;
  for (const auto *client : this->clients_) {
    const ClientState state = client->state();
    if (state == ClientState::DISCOVERED || state == ClientState::CONNECTING || state == ClientState::CONNECTED)
      return true;  // not ESTABLISHED yet
  }
  return false;
}

void ShellyDW::loop() {
  if (this->door_report_.scan(this->scan_running_(), this->scan_paused_(), millis()))
    ESP_LOGD(TAG, "A report of the door may have been missed, waiting for the next one");
}

void ShellyDW::door_reported_() {
  if (this->door_report_.report(this->scan_running_(), this->scan_paused_(), millis()))
    this->door_current_callback_.call();
}

void ShellyDW::dump_config() {
  ESP_LOGCONFIG(TAG, "Shelly BLU Door/Window:\n  MAC: %s", this->address_ ? macText(this->address_).c_str() : "none (set at runtime)");
  LOG_BINARY_SENSOR("  ", "Door", this->door_);
  LOG_SENSOR("  ", "Battery", this->battery_);
  LOG_SENSOR("  ", "Rotation", this->rotation_);
}

bool ShellyDW::parse_device(const esp32_ble_tracker::ESPBTDevice &device) {
  if (this->address_ == 0) return false;
  for (const auto &sd : device.get_service_datas()) {
    if (!sd.uuid.contains(0xD2, 0xFC)) continue;  // BTHome v2 (0xFCD2)
    const shelly_dw_parse::Frame f = shelly_dw_parse::parseFrame(sd.data.data(), sd.data.size());
    switch (shelly_dw_parse::judge(f, device.address_uint64(), this->address_, this->last_packet_id_)) {
      case shelly_dw_parse::Verdict::OTHER_DEVICE:
      case shelly_dw_parse::Verdict::INVALID:
        continue;
      case shelly_dw_parse::Verdict::ENCRYPTED:
        if (!this->warned_encrypted_) {
          ESP_LOGW(TAG, "%s sends encrypted BTHome: not supported, disable encryption in the Shelly app",
                   macText(this->address_).c_str());
          this->warned_encrypted_ = true;
        }
        return true;
      case shelly_dw_parse::Verdict::DUPLICATE:  // the Shelly repeats each frame
        if (f.window >= 0) this->door_reported_();
        return true;
      case shelly_dw_parse::Verdict::PUBLISH:
        break;
    }
    if (f.unknown_id >= 0 && !this->warned_unknown_) {
      ESP_LOGW(TAG, "Unknown BTHome object 0x%02X, the rest of the frame is ignored", f.unknown_id);
      this->warned_unknown_ = true;
    }
    char rot[12] = "none";
    if (f.has_rotation) snprintf(rot, sizeof(rot), "%.1f", f.rotation * 0.1f);
    ESP_LOGD(TAG, "Packet %d: window %d, battery %d, rotation %s", f.packet_id, f.window, f.battery, rot);
    if (f.window >= 0 && this->door_ != nullptr) this->door_->publish_state(f.window == 1);
    if (f.battery >= 0 && this->battery_ != nullptr) this->battery_->publish_state(f.battery);
    if (f.has_rotation && this->rotation_ != nullptr) this->rotation_->publish_state(f.rotation * 0.1f);
    if (f.window >= 0) this->door_reported_();
    return true;
  }
  return false;
}

}  // namespace shelly_dw
}  // namespace esphome

#endif
