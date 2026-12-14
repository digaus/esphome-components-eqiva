#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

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

}  // namespace eq3admin
