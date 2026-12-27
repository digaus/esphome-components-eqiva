#include "hap_crypto.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include <sodium.h>
#ifndef CONFIGURED
#define CONFIGURED 1  // silences a warning of the private header
#endif
extern "C" {
#include <sodium/private/ed25519_ref10.h>
}

#include "esphome/core/application.h"
#include "esphome/core/helpers.h"

namespace esphome::homekit_lock {

// --- TLV8 ---

bool Tlv::parse(const std::string &data) {
  this->items_.clear();
  size_t pos = 0;
  int previous = -1;  // type of the item before, if it was a full 255 byte fragment
  while (pos < data.size()) {
    if (data.size() - pos < 2)
      return false;
    const uint8_t type = data[pos];
    const uint8_t len = data[pos + 1];
    pos += 2;
    if (data.size() - pos < len)
      return false;
    if (previous == type) {
      this->items_.back().second.append(data, pos, len);
    } else {
      this->items_.emplace_back(type, data.substr(pos, len));
    }
    previous = len == 255 ? type : -1;
    pos += len;
  }
  return true;
}

const std::string *Tlv::get(uint8_t type) const {
  for (const auto &item : this->items_) {
    if (item.first == type)
      return &item.second;
  }
  return nullptr;
}

int Tlv::get_u8(uint8_t type, int missing) const {
  const std::string *value = this->get(type);
  return value == nullptr || value->empty() ? missing : static_cast<uint8_t>((*value)[0]);
}

void tlv_add(std::string &out, uint8_t type, const void *data, size_t len) {
  const char *p = static_cast<const char *>(data);
  do {
    const size_t n = std::min<size_t>(len, 255);
    out.push_back(static_cast<char>(type));
    out.push_back(static_cast<char>(n));
    out.append(p, n);
    p += n;
    len -= n;
  } while (len > 0);
}

// --- HKDF-SHA-512 ---

static void hmac_sha512(uint8_t out[64], const uint8_t *key, size_t key_len, const void *data, size_t len,
                        const uint8_t *tail, size_t tail_len) {
  uint8_t pad[128] = {};
  if (key_len > sizeof(pad)) {
    crypto_hash_sha512(pad, key, key_len);
  } else {
    memcpy(pad, key, key_len);
  }
  for (uint8_t &b : pad)
    b ^= 0x36;
  crypto_hash_sha512_state st;
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, pad, sizeof(pad));
  crypto_hash_sha512_update(&st, static_cast<const uint8_t *>(data), len);
  crypto_hash_sha512_update(&st, tail, tail_len);
  crypto_hash_sha512_final(&st, out);
  for (uint8_t &b : pad)
    b ^= 0x36 ^ 0x5c;
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, pad, sizeof(pad));
  crypto_hash_sha512_update(&st, out, 64);
  crypto_hash_sha512_final(&st, out);
  sodium_memzero(pad, sizeof(pad));
}

void hkdf_sha512(uint8_t out[KEY_SIZE], const uint8_t *ikm, size_t ikm_len, const char *salt, const char *info) {
  static const uint8_t ONE = 1;
  uint8_t block[64];
  hmac_sha512(block, reinterpret_cast<const uint8_t *>(salt), strlen(salt), ikm, ikm_len, &ONE, 0);
  uint8_t prk[64];
  memcpy(prk, block, sizeof(prk));
  hmac_sha512(block, prk, sizeof(prk), info, strlen(info), &ONE, 1);  // one block is enough for 32 bytes
  memcpy(out, block, KEY_SIZE);
  sodium_memzero(block, sizeof(block));
  sodium_memzero(prk, sizeof(prk));
}

// --- Ed25519 ---
// ESPHome's libsodium has the curve arithmetic and the verification, but leaves out signing.

static void ed25519_expand(uint8_t az[64], const uint8_t seed[KEY_SIZE]) {
  crypto_hash_sha512(az, seed, KEY_SIZE);
  az[0] &= 248;
  az[31] &= 127;
  az[31] |= 64;
}

