#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Helpers for the lock administration messages. Formats from the eqiva Android app 1.3.8
// (see docs/plans/PLAN_lock_admin.md, Protocol reference).
namespace eq3admin {

static constexpr int MAX_USERS = 8;

struct UserEntry {
  bool known{false};
  bool deleted{false};
  uint8_t rights{0};  // 0 blocked, 1 timed, 2 permanent, 3 admin
  std::string name;
};

// "HH:MM" (00:00-23:45) in 15-minute steps -> minutes of the day. False if invalid.
bool parseQuarterHour(const std::string &text, int &minutes);
// AUTO_RELOCK_PROG_SET payload (7 bytes) for the window from..until, encoded like the app.
std::string encodeRelockProgram(int fromMinutes, int untilMinutes);
// AUTO_RELOCK_PROG_INFO payload (>= 7 bytes) -> "22:00-06:00", "08:00-12:00, 14:00-18:00",
// "always" or "none".
std::string formatRelockProgram(const std::string &payload);
// Cuts a UTF-8 string to at most maxBytes without splitting a character.
std::string truncateUtf8(const std::string &text, size_t maxBytes);
// Name field of a user record: up to the first NUL, surrounding whitespace removed (app: trim()).
std::string userName(const std::string &raw);
// "0:Dirk(A), 2:Phone(P)" - deleted slots skipped; rights B/T/P/A; "none" if no user is known.
std::string formatUserList(const UserEntry *users, int count);

// --- Per-user week programs (USER_PROG 0x92-0x94) ---
static constexpr int DAYS = 7;              // Mo..Su, bit d of the 0x94 day mask
static constexpr int MAX_DAY_PERIODS = 4;   // a lock-side day can hold 4 windows (state at 00:00 + 6 entries)
static constexpr int MAX_WRITE_PERIODS = 3; // the app (and the parser) allow 3 per day

struct DayProgram {
  uint8_t count{0};
  uint16_t from[MAX_DAY_PERIODS]{};   // minutes of the day, 5-minute steps
  uint16_t until[MAX_DAY_PERIODS]{};  // exclusive end, 1440 = 24:00
  bool operator==(const DayProgram &o) const;
};

// "Mo-Fr 0645-0800,1300-1900; Sa,Su 0900-2100" (also HH:MM) -> week. Days not listed: no access.
// "none" = no access on any day. False with a message in `error` on any syntax/range problem.
bool parseUserProgram(const std::string &text, DayProgram week[DAYS], std::string &error);
// Week -> canonical text (HHMM, groups by first day, "Mo-Fr" for runs >= 3), "none" if empty.
std::string formatUserProgram(const DayProgram week[DAYS]);
// One 10-byte day block, encoded like the app (window k: entry 2k start, 2k+1 end).
std::string encodeUserDay(const DayProgram &day);
// 10-byte day block -> windows (position-independent, up to MAX_DAY_PERIODS).
DayProgram decodeUserDay(const std::string &block);
// 0x94 payloads (12 bytes each) for a whole week: one per group of identical days.
std::vector<std::string> buildUserProgramWrites(int user, const DayProgram week[DAYS]);
// Sensor state "<user>: <program>", cut to 255 characters (Home Assistant's state limit; only
// lock-side days with 4 windows can exceed it).
std::string formatUserProgramState(int user, const DayProgram week[DAYS]);

// --- Mount options (0x85) ---
// 2-byte payload -> "LEFT,VERTICAL,2"; "unknown" if shorter.
std::string formatMountOptions(const std::string &payload);

}  // namespace eq3admin
