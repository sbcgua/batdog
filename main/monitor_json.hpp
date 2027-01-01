#pragma once
#include "monitor_core.hpp"

class JsonResponse;

namespace monitor_json {
// Read system counters directly, without the store or its mutex.
void diagnostics(JsonResponse &json);

// The caller holds the monitor lock throughout construction. Dashboard reads
// expire analytics for the batteries they visit. Serial views leave them alone.
void snapshot(JsonResponse &json, monitor::Store &store, bool serial, const char *storage_error,
              bool interval_error);
void detail(JsonResponse &json, monitor::Store &store, size_t index);
void capacities(JsonResponse &json, const monitor::Store &store);
} // namespace monitor_json
