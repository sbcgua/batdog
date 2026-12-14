#include "monitor_service.hpp"
#include "monitor_core.hpp"
#include "battery_ble.hpp"
#include "network_services.hpp"
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#ifdef BATDOG_MONITOR_HOST_TEST
#include "monitor_test_sdk.hpp"
#else
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"
#endif

namespace monitor_service {
namespace {
monitor::Store store;
SemaphoreHandle_t mutex = nullptr;
const char *storage_error = "not_initialized";
bool interval_error = false;
// Saved capacities are 1..1000 Ah. Keep the error with the value as entries move.
constexpr double kUnavailableAh = 0;
constexpr char kCapacityError[] = "invalid_saved_capacity_not_erased";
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
void capacity_key(size_t index, char (&key)[16]) {
    char id[18]; monitor::identity(store.config.entries[index].address, id, sizeof(id));
    key[0] = 'c'; std::memcpy(key + 1, id, 15); // 14-character identity plus NUL; NVS keys allow 15.
}
bool read_saved_capacity(size_t index) {
    nvs_handle_t handle;
    const auto open = nvs_open("batdog_capacity", NVS_READONLY, &handle);
    if (open == ESP_ERR_NVS_NOT_FOUND) return true;
    if (open != ESP_OK) return false;
    char key[16]; capacity_key(index, key); uint32_t mah = 0;
    const auto read = nvs_get_u32(handle, key, &mah); nvs_close(handle);
    if (read == ESP_ERR_NVS_NOT_FOUND) return true;
    if (read != ESP_OK || mah < 1000 || mah > 1000000) return false;
    store.nominal_ah[index] = mah / 1000.0; return true;
}
void load_capacity(size_t index) {
    if (read_saved_capacity(index)) return;
    store.nominal_ah[index] = kUnavailableAh;
    ESP_LOGE(kTag, "Saved nominal capacity unavailable for battery %u; time to full disabled", unsigned(index));
}
const char *set_capacity(size_t index, double ah) {
    if (!std::isfinite(ah) || ah < 1 || ah > 1000) return "invalid_capacity";
    const uint32_t mah = uint32_t(std::lround(ah * 1000));
    if (store.nominal_ah[index] == mah / 1000.0) return nullptr;
    nvs_handle_t handle;
    if (nvs_open("batdog_capacity", NVS_READWRITE, &handle) != ESP_OK) return "capacity_storage_failed";
    char key[16]; capacity_key(index, key);
    auto error = nvs_set_u32(handle, key, mah);
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK) return "capacity_storage_failed";
    store.nominal_ah[index] = mah / 1000.0; return nullptr;
}
const char *set_interval(unsigned minutes) {
    if (minutes > 60) return "invalid_interval";
    if (!interval_error && minutes == store.interval_minutes) return nullptr;
    nvs_handle_t handle;
    esp_err_t error = nvs_open("batdog_registry", NVS_READWRITE, &handle);
    if (error != ESP_OK) return "settings_storage_failed";
    error = nvs_set_u32(handle, "interval_min", minutes);
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK) return "settings_storage_failed";
    interval_error = false;
    store.set_interval(minutes);
    ESP_LOGI(kTag, "Monitoring interval saved: %u minutes (0=off)", minutes);
    return nullptr;
}
void completion(const battery::Result &result, void *context) {
    const uint32_t id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context));
    Lock lock;
    store.complete(id, result, now_ms());
    // A re-added identity may already have a saved nominal-capacity override.
    for (const auto &job : store.jobs) if (job.id == id && job.kind == monitor::Kind::Register && job.state == monitor::State::Done) {
        const int index = store.find(job.entry.address);
        if (index >= 0) load_capacity(index);
    }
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
void add_estimate(cJSON *json, size_t index, uint64_t now) {
    auto &stats = store.analytics[index];
    stats.expire(now, store.analytics_gap_ms());
    const auto &cache = store.cache[index];
    cJSON_AddStringToObject(json, "estimate_target", stats.direction() > 0 ? "full" : stats.direction() < 0 ? "empty" : "none");
    const double hours = cache.valid ? stats.estimate_hours(cache.sample, store.nominal_ah[index]) : -1;
    if (hours >= 0 && std::isfinite(hours) && !*cache.error && now - cache.sampled_ms <= store.stale_ms())
        cJSON_AddNumberToObject(json, "estimate_hours", hours);
    else cJSON_AddNullToObject(json, "estimate_hours");
}
void add_analytics(cJSON *json, size_t index, uint64_t now) {
    auto &stats = store.analytics[index];
    stats.expire(now, store.analytics_gap_ms());
    auto *value = cJSON_AddObjectToObject(json, "analytics");
    if (stats.minimum != analytics::kMissing) {
        cJSON_AddNumberToObject(value, "minimum_soc_pct", stats.minimum);
        cJSON_AddNumberToObject(value, "minimum_age_ms", now - stats.minimum_ms);
        const int64_t epoch = network_services::unix_ms_at(stats.minimum_ms);
        if (epoch > 0) cJSON_AddNumberToObject(value, "minimum_unix_ms", double(epoch));
        else cJSON_AddNullToObject(value, "minimum_unix_ms");
    } else {
        cJSON_AddNullToObject(value, "minimum_soc_pct"); cJSON_AddNullToObject(value, "minimum_age_ms");
        cJSON_AddNullToObject(value, "minimum_unix_ms");
    }
    cJSON_AddBoolToObject(value, "discharge_session", stats.session);
    cJSON_AddNumberToObject(value, "discharge_hours", stats.duration_ms(now) / 3600000.0);
    cJSON_AddBoolToObject(value, "discharge_paused", stats.paused());
    cJSON_AddBoolToObject(value, "discharge_interrupted", stats.interrupted);
    cJSON_AddNumberToObject(value, "missed_checks", stats.failures);
    if (store.nominal_ah[index] == kUnavailableAh) {
        cJSON_AddNullToObject(value, "nominal_capacity_ah");
        cJSON_AddStringToObject(value, "capacity_source", "unavailable");
    } else {
        cJSON_AddNumberToObject(value, "nominal_capacity_ah", store.nominal_ah[index]);
        cJSON_AddStringToObject(value, "capacity_source", "nominal_unverified_bms");
    }
    cJSON_AddNumberToObject(value, "estimate_observations", stats.observations());
    add_estimate(value, index, now);
    auto *history = cJSON_AddObjectToObject(value, "history");
    cJSON_AddNumberToObject(history, "slot_ms", analytics::kSlotMs);
    cJSON_AddNumberToObject(history, "end_age_ms", now % analytics::kSlotMs);
    // Two hex characters per slot, ff=missing: bounded response without 144 cJSON nodes.
    char hex[analytics::kSlots * 2 + 1]; constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < analytics::kSlots; ++i) {
        const auto soc = stats.history(now, i); hex[i * 2] = digits[soc >> 4]; hex[i * 2 + 1] = digits[soc & 15];
    }
    hex[sizeof(hex) - 1] = 0; cJSON_AddStringToObject(history, "soc_hex", hex);
}
cJSON *battery_json(size_t index, bool details) {
    auto *json = cJSON_CreateObject();
    if (!json) return nullptr;
    const auto &entry = store.config.entries[index];
    const auto &cache = store.cache[index];
    const uint64_t now = now_ms();
    add_identity(json, entry);
    if (store.nominal_ah[index] == kUnavailableAh) cJSON_AddStringToObject(json, "capacity_error", kCapacityError);
    if (details) add_analytics(json, index, now);
    else add_estimate(json, index, now);
    cJSON_AddBoolToObject(json, "has_sample", cache.valid);
    cJSON_AddBoolToObject(json, "pending", store.pending(entry.address));
    cJSON_AddBoolToObject(json, "stale", !cache.valid || *cache.error || now - cache.sampled_ms > store.stale_ms());
    cJSON_AddStringToObject(json, "last_error", cache.error);
    cJSON_AddStringToObject(json, "activity", cache.valid ? monitor::activity(cache.sample.current_a) : "Unknown");
    if (cache.attempted_ms) cJSON_AddNumberToObject(json, "last_attempt_age_ms", now - cache.attempted_ms);
    else cJSON_AddNullToObject(json, "last_attempt_age_ms");
    cJSON_AddStringToObject(json, "last_check_result", !cache.attempted_ms ? "never" : *cache.error ? "error" : "ok");
    if (store.interval_minutes && !store.pending(entry.address)) {
        const auto due = store.next_check_ms(index);
        cJSON_AddNumberToObject(json, "next_check_in_ms", due > now ? due - now : 0);
    } else cJSON_AddNullToObject(json, "next_check_in_ms");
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
    interval_error = false;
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
    uint32_t interval = store.interval_minutes;
    const esp_err_t settings = nvs_get_u32(handle, "interval_min", &interval);
    nvs_close(handle);
    if (read != ESP_ERR_NVS_NOT_FOUND && (read != ESP_OK || size != sizeof(config) || !monitor::valid_config(config))) {
        storage_error = "invalid_saved_registry_not_erased"; return false;
    }
    if (read == ESP_OK) store.initialize(config, save, nullptr);
    if (settings == ESP_OK) interval_error = !store.set_interval(interval);
    else interval_error = settings != ESP_ERR_NVS_NOT_FOUND;
    if (interval_error) {
        ESP_LOGE(kTag, "Saved interval unavailable; using default of %u minutes", store.interval_minutes);
    }
    for (size_t i = 0; i < store.config.count; ++i) load_capacity(i);
    storage_error = nullptr;
    ESP_LOGI(kTag, "Registry loaded: %u/%u batteries; monitoring interval=%u minutes", unsigned(store.config.count), unsigned(monitor::kMaxBatteries), store.interval_minutes);
    return true;
}
void poll() {
    if (!mutex || storage_error) return;
    { Lock lock; store.analytics_tick(now_ms()); }
    if (battery_ble::is_busy()) return;
    monitor::Job operation;
    {
        Lock lock;
        store.schedule(now_ms());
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
    cJSON_AddNumberToObject(json, "freshness_ms", store.freshness_ms());
    cJSON_AddNumberToObject(json, "stale_after_ms", store.stale_ms());
    auto *monitoring = cJSON_AddObjectToObject(json, "monitoring");
    cJSON_AddNumberToObject(monitoring, "interval_minutes", store.interval_minutes);
    cJSON_AddBoolToObject(monitoring, "enabled", store.interval_minutes != 0);
    if (interval_error) cJSON_AddStringToObject(monitoring, "interval_error", "invalid_saved_monitor_settings_not_erased");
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
        cJSON_AddBoolToObject(item, "scheduled", job.scheduled);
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
    if (std::strcmp(path, "/api/settings") == 0) {
        const auto *interval = cJSON_GetObjectItemCaseSensitive(body, "interval_minutes");
        if (!cJSON_IsNumber(interval) || interval->valuedouble < 0 || interval->valuedouble > 60 || interval->valuedouble != interval->valueint)
            error = "invalid_interval";
        else error = set_interval(unsigned(interval->valueint));
    } else if (std::strcmp(path, "/api/scan") == 0) error = store.scan(job_id);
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
bool command(const char *line) {
    if (std::strcmp(line, "monitor capacities") == 0) {
        if (!mutex || storage_error) { std::puts("error monitor_unavailable"); std::fflush(stdout); return true; }
        Lock lock;
        auto *json = cJSON_CreateObject(); auto *items = cJSON_AddArrayToObject(json, "batteries");
        for (size_t i = 0; i < store.config.count; ++i) {
            auto *item = cJSON_CreateObject(); char id[18];
            monitor::identity(store.config.entries[i].address, id, sizeof(id));
            cJSON_AddStringToObject(item, "id", id); cJSON_AddStringToObject(item, "name", store.config.entries[i].alias);
            if (store.nominal_ah[i] == kUnavailableAh) {
                cJSON_AddNullToObject(item, "nominal_capacity_ah");
                cJSON_AddStringToObject(item, "capacity_error", kCapacityError);
            } else cJSON_AddNumberToObject(item, "nominal_capacity_ah", store.nominal_ah[i]);
            cJSON_AddItemToArray(items, item);
        }
        char *text = json ? cJSON_PrintUnformatted(json) : nullptr;
        if (text) { std::printf("monitor_capacities %s\n", text); cJSON_free(text); }
        else std::puts("error out_of_memory");
        cJSON_Delete(json);
    } else if (std::strncmp(line, "monitor capacity ", 17) == 0) {
        char id[18]{}; const char *space = std::strchr(line + 17, ' ');
        if (!space || space - (line + 17) >= int(sizeof(id)) || !mutex || storage_error) std::puts("error invalid_capacity");
        else {
            std::memcpy(id, line + 17, space - (line + 17)); char *end = nullptr;
            const double ah = std::strtod(space + 1, &end); Lock lock;
            const int index = store.find_id(id);
            const char *error = index < 0 ? "not_found" : end == space + 1 || *end ? "invalid_capacity" : set_capacity(size_t(index), ah);
            if (error) std::printf("error %s\n", error); else std::puts("monitor_capacity saved");
        }
    } else if (std::strcmp(line, "monitor status") == 0) {
        auto *json = snapshot();
        if (json) {
            cJSON_DeleteItemFromObjectCaseSensitive(json, "operations");
            cJSON_DeleteItemFromObjectCaseSensitive(json, "discovered");
            auto *batteries = cJSON_GetObjectItemCaseSensitive(json, "batteries");
            for (int i = 0; i < cJSON_GetArraySize(batteries); ++i) {
                auto *item = cJSON_GetArrayItem(batteries, i);
                for (const char *key : {"id", "address", "address_type", "name", "advertised_name", "app_suffix", "activity", "soc_pct", "voltage_v", "current_a", "estimate_target", "estimate_hours"})
                    cJSON_DeleteItemFromObjectCaseSensitive(item, key);
                cJSON_AddNumberToObject(item, "index", i);
            }
        }
        char *text = json ? cJSON_PrintUnformatted(json) : nullptr;
        if (text) { std::printf("monitor_state %s\n", text); cJSON_free(text); }
        else std::printf("error monitor_unavailable\n");
        cJSON_Delete(json);
    } else if (std::strncmp(line, "monitor interval ", 17) == 0) {
        char *end = nullptr; const auto minutes = std::strtoul(line + 17, &end, 10);
        if (end == line + 17 || *end || minutes > 60 || !mutex || storage_error) std::printf("error invalid_interval\n");
        else { Lock lock; const char *error = set_interval(unsigned(minutes));
            std::printf("monitor_settings %s\n", error ? error : "saved"); }
    } else return false;
    std::fflush(stdout); return true;
}
}  // namespace monitor_service