void ed25519_public_key(uint8_t pk[KEY_SIZE], const uint8_t seed[KEY_SIZE]) {
  uint8_t az[64];
  ge25519_p3 a;
  ed25519_expand(az, seed);
  ge25519_scalarmult_base(&a, az);
  ge25519_p3_tobytes(pk, &a);
  sodium_memzero(az, sizeof(az));
}

void ed25519_sign(uint8_t sig[SIGNATURE_SIZE], const std::string &msg, const uint8_t seed[KEY_SIZE],
                  const uint8_t pk[KEY_SIZE]) {
  uint8_t az[64], nonce[64], hram[64];
  const uint8_t *m = reinterpret_cast<const uint8_t *>(msg.data());
  ed25519_expand(az, seed);
  crypto_hash_sha512_state st;
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, az + 32, 32);
  crypto_hash_sha512_update(&st, m, msg.size());
  crypto_hash_sha512_final(&st, nonce);
  sc25519_reduce(nonce);
  ge25519_p3 r;
  ge25519_scalarmult_base(&r, nonce);
  ge25519_p3_tobytes(sig, &r);
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, sig, 32);
  crypto_hash_sha512_update(&st, pk, 32);
  crypto_hash_sha512_update(&st, m, msg.size());
  crypto_hash_sha512_final(&st, hram);
  sc25519_reduce(hram);
  sc25519_muladd(sig + 32, hram, az, nonce);
  sodium_memzero(az, sizeof(az));
  sodium_memzero(nonce, sizeof(nonce));
}

bool ed25519_verify(const std::string &sig, const std::string &msg, const uint8_t pk[KEY_SIZE]) {
  return sig.size() == SIGNATURE_SIZE &&
         crypto_sign_ed25519_verify_detached(reinterpret_cast<const uint8_t *>(sig.data()),
                                             reinterpret_cast<const uint8_t *>(msg.data()), msg.size(), pk) == 0;
}

// --- ChaCha20-Poly1305 ---

void seal(std::string &out, const uint8_t key[KEY_SIZE], const uint8_t nonce[8], const void *aad, size_t aad_len,
          const void *data, size_t len) {
  uint8_t n[12] = {};
  memcpy(n + 4, nonce, 8);
  const size_t offset = out.size();
  out.resize(offset + len + TAG_SIZE);
  crypto_aead_chacha20poly1305_ietf_encrypt(reinterpret_cast<uint8_t *>(&out[offset]), nullptr,
                                            static_cast<const uint8_t *>(data), len,
                                            static_cast<const uint8_t *>(aad), aad_len, nullptr, n, key);
}

bool open(std::string &out, const uint8_t key[KEY_SIZE], const uint8_t nonce[8], const void *aad, size_t aad_len,
          const void *data, size_t len) {
  if (len < TAG_SIZE)
    return false;
  uint8_t n[12] = {};
  memcpy(n + 4, nonce, 8);
  const size_t offset = out.size();
  out.resize(offset + len - TAG_SIZE + 1);  // +1: a valid pointer for an empty text
  const bool ok = crypto_aead_chacha20poly1305_ietf_decrypt(reinterpret_cast<uint8_t *>(&out[offset]), nullptr,
                                                            nullptr, static_cast<const uint8_t *>(data), len,
                                                            static_cast<const uint8_t *>(aad), aad_len, n, key) == 0;
  out.resize(ok ? offset + len - TAG_SIZE : offset);
  return ok;
}

// --- 3072 bit modular arithmetic (Montgomery) ---

static constexpr size_t LIMBS = SRP_SIZE / 4;
using Big = uint32_t[LIMBS];

