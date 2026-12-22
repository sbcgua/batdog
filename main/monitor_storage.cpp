#include "monitor_storage.hpp"
#include <cstddef>
#include <type_traits>
#ifdef BATDOG_MONITOR_HOST_TEST
#include "monitor_test_sdk.hpp"
#else
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#endif

namespace monitor_storage {
// The v1 NVS blob is the native little-endian Config, including two trailing padding bytes.
// Guard both the host fixtures and the firmware build against accidental layout changes.
using battery::Address;
using monitor::Config;
using monitor::Entry;
static_assert(std::is_standard_layout_v<Config> && std::is_trivially_copyable_v<Config>);
static_assert(sizeof(Address) == 7 && offsetof(Address, bytes) == 0 && offsetof(Address, type) == 6);
static_assert(sizeof(Entry) == 113 && offsetof(Entry, address) == 0 &&
              offsetof(Entry, advertised_name) == 7 && offsetof(Entry, alias) == 47 &&
              offsetof(Entry, app_suffix) == 96);
static_assert(sizeof(Config) == 1140 && offsetof(Config, version) == 0 && offsetof(Config, count) == 4 &&
              offsetof(Config, entries) == 8);

namespace {
constexpr char kRegistry[] = "batdog_registry";
constexpr char kCapacity[] = "batdog_capacity";
constexpr char kIntervalKey[] = "interval_min";

void capacity_key(const Address &address, char (&key)[16]) {
    key[0] = 'c';
    monitor::identity(address, key + 1, sizeof(key) - 1); // 14-character ID plus NUL
}

bool save_u32(const char *name, const char *key, uint32_t value) {
    nvs_handle_t handle;
    if (nvs_open(name, NVS_READWRITE, &handle) != ESP_OK)
        return false;
    auto error = nvs_set_u32(handle, key, value);
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    return error == ESP_OK;
}
} // namespace

Registry load_registry(Config &config, uint32_t &minutes, bool &interval_error) {
    if (nvs_flash_init() != ESP_OK)
        return Registry::Unavailable;
    nvs_handle_t handle;
    const auto open = nvs_open(kRegistry, NVS_READONLY, &handle);
    if (open == ESP_ERR_NVS_NOT_FOUND)
        return Registry::MissingNamespace;
    if (open != ESP_OK)
        return Registry::Unavailable;

    size_t size = sizeof(config);
    const auto read = nvs_get_blob(handle, "config", &config, &size);
    uint32_t saved = 0;
    const auto settings = nvs_get_u32(handle, kIntervalKey, &saved);
    nvs_close(handle);
    if (read != ESP_ERR_NVS_NOT_FOUND &&
        (read != ESP_OK || size != sizeof(config) || !monitor::valid_config(config)))
        return Registry::Invalid;
    if (settings == ESP_OK)
        minutes = saved;
    interval_error = settings != ESP_OK && settings != ESP_ERR_NVS_NOT_FOUND;
    return read == ESP_OK ? Registry::Loaded : Registry::MissingConfig;
}

bool save_registry(const Config &value, void *) {
    if (!monitor::valid_config(value))
        return false;
    nvs_handle_t handle;
    if (nvs_open(kRegistry, NVS_READWRITE, &handle) != ESP_OK)
        return false;
    auto error = nvs_set_blob(handle, "config", &value, sizeof(value));
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK)
        ESP_LOGE("monitor", "Registry save failed: %s", esp_err_to_name(error));
    return error == ESP_OK;
}

bool save_interval(uint32_t minutes) {
    return save_u32(kRegistry, kIntervalKey, minutes);
}

bool load_capacity(const Address &address, double &ah) {
    nvs_handle_t handle;
    const auto open = nvs_open(kCapacity, NVS_READONLY, &handle);
    if (open == ESP_ERR_NVS_NOT_FOUND)
        return true;
    if (open != ESP_OK)
        return false;
    char key[16];
    capacity_key(address, key);
    uint32_t mah = 0;
    const auto read = nvs_get_u32(handle, key, &mah);
    nvs_close(handle);
    if (read == ESP_ERR_NVS_NOT_FOUND)
        return true;
    if (read != ESP_OK || mah < 1000 || mah > 1000000)
        return false;
    ah = mah / 1000.0;
    return true;
}

bool save_capacity(const Address &address, uint32_t mah) {
    char key[16];
    capacity_key(address, key);
    return save_u32(kCapacity, key, mah);
}
} // namespace monitor_storage
