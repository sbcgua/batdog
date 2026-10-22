#pragma once

namespace wifi_network {
bool initialize();
// Called only by the UART console task; consumes wifi-prefixed commands.
bool command(const char *line);
void poll_serial();
void clear_buffer(void *buffer, unsigned size);
}  // namespace wifi_network
