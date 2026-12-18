#pragma once
#include "battery_types.hpp"

namespace battery_ble {
bool initialize();
// Requests are asynchronous; the serial command task remains responsive.
const char *scan();
const char *read(unsigned index);
const char *scan(battery::Completion callback, void *context);
const char *read_address(const battery::Discovery &device, battery::Completion callback, void *context);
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
}  // namespace battery_ble
