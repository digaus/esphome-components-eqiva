#include <esp_idf_version.h>
#if ESP_IDF_VERSION_MAJOR >= 6
#include <aes/esp_aes.h>
#else
#include <mbedtls/aes.h>
#endif
#include <string>
#include <string.h>
#include <sstream>
#include <cmath>
#include <esp_log.h>

using std::string;


// -----------------------------------------------------------------------------
// --[string_to_hex]------------------------------------------------------------
// -----------------------------------------------------------------------------
std::string string_to_hex(const std::string &input) {
    static const char *const lut = "0123456789ABCDEF";
    size_t len = input.length();
    std::string output;
    output.reserve(2 * len);
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = input[i];
        output.push_back(lut[c >> 4]);
        output.push_back(lut[c & 15]);
    }
    return output;
}

// -----------------------------------------------------------------------------
// --[hexstring_to_string]------------------------------------------------------
// -----------------------------------------------------------------------------
std::string hexstring_to_string(const std::string& hex_chars) {
    std::string bytes;
    // must be int for correct overload!
    unsigned int c;
    for (int i = 0; i < hex_chars.length(); i+=2) {
        std::istringstream hex_chars_stream(hex_chars.substr(i,2));
        hex_chars_stream >> std::hex >> c;
        bytes.append(1, (char) c);
    }
    return bytes;
}

// -----------------------------------------------------------------------------
// --[encrypt_aes_ecb]----------------------------------------------------------
// -----------------------------------------------------------------------------
std::string encrypt_aes_ecb(std::string &data, std::string &key) { // input should be padded array
    if(key.length() != 16 || (data.length() % 16) != 0) {
        ESP_LOGD("eqiva_key_ble", "# Authentifizierungswert Fehler %d | %d", key.length(), (data.length() % 16));
        return data;
    }
    // Eqiva uses raw AES-128 blocks with protocol-specific padding.
    // ESP-IDF 6 no longer exports the legacy Mbed TLS AES header.
#if ESP_IDF_VERSION_MAJOR >= 6
    esp_aes_context context;
    esp_aes_init(&context);
    int status = esp_aes_setkey(&context, reinterpret_cast<const unsigned char *>(key.data()), 128);
#else
    mbedtls_aes_context context;
    mbedtls_aes_init(&context);
    int status = mbedtls_aes_setkey_enc(&context, reinterpret_cast<const unsigned char *>(key.data()), 128);
#endif
    std::stringstream output_data;
    for (size_t i = 0; status == 0 && i < data.size(); i += 16) {
        const auto *input = reinterpret_cast<const unsigned char *>(data.data() + i);
        unsigned char output[16];
#if ESP_IDF_VERSION_MAJOR >= 6
        status = esp_aes_crypt_ecb(&context, ESP_AES_ENCRYPT, input, output);
#else
        status = mbedtls_aes_crypt_ecb(&context, MBEDTLS_AES_ENCRYPT, input, output);
#endif
        if (status == 0) {
            output_data.write(reinterpret_cast<const char *>(output), sizeof(output));
        }
    }
#if ESP_IDF_VERSION_MAJOR >= 6
    esp_aes_free(&context);
#else
    mbedtls_aes_free(&context);
#endif
    if (status != 0) {
        ESP_LOGE("eqiva_key_ble", "AES encryption failed (%d)", status);
        return {};
    }
    return output_data.str();
}

// ------------------------------------------a-----------------------------------
// --[xor_array]----------------------------------------------------------------
// -----------------------------------------------------------------------------
std::string xor_array(std::string data, std::string xor_array, int offset = 0) {
    if (xor_array.empty() || data.empty()) return data;
    for (int i = 0; i < data.length(); i++)
        data[i] = data[i] ^ xor_array[(offset + i) % xor_array.length()];
    return data;
}

// -----------------------------------------------------------------------------
// --[compute_nonce]------------------------------------------------------------
// -----------------------------------------------------------------------------
std::string compute_nonce(char msg_type_id, std::string session_open_nonce, uint16_t security_counter) {
    std::stringstream ss;
    ss.put(msg_type_id);
    ss << session_open_nonce;
    ss.put(0);
    ss.put(0);
    ss.put((char) (security_counter >> 8));
    ss.put((char) security_counter);
    return ss.str();
}

