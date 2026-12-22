#pragma once
#include "battery_types.hpp"

namespace battery_ble {
bool initialize();
// Requests are asynchronous; the serial command task remains responsive.
enum class Admission : uint8_t { Accepted, Busy, Unavailable, CleanupFault, QueueFull };
// The monitor also publishes rejected requests with their original serial prefix.
constexpr const char *admission_text(Admission result) {
    switch (result) {
        case Admission::Accepted:
            return "ble accepted";
        case Admission::Busy:
            return "error ble_busy";
        case Admission::Unavailable:
            return "error ble_unavailable";
        case Admission::CleanupFault:
            return "error ble_cleanup_fault_reboot_required";
        case Admission::QueueFull:
            return "error ble_queue_full";
    }
    return "error ble_unavailable";
}
Admission scan();
Admission read(unsigned index);
Admission scan(battery::Completion callback, void *context);
Admission read_address(const battery::Discovery &device, battery::Completion callback, void *context);
bool is_busy();
// Reserve the existing worker's admission flag for flash maintenance.
bool reserve_maintenance();
void release_maintenance();
bool is_faulted();
// Last unresolved cleanup stage since boot, retained after recovery.
const char *last_cleanup_failure();
// Set only after the host has established its local identity. Cleared on reset.
bool is_synced();
void status();
} // namespace battery_ble