// Generated constants of the 3072 bit group of RFC 5054 (g = 5), little endian 32 bit limbs.
static const uint32_t SRP_N[LIMBS] = {
    0xffffffff, 0xffffffff, 0xa93ad2ca, 0x4b82d120, 0xe0fd108e, 0x43db5bfc, 0x74e5ab31, 0x08e24fa0,
    0xbad946e2, 0x770988c0, 0x7a615d6c, 0xbbe11757, 0x177b200c, 0x521f2b18, 0x3ec86a64, 0xd8760273,
    0xd98a0864, 0xf12ffa06, 0x1ad2ee6b, 0xcee3d226, 0x4a25619d, 0x1e8c94e0, 0xdb0933d7, 0xabf5ae8c,
    0xa6e1e4c7, 0xb3970f85, 0x5d060c7d, 0x8aea7157, 0x58dbef0a, 0xecfb8504, 0xdf1cba64, 0xa85521ab,
    0x04507a33, 0xad33170d, 0x8aaac42d, 0x15728e5a, 0x98fa0510, 0x15d22618, 0xea956ae5, 0x3995497c,
    0x95581718, 0xde2bcbf6, 0x6f4c52c9, 0xb5c55df0, 0xec07a28f, 0x9b2783a2, 0x180e8603, 0xe39e772c,
    0x2e36ce3b, 0x32905e46, 0xca18217c, 0xf1746c08, 0x4abc9804, 0x670c354e, 0x7096966d, 0x9ed52907,
    0x208552bb, 0x1c62f356, 0xdca3ad96, 0x83655d23, 0xfd24cf5f, 0x69163fa8, 0x1c55d39a, 0x98da4836,
    0xa163bf05, 0xc2007cb8, 0xece45b3d, 0x49286651, 0x7c4b1fe6, 0xae9f2411, 0x5a899fa5, 0xee386bfb,
    0xf406b7ed, 0x0bff5cb6, 0xa637ed6b, 0xf44c42e9, 0x625e7ec6, 0xe485b576, 0x6d51c245, 0x4fe1356d,
    0xf25f1437, 0x302b0a6d, 0xcd3a431b, 0xef9519b3, 0x8e3404dd, 0x514a0879, 0x3b139b22, 0x020bbea6,
    0x8a67cc74, 0x29024e08, 0x80dc1cd1, 0xc4c6628b, 0x2168c234, 0xc90fdaa2, 0xffffffff, 0xffffffff};
// R^2 mod N with R = 2^3072: converts into the Montgomery domain
static const uint32_t SRP_RR[LIMBS] = {
    0x38d241cd, 0x2697ca91, 0x60e7f138, 0x3587f069, 0xe5c1db66, 0x4f30b920, 0xb15ba577, 0x95823215,
    0x64894d96, 0x4335aacb, 0x3c6ed6a3, 0xae128402, 0xfa8406ab, 0xfc1187a5, 0x15b17ffa, 0x682aab9a,
    0x26e335d7, 0xbc2b64cf, 0xabb0b76a, 0x8aa61391, 0xe41a52b2, 0x1ef22571, 0xa993d147, 0x1d93075a,
    0xa77dedda, 0xfea5187f, 0x443561c6, 0xaf80d4b5, 0x83df2859, 0xb186424b, 0x8a59bc7f, 0x1caefc18,
    0x1d18f0c8, 0x1b9d0127, 0xc3c0b3f4, 0x3efef29d, 0x08108c0c, 0x785483c6, 0x56e88b53, 0x4f127682,
    0x38d6fcdd, 0xbfd961d5, 0x78024208, 0xb41a05f0, 0x563706fb, 0x19cc8d59, 0x6ecc4987, 0x5a7795d8,
    0x439f12eb, 0x9a678bf4, 0xc043f99c, 0x7cda502e, 0x61e37f74, 0x0672a33d, 0xefc802af, 0x19c2883e,
    0x670d9c6f, 0x7ded489e, 0x2c4b8e90, 0xa73d0103, 0xd5965134, 0x8c6cbd34, 0xd85b0a83, 0x77a5c747,
    0x16fd7568, 0x109d099e, 0xbc8d5e9e, 0xa5daf736, 0x24b7e495, 0x7139d0ab, 0x5da184d5, 0x49cd9d70,
    0x571f2c1c, 0x2276cb40, 0xdc396086, 0xaf0ec45c, 0xc27fdd33, 0xaa05da05, 0x67db7edc, 0x9875d4c1,
    0x9fbf543f, 0x5caa6900, 0xf28de772, 0xfa022336, 0x648bee54, 0xfae1cd10, 0x69695c75, 0x2ad479fe,
    0x5542f96c, 0x84895a7c, 0xe0669e0f, 0xa332e8e3, 0x31ad0295, 0x44c4e4e4, 0x51df35da, 0x5ac8b4fb};
