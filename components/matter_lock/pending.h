#pragma once

#include <cstdint>

// What still has to be handed over to the CHIP thread because its queue was full. No ESPHome and no Matter in here, so
// that it can be tested on the host: tests/matter_lock.
//
// Normally everything is handed over right away. After a failure only the kind of update is remembered, not its value:
// the later try takes the value of that moment. Until all of them are through, nothing else is tried in between, so the
// full queue gets one attempt per RETRY_INTERVAL_MS and a later update cannot overtake an earlier one of another kind
// that it depends on.
namespace pending {

static constexpr uint32_t RETRY_INTERVAL_MS = 500;

// In the order of the retries: the constant part of a battery before its value, and the state of the contact sensor
// before its endpoint, so that enabling it does not show an old one. The doorbell after its endpoint, otherwise a press
// right after enabling it would be lost.
enum class Item : uint8_t {
  LOCK_STATE,
  AUTO_RELOCK_TIME,  // the only one that is read
  LOW_BATTERY_INIT,
  CONTACT_BATTERY_INIT,
  DOOR_STATE,
  CONTACT_STATE,
  LOW_BATTERY,
  CONTACT_BATTERY,
  CONTACT_ENABLED,
  DOORBELL_ENABLED,
  DOORBELL,
  OUTLET_STATE,
  OUTLET_POWER,  // also voltage and current
  OUTLET_ENERGY,
  COUNT,
};

// `now` is in ms and may overflow. `hand_over(item)` returns false if the queue is full.
class Updates {
 public:
  bool any() const { return this->items_ != 0; }

  // For a new value
  template<typename F> void update(Item item, uint32_t now, F &&hand_over) {
    if (this->any() || !hand_over(item))
      this->add(item, now);
  }

  // For an update that has already failed elsewhere
  void add(Item item, uint32_t now) {
    if (!this->any())
      this->last_try_ = now;
    this->items_ |= mask(item);
  }

  // To be called often while any() is true. Stops at the first failure.
  template<typename F> void retry(uint32_t now, F &&hand_over) {
    if (!this->any() || now - this->last_try_ < RETRY_INTERVAL_MS)
      return;
    this->last_try_ = now;
    for (uint8_t i = 0; i < static_cast<uint8_t>(Item::COUNT); i++) {
      auto item = static_cast<Item>(i);
      if ((this->items_ & mask(item)) == 0)
        continue;
      if (!hand_over(item))
        return;
      this->items_ &= ~mask(item);
    }
  }

 protected:
  static uint16_t mask(Item item) { return 1U << static_cast<uint8_t>(item); }
  static_assert(static_cast<uint8_t>(Item::COUNT) <= 16);

  uint32_t last_try_{0};
  uint16_t items_{0};
};

}  // namespace pending
