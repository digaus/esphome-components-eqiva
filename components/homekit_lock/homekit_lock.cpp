#include "homekit_lock.h"

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include <sodium.h>
#ifdef USE_ESP32
#include <mdns.h>
#endif

#include "esphome/components/json/json_util.h"
#include "esphome/components/network/util.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::homekit_lock {

static const char *const TAG = "homekit_lock";

static constexpr size_t FRAME_MAX = 1024;  // plain text per encrypted frame
static constexpr size_t RX_MAX = 4096;
static constexpr uint8_t MAX_FAILED_ATTEMPTS = 100;
static constexpr uint8_t CATEGORY_DOOR_LOCK = 6;
static constexpr uint32_t UNVERIFIED_TIMEOUT_MS = 5 * 60 * 1000;  // includes typing the setup code
static constexpr float DOOR_BATTERY_LOW = 20.0f;                  // %, up to this level the battery is low

// Instance ids. They must never change for an existing characteristic.
static constexpr uint32_t IID_IDENTIFY = 2;
static constexpr uint32_t IID_MANUFACTURER = 3;
static constexpr uint32_t IID_MODEL = 4;
static constexpr uint32_t IID_NAME = 5;
static constexpr uint32_t IID_SERIAL_NUMBER = 6;
static constexpr uint32_t IID_FIRMWARE = 7;
static constexpr uint32_t IID_PROTOCOL_VERSION = 11;
static constexpr uint32_t IID_CONTACT_STATE = 16;
static constexpr uint32_t IID_CONTACT_FAULT = 17;
static constexpr uint32_t IID_CONTACT_LOW_BATTERY = 18;
static constexpr uint32_t IID_CURRENT_STATE = 21;
static constexpr uint32_t IID_TARGET_STATE = 22;
static constexpr uint32_t IID_LOCK_NAME = 23;
static constexpr uint32_t IID_LOW_BATTERY = 26;
static constexpr uint32_t IID_DOORBELL = 29;
// An instance ID must never get another meaning, so every OutletType has a block of its own: the service, and behind it
static constexpr uint32_t IID_OUTLET = 32;
static constexpr uint32_t OUTLET_ON = 1;
static constexpr uint32_t OUTLET_IN_USE = 2;
static constexpr uint32_t OUTLET_NAME = 3;
static constexpr uint32_t OUTLET_METERS = 4;  // and the following, one per OutletMeter
static constexpr uint32_t OUTLET_BLOCK = OUTLET_METERS + METER_COUNT;
static_assert(IID_OUTLET + OUTLET_TYPE_COUNT * OUTLET_BLOCK <= 64);  // Session::subscriptions

// HAP status codes
static constexpr int HAP_OK = 0;
static constexpr int HAP_READ_ONLY = -70404;
static constexpr int HAP_WRITE_ONLY = -70405;
static constexpr int HAP_NO_NOTIFICATION = -70406;
static constexpr int HAP_NOT_FOUND = -70409;
static constexpr int HAP_INVALID_VALUE = -70410;

// TLV errors and methods
static constexpr uint8_t ERROR_UNKNOWN = 1;
static constexpr uint8_t ERROR_AUTHENTICATION = 2;
static constexpr uint8_t ERROR_MAX_PEERS = 4;
static constexpr uint8_t ERROR_MAX_TRIES = 5;
static constexpr uint8_t ERROR_UNAVAILABLE = 6;
static constexpr uint8_t ERROR_BUSY = 7;
static constexpr int METHOD_ADD_PAIRING = 3;
static constexpr int METHOD_REMOVE_PAIRING = 4;
static constexpr int METHOD_LIST_PAIRINGS = 5;

#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
// HomeKit itself has no electrical values. These are the ones that Eve has invented for its own plugs; several apps show
// them, Apple Home does not.
struct MeterType {
  const char *type;
  int decimals;
  float max;
};
static constexpr MeterType METERS[METER_COUNT] = {
    {"E863F10D-079E-48FF-8F27-9C2605A29F52", 1, 12000},   // power in W
    {"E863F10C-079E-48FF-8F27-9C2605A29F52", 2, 100000},  // energy in kWh
    {"E863F10A-079E-48FF-8F27-9C2605A29F52", 1, 380},     // voltage in V
    {"E863F126-079E-48FF-8F27-9C2605A29F52", 2, 48},      // current in A
};
static constexpr uint32_t METER_EVENT_INTERVAL_MS = 5000;
static constexpr float IN_USE_W = 1.0f;      // something is plugged in and switched on from this power on ...
static constexpr float NOT_IN_USE_W = 0.5f;  // ... until it falls below this one
#endif

static const char *const JSON_TYPE = "application/hap+json";
static const char *const TLV_TYPE = "application/pairing+tlv8";

static void append(std::string &out, const void *data, size_t len) { out.append(static_cast<const char *>(data), len); }

static std::string __attribute__((format(printf, 1, 2))) format(const char *fmt, ...) {
  va_list args, copy;
  va_start(args, fmt);
  va_copy(copy, args);
  std::string out(std::max(vsnprintf(nullptr, 0, fmt, copy), 0), '\0');
  va_end(copy);
  vsnprintf(out.data(), out.size() + 1, fmt, args);
  va_end(args);
  return out;
}

static const uint8_t *nonce(const char *text) { return reinterpret_cast<const uint8_t *>(text); }

static std::string tlv_error(uint8_t state, uint8_t error) {
  std::string out;
  tlv_add(out, TLV_STATE, state);
  tlv_add(out, TLV_ERROR, error);
  return out;
}

// --- Setup and storage -------------------------------------------------------------------------------

void HomeKitLock::setup() {
  // No sodium_init(): it opens /dev/urandom, which an ESP does not have, and aborts. ESPHome's own use of libsodium
  // does without it as well; what is used here needs no initialisation, and random numbers come from random_bytes().
  this->identity_pref_ = global_preferences->make_preference<Identity>(fnv1_hash("homekit_lock_identity"), true);
  if (!this->identity_pref_.load(&this->identity_))
    this->create_identity_();
  this->pairings_list_.resize(MAX_PAIRINGS);
  for (size_t i = 0; i < MAX_PAIRINGS; i++) {
    this->pairing_prefs_[i] = global_preferences->make_preference<Pairing>(fnv1_hash("homekit_lock_pairing") + i, true);
    Pairing p;
    if (this->pairing_prefs_[i].load(&p) && p.id_len <= CONTROLLER_ID_MAX)
      this->pairings_list_[i] = p;
  }

  // The database changes with the configuration and the switches of the optional services only; the values in it are
  // left out of the hash by building it before the first state.
  this->config_pref_ = global_preferences->make_preference<ConfigNumber>(fnv1_hash("homekit_lock_config"), true);
  if (!this->config_pref_.load(&this->config_))
    this->config_ = {};
  // All variants now, for set_service_shown() and set_outlet_type()
  const uint8_t hidden = this->hidden_services_;
#ifdef USE_HOMEKIT_LOCK_OUTLET
  const OutletType type = this->outlet_type_;
#endif
  for (uint8_t i = 0; i < std::size(this->database_hashes_); i++) {
#ifdef USE_HOMEKIT_LOCK_OUTLET
    this->outlet_type_ = static_cast<OutletType>(i);
#endif
    for (uint8_t variant = 0; variant < SERVICE_COMBINATIONS; variant++) {
      this->hidden_services_ = variant;
      this->database_hashes_[i][variant] = fnv1_hash(this->accessories_json_().c_str());
    }
  }
#ifdef USE_HOMEKIT_LOCK_OUTLET
  this->outlet_type_ = type;
#endif
  this->hidden_services_ = hidden;
  this->update_config_number_(this->database_hash_());

  this->update_setup_code_();

  this->lock_->add_on_state_callback([this](lock::LockState state) { this->on_lock_state_(state); });
  this->on_lock_state_(this->lock_->state);
#ifdef USE_HOMEKIT_LOCK_BATTERY
  this->low_battery_->add_on_state_callback([this](const std::string &state) {
    const bool low = state == "true";
    if (low == this->battery_is_low_)
      return;
    this->battery_is_low_ = low;
    this->notify_(IID_LOW_BATTERY);
  });
#endif
#ifdef USE_HOMEKIT_LOCK_DOORBELL
  // Only a change from OFF to ON is a press, not the first state after a restart or after "unknown".
  this->doorbell_->add_full_state_callback([this](optional<bool> previous, optional<bool> pressed) {
    if (previous.value_or(true) || !pressed.value_or(false))
      return;
    ESP_LOGD(TAG, "Doorbell");
    this->notify_(IID_DOORBELL);
  });
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
  // The full state callback also reports that the state is not known any more.
  this->door_sensor_->add_full_state_callback(
      [this](optional<bool> /* previous */, optional<bool> open) { this->on_door_state_(open); });
  if (this->door_sensor_->has_state())
    this->on_door_state_(this->door_sensor_->state);
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
  this->door_battery_->add_on_state_callback([this](float level) { this->on_door_battery_(level); });
  this->on_door_battery_(this->door_battery_->state);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET
  this->outlet_->add_on_state_callback([this](bool on) { this->on_outlet_state_(on); });
  this->on_outlet_state_(this->outlet_->state);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  for (uint8_t i = 0; i < METER_COUNT; i++) {
    const auto meter = static_cast<OutletMeter>(i);
    sensor::Sensor *sensor = this->outlet_meters_[i].sensor;
    if (sensor == nullptr)
      continue;
    sensor->add_on_state_callback([this, meter](float value) { this->on_outlet_meter_(meter, value); });
    this->on_outlet_meter_(meter, sensor->state);
  }
#endif
}