// H(N) xor H(g)
static const uint8_t SRP_HNG[64] = {
    0xb3, 0xd6, 0x3e, 0xf6, 0xaa, 0xfb, 0x2e, 0x97, 0x96, 0xda, 0xe0, 0x06, 0xfe, 0x60, 0xf2, 0x0e,
    0x53, 0x26, 0xfe, 0x1e, 0x1c, 0x52, 0xa5, 0x02, 0x1e, 0xb2, 0x17, 0x47, 0xca, 0x33, 0xdf, 0xea,
    0x8f, 0xf2, 0x03, 0xbd, 0x45, 0xa2, 0x54, 0x43, 0x95, 0xd7, 0x3d, 0x19, 0x89, 0x9c, 0x17, 0x4a,
    0x68, 0x3c, 0x9e, 0x78, 0x32, 0x96, 0xdd, 0x16, 0x93, 0xeb, 0xc7, 0x1c, 0xf5, 0xa5, 0x3d, 0xa3};

static void from_bytes(Big r, const uint8_t *be) {
  for (size_t i = 0; i < LIMBS; i++) {
    const uint8_t *p = be + SRP_SIZE - 4 * (i + 1);
    r[i] = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  }
}

static void to_bytes(uint8_t *be, const Big a) {
  for (size_t i = 0; i < LIMBS; i++) {
    uint8_t *p = be + SRP_SIZE - 4 * (i + 1);
    p[0] = a[i] >> 24;
    p[1] = a[i] >> 16;
    p[2] = a[i] >> 8;
    p[3] = a[i];
  }
}

// r -= N if r (with the overflow bit) >= N
static void reduce_once(Big r, uint32_t overflow) {
  bool greater_equal = overflow != 0;
  if (!greater_equal) {
    greater_equal = true;
    for (size_t i = LIMBS; i-- > 0;) {
      if (r[i] != SRP_N[i]) {
        greater_equal = r[i] > SRP_N[i];
        break;
      }
    }
  }
  if (!greater_equal)
    return;
  uint32_t borrow = 0;
  for (size_t i = 0; i < LIMBS; i++) {
    const uint64_t d = uint64_t(r[i]) - SRP_N[i] - borrow;
    r[i] = d;
    borrow = (d >> 32) & 1;
  }
}

// r = a * b / R mod N. -N^-1 mod 2^32 is 1 for this N (its low limb is 0xffffffff), so m is just t[0].
static void mont_mul(Big r, const Big a, const Big b) {
  uint32_t t[LIMBS + 2] = {};
  for (size_t i = 0; i < LIMBS; i++) {
    uint64_t carry = 0;
    for (size_t j = 0; j < LIMBS; j++) {
      carry += uint64_t(a[j]) * b[i] + t[j];
      t[j] = carry;
      carry >>= 32;
    }
    carry += t[LIMBS];
    t[LIMBS] = carry;
    t[LIMBS + 1] = carry >> 32;

    const uint32_t m = t[0];
    carry = (uint64_t(m) * SRP_N[0] + t[0]) >> 32;
    for (size_t j = 1; j < LIMBS; j++) {
      carry += uint64_t(m) * SRP_N[j] + t[j];
      t[j - 1] = carry;
      carry >>= 32;
    }
    carry += t[LIMBS];
    t[LIMBS - 1] = carry;
    t[LIMBS] = t[LIMBS + 1] + (carry >> 32);
  }
  memcpy(r, t, sizeof(Big));
  reduce_once(r, t[LIMBS]);
}

static void to_mont(Big r, const Big a) { mont_mul(r, a, SRP_RR); }

static void from_mont(Big r, const Big a) {
  Big one = {1};
  mont_mul(r, a, one);
}

