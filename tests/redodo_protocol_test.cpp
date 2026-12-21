#include "redodo_protocol.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
void put16(redodo::Frame &frame, size_t offset, uint16_t value) {
    frame.bytes[offset] = value & 255;
    frame.bytes[offset + 1] = value >> 8;
}
void put32(redodo::Frame &frame, size_t offset, uint32_t value) {
    for (int i = 0; i < 4; ++i)
        frame.bytes[offset + i] = (value >> (i * 8)) & 255;
}
void seal(redodo::Frame &frame) {
    uint8_t sum = 0;
    for (size_t i = 0; i + 1 < frame.size; ++i)
        sum = uint8_t(sum + frame.bytes[i]);
    frame.bytes[frame.size - 1] = sum;
}
redodo::Frame fixture() {
    // Synthetic packet; not claimed to be a capture from the user's batteries.
    redodo::Frame frame{};
    frame.size = 104;
    frame.bytes[2] = 100;
    frame.bytes[3] = 1;
    frame.bytes[4] = 0x93;
    frame.bytes[5] = 0x55;
    frame.bytes[6] = 0xaa;
    put16(frame, 12, 13200);
    for (size_t i = 0; i < 4; ++i)
        put16(frame, 16 + 2 * i, 3300);
    put32(frame, 48, uint32_t(-1250));
    put16(frame, 52, uint16_t(-5));
    put16(frame, 54, 22);
    put16(frame, 62, 7500);
    put32(frame, 64, 10000);
    put16(frame, 90, 75);
    put32(frame, 92, 100);
    put32(frame, 96, 42);
    seal(frame);
    return frame;
}
bool near(double a, double b) {
    return std::fabs(a - b) < 0.000001;
}
} // namespace

int main() {
    const auto frame = fixture();
    redodo::Sample sample{};
    const char *error = nullptr;
    assert(redodo::decode_rg24(frame, sample, error));
    assert(near(sample.voltage_v, 13.2) && near(sample.current_a, -1.25));
    assert(sample.soc_pct == 75 && sample.cycles == 42 && near(sample.remaining_ah, 75));
    assert(sample.temperatures_raw_c[0] == -5 && sample.temperatures_raw_c[1] == 22);

    // Every notification split must produce exactly one identical complete frame.
    for (size_t split = 0; split <= frame.size; ++split) {
        redodo::Assembler assembler;
        redodo::Frame assembled;
        unsigned completed = 0;
        for (size_t i = 0; i < split; ++i)
            completed += assembler.push(frame.bytes[i], assembled);
        if (split < frame.size)
            assert(completed == 0);
        for (size_t i = split; i < frame.size; ++i)
            completed += assembler.push(frame.bytes[i], assembled);
        assert(completed == 1 && assembled.bytes == frame.bytes && assembled.size == frame.size);
    }

    // Reject corruption; find the following valid packet without reconnecting.
    auto bad = frame;
    bad.bytes[12] ^= 1;
    assert(!redodo::valid_status_frame(bad));
    redodo::Assembler assembler;
    redodo::Frame assembled;
    for (size_t i = 0; i < bad.size; ++i)
        assert(!assembler.push(bad.bytes[i], assembled));
    unsigned completed = 0;
    for (size_t i = 0; i < frame.size; ++i)
        completed += assembler.push(frame.bytes[i], assembled);
    assert(completed == 1 && assembler.discarded() == bad.size);

    // A plausible header with a bogus long length cannot conceal a complete frame.
    assembler.reset();
    const uint8_t noise[] = {0xab, 0, 0, 250, 1, 0x93, 0x55, 0xaa};
    for (uint8_t byte : noise)
        assert(!assembler.push(byte, assembled));
    completed = 0;
    for (size_t i = 0; i < frame.size; ++i)
        completed += assembler.push(frame.bytes[i], assembled);
    assert(completed == 1);

    assembler.reset();
    for (size_t i = 0; i < frame.size - 1; ++i)
        assert(!assembler.push(frame.bytes[i], assembled));
    assert(assembler.buffered() == frame.size - 1);
    assembler.reset();
    assert(assembler.buffered() == 0);
    for (size_t i = 0; i < 5000; ++i)
        assert(!assembler.push(0xff, assembled));
    assert(assembler.buffered() <= redodo::kMaxFrame);

    auto implausible = frame;
    put16(implausible, 90, 101);
    seal(implausible);
    assert(!redodo::decode_rg24(implausible, sample, error));
    assert(sample.soc_pct == 75); // Failure must not replace a previous valid sample.
    implausible = frame;
    put16(implausible, 24, 3300); // Fifth cell means it is not the selected 4S profile.
    seal(implausible);
    assert(!redodo::decode_rg24(implausible, sample, error));
    auto truncated = frame;
    truncated.size = 96;
    assert(!redodo::decode_rg24(truncated, sample, error));

    std::puts(
        "PASS redodo protocol: signed fields, every split, bad checksum, resync, bounds, profile validation");
    return 0;
}