// `hash` of the accessory database: a different one than last time gets the next configuration number.
void HomeKitLock::update_config_number_(uint32_t hash) {
  if (this->config_.number != 0 && this->config_.hash == hash)
    return;
  this->config_.hash = hash;
  this->config_.number = this->config_.number % 65535 + 1;
  this->config_pref_.save(&this->config_);
  global_preferences->sync();  // at once: a number that was announced must not be used again for another database
}

void HomeKitLock::create_identity_() {
  random_bytes(this->identity_.seed, sizeof(this->identity_.seed));
  random_bytes(this->identity_.device_id, sizeof(this->identity_.device_id));
  ed25519_public_key(this->identity_.public_key, this->identity_.seed);
  this->identity_pref_.save(&this->identity_);
  global_preferences->sync();
}

void HomeKitLock::save_pairing_(size_t slot) {
  this->pairing_prefs_[slot].save(&this->pairings_list_[slot]);
  global_preferences->sync();
}

void HomeKitLock::clear_pairings_() {
  for (size_t i = 0; i < MAX_PAIRINGS; i++) {
    if (this->pairings_list_[i].id_len == 0)
      continue;
    this->pairings_list_[i] = Pairing{};
    this->pairing_prefs_[i].save(&this->pairings_list_[i]);
  }
  global_preferences->sync();
  for (auto &s : this->sessions_) {
    if (s->secure)
      s->close = true;
  }
}

void HomeKitLock::reset_pairings() {
  ESP_LOGW(TAG, "Resetting HomeKit pairings");
  this->clear_pairings_();
  this->create_identity_();
  this->failed_attempts_ = 0;
  this->update_setup_code_();
  this->update_mdns_();
}

// --- Setup code --------------------------------------------------------------------------------------

// After every change between paired and unpaired. A generated code is only kept in RAM and works for one pairing.
void HomeKitLock::update_setup_code_() {
  const bool paired = this->is_paired();
  const bool open = this->enabled_ && !paired;  // somebody may pair
  // A pairing that is still running (reset or restart in the middle of it) belongs to the old code
  this->srp_ = nullptr;
  this->srp_owner_ = nullptr;
  if (this->srp_parameters_ == nullptr) {
    this->generated_ = nullptr;
    this->setup_code_ = 0;
    // Below 2^32 - 2^32 % 10^8, so that all codes are equally likely; without the trivial codes Apple refuses
    while (open && (this->setup_code_ % 11111111 == 0 || this->setup_code_ == 12345678 ||
                    this->setup_code_ == 87654321)) {
      uint32_t value;
      random_bytes(reinterpret_cast<uint8_t *>(&value), sizeof(value));
      this->setup_code_ = value < 4200000000UL ? value % 100000000UL : 0;
    }
    if (open)
      ESP_LOGI(TAG, "Setup code: %s", this->setup_code_text_().c_str());
  }
#ifdef USE_HOMEKIT_LOCK_SETUP_SENSOR
  if (this->setup_code_sensor_ != nullptr)
    this->setup_code_sensor_->publish_state(open ? this->setup_code_text_() : paired && this->enabled_ ? "PAIRED" : "");
  if (this->setup_uri_sensor_ != nullptr)
    this->setup_uri_sensor_->publish_state(open ? this->setup_uri_() : paired && this->enabled_ ? "PAIRED" : "");
#endif
}

std::string HomeKitLock::setup_code_text_() const {
  const uint32_t code = this->setup_code_;
  return format("%03" PRIu32 "-%02" PRIu32 "-%03" PRIu32, code / 100000, code / 1000 % 100, code % 1000);
}

// Identifies the accessory in the QR code; fixed for one identity.
std::string HomeKitLock::setup_id_() const {
  uint8_t hash[64];
  crypto_hash_sha512(hash, this->identity_.public_key, KEY_SIZE);
  std::string id;
  for (int i = 0; i < 4; i++) {
    const uint8_t digit = hash[i] % 36;
    id.push_back(digit < 10 ? '0' + digit : 'A' + digit - 10);
  }
  return id;
}

// mDNS "sh": lets the iPhone find the accessory of a scanned QR code.
std::string HomeKitLock::setup_hash_() const {
  const std::string text = this->setup_id_() + this->device_id_();
  uint8_t hash[64];
  crypto_hash_sha512(hash, reinterpret_cast<const uint8_t *>(text.data()), text.size());
  // Base64 of the first 4 bytes
  static const char *const DIGITS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const uint64_t bits = (uint64_t(hash[0]) << 24 | hash[1] << 16 | hash[2] << 8 | hash[3]) << 4;
  std::string out;
  for (int shift = 30; shift >= 0; shift -= 6)
    out.push_back(DIGITS[bits >> shift & 0x3F]);
  return out + "==";
}

// Content of the HomeKit QR code: category, "supports IP" and the setup code in base 36, then the setup id.
std::string HomeKitLock::setup_uri_() const {
  uint64_t value = uint64_t(CATEGORY_DOOR_LOCK) << 31 | uint64_t(1) << 28 | this->setup_code_;
  std::string digits(9, '0');
  for (size_t i = digits.size(); i-- > 0; value /= 36) {
    const uint8_t digit = value % 36;
    digits[i] = digit < 10 ? '0' + digit : 'A' + digit - 10;
  }
  return "X-HM://" + digits + this->setup_id_();
}

bool HomeKitLock::is_paired() const {
  return std::any_of(this->pairings_list_.begin(), this->pairings_list_.end(),
                     [](const Pairing &p) { return p.id_len != 0; });
}

Pairing *HomeKitLock::find_pairing_(const std::string &id) {
  for (auto &p : this->pairings_list_) {
    if (p.id_len != 0 && p.name() == id)
      return &p;
  }
  return nullptr;
}

std::string HomeKitLock::device_id_() const {
  char buf[18];
  const uint8_t *d = this->identity_.device_id;
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", d[0], d[1], d[2], d[3], d[4], d[5]);
  return buf;
}

