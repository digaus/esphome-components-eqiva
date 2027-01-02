// Host test of components/matter_lock/auto_relock.h. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Icomponents/matter_lock tests/matter_lock/auto_relock_test.cpp \
//   -o /tmp/auto_relock_test && /tmp/auto_relock_test
#include "auto_relock.h"

#include <cstdio>
#include <cstring>

using namespace auto_relock;

static int failures = 0;
#define CHECK(condition) \
  do { \
    if (!(condition)) { \
      printf("FAIL %s, line %d: %s\n", __func__, __LINE__, #condition); \
      failures++; \
    } \
  } while (0)

// Feeds single changes at a simulated time, like the callbacks of the component.
struct Sim {
  AutoRelock relock;
  uint64_t now{1000};
  uint32_t seconds{0};
  Lock lock{Lock::UNKNOWN};
  Door door{Door::UNKNOWN};
  bool condition{true};  // auto_relock_condition

  Sim(uint32_t seconds, Lock lock, Door door) : seconds(seconds), lock(lock), door(door) { this->update(); }
  Change update() { return this->relock.update(this->now, this->seconds, this->lock, this->door); }
  Change set(Lock value) {
    this->lock = value;
    return this->update();
  }
  Change set(Door value) {
    this->door = value;
    return this->update();
  }
  Change unlock_command() { return this->relock.unlock_command(this->now); }
  // The lock tries and fails, or it is opened while unlocked and reports that as LOCKING
  Change locking_and_back() {
    CHECK(this->set(Lock::LOCKING) != Change::STARTED);
    return this->set(Lock::UNLOCKED);
  }
  Change time(uint32_t value) {
    this->seconds = value;
    return this->update();
  }
  // Runs the loop for that long. Returns after how many ms it has locked, -1 = not at all.
  int64_t run(uint64_t ms) {
    int64_t locked = -1;
    for (uint64_t i = 0; i <= ms; i += 100) {
      CHECK(this->relock.update(this->now + i, this->seconds, this->lock, this->door) == Change::NONE);
      if (this->relock.due(this->now + i) && this->condition) {
        this->relock.attempt(this->now + i);
        CHECK(!this->relock.due(this->now + i));
        CHECK(locked == -1);
        CHECK(this->lock == Lock::UNLOCKED);
        CHECK(this->door == Door::CLOSED || this->door == Door::NO_SENSOR);
        locked = static_cast<int64_t>(i);
      }
    }
    this->now += ms;
    return locked;
  }
  bool blocked_by(const char *text) const {
    return this->relock.blocker() != nullptr && strstr(this->relock.blocker(), text) != nullptr;
  }
};

static const Door CLOSED_OR_NO_SENSOR[] = {Door::CLOSED, Door::NO_SENSOR};

// A, B: unlocked without the door being opened, minimum delay, only once
static void test_unlock() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim immediately(1, Lock::LOCKED, door);
    CHECK(!immediately.relock.running());
    CHECK(immediately.set(Lock::UNLOCKING) == Change::NONE);
    CHECK(immediately.run(20000) == -1);
    CHECK(immediately.set(Lock::UNLOCKED) == Change::STARTED);
    CHECK(immediately.relock.delay_s() == 5);
    CHECK(immediately.run(20000) == 5000);
    CHECK(immediately.run(3600000) == -1);  // still UNLOCKED: not again

    Sim minimum(5, Lock::UNLOCKED, door);
    CHECK(minimum.run(20000) == 5000);
    Sim above(6, Lock::UNLOCKED, door);
    CHECK(above.run(20000) == 6000);
    Sim minute(60, Lock::UNLOCKED, door);
    CHECK(minute.run(100000) == 60000);
    Sim half_hour(1800, Lock::UNLOCKED, door);
    CHECK(half_hour.run(2000000) == 1800000);
    Sim off(0, Lock::UNLOCKED, door);
    CHECK(!off.relock.running());
    CHECK(off.run(100000) == -1);
  }
}