// -----------------------------------------------------------------------------
// --[generic_ceil]-------------------------------------------------------------
// -----------------------------------------------------------------------------
// Pads secure plaintexts like the eqiva app: shorter than 8 bytes -> 8, else the next 8 + 15k.
// type + ciphertext + counter (2) + auth (4) then fills whole 15-byte fragment payloads.
int generic_ceil(int value, int step, int minimum) {
    if (value <= minimum) {
        return minimum;
    }
    return minimum + ((value - minimum + step - 1) / step) * step;
}

// -----------------------------------------------------------------------------
// --[compute_auth_value]-------------------------------------------------------
// -----------------------------------------------------------------------------
std::string compute_auth_value(std::string data, char msg_type_id, std::string session_open_nonce, uint16_t security_counter, std::string key) {
    ESP_LOGD("eqiva_key_ble", "# Authentifizierungswert berechnen...");
    if(key.length() != 16) {
        ESP_LOGD("eqiva_key_ble", "# Authentifizierungswert Fehler %d", key.length());
    }
    std::string nonce = compute_nonce(msg_type_id, session_open_nonce, security_counter);
    size_t data_length = data.length(); // original data length
    if (data.length() % 16 > 0)
        data.append(16 - (data.length() % 16), 0);
    std::string encrypted_xor_data = "";
    encrypted_xor_data.append(1, 9);
    encrypted_xor_data.append(nonce);
    encrypted_xor_data.append(1, (char) (data_length >> 8));
    encrypted_xor_data.append(1, (char) data_length);
    encrypted_xor_data = encrypt_aes_ecb(encrypted_xor_data, key);
    for (int offset = 0; offset < data.length(); offset += 0x10) {
        std::string xored = xor_array(encrypted_xor_data, data, offset);
        encrypted_xor_data = encrypt_aes_ecb(xored, key);
    }
    std::string extra = "";
    extra.append(1, 1);
    extra.append(nonce);
    extra.append(2, 0);
    std::string ret = xor_array(encrypted_xor_data.substr(0, 4), encrypt_aes_ecb(extra, key));
    ESP_LOGD("eqiva_key_ble", "# fertig...");
    return ret;
}

// -----------------------------------------------------------------------------
// --[crypt_data]---------------------------------------------------------------
// -----------------------------------------------------------------------------
std::string crypt_data(std::string data, char msg_type_id, std::string session_open_nonce, uint16_t security_counter, std::string key) {
    ESP_LOGD("eqiva_key_ble", "# Cryptdata length: %d", data.length());
    if (key.length() != 16 || session_open_nonce.length() != 8) {
        ESP_LOGE("eqiva_key_ble", "# Length error, %d | %d", key.length(), session_open_nonce.length());\
        return data;
    }
    //assert(key.length() == 16);
    //assert(session_open_nonce.length() == 8);
    // is this not basically AES-CTR?
    std::string nonce = compute_nonce(msg_type_id, session_open_nonce, security_counter);
    std::string xor_data;
    int len = data.length();
    if (len % 16 > 0)
        len += 16 - (len % 16);
    len = len / 16;
    for (int i = 0; i < len; i++) {
        std::string to_encrypt = "";
        to_encrypt.append(1, 1);
        to_encrypt.append(nonce);
        to_encrypt.append(1, (char) ((i + 1) >> 8));
        to_encrypt.append(1, (char) (i + 1));
        xor_data.append(encrypt_aes_ecb(to_encrypt, key));
    }
    std::string ret = xor_array(data, xor_data);
    return ret;
}

// -----------------------------------------------------------------------------
// --[string to mac]---------------------------------------------------------------
// -----------------------------------------------------------------------------
uint64_t string_to_mac(std::string const& s) {
    unsigned char a[6];
    int last = -1;
    int rc = sscanf(s.c_str(), "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx%n",
                    a + 0, a + 1, a + 2, a + 3, a + 4, a + 5,
                    &last);
    if(rc != 6 || s.size() != last)
        return 0;
    return
        uint64_t(a[0]) << 40 |
        uint64_t(a[1]) << 32 | ( 
            // 32-bit instructions take fewer bytes on x86, so use them as much as possible.
            uint32_t(a[2]) << 24 | 
            uint32_t(a[3]) << 16 |
            uint32_t(a[4]) << 8 |
            uint32_t(a[5])
        );
}
