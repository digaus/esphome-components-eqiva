// Host test of components/matter_lock/outlet.h. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Icomponents/matter_lock tests/matter_lock/outlet_test.cpp \
//   -o /tmp/outlet_test && /tmp/outlet_test
#include "outlet.h"

#include <cstdio>
#include <initializer_list>

using namespace outlet;

static int failures = 0;
#define CHECK(condition) \
  do { \
    if (!(condition)) { \
      printf("FAIL %s, line %d: %s\n", __func__, __LINE__, #condition); \
      failures++; \
    } \
  } while (0)

// What Matter gets for a value of the sensor
static int64_t matter(Meter meter, float value) { return to_matter(meter, to_steps(meter, value)); }

static void test_units() {
  CHECK(matter(POWER, 61.26f) == 61300);      // mW
  CHECK(matter(VOLTAGE, 230.17f) == 230200);  // mV
  CHECK(matter(CURRENT, 0.266f) == 270);      // mA
  CHECK(matter(ENERGY, 1234.5f) == 1234500);  // mWh
  for (auto meter : {POWER, VOLTAGE, CURRENT, ENERGY})
    CHECK(matter(meter, 0.0f) == 0);
}

static void test_small_changes() {
  // Noise does not make a new value
  CHECK(to_steps(POWER, 61.26f) == to_steps(POWER, 61.34f));
  CHECK(to_steps(POWER, 61.26f) != to_steps(POWER, 61.37f));
  CHECK(to_steps(POWER, -0.04f) == 0);
}

static void test_limits() {
  CHECK(matter(POWER, -600.0f) == -600000);  // feeds into the grid
  CHECK(matter(POWER, 99999.0f) == 4000000);
  CHECK(matter(POWER, -99999.0f) == -4000000);
  CHECK(matter(VOLTAGE, -5.0f) == 0);
  CHECK(matter(CURRENT, 100.0f) == 16000);
  CHECK(matter(ENERGY, -1.0f) == 0);
  CHECK(matter(ENERGY, 1e12f) == 200000000000);  // does not fit into 32 bits
}

static void test_unknown() {
  for (auto meter : {POWER, VOLTAGE, CURRENT, ENERGY}) {
    CHECK(to_steps(meter, NAN) == UNKNOWN);
    CHECK(to_steps(meter, INFINITY) == UNKNOWN);
    CHECK(UNITS[meter].minimum > UNKNOWN);  // never a measured value
  }
}

int main() {
  test_units();
  test_small_changes();
  test_limits();
  test_unknown();
  printf("%s\n", failures == 0 ? "PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
