// Host test of components/shelly_dw/door_report.h. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Icomponents/shelly_dw tests/shelly_dw/door_report_test.cpp \
//   -o /tmp/door_report_test && /tmp/door_report_test
#include "door_report.h"

#include <cstdio>

using namespace shelly_dw_report;

static int failures = 0;
#define CHECK(condition) \
  do { \
    if (!(condition)) { \
      printf("FAIL %s, line %d: %s\n", __func__, __LINE__, #condition); \
      failures++; \
    } \
  } while (0)

enum class Scanner { IDLE, STARTING, RUNNING, STOPPING };

// The tracker and the loop of the component, 16 ms per pass
struct Sim {
  DoorReport door;
  Scanner scanner{Scanner::IDLE};
  uint32_t now{100000};

  // Returns how often the last report became outdated
  int run(uint32_t ms) {
    int outdated = 0;
    for (const uint32_t end = this->now + ms; static_cast<int32_t>(end - this->now) > 0; this->now += 16)
      outdated += this->door.scan(this->scanner == Scanner::RUNNING, this->scanner == Scanner::STOPPING, this->now);
    return outdated;
  }
  int run(Scanner value, uint32_t ms) {
    this->scanner = value;
    return this->run(ms);
  }
  bool report() { return this->door.report(this->scanner == Scanner::RUNNING, this->now); }
  // Scanning and reported
  explicit Sim(uint32_t start = 100000) : now(start) {
    CHECK(!this->door.current());
    this->run(Scanner::RUNNING, 1000);
    CHECK(!this->door.current());
    CHECK(this->report());
    CHECK(this->door.current());
  }
};

static void test_running() {
  Sim s;
  CHECK(s.run(3600000) == 0);
  CHECK(!s.report());  // was current already
  CHECK(s.door.current());
  s.now += 30000;  // loop blocked, the scan went on
  CHECK(s.run(1000) == 0);
  CHECK(s.door.current());
}

// The tracker starts a scan again that has reached its duration
static void test_restart() {
  Sim s;
  for (int i = 0; i < 100; i++) {
    CHECK(s.run(Scanner::IDLE, 32) == 0);
    CHECK(s.run(Scanner::STARTING, 200) == 0);
    CHECK(s.run(Scanner::RUNNING, 300000) == 0);
  }
  CHECK(s.door.current());
  // The start is delayed, e.g. until the lock has disconnected
  CHECK(s.run(Scanner::IDLE, 30000) == 1);
  CHECK(!s.door.current());
  CHECK(s.run(Scanner::RUNNING, 300000) == 0);
  CHECK(!s.door.current());
  CHECK(s.report());
}

// Connecting to the lock, a firmware update or stop_scan
static void test_pause() {
  Sim s;
  CHECK(s.run(Scanner::STOPPING, 16) == 1);  // at once, however short it is
  CHECK(!s.door.current());
  CHECK(s.run(Scanner::IDLE, 3000) == 0);
  CHECK(s.run(Scanner::STARTING, 32) == 0);
  CHECK(s.run(Scanner::RUNNING, 1800000) == 0);
  CHECK(!s.door.current());  // until the sensor reports
  CHECK(s.report());
  CHECK(s.run(3600000) == 0);
  CHECK(s.door.current());

  // The loop is blocked by the update, which then fails
  s.scanner = Scanner::STOPPING;
  s.now += 30000;
  CHECK(s.run(Scanner::STARTING, 16) == 1);
  CHECK(s.run(Scanner::RUNNING, 1000) == 0);
  CHECK(!s.door.current());
}

// A report that still comes in while the scan is being stopped, or has just started again
static void test_report_at_the_edge() {
  Sim s;
  s.run(Scanner::STOPPING, 16);
  CHECK(!s.report());
  CHECK(s.run(Scanner::IDLE, 3000) == 0);
  CHECK(!s.report());
  CHECK(!s.door.current());
  s.scanner = Scanner::RUNNING;  // before the next loop
  CHECK(s.report());
  CHECK(s.run(1000) == 0);
  CHECK(s.door.current());

  // As above, the loop was blocked during most of the pause
  s.run(Scanner::IDLE, 16);
  s.now += 30000;
  s.scanner = Scanner::RUNNING;
  CHECK(s.report());
  CHECK(s.door.current());
}

// The time in ms overflows after 49 days
static void test_overflow() {
  Sim running(UINT32_MAX - 5000);
  CHECK(running.run(20000) == 0);
  CHECK(running.door.current());

  Sim restart(UINT32_MAX - 1100);  // 1000 of them in the constructor
  CHECK(restart.run(Scanner::IDLE, 300) == 0);
  CHECK(restart.run(Scanner::RUNNING, 1000) == 0);
  CHECK(restart.door.current());
  CHECK(restart.run(Scanner::IDLE, 2000) == 1);
}

int main() {
  test_running();
  test_restart();
  test_pause();
  test_report_at_the_edge();
  test_overflow();
  printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures != 0;
}
