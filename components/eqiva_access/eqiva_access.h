#pragma once

#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"

#include <string>
#include <vector>

#include "access_util.h"

namespace esphome::eqiva_access {

// Access entries: a key ("finger:3", "ha:dirk", ...) -> rights and, for timed rights, a week program.
// The ESP decides itself whether an opener it checks (fingerprint, HA user, ...) may open the lock.

enum Rights : uint8_t { BLOCKED = 0, TIMED = 1, PERMANENT = 2 };  // same order as the lock's rights
static constexpr uint8_t STORE_VERSION = 1;
static constexpr int KEY_MAX = 31;
static constexpr int MAX_SLOTS = 50;  // schema maximum of max_entries; setup() clears stored slots above max_entries

// One preference per slot (trivially copyable). A struct change must bump STORE_VERSION:
// a stored slot with another version is treated as empty.
struct StoredEntry {
  uint8_t version{0};  // != STORE_VERSION -> empty slot
  uint8_t rights{BLOCKED};
  char key[KEY_MAX + 1]{};  // '\0' -> empty slot
  uint8_t count[eq3admin::DAYS]{};
  uint16_t from[eq3admin::DAYS][eq3admin::MAX_WRITE_PERIODS]{};
  uint16_t until[eq3admin::DAYS][eq3admin::MAX_WRITE_PERIODS]{};
};

class EqivaAccess : public Component {
 public:
  void setup() override;  // load slots, publish entries
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_max_entries(uint8_t n) { this->max_entries_ = n; }
  void set_entries_sensor(text_sensor::TextSensor *s) { this->entries_sensor_ = s; }
  void set_program_sensor(text_sensor::TextSensor *s) { this->program_sensor_ = s; }
  void set_event_sensor(text_sensor::TextSensor *s) { this->event_sensor_ = s; }

  // Stores (or overwrites) an entry. rights: permanent | timed | blocked (case-insensitive);
  // program: lock user-program grammar, used for timed only. False (and event "error:<key>") on
  // an invalid key/rights/program or when all slots are used.
  bool set(const std::string &key, const std::string &rights, const std::string &program);
  // Removes an entry; an unknown key is a no-op.
  bool remove(const std::string &key);
  // Removes every entry whose key starts with `prefix` (refused for ""). Returns the count.
  int remove_prefix(const std::string &prefix);
  // Publishes "Access Program" = "<key>=<P|T|B|U>: <program>".
  void request(const std::string &key);
  // Decision for an opener; publishes "Access Event". Unknown keys -> unknown_allowed.
  bool allowed(const std::string &key, bool unknown_allowed);

 protected:
  int find_(const std::string &key) const;
  void save_(int slot);
  void publish_entries_();
  void publish_event_(const std::string &event);
  void error_(const std::string &key, const char *reason);

  uint8_t max_entries_{20};
  std::vector<StoredEntry> slots_;
  std::vector<ESPPreferenceObject> prefs_;
  text_sensor::TextSensor *entries_sensor_{nullptr};
  text_sensor::TextSensor *program_sensor_{nullptr};
  text_sensor::TextSensor *event_sensor_{nullptr};
  bool entries_warned_{false};
  bool program_warned_{false};
};

template<typename... Ts> class EqivaAccessSetAction : public Action<Ts...>, public Parented<EqivaAccess> {
  TEMPLATABLE_VALUE(std::string, key)
  TEMPLATABLE_VALUE(std::string, rights)
  TEMPLATABLE_VALUE(std::string, program)
 public:
  void play(const Ts &...x) override {
    this->parent_->set(this->key_.value(x...), this->rights_.value(x...), this->program_.value(x...));
  }
};

template<typename... Ts> class EqivaAccessRemoveAction : public Action<Ts...>, public Parented<EqivaAccess> {
  TEMPLATABLE_VALUE(std::string, key)
 public:
  void play(const Ts &...x) override { this->parent_->remove(this->key_.value(x...)); }
};

template<typename... Ts> class EqivaAccessRemovePrefixAction : public Action<Ts...>, public Parented<EqivaAccess> {
  TEMPLATABLE_VALUE(std::string, prefix)
 public:
  void play(const Ts &...x) override { this->parent_->remove_prefix(this->prefix_.value(x...)); }
};

template<typename... Ts> class EqivaAccessRequestAction : public Action<Ts...>, public Parented<EqivaAccess> {
  TEMPLATABLE_VALUE(std::string, key)
 public:
  void play(const Ts &...x) override { this->parent_->request(this->key_.value(x...)); }
};

template<typename... Ts> class EqivaAllowedCondition : public Condition<Ts...>, public Parented<EqivaAccess> {
  TEMPLATABLE_VALUE(std::string, key)
 public:
  void set_unknown_allowed(bool allowed) { this->unknown_allowed_ = allowed; }
  bool check(const Ts &...x) override { return this->parent_->allowed(this->key_.value(x...), this->unknown_allowed_); }

 protected:
  bool unknown_allowed_{false};
};

}  // namespace esphome::eqiva_access
