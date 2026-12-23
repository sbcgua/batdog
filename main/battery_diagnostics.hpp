#pragma once
#include "battery_discovery.hpp"
#include <cstring>

namespace battery_ble::diagnostics {
// The worker lends this buffer to the notification callback only during a
// serial read. Overflow drops diagnostics, never bytes from the assembler.
struct NotificationTrace {
    std::array<uint8_t, 2 * redodo::kMaxFrame> bytes;
    std::array<uint16_t, 32> lengths;
    size_t used = 0, count = 0;
    unsigned received = 0;

    void append(const uint8_t *data, size_t length) {
        ++received;
        if (received != count + 1 || count == lengths.size() || length > bytes.size() - used)
            return;
        std::memcpy(bytes.data() + used, data, length);
        lengths[count++] = length;
        used += length;
    }
};

void print_device(size_t index, const discovery::Device &device);
void print_read(const ble_addr_t &address, const NotificationTrace &trace, const redodo::Frame &frame,
                size_t discarded, const redodo::Sample *sample);
void print_result(const battery::Result &completion, unsigned index, size_t device_count);
} // namespace battery_ble::diagnostics
