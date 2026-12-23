#include "ota_policy.hpp"
#include <array>
#include <cassert>
#include <cstdio>

int main() {
    static_assert(ota_policy::kSlotSize == 0x1e0000);
    assert(ota_policy::version("0.4.0") && ota_policy::version("0.10.0") && ota_policy::version("1.0.0"));
    assert(!ota_policy::version("0.3.9") && !ota_policy::version("1.x.0") &&
           !ota_policy::version("1.0.0-extra"));
    std::array<uint8_t, ota_policy::kIdentitySize> identity{};
    identity[0] = 1;
    identity[52] = 0x80;
    identity[54] = 64;
    assert(ota_policy::identity(identity.data(), identity.size()));
    assert(!ota_policy::identity(identity.data(), identity.size() - 1));
    identity[53] = 4;
    assert(!ota_policy::identity(identity.data(), identity.size()));
    std::array<uint8_t, 288> p{};
    p[0] = 0xe9;
    p[1] = 6;
    p[23] = 1;
    p[32] = 0x32;
    p[33] = 0x54;
    p[34] = 0xcd;
    p[35] = 0xab;
    std::memcpy(p.data() + 48, "0.4.0", 6);
    std::memcpy(p.data() + 80, "batdog", 7);
    assert(ota_policy::image(p.data(), p.size(), 4096));
    assert(ota_policy::image(p.data(), p.size(), 0x1e0000));
    assert(!ota_policy::image(p.data(), p.size(), 319));
    assert(ota_policy::image(p.data(), p.size(), 320));
    auto field = p.data() + 48;
    std::memset(field + 4, '0', 28);
    assert(!ota_policy::image(p.data(), p.size(), 4096)); // No terminator in the descriptor field.
    field[31] = 0;
    assert(ota_policy::image(p.data(), p.size(), 4096));
    assert(!ota_policy::version("0.3.999") && !ota_policy::version("1.1000.0"));
    assert(ota_policy::version("999.999.999"));
    std::memset(field + 5, 0, 27);
    assert(!ota_policy::image(p.data(), 287, 4096));
    assert(!ota_policy::image(p.data(), p.size(), ota_policy::kSlotSize + 1));
    p[12] = 5;
    assert(!ota_policy::image(p.data(), p.size(), 4096));
    p[12] = 0;
    p[13] = 1;
    assert(!ota_policy::image(p.data(), p.size(), 4096));
    p[13] = 0;
    p[86] = '-';
    assert(!ota_policy::image(p.data(), p.size(), 4096));
    p[86] = 0;
    p[80] = 'x';
    assert(!ota_policy::image(p.data(), p.size(), 4096));
    p[80] = 'b';
    p[50] = '3';
    assert(!ota_policy::image(p.data(), p.size(), 4096));
    p[50] = '4';
    p[23] = 0;
    assert(!ota_policy::image(p.data(), p.size(), 4096));
    const uint8_t a[]{1, 2, 3}, b[]{1, 2, 4};
    assert(ota_policy::equal(a, a, 3));
    assert(!ota_policy::equal(a, b, 3));
    std::puts(
        "PASS OTA policy: identity bounds, image target/project/version/size, constant-time comparison");
}
