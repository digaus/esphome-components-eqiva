#pragma once

#include <cstdint>

// Whether the last report of the door is still current, or whether a later one may have been missed because the
// Bluetooth scan was paused. No ESPHome in here, so that it can be tested on the host: tests/shelly_dw.
//
// The tracker stops the scan for a connect that it starts itself, e.g. to the lock (1 to 20 s), for a firmware update
// and for esp32_ble_tracker.stop_scan. During a connect that was started directly it goes on, but reports can be missed
// as well. The sensor does not repeat a report that was missed, so after a pause only its next one tells the state of
// the door.
namespace shelly_dw_report {

// Without a scan, or between two loops. The tracker starts a scan that has reached its duration (5 minutes) again
// without stopping it, that only takes a moment and is not a pause. While the loop is blocked the scan goes on, but
// after about a second the queue of ESPHome is full and new reports are dropped.
static constexpr uint32_t MAX_GAP_MS = 1000;
// After a blocked loop: reports that are older than the dropped ones are still in the queue, it takes a few loops
static constexpr uint32_t QUEUE_MS = 1000;

class DoorReport {
 public:
  // To be called in every loop. running: the tracker scans. paused: it is stopping the scan, or the ESP is connecting
  // to a device, then reports can be missed even if the tracker still scans. now: in ms, may overflow. Returns true if
  // the last report has just become outdated.
  bool scan(bool running, bool paused, uint32_t now) {
    const bool was_current = this->current_;
    if (now - this->last_loop_ > MAX_GAP_MS) {
      this->old_queue_ = true;
      this->blocked_until_ = now;
    } else if (now - this->blocked_until_ > QUEUE_MS) {
      this->old_queue_ = false;
    }
    this->last_loop_ = now;
    if (paused || now - this->last_running_ > MAX_GAP_MS)
      this->current_ = false;
    if (running)
      this->last_running_ = now;
    return was_current && !this->current_;
  }

  // To be called for every report of the door, also a repeated one. It does not count if a later one may already have
  // been missed: during a pause, or from the queue after a blocked loop. Returns true if the last one was outdated and
  // this one counts.
  bool report(bool running, bool paused, uint32_t now) {
    this->scan(running, paused, now);  // may have changed since the last loop
    if (!running || paused || this->old_queue_ || this->current_)
      return false;
    this->current_ = true;
    return true;
  }

  bool current() const { return this->current_; }

 protected:
  uint32_t last_running_{0};
  uint32_t last_loop_{0};
  uint32_t blocked_until_{0};
  bool old_queue_{false};
  bool current_{false};
};

}  // namespace shelly_dw_report
