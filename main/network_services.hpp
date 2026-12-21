#pragma once
#include <cstdint>
namespace network_services {
bool initialize();
void poll();
bool command(const char *line);
// Zero until SNTP has synchronized during this boot. Thread-safe, no network I/O.
int64_t unix_ms_at(uint64_t monotonic_ms);
} // namespace network_services
