#ifndef EQ3_ADMIN_HOST_TEST
#include "esphome/core/defines.h"
#endif
#if defined(USE_EQIVA_KEY_BLE_ADMIN) || defined(USE_EQIVA_ACCESS) || defined(EQ3_ADMIN_HOST_TEST)

#include "eQ3_admin.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>
#include <vector>

namespace eq3admin {

#if defined(USE_EQIVA_KEY_BLE_ADMIN) || defined(EQ3_ADMIN_HOST_TEST)
// Lock administration (eqiva_key_ble admin actions only).

bool parseQuarterHour(const std::string &text, int &minutes) {
  if (text.size() != 5 || text[2] != ':') {
    return false;
  }
  for (int i : {0, 1, 3, 4}) {
    if (text[i] < '0' || text[i] > '9') {
      return false;
    }
  }
  const int h = (text[0] - '0') * 10 + (text[1] - '0');
  const int m = (text[3] - '0') * 10 + (text[4] - '0');
  if (h > 23 || m > 59 || m % 15 != 0) {
    return false;
  }
  minutes = h * 60 + m;
  return true;
}

// Switch point: bit 7 = state from this time on, bits 0-6 = time in 15-minute units (0 = unused).
static char relockPoint(int minutes, bool state) {
  return (char) ((state ? 0x80 : 0x00) | ((minutes / 15) & 0x7F));
}

std::string encodeRelockProgram(int fromMinutes, int untilMinutes) {
  // Same cases as the app (AutomaticLockSettingsActivity): byte 0 = state at 00:00,
  // bytes 1-6 = switch points, unused ones 0.
  std::string p(7, '\0');
  if (fromMinutes == 0 || untilMinutes == 0) {
    if (fromMinutes == 0) {
      p[0] = 1;  // active from midnight
      p[1] = relockPoint(untilMinutes, false);
    } else {
      p[1] = relockPoint(fromMinutes, true);  // active until midnight
    }
  } else if (fromMinutes < untilMinutes) {
    p[1] = relockPoint(fromMinutes, true);
    p[2] = relockPoint(untilMinutes, false);
  } else if (fromMinutes > untilMinutes) {
    p[0] = 1;  // window across midnight
    p[1] = relockPoint(untilMinutes, false);
    p[2] = relockPoint(fromMinutes, true);
  } else {
    p[0] = 1;  // from == until: the app sends this, the result is "all day"
    p[1] = relockPoint(fromMinutes, true);
    p[2] = relockPoint(untilMinutes, true);
  }
  return p;
}

static void appendTime(std::string &out, int minutes) {
  char buf[16];  // worst case for two ints is 14 chars + NUL; 8 triggers GCC -Wformat-truncation
  snprintf(buf, sizeof(buf), "%02d:%02d", minutes / 60, minutes % 60);
  out += buf;
}

std::string formatRelockProgram(const std::string &payload) {
  if (payload.size() < 7) {
    return "unknown";
  }
  std::vector<std::pair<int, bool>> points;  // (minutes, state) of the used switch points
  for (int i = 1; i < 7; i++) {
    const uint8_t b = (uint8_t) payload[i];
    if ((b & 0x7F) != 0) {
      points.emplace_back((b & 0x7F) * 15, (b & 0x80) != 0);
    }
  }
  std::stable_sort(points.begin(), points.end(),
                   [](const std::pair<int, bool> &a, const std::pair<int, bool> &b) { return a.first < b.first; });
  std::vector<std::pair<int, int>> windows;
  int start = payload[0] != 0 ? 0 : -1;
  for (const auto &pt : points) {
    if (pt.second && start < 0) {
      start = pt.first;
    } else if (!pt.second && start >= 0) {
      windows.emplace_back(start, pt.first);
      start = -1;
    }
  }
  if (start == 0) {
    return "always";  // active at 00:00 and never switched off
  }
  if (start > 0) {
    if (!windows.empty() && windows[0].first == 0) {
      windows[0].first = start;  // active until midnight and from midnight: one window across midnight
    } else {
      windows.emplace_back(start, 24 * 60);
    }
  }
  if (windows.empty()) {
    return "none";
  }
  std::string out;
  for (const auto &w : windows) {
    if (!out.empty()) {
      out += ", ";
    }
    appendTime(out, w.first);
    out += "-";
    appendTime(out, w.second);
  }
  return out;
}

std::string truncateUtf8(const std::string &text, size_t maxBytes) {
  if (text.size() <= maxBytes) {
    return text;
  }
  size_t cut = maxBytes;
  // text[cut] is the first byte that is cut off; if it continues a character, cut before that character.
  while (cut > 0 && (((uint8_t) text[cut]) & 0xC0) == 0x80) {
    cut--;
  }
  return text.substr(0, cut);
}

std::string userName(const std::string &raw) {
  std::string name = raw.substr(0, raw.find('\0'));
  size_t begin = 0;
  while (begin < name.size() && (uint8_t) name[begin] <= 0x20) {
    begin++;
  }
  size_t end = name.size();
  while (end > begin && (uint8_t) name[end - 1] <= 0x20) {
    end--;
  }
  return name.substr(begin, end - begin);
}

std::string formatUserList(const UserEntry *users, int count) {
  static const char RIGHTS[] = {'B', 'T', 'P', 'A'};
  std::string out;
  for (int i = 0; i < count; i++) {
    if (!users[i].known || users[i].deleted) {
      continue;
    }
    if (!out.empty()) {
      out += ", ";
    }
    out += std::to_string(i) + ":" + users[i].name + "(" + RIGHTS[users[i].rights & 3] + ")";
  }
  return out.empty() ? "none" : out;
}

#endif  // admin

// Week program parser/formatter: also used by eqiva_access (USE_EQIVA_ACCESS).

static const char *const DAY_NAMES[DAYS] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};

