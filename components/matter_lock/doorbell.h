#pragma once

#include <cstdint>

// When a state of the doorbell button is a press for the Matter Switch cluster (0x003B, application cluster spec 1.13).
// No ESPHome and no Matter in here, so that it can be tested on the host: tests/matter_lock.
//
// The cluster only has the feature MomentarySwitch. So its only event is InitialPress, sent when the button goes down;
// the release only changes CurrentPosition.
namespace doorbell {

// A press that could not be handed over to Matter within this time is dropped: better no ring than a late one.
static constexpr uint32_t MAX_DELAY_MS = 2000;

enum class State : uint8_t { UNKNOWN, RELEASED, PRESSED };

// What is handed over, as bits
static constexpr uint8_t DOWN = 1;  // CurrentPosition: 1 = pressed, 0 = idle, also while unknown
static constexpr uint8_t RING = 2;  // send InitialPress; without DOWN the button has been released again already

class Button {
 public:
  // To be called with every state of the button, also while the endpoint is disabled. It rings only from RELEASED to
  // PRESSED on an enabled endpoint. So neither the first state rings (a normally closed button without a cable is
  // always PRESSED) nor enabling the endpoint while the button is held.
  void update(State state, bool enabled, uint32_t now) {
    if (this->state_ == State::RELEASED && state == State::PRESSED && enabled) {
      this->ring_ = true;
      this->pressed_at_ = now;
    }
    this->state_ = state;
  }

  // What to hand over now
  uint8_t value(uint32_t now) const {
    const uint8_t down = this->state_ == State::PRESSED ? DOWN : 0;
    return this->ring_ && now - this->pressed_at_ <= MAX_DELAY_MS ? down | RING : down;
  }
  // To be called after `value` has been handed over. Returns whether that was too late for a press.
  bool handed_over(uint8_t value) {
    const bool dropped = this->ring_ && (value & RING) == 0;
    this->ring_ = false;
    return dropped;
  }

 protected:
  uint32_t pressed_at_{0};
  State state_{State::UNKNOWN};
  bool ring_{false};
};

}  // namespace doorbell
