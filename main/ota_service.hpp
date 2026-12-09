#pragma once
namespace ota_service {
bool initialize();
bool command(const char *line);
void poll(bool startup_healthy);
bool maintenance();
}
