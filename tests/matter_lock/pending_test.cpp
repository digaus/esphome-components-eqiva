// Host test of components/matter_lock/pending.h, also together with doorbell.h and battery.h. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Icomponents/matter_lock tests/matter_lock/pending_test.cpp \
//   -o /tmp/pending_test && /tmp/pending_test
#include "battery.h"
#include "doorbell.h"
#include "pending.h"

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace pending;

static int failures = 0;
#define CHECK(condition) \
  do { \
    if (!(condition)) { \
      printf("FAIL %s, line %d: %s\n", __func__, __LINE__, #condition); \
      failures++; \
    } \
  } while (0)

using Items = std::vector<Item>;

// Stands for the queue of the CHIP thread
struct Queue {
  int space = 1000;
  int attempts = 0;
  Items items;
  bool operator()(Item item) {
    this->attempts++;
    if (this->space == 0)
      return false;
    this->space--;
    this->items.push_back(item);
    return true;
  }
};

static void test_no_failure() {
  Updates updates;
  Queue queue;
  // Right away, in the order of the calls, every one of them, nothing left for loop()
  updates.update(Item::DOORBELL, 0, queue);
  updates.update(Item::LOCK_STATE, 0, queue);
  updates.update(Item::LOCK_STATE, 0, queue);
  CHECK((queue.items == Items{Item::DOORBELL, Item::LOCK_STATE, Item::LOCK_STATE}));
  CHECK(!updates.any());
  updates.retry(10000, queue);
  CHECK(queue.attempts == 3);
}

static void test_retry() {
  Updates updates;
  Queue queue;
  queue.space = 0;
  updates.update(Item::DOOR_STATE, 1000, queue);
  CHECK(updates.any());
  CHECK(queue.attempts == 1);
  // Not again before the interval is over, and only once per interval
  updates.retry(1000, queue);
  updates.retry(1000 + RETRY_INTERVAL_MS - 1, queue);
  CHECK(queue.attempts == 1);
  updates.retry(1000 + RETRY_INTERVAL_MS, queue);
  updates.retry(1000 + RETRY_INTERVAL_MS + 1, queue);
  CHECK(queue.attempts == 2);
  CHECK(updates.any());
  queue.space = 1000;
  updates.retry(1000 + 2 * RETRY_INTERVAL_MS, queue);
  CHECK((queue.items == Items{Item::DOOR_STATE}));
  CHECK(!updates.any());
  updates.retry(1000 + 3 * RETRY_INTERVAL_MS, queue);
  CHECK(queue.items.size() == 1);
  // And back to normal
  updates.update(Item::DOOR_STATE, 5000, queue);
  CHECK(queue.items.size() == 2);
}

// While something is pending, new updates wait too, once each, and do not postpone the next try
static void test_full_queue() {
  Updates updates;
  Queue queue;
  queue.space = 0;
  updates.update(Item::DOORBELL, 0, queue);
  for (uint32_t now = 1; now < RETRY_INTERVAL_MS; now++) {
    updates.update(Item::DOORBELL_ENABLED, now, queue);
    updates.update(Item::LOCK_STATE, now, queue);
    updates.add(Item::LOW_BATTERY_INIT, now);
    updates.retry(now, queue);
  }
  CHECK(queue.attempts == 1);
  queue.space = 1000;
  updates.retry(RETRY_INTERVAL_MS, queue);
  // In the order of Item: the endpoint before its press, the constant part of a battery before its value
  CHECK((queue.items == Items{Item::LOCK_STATE, Item::LOW_BATTERY_INIT, Item::DOORBELL_ENABLED, Item::DOORBELL}));
  CHECK(!updates.any());
}

// The queue is full again in the middle: one failed attempt, the rest comes later, nothing twice
static void test_partly() {
  Updates updates;
  Queue queue;
  for (uint8_t i = 0; i < static_cast<uint8_t>(Item::COUNT); i++)
    updates.add(static_cast<Item>(i), 0);
  queue.space = 3;
  updates.retry(RETRY_INTERVAL_MS, queue);
  CHECK(queue.items.size() == 3);
  CHECK(queue.attempts == 4);
  CHECK(updates.any());
  queue.space = 1000;
  updates.retry(2 * RETRY_INTERVAL_MS, queue);
  CHECK(queue.items.size() == static_cast<size_t>(Item::COUNT));
  for (size_t i = 0; i < queue.items.size(); i++)
    CHECK(queue.items[i] == static_cast<Item>(i));
  CHECK(!updates.any());
}

static void test_overflow() {
  Updates updates;
  Queue queue;
  const uint32_t start = UINT32_MAX - 10;
  updates.add(Item::LOCK_STATE, start);
  updates.retry(start + 5, queue);    // before the overflow
  updates.retry(start + 100, queue);  // after it
  CHECK(queue.attempts == 0);
  updates.retry(start + RETRY_INTERVAL_MS, queue);
  CHECK(!updates.any());
}

// A press while the queue is full, as in hand_over_: rings if there is space within the time, otherwise only the
// position is written.
static void test_doorbell() {
  for (uint32_t blocked : {0U, 100U, 1400U, 1900U, 2600U, 9000U}) {
    Updates updates;
    doorbell::Button button;
    std::vector<uint8_t> written;
    uint32_t rang_at = UINT32_MAX;
    int dropped = 0;
    auto run = [&](uint32_t now) {
      return [&, now](Item) {
        if (now < blocked)
          return false;
        const uint8_t value = button.value(now);
        written.push_back(value);
        if (value & doorbell::RING)
          rang_at = now;
        dropped += button.handed_over(value);
        return true;
      };
    };
    button.update(doorbell::State::RELEASED, true, 0);
    for (uint32_t now = 0; now < 10000; now++) {
      if (now == 0 || now == 300) {
        button.update(now == 0 ? doorbell::State::PRESSED : doorbell::State::RELEASED, true, now);
        updates.update(Item::DOORBELL, now, run(now));
      }
      if (updates.any())
        updates.retry(now, run(now));
    }
    CHECK(!updates.any());
    CHECK((written.back() & doorbell::DOWN) == 0);
    const bool in_time = blocked < doorbell::MAX_DELAY_MS;
    CHECK((rang_at != UINT32_MAX) == in_time);
    CHECK(!in_time || rang_at <= doorbell::MAX_DELAY_MS);
    CHECK(dropped == !in_time);
    CHECK(written.size() == (blocked == 0 ? 2 : 1));
  }
}

// The battery of the lock and the switch for its percentage, as in hand_over_ and write_low_battery: one update for both,
// so Matter gets the right percentage in the end, no matter when the queue has been full.
static void test_battery_percent() {
  static constexpr int NO_ATTRIBUTE = -2, IS_NULL = -1;
  // All sequences of 5 steps, one decimal digit each: what changes, and whether there is space for one update
  for (int sequence = 0; sequence < 100000; sequence++) {
    Updates updates;
    std::string text;
    bool percent = false;
    uint8_t reported = battery::UNKNOWN;
    std::optional<bool> percent_reported;
    uint32_t reported_at = 0;
    bool waiting = false;
    int space = 0;
    int matter = NO_ATTRIBUTE;
    bool low = false;
    uint32_t now = 0;
    auto hand_over = [&](Item) {
      const uint8_t value = battery::estimate_percent(battery::from_text(text), percent);
      if (value == reported && percent_reported == percent)
        return true;
      waiting = battery::report_delay(reported, value, now - reported_at) != 0;
      if (waiting)
        return true;
      if (space == 0)
        return false;
      space--;
      matter = !percent ? NO_ATTRIBUTE : battery::has_percent(value) ? value : IS_NULL;
      low = battery::is_low(value);
      reported = value;
      percent_reported = percent;
      reported_at = now;
      return true;
    };
    for (int step = 0, rest = sequence; step < 40; step++, rest /= 10, now += RETRY_INTERVAL_MS) {
      space = step < 5 ? rest % 2 : 1;
      if (step < 5) {
        const int change = rest % 10 / 2;
        if (change < 2) {
          percent = change == 1;
        } else {
          text = change == 2 ? "" : change == 3 ? "false" : "true";
        }
      }
      if (step < 5 || waiting)
        updates.update(Item::LOW_BATTERY, now, hand_over);
      updates.retry(now, hand_over);
    }
    const int expected = !percent ? NO_ATTRIBUTE : text.empty() ? IS_NULL : text == "true" ? 20 : 200;
    CHECK(!updates.any());
    CHECK(matter == expected);
    CHECK(low == (text == "true"));
  }
}

int main() {
  test_no_failure();
  test_retry();
  test_full_queue();
  test_partly();
  test_overflow();
  test_doorbell();
  test_battery_percent();
  printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures != 0;
}