void HomeKitLock::dump_config() {
  ESP_LOGCONFIG(TAG,
                "HomeKit Lock:\n"
                "  Enabled: %s\n"
                "  Name: %s\n"
                "  Port: %u\n"
                "  Device ID: %s\n"
                "  Paired: %s\n"
                "  Unlock also opens: %s\n"
                "  Configuration number: %" PRIu32,
                YESNO(this->enabled_), this->name_, this->port_, this->device_id_().c_str(), YESNO(this->is_paired()),
                YESNO(this->open_on_unlock_ || this->pull_latch_), this->config_.number);
#ifdef USE_HOMEKIT_LOCK_DOORBELL
  LOG_BINARY_SENSOR("  ", "Doorbell", this->doorbell_);
  ESP_LOGCONFIG(TAG, "    Shown: %s", YESNO((this->hidden_services_ & SERVICE_DOORBELL) == 0));
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
  LOG_BINARY_SENSOR("  ", "Door Sensor", this->door_sensor_);
  ESP_LOGCONFIG(TAG, "    Shown: %s", YESNO((this->hidden_services_ & SERVICE_DOOR_SENSOR) == 0));
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
  LOG_SENSOR("  ", "Door Sensor Battery", this->door_battery_);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET
  LOG_SWITCH("  ", "Outlet", this->outlet_);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  LOG_SENSOR("  ", "Outlet Power", this->outlet_meters_[METER_POWER].sensor);
  LOG_SENSOR("  ", "Outlet Energy", this->outlet_meters_[METER_ENERGY].sensor);
  LOG_SENSOR("  ", "Outlet Voltage", this->outlet_meters_[METER_VOLTAGE].sensor);
  LOG_SENSOR("  ", "Outlet Current", this->outlet_meters_[METER_CURRENT].sensor);
#endif
}

void HomeKitLock::on_shutdown() {
  this->sessions_.clear();
  this->server_ = nullptr;
}

// --- Lock state --------------------------------------------------------------------------------------

void HomeKitLock::on_lock_state_(lock::LockState state) {
  switch (state) {
    case lock::LOCK_STATE_LOCKED:
      this->set_states_(1, 1);
      break;
    case lock::LOCK_STATE_UNLOCKED:
    case lock::LOCK_STATE_OPEN:
      this->set_states_(0, 0);
      break;
    case lock::LOCK_STATE_JAMMED:
      this->set_states_(2, this->target_);
      break;
    case lock::LOCK_STATE_LOCKING:
      this->set_states_(this->current_, 1);
      break;
    case lock::LOCK_STATE_UNLOCKING:
    case lock::LOCK_STATE_OPENING:
      this->set_states_(this->current_, 0);
      break;
    default:
      this->set_states_(3, this->target_);
      break;
  }
}

void HomeKitLock::set_states_(uint8_t current, uint8_t target) {
  const bool target_changed = target != this->target_;
  const bool current_changed = current != this->current_;
  this->target_ = target;
  this->current_ = current;
  if (current == target)
    this->pending_ = false;
  if (target_changed)
    this->notify_(IID_TARGET_STATE);
  if (current_changed)
    this->notify_(IID_CURRENT_STATE);
}

#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
void HomeKitLock::on_door_state_(optional<bool> open) {
  // Unknown counts as open: a wrong "closed" could lock an open door
  const bool contact_changed = open.value_or(true) != this->door_open_.value_or(true);
  const bool fault_changed = open.has_value() != this->door_open_.has_value();
  this->door_open_ = open;
  if (fault_changed)
    this->notify_(IID_CONTACT_FAULT);
  if (contact_changed)
    this->notify_(IID_CONTACT_STATE);
}
#endif

#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
void HomeKitLock::on_door_battery_(float level) {
  const bool low = level <= DOOR_BATTERY_LOW;  // false for NAN: not known is not low
  if (low == this->door_battery_is_low_)
    return;
  this->door_battery_is_low_ = low;
  this->notify_(IID_CONTACT_LOW_BATTERY);
}
#endif

#ifdef USE_HOMEKIT_LOCK_OUTLET
void HomeKitLock::on_outlet_state_(bool on, const Session *except) {
  if (on != this->outlet_on_) {
    this->outlet_on_ = on;
    this->notify_(this->outlet_iid_(OUTLET_ON), except);
  }
  bool in_use = on;
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  const Meter &power = this->outlet_meters_[METER_POWER];
  if (power.sensor != nullptr)
    in_use = on && power.value >= (this->outlet_in_use_ ? NOT_IN_USE_W : IN_USE_W);
#endif
  if (in_use != this->outlet_in_use_) {
    this->outlet_in_use_ = in_use;
    this->notify_(this->outlet_iid_(OUTLET_IN_USE));
  }
}
#endif

#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
void HomeKitLock::on_outlet_meter_(OutletMeter meter, float value) {
  if (!std::isfinite(value))
    return;  // no measurement: the last one stays
  Meter &m = this->outlet_meters_[meter];
  if (meter == METER_ENERGY && m.sensor->get_unit_of_measurement_ref() != "kWh")
    value /= 1000.0f;
  const float scale = pow10_int(METERS[meter].decimals);
  value = roundf(clamp(value, 0.0f, METERS[meter].max) * scale) / scale;
  if (value == m.value)
    return;
  m.value = value;
  if (meter == METER_POWER)
    this->on_outlet_state_(this->outlet_on_);
  // The values change all the time: their events are collected
  if (std::none_of(this->outlet_meters_, this->outlet_meters_ + METER_COUNT, [](const Meter &x) { return x.changed; })) {
    this->set_timeout("outlet_meters", METER_EVENT_INTERVAL_MS, [this]() {
      for (uint8_t i = 0; i < METER_COUNT; i++) {
        if (!this->outlet_meters_[i].changed)
          continue;
        this->outlet_meters_[i].changed = false;
        this->notify_(this->outlet_iid_(OUTLET_METERS + i));
      }
    });
  }
  m.changed = true;
}
#endif

void HomeKitLock::set_enabled(bool enabled) {
  if (enabled == this->enabled_)
    return;
  this->enabled_ = enabled;
  if (this->config_.number == 0)
    return;  // setup() follows
  this->restart_requested_ = true;  // the loop does the rest: this may come from one of the connections it is working on
}

void HomeKitLock::set_service_shown(OptionalService service, bool shown) {
  const uint8_t hidden = shown ? this->hidden_services_ & ~service : this->hidden_services_ | service;
  if (hidden == this->hidden_services_)
    return;
  this->hidden_services_ = hidden;
  if (this->config_.number == 0)
    return;  // setup() follows
  // The subscriptions stay: after a quick off and on a controller may not notice that it had to subscribe again
  this->announce_database_();
  ESP_LOGI(TAG, "%s %s, configuration number %" PRIu32, service == SERVICE_DOORBELL ? "Doorbell" : "Contact sensor",
           shown ? "added" : "removed", this->config_.number);
}

#ifdef USE_HOMEKIT_LOCK_OUTLET
void HomeKitLock::set_outlet_type(OutletType type) {
  if (type >= OUTLET_TYPE_COUNT || type == this->outlet_type_)
    return;
  this->outlet_type_ = type;
  if (this->config_.number == 0)
    return;  // setup() follows
  this->announce_database_();
  ESP_LOGI(TAG, "Outlet: other service, configuration number %" PRIu32, this->config_.number);
}

uint32_t HomeKitLock::outlet_iid_(uint32_t offset) const {
  return IID_OUTLET + this->outlet_type_ * OUTLET_BLOCK + offset;
}
#endif

uint32_t HomeKitLock::database_hash_() const {
#ifdef USE_HOMEKIT_LOCK_OUTLET
  return this->database_hashes_[this->outlet_type_][this->hidden_services_];
#else
  return this->database_hashes_[0][this->hidden_services_];
#endif
}

void HomeKitLock::announce_database_() {
  this->update_config_number_(this->database_hash_());
#ifdef USE_ESP32
  // Setting the item announces it at once: the controllers see the new number and read the database again
  if (this->server_ != nullptr)
    mdns_service_txt_item_set("_hap", "_tcp", "c#", to_string(this->config_.number).c_str());
#endif
}

void HomeKitLock::notify_(uint32_t iid, const Session *except) {
  const std::string value = this->event_value_(iid);
  if (value.empty())
    return;
  std::string body;
  for (auto &s : this->sessions_) {
    if (s.get() == except || !s->secure || s->close || (s->subscriptions & (1ULL << iid)) == 0)
      continue;
    if (body.empty()) {
      body = format(R"({"characteristics":[{"aid":1,"iid":%)" PRIu32 R"(,"value":%s}]})", iid, value.c_str());
      body = format("EVENT/1.0 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\n\r\n", JSON_TYPE,
                         body.size()) +
             body;
    }
    this->send_(*s, body);
  }
}

