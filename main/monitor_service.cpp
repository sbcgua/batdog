#include "monitor_service.hpp"
#include "monitor_core.hpp"
#include "battery_ble.hpp"
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace monitor_service {
namespace {
monitor::Store store;
SemaphoreHandle_t mutex = nullptr;
const char *storage_error = "not_initialized";
constexpr char kTag[] = "monitor";
uint64_t now_ms() { return esp_timer_get_time() / 1000; }
struct Lock {
    Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex); }
};
bool save(const monitor::Config &value, void *) {
    if (!monitor::valid_config(value)) return false;
    nvs_handle_t handle;
    esp_err_t error = nvs_open("batdog_registry", NVS_READWRITE, &handle);
    if (error != ESP_OK) return false;
    error = nvs_set_blob(handle, "config", &value, sizeof(value));
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK) ESP_LOGE(kTag, "Registry save failed: %s", esp_err_to_name(error));
    return error == ESP_OK;
}
void completion(const battery::Result &result, void *context) {
    const uint32_t id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context));
    Lock lock;
    store.complete(id, result, now_ms());
    ESP_LOGI(kTag, "Operation %" PRIu32 " result=%s duration_ms=%" PRIu32,
             id, result.error ? result.error : "ok", result.duration_ms);
}
void add_identity(cJSON *json, const monitor::Entry &entry) {
    char id[18], address[18];
    monitor::identity(entry.address, id, sizeof(id));
    monitor::address_text(entry.address, address, sizeof(address));
    cJSON_AddStringToObject(json, "id", id);
    cJSON_AddStringToObject(json, "address", address);
    cJSON_AddNumberToObject(json, "address_type", entry.address.type);
    cJSON_AddStringToObject(json, "name", entry.alias);
    cJSON_AddStringToObject(json, "advertised_name", entry.advertised_name);
    cJSON_AddStringToObject(json, "app_suffix", entry.app_suffix);
}
cJSON *battery_json(size_t index, bool details) {
    auto *json = cJSON_CreateObject();
    if (!json) return nullptr;
    const auto &entry = store.config.entries[index];
    const auto &cache = store.cache[index];
    const uint64_t now = now_ms();
    add_identity(json, entry);
    cJSON_AddBoolToObject(json, "has_sample", cache.valid);
    cJSON_AddBoolToObject(json, "pending", store.pending(entry.address));
    cJSON_AddBoolToObject(json, "stale", !cache.valid || *cache.error || now - cache.sampled_ms > monitor::kStaleMs);
    cJSON_AddStringToObject(json, "last_error", cache.error);
    cJSON_AddStringToObject(json, "activity", cache.valid ? monitor::activity(cache.sample.current_a) : "Unknown");
    if (cache.attempted_ms) cJSON_AddNumberToObject(json, "last_attempt_age_ms", now - cache.attempted_ms);
    else cJSON_AddNullToObject(json, "last_attempt_age_ms");
    if (!cache.valid) {
        cJSON_AddNullToObject(json, "age_ms"); cJSON_AddNullToObject(json, "soc_pct");
        cJSON_AddNullToObject(json, "voltage_v"); cJSON_AddNullToObject(json, "current_a");
        return json;
    }
    const auto &sample = cache.sample;
    cJSON_AddNumberToObject(json, "age_ms", now - cache.sampled_ms);
    cJSON_AddNumberToObject(json, "soc_pct", sample.soc_pct);
    cJSON_AddNumberToObject(json, "voltage_v", sample.voltage_v);
    cJSON_AddNumberToObject(json, "current_a", sample.current_a);
    if (!details) return json;
    cJSON_AddStringToObject(json, "current_sign_verification", "negative_discharge_confirmed_positive_charge_pending");
    cJSON_AddStringToObject(json, "provisional_fields", "capacity, SOH, temperature-slot meaning, raw status flags; not calibrated measurements");
    cJSON_AddNumberToObject(json, "soh_raw", sample.soh_raw);
    cJSON_AddNumberToObject(json, "remaining_ah", sample.remaining_ah);
    cJSON_AddNumberToObject(json, "reported_capacity_ah", sample.reported_capacity_ah);
    cJSON_AddNumberToObject(json, "cycles", sample.cycles);
    auto *cells = cJSON_AddArrayToObject(json, "cells_v");
    for (double value : sample.cells_v) cJSON_AddItemToArray(cells, cJSON_CreateNumber(value));
    auto *temps = cJSON_AddArrayToObject(json, "temperature_slots_raw_c");
    for (int value : sample.temperatures_raw_c) cJSON_AddItemToArray(temps, cJSON_CreateNumber(value));
    char protection[19];
    std::snprintf(protection, sizeof(protection), "0x%016" PRIx64, sample.protection_raw);
    cJSON_AddStringToObject(json, "protection_raw", protection);
    cJSON_AddNumberToObject(json, "balancing_raw", sample.balancing_raw);
    cJSON_AddNumberToObject(json, "heater_raw", sample.heater_raw);
    return json;
}
const char *text(const cJSON *body, const char *key) { return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body, key)); }
bool label(const cJSON *body, const char *key, char *out, size_t size, bool optional = false) {
    const auto *value = cJSON_GetObjectItemCaseSensitive(body, key);
    const char *string = text(body, key);
    if (!value && optional) string = "";
    if (!string || std::strlen(string) >= size || !monitor::valid_label(string, size, optional)) return false;
    std::snprintf(out, size, "%s", string);
    return true;
}
}  // namespace