bool DayProgram::operator==(const DayProgram &o) const {
  if (count != o.count) {
    return false;
  }
  for (int i = 0; i < count; i++) {
    if (from[i] != o.from[i] || until[i] != o.until[i]) {
      return false;
    }
  }
  return true;
}

static std::string trim(const std::string &s) {
  size_t b = 0;
  size_t e = s.size();
  while (b < e && std::isspace((unsigned char) s[b])) b++;
  while (e > b && std::isspace((unsigned char) s[e - 1])) e--;
  return s.substr(b, e - b);
}

static std::vector<std::string> split(const std::string &s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    const size_t pos = s.find(sep, start);
    out.push_back(s.substr(start, pos == std::string::npos ? std::string::npos : pos - start));
    if (pos == std::string::npos) {
      return out;
    }
    start = pos + 1;
  }
}

static int dayIndex(const std::string &raw) {
  const std::string s = trim(raw);
  for (int d = 0; d < DAYS; d++) {
    if (s.size() == 2 && std::tolower((unsigned char) s[0]) == std::tolower((unsigned char) DAY_NAMES[d][0]) &&
        std::tolower((unsigned char) s[1]) == std::tolower((unsigned char) DAY_NAMES[d][1])) {
      return d;
    }
  }
  return -1;
}

// "HHMM" or "HH:MM", 5-minute steps, 00:00..24:00 -> minutes.
static bool parseClock(const std::string &raw, int &minutes) {
  const std::string s = trim(raw);
  std::string digits;
  if (s.size() == 5 && s[2] == ':') {
    digits = s.substr(0, 2) + s.substr(3, 2);
  } else if (s.size() == 4) {
    digits = s;
  } else {
    return false;
  }
  for (char c : digits) {
    if (c < '0' || c > '9') {
      return false;
    }
  }
  const int h = (digits[0] - '0') * 10 + (digits[1] - '0');
  const int m = (digits[2] - '0') * 10 + (digits[3] - '0');
  if (m > 59 || m % 5 != 0 || h * 60 + m > 1440) {
    return false;
  }
  minutes = h * 60 + m;
  return true;
}