// --- Network -----------------------------------------------------------------------------------------

void HomeKitLock::loop() {
  // A command the lock did not follow (not reachable, blocked): HomeKit goes back to the real state
  if (this->pending_ && millis() - this->pending_since_ > this->command_timeout_) {
    this->pending_ = false;
    ESP_LOGW(TAG, "The lock did not reach the requested state");
    if (this->current_ <= 1)
      this->set_states_(this->current_, this->current_);
  }

  if (this->restart_requested_) {
    this->restart_requested_ = false;
    ESP_LOGI(TAG, "Restarting HomeKit");
    this->sessions_.clear();
    this->failed_attempts_ = 0;
    this->update_setup_code_();
    this->update_mdns_();
  }

  if (!this->enabled_) {
    this->stop_server_();
    return;
  }
  if (this->server_ == nullptr) {
    if (network::is_connected())
      this->start_server_();
    return;
  }
  this->accept_();

  for (size_t i = 0; i < this->sessions_.size();) {
    Session &s = *this->sessions_[i];
    bool alive = this->receive_(s);
    if (alive) {
      this->flush_(s);
      alive = !(s.close && s.tx.empty()) &&
              (s.secure || millis() - s.last_activity < UNVERIFIED_TIMEOUT_MS);
    }
    if (alive) {
      i++;
      continue;
    }
    if (this->srp_owner_ == &s) {
      this->srp_ = nullptr;
      this->srp_owner_ = nullptr;
    }
    ESP_LOGD(TAG, "Connection closed");
    this->sessions_.erase(this->sessions_.begin() + i);
  }
}

void HomeKitLock::start_server_() {
  this->server_ = socket::socket_ip_loop_monitored(SOCK_STREAM, 0);
  if (this->server_ == nullptr) {
    ESP_LOGE(TAG, "Could not create socket");
    this->mark_failed();
    return;
  }
  int enable = 1;
  this->server_->setsockopt(SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable));
  struct sockaddr_storage addr;
  const socklen_t len = socket::set_sockaddr_any(reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr), this->port_);
  if (this->server_->setblocking(false) != 0 ||
      this->server_->bind(reinterpret_cast<struct sockaddr *>(&addr), len) != 0 || this->server_->listen(4) != 0) {
    ESP_LOGE(TAG, "Could not listen on port %u: errno %d", this->port_, errno);
    this->mark_failed();
    return;
  }
  this->publish_mdns_();
}

void HomeKitLock::stop_server_() {
  if (this->server_ == nullptr)
    return;
  ESP_LOGI(TAG, "HomeKit is switched off");
  this->sessions_.clear();
  this->server_ = nullptr;
#ifdef USE_ESP32
  mdns_service_remove("_hap", "_tcp");
#endif
}

void HomeKitLock::publish_mdns_() {
#ifdef USE_ESP32
  const std::string config_number = to_string(this->config_.number);
  const std::string id = this->device_id_();
  const std::string setup_hash = this->setup_hash_();
  const std::string category = to_string(CATEGORY_DOOR_LOCK);
  mdns_txt_item_t txt[] = {
      {"c#", config_number.c_str()}, {"ff", "0"}, {"id", id.c_str()}, {"md", this->model_},
      {"pv", "1.1"},  // protocol version
      {"s#", "1"},   {"sf", this->is_paired() ? "0" : "1"},
      {"ci", category.c_str()},
      {"sh", setup_hash.c_str()},
  };
  const esp_err_t err =
      mdns_service_add(this->name_, "_hap", "_tcp", this->port_, txt, sizeof(txt) / sizeof(txt[0]));
  if (err != ESP_OK)
    ESP_LOGE(TAG, "mDNS service failed: %s", esp_err_to_name(err));
#endif
}

void HomeKitLock::update_mdns_() {
#ifdef USE_ESP32
  if (this->server_ == nullptr)
    return;
  mdns_service_txt_item_set("_hap", "_tcp", "id", this->device_id_().c_str());
  mdns_service_txt_item_set("_hap", "_tcp", "sh", this->setup_hash_().c_str());
  mdns_service_txt_item_set("_hap", "_tcp", "sf", this->is_paired() ? "0" : "1");
#endif
}

void HomeKitLock::accept_() {
  if (!this->server_->ready())
    return;
  while (true) {
    struct sockaddr_storage addr;
    socklen_t len = sizeof(addr);
    auto sock = this->server_->accept_loop_monitored(reinterpret_cast<struct sockaddr *>(&addr), &len);
    if (sock == nullptr)
      return;
    if (this->sessions_.size() >= this->max_connections_) {
      // Make room: the connection that has been quiet for the longest time, unverified ones first
      auto oldest = std::min_element(this->sessions_.begin(), this->sessions_.end(), [](const auto &a, const auto &b) {
        return a->secure != b->secure ? !a->secure : int32_t(a->last_activity - b->last_activity) < 0;
      });
      if (this->srp_owner_ == oldest->get()) {
        this->srp_ = nullptr;
        this->srp_owner_ = nullptr;
      }
      this->sessions_.erase(oldest);
    }
    sock->setblocking(false);
    int enable = 1;
    sock->setsockopt(IPPROTO_TCP, TCP_NODELAY, &enable, sizeof(enable));
    // Finds phones that left without closing the connection
    int idle = 60, interval = 10, count = 3;
    sock->setsockopt(SOL_SOCKET, SO_KEEPALIVE, &enable, sizeof(enable));
    sock->setsockopt(IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    sock->setsockopt(IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
    sock->setsockopt(IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
    auto session = std::make_unique<Session>();
    session->socket = std::move(sock);
    session->last_activity = millis();
    this->sessions_.push_back(std::move(session));
    ESP_LOGD(TAG, "Connection %zu opened", this->sessions_.size());
  }
}

// Reads what is there and handles complete requests. False: close the connection.
bool HomeKitLock::receive_(Session &s) {
  if (!s.socket->ready())
    return true;
  uint8_t buf[512];
  while (true) {
    const ssize_t n = s.socket->read(buf, sizeof(buf));
    if (n == 0)
      return false;
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK)
        break;
      return false;
    }
    append(s.secure ? s.raw : s.rx, buf, n);
    s.last_activity = millis();
    if (s.raw.size() + s.rx.size() > RX_MAX)
      return false;
  }

  size_t pos = 0;
  while (s.raw.size() - pos >= 2) {
    const uint8_t *frame = reinterpret_cast<const uint8_t *>(s.raw.data()) + pos;
    const size_t len = frame[0] | frame[1] << 8;
    if (len > FRAME_MAX)
      return false;
    if (s.raw.size() - pos < 2 + len + TAG_SIZE)
      break;
    uint8_t n[8];
    for (int i = 0; i < 8; i++)
      n[i] = s.read_count >> (8 * i);
    s.read_count++;
    if (!open(s.rx, s.read_key, n, frame, 2, frame + 2, len + TAG_SIZE)) {
      ESP_LOGW(TAG, "Decryption failed");
      return false;
    }
    pos += 2 + len + TAG_SIZE;
  }
  s.raw.erase(0, pos);

  Request req;
  while (!s.close && this->parse_request_(s, req))
    this->handle_(s, req);
  return true;
}

void HomeKitLock::send_(Session &s, const std::string &data) {
  if (!s.secure) {
    s.tx += data;
    return;
  }
  for (size_t pos = 0; pos < data.size(); pos += FRAME_MAX) {
    const size_t len = std::min(FRAME_MAX, data.size() - pos);
    const uint8_t aad[2] = {uint8_t(len), uint8_t(len >> 8)};
    uint8_t n[8];
    for (int i = 0; i < 8; i++)
      n[i] = s.write_count >> (8 * i);
    s.write_count++;
    append(s.tx, aad, sizeof(aad));
    seal(s.tx, s.write_key, n, aad, sizeof(aad), data.data() + pos, len);
  }
}

void HomeKitLock::flush_(Session &s) {
  size_t pos = 0;
  while (pos < s.tx.size()) {
    const ssize_t n = s.socket->write(s.tx.data() + pos, s.tx.size() - pos);
    if (n <= 0) {
      if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        s.close = true;
        pos = s.tx.size();
      }
      break;
    }
    pos += n;
  }
  s.tx.erase(0, pos);
  if (s.tx.size() > 4 * RX_MAX) {  // the peer stopped reading
    s.close = true;
    s.tx.clear();
  }
}

