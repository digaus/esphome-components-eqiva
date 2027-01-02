#pragma once

#include <memory>
#include <string>
#include <vector>

#include "esphome/core/defines.h"
#if defined(USE_HOMEKIT_LOCK_DOORBELL) || defined(USE_HOMEKIT_LOCK_DOOR_SENSOR)
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#include "esphome/components/lock/lock.h"
#if defined(USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY) || defined(USE_HOMEKIT_LOCK_OUTLET_METER)
#include "esphome/components/sensor/sensor.h"
#endif
#include "esphome/components/socket/socket.h"
#ifdef USE_HOMEKIT_LOCK_OUTLET
#include "esphome/components/switch/switch.h"
#endif
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#if defined(USE_HOMEKIT_LOCK_BATTERY) || defined(USE_HOMEKIT_LOCK_SETUP_SENSOR)
#include "esphome/components/text_sensor/text_sensor.h"
#endif

#include "hap_crypto.h"

namespace esphome::homekit_lock {

// One ESPHome lock as a HomeKit accessory (HAP over IP), without a bridge and without an extra task: the
// sockets, the protocol and the lock commands all run in the ESPHome main loop.

static constexpr size_t MAX_PAIRINGS = 16;       // minimum required by HAP
static constexpr size_t CONTROLLER_ID_MAX = 36;  // a UUID

struct Identity {
  uint8_t seed[KEY_SIZE];  // Ed25519 private key
  uint8_t public_key[KEY_SIZE];
  uint8_t device_id[6];
};

struct Pairing {
  uint8_t id_len{0};  // 0: free slot
  char id[CONTROLLER_ID_MAX]{};
  uint8_t public_key[KEY_SIZE]{};
  uint8_t admin{0};

  std::string name() const { return std::string(this->id, this->id_len); }
};

// HAP configuration number: has to grow when the accessory database changes.
struct ConfigNumber {
  uint32_t hash;
  uint32_t number;
};

// Services that a switch can hide, as bits.
enum OptionalService : uint8_t {
  SERVICE_DOOR_SENSOR = 1 << 0,
  SERVICE_DOORBELL = 1 << 1,
};
static constexpr uint8_t SERVICE_COMBINATIONS = 1 << 2;

// What the outlet is in HomeKit. Apple Home shows each with its own symbol.
enum OutletType : uint8_t { OUTLET_OUTLET, OUTLET_LIGHT, OUTLET_FAN, OUTLET_SWITCH, OUTLET_TYPE_COUNT };

// Measured values of the outlet
enum OutletMeter : uint8_t { METER_POWER, METER_ENERGY, METER_VOLTAGE, METER_CURRENT, METER_COUNT };

struct Session {
  std::unique_ptr<socket::Socket> socket;
  uint32_t last_activity{0};
  std::string raw;  // received, still encrypted (secure sessions only)
  std::string rx;   // received plain text
  std::string tx;   // waiting to be sent
  bool close{false};  // after tx is sent

  // Pair-verify, between its two requests
  struct Verify {
    uint8_t own_public[KEY_SIZE];
    uint8_t peer_public[KEY_SIZE];
    uint8_t shared[KEY_SIZE];
    uint8_t key[KEY_SIZE];
  };
  std::unique_ptr<Verify> verify;

  // Secure session
  bool secure{false};
  uint8_t read_key[KEY_SIZE];
  uint8_t write_key[KEY_SIZE];
  uint64_t read_count{0};
  uint64_t write_count{0};
  std::string controller;
  bool admin{false};
  uint64_t subscriptions{0};  // bit per iid
  // Timed write (/prepare)
  uint64_t prepared_pid{0};
  uint32_t prepared_at{0};
  uint32_t prepared_ttl{0};
};

struct Request {
  std::string method, path, query, body;
};

class HomeKitLock : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::LATE; }

  void set_lock(lock::Lock *lock) { this->lock_ = lock; }
#ifdef USE_HOMEKIT_LOCK_BATTERY
  void set_low_battery(text_sensor::TextSensor *sensor) { this->low_battery_ = sensor; }
