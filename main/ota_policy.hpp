#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Wire/storage format shared with tools/ota.py; no SDK or allocation required.
namespace ota_policy {
constexpr size_t kCertMax = 768, kKeyMax = 192;
constexpr size_t kIdentitySize = 56 + kCertMax + kKeyMax;
constexpr size_t kPrefixSize = 288;
constexpr size_t kSlotSize = 0x1e0000;
inline unsigned little16(const uint8_t *p) {
    return p[0] | unsigned(p[1]) << 8;
}
inline bool identity(const uint8_t *p, size_t n) {
    return n == kIdentitySize && p[0] == 1 && !p[1] && !p[2] && !p[3] && little16(p + 52) >= 128 &&
           little16(p + 52) <= kCertMax && little16(p + 54) >= 64 && little16(p + 54) <= kKeyMax;
}
inline bool version(const char *v) {
    unsigned parts[3]{};
    for (unsigned i = 0; i < 3; ++i) {
        if (*v < '0' || *v > '9')
            return false;
        while (*v >= '0' && *v <= '9') {
            parts[i] = parts[i] * 10 + unsigned(*v++ - '0');
            if (parts[i] > 999)
                return false;
        }
        if (i != 2 && *v++ != '.')
            return false;
    }
    return !*v && (parts[0] > 0 || parts[1] >= 4);
}
inline bool image(const uint8_t *p, size_t n, size_t total) {
    // ESP32 image header + first segment header + esp_app_desc_t.
    if (n < kPrefixSize || total < kPrefixSize + 32 || total > kSlotSize || p[0] != 0xe9 || !p[1] ||
        p[1] > 16 || little16(p + 12) != 0 || p[23] != 1 || p[32] != 0x32 || p[33] != 0x54 || p[34] != 0xcd ||
        p[35] != 0xab)
        return false;
    // Only application images from this project. Pre-OTA builds cannot confirm
    // rollback and must not be installed through this endpoint.
    if (std::memcmp(p + 80, "batdog\0", 7) != 0)
        return false;
    const char *v = reinterpret_cast<const char *>(p + 48);
    if (!std::memchr(v, 0, 32))
        return false;
    return version(v);
}
inline bool equal(const uint8_t *a, const uint8_t *b, size_t n) {
    unsigned different = 0;
    for (size_t i = 0; i < n; ++i)
        different |= a[i] ^ b[i];
    return different == 0;
}
} // namespace ota_policy
