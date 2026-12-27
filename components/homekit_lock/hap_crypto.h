#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Crypto and TLV8 building blocks of the HomeKit Accessory Protocol (HAP). SHA-512, X25519, Ed25519 and
// ChaCha20-Poly1305 come from the libsodium that ESPHome already links for its API encryption; only
// SRP-6a (3072 bit, pairing with the setup code), HKDF and Ed25519 signing are implemented here.

namespace esphome::homekit_lock {

static constexpr size_t SRP_SIZE = 384;
static constexpr size_t SRP_SALT_SIZE = 16;
static constexpr size_t PROOF_SIZE = 64;
static constexpr size_t KEY_SIZE = 32;
static constexpr size_t SIGNATURE_SIZE = 64;
static constexpr size_t TAG_SIZE = 16;

// --- TLV8 ---
enum TlvType : uint8_t {
  TLV_METHOD = 0x00,
  TLV_IDENTIFIER = 0x01,
  TLV_SALT = 0x02,
  TLV_PUBLIC_KEY = 0x03,
  TLV_PROOF = 0x04,
  TLV_ENCRYPTED_DATA = 0x05,
  TLV_STATE = 0x06,
  TLV_ERROR = 0x07,
  TLV_SIGNATURE = 0x0A,
  TLV_PERMISSIONS = 0x0B,
  TLV_SEPARATOR = 0xFF,
};

class Tlv {
 public:
  bool parse(const std::string &data);
  const std::string *get(uint8_t type) const;
  // First byte of an item, `missing` if there is none.
  int get_u8(uint8_t type, int missing = -1) const;

 protected:
  std::vector<std::pair<uint8_t, std::string>> items_;
};

void tlv_add(std::string &out, uint8_t type, const void *data, size_t len);
inline void tlv_add(std::string &out, uint8_t type, const std::string &data) {
  tlv_add(out, type, data.data(), data.size());
}
inline void tlv_add(std::string &out, uint8_t type, uint8_t value) { tlv_add(out, type, &value, 1); }

// --- Keys, signatures, encryption ---
void hkdf_sha512(uint8_t out[KEY_SIZE], const uint8_t *ikm, size_t ikm_len, const char *salt, const char *info);

void ed25519_public_key(uint8_t pk[KEY_SIZE], const uint8_t seed[KEY_SIZE]);
void ed25519_sign(uint8_t sig[SIGNATURE_SIZE], const std::string &msg, const uint8_t seed[KEY_SIZE],
                  const uint8_t pk[KEY_SIZE]);
bool ed25519_verify(const std::string &sig, const std::string &msg, const uint8_t pk[KEY_SIZE]);

// ChaCha20-Poly1305 with the 16 byte tag behind the text; nonce is the 8 byte part after four zero bytes.
void seal(std::string &out, const uint8_t key[KEY_SIZE], const uint8_t nonce[8], const void *aad, size_t aad_len,
          const void *data, size_t len);
bool open(std::string &out, const uint8_t key[KEY_SIZE], const uint8_t nonce[8], const void *aad, size_t aad_len,
          const void *data, size_t len);

// --- SRP-6a server: username "Pair-Setup", password = setup code ---
// What the server knows about the setup code: salt, verifier v and k*v mod N. For a setup code in the YAML they are
// computed at build time (__init__.py), so the firmware does not contain the code.
struct SrpParameters {
  uint8_t salt[SRP_SALT_SIZE];
  uint8_t verifier[SRP_SIZE];
  uint8_t kv[SRP_SIZE];
};
// The same at runtime with a random salt, for a generated setup code ("XXX-XX-XXX").
void srp_create_parameters(SrpParameters &out, const char *setup_code);

// Objects are large, keep them on the heap.
class SrpServer {
 public:
  // kv: k*v mod N. Creates the ephemeral key pair.
  void start(const uint8_t *kv);
  const uint8_t *public_key() const { return this->pub_b_; }
  // Checks the proof of the controller; on success session_key() and proof() are valid.
  bool verify(const std::string &pub_a, const std::string &proof, const uint8_t *salt, const uint8_t *verifier);
  const uint8_t *session_key() const { return this->session_key_; }
  const uint8_t *proof() const { return this->proof_; }
  ~SrpServer();

 protected:
  uint8_t secret_b_[KEY_SIZE];
  uint8_t pub_b_[SRP_SIZE];
  uint8_t session_key_[64];
  uint8_t proof_[PROOF_SIZE];
};

}  // namespace esphome::homekit_lock
