#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Minimal BTHome v2 parsing for the Shelly BLU Door/Window (https://bthome.io/format/).
namespace shelly_dw_parse {

struct Frame {
  bool valid{false};          // BTHome v2 frame that could be parsed (possibly partly)
  bool encrypted{false};      // encrypted frame: not parsed
  uint64_t advertised{0};     // MAC from the frame (MAC-included flag), 0 if none
  int packet_id{-1};          // 0x00, -1 if absent
  int battery{-1};            // 0x01 in %, -1 if absent
  int window{-1};             // 0x2D: 1 open, 0 closed, -1 if absent
  bool has_rotation{false};   // 0x3F present
  int rotation{0};            // 0x3F in 0.1 degree (signed int16)
  int unknown_id{-1};         // object id that stopped parsing, -1 if none
  bool truncated{false};      // an object was cut off (the frame may come again complete)
};

// data = service data of UUID 0xFCD2 (first byte = advertising info).
Frame parseFrame(const uint8_t *data, size_t size);
// "AA:BB:CC:DD:EE:FF" (case-insensitive) -> 48-bit address; "" -> 0. False if malformed.
bool parseMac(const std::string &text, uint64_t &address);

enum class Verdict { OTHER_DEVICE, ENCRYPTED, INVALID, DUPLICATE, PUBLISH };
// What to do with frame `f` received from `scanner` for the sensor `configured` (0 = none). The embedded
// MAC (MAC-included flag) is authoritative when present. PUBLISH stores the packet id in `lastPacket`
// (-1 = none yet; not for a truncated frame); a repeated packet id gives DUPLICATE.
Verdict judge(const Frame &f, uint64_t scanner, uint64_t configured, int &lastPacket);

}  // namespace shelly_dw_parse