// A: the door
static void test_door() {
  Sim s(60, Lock::LOCKED, Door::CLOSED);
  CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);
  CHECK(s.run(59000) == -1);
  CHECK(s.set(Door::OPEN) == Change::CANCELLED);
  CHECK(s.blocked_by("door is open"));
  CHECK(s.run(600000) == -1);
  CHECK(s.set(Door::CLOSED) == Change::STARTED);  // the full time again
  CHECK(s.run(100000) == 60000);

  // Bounce: counts from the last closing
  Sim bounce(1, Lock::UNLOCKED, Door::OPEN);
  CHECK(bounce.set(Door::CLOSED) == Change::STARTED);
  CHECK(bounce.run(4900) == -1);
  CHECK(bounce.set(Door::OPEN) == Change::CANCELLED);
  CHECK(bounce.run(200) == -1);
  CHECK(bounce.set(Door::CLOSED) == Change::STARTED);
  CHECK(bounce.run(20000) == 5000);

  // Opened and closed again although the lock has not reacted to the locking
  CHECK(bounce.set(Door::OPEN) == Change::NONE);
  CHECK(bounce.set(Door::CLOSED) == Change::STARTED);
  CHECK(bounce.run(20000) == 5000);

  // Closed while still unlocking: from UNLOCKED on
  Sim moving(1, Lock::UNLOCKING, Door::OPEN);
  CHECK(moving.set(Door::CLOSED) == Change::NONE);
  CHECK(moving.run(20000) == -1);
  CHECK(moving.set(Lock::UNLOCKED) == Change::STARTED);
  CHECK(moving.run(20000) == 5000);

  // Unlocked with the door open
  Sim open(1, Lock::LOCKED, Door::OPEN);
  CHECK(open.set(Lock::UNLOCKED) == Change::NONE);
  CHECK(open.run(20000) == -1);
  CHECK(open.set(Door::CLOSED) == Change::STARTED);
}

// C: AutoRelockTime changes
static void test_time_change() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(60, Lock::UNLOCKED, door);
    CHECK(s.run(50000) == -1);
    CHECK(s.time(300) == Change::STARTED);  // from now
    CHECK(s.run(299000) == -1);
    CHECK(s.time(300) == Change::NONE);  // written again, not changed
    CHECK(s.run(20000) == 1000);

    Sim shorter(1800, Lock::UNLOCKED, door);
    CHECK(shorter.run(600000) == -1);
    CHECK(shorter.time(1) == Change::STARTED);
    CHECK(shorter.run(20000) == 5000);
    CHECK(shorter.time(60) == Change::STARTED);  // the lock has not reacted: also after the countdown
    CHECK(shorter.run(100000) == 60000);

    Sim off(60, Lock::UNLOCKED, door);
    CHECK(off.run(50000) == -1);
    CHECK(off.time(0) == Change::CANCELLED);
    CHECK(off.blocked_by("AutoRelockTime"));
    CHECK(off.run(100000) == -1);
    CHECK(off.time(1) == Change::STARTED);  // switched on while unlocked
    CHECK(off.run(20000) == 5000);

    // Largest value: 2^32 - 1 s, about 136 years
    Sim max(UINT32_MAX, Lock::UNLOCKED, door);
    CHECK(max.relock.running());
    const uint64_t due = 1000 + uint64_t{UINT32_MAX} * 1000;
    CHECK(!max.relock.due(due - 1));
    CHECK(max.relock.due(due));
    // Values whose ms wrap around to something small in 32 bit
    Sim wrap(4294968, Lock::UNLOCKED, door);
    CHECK(wrap.run(100000) == -1);
    CHECK(wrap.relock.running());
  }
  // Switching it on must not lock an open door, a locked or a moving lock
  Sim open(0, Lock::UNLOCKED, Door::OPEN);
  CHECK(open.time(1) == Change::NONE);
  Sim locked(0, Lock::LOCKED, Door::CLOSED);
  CHECK(locked.time(1) == Change::NONE);
  Sim unlocking(0, Lock::UNLOCKING, Door::CLOSED);
  CHECK(unlocking.time(1) == Change::NONE);
}

// D: the lock moves during the countdown
static void test_lock_states() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(60, Lock::UNLOCKED, door);
    CHECK(s.run(50000) == -1);
    CHECK(s.set(Lock::UNLOCKING) == Change::CANCELLED);  // unlocked or opened again
    CHECK(s.run(100000) == -1);
    CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);
    CHECK(s.run(59000) == -1);
    CHECK(s.set(Lock::LOCKING) == Change::CANCELLED);
    CHECK(s.set(Lock::LOCKED) == Change::NONE);
    CHECK(s.run(100000) == -1);

    Sim locked(60, Lock::UNLOCKED, door);
    CHECK(locked.set(Lock::LOCKED) == Change::CANCELLED);
    CHECK(locked.run(100000) == -1);

    Sim jammed(60, Lock::UNLOCKED, door);
    CHECK(jammed.set(Lock::JAMMED) == Change::CANCELLED);
    CHECK(jammed.blocked_by("jammed"));
    CHECK(jammed.run(100000) == -1);
  }
}

