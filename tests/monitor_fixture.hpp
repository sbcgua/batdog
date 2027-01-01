#pragma once
#include "../main/monitor_service.cpp"
#include "resource_metrics.hpp"
#include <cassert>
#include <map>
#include <string>
#include <vector>
namespace {
std::map<std::string, std::vector<uint8_t>> disk;
bool writable = true, busy = false, locked = false;
const char *cleanup_error = nullptr;
unsigned writes = 0, commits = 0;
struct {
    esp_err_t init = ESP_OK, registry = ESP_OK, capacity = ESP_OK, commit = ESP_OK;
    nvs_handle_t handle = 0;
    int mode = NVS_READONLY;
} nvs;
constexpr nvs_handle_t registry_handle = 1, capacity_handle = 2;
int64_t now = 1000;
battery::Completion callback = nullptr;
void *callback_context = nullptr;
} // namespace
SemaphoreHandle_t xSemaphoreCreateMutex() {
    return reinterpret_cast<void *>(1);
}
int xSemaphoreTake(SemaphoreHandle_t, int) {
    assert(!locked);
    locked = true;
    return 1;
}
int xSemaphoreGive(SemaphoreHandle_t) {
    assert(locked);
    locked = false;
    return 1;
}
int64_t esp_timer_get_time() {
    return now * 1000;
}
uint32_t esp_get_free_heap_size() {
    assert(locked); // Sampled during state and serial status construction.
    return 90000;
}
void heap_caps_get_info(multi_heap_info_t *info, int caps) {
    assert(!locked && caps == MALLOC_CAP_8BIT);
    *info = {60000, 2004, 32768};
}
const char *resource_metrics::reset_name() {
    return "software";
}
const esp_app_desc_t *esp_app_get_description() {
    static esp_app_desc_t value{"0.5.0"};
    return &value;
}
const char *esp_err_to_name(int) {
    return "mock_error";
}
esp_err_t nvs_flash_init() {
    return nvs.init;
}
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *h) {
    assert(!nvs.handle);
    bool registry = !std::strcmp(name, "batdog_registry");
    assert(registry || !std::strcmp(name, "batdog_capacity"));
    const auto error = registry ? nvs.registry : nvs.capacity;
    if (error != ESP_OK)
        return error;
    nvs.mode = mode;
    *h = nvs.handle = registry ? registry_handle : capacity_handle;
    return ESP_OK;
}
namespace {
void check_key(nvs_handle_t h, const char *key, int mode) {
    assert(h == nvs.handle && nvs.mode == mode);
    if (h == registry_handle)
        assert(!std::strcmp(key, "config") || !std::strcmp(key, "interval_min"));
    else
        assert(h == capacity_handle && key[0] == 'c' && std::strlen(key) == 15);
}
esp_err_t read_bytes(nvs_handle_t h, const char *key, void *value, size_t *size) {
    check_key(h, key, NVS_READONLY);
    auto it = disk.find(key);
    if (it == disk.end())
        return ESP_ERR_NVS_NOT_FOUND;
    if (*size < it->second.size())
        return ESP_FAIL;
    *size = it->second.size();
    std::memcpy(value, it->second.data(), *size);
    return ESP_OK;
}
esp_err_t write_bytes(nvs_handle_t h, const char *key, const void *value, size_t n) {
    check_key(h, key, NVS_READWRITE);
    if (!writable)
        return ESP_FAIL;
    const auto *bytes = static_cast<const uint8_t *>(value);
    disk[key] = {bytes, bytes + n};
    ++writes;
    return ESP_OK;
}
} // namespace
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *value, size_t *size) {
    assert(!std::strcmp(key, "config"));
    return read_bytes(h, key, value, size);
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t n) {
    assert(!std::strcmp(key, "config"));
    return write_bytes(h, key, value, n);
}
esp_err_t nvs_get_u32(nvs_handle_t h, const char *key, uint32_t *value) {
    assert(std::strcmp(key, "config"));
    size_t n = sizeof(*value);
    const auto error = read_bytes(h, key, value, &n);
    return error == ESP_OK && n != sizeof(*value) ? ESP_FAIL : error;
}
esp_err_t nvs_set_u32(nvs_handle_t h, const char *key, uint32_t value) {
    assert(std::strcmp(key, "config"));
    return write_bytes(h, key, &value, sizeof(value));
}
esp_err_t nvs_commit(nvs_handle_t h) {
    assert(h == nvs.handle && nvs.mode == NVS_READWRITE);
    ++commits;
    return nvs.commit;
}
void nvs_close(nvs_handle_t h) {
    assert(h == nvs.handle);
    nvs.handle = 0;
}
namespace battery_ble {
bool is_synced() {
    return true;
}
bool is_busy() {
    return busy;
}
bool is_faulted() {
    return false;
}
const char *last_cleanup_failure() {
    return cleanup_error;
}
Admission admission = Admission::Accepted;
Admission scan(battery::Completion cb, void *ctx) {
    assert(!locked);
    if (admission != Admission::Accepted)
        return admission;
    callback = cb;
    callback_context = ctx;
    busy = true;
    return Admission::Accepted;
}
Admission read_address(const battery::Discovery &, battery::Completion cb, void *ctx) {
    return scan(cb, ctx);
}
} // namespace battery_ble
namespace network_services {
int64_t unix_ms_at(uint64_t ms) {
    assert(locked); // The minimum timestamp belongs to the same detail snapshot.
    return 1700000000000LL + int64_t(ms);
}
} // namespace network_services
void run_next(const battery::Result &result) {
    assert(!busy);
    monitor_service::poll();
    assert(busy && callback);
    busy = false;
    callback(result, callback_context);
}
