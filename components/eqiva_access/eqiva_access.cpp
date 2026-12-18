#include "eqiva_access.h"

#include "esphome/core/log.h"
#include "esphome/core/time.h"

#include <cctype>
#include <cstring>
#include <ctime>

namespace esphome::eqiva_access {

static const char *const TAG = "eqiva_access";
static constexpr time_t MIN_VALID_TIME = 1704067200;  // 2024-01-01, same as eqiva_key_ble
static constexpr size_t HA_STATE_MAX = 255;           // Home Assistant rejects longer states
static const char RIGHTS_LETTER[] = {'B', 'T', 'P'};

static std::string lower(const std::string &s) {
  std::string out = s;
  for (char &c : out) c = (char) std::tolower((unsigned char) c);
  return out;
}

static bool isEmpty(const StoredEntry &e) { return e.version != STORE_VERSION || e.key[0] == '\0'; }

static void toWeek(const StoredEntry &e, eq3admin::DayProgram week[eq3admin::DAYS]) {
  for (int d = 0; d < eq3admin::DAYS; d++) {
    week[d] = eq3admin::DayProgram();
    week[d].count = e.count[d];
    for (int i = 0; i < e.count[d] && i < eq3admin::MAX_WRITE_PERIODS; i++) {
      week[d].from[i] = e.from[d][i];
      week[d].until[i] = e.until[d][i];
    }
  }
}

// A slot loaded from flash is used only if it is consistent; anything else counts as empty.
static bool plausible(const StoredEntry &e) {
  if (memchr(e.key, '\0', sizeof(e.key)) == nullptr || !validKey(std::string(e.key)) || e.rights > PERMANENT) {
    return false;
  }
  for (int d = 0; d < eq3admin::DAYS; d++) {
    if (e.count[d] > eq3admin::MAX_WRITE_PERIODS) {
      return false;
    }
    for (int i = 0; i < e.count[d]; i++) {
      if (e.from[d][i] >= e.until[d][i] || e.until[d][i] > 24 * 60) {
        return false;
      }
    }
  }
  return true;
}

void EqivaAccess::setup() {
  const uint32_t base = fnv1_hash("eqiva_access");
  this->slots_.assign(this->max_entries_, StoredEntry());
  this->prefs_.reserve(this->max_entries_);
  int used = 0;
  for (int slot = 0; slot < this->max_entries_; slot++) {
    this->prefs_.push_back(global_preferences->make_preference<StoredEntry>(base ^ (uint32_t) (slot + 1), true));
    StoredEntry e;
    if (!this->prefs_[slot].load(&e) || isEmpty(e)) {
      continue;
    }
    if (!plausible(e)) {
      ESP_LOGW(TAG, "Slot %d: stored entry is invalid, ignored", slot);
      continue;
    }
    this->slots_[slot] = e;
    used++;
  }
  // Slots above max_entries (left over after lowering it) would hide their entries: a blocked finger
  // would turn "unknown" and could open with unknown: allow. Clear them instead of ignoring them.
  for (int slot = this->max_entries_; slot < MAX_SLOTS; slot++) {
    ESPPreferenceObject pref = global_preferences->make_preference<StoredEntry>(base ^ (uint32_t) (slot + 1), true);
    StoredEntry e;
    if (!pref.load(&e) || isEmpty(e)) {
      continue;
    }
    const std::string shown = memchr(e.key, '\0', sizeof(e.key)) != nullptr ? sanitizeKey(e.key) : std::string("?");
    ESP_LOGW(TAG, "Slot %d is above max_entries (%u): entry '%s' removed", slot, (unsigned) this->max_entries_,
             shown.c_str());
    StoredEntry empty;
    if (!pref.save(&empty)) {
      ESP_LOGW(TAG, "Slot %d: clearing failed", slot);
    }
  }
  ESP_LOGD(TAG, "Loaded %d of %u entries", used, (unsigned) this->max_entries_);
  this->publish_entries_();
}

void EqivaAccess::dump_config() {
  int used = 0;
  for (const StoredEntry &e : this->slots_) {
    if (!isEmpty(e)) used++;
  }
  ESP_LOGCONFIG(TAG, "Eqiva Access:");
  ESP_LOGCONFIG(TAG, "  Entries: %d of %u", used, (unsigned) this->max_entries_);
  LOG_TEXT_SENSOR("  ", "Entries", this->entries_sensor_);
  LOG_TEXT_SENSOR("  ", "Program", this->program_sensor_);
  LOG_TEXT_SENSOR("  ", "Event", this->event_sensor_);
}

int EqivaAccess::find_(const std::string &key) const {
  for (size_t i = 0; i < this->slots_.size(); i++) {
    if (!isEmpty(this->slots_[i]) && key == this->slots_[i].key) {
      return (int) i;
    }
  }
  return -1;
}

void EqivaAccess::save_(int slot) {
  // Reaches flash at the next preferences sync (flash_write_interval) or on shutdown.
  if (!this->prefs_[slot].save(&this->slots_[slot])) {
    ESP_LOGW(TAG, "Slot %d: saving failed", slot);
  }
}

void EqivaAccess::publish_entries_() {
  std::string out;
  for (const StoredEntry &e : this->slots_) {
    if (isEmpty(e)) {
      continue;
    }
    if (!out.empty()) {
      out += ';';
    }
    out += e.key;
    out += '=';
    out += RIGHTS_LETTER[e.rights];
  }
  if (out.size() > HA_STATE_MAX && !this->entries_warned_) {
    this->entries_warned_ = true;
    ESP_LOGW(TAG, "Access Entries has %u characters; Home Assistant ignores states over 255 (the web UI is unaffected)",
             (unsigned) out.size());
  }
  if (this->entries_sensor_ != nullptr) {
    this->entries_sensor_->publish_state(out);
  }
}

void EqivaAccess::publish_event_(const std::string &event) {
  if (this->event_sensor_ != nullptr) {
    this->event_sensor_->publish_state(event);
  }
}

void EqivaAccess::error_(const std::string &key, const char *reason) {
  const std::string shown = sanitizeKey(key);  // invalid keys come from lambdas: keep the event ASCII
  ESP_LOGE(TAG, "Entry '%s': %s", shown.c_str(), reason);
  this->publish_event_("error:" + shown);
}

bool EqivaAccess::set(const std::string &key, const std::string &rights, const std::string &program) {
  if (!validKey(key)) {
    this->error_(key, "invalid key (1-31 of A-Z a-z 0-9 _ . : @ -)");
    return false;
  }
  const std::string r = lower(rights);
  uint8_t level;
  if (r == "permanent") {
    level = PERMANENT;
  } else if (r == "timed") {
    level = TIMED;
  } else if (r == "blocked") {
    level = BLOCKED;
  } else {
    this->error_(key, "unknown rights (permanent, timed or blocked)");
    return false;
  }
  StoredEntry e;
  e.version = STORE_VERSION;
  e.rights = level;
  memcpy(e.key, key.data(), key.size());  // validKey: at most KEY_MAX, rest stays '\0'
  if (level == TIMED) {
    eq3admin::DayProgram week[eq3admin::DAYS];
    std::string err;
    if (!eq3admin::parseUserProgram(program, week, err)) {
      ESP_LOGE(TAG, "Entry '%s': program '%s': %s", key.c_str(), program.c_str(), err.c_str());
      this->publish_event_("error:" + key);
      return false;
    }
    for (int d = 0; d < eq3admin::DAYS; d++) {
      if (week[d].count > eq3admin::MAX_WRITE_PERIODS) {
        this->error_(key, "more than 3 periods on a day");
        return false;
      }
      e.count[d] = week[d].count;
      for (int i = 0; i < week[d].count; i++) {
        e.from[d][i] = week[d].from[i];
        e.until[d][i] = week[d].until[i];
      }
    }
  }
  int slot = this->find_(key);
  if (slot < 0) {
    for (size_t i = 0; i < this->slots_.size(); i++) {
      if (isEmpty(this->slots_[i])) {
        slot = (int) i;
        break;
      }
    }
  }
  if (slot < 0) {
    this->error_(key, "full (max_entries reached)");
    return false;
  }
  this->slots_[slot] = e;
  this->save_(slot);
  ESP_LOGI(TAG, "Entry '%s' set to %s (slot %d)", key.c_str(), r.c_str(), slot);
  this->publish_entries_();
  this->request(key);
  return true;
}

bool EqivaAccess::remove(const std::string &key) {
  const int slot = this->find_(key);
  if (slot < 0) {
    ESP_LOGD(TAG, "Entry '%s' not found, nothing to remove", key.c_str());
    return false;
  }
  this->slots_[slot] = StoredEntry();
  this->save_(slot);
  ESP_LOGI(TAG, "Entry '%s' removed", key.c_str());
  this->publish_entries_();
  return true;
}

int EqivaAccess::remove_prefix(const std::string &prefix) {
  if (prefix.empty()) {
    ESP_LOGE(TAG, "remove_prefix with an empty prefix refused");
    return 0;
  }
  int removed = 0;
  for (size_t i = 0; i < this->slots_.size(); i++) {
    if (!isEmpty(this->slots_[i]) && strncmp(this->slots_[i].key, prefix.c_str(), prefix.size()) == 0) {
      this->slots_[i] = StoredEntry();
      this->save_((int) i);
      removed++;
    }
  }
  ESP_LOGI(TAG, "%d entries with prefix '%s' removed", removed, prefix.c_str());
  if (removed > 0) {
    this->publish_entries_();
  }
  return removed;
}

void EqivaAccess::request(const std::string &key) {
  const int slot = this->find_(key);
  std::string out = key + "=";
  if (slot < 0) {
    out += "U: none";
  } else {
    const StoredEntry &e = this->slots_[slot];
    out += RIGHTS_LETTER[e.rights];
    out += ": ";
    if (e.rights == TIMED) {
      eq3admin::DayProgram week[eq3admin::DAYS];
      toWeek(e, week);
      out += eq3admin::formatUserProgram(week);
    } else {
      out += "none";
    }
  }
  if (out.size() > HA_STATE_MAX && !this->program_warned_) {
    this->program_warned_ = true;
    ESP_LOGW(TAG, "Access Program has %u characters; Home Assistant ignores states over 255 (the web UI is unaffected)",
             (unsigned) out.size());
  }
  ESP_LOGD(TAG, "Program: %s", out.c_str());
  if (this->program_sensor_ != nullptr) {
    this->program_sensor_->publish_state(out);
  }
}

bool EqivaAccess::allowed(const std::string &key, bool unknown_allowed) {
  const int slot = this->find_(key);
  bool ok = false;
  const char *reason = "";
  if (slot < 0) {
    ok = unknown_allowed;
    reason = "unknown";
  } else {
    const StoredEntry &e = this->slots_[slot];
    if (e.rights == PERMANENT) {
      ok = true;
    } else if (e.rights == BLOCKED) {
      reason = "blocked";
    } else {
      const time_t now = ::time(nullptr);
      if (now < MIN_VALID_TIME) {
        reason = "notime";  // fail-closed without a valid clock
      } else {
        // Local time of the time: component's timezone. Never localtime(): it is UTC on the device.
        const ESPTime t = ESPTime::from_epoch_local(now);
        const int day = (t.day_of_week + 5) % 7;  // ESPTime: Sunday = 1 -> 0 = Monday
        const int minute = t.hour * 60 + t.minute;
        eq3admin::DayProgram week[eq3admin::DAYS];
        toWeek(e, week);
        ok = allowedAt(week, day, minute);
        reason = "time";
        ESP_LOGD(TAG, "Entry '%s': local day %d (0 = Mo), %02d:%02d", key.c_str(), day, t.hour, t.minute);
      }
    }
  }
  const std::string shown = sanitizeKey(key);  // a valid key stays as is
  const std::string event = ok ? "allowed:" + shown : "denied:" + shown + ":" + reason;
  ESP_LOGI(TAG, "%s", event.c_str());
  this->publish_event_(event);
  return ok;
}

}  // namespace esphome::eqiva_access
