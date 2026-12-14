#pragma once

#include <cctype>
#include <cstdint>
#include <string>

// QR code content of the eqiva key card: "M" + 12 hex (lock MAC) + "K" + 32 hex (card key) [+ serial].
namespace eq3card {

inline std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char) s[a])) a++;
  while (b > a && isspace((unsigned char) s[b - 1])) b--;
  return s.substr(a, b - a);
}

inline bool isHex(const std::string &s, size_t from, size_t n) {
  if (from + n > s.size()) return false;
  for (size_t i = from; i < from + n; i++) {
    if (!isxdigit((unsigned char) s[i])) return false;
  }
  return true;
}

// Lock MAC of a trimmed card text (MSB first, like string_to_mac), 0 if the text is no card.
inline uint64_t cardMac(const std::string &c) {
  if (c.size() < 46 || (c[0] != 'M' && c[0] != 'm') || (c[13] != 'K' && c[13] != 'k') || !isHex(c, 1, 12) ||
      !isHex(c, 14, 32)) {
    return 0;
  }
  uint64_t mac = 0;
  for (size_t i = 1; i < 13; i++) {
    const char ch = (char) tolower((unsigned char) c[i]);
    mac = (mac << 4) | (uint64_t) (isdigit((unsigned char) ch) ? ch - '0' : ch - 'a' + 10);
  }
  return mac;
}

// "AA:BB:CC:DD:EE:FF" (upper case, like address_str()).
inline std::string cardMacText(uint64_t mac) {
  static const char *const kHexDigits = "0123456789ABCDEF";
  std::string out;
  for (int i = 5; i >= 0; i--) {
    const uint8_t b = (uint8_t) (mac >> (8 * i));
    out += kHexDigits[b >> 4];
    out += kHexDigits[b & 0x0F];
    if (i > 0) out += ':';
  }
  return out;
}

}  // namespace eq3card
