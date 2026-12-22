#pragma once
#define BATDOG_MONITOR_HOST_TEST
#include "../main/monitor_service.cpp"
#include <cassert>
#include <map>
#include <string>
#include <vector>
namespace {
std::map<std::string, std::vector<uint8_t>> disk;
bool writable = true, busy = false, locked = false;
const char *cleanup_error = nullptr;
unsigned writes = 0;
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
    return 90000;
}
const esp_app_desc_t *esp_app_get_description() {
    static esp_app_desc_t value{"0.5.0"};
    return &value;
}
const char *esp_err_to_name(int) {
    return "mock_error";
}
esp_err_t nvs_flash_init() {
    return ESP_OK;
}
esp_err_t nvs_open(const char *, int, nvs_handle_t *h) {
    *h = 1;
    return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char *key, void *value, size_t *size) {
    auto it = disk.find(key);
    if (it == disk.end())
        return ESP_ERR_NVS_NOT_FOUND;
    if (*size < it->second.size())
        return ESP_FAIL;
    *size = it->second.size();
    std::memcpy(value, it->second.data(), *size);
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char *key, const void *value, size_t n) {
    if (!writable)
        return ESP_FAIL;
    const auto *bytes = static_cast<const uint8_t *>(value);
    disk[key] = {bytes, bytes + n};
    ++writes;
    return ESP_OK;
}
esp_err_t nvs_get_u32(nvs_handle_t h, const char *key, uint32_t *value) {
    size_t n = 4;
    return nvs_get_blob(h, key, value, &n);
}
esp_err_t nvs_set_u32(nvs_handle_t h, const char *key, uint32_t value) {
    return nvs_set_blob(h, key, &value, 4);
}
esp_err_t nvs_commit(nvs_handle_t) {
    return writable ? ESP_OK : ESP_FAIL;
}
void nvs_close(nvs_handle_t) {
}
namespace battery_ble {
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
