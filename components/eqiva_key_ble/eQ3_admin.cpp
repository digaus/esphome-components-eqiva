#ifndef EQ3_ADMIN_HOST_TEST
#include "esphome/core/defines.h"
#endif
#if defined(USE_EQIVA_KEY_BLE_ADMIN) || defined(EQ3_ADMIN_HOST_TEST)

#include "eQ3_admin.h"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

namespace eq3admin {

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

}  // namespace eq3admin

#endif