// E: the lock state becomes unknown
static void test_lock_unknown() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(1800, Lock::UNLOCKED, door);
    for (int i = 0; i < 17; i++) {  // 17 * 100 s
      CHECK(s.run(50000) == -1);
      CHECK(s.set(Lock::UNKNOWN) == Change::NONE);
      CHECK(s.run(50000) == -1);
      CHECK(s.set(Lock::UNLOCKED) == Change::NONE);
      CHECK(s.set(Lock::UNLOCKED) == Change::NONE);
    }
    CHECK(s.run(200000) == 100000);

    // Due while unknown: as soon as it is known
    Sim wait(60, Lock::UNLOCKED, door);
    CHECK(wait.set(Lock::UNKNOWN) == Change::NONE);
    CHECK(wait.run(600000) == -1);
    CHECK(wait.relock.running());
    CHECK(wait.set(Lock::UNLOCKED) == Change::NONE);
    CHECK(wait.run(1000) == 0);

    Sim locked(60, Lock::UNLOCKED, door);
    locked.set(Lock::UNKNOWN);
    CHECK(locked.run(600000) == -1);
    CHECK(locked.set(Lock::LOCKED) == Change::CANCELLED);
    CHECK(locked.run(600000) == -1);

    Sim off(60, Lock::UNLOCKED, door);
    off.set(Lock::UNKNOWN);
    CHECK(off.run(600000) == -1);
    CHECK(off.time(0) == Change::CANCELLED);
  }
  Sim open(60, Lock::UNLOCKED, Door::CLOSED);
  open.set(Lock::UNKNOWN);
  CHECK(open.run(600000) == -1);
  CHECK(open.set(Door::OPEN) == Change::CANCELLED);
  CHECK(open.set(Lock::UNLOCKED) == Change::NONE);
  CHECK(open.run(600000) == -1);
}

// F: the door state is unknown
static void test_door_unknown() {
  Sim s(1, Lock::UNLOCKED, Door::UNKNOWN);
  CHECK(!s.relock.running());
  CHECK(s.blocked_by("door state is unknown"));
  CHECK(s.run(600000) == -1);
  CHECK(s.set(Door::CLOSED) == Change::STARTED);
  CHECK(s.run(4000) == -1);
  CHECK(s.set(Door::UNKNOWN) == Change::CANCELLED);
  CHECK(s.run(600000) == -1);
}

// The Bluetooth scan was paused: the door was closed, but may have been opened since
static void test_door_outdated() {
  Sim s(60, Lock::UNLOCKED, Door::CLOSED);
  CHECK(s.run(50000) == -1);
  CHECK(s.set(Door::OUTDATED) == Change::CANCELLED);
  CHECK(s.blocked_by("since its last report"));
  CHECK(s.run(600000) == -1);
  CHECK(s.unlock_command() == Change::NONE);
  CHECK(s.set(Door::CLOSED) == Change::STARTED);  // may have been closed just now: the full time again
  CHECK(s.run(100000) == 60000);

  // Opened during the pause
  Sim opened(1, Lock::UNLOCKED, Door::CLOSED);
  CHECK(opened.set(Door::OUTDATED) == Change::CANCELLED);
  CHECK(opened.set(Door::OPEN) == Change::NONE);
  CHECK(opened.run(600000) == -1);
  CHECK(opened.set(Door::CLOSED) == Change::STARTED);
  CHECK(opened.run(20000) == 5000);

  // Unlocked while outdated, e.g. because the lock had to be connected first
  Sim unlocked(1, Lock::LOCKED, Door::OUTDATED);
  CHECK(unlocked.set(Lock::UNLOCKED) == Change::NONE);
  CHECK(unlocked.run(600000) == -1);
  CHECK(unlocked.set(Door::CLOSED) == Change::STARTED);
  CHECK(unlocked.run(20000) == 5000);
}

