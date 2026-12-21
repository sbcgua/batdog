#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Independent of ESP-IDF: protocol tests run with the container's host C++ compiler.
namespace redodo {
constexpr std::array<uint8_t, 8> kStatusRequest{0, 0, 4, 1, 0x13, 0x55, 0xaa, 0x17};
constexpr size_t kMaxFrame = 259;       // One-byte payload length plus 3 header bytes and checksum.
constexpr size_t kMinStatusFrame = 101; // Last known field ends at byte 99, before checksum.

struct Frame {
    std::array<uint8_t, kMaxFrame> bytes{};
    size_t size = 0;
};

class Assembler {
  public:
    bool push(uint8_t byte, Frame &out);
    void reset();
    size_t buffered() const { return size_; }
    size_t discarded() const { return discarded_; }

  private:
    std::array<uint8_t, kMaxFrame> buffer_{};
    size_t size_ = 0;
    size_t discarded_ = 0;
};

struct Sample {
    double voltage_v = 0;
    double current_a = 0;
    uint16_t soc_pct = 0;
    uint32_t soh_raw = 0;
    double remaining_ah = 0;
    double reported_capacity_ah = 0;
    uint32_t cycles = 0;
    std::array<double, 4> cells_v{};
    std::array<int16_t, 5> temperatures_raw_c{};
    uint64_t protection_raw = 0;
    uint32_t balancing_raw = 0;
    uint32_t heater_raw = 0;
};

bool valid_status_frame(const Frame &frame);
// This initial profile is intentionally restricted to the user's 4S 12.8 V packs.
// Field meanings/sign conventions remain provisional until compared with the app.
bool decode_rg24(const Frame &frame, Sample &out, const char *&error);
} // namespace redodo