#endif
#ifdef USE_HOMEKIT_LOCK_DOORBELL
  void set_doorbell(binary_sensor::BinarySensor *button) { this->doorbell_ = button; }
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
  void set_door_sensor(binary_sensor::BinarySensor *sensor) { this->door_sensor_ = sensor; }
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
  void set_door_sensor_battery(sensor::Sensor *sensor) { this->door_battery_ = sensor; }
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET
  void set_outlet(switch_::Switch *outlet, const char *name_json) {
    this->outlet_ = outlet;
    this->outlet_name_json_ = name_json;
  }
  // Also at runtime. For HomeKit that is another service: Apple Home forgets the room and the automations of the old one.
  void set_outlet_type(OutletType type);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  void set_outlet_meter(OutletMeter meter, sensor::Sensor *sensor) { this->outlet_meters_[meter].sensor = sensor; }
#endif
  // JSON string literals, prepared by __init__.py
  void set_info(const char *name, const char *name_json, const char *manufacturer_json, const char *model_json,
                const char *model, const char *firmware) {
    this->name_ = name;
    this->name_json_ = name_json;
    this->manufacturer_json_ = manufacturer_json;
    this->model_json_ = model_json;
    this->model_ = model;
    this->firmware_ = firmware;
  }
  // Setup code of the YAML as SrpParameters. Without it the device generates a code for every pairing.
  void set_setup(const uint8_t *parameters) { this->srp_parameters_ = parameters; }
  // Only if the setup code of the YAML is to be shown (text sensors).
  void set_setup_code(uint32_t code) { this->setup_code_ = code; }
#ifdef USE_HOMEKIT_LOCK_SETUP_SENSOR
  void set_setup_code_sensor(text_sensor::TextSensor *sensor) { this->setup_code_sensor_ = sensor; }
  void set_setup_uri_sensor(text_sensor::TextSensor *sensor) { this->setup_uri_sensor_ = sensor; }
#endif
  void set_port(uint16_t port) { this->port_ = port; }
  void set_max_connections(uint8_t n) { this->max_connections_ = n; }
  void set_command_timeout(uint32_t ms) { this->command_timeout_ = ms; }
  void set_open_on_unlock(bool open) { this->open_on_unlock_ = open; }
  // The same as a setting at runtime; a lock that cannot open is unlocked.
  void set_pull_latch(bool pull) { this->pull_latch_ = pull; }
  // Off: not in the network, no connections, no setup code. The pairings stay. On if nobody calls this.
  void set_enabled(bool enabled);
  // Adds a configured service to the accessory or removes it, also at runtime. Shown if nobody calls this.
  void set_service_shown(OptionalService service, bool shown);

  // Closes all connections, announces the lock again and, as long as it is not paired, generates a new setup code.
  // The pairings stay.
  void restart() { this->restart_requested_ = true; }
  // Forgets all pairings and creates a new accessory identity.
  void reset_pairings();
  bool is_paired() const;

 protected:
  // Storage
  void create_identity_();
  void update_config_number_(uint32_t hash);
  void save_pairing_(size_t slot);
  void clear_pairings_();
  uint32_t database_hash_() const;
  void announce_database_();
  Pairing *find_pairing_(const std::string &id);
  std::string device_id_() const;
  std::string setup_id_() const;
  std::string setup_hash_() const;

  // Setup code
  const SrpParameters &parameters_() const {
    return this->srp_parameters_ != nullptr ? *reinterpret_cast<const SrpParameters *>(this->srp_parameters_)
                                            : *this->generated_;
  }
  void update_setup_code_();
  std::string setup_code_text_() const;
  std::string setup_uri_() const;

  // Network
  void start_server_();
  void stop_server_();
  void accept_();
  void publish_mdns_();
  void update_mdns_();
  bool receive_(Session &s);
  void flush_(Session &s);
  void send_(Session &s, const std::string &data);
  void respond_(Session &s, const char *status, const char *type, const std::string &body);
  void respond_tlv_(Session &s, const std::string &tlv);
  void respond_json_(Session &s, const char *status, const std::string &json);

  // Protocol
  bool parse_request_(Session &s, Request &req);
  void handle_(Session &s, const Request &req);
  void pair_setup_(Session &s, const std::string &body);
  void pair_verify_(Session &s, const std::string &body);
  void pairings_(Session &s, const std::string &body);
  void get_characteristics_(Session &s, const std::string &query);
  void put_characteristics_(Session &s, const std::string &body);
  void prepare_(Session &s, const std::string &body);
  std::string accessories_json_() const;
  std::string json_value_(uint32_t iid) const;
  bool value_(uint32_t iid, int &value) const;
  std::string event_value_(uint32_t iid) const;
  bool hidden_(uint32_t iid) const;
  int write_(Session &s, uint32_t iid, int value);

  // Lock
  void on_lock_state_(lock::LockState state);
  void set_states_(uint8_t current, uint8_t target);
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
  void on_door_state_(optional<bool> open);
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
  void on_door_battery_(float level);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET
  uint32_t outlet_iid_(uint32_t offset) const;
  void on_outlet_state_(bool on, const Session *except = nullptr);
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  void on_outlet_meter_(OutletMeter meter, float value);
#endif
  void notify_(uint32_t iid, const Session *except = nullptr);

  lock::Lock *lock_{nullptr};