// r = base ^ exp in the Montgomery domain, exp big endian, 4 bit window
static void mont_exp(Big r, const Big base, const uint8_t *exp, size_t exp_len) {
  auto table = std::make_unique<Big[]>(16);
  Big one = {1};
  to_mont(table[0], one);
  memcpy(table[1], base, sizeof(Big));
  for (size_t i = 2; i < 16; i++)
    mont_mul(table[i], table[i - 1], base);
  Big acc;
  memcpy(acc, table[0], sizeof(Big));
  for (size_t i = 0; i < exp_len * 2; i++) {
    if (i % 16 == 0)
      App.feed_wdt();  // the whole calculation takes one to two seconds on an ESP32-C3
    for (int k = 0; k < 4; k++)
      mont_mul(acc, acc, acc);
    const uint8_t window = i % 2 == 0 ? exp[i / 2] >> 4 : exp[i / 2] & 0x0F;
    mont_mul(acc, acc, table[window]);
  }
  memcpy(r, acc, sizeof(Big));
  sodium_memzero(table.get(), 16 * sizeof(Big));
}

// --- SRP-6a ---

// k = H(N | PAD(g))
static const uint8_t SRP_K[64] = {
    0xa9, 0xc2, 0xe2, 0x55, 0x9b, 0xf0, 0xeb, 0xb5, 0x3f, 0x0c, 0xbb, 0xf6, 0x22, 0x82, 0x90, 0x6b,
    0xed, 0xe7, 0xf2, 0x18, 0x2f, 0x00, 0x67, 0x82, 0x11, 0xfb, 0xd5, 0xbd, 0xe5, 0xb2, 0x85, 0x03,
    0x3a, 0x49, 0x93, 0x50, 0x3b, 0x87, 0x39, 0x7f, 0x9b, 0xe5, 0xec, 0x02, 0x08, 0x0f, 0xed, 0xbc,
    0x08, 0x35, 0x58, 0x7a, 0xd0, 0x39, 0x06, 0x08, 0x79, 0xb8, 0x62, 0x1e, 0x8c, 0x36, 0x59, 0xe0};

void srp_create_parameters(SrpParameters &out, const char *setup_code) {
  random_bytes(out.salt, sizeof(out.salt));
  // x = H(salt | H("Pair-Setup:" | setup code))
  uint8_t x[64];
  crypto_hash_sha512_state st;
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, reinterpret_cast<const uint8_t *>("Pair-Setup:"), 11);
  crypto_hash_sha512_update(&st, reinterpret_cast<const uint8_t *>(setup_code), strlen(setup_code));
  crypto_hash_sha512_final(&st, x);
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, out.salt, sizeof(out.salt));
  crypto_hash_sha512_update(&st, x, sizeof(x));
  crypto_hash_sha512_final(&st, x);

  Big v = {5};  // v = g^x
  to_mont(v, v);
  mont_exp(v, v, x, sizeof(x));
  sodium_memzero(x, sizeof(x));
  uint8_t k_bytes[SRP_SIZE] = {};
  memcpy(k_bytes + SRP_SIZE - sizeof(SRP_K), SRP_K, sizeof(SRP_K));
  Big kv;
  from_bytes(kv, k_bytes);
  to_mont(kv, kv);
  from_mont(v, v);
  mont_mul(kv, kv, v);
  to_bytes(out.verifier, v);
  to_bytes(out.kv, kv);
}

void SrpServer::start(const uint8_t *kv) {
  Big x, y;
  do {
    random_bytes(this->secret_b_, sizeof(this->secret_b_));
    Big g = {5};
    to_mont(x, g);
    mont_exp(x, x, this->secret_b_, sizeof(this->secret_b_));
    from_mont(x, x);
    from_bytes(y, kv);
    uint64_t carry = 0;
    for (size_t i = 0; i < LIMBS; i++) {
      carry += uint64_t(x[i]) + y[i];
      x[i] = carry;
      carry >>= 32;
    }
    reduce_once(x, carry);
    to_bytes(this->pub_b_, x);
    // Controllers disagree on hashing leading zeros, so avoid them (1 of 256 keys)
  } while (this->pub_b_[0] == 0);
}

