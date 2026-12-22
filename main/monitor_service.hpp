#pragma once
#include "json_response.hpp"
#include "monitor_error.hpp"
namespace monitor_service {
bool initialize();
void poll();
bool command(const char *line);
// Build cached responses under the lock. The caller sends them after release.
void snapshot(JsonResponse &json, bool serial = false);
bool detail(const char *id, JsonResponse &json);
monitor::Error action(const char *path, const cJSON *body, JsonResponse &response);
} // namespace monitor_service