// Restart: everything unknown, AutoRelockTime is loaded last or first
static void test_restart() {
  Sim s(0, Lock::UNKNOWN, Door::UNKNOWN);
  CHECK(s.set(Door::CLOSED) == Change::NONE);
  CHECK(s.set(Lock::UNLOCKED) == Change::NONE);
  CHECK(s.time(60) == Change::STARTED);
  CHECK(s.run(100000) == 60000);

  Sim first(60, Lock::UNKNOWN, Door::UNKNOWN);
  CHECK(first.set(Lock::UNLOCKED) == Change::NONE);
  CHECK(first.set(Door::OPEN) == Change::NONE);
  CHECK(first.run(100000) == -1);
  CHECK(first.set(Door::CLOSED) == Change::STARTED);

  Sim lock_last(60, Lock::UNKNOWN, Door::CLOSED);
  CHECK(lock_last.run(100000) == -1);
  CHECK(!lock_last.relock.running());
  CHECK(lock_last.set(Lock::UNLOCKED) == Change::STARTED);

  Sim locked(60, Lock::UNKNOWN, Door::NO_SENSOR);
  CHECK(locked.set(Lock::LOCKED) == Change::NONE);
  CHECK(!locked.relock.running());
}

// G: which LOCKED is the result of the automatic locking
static void test_automatic() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(1, Lock::UNLOCKED, door);
    CHECK(s.run(6000) == 5000);
    CHECK(!s.relock.take_automatic());  // not locked yet
    s.set(Lock::UNLOCKED);
    s.set(Lock::LOCKING);
    s.set(Lock::UNKNOWN);
    s.set(Lock::LOCKED);
    CHECK(s.relock.take_automatic());
    CHECK(!s.relock.take_automatic());
    s.set(Lock::UNKNOWN);  // the same LOCKED again
    s.set(Lock::LOCKED);
    CHECK(!s.relock.take_automatic());
    s.set(Lock::UNLOCKED);  // the next one is locked by hand before it is due
    s.set(Lock::LOCKED);
    CHECK(!s.relock.take_automatic());

    Sim direct(1, Lock::UNLOCKED, door);
    CHECK(direct.run(6000) == 5000);
    direct.set(Lock::LOCKED);
    CHECK(direct.relock.take_automatic());

    // Something else in between
    for (Lock other : {Lock::UNLOCKING, Lock::JAMMED}) {
      Sim between(1, Lock::UNLOCKED, door);
      CHECK(between.run(6000) == 5000);
      between.set(other);
      between.set(Lock::LOCKED);
      CHECK(!between.relock.take_automatic());
    }
    Sim failed(60, Lock::UNLOCKED, door);  // did not lock
    CHECK(failed.run(60000) == 60000);
    failed.set(Lock::LOCKING);
    CHECK(failed.set(Lock::UNLOCKED) == Change::STARTED);
    failed.set(Lock::LOCKED);
    CHECK(!failed.relock.take_automatic());
    Sim command(1, Lock::UNLOCKED, door);
    CHECK(command.run(6000) == 5000);
    command.relock.forget_automatic();
    command.set(Lock::LOCKED);
    CHECK(!command.relock.take_automatic());
    Sim late(1, Lock::UNLOCKED, door);  // no reaction, locked by hand later
    CHECK(late.run(100000) == 5000);
    late.set(Lock::LOCKED);
    CHECK(!late.relock.take_automatic());
    // Unlock command while it is locking: starts nothing (not unlocked), but the LOCKED does not count as ours
    Sim unlock(1, Lock::UNLOCKED, door);
    CHECK(unlock.run(6000) == 5000);
    unlock.set(Lock::LOCKING);
    CHECK(unlock.unlock_command() == Change::NONE);
    unlock.set(Lock::LOCKED);
    CHECK(!unlock.relock.take_automatic());
    // A new countdown, the lock has not reacted to the last one
    Sim restarted(1, Lock::UNLOCKED, door);
    CHECK(restarted.run(6000) == 5000);
    CHECK(restarted.time(60) == Change::STARTED);
    restarted.set(Lock::LOCKED);
    CHECK(!restarted.relock.take_automatic());
    Sim cancelled(60, Lock::UNLOCKED, door);
    CHECK(cancelled.time(0) == Change::CANCELLED);
    cancelled.set(Lock::LOCKED);
    CHECK(!cancelled.relock.take_automatic());
  }
}

