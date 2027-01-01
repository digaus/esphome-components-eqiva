// Host test of components/matter_lock/battery.h. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Icomponents/matter_lock tests/matter_lock/battery_test.cpp \
//   -o /tmp/battery_test && /tmp/battery_test
#include "battery.h"

#include <cstdio>
#include <limits>

using namespace battery;

static int failures = 0;
#define CHECK(condition) \
  do { \
    if (!(condition)) { \
      printf("FAIL %s, line %d: %s\n", __func__, __LINE__, #condition); \
      failures++; \
    } \
  } while (0)

static void test_text() {
  CHECK(from_text("true") == FLAG_LOW);
  CHECK(from_text("false") == FLAG_NOT_LOW);
  CHECK(from_text("") == UNKNOWN);
  CHECK(from_text("unknown") == UNKNOWN);
}

static void test_estimate_percent() {
  // OFF: nothing changes
  CHECK(estimate_percent(from_text("false"), false) == FLAG_NOT_LOW);
  CHECK(estimate_percent(from_text("true"), false) == FLAG_LOW);
  CHECK(estimate_percent(from_text(""), false) == UNKNOWN);
  // ON: 100 % and 10 %, and never a number while nothing is known
  CHECK(estimate_percent(from_text("false"), true) == from_percent(100.0f));
  CHECK(estimate_percent(from_text("true"), true) == from_percent(10.0f));
  CHECK(estimate_percent(from_text(""), true) == UNKNOWN);
  CHECK(!has_percent(estimate_percent(from_text(""), true)));
  // Whether the battery is low does not depend on the switch
  for (const char *text : {"true", "false", ""})
    CHECK(is_low(estimate_percent(from_text(text), true)) == is_low(from_text(text)));
  // A measured percentage stays as it is
  for (int value = 0; value <= FULL; value++)
    CHECK(estimate_percent(value, true) == value);
}

static void test_percent() {
  CHECK(from_percent(0.0f) == 0);
  CHECK(from_percent(24.0f) == 48);  // the example of the spec
  CHECK(from_percent(99.5f) == 199);
  CHECK(from_percent(100.0f) == FULL);
  CHECK(from_percent(NAN) == UNKNOWN);
  CHECK(from_percent(-1.0f) == UNKNOWN);
  CHECK(from_percent(101.0f) == UNKNOWN);
  CHECK(from_percent(255.0f) == UNKNOWN);
  CHECK(from_percent(std::numeric_limits<float>::infinity()) == UNKNOWN);
}

static void test_has_percent() {
  CHECK(has_percent(0));
  CHECK(has_percent(FULL));
  CHECK(!has_percent(FLAG_LOW));
  CHECK(!has_percent(FLAG_NOT_LOW));
  CHECK(!has_percent(UNKNOWN));
}

static void test_low() {
  CHECK(is_low(FLAG_LOW));
  CHECK(!is_low(FLAG_NOT_LOW));
  CHECK(!is_low(UNKNOWN));
  CHECK(is_low(from_percent(0.0f)));
  CHECK(is_low(from_percent(20.0f)));
  CHECK(!is_low(from_percent(20.5f)));
  CHECK(!is_low(from_percent(21.0f)));
  CHECK(!is_low(from_percent(100.0f)));
  CHECK(!is_low(from_percent(NAN)));
}

static void test_report_delay() {
  CHECK(report_delay(100, 98, 0) == REPORT_INTERVAL_MS);
  CHECK(report_delay(100, 98, REPORT_INTERVAL_MS - 1) == 1);
  CHECK(report_delay(100, 98, REPORT_INTERVAL_MS) == 0);
  CHECK(report_delay(UNKNOWN, 98, 0) == 0);
  CHECK(report_delay(100, UNKNOWN, 0) == 0);
  // Without a percentage there is no BatPercentRemaining to be reported
  CHECK(report_delay(FLAG_NOT_LOW, FLAG_LOW, 0) == 0);
  CHECK(report_delay(FLAG_NOT_LOW, FULL, 0) == 0);
  CHECK(report_delay(FULL, FLAG_NOT_LOW, 0) == 0);
  CHECK(report_delay(FULL, ESTIMATE_LOW, 0) == REPORT_INTERVAL_MS);
}

int main() {
  test_text();
  test_estimate_percent();
  test_percent();
  test_has_percent();
  test_low();
  test_report_delay();
  printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures != 0;
}
