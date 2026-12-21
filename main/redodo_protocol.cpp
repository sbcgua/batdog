#include "redodo_protocol.hpp"

#include <cstring>

namespace redodo {
namespace {
bool signature(const uint8_t *data) {
    return data[0] == 0 && data[1] == 0 && data[3] == 1 && data[4] == 0x93 && data[5] == 0x55 &&
           data[6] == 0xaa;
}

bool checksum(const uint8_t *data, size_t size) {
    uint8_t sum = 0;
    for (size_t i = 0; i + 1 < size; ++i)
        sum = static_cast<uint8_t>(sum + data[i]);
    return sum == data[size - 1];
}

uint16_t u16(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t u32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
} // namespace

void Assembler::reset() {
    size_ = 0;
    discarded_ = 0;
}

bool Assembler::push(uint8_t byte, Frame &out) {
    if (size_ == buffer_.size()) {
        std::memmove(buffer_.data(), buffer_.data() + 1, --size_);
        ++discarded_;
    }
    buffer_[size_++] = byte;
    // Search complete candidates rather than trusting the first apparent length:
    // a truncated/noisy prefix must not conceal a later complete valid frame.
    for (size_t offset = 0; offset + 7 <= size_; ++offset) {
        const auto *candidate = buffer_.data() + offset;
        if (!signature(candidate))
            continue;
        const size_t length = static_cast<size_t>(candidate[2]) + 4;
        if (length < kMinStatusFrame || offset + length > size_)
            continue;
        if (!checksum(candidate, length))
            continue;
        std::memcpy(out.bytes.data(), candidate, length);
        out.size = length;
        discarded_ += offset;
        const size_t consumed = offset + length;
        std::memmove(buffer_.data(), buffer_.data() + consumed, size_ - consumed);
        size_ -= consumed;
        return true;
    }
    return false;
}

bool valid_status_frame(const Frame &frame) {
    return frame.size >= kMinStatusFrame && frame.size <= kMaxFrame &&
           static_cast<size_t>(frame.bytes[2]) + 4 == frame.size && signature(frame.bytes.data()) &&
           checksum(frame.bytes.data(), frame.size);
}

bool decode_rg24(const Frame &frame, Sample &out, const char *&error) {
    if (!valid_status_frame(frame)) {
        error = "invalid_frame";
        return false;
    }
    Sample sample{};
    const auto *p = frame.bytes.data();
    sample.voltage_v = u16(p + 12) / 1000.0;
    const uint32_t current = u32(p + 48);
    const int64_t signed_current =
        (current & 0x80000000U) ? static_cast<int64_t>(current) - 0x100000000LL : current;
    sample.current_a = signed_current / 1000.0;
    sample.soc_pct = u16(p + 90);
    if (sample.voltage_v < 8.0 || sample.voltage_v > 16.8 || sample.soc_pct > 100 ||
        sample.current_a < -1000 || sample.current_a > 1000) {
        error = "implausible_pack_values";
        return false;
    }
    for (size_t i = 0; i < 16; ++i) {
        const uint16_t cell = u16(p + 16 + i * 2);
        if (i < 4) {
            if (cell < 1500 || cell > 4500) {
                error = "implausible_cell_values";
                return false;
            }
            sample.cells_v[i] = cell / 1000.0;
        } else if (cell != 0) {
            error = "not_a_4s_profile";
            return false;
        }
    }
    double sum_v = 0;
    for (const double value : sample.cells_v)
        sum_v += value;
    if (sum_v - sample.voltage_v > 1.0 || sample.voltage_v - sum_v > 1.0) {
        error = "pack_cell_voltage_mismatch";
        return false;
    }
    for (size_t i = 0; i < sample.temperatures_raw_c.size(); ++i) {
        const auto raw = u16(p + 52 + i * 2);
        sample.temperatures_raw_c[i] =
            static_cast<int16_t>(raw > 32767 ? static_cast<int32_t>(raw) - 65536 : raw);
    }
    sample.remaining_ah = u16(p + 62) / 100.0;
    sample.reported_capacity_ah = u32(p + 64) / 100.0;
    sample.heater_raw = u32(p + 68);
    for (size_t i = 0; i < 8; ++i)
        sample.protection_raw |= uint64_t(p[76 + i]) << (8 * i);
    sample.balancing_raw = u32(p + 84);
    sample.soh_raw = u32(p + 92);
    sample.cycles = u32(p + 96);
    out = sample;
    error = nullptr;
    return true;
}
} // namespace redodo
