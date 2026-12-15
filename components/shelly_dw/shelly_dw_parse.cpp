#ifndef SHELLY_DW_HOST_TEST
#include "esphome/core/defines.h"
#endif

#include "shelly_dw_parse.h"

#include <cctype>

namespace shelly_dw_parse {

// Value length of a BTHome v2 object id, 0 = unknown (objects carry no length byte).
// ESPHome 2026.11.2 bthome_mithermometer table + 0x3A button, 0x3C dimmer.
static size_t objectLength(uint8_t id) {
  switch (id) {
    case 0x00: case 0x01: case 0x09: case 0x0F: case 0x10: case 0x11: case 0x15: case 0x16:
    case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E:
    case 0x1F: case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26:
    case 0x27: case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E:
    case 0x2F: case 0x3A: case 0x46: case 0x57: case 0x58: case 0x59: case 0x60:
      return 1;
    case 0x02: case 0x03: case 0x06: case 0x07: case 0x08: case 0x0C: case 0x0D: case 0x0E:
    case 0x12: case 0x13: case 0x14: case 0x3C: case 0x3D: case 0x3F: case 0x40: case 0x41:
    case 0x43: case 0x44: case 0x45: case 0x47: case 0x48: case 0x49: case 0x4A: case 0x51:
    case 0x52: case 0x56: case 0x5A: case 0x5D: case 0x5E: case 0x5F: case 0x61: case 0xF0:
      return 2;
    case 0x04: case 0x05: case 0x0A: case 0x0B: case 0x42: case 0x4B: case 0xF2:
      return 3;
    case 0x3E: case 0x4C: case 0x4D: case 0x4E: case 0x4F: case 0x50: case 0x55: case 0x5B:
    case 0x5C: case 0x62: case 0x63: case 0xF1:
      return 4;
    default:
      return 0;
  }
}

Frame parseFrame(const uint8_t *data, size_t size) {
  Frame f;
  if (data == nullptr || size < 2 || ((data[0] >> 5) & 0x07) != 2) {
    return f;  // too short or not BTHome v2
  }
  const uint8_t info = data[0];
  size_t pos = 1;
  if (info & 0x02) {  // MAC included (reversed byte order)
    if (size < 7) return f;
    for (int i = 5; i >= 0; i--) f.advertised = (f.advertised << 8) | data[1 + i];
    pos = 7;
  }
  if (info & 0x01) {
    f.encrypted = true;
    return f;
  }
  f.valid = true;
  while (pos < size) {
    const uint8_t id = data[pos];
    const size_t len = objectLength(id);
    if (len == 0 || pos + 1 + len > size) {
      if (len == 0) f.unknown_id = id;
      else f.truncated = true;
      break;
    }
    const uint8_t v = data[pos + 1];
    if (id == 0x00) f.packet_id = v;
    else if (id == 0x01) f.battery = v;
    else if (id == 0x2D) f.window = v ? 1 : 0;
    else if (id == 0x3F) {
      f.rotation = (int16_t) (data[pos + 1] | (data[pos + 2] << 8));
      f.has_rotation = true;
    }
    pos += 1 + len;
  }
  return f;
}

bool parseMac(const std::string &text, uint64_t &address) {
  size_t a = 0, b = text.size();
  while (a < b && isspace((unsigned char) text[a])) a++;
  while (b > a && isspace((unsigned char) text[b - 1])) b--;
  if (a == b) {
    address = 0;
    return true;
  }
  if (b - a != 17) return false;
  uint64_t v = 0;
  for (size_t i = 0; i < 17; i++) {
    const char c = text[a + i];
    if (i % 3 == 2) {
      if (c != ':') return false;
      continue;
    }
    if (!isxdigit((unsigned char) c)) return false;
    v = (v << 4) | (uint64_t) (isdigit((unsigned char) c) ? c - '0' : (tolower((unsigned char) c) - 'a' + 10));
  }
  address = v;
  return true;
}

Verdict judge(const Frame &f, uint64_t scanner, uint64_t configured, int &lastPacket) {
  const uint64_t source = f.advertised != 0 ? f.advertised : scanner;
  if (configured == 0 || source != configured) return Verdict::OTHER_DEVICE;
  if (f.encrypted) return Verdict::ENCRYPTED;
  if (!f.valid) return Verdict::INVALID;
  if (f.packet_id >= 0 && f.packet_id == lastPacket) return Verdict::DUPLICATE;
  if (!f.truncated) lastPacket = f.packet_id;  // a complete copy of a cut-off frame still counts
  return Verdict::PUBLISH;
}

}  // namespace shelly_dw_parse
