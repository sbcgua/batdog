#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "redodo_protocol.hpp"

namespace battery {
constexpr size_t kMaxDiscovered = 32;
struct Address {
    std::array<uint8_t, 6> bytes{}; // Display order, not NimBLE's reversed order.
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
// Only a connection failure is eligible for a monitor retry. Keep the code
// and its diagnostic together so a later cleanup failure replaces both.
class Error {
  public:
    enum class Code : uint8_t { None, ConnectFailed, Other };
    constexpr Error() = default;
    static constexpr Error connect_failed() { return {Code::ConnectFailed, "connect_failed"}; }
    static constexpr Error diagnostic(const char *text) { return {text ? Code::Other : Code::None, text}; }
    constexpr Code code() const { return code_; }
    constexpr const char *text() const { return text_; }
    constexpr explicit operator bool() const { return code_ != Code::None; }

  private:
    constexpr Error(Code code, const char *text) : code_(code), text_(text) {}
    Code code_ = Code::None;
    const char *text_ = nullptr;
};
struct Result {
    bool scan = false;
    Error error;
    std::array<Discovery, kMaxDiscovered> devices{};
    size_t device_count = 0;
    bool has_sample = false;
    redodo::Sample sample;
    uint32_t duration_ms = 0;
};
// Result references are valid only during the callback; consumers copy snapshots.
using Completion = void (*)(const Result &, void *);
} // namespace battery
