// Host test of components/eqiva_key_ble/eQ3_util.cpp and eQ3_message.cpp: the bytes that are sent to the lock. The
// expected bytes are those of the version that still used string streams. From the root of the repo:
// clang++ -std=c++17 -Wall -Wextra -Itests/eqiva_key_ble/stubs -Icomponents/eqiva_key_ble \
//   tests/eqiva_key_ble/message_test.cpp -o /tmp/message_test && /tmp/message_test
#include <time.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

static time_t now = 0;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wnon-c-typedef-for-linkage"
#pragma GCC diagnostic ignored "-Wsometimes-uninitialized"
#endif
#define time(result) now
#include "eQ3_util.cpp"
#include "eQ3_message.cpp"
#undef time
#pragma GCC diagnostic pop

static int failures = 0;

static std::string hex(const std::string &bytes) {
  std::string text;
  char buffer[3];
  for (const char byte : bytes) {
    snprintf(buffer, sizeof(buffer), "%02x", static_cast<unsigned>(static_cast<uint8_t>(byte)));
    text += buffer;
  }
  return text;
}

#define CHECK_HEX(bytes, expected) \
  do { \
    const std::string actual = hex(bytes); \
    if (actual != (expected)) { \
      printf("FAIL %s, line %d: %s is %s\n", __func__, __LINE__, #bytes, actual.c_str()); \
      failures++; \
    } \
  } while (0)

// A literal with its NUL bytes
template<size_t N> static std::string bytes(const char (&literal)[N]) { return std::string(literal, N - 1); }

// first, first + 1, ...
static std::string count(size_t length, int first = 0) {
  std::string data;
  for (size_t i = 0; i < length; i++)
    data.push_back(static_cast<char>(first + i));
  return data;
}

static const std::string KEY = count(16, 0xF8);                            // f8 ... ff 00 ... 07
static const std::string NONCE = bytes("\x00\xff\x80\x7f\x00\x0a\x20\x01");

static void test_hexstring_to_string() {
  CHECK_HEX(hexstring_to_string(""), "");
  CHECK_HEX(hexstring_to_string("00017f80FfaB0a20"), "00017f80ffab0a20");
  CHECK_HEX(hexstring_to_string("0123456789abcdefFEDCBA9876543210"), "0123456789abcdeffedcba9876543210");
  CHECK_HEX(hexstring_to_string("7"), "07");
  CHECK_HEX(hexstring_to_string("abc"), "ab0c");
  // Not checked, but always one byte for each pair
  CHECK_HEX(hexstring_to_string("zz1zz1"), "000100");
  CHECK_HEX(hexstring_to_string(" 11 \t2+3-10x"), "01010203ff00");
  CHECK_HEX(hexstring_to_string(bytes("\x00\x31\x31\x00\xff\x31\x31\xff")), "00010001");
}

static void test_string_to_hex() {
  CHECK_HEX(string_to_hex(""), "");
  CHECK_HEX(string_to_hex(bytes("\x00\x01\x7f\x80\xff\xab\x00")), hex("00017F80FFAB00"));
  const std::string all = count(256);
  CHECK_HEX(hexstring_to_string(string_to_hex(all)), hex(all));
}

static void test_aes() {
  // FIPS 197, appendix C.1: checks the stub
  std::string data = bytes("\x00\x11\x22\x33\x44\x55\x66\x77\x88\x99\xaa\xbb\xcc\xdd\xee\xff");
  std::string key = count(16);
  CHECK_HEX(encrypt_aes_ecb(data, key), "69c4e0d86a7b0430d8cdb78070b4c55a");
  data += data;
  CHECK_HEX(encrypt_aes_ecb(data, key), "69c4e0d86a7b0430d8cdb78070b4c55a69c4e0d86a7b0430d8cdb78070b4c55a");
  data.clear();
  CHECK_HEX(encrypt_aes_ecb(data, key), "");
  // Unchanged if a length is wrong
  data = "123";
  CHECK_HEX(encrypt_aes_ecb(data, key), "313233");
}

static void test_compute_nonce() {
  CHECK_HEX(compute_nonce(static_cast<char>(0x87), NONCE, 0x80FF), "8700ff807f000a2001000080ff");
  CHECK_HEX(compute_nonce(0, NONCE, 0), "0000ff807f000a200100000000");
  CHECK_HEX(compute_nonce(4, "", 1), "0400000001");
}

static void test_compute_auth_value() {
  CHECK_HEX(compute_auth_value("", 4, NONCE, 1, KEY), "8fcd691a");
  CHECK_HEX(compute_auth_value(count(8, 0xFC), static_cast<char>(0x87), NONCE, 0x0100, KEY), "8b003c3e");
  CHECK_HEX(compute_auth_value(count(16), static_cast<char>(0x82), NONCE, 0xFFFF, KEY), "0578a4fb");
  CHECK_HEX(compute_auth_value(count(23, 0xF0), 4, NONCE, 2, KEY), "6d630386");
  CHECK_HEX(compute_auth_value(count(300), static_cast<char>(0x90), NONCE, 2, KEY), "122a4ddd");
}

static void test_crypt_data() {
  CHECK_HEX(crypt_data("", 4, NONCE, 1, KEY), "");
  CHECK_HEX(crypt_data(count(8, 0xFC), static_cast<char>(0x87), NONCE, 0x0100, KEY), "b95039c62f895bbb");
  CHECK_HEX(crypt_data(count(16), static_cast<char>(0x82), NONCE, 0xFFFF, KEY), "77da66b9bf19fe5cfda10105593e8d26");
  CHECK_HEX(crypt_data(count(38, 0xF0), 4, NONCE, 2, KEY),
            "6e11c0af36359499ff1356a7b06155aa76b02469c98ac911439eec2d3cbaf24f1d6cc411fce1");
  // Encrypts and decrypts
  const std::string data = count(300);
  CHECK_HEX(crypt_data(crypt_data(data, 4, NONCE, 7, KEY), 4, NONCE, 7, KEY), hex(data));
  // Unchanged if a length is wrong
  CHECK_HEX(crypt_data("123", 4, NONCE, 1, "short"), "313233");
  CHECK_HEX(crypt_data("123", 4, "short", 1, KEY), "313233");
}

static void test_encode() {
  ClientState state{};
  state.user_id = static_cast<char>(0xFF);
  state.local_session_nonce = NONCE;
  CHECK_HEX(eQ3Message::Connection_Request_Message().encode(&state), "ff00ff807f000a2001");
  state.user_id = 0;
  state.local_session_nonce.clear();
  CHECK_HEX(eQ3Message::Connection_Request_Message().encode(&state), "00");

  setenv("TZ", "UTC0", 1);
  tzset();
  now = 1767225600;  // 2026-01-01 00:00:00
  CHECK_HEX(eQ3Message::StatusRequestMessage().encode(&state), "1a0101000000");
  now = 1956527998;  // 2031-12-31 23:59:58
  CHECK_HEX(eQ3Message::StatusRequestMessage().encode(&state), "1f0c1f173b3a");

  CHECK_HEX(eQ3Message::CommandMessage(0).encode(&state), "00");
  CHECK_HEX(eQ3Message::CommandMessage(2).encode(&state), "02");

  state.lock_turns = 0;
  CHECK_HEX(eQ3Message::Mount_Options_Set_Message().encode(&state), "0000");
  state.turn_left = true;
  state.lock_turns = 2;
  CHECK_HEX(eQ3Message::Mount_Options_Set_Message().encode(&state), "0102");
  state.key_horizontal = true;
  CHECK_HEX(eQ3Message::Mount_Options_Set_Message().encode(&state), "0302");
  state.turn_left = false;
  CHECK_HEX(eQ3Message::Mount_Options_Set_Message().encode(&state), "0202");

  eQ3Message::PairingRequestMessage pairing;
  pairing.data = NONCE;
  CHECK_HEX(pairing.encode(&state), hex(NONCE));
  CHECK_HEX(eQ3Message::RawMessage(static_cast<char>(0x90), NONCE).encode(&state), hex(NONCE));
  CHECK_HEX(eQ3Message::Message(NONCE).encode(&state), "");
}

int main() {
  test_hexstring_to_string();
  test_string_to_hex();
  test_aes();
  test_compute_nonce();
  test_compute_auth_value();
  test_crypt_data();
  test_encode();
  printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures != 0;
}
