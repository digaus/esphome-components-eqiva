#ifndef EQ3_ACCESS_HOST_TEST
#include "esphome/core/defines.h"
#endif
#if defined(USE_EQIVA_ACCESS) || defined(EQ3_ACCESS_HOST_TEST)

#include "access_util.h"

namespace esphome::eqiva_access {

bool allowedAt(const eq3admin::DayProgram week[eq3admin::DAYS], int day, int minute) {
  if (day < 0 || day >= eq3admin::DAYS || minute < 0 || minute >= 24 * 60) {
    return false;
  }
  const eq3admin::DayProgram &d = week[day];
  const int count = d.count < eq3admin::MAX_DAY_PERIODS ? d.count : eq3admin::MAX_DAY_PERIODS;
  for (int i = 0; i < count; i++) {
    if (minute >= d.from[i] && minute < d.until[i]) {
      return true;
    }
  }
  return false;
}

static bool keyChar(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
         c == ':' || c == '@' || c == '-';
}

bool validKey(const std::string &key) {
  if (key.empty() || key.size() > 31) {
    return false;
  }
  for (char c : key) {
    if (!keyChar(c)) {
      return false;
    }
  }
  return true;
}

std::string sanitizeKey(const std::string &key) {
  std::string out = key.substr(0, 31);
  for (char &c : out) {
    if (!keyChar(c)) {
      c = '?';
    }
  }
  return out;
}

}  // namespace esphome::eqiva_access

#endif