// --- HTTP --------------------------------------------------------------------------------------------

bool HomeKitLock::parse_request_(Session &s, Request &req) {
  const size_t header_end = s.rx.find("\r\n\r\n");
  if (header_end == std::string::npos)
    return false;
  size_t content_length = 0;
  for (size_t line = s.rx.find("\r\n") + 2; line < header_end;) {
    static const char KEY[] = "content-length:";
    if (strncasecmp(s.rx.c_str() + line, KEY, sizeof(KEY) - 1) == 0)
      content_length = strtoul(s.rx.c_str() + line + sizeof(KEY) - 1, nullptr, 10);
    line = s.rx.find("\r\n", line) + 2;
  }
  if (content_length > RX_MAX) {
    s.close = true;
    return false;
  }
  if (s.rx.size() < header_end + 4 + content_length)
    return false;

  const std::string first = s.rx.substr(0, s.rx.find("\r\n"));
  req.body = s.rx.substr(header_end + 4, content_length);
  s.rx.erase(0, header_end + 4 + content_length);
  const size_t a = first.find(' ');
  const size_t b = first.find(' ', a + 1);
  if (a == std::string::npos || b == std::string::npos) {
    s.close = true;
    return false;
  }
  req.method = first.substr(0, a);
  req.path = first.substr(a + 1, b - a - 1);
  req.query.clear();
  const size_t q = req.path.find('?');
  if (q != std::string::npos) {
    req.query = req.path.substr(q + 1);
    req.path.resize(q);
  }
  return true;
}

void HomeKitLock::respond_(Session &s, const char *status, const char *type, const std::string &body) {
  std::string out = format("HTTP/1.1 %s\r\n", status);
  if (type != nullptr)
    out += format("Content-Type: %s\r\nContent-Length: %zu\r\n", type, body.size());
  out += "\r\n";
  out += body;
  this->send_(s, out);
}

void HomeKitLock::respond_tlv_(Session &s, const std::string &tlv) { this->respond_(s, "200 OK", TLV_TYPE, tlv); }

void HomeKitLock::respond_json_(Session &s, const char *status, const std::string &json) {
  this->respond_(s, status, JSON_TYPE, json);
}

void HomeKitLock::handle_(Session &s, const Request &req) {
  ESP_LOGV(TAG, "%s %s", req.method.c_str(), req.path.c_str());
  const bool get = req.method == "GET", put = req.method == "PUT", post = req.method == "POST";
  if (post && req.path == "/pair-setup") {
    this->pair_setup_(s, req.body);
  } else if (post && req.path == "/pair-verify") {
    this->pair_verify_(s, req.body);
  } else if (post && req.path == "/identify") {
    if (this->is_paired()) {
      this->respond_json_(s, "400 Bad Request", R"({"status":-70401})");
    } else {
      ESP_LOGI(TAG, "Identify");
      this->respond_(s, "204 No Content", nullptr, "");
    }
  } else if (!s.secure) {
    this->respond_json_(s, "470 Connection Authorization Required", R"({"status":-70401})");
  } else if (post && req.path == "/pairings") {
    this->pairings_(s, req.body);
  } else if (get && req.path == "/accessories") {
    this->respond_json_(s, "200 OK", this->accessories_json_());
  } else if (get && req.path == "/characteristics") {
    this->get_characteristics_(s, req.query);
  } else if (put && req.path == "/characteristics") {
    this->put_characteristics_(s, req.body);
  } else if (put && req.path == "/prepare") {
    this->prepare_(s, req.body);
  } else {
    this->respond_json_(s, "404 Not Found", R"({"status":-70409})");
  }
}

// --- Pairing -----------------------------------------------------------------------------------------

