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

bool validKey(const std::string &key) {
  if (key.empty() || key.size() > 31) {
    return false;
  }
  for (char c : key) {
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
                    c == '.' || c == ':' || c == '@' || c == '-';
    if (!ok) {
      return false;
    }
  }
  return true;
}

}  // namespace esphome::eqiva_access

#endif
