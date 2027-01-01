#pragma once

#include <cstdint>
#include <cstring>

// AES-128 encryption of one block (FIPS 197), instead of the AES of ESP-IDF. Short, not fast.

#define ESP_AES_ENCRYPT 1

struct esp_aes_context {
  uint8_t round_keys[11][16];
};

inline uint8_t aes_times2(uint8_t x) { return x << 1 ^ (x & 0x80 ? 0x1B : 0); }

inline uint8_t aes_multiply(uint8_t a, uint8_t b) {
  uint8_t product = 0;
  for (; b != 0; b >>= 1, a = aes_times2(a)) {
    if (b & 1)
      product ^= a;
  }
  return product;
}

inline const uint8_t *aes_sbox() {
  static uint8_t sbox[256];
  if (sbox[0] == 0) {
    for (int x = 0; x < 256; x++) {
      uint8_t inverse = 1;
      for (int i = 0; i < 254; i++)
        inverse = aes_multiply(inverse, x);
      uint8_t value = 0x63;
      for (int i = 0; i < 5; i++)
        value ^= inverse << i | inverse >> (8 - i);
      sbox[x] = value;
    }
  }
  return sbox;
}

inline void esp_aes_init(esp_aes_context *context) { memset(context, 0, sizeof(*context)); }
inline void esp_aes_free(esp_aes_context *) {}

inline int esp_aes_setkey(esp_aes_context *context, const unsigned char *key, unsigned int bits) {
  if (bits != 128)
    return -1;
  const uint8_t *sbox = aes_sbox();
  uint8_t *w = context->round_keys[0];
  memcpy(w, key, 16);
  uint8_t rcon = 1;
  for (int i = 16; i < 176; i += 4) {
    uint8_t t[4];
    memcpy(t, w + i - 4, 4);
    if (i % 16 == 0) {
      const uint8_t first = t[0];
      t[0] = sbox[t[1]] ^ rcon;
      t[1] = sbox[t[2]];
      t[2] = sbox[t[3]];
      t[3] = sbox[first];
      rcon = aes_times2(rcon);
    }
    for (int k = 0; k < 4; k++)
      w[i + k] = w[i + k - 16] ^ t[k];
  }
  return 0;
}

inline int esp_aes_crypt_ecb(esp_aes_context *context, int mode, const unsigned char *input, unsigned char *output) {
  if (mode != ESP_AES_ENCRYPT)
    return -1;
  const uint8_t *sbox = aes_sbox();
  uint8_t s[16];
  for (int i = 0; i < 16; i++)
    s[i] = input[i] ^ context->round_keys[0][i];
  for (int round = 1; round <= 10; round++) {
    uint8_t t[16];
    for (int i = 0; i < 16; i++)
      t[i] = sbox[s[(i + 4 * (i % 4)) % 16]];  // SubBytes and ShiftRows
    for (int i = 0; i < 16; i++) {
      const uint8_t *column = t + i / 4 * 4;
      const uint8_t mixed = aes_times2(column[i % 4]) ^ aes_times2(column[(i + 1) % 4]) ^ column[(i + 1) % 4] ^
                            column[(i + 2) % 4] ^ column[(i + 3) % 4];
      s[i] = (round < 10 ? mixed : t[i]) ^ context->round_keys[round][i];
    }
  }
  memcpy(output, s, 16);
  return 0;
}
