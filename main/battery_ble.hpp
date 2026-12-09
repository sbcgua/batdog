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
void status();
}  // namespace battery_ble
