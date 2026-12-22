#pragma once
#include "monitor_core.hpp"

namespace monitor_storage {
// The interval can exist without a registry blob. Missing settings leave caller defaults intact.
enum class Registry { MissingNamespace, MissingConfig, Loaded, Unavailable, Invalid };
Registry load_registry(monitor::Config &config, uint32_t &minutes, bool &interval_error);
bool save_registry(const monitor::Config &config, void *context);
bool save_interval(uint32_t minutes);

// Capacity overrides belong to the BLE identity, independent of registry position.
bool load_capacity(const battery::Address &address, double &ah);
bool save_capacity(const battery::Address &address, uint32_t mah);
} // namespace monitor_storage
