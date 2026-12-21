#pragma once
namespace ota_service {
bool initialize();
bool command(const char *line);
void poll(bool services_initialized);
bool maintenance();
// Reserve the same maintenance window as an upload. Returns an error or
// schedules a restart in poll() so the dashboard can receive its response.
const char *request_restart();
} // namespace ota_service