bool initialize() {
    mutex = xSemaphoreCreateMutex();
    if (!mutex) return false;
    monitor::Config config;
    store.initialize(config, save, nullptr);
    if (nvs_flash_init() != ESP_OK) { storage_error = "registry_storage_unavailable"; return false; }
    nvs_handle_t handle;
    const esp_err_t open = nvs_open("batdog_registry", NVS_READONLY, &handle);
    if (open == ESP_ERR_NVS_NOT_FOUND) { storage_error = nullptr; return true; }
    if (open != ESP_OK) { storage_error = "registry_storage_unavailable"; return false; }
    size_t size = sizeof(config);
    const esp_err_t read = nvs_get_blob(handle, "config", &config, &size);
    nvs_close(handle);
    if (read != ESP_ERR_NVS_NOT_FOUND && (read != ESP_OK || size != sizeof(config) || !monitor::valid_config(config))) {
        storage_error = "invalid_saved_registry_not_erased"; return false;
    }
    if (read == ESP_OK) store.initialize(config, save, nullptr);
    storage_error = nullptr;
    ESP_LOGI(kTag, "Registry loaded: %u/%u batteries", unsigned(store.config.count), unsigned(monitor::kMaxBatteries));
    return true;
}
void poll() {
    if (!mutex || storage_error || battery_ble::is_busy()) return;
    monitor::Job operation;
    {
        Lock lock;
        auto *job = store.next(now_ms());
        if (!job) return;
        operation = *job;
    }
    battery::Discovery device;
    device.address = operation.entry.address;
    std::memcpy(device.name, operation.entry.advertised_name, sizeof(device.name));
    void *context = reinterpret_cast<void *>(static_cast<uintptr_t>(operation.id));
    const char *accepted = operation.kind == monitor::Kind::Scan ? battery_ble::scan(completion, context) :
        battery_ble::read_address(device, completion, context);
    if (std::strcmp(accepted, "ble accepted") != 0) {
        Lock lock;
        if (std::strcmp(accepted, "error ble_busy") == 0) store.defer(operation.id);
        else { battery::Result result; result.error = accepted; store.complete(operation.id, result, now_ms()); }
    } else ESP_LOGI(kTag, "Operation %" PRIu32 " started: %s %s attempt=%u", operation.id,
                    monitor::kind_name(operation.kind), operation.entry.alias, operation.attempts);
}
cJSON *snapshot() {
    if (!mutex) return nullptr;
    Lock lock;
    auto *json = cJSON_CreateObject();
    if (!json) return nullptr;
    cJSON_AddStringToObject(json, "firmware", esp_app_get_description()->version);
    cJSON_AddNumberToObject(json, "uptime_ms", now_ms());
    cJSON_AddNumberToObject(json, "heap_free", esp_get_free_heap_size());
    cJSON_AddBoolToObject(json, "available", !storage_error);
    cJSON_AddStringToObject(json, "error", storage_error ? storage_error : "");
    cJSON_AddBoolToObject(json, "ble_busy", battery_ble::is_busy());
    cJSON_AddBoolToObject(json, "ble_faulted", battery_ble::is_faulted());
    cJSON_AddNumberToObject(json, "capacity", monitor::kMaxBatteries);
    cJSON_AddNumberToObject(json, "freshness_ms", monitor::kFreshMs);
    auto *batteries = cJSON_AddArrayToObject(json, "batteries");
    for (size_t i = 0; i < store.config.count; ++i) cJSON_AddItemToArray(batteries, battery_json(i, false));
    auto *jobs = cJSON_AddArrayToObject(json, "operations");
    for (const auto &job : store.jobs) {
        if (!job.id) continue;
        auto *item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "id", job.id);
        cJSON_AddStringToObject(item, "kind", monitor::kind_name(job.kind));
        cJSON_AddStringToObject(item, "state", monitor::state_name(job.state));
        cJSON_AddStringToObject(item, "name", job.entry.alias);
        cJSON_AddStringToObject(item, "error", job.error);
        cJSON_AddStringToObject(item, "retry_error", job.retry_error);
        cJSON_AddNumberToObject(item, "attempts", job.attempts);
        cJSON_AddNumberToObject(item, "duration_ms", job.duration_ms);
        cJSON_AddItemToArray(jobs, item);
    }
    cJSON_AddNumberToObject(json, "scan_generation", store.scan_generation);
    cJSON_AddBoolToObject(json, "scan_pending", store.scan_pending());
    auto *devices = cJSON_AddArrayToObject(json, "discovered");
    for (size_t i = 0; i < store.discovered_count; ++i) {
        const auto &device = store.discovered[i];
        if (!device.candidate) continue;
        auto *item = cJSON_CreateObject();
        char address[18]; monitor::address_text(device.address, address, sizeof(address));
        cJSON_AddStringToObject(item, "address", address);
        cJSON_AddNumberToObject(item, "address_type", device.address.type);
        cJSON_AddStringToObject(item, "name", device.name);
        cJSON_AddNumberToObject(item, "rssi", device.rssi);
        cJSON_AddNumberToObject(item, "manufacturer_id", device.manufacturer);
        cJSON_AddBoolToObject(item, "connectable", device.connectable);
        cJSON_AddBoolToObject(item, "registered", store.find(device.address) >= 0);
        cJSON_AddItemToArray(devices, item);
    }
    return json;
}
cJSON *detail(const char *id) {
    if (!mutex) return nullptr;
    Lock lock; const int index = store.find_id(id);
    return index < 0 ? nullptr : battery_json(index, true);
}
const char *action(const char *path, const cJSON *body, cJSON *&response) {
    if (!mutex || storage_error) return "registry_unavailable";
    Lock lock;
    uint32_t job_id = 0;
    const char *error = nullptr;
    response = cJSON_CreateObject();
    if (!response) return "out_of_memory";
    if (std::strcmp(path, "/api/scan") == 0) error = store.scan(job_id);
    else if (std::strcmp(path, "/api/register") == 0) {
        monitor::Entry entry;
        const auto *type = cJSON_GetObjectItemCaseSensitive(body, "address_type");
        const auto *generation = cJSON_GetObjectItemCaseSensitive(body, "scan_generation");
        if (!cJSON_IsNumber(type) || type->valuedouble != type->valueint ||
            !monitor::parse_address(text(body, "address"), type->valueint, entry.address) ||
            !cJSON_IsNumber(generation) || generation->valuedouble < 1 || generation->valuedouble > UINT32_MAX ||
            generation->valuedouble != static_cast<uint32_t>(generation->valuedouble) ||
            !label(body, "name", entry.alias, sizeof(entry.alias)) ||
            !label(body, "app_suffix", entry.app_suffix, sizeof(entry.app_suffix), true)) error = "invalid_registration";
        else error = store.add(static_cast<uint32_t>(generation->valuedouble), entry, job_id);
    } else if (std::strcmp(path, "/api/refresh") == 0) {
        const bool only_stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "only_stale"));
        auto *ids = cJSON_AddArrayToObject(response, "operations");
        for (size_t i = 0; i < store.config.count && !error; ++i) {
            uint32_t id = 0; error = store.refresh(i, now_ms(), only_stale, id);
            if (id) cJSON_AddItemToArray(ids, cJSON_CreateNumber(id));
        }
    } else if (std::strncmp(path, "/api/batteries/", 15) == 0) {
        const char *tail = path + 15;
        const char *slash = std::strchr(tail, '/');
        char id[18]{};
        if (!slash || slash - tail >= static_cast<int>(sizeof(id))) return "not_found";
        std::memcpy(id, tail, slash - tail);
        const int index = store.find_id(id);
        if (index < 0) return "not_found";
        if (std::strcmp(slash, "/refresh") == 0) error = store.refresh(index, now_ms(), false, job_id);
        else if (std::strcmp(slash, "/remove") == 0) error = store.remove(index);
        else if (std::strcmp(slash, "/rename") == 0) {
            char name[49], suffix[17];
            if (!label(body, "name", name, sizeof(name)) || !label(body, "app_suffix", suffix, sizeof(suffix), true)) error = "invalid_name";
            else error = store.rename(index, name, suffix);
        } else error = "not_found";
    } else error = "not_found";
    if (!error && job_id) cJSON_AddNumberToObject(response, "operation", job_id);
    if (!error && !job_id && !cJSON_HasObjectItem(response, "operations")) cJSON_AddBoolToObject(response, "saved", true);
    return error;
}
}  // namespace monitor_service
