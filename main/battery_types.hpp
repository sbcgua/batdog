#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "redodo_protocol.hpp"

namespace battery {
constexpr size_t kMaxDiscovered = 32;
struct Address {
    std::array<uint8_t, 6> bytes{};  // Display order, not NimBLE's reversed order.
    uint8_t type = 0;
    bool operator==(const Address &other) const { return type == other.type && bytes == other.bytes; }
};
struct Discovery {
    Address address;
    char name[40]{};
    int rssi = 0;
    bool candidate = false;
    bool connectable = false;
    uint16_t manufacturer = 0;
};
struct Result {
    bool scan = false;
    const char *error = nullptr;
    std::array<Discovery, kMaxDiscovered> devices{};
    size_t device_count = 0;
    bool has_sample = false;
    redodo::Sample sample;
    uint32_t duration_ms = 0;
};
// Result references are valid only during the callback; consumers copy snapshots.
using Completion = void (*)(const Result &, void *);
}  // namespace battery