bool parseUserProgram(const std::string &text, DayProgram week[DAYS], std::string &error) {
  for (int d = 0; d < DAYS; d++) week[d] = DayProgram();
  const std::string all = trim(text);
  if (all.empty()) {
    error = "empty program (use 'none' to remove all access times)";
    return false;
  }
  if (all.size() == 4 && std::tolower((unsigned char) all[0]) == 'n' && std::tolower((unsigned char) all[1]) == 'o' &&
      std::tolower((unsigned char) all[2]) == 'n' && std::tolower((unsigned char) all[3]) == 'e') {
    return true;
  }
  bool seen[DAYS] = {false};
  for (const std::string &rawGroup : split(all, ';')) {
    const std::string group = trim(rawGroup);
    const size_t digit = group.find_first_of("0123456789");
    if (digit == std::string::npos || digit == 0) {
      error = "'" + group + "': expected '<days> <periods>', e.g. 'Mo-Fr 0700-0800'";
      return false;
    }
    bool sel[DAYS] = {false};
    for (const std::string &item : split(group.substr(0, digit), ',')) {
      const size_t dash = item.find('-');
      const int a = dayIndex(dash == std::string::npos ? item : item.substr(0, dash));
      const int b = dash == std::string::npos ? a : dayIndex(item.substr(dash + 1));
      if (a < 0 || b < 0 || b < a) {
        error = "unknown day or range '" + trim(item) + "' (Mo Tu We Th Fr Sa Su)";
        return false;
      }
      for (int d = a; d <= b; d++) sel[d] = true;
    }
    DayProgram day;
    for (const std::string &rawPeriod : split(group.substr(digit), ',')) {
      const std::string p = trim(rawPeriod);
      const size_t dash = p.find('-');
      int f = 0;
      int u = 0;
      if (dash == std::string::npos || !parseClock(p.substr(0, dash), f) || !parseClock(p.substr(dash + 1), u) ||
          f >= u) {
        error = "period '" + p + "': expected HHMM-HHMM in 5-minute steps, from before until";
        return false;
      }
      if (day.count == MAX_WRITE_PERIODS) {
        error = "more than 3 periods in '" + group + "'";
        return false;
      }
      if (day.count > 0 && f <= day.until[day.count - 1]) {
        error = "periods in '" + group + "' must be ascending and must not overlap or touch";
        return false;
      }
      day.from[day.count] = (uint16_t) f;
      day.until[day.count] = (uint16_t) u;
      day.count++;
    }
    for (int d = 0; d < DAYS; d++) {
      if (!sel[d]) {
        continue;
      }
      if (seen[d]) {
        error = std::string("day ") + DAY_NAMES[d] + " appears twice";
        return false;
      }
      seen[d] = true;
      week[d] = day;
    }
  }
  return true;
}

static void appendClock(std::string &out, int minutes) {
  char buf[16];  // see appendTime: 8 would trigger GCC -Wformat-truncation
  snprintf(buf, sizeof(buf), "%02d%02d", minutes / 60, minutes % 60);
  out += buf;
}

static std::string formatDays(const bool sel[DAYS]) {
  std::string out;
  for (int d = 0; d < DAYS; d++) {
    if (!sel[d]) {
      continue;
    }
    int e = d;
    while (e + 1 < DAYS && sel[e + 1]) e++;
    if (!out.empty()) {
      out += ",";
    }
    out += DAY_NAMES[d];
    if (e - d >= 2) {
      out += "-";
      out += DAY_NAMES[e];
      d = e;
    } else if (e - d == 1) {
      out += ",";
      out += DAY_NAMES[e];
      d = e;
    }
  }
  return out;
}