// Three attempts without LOCKED, then nothing until something resets the counter
static void fail_three_times(Sim &s) {
  CHECK(s.relock.running());
  for (int i = 0; i < 3; i++) {
    CHECK(s.run(20000) == 5000);
    CHECK(s.locking_and_back() == (i < 2 ? Change::STARTED : Change::GAVE_UP));
  }
  CHECK(!s.relock.running());
  CHECK(s.blocked_by("attempts"));
  CHECK(s.run(3600000) == -1);
}

static void test_attempts() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(1, Lock::UNLOCKED, door);
    fail_three_times(s);
    // Neither an unknown state nor LOCKING or JAMMED resets
    CHECK(s.set(Lock::UNKNOWN) == Change::NONE);
    CHECK(s.set(Lock::UNLOCKED) == Change::NONE);
    CHECK(s.locking_and_back() == Change::GAVE_UP);
    CHECK(s.set(Lock::JAMMED) == Change::NONE);
    CHECK(s.set(Lock::UNLOCKED) == Change::GAVE_UP);
    CHECK(s.run(600000) == -1);
    // A new unlock
    CHECK(s.set(Lock::UNLOCKING) == Change::NONE);
    CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);
    fail_three_times(s);
    CHECK(s.set(Lock::LOCKED) == Change::NONE);
    CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);
    fail_three_times(s);
    CHECK(s.unlock_command() == Change::STARTED);
    fail_three_times(s);
    CHECK(s.time(2) == Change::STARTED);
    fail_three_times(s);
    CHECK(s.time(2) == Change::NONE);  // the same value again
    CHECK(s.time(0) == Change::NONE);
    CHECK(s.time(2) == Change::STARTED);
    fail_three_times(s);

    // LOCKED at the third attempt: no warning, three new attempts
    Sim third(1, Lock::UNLOCKED, door);
    for (int i = 0; i < 2; i++) {
      CHECK(third.run(20000) == 5000);
      CHECK(third.locking_and_back() == Change::STARTED);
    }
    CHECK(third.run(20000) == 5000);
    CHECK(third.set(Lock::LOCKING) == Change::NONE);
    CHECK(third.set(Lock::LOCKED) == Change::NONE);
    CHECK(third.relock.take_automatic());
    CHECK(third.set(Lock::UNLOCKED) == Change::STARTED);
    fail_three_times(third);

    // Jammed at every attempt
    Sim jammed(1, Lock::UNLOCKED, door);
    for (int i = 0; i < 3; i++) {
      CHECK(jammed.run(20000) == 5000);
      CHECK(jammed.set(Lock::LOCKING) == Change::NONE);
      CHECK(jammed.set(Lock::JAMMED) == Change::NONE);
      CHECK(jammed.set(Lock::UNLOCKED) == (i < 2 ? Change::STARTED : Change::GAVE_UP));
    }

    // Opened while unlocked, reported as LOCKING: uses up no attempt ...
    Sim opened(1, Lock::UNLOCKED, door);
    for (int i = 0; i < 10; i++) {
      CHECK(opened.run(4000) == -1);
      CHECK(opened.locking_and_back() == Change::STARTED);
    }
    // ... and does not reset the counter between the attempts
    for (int i = 0; i < 3; i++) {
      CHECK(opened.run(4000) == -1);
      CHECK(opened.locking_and_back() == Change::STARTED);
      CHECK(opened.run(20000) == 5000);
      CHECK(opened.locking_and_back() == (i < 2 ? Change::STARTED : Change::GAVE_UP));
    }

    // No reaction at all: not repeated
    Sim nothing(1, Lock::UNLOCKED, door);
    CHECK(nothing.run(3600000) == 5000);
    CHECK(!nothing.relock.running());
  }
  // The door has been opened
  Sim s(1, Lock::UNLOCKED, Door::CLOSED);
  fail_three_times(s);
  CHECK(s.set(Door::UNKNOWN) == Change::NONE);
  CHECK(s.set(Door::CLOSED) == Change::NONE);  // not known to have been open
  CHECK(s.set(Door::OUTDATED) == Change::NONE);
  CHECK(s.set(Door::CLOSED) == Change::NONE);
  CHECK(s.set(Door::OPEN) == Change::NONE);
  CHECK(s.set(Door::CLOSED) == Change::STARTED);
  fail_three_times(s);
}