#ifdef USE_HOMEKIT_LOCK_BATTERY
  text_sensor::TextSensor *low_battery_{nullptr};
  bool battery_is_low_{false};
#endif
#ifdef USE_HOMEKIT_LOCK_DOORBELL
  binary_sensor::BinarySensor *doorbell_{nullptr};
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR
  binary_sensor::BinarySensor *door_sensor_{nullptr};
  optional<bool> door_open_;  // empty: not known
#endif
#ifdef USE_HOMEKIT_LOCK_DOOR_SENSOR_BATTERY
  sensor::Sensor *door_battery_{nullptr};
  bool door_battery_is_low_{false};
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET
  switch_::Switch *outlet_{nullptr};
  const char *outlet_name_json_{""};
  OutletType outlet_type_{OUTLET_OUTLET};
  bool outlet_on_{false};
  bool outlet_in_use_{false};
#endif
#ifdef USE_HOMEKIT_LOCK_OUTLET_METER
  struct Meter {
    sensor::Sensor *sensor{nullptr};  // nullptr: not part of the accessory
    float value{0};                   // in the unit and with the decimals of METERS
    bool changed{false};              // since the last event
  };
  Meter outlet_meters_[METER_COUNT];
#endif
  const char *name_{""};
  const char *name_json_{""};
  const char *manufacturer_json_{""};
  const char *model_json_{""};
  const char *model_{""};
  const char *firmware_{""};
  const uint8_t *srp_parameters_{nullptr};
#ifdef USE_HOMEKIT_LOCK_SETUP_SENSOR
  text_sensor::TextSensor *setup_code_sensor_{nullptr};
  text_sensor::TextSensor *setup_uri_sensor_{nullptr};
#endif
  uint32_t command_timeout_{20000};
  uint16_t port_{0};
  uint8_t max_connections_{8};
  bool open_on_unlock_{false};
  bool pull_latch_{false};
  bool restart_requested_{false};
  bool enabled_{true};

  Identity identity_{};
  ESPPreferenceObject identity_pref_;
  std::vector<Pairing> pairings_list_;  // MAX_PAIRINGS slots
  ESPPreferenceObject pairing_prefs_[MAX_PAIRINGS];
  uint8_t hidden_services_{0};  // OptionalService
#ifdef USE_HOMEKIT_LOCK_OUTLET
  uint32_t database_hashes_[OUTLET_TYPE_COUNT][SERVICE_COMBINATIONS]{};  // by outlet_type_ and hidden_services_
#else
  uint32_t database_hashes_[1][SERVICE_COMBINATIONS]{};
#endif
  ConfigNumber config_{};  // number 0: before setup()
  ESPPreferenceObject config_pref_;

  std::unique_ptr<socket::ListenSocket> server_;
  std::vector<std::unique_ptr<Session>> sessions_;

  uint32_t setup_code_{0};  // 8 digits, 0: not known (paired, or a code of the YAML that is not shown)
  std::unique_ptr<SrpParameters> generated_;  // for a generated code, from the first pairing attempt on

  // Pairing in progress; only one at a time
  std::unique_ptr<SrpServer> srp_;
  const Session *srp_owner_{nullptr};
  bool srp_verified_{false};
  uint8_t failed_attempts_{0};

  // HAP values: current 0 unlocked, 1 locked, 2 jammed, 3 unknown; target 0/1
  uint8_t current_{3};
  uint8_t target_{1};
  bool pending_{false};  // a HomeKit command has not reached its target yet
  uint32_t pending_since_{0};
};

template<typename... Ts> class RestartAction : public Action<Ts...>, public Parented<HomeKitLock> {
 public:
  void play(const Ts &...x) override { this->parent_->restart(); }
};

template<typename... Ts> class ResetPairingsAction : public Action<Ts...>, public Parented<HomeKitLock> {
 public:
  void play(const Ts &...x) override { this->parent_->reset_pairings(); }
};

}  // namespace esphome::homekit_lock