std::string formatUserProgram(const DayProgram week[DAYS]) {
  std::string out;
  bool done[DAYS] = {false};
  for (int d = 0; d < DAYS; d++) {
    if (done[d] || week[d].count == 0) {
      continue;
    }
    bool sel[DAYS] = {false};
    for (int e = d; e < DAYS; e++) {
      if (!done[e] && week[e] == week[d]) {
        sel[e] = true;
        done[e] = true;
      }
    }
    if (!out.empty()) {
      out += "; ";
    }
    out += formatDays(sel);
    out += " ";
    for (int i = 0; i < week[d].count; i++) {
      if (i > 0) {
        out += ",";
      }
      appendClock(out, week[d].from[i]);
      out += "-";
      appendClock(out, week[d].until[i]);
    }
  }
  return out.empty() ? "none" : out;
}

#if defined(USE_EQIVA_KEY_BLE_ADMIN) || defined(EQ3_ADMIN_HOST_TEST)

std::string encodeUserDay(const DayProgram &day) {
  std::string p(10, '\0');
  uint16_t e[6] = {0, 0, 0, 0, 0, 0};
  const int n = day.count < MAX_WRITE_PERIODS ? day.count : MAX_WRITE_PERIODS;
  for (int k = 0; k < n; k++) {
    if (day.from[k] == 0) {
      p[0] = 1;  // access from 00:00: no start entry (app)
    } else {
      e[2 * k] = (uint16_t) (0x800 | ((day.from[k] / 5) & 0x7FF));
    }
    if (day.until[k] < 1440) {
      e[2 * k + 1] = (uint16_t) ((day.until[k] / 5) & 0x7FF);  // until 24:00: no end entry (app)
    }
  }
  for (int g = 0; g < 3; g++) {
    const uint32_t w = ((uint32_t) e[2 * g] << 12) | e[2 * g + 1];
    p[1 + 3 * g] = (char) ((w >> 16) & 0xFF);
    p[2 + 3 * g] = (char) ((w >> 8) & 0xFF);
    p[3 + 3 * g] = (char) (w & 0xFF);
  }
  return p;
}

DayProgram decodeUserDay(const std::string &block) {
  DayProgram day;
  if (block.size() < 10) {
    return day;
  }
  std::vector<std::pair<int, bool>> points;  // (minutes, state) of the used entries
  for (int g = 0; g < 3; g++) {
    const uint32_t w = ((uint32_t) (uint8_t) block[1 + 3 * g] << 16) | ((uint32_t) (uint8_t) block[2 + 3 * g] << 8) |
                       (uint32_t) (uint8_t) block[3 + 3 * g];
    const uint16_t entries[2] = {(uint16_t) ((w >> 12) & 0xFFF), (uint16_t) (w & 0xFFF)};
    for (uint16_t entry : entries) {
      const int minutes = (entry & 0x7FF) * 5;
      if (minutes == 0 || minutes > 1440) {
        continue;  // unused (or out of range)
      }
      points.emplace_back(minutes, (entry & 0x800) != 0);
    }
  }
  std::stable_sort(points.begin(), points.end(),
                   [](const std::pair<int, bool> &a, const std::pair<int, bool> &b) { return a.first < b.first; });
  // Windows as the parser accepts them: no zero-length window, no start at 24:00, and a window that
  // starts where the previous one ended is merged into it (the stable sort keeps "end" before "start").
  auto addWindow = [&day](int from, int until) {
    if (until <= from) {
      return;
    }
    if (day.count > 0 && day.until[day.count - 1] == from) {
      day.until[day.count - 1] = (uint16_t) until;
    } else if (day.count < MAX_DAY_PERIODS) {
      day.from[day.count] = (uint16_t) from;
      day.until[day.count] = (uint16_t) until;
      day.count++;
    }
  };
  int start = block[0] != 0 ? 0 : -1;
  for (const auto &pt : points) {
    if (pt.second && start < 0) {
      if (pt.first < 1440) {
        start = pt.first;
      }
    } else if (!pt.second && start >= 0) {
      addWindow(start, pt.first);
      start = -1;
    }
  }
  if (start >= 0) {
    addWindow(start, 1440);
  }
  return day;
}

