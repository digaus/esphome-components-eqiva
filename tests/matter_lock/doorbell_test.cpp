// Host test of components/matter_lock/doorbell.h. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Icomponents/matter_lock tests/matter_lock/doorbell_test.cpp \
//   -o /tmp/doorbell_test && /tmp/doorbell_test
#include "doorbell.h"

#include <cstdio>

using namespace doorbell;

static int failures = 0;
#define CHECK(condition) \
  do { \
    if (!(condition)) { \
      printf("FAIL %s, line %d: %s\n", __func__, __LINE__, #condition); \
      failures++; \
    } \
  } while (0)

// Whether that state rings, handed over right away. Also checks the position.
static bool ring(Button &button, State state, bool enabled, uint32_t now = 0) {
  button.update(state, enabled, now);
  const uint8_t value = button.value(now);
  CHECK(((value & DOWN) != 0) == (state == State::PRESSED));
  CHECK(!button.handed_over(value));
  CHECK((button.value(now) & RING) == 0);  // never twice
  return (value & RING) != 0;
}

static void test_press() {
  Button button;
  CHECK(button.value(0) == 0);
  CHECK(!ring(button, State::RELEASED, true));
  CHECK(ring(button, State::PRESSED, true));
  CHECK(!ring(button, State::PRESSED, true));  // still held
  CHECK(!ring(button, State::RELEASED, true));
  CHECK(ring(button, State::PRESSED, true));
}

// No cable at a normally closed button: PRESSED from the start and for good
static void test_no_cable() {
  Button button;
  for (int i = 0; i < 10; i++)
    CHECK(!ring(button, State::PRESSED, true));
  // The cable gets connected
  CHECK(!ring(button, State::RELEASED, true));
  CHECK(ring(button, State::PRESSED, true));
}

static void test_unknown() {
  Button button;
  ring(button, State::RELEASED, true);
  CHECK(!ring(button, State::UNKNOWN, true));
  CHECK(!ring(button, State::PRESSED, true));
  CHECK(!ring(button, State::UNKNOWN, true));
}

static void test_disabled() {
  Button button;
  CHECK(!ring(button, State::RELEASED, false));
  CHECK(!ring(button, State::PRESSED, false));
  // Enabled while the button is held: only the position is right, the next press rings
  CHECK(!ring(button, State::PRESSED, true));
  CHECK(!ring(button, State::RELEASED, true));
  CHECK(ring(button, State::PRESSED, true));
  // Disabled while it is held, pressed again while disabled
  CHECK(!ring(button, State::RELEASED, false));
  CHECK(!ring(button, State::PRESSED, false));
  CHECK(!ring(button, State::RELEASED, true));
  CHECK(ring(button, State::PRESSED, true));
}

// Not handed over right away
static void test_late() {
  const uint32_t start = UINT32_MAX - 1000;  // overflows before MAX_DELAY_MS
  Button button;
  button.update(State::RELEASED, true, 0);
  button.update(State::PRESSED, true, start);
  CHECK(button.value(start + MAX_DELAY_MS) == (DOWN | RING));
  // Too late: only the position, and a warning once
  CHECK(button.value(start + MAX_DELAY_MS + 1) == DOWN);
  CHECK(button.handed_over(DOWN));
  CHECK(!button.handed_over(DOWN));
  CHECK(button.value(start) == DOWN);  // stays dropped

  // Released before it could be handed over: still rings
  button.update(State::RELEASED, true, 10000);
  button.update(State::PRESSED, true, 10100);
  button.update(State::RELEASED, true, 10300);
  CHECK(button.value(10500) == RING);
  // Pressed again: one ring for both, the time counts from the last one
  button.update(State::PRESSED, true, 11500);
  CHECK(button.value(13000) == (DOWN | RING));
  CHECK(!button.handed_over(DOWN | RING));
  CHECK(button.value(13000) == DOWN);

  // The release could not be handed over: the next press rings nevertheless
  button.update(State::RELEASED, true, 14000);
  button.update(State::PRESSED, true, 14100);
  CHECK(button.value(14500) == (DOWN | RING));
}

int main() {
  test_press();
  test_no_cable();
  test_unknown();
  test_disabled();
  test_late();
  printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures != 0;
}
