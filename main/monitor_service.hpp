#pragma once
#include "cJSON.h"
namespace monitor_service {
bool initialize();
void poll();
// JSON snapshots are owned by the caller. No BLE I/O occurs in these handlers.
cJSON *snapshot();
cJSON *detail(const char *id);
const char *action(const char *path, const cJSON *body, cJSON *&response);
}  // namespace monitor_service