bool SrpServer::verify(const std::string &pub_a, const std::string &proof, const uint8_t *salt,
                       const uint8_t *verifier) {
  if (pub_a.empty() || pub_a.size() > SRP_SIZE || proof.size() != PROOF_SIZE)
    return false;
  uint8_t a_bytes[SRP_SIZE] = {};
  memcpy(a_bytes + SRP_SIZE - pub_a.size(), pub_a.data(), pub_a.size());
  Big a;
  from_bytes(a, a_bytes);
  reduce_once(a, 0);
  // A mod N == 0 would make the session key independent of the setup code
  uint32_t any = 0;
  for (uint32_t limb : a)
    any |= limb;
  if (any == 0)
    return false;

  uint8_t u[64];
  crypto_hash_sha512_state st;
  crypto_hash_sha512_init(&st);
  crypto_hash_sha512_update(&st, a_bytes, SRP_SIZE);
  crypto_hash_sha512_update(&st, this->pub_b_, SRP_SIZE);
  crypto_hash_sha512_final(&st, u);

  // S = (A * v^u)^b mod N
  Big s;
  from_bytes(s, verifier);
  to_mont(s, s);
  mont_exp(s, s, u, sizeof(u));
  to_mont(a, a);
  mont_mul(s, s, a);
  mont_exp(s, s, this->secret_b_, sizeof(this->secret_b_));
  from_mont(s, s);
  uint8_t s_bytes[SRP_SIZE];
  to_bytes(s_bytes, s);
  sodium_memzero(s, sizeof(s));

  uint8_t user_hash[64];
  crypto_hash_sha512(user_hash, reinterpret_cast<const uint8_t *>("Pair-Setup"), 10);
  size_t s_zeros = 0, a_zeros = 0;
  while (s_zeros < SRP_SIZE && s_bytes[s_zeros] == 0)
    s_zeros++;
  while (a_bytes[a_zeros] == 0)
    a_zeros++;
  // Apple hashes S and A without leading zeros, some other controllers with them: accept both.
  for (const bool strip : {true, false}) {
    const size_t skip_s = strip ? s_zeros : 0, skip_a = strip ? a_zeros : 0;
    crypto_hash_sha512(this->session_key_, s_bytes + skip_s, SRP_SIZE - skip_s);
    uint8_t expected[PROOF_SIZE];
    crypto_hash_sha512_init(&st);
    crypto_hash_sha512_update(&st, SRP_HNG, sizeof(SRP_HNG));
    crypto_hash_sha512_update(&st, user_hash, sizeof(user_hash));
    crypto_hash_sha512_update(&st, salt, SRP_SALT_SIZE);
    crypto_hash_sha512_update(&st, a_bytes + skip_a, SRP_SIZE - skip_a);
    crypto_hash_sha512_update(&st, this->pub_b_, SRP_SIZE);
    crypto_hash_sha512_update(&st, this->session_key_, sizeof(this->session_key_));
    crypto_hash_sha512_final(&st, expected);
    if (sodium_memcmp(expected, proof.data(), PROOF_SIZE) != 0)
      continue;
    crypto_hash_sha512_init(&st);
    crypto_hash_sha512_update(&st, a_bytes, SRP_SIZE);
    crypto_hash_sha512_update(&st, expected, PROOF_SIZE);
    crypto_hash_sha512_update(&st, this->session_key_, sizeof(this->session_key_));
    crypto_hash_sha512_final(&st, this->proof_);
    sodium_memzero(s_bytes, sizeof(s_bytes));
    return true;
  }
  sodium_memzero(s_bytes, sizeof(s_bytes));
  sodium_memzero(this->session_key_, sizeof(this->session_key_));
  return false;
}

SrpServer::~SrpServer() {
  sodium_memzero(this->secret_b_, sizeof(this->secret_b_));
  sodium_memzero(this->session_key_, sizeof(this->session_key_));
}

}  // namespace esphome::homekit_lock
