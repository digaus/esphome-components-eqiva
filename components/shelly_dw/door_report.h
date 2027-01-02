#pragma once

#include <cstdint>

// Whether the last report of the door is still current, or whether a later one may have been missed because the
// Bluetooth scan was paused. No ESPHome in here, so that it can be tested on the host: tests/shelly_dw.
//
// The tracker stops the scan for every connect to a device, e.g. the lock (1 to 20 s), for a firmware update and for
// esp32_ble_tracker.stop_scan. The sensor does not repeat a report that was missed, so after a pause only its next one
// tells the state of the door.
namespace shelly_dw_report {

// The tracker also starts a scan that has reached its duration (5 minutes) again, without stopping it. That only takes
// a moment and is not a pause, unless something delays the start.
static constexpr uint32_t MAX_RESTART_MS = 1000;

class DoorReport {
 public:
  // To be called in every loop with the state of the tracker. now: in ms, may overflow. Returns true if the last report
  // has just become outdated.
  bool scan(bool running, bool stopping, uint32_t now) {
    const bool was_current = this->current_;
    // Running before and now: no pause, even if the loop was blocked for a while
    if (!(running && this->running_) && (stopping || now - this->last_running_ > MAX_RESTART_MS))
      this->current_ = false;
    this->running_ = running;
    if (running)
      this->last_running_ = now;
    return was_current && !this->current_;
  }

  // To be called for every report of the door, also a repeated one. Not running: it still comes in while the scan is
  // being stopped, so a later one can already be missed. Returns true if the last one was outdated.
  bool report(bool running, uint32_t now) {
    if (!running)
      return false;
    this->scan(true, false, now);  // the scan may have started again since the last loop
    if (this->current_)
      return false;
    this->current_ = true;
    return true;
  }

  bool current() const { return this->current_; }

 protected:
  uint32_t last_running_{0};
  bool running_{false};
  bool current_{false};
};

}  // namespace shelly_dw_report