void HomeKitLock::pair_setup_(Session &s, const std::string &body) {
  Tlv in;
  const int state = in.parse(body) ? in.get_u8(TLV_STATE) : -1;
  std::string out;

  if (state == 1) {
    if (this->is_paired())
      return this->respond_tlv_(s, tlv_error(2, ERROR_UNAVAILABLE));
    if (this->failed_attempts_ >= MAX_FAILED_ATTEMPTS)
      return this->respond_tlv_(s, tlv_error(2, ERROR_MAX_TRIES));
    if (this->srp_ != nullptr && this->srp_owner_ != &s)
      return this->respond_tlv_(s, tlv_error(2, ERROR_BUSY));
    ESP_LOGI(TAG, "Pairing started");
    if (this->srp_parameters_ == nullptr && this->generated_ == nullptr) {
      this->generated_ = std::make_unique<SrpParameters>();
      srp_create_parameters(*this->generated_, this->setup_code_text_().c_str());
    }
    this->srp_ = std::make_unique<SrpServer>();
    this->srp_owner_ = &s;
    this->srp_verified_ = false;
    this->srp_->start(this->parameters_().kv);
    tlv_add(out, TLV_STATE, 2);
    tlv_add(out, TLV_PUBLIC_KEY, this->srp_->public_key(), SRP_SIZE);
    tlv_add(out, TLV_SALT, this->parameters_().salt, SRP_SALT_SIZE);
    return this->respond_tlv_(s, out);
  }

  if (this->srp_ == nullptr || this->srp_owner_ != &s || (state != 3 && state != 5) ||
      this->srp_verified_ != (state == 5))
    return this->respond_tlv_(s, tlv_error(state < 0 ? 2 : state + 1, ERROR_UNKNOWN));

  if (state == 3) {
    const std::string *pub = in.get(TLV_PUBLIC_KEY), *proof = in.get(TLV_PROOF);
    if (pub == nullptr || proof == nullptr ||
        !this->srp_->verify(*pub, *proof, this->parameters_().salt, this->parameters_().verifier)) {
      this->failed_attempts_++;
      this->srp_ = nullptr;
      this->srp_owner_ = nullptr;
      ESP_LOGW(TAG, "Pairing failed: wrong setup code");
      return this->respond_tlv_(s, tlv_error(4, ERROR_AUTHENTICATION));
    }
    this->srp_verified_ = true;
    tlv_add(out, TLV_STATE, 4);
    tlv_add(out, TLV_PROOF, this->srp_->proof(), PROOF_SIZE);
    return this->respond_tlv_(s, out);
  }

  // state 5: exchange of the long term keys
  const std::unique_ptr<SrpServer> srp = std::move(this->srp_);
  this->srp_owner_ = nullptr;
  const uint8_t *k = srp->session_key();
  uint8_t key[KEY_SIZE], x[KEY_SIZE];
  hkdf_sha512(key, k, 64, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info");
  hkdf_sha512(x, k, 64, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info");
  const std::string *data = in.get(TLV_ENCRYPTED_DATA);
  std::string plain;
  Tlv sub;
  if (data == nullptr || !open(plain, key, nonce("PS-Msg05"), nullptr, 0, data->data(), data->size()) ||
      !sub.parse(plain))
    return this->respond_tlv_(s, tlv_error(6, ERROR_AUTHENTICATION));
  const std::string *id = sub.get(TLV_IDENTIFIER), *ltpk = sub.get(TLV_PUBLIC_KEY), *sig = sub.get(TLV_SIGNATURE);
  if (id == nullptr || id->empty() || id->size() > CONTROLLER_ID_MAX || ltpk == nullptr || ltpk->size() != KEY_SIZE ||
      sig == nullptr)
    return this->respond_tlv_(s, tlv_error(6, ERROR_AUTHENTICATION));
  std::string info;
  append(info, x, sizeof(x));
  info += *id;
  info += *ltpk;
  if (!ed25519_verify(*sig, info, reinterpret_cast<const uint8_t *>(ltpk->data())))
    return this->respond_tlv_(s, tlv_error(6, ERROR_AUTHENTICATION));

  Pairing &p = this->pairings_list_[0];
  p.id_len = id->size();
  memcpy(p.id, id->data(), id->size());
  memcpy(p.public_key, ltpk->data(), KEY_SIZE);
  p.admin = 1;
  this->save_pairing_(0);
  this->failed_attempts_ = 0;

  const std::string own_id = this->device_id_();
  hkdf_sha512(x, k, 64, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info");
  info.clear();
  append(info, x, sizeof(x));
  info += own_id;
  append(info, this->identity_.public_key, KEY_SIZE);
  uint8_t own_sig[SIGNATURE_SIZE];
  ed25519_sign(own_sig, info, this->identity_.seed, this->identity_.public_key);
  std::string reply, sealed;
  tlv_add(reply, TLV_IDENTIFIER, own_id);
  tlv_add(reply, TLV_PUBLIC_KEY, this->identity_.public_key, KEY_SIZE);
  tlv_add(reply, TLV_SIGNATURE, own_sig, SIGNATURE_SIZE);
  seal(sealed, key, nonce("PS-Msg06"), nullptr, 0, reply.data(), reply.size());
  tlv_add(out, TLV_STATE, 6);
  tlv_add(out, TLV_ENCRYPTED_DATA, sealed);
  this->respond_tlv_(s, out);
  this->update_setup_code_();
  this->update_mdns_();
  ESP_LOGI(TAG, "Paired");
}

void HomeKitLock::pair_verify_(Session &s, const std::string &body) {
  Tlv in;
  const int state = in.parse(body) ? in.get_u8(TLV_STATE) : -1;
  std::string out;

  if (state == 1 && !s.secure) {
    const std::string *peer = in.get(TLV_PUBLIC_KEY);
    if (peer == nullptr || peer->size() != KEY_SIZE)
      return this->respond_tlv_(s, tlv_error(2, ERROR_UNKNOWN));
    s.verify = std::make_unique<Session::Verify>();
    auto &v = *s.verify;
    memcpy(v.peer_public, peer->data(), KEY_SIZE);
    uint8_t secret[KEY_SIZE];
    random_bytes(secret, sizeof(secret));
    crypto_scalarmult_curve25519_base(v.own_public, secret);
    const int err = crypto_scalarmult_curve25519(v.shared, secret, v.peer_public);
    sodium_memzero(secret, sizeof(secret));
    if (err != 0) {
      s.verify = nullptr;
      return this->respond_tlv_(s, tlv_error(2, ERROR_AUTHENTICATION));
    }
    hkdf_sha512(v.key, v.shared, KEY_SIZE, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info");
    const std::string own_id = this->device_id_();
    std::string info;
    append(info, v.own_public, KEY_SIZE);
    info += own_id;
    append(info, v.peer_public, KEY_SIZE);
    uint8_t sig[SIGNATURE_SIZE];
    ed25519_sign(sig, info, this->identity_.seed, this->identity_.public_key);
    std::string reply, sealed;
    tlv_add(reply, TLV_IDENTIFIER, own_id);
    tlv_add(reply, TLV_SIGNATURE, sig, SIGNATURE_SIZE);
    seal(sealed, v.key, nonce("PV-Msg02"), nullptr, 0, reply.data(), reply.size());
    tlv_add(out, TLV_STATE, 2);
    tlv_add(out, TLV_PUBLIC_KEY, v.own_public, KEY_SIZE);
    tlv_add(out, TLV_ENCRYPTED_DATA, sealed);
    return this->respond_tlv_(s, out);
  }

  if (state != 3 || s.verify == nullptr)
    return this->respond_tlv_(s, tlv_error(state < 0 ? 2 : state + 1, ERROR_UNKNOWN));

  const auto verify = std::move(s.verify);
  const std::string *data = in.get(TLV_ENCRYPTED_DATA);
  std::string plain;
  Tlv sub;
  if (data == nullptr || !open(plain, verify->key, nonce("PV-Msg03"), nullptr, 0, data->data(), data->size()) ||
      !sub.parse(plain))
    return this->respond_tlv_(s, tlv_error(4, ERROR_AUTHENTICATION));
  const std::string *id = sub.get(TLV_IDENTIFIER), *sig = sub.get(TLV_SIGNATURE);
  const Pairing *p = id == nullptr ? nullptr : this->find_pairing_(*id);
  if (p == nullptr || sig == nullptr) {
    ESP_LOGW(TAG, "Connection of an unknown controller refused");
    return this->respond_tlv_(s, tlv_error(4, ERROR_AUTHENTICATION));
  }
  std::string info;
  append(info, verify->peer_public, KEY_SIZE);
  info += *id;
  append(info, verify->own_public, KEY_SIZE);
  if (!ed25519_verify(*sig, info, p->public_key))
    return this->respond_tlv_(s, tlv_error(4, ERROR_AUTHENTICATION));

  if (!s.rx.empty()) {
    // Plain text behind this request must never count as part of the secure session
    s.close = true;
    return;
  }
  tlv_add(out, TLV_STATE, 4);
  this->respond_tlv_(s, out);  // the last plain text of this connection
  hkdf_sha512(s.write_key, verify->shared, KEY_SIZE, "Control-Salt", "Control-Read-Encryption-Key");
  hkdf_sha512(s.read_key, verify->shared, KEY_SIZE, "Control-Salt", "Control-Write-Encryption-Key");
  sodium_memzero(verify.get(), sizeof(*verify));
  s.controller = *id;
  s.admin = p->admin != 0;
  s.secure = true;
  ESP_LOGD(TAG, "Controller connected");
}

void HomeKitLock::pairings_(Session &s, const std::string &body) {
  Tlv in;
  if (!in.parse(body) || in.get_u8(TLV_STATE) != 1)
    return this->respond_tlv_(s, tlv_error(2, ERROR_UNKNOWN));
  if (!s.admin)
    return this->respond_tlv_(s, tlv_error(2, ERROR_AUTHENTICATION));
  const std::string *id = in.get(TLV_IDENTIFIER);
  std::string out;
  tlv_add(out, TLV_STATE, 2);

  switch (in.get_u8(TLV_METHOD)) {
    case METHOD_ADD_PAIRING: {
      const std::string *ltpk = in.get(TLV_PUBLIC_KEY);
      const int permissions = in.get_u8(TLV_PERMISSIONS);
      if (id == nullptr || id->empty() || id->size() > CONTROLLER_ID_MAX || ltpk == nullptr ||
          ltpk->size() != KEY_SIZE || permissions < 0)
        return this->respond_tlv_(s, tlv_error(2, ERROR_UNKNOWN));
      Pairing *p = this->find_pairing_(*id);
      if (p != nullptr && memcmp(p->public_key, ltpk->data(), KEY_SIZE) != 0)
        return this->respond_tlv_(s, tlv_error(2, ERROR_UNKNOWN));
      if (p == nullptr) {
        for (auto &slot : this->pairings_list_) {
          if (slot.id_len == 0) {
            p = &slot;
            break;
          }
        }
      }
      if (p == nullptr)
        return this->respond_tlv_(s, tlv_error(2, ERROR_MAX_PEERS));
      p->id_len = id->size();
      memcpy(p->id, id->data(), id->size());
      memcpy(p->public_key, ltpk->data(), KEY_SIZE);
      p->admin = permissions & 1;
      this->save_pairing_(p - this->pairings_list_.data());
      for (auto &other : this->sessions_) {
        if (other->secure && other->controller == *id)
          other->admin = p->admin != 0;
      }
      ESP_LOGI(TAG, "Controller added");
      return this->respond_tlv_(s, out);
    }
    case METHOD_REMOVE_PAIRING: {
      if (id == nullptr)
        return this->respond_tlv_(s, tlv_error(2, ERROR_UNKNOWN));
      this->respond_tlv_(s, out);
      Pairing *p = this->find_pairing_(*id);
      if (p == nullptr)
        return;
      const std::string removed = *id;
      *p = Pairing{};
      this->save_pairing_(p - this->pairings_list_.data());
      for (auto &other : this->sessions_) {
        if (other->secure && other->controller == removed)
          other->close = true;
      }
      ESP_LOGI(TAG, "Controller removed");
      // Without an administrator nobody could manage the accessory any more
      if (std::none_of(this->pairings_list_.begin(), this->pairings_list_.end(),
                       [](const Pairing &q) { return q.id_len != 0 && q.admin != 0; })) {
        this->clear_pairings_();
        this->update_setup_code_();
        this->update_mdns_();
        ESP_LOGI(TAG, "Unpaired");
      }
      return;
    }
    case METHOD_LIST_PAIRINGS: {
      bool first = true;
      for (const auto &p : this->pairings_list_) {
        if (p.id_len == 0)
          continue;
        if (!first)
          tlv_add(out, TLV_SEPARATOR, nullptr, 0);
        first = false;
        tlv_add(out, TLV_IDENTIFIER, p.name());
        tlv_add(out, TLV_PUBLIC_KEY, p.public_key, KEY_SIZE);
        tlv_add(out, TLV_PERMISSIONS, p.admin);
      }
      return this->respond_tlv_(s, out);
    }
    default:
      return this->respond_tlv_(s, tlv_error(2, ERROR_UNKNOWN));
  }
}

// --- Accessory ---------------------------------------------------------------------------------------

std::string HomeKitLock::accessories_json_() const {
  std::string out;
  out.reserve(2000);
  auto add_string = [&](uint32_t iid, const char *type) {
    out += format(R"({"iid":%)" PRIu32 R"(,"type":"%s","perms":["pr"],"format":"string","value":%s},)", iid, type,
                  this->json_value_(iid).c_str());
  };
  auto add_state = [&](uint32_t iid, const char *type, const char *perms, int max) {
    out += format(R"({"iid":%)" PRIu32
                  R"(,"type":"%s","perms":[%s],"format":"uint8","minValue":0,"maxValue":%d,"minStep":1,"value":%s},)",
                  iid, type, perms, max, this->json_value_(iid).c_str());
  };
  // Accessory information
  out += R"({"accessories":[{"aid":1,"services":[{"iid":1,"type":"3E","characteristics":[)";
  out += format(R"({"iid":%)" PRIu32 R"(,"type":"14","perms":["pw"],"format":"bool"},)", IID_IDENTIFY);
  add_string(IID_MANUFACTURER, "20");
  add_string(IID_MODEL, "21");
  add_string(IID_NAME, "23");
  add_string(IID_SERIAL_NUMBER, "30");
  add_string(IID_FIRMWARE, "52");
  out.pop_back();
  // Protocol information
  out += R"(]},{"iid":10,"type":"A2","characteristics":[)";
  add_string(IID_PROTOCOL_VERSION, "37");
  out.pop_back();
  // Lock mechanism
  out += R"(]},{"iid":20,"type":"45","primary":true,"characteristics":[)";
  add_state(IID_CURRENT_STATE, "1D", R"("pr","ev")", 3);
  add_state(IID_TARGET_STATE, "1E", R"("pr","pw","ev")", 1);
  add_string(IID_LOCK_NAME, "23");
  out.pop_back();
#ifdef USE_HOMEKIT_LOCK_BATTERY
  out += R"(]},{"iid":25,"type":"96","characteristics":[)";
  add_state(IID_LOW_BATTERY, "79", R"("pr","ev")", 1);
  out.pop_back();
#endif
#ifdef USE_HOMEKIT_LOCK_DOORBELL
  // In the same accessory as the lock: on its own the Home app shows a doorbell without a camera as "Not Supported".
  // The only event is 0, a single press.
  if ((this->hidden_services_ & SERVICE_DOORBELL) == 0) {
    out += R"(]},{"iid":28,"type":"121","characteristics":[)";
    out += format(R"({"iid":%)" PRIu32
                  R"(,"type":"73","perms":["pr","ev"],"format":"uint8","minValue":0,"maxValue":2,)"
                  R"("minStep":1,"valid-values":[0],"value":%s})",
                  IID_DOORBELL, this->json_value_(IID_DOORBELL).c_str());
  }
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
  if ((this->hidden_services_ & SERVICE_DOOR_SENSOR) == 0) {
    out += R"(]},{"iid":15,"type":"80","characteristics":[)";
    add_state(IID_CONTACT_STATE, "6A", R"("pr","ev")", 1);
    add_state(IID_CONTACT_FAULT, "77", R"("pr","ev")", 1);
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
    add_state(IID_CONTACT_LOW_BATTERY, "79", R"("pr","ev")", 1);
#endif
    out.pop_back();
  }
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET
  static constexpr const char *SERVICES[OUTLET_TYPE_COUNT] = {"47", "43", "40", "49"};
  out += format(R"(]},{"iid":%)" PRIu32 R"(,"type":"%s","characteristics":[)", this->outlet_iid_(0),
                SERVICES[this->outlet_type_]);
  out += format(R"({"iid":%)" PRIu32 R"(,"type":"25","perms":["pr","pw","ev"],"format":"bool","value":%s},)",
                this->outlet_iid_(OUTLET_ON), this->json_value_(this->outlet_iid_(OUTLET_ON)).c_str());
  if (this->outlet_type_ == OUTLET_OUTLET) {
    out += format(R"({"iid":%)" PRIu32 R"(,"type":"26","perms":["pr","ev"],"format":"bool","value":%s},)",
                  this->outlet_iid_(OUTLET_IN_USE), this->json_value_(this->outlet_iid_(OUTLET_IN_USE)).c_str());
  }
  add_string(this->outlet_iid_(OUTLET_NAME), "23");
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  for (uint8_t i = 0; i < METER_COUNT; i++) {
    if (this->outlet_meters_[i].sensor == nullptr)
      continue;
    const MeterType &meter = METERS[i];
    out += format(R"({"iid":%)" PRIu32 R"(,"type":"%s","perms":["pr","ev"],"format":"float","minValue":0,)"
                  R"("maxValue":%.0f,"minStep":%.*f,"value":%s},)",
                  this->outlet_iid_(OUTLET_METERS + i), meter.type, meter.max, meter.decimals,
                  1 / pow10_int(meter.decimals), this->json_value_(this->outlet_iid_(OUTLET_METERS + i)).c_str());
  }
#endif
  out.pop_back();
#endif
  out += "]}]}]}";
  return out;
}

// Value of a readable characteristic as JSON, empty if there is none.
std::string HomeKitLock::json_value_(uint32_t iid) const {
#ifdef USE_HOMEKIT_LOCK_DOORBELL
  if (iid == IID_DOORBELL && !this->hidden_(iid))
    return "null";  // an event, not a state: reading it must not look like somebody rings
#endif
  const std::string value = this->event_value_(iid);
  if (!value.empty())
    return value;
#ifdef USE_HOMEKIT_LOCK_OUTLET
  if (iid == this->outlet_iid_(OUTLET_NAME))
    return this->outlet_name_json_;
#endif
  switch (iid) {
    case IID_MANUFACTURER:
      return this->manufacturer_json_;
    case IID_MODEL:
      return this->model_json_;
    case IID_NAME:
    case IID_LOCK_NAME:
      return this->name_json_;
    case IID_SERIAL_NUMBER: {
      char mac[MAC_ADDRESS_BUFFER_SIZE];
      get_mac_address_into_buffer(mac);
      return format("\"%s\"", mac);
    }
    case IID_FIRMWARE:
      return format("\"%s\"", this->firmware_);
    case IID_PROTOCOL_VERSION:
      return "\"1.1.0\"";
    default:
      return "";
  }
}

// Not part of the accessory database at the moment.
bool HomeKitLock::hidden_(uint32_t iid) const {
  switch (iid) {
    case IID_CONTACT_STATE:
    case IID_CONTACT_FAULT:
    case IID_CONTACT_LOW_BATTERY:
      return (this->hidden_services_ & SERVICE_DOOR_SENSOR) != 0;
    case IID_DOORBELL:
      return (this->hidden_services_ & SERVICE_DOORBELL) != 0;
    default:
      return false;
  }
}

// The changing values that are integers.
bool HomeKitLock::value_(uint32_t iid, int &value) const {
  if (this->hidden_(iid))
    return false;
  switch (iid) {
    case IID_CURRENT_STATE:
      value = this->current_;
      return true;
    case IID_TARGET_STATE:
      value = this->target_;
      return true;
#ifdef USE_HOMEKIT_LOCK_BATTERY
    case IID_LOW_BATTERY:
      value = this->battery_is_low_ ? 1 : 0;
      return true;
#endif
#ifdef USE_HOMEKIT_LOCK_DOORBELL
    case IID_DOORBELL:
      value = 0;  // single press
      return true;
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
    case IID_CONTACT_STATE:
      value = this->door_open_.value_or(true) ? 1 : 0;
      return true;
    case IID_CONTACT_FAULT:
      value = this->door_open_.has_value() ? 0 : 1;
      return true;
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
    case IID_CONTACT_LOW_BATTERY:
      value = this->door_battery_is_low_ ? 1 : 0;
      return true;
#endif
    default:
      return false;
  }
}

// A changing value as JSON; these can be subscribed to. Empty if there is none.
std::string HomeKitLock::event_value_(uint32_t iid) const {
#ifdef USE_HOMEKIT_LOCK_OUTLET
  if (iid == this->outlet_iid_(OUTLET_ON))
    return this->outlet_on_ ? "true" : "false";
  if (iid == this->outlet_iid_(OUTLET_IN_USE) && this->outlet_type_ == OUTLET_OUTLET)
    return this->outlet_in_use_ ? "true" : "false";
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  const uint32_t meters = this->outlet_iid_(OUTLET_METERS);
  if (iid >= meters && iid < meters + METER_COUNT) {
    const uint8_t i = iid - meters;
    return this->outlet_meters_[i].sensor != nullptr
               ? format("%.*f", METERS[i].decimals, this->outlet_meters_[i].value)
               : "";
  }
#endif
  int value;
  return this->value_(iid, value) ? format("%d", value) : "";
}

void HomeKitLock::get_characteristics_(Session &s, const std::string &query) {
  std::string items;
  bool failed = false;
  size_t pos = query.find("id=");
  if (pos != std::string::npos && (pos == 0 || query[pos - 1] == '&')) {
    const char *p = query.c_str() + pos + 3;
    while (*p >= '0' && *p <= '9') {
      char *end;
      const uint32_t aid = strtoul(p, &end, 10);
      if (*end != '.')
        break;
      const uint32_t iid = strtoul(end + 1, &end, 10);
      p = *end == ',' ? end + 1 : end;
      const std::string value = aid == 1 ? this->json_value_(iid) : "";
      items += format(R"({"aid":%)" PRIu32 R"(,"iid":%)" PRIu32, aid, iid);
      if (!value.empty()) {
        items += ",\"value\":" + value;
      } else {
        failed = true;
        items += format(R"(,"status":%d)", aid == 1 && iid == IID_IDENTIFY ? HAP_WRITE_ONLY : HAP_NOT_FOUND);
      }
      items += "},";
    }
  }
  if (items.empty())
    return this->respond_json_(s, "400 Bad Request", R"({"status":-70410})");
  items.pop_back();
  this->respond_json_(s, failed ? "207 Multi-Status" : "200 OK", R"({"characteristics":[)" + items + "]}");
}

int HomeKitLock::write_(Session &s, uint32_t iid, int value) {
  if (iid == IID_IDENTIFY) {
    ESP_LOGI(TAG, "Identify");
    return HAP_OK;
  }
#ifdef USE_HOMEKIT_LOCK_OUTLET
  if (iid == this->outlet_iid_(OUTLET_ON)) {
    if (value != 0 && value != 1)
      return HAP_INVALID_VALUE;
    const bool on = value == 1;
    ESP_LOGI(TAG, "HomeKit: outlet %s", ONOFF(on));
    this->on_outlet_state_(on, &s);  // the sender knows it already
    this->outlet_->control(on);
    // If the switch has not followed, HomeKit goes back to the real state
    this->set_timeout("outlet", 1000, [this]() { this->on_outlet_state_(this->outlet_->state); });
    return HAP_OK;
  }
#endif
  if (iid != IID_TARGET_STATE)
    return this->json_value_(iid).empty() ? HAP_NOT_FOUND : HAP_READ_ONLY;
  if (value != 0 && value != 1)
    return HAP_INVALID_VALUE;

  const bool pull = this->open_on_unlock_ || this->pull_latch_;
  ESP_LOGI(TAG, "HomeKit: %s", value == 1 ? "lock" : pull ? "open" : "unlock");
  const bool changed = this->target_ != value;
  this->target_ = value;
  this->pending_ = this->current_ != value;
  this->pending_since_ = millis();
  if (changed)
    this->notify_(IID_TARGET_STATE, &s);  // the sender knows it already
  if (value == 1) {
    this->lock_->lock();
  } else if (this->pull_latch_ && !this->lock_->traits.get_supports_open()) {
    ESP_LOGW(TAG, "The lock cannot pull the latch, it is only unlocked");
    this->lock_->unlock();
  } else if (pull) {
    this->lock_->open();
  } else {
    this->lock_->unlock();
  }
  return HAP_OK;
}

void HomeKitLock::put_characteristics_(Session &s, const std::string &body) {
  std::string items;
  bool failed = false;
  const bool valid = json::parse_json(body, [&](JsonObject root) -> bool {
    bool allowed = true;
    if (root["pid"].is<uint64_t>()) {  // the second half of a timed write
      allowed = s.prepared_ttl != 0 && root["pid"].as<uint64_t>() == s.prepared_pid &&
                millis() - s.prepared_at <= s.prepared_ttl;
      s.prepared_ttl = 0;
    }
    const JsonArray list = root["characteristics"].as<JsonArray>();
    for (JsonObject item : list) {
      const uint32_t iid = item["iid"].as<uint32_t>();
      int status = HAP_OK;
      if (item["aid"].as<uint32_t>() != 1 || this->hidden_(iid)) {
        status = HAP_NOT_FOUND;
      } else if (!allowed) {
        status = HAP_INVALID_VALUE;
      } else {
        JsonVariant ev = item["ev"], value = item["value"];
        if (!ev.isNull()) {
          if (this->event_value_(iid).empty()) {
            status = HAP_NO_NOTIFICATION;
          } else if (ev.as<bool>()) {
            s.subscriptions |= 1ULL << iid;
          } else {
            s.subscriptions &= ~(1ULL << iid);
          }
        }
        if (status == HAP_OK && !value.isNull()) {
          if (value.is<bool>()) {
            status = this->write_(s, iid, value.as<bool>() ? 1 : 0);
          } else if (value.is<int>()) {
            status = this->write_(s, iid, value.as<int>());
          } else {
            status = HAP_INVALID_VALUE;
          }
        }
      }
      failed |= status != HAP_OK;
      items += format(R"({"aid":%)" PRIu32 R"(,"iid":%)" PRIu32 R"(,"status":%d},)", item["aid"].as<uint32_t>(),
                           iid, status);
    }
    return true;
  });
  if (!valid || items.empty())
    return this->respond_json_(s, "400 Bad Request", R"({"status":-70410})");
  if (!failed)
    return this->respond_(s, "204 No Content", nullptr, "");
  items.pop_back();
  this->respond_json_(s, "207 Multi-Status", R"({"characteristics":[)" + items + "]}");
}

void HomeKitLock::prepare_(Session &s, const std::string &body) {
  const bool valid = json::parse_json(body, [&](JsonObject root) -> bool {
    if (!root["pid"].is<uint64_t>() || !root["ttl"].is<uint32_t>())
      return false;
    s.prepared_pid = root["pid"].as<uint64_t>();
    s.prepared_ttl = root["ttl"].as<uint32_t>();
    s.prepared_at = millis();
    return true;
  });
  this->respond_json_(s, valid ? "200 OK" : "400 Bad Request", valid ? R"({"status":0})" : R"({"status":-70410})");
}

}  // namespace esphome::homekit_lock
