#pragma once

namespace battery_ble {
bool initialize();
// Requests are asynchronous; the serial command task remains responsive.
const char *scan();
const char *read(unsigned index);
void status();
}  // namespace battery_ble
