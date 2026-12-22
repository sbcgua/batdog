#pragma once
#include "monitor_core.hpp"

class JsonResponse;

namespace monitor_service {
bool initialize();
void poll();
bool command(const char *line);

// Availability is fixed at startup. Operations lock the store and copy any job IDs to the caller.
bool registry_available();
monitor::Error set_interval(unsigned minutes);
monitor::Error scan(uint32_t &job_id);
monitor::Error register_battery(uint32_t generation, const monitor::Entry &entry, uint32_t &job_id);
monitor::Error refresh(const char *id, uint32_t &job_id);
monitor::Error rename(const char *id, const char *name, const char *suffix);
monitor::Error remove(const char *id);
struct RefreshJobs {
    std::array<uint32_t, monitor::kMaxBatteries> ids{};
    size_t count = 0;
};
monitor::Error refresh_all(bool only_stale, RefreshJobs &jobs);

// Build cached responses under the lock. The caller sends them after release.
void snapshot(JsonResponse &json, bool serial = false);
bool detail(const char *id, JsonResponse &json);
} // namespace monitor_service
