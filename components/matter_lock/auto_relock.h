#pragma once

#include <algorithm>
#include <cstdint>

// When to lock because of the Matter DoorLock attribute AutoRelockTime (5.2.9.22: "number of seconds to wait after
// unlocking a lock before it automatically locks again. 0=disabled. If set, unlock operations from any source will be
// timed."). No ESPHome and no Matter in here, so that it can be tested on the host: tests/matter_lock.
//
// The countdown runs while the lock is unlocked, AutoRelockTime is not 0 and the door, if there is a sensor, is closed.
// So it starts again whenever the door closes, and by itself after a restart; nothing has to be stored.
// Deliberate deviations from the spec:
// - With a door sensor it never locks while the door is open or its state is unknown or outdated (then it may be open).
// - It takes at least MIN_DELAY_S.
// - It gives up after MAX_ATTEMPTS.
namespace auto_relock {

// Apple Home writes 1 s for "immediately": leaves the time to open the door after unlocking it, and lets it latch after
// it has been closed.
static constexpr uint32_t MIN_DELAY_S = 5;
// Attempts in a row that do not end in LOCKED, e.g. because the bolt is blocked. Counted are only the own calls of
// lock(): a lock may also report LOCKING when it is opened while unlocked, that neither counts nor resets. Reset by
// LOCKED, UNLOCKING, an unlock command, the open door and a new AutoRelockTime.
// An attempt that the lock does not react to at all is not repeated, that would need a timeout of its own. The next
// countdown then starts with the next change, e.g. when the door closes again.
static constexpr uint8_t MAX_ATTEMPTS = 3;
// The lock has to report LOCKED within this time for it to count as the result of the automatic locking.
static constexpr uint32_t RESULT_TIMEOUT_MS = 60000;

enum class Lock : uint8_t { UNKNOWN, LOCKED, LOCKING, UNLOCKED, UNLOCKING, JAMMED };  // UNLOCKED: also open
enum class Door : uint8_t { NO_SENSOR, UNKNOWN, OUTDATED, OPEN, CLOSED };  // OUTDATED: may have been opened since
enum class Change : uint8_t { NONE, STARTED, CANCELLED, GAVE_UP };

class AutoRelock {
 public:
  // To be called with the current values whenever one of them changes; calling it more often does no harm.
  // now: ms since the start, 64 bit, so neither a large AutoRelockTime nor a long uptime can overflow.
  Change update(uint64_t now, uint32_t seconds, Lock lock, Door door) {
    const bool was_ready = this->blocker() == nullptr;
    const bool new_time = seconds != this->seconds_;
    bool gave_up = false;
    this->seconds_ = seconds;
    this->door_ = door;
    if (new_time || door == Door::OPEN)
      this->attempts_ = 0;
    // Unknown (e.g. while reconnecting) keeps the last state: it neither cancels nor restarts, but see due()
    this->lock_known_ = lock != Lock::UNKNOWN;
    if (this->lock_known_ && lock != this->lock_) {
      if (lock == Lock::LOCKED)
        this->automatic_ = this->locking_ && now < this->result_until_;
      if (lock != Lock::LOCKING)
        this->locking_ = false;
      if (lock == Lock::LOCKED || lock == Lock::UNLOCKING)
        this->attempts_ = 0;
      gave_up = lock == Lock::UNLOCKED && this->attempts_ >= MAX_ATTEMPTS;
      this->lock_ = lock;
    }

    if (gave_up)
      return Change::GAVE_UP;
    if (this->blocker() != nullptr) {
      if (!this->running_)
        return Change::NONE;
      this->running_ = false;
      return Change::CANCELLED;
    }
    if (was_ready && !new_time)
      return Change::NONE;
    return this->start_(now);
  }

  // To be called before an unlock command is carried out. The lock may be unlocked already and then not change its
  // state, so the time starts again here. Otherwise a countdown just ending could also replace the pending command.
  Change unlock_command(uint64_t now) {
    this->attempts_ = 0;
    this->locking_ = false;
    return this->blocker() == nullptr ? this->start_(now) : Change::NONE;
  }

  // True from the end of the countdown until attempt() or until something cancels it. Waits while the lock state is
  // unknown.
  bool due(uint64_t now) const { return this->running_ && this->lock_known_ && now >= this->due_at_; }
  // To be called when due() is true, right before locking.
  void attempt(uint64_t now) {
    this->running_ = false;
    this->attempts_++;
    this->locking_ = true;
    this->result_until_ = now + RESULT_TIMEOUT_MS;
  }

  bool running() const { return this->running_; }
  uint32_t delay_s() const { return std::max(this->seconds_, MIN_DELAY_S); }

  // What prevents the countdown, nullptr = nothing.
  const char *blocker() const {
    if (this->seconds_ == 0)
      return "AutoRelockTime is 0";
    if (this->lock_ == Lock::JAMMED)
      return "the lock is jammed";
    if (this->lock_ != Lock::UNLOCKED)
      return "the lock is locked or moving";
    if (this->door_ == Door::OPEN)
      return "the door is open";
    if (this->door_ == Door::UNKNOWN)
      return "the door state is unknown";
    if (this->door_ == Door::OUTDATED)
      return "the door may have been opened since its last report";
    if (this->attempts_ >= MAX_ATTEMPTS)
      return "too many attempts";
    return nullptr;
  }

  // True once after the lock has become LOCKED because of attempt().
  bool take_automatic() {
    const bool automatic = this->automatic_;
    this->automatic_ = false;
    return automatic;
  }
  // Somebody else has sent a lock command: the next LOCKED is not ours.
  void forget_automatic() { this->locking_ = false; }

 protected:
  Change start_(uint64_t now) {
    this->running_ = true;
    this->locking_ = false;
    this->due_at_ = now + uint64_t{this->delay_s()} * 1000;
    return Change::STARTED;
  }

  uint64_t due_at_{0};
  uint64_t result_until_{0};
  uint32_t seconds_{0};
  Lock lock_{Lock::UNKNOWN};  // last known state
  Door door_{Door::UNKNOWN};
  uint8_t attempts_{0};
  bool lock_known_{false};
  bool running_{false};
  bool locking_{false};    // after attempt(), no result yet
  bool automatic_{false};  // for take_automatic()
};

}  // namespace auto_relock