std::vector<std::string> buildUserProgramWrites(int user, const DayProgram week[DAYS]) {
  std::vector<std::string> out;
  bool done[DAYS] = {false};
  for (int d = 0; d < DAYS; d++) {
    if (done[d]) {
      continue;
    }
    uint8_t mask = 0;
    for (int e = d; e < DAYS; e++) {
      if (!done[e] && week[e] == week[d]) {
        mask |= (uint8_t) (1 << e);
        done[e] = true;
      }
    }
    std::string p(1, (char) user);
    p += (char) mask;
    p += encodeUserDay(week[d]);
    out.push_back(p);
  }
  return out;
}

std::string formatUserProgramState(int user, const DayProgram week[DAYS]) {
  std::string text = std::to_string(user) + ": " + formatUserProgram(week);
  if (text.size() > 255) {
    text = text.substr(0, 252) + "...";  // ASCII only, so no UTF-8 character is split
  }
  return text;
}

std::string formatMountOptions(const std::string &payload) {
  if (payload.size() < 2) {
    return "unknown";
  }
  const uint8_t flags = (uint8_t) payload[0];
  return std::string((flags & 0x01) ? "LEFT" : "RIGHT") + "," + ((flags & 0x02) ? "HORIZONTAL" : "VERTICAL") + "," +
         std::to_string((uint8_t) payload[1]);
}

// --- Lock log ---

bool parseLogPage(const std::string &payload, int &page, std::vector<LogEntry> &entries, bool &end) {
  entries.clear();
  end = false;
  if (payload.empty()) {
    return false;
  }
  page = (uint8_t) payload[0];
  for (int i = 0; i < LOG_PAGE_ENTRIES; i++) {
    const size_t off = 1 + 7 * (size_t) i;
    if (off + 7 > payload.size()) {
      end = true;  // truncated page: nothing follows
      break;
    }
    LogEntry e;
    bool zero = true;
    for (int k = 0; k < 7; k++) {
      e[k] = (uint8_t) payload[off + k];
      zero = zero && e[k] == 0;
    }
    // Terminator (app), or zero padding (never a real entry: month 0 and no 0xFF no-date marker).
    if (e[6] == 0xFF || zero) {
      end = true;
      break;
    }
    entries.push_back(e);
  }
  return true;
}

static bool logHasDate(const LogEntry &e) { return !(e[3] == 0xFF && e[4] == 0xFF); }

// 0 unknown, 1 key, 2 button, 3 auto relock, 4 user (user numbers >= MAX_USERS count as unknown)
static int logSourceCode(const LogEntry &e) {
  const int hi = e[5] >> 4;
  if (hi == 4) {
    return (e[5] & 0x0F) < MAX_USERS ? 4 : 0;
  }
  return (hi >= 1 && hi <= 3) ? hi : 0;
}

static uint64_t logStamp(const LogEntry &e) {
  return ((uint64_t) e[0] << 32) | ((uint64_t) e[1] << 24) | ((uint64_t) e[2] << 16) | ((uint64_t) e[3] << 8) | e[4];
}

std::string formatLogEntryCompact(const LogEntry &e) {
  std::string out;
  if (logHasDate(e)) {
    char buf[16];  // 5 x 2 digits (% 100) + NUL
    snprintf(buf, sizeof(buf), "%02d%02d%02d%02d%02d", e[0] % 100, e[1] % 100, e[2] % 100, e[3] % 100, e[4] % 100);
    out = buf;
  } else {
    out = "----------";
  }
  const int src = logSourceCode(e);
  out += src == 4 ? (char) ('0' + (e[5] & 0x0F)) : "?KBA"[src];
  const int action = (e[6] >> 4) & 0x07;
  out += action <= 2 ? "LUO"[action] : '?';
  static const char *const RESULT[] = {"", "!", "x", "?"};
  out += RESULT[e[6] & 0x03];
  return out;
}

