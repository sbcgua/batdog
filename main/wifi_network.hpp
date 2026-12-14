#pragma once

namespace wifi_network {
bool initialize();
// True after the SDK accepts the station configuration and starts the driver.
// Association and DHCP are independent of local startup readiness.
bool station_started();
// Called only by the UART console task; consumes wifi-prefixed commands.
bool command(const char *line);
void poll_serial();
void clear_buffer(void *buffer, unsigned size);
}  // namespace wifi_network