static void test_unlock_command() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(60, Lock::UNLOCKED, door);
    CHECK(s.run(59900) == -1);
    CHECK(s.unlock_command() == Change::STARTED);  // the full time again
    CHECK(s.run(59900) == -1);
    CHECK(s.set(Lock::UNLOCKING) == Change::CANCELLED);
    CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);
    CHECK(s.run(100000) == 60000);
    // The lock has not reacted yet and the command replaces the locking: timed again, LOCKED is not ours
    CHECK(s.unlock_command() == Change::STARTED);
    s.set(Lock::LOCKED);
    CHECK(!s.relock.take_automatic());

    CHECK(s.unlock_command() == Change::NONE);  // locked: starts with UNLOCKED
    CHECK(!s.relock.running());
    CHECK(s.set(Lock::UNLOCKING) == Change::NONE);
    CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);

    Sim off(0, Lock::UNLOCKED, door);
    CHECK(off.unlock_command() == Change::NONE);
    CHECK(!off.relock.running());
  }
  for (Door door : {Door::OPEN, Door::UNKNOWN, Door::OUTDATED}) {
    Sim s(1, Lock::UNLOCKED, door);
    CHECK(s.unlock_command() == Change::NONE);
    CHECK(s.run(100000) == -1);
  }
}

// Due, but auto_relock_condition is false (e.g. no connection to the lock)
static void test_condition() {
  for (Door door : CLOSED_OR_NO_SENSOR) {
    Sim s(60, Lock::UNLOCKED, door);
    s.condition = false;
    CHECK(s.run(600000) == -1);
    CHECK(s.relock.running());
    s.condition = true;
    CHECK(s.run(1000) == 0);
    s.set(Lock::LOCKED);
    CHECK(s.relock.take_automatic());

    // True before it is due: no influence
    CHECK(s.set(Lock::UNLOCKED) == Change::STARTED);
    s.condition = false;
    CHECK(s.run(30000) == -1);
    s.condition = true;
    CHECK(s.run(100000) == 30000);

    // Everything that cancels or restarts also does so while waiting
    for (Lock other : {Lock::LOCKED, Lock::LOCKING, Lock::UNLOCKING, Lock::JAMMED}) {
      Sim moved(60, Lock::UNLOCKED, door);
      moved.condition = false;
      CHECK(moved.run(600000) == -1);
      CHECK(moved.set(other) == Change::CANCELLED);
      moved.condition = true;
      CHECK(moved.run(600000) == -1);
    }
    Sim off(60, Lock::UNLOCKED, door);
    off.condition = false;
    CHECK(off.run(600000) == -1);
    CHECK(off.time(0) == Change::CANCELLED);
    Sim command(60, Lock::UNLOCKED, door);
    command.condition = false;
    CHECK(command.run(600000) == -1);
    CHECK(command.unlock_command() == Change::STARTED);
    command.condition = true;
    CHECK(command.run(100000) == 60000);

    // Waiting uses up no attempt
    Sim attempts(1, Lock::UNLOCKED, door);
    attempts.condition = false;
    CHECK(attempts.run(600000) == -1);
    attempts.condition = true;
    CHECK(attempts.run(1000) == 0);
    CHECK(attempts.locking_and_back() == Change::STARTED);
    CHECK(attempts.run(20000) == 5000);
    CHECK(attempts.locking_and_back() == Change::STARTED);
    CHECK(attempts.run(20000) == 5000);
    CHECK(attempts.locking_and_back() == Change::GAVE_UP);
  }
  for (Door other : {Door::OPEN, Door::UNKNOWN, Door::OUTDATED}) {
    Sim s(60, Lock::UNLOCKED, Door::CLOSED);
    s.condition = false;
    CHECK(s.run(600000) == -1);
    CHECK(s.set(other) == Change::CANCELLED);
    s.condition = true;
    CHECK(s.run(600000) == -1);
  }
}

int main() {
  test_unlock();
  test_door();
  test_time_change();
  test_lock_states();
  test_lock_unknown();
  test_door_unknown();
  test_door_outdated();
  test_restart();
  test_automatic();
  test_attempts();
  test_unlock_command();
  test_condition();
  printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures != 0;
}