std::string formatLogPage(int page, const std::vector<LogEntry> &entries, bool end) {
  std::string out = std::to_string(page) + ":";
  for (size_t i = 0; i < entries.size(); i++) {
    if (i > 0) {
      out += ",";
    }
    out += formatLogEntryCompact(entries[i]);
  }
  if (end) {
    out += ";end";
  }
  return out;
}

bool logNewestFirst(const std::vector<LogEntry> &entries) {
  int descending = 0;
  int ascending = 0;
  const LogEntry *prev = nullptr;
  for (const LogEntry &e : entries) {
    if (!logHasDate(e)) {
      continue;
    }
    if (prev != nullptr) {
      if (logStamp(*prev) > logStamp(e)) descending++;
      if (logStamp(*prev) < logStamp(e)) ascending++;
    }
    prev = &e;
  }
  return descending >= ascending;  // tie / undecidable: assumed newest first (plan, Assumptions A1)
}

bool logFirstPageUnchanged(const std::vector<LogEntry> &read, size_t firstPageCount, const std::vector<LogEntry> &check) {
  return firstPageCount <= read.size() && check.size() == firstPageCount &&
         std::equal(check.begin(), check.end(), read.begin());
}

std::vector<LogEntry> newLogEntries(const std::vector<LogEntry> &known, const std::vector<LogEntry> &read) {
  std::vector<bool> used(known.size(), false);
  std::vector<LogEntry> fresh;
  for (const LogEntry &e : read) {
    bool found = false;
    for (size_t i = 0; i < known.size(); i++) {
      if (!used[i] && known[i] == e) {
        used[i] = true;
        found = true;
        break;
      }
    }
    if (!found) {
      fresh.push_back(e);
    }
  }
  return fresh;
}

int logUser(const LogEntry &e) { return logSourceCode(e) == 4 ? (e[5] & 0x0F) : -1; }

const char *logSource(const LogEntry &e) {
  static const char *const NAMES[] = {"unknown", "key", "button", "auto_relock", "user"};
  return NAMES[logSourceCode(e)];
}

const char *logAction(const LogEntry &e) {
  static const char *const NAMES[] = {"lock", "unlock", "open"};
  const int action = (e[6] >> 4) & 0x07;
  return action <= 2 ? NAMES[action] : "unknown";
}

const char *logResult(const LogEntry &e) {
  static const char *const NAMES[] = {"ok", "refused", "failed", "unknown"};
  return NAMES[e[6] & 0x03];
}

std::string logTime(const LogEntry &e) {
  if (!logHasDate(e)) {
    return "";
  }
  char buf[32];  // uint8_t ranges: at most 20 chars + NUL
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d", 2000 + e[0], e[1], e[2], e[3], e[4]);
  return buf;
}

std::string logName(const LogEntry &e, const UserEntry *users, int count) {
  const int user = logUser(e);
  if (user >= 0) {
    if (user < count && users[user].known && !users[user].deleted && !users[user].name.empty()) {
      return users[user].name;
    }
    return "user " + std::to_string(user);
  }
  switch (logSourceCode(e)) {
    case 1:
      return "key";
    case 2:
      return "button";
    case 3:
      return "auto relock";
    default:
      return "unknown";
  }
}

std::string formatLogEntryText(const LogEntry &e, const UserEntry *users, int count) {
  std::string out = logHasDate(e) ? logTime(e) : std::string("no date");
  out += " ";
  out += logName(e, users, count);
  out += ": ";
  out += logAction(e);
  if ((e[6] & 0x03) != 0) {
    out += " (";
    out += logResult(e);
    out += ")";
  }
  return out;
}

#endif  // admin

}  // namespace eq3admin

#endif
