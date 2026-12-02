#include "webserve/password.h"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <stdexcept>
namespace webserve {
namespace {
std::string hex(const unsigned char* data, size_t size) {
    const char* digits = "0123456789abcdef"; std::string result;
    for (size_t i = 0; i < size; ++i) { result += digits[data[i] >> 4]; result += digits[data[i] & 15]; }
    return result;
}
bool unhex(const std::string& text, unsigned char* data, size_t size) {
    if (text.size() != size * 2) return false;
    const std::string digits = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        auto hi = digits.find(text[2*i]), lo = digits.find(text[2*i+1]);
        if (hi == std::string::npos || lo == std::string::npos) return false;
        data[i] = static_cast<unsigned char>(hi * 16 + lo);
    }
    return true;
}
std::string derive(const std::string& password, const unsigned char* salt) {
    unsigned char digest[32];
    if (PKCS5_PBKDF2_HMAC(password.data(), password.size(), salt, 16, 120000, EVP_sha256(), 32, digest) != 1)
        throw std::runtime_error("password derivation failed");
    return hex(digest, sizeof digest);
}
}
std::string hash_password(const std::string& password) {
    unsigned char salt[16];
    if (RAND_bytes(salt, sizeof salt) != 1) throw std::runtime_error("random salt failed");
    return "pbkdf2-sha256$120000$" + hex(salt, sizeof salt) + "$" + derive(password, salt);
}
bool verify_password(const std::string& password, const std::string& encoded) {
    const std::string prefix = "pbkdf2-sha256$120000$";
    if (encoded.size() != prefix.size() + 32 + 1 + 64 || encoded.compare(0, prefix.size(), prefix) != 0 ||
        encoded[prefix.size() + 32] != '$') return false;
    unsigned char salt[16];
    if (!unhex(encoded.substr(prefix.size(), 32), salt, sizeof salt)) return false;
    std::string actual = derive(password, salt), expected = encoded.substr(prefix.size() + 33);
    return CRYPTO_memcmp(actual.data(), expected.data(), actual.size()) == 0;
}
}
