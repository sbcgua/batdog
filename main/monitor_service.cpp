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
using monitor::Error;
namespace {
monitor::Store store;
SemaphoreHandle_t mutex = nullptr;
const char *storage_error = "not_initialized";
bool interval_error = false;
// Saved capacities are 1..1000 Ah. Keep the error with the value as entries move.
constexpr double kUnavailableAh = 0;
constexpr char kCapacityError[] = "invalid_saved_capacity_not_erased";
constexpr char kTag[] = "monitor";
uint64_t now_ms() {
    return esp_timer_get_time() / 1000;
}
struct Lock {
    Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex); }
};
bool save(const monitor::Config &value, void *) {
    if (!monitor::valid_config(value))
        return false;
    nvs_handle_t handle;
    esp_err_t error = nvs_open("batdog_registry", NVS_READWRITE, &handle);
    if (error != ESP_OK)
        return false;
    error = nvs_set_blob(handle, "config", &value, sizeof(value));
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK)
        ESP_LOGE(kTag, "Registry save failed: %s", esp_err_to_name(error));
    return error == ESP_OK;
}
void capacity_key(size_t index, char (&key)[16]) {
    char id[18];
    monitor::identity(store.config.entries[index].address, id, sizeof(id));
    key[0] = 'c';
    std::memcpy(key + 1, id, 15); // 14-character identity plus NUL; NVS keys allow 15.
}
bool read_saved_capacity(size_t index) {
    nvs_handle_t handle;
    const auto open = nvs_open("batdog_capacity", NVS_READONLY, &handle);
    if (open == ESP_ERR_NVS_NOT_FOUND)
        return true;
    if (open != ESP_OK)
        return false;
    char key[16];
    capacity_key(index, key);
    uint32_t mah = 0;
    const auto read = nvs_get_u32(handle, key, &mah);
    nvs_close(handle);
    if (read == ESP_ERR_NVS_NOT_FOUND)
        return true;
    if (read != ESP_OK || mah < 1000 || mah > 1000000)
        return false;
    store.nominal_ah[index] = mah / 1000.0;
    return true;
}
void load_capacity(size_t index) {
    if (read_saved_capacity(index))
        return;
    store.nominal_ah[index] = kUnavailableAh;
    ESP_LOGE(kTag, "Saved nominal capacity unavailable for battery %u; time to full disabled",
             unsigned(index));
}
Error set_capacity(size_t index, double ah) {
    if (!std::isfinite(ah) || ah < 1 || ah > 1000)
        return Error::InvalidCapacity;
    const uint32_t mah = uint32_t(std::lround(ah * 1000));
    if (store.nominal_ah[index] == mah / 1000.0)
        return Error::None;
    nvs_handle_t handle;
    if (nvs_open("batdog_capacity", NVS_READWRITE, &handle) != ESP_OK)
        return Error::CapacityStorageFailed;
    char key[16];
    capacity_key(index, key);
    auto error = nvs_set_u32(handle, key, mah);
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK)
        return Error::CapacityStorageFailed;
    store.nominal_ah[index] = mah / 1000.0;
    return Error::None;
}
Error set_interval(unsigned minutes) {
    if (minutes > 60)
        return Error::InvalidInterval;
    if (!interval_error && minutes == store.interval_minutes)
        return Error::None;
    nvs_handle_t handle;
    esp_err_t error = nvs_open("batdog_registry", NVS_READWRITE, &handle);
    if (error != ESP_OK)
        return Error::SettingsStorageFailed;
    error = nvs_set_u32(handle, "interval_min", minutes);
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    if (error != ESP_OK)
        return Error::SettingsStorageFailed;
    interval_error = false;
    store.set_interval(minutes);
    ESP_LOGI(kTag, "Monitoring interval saved: %u minutes (0=off)", minutes);
    return Error::None;
}
void completion(const battery::Result &result, void *context) {
    const uint32_t id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context));
    Lock lock;
    store.complete(id, result, now_ms());
    // A re-added identity may already have a saved nominal-capacity override.
    for (const auto &job : store.jobs)
        if (job.id == id && job.kind == monitor::Kind::Register && job.state == monitor::State::Done) {
            const int index = store.find(job.entry.address);
            if (index >= 0)
                load_capacity(index);
        }
    ESP_LOGI(kTag, "Operation %" PRIu32 " result=%s duration_ms=%" PRIu32, id,
             result.error ? result.error.text() : "ok", result.duration_ms);
}
void add_identity(JsonResponse &json, const monitor::Entry &entry) {
    char id[18], address[18];
    monitor::identity(entry.address, id, sizeof(id));
    monitor::address_text(entry.address, address, sizeof(address));
    json.string("id", id);
    json.string("address", address);
    json.number("address_type", entry.address.type);
    json.string("name", entry.alias);
    json.string("advertised_name", entry.advertised_name);
    json.string("app_suffix", entry.app_suffix);
}
void add_estimate(JsonResponse &json, size_t index, uint64_t now) {
    auto &stats = store.analytics[index];
    stats.expire(now, store.analytics_gap_ms());
    const auto &cache = store.cache[index];
    json.string("estimate_target", stats.direction() > 0 ? "full" : stats.direction() < 0 ? "empty" : "none");
    const double hours = cache.valid ? stats.estimate_hours(cache.sample, store.nominal_ah[index]) : -1;
    if (hours >= 0 && std::isfinite(hours) && !*cache.error && now - cache.sampled_ms <= store.stale_ms())
        json.number("estimate_hours", hours);
    else
        json.null("estimate_hours");
}
void add_analytics(JsonResponse &json, size_t index, uint64_t now) {
    auto &stats = store.analytics[index];
    stats.expire(now, store.analytics_gap_ms());
    json.object("analytics");
    if (stats.minimum != analytics::kMissing) {
        json.number("minimum_soc_pct", stats.minimum);
        json.number("minimum_age_ms", now - stats.minimum_ms);
        const int64_t epoch = network_services::unix_ms_at(stats.minimum_ms);
        if (epoch > 0)
            json.number("minimum_unix_ms", double(epoch));
        else
            json.null("minimum_unix_ms");
    } else {
        json.null("minimum_soc_pct");
        json.null("minimum_age_ms");
        json.null("minimum_unix_ms");
    }
    json.boolean("discharge_session", stats.session);
    json.number("discharge_hours", stats.duration_ms(now) / 3600000.0);
    json.boolean("discharge_paused", stats.paused());
    json.boolean("discharge_interrupted", stats.interrupted);
    json.number("missed_checks", stats.failures);
    if (store.nominal_ah[index] == kUnavailableAh) {
        json.null("nominal_capacity_ah");
        json.string("capacity_source", "unavailable");
    } else {
        json.number("nominal_capacity_ah", store.nominal_ah[index]);
        json.string("capacity_source", "nominal_unverified_bms");
    }
    json.number("estimate_observations", stats.observations());
    add_estimate(json, index, now);
    json.object("history");
    json.number("slot_ms", analytics::kSlotMs);
    json.number("end_age_ms", now % analytics::kSlotMs);
    // Two hex characters per slot, ff=missing: bounded response without 144 cJSON nodes.
    char hex[analytics::kSlots * 2 + 1];
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < analytics::kSlots; ++i) {
        const auto soc = stats.history(now, i);
        hex[i * 2] = digits[soc >> 4];
        hex[i * 2 + 1] = digits[soc & 15];
    }
    hex[sizeof(hex) - 1] = 0;
    json.string("soc_hex", hex);
    json.end_object();
    json.end_object();
}
enum class View { Card, Detail, Serial };
void battery_json(JsonResponse &json, size_t index, View view) {
    const auto &entry = store.config.entries[index];
    const auto &cache = store.cache[index];
    const uint64_t now = now_ms();
    if (view != View::Serial)
        add_identity(json, entry);
    if (store.nominal_ah[index] == kUnavailableAh)
        json.string("capacity_error", kCapacityError);
    if (view == View::Detail)
        add_analytics(json, index, now);
    if (view == View::Card)
        add_estimate(json, index, now);
    json.boolean("has_sample", cache.valid);
    json.boolean("pending", store.pending(entry.address));
    json.boolean("stale", !cache.valid || *cache.error || now - cache.sampled_ms > store.stale_ms());
    json.string("last_error", cache.error);
    if (view != View::Serial)
        json.string("activity", cache.valid ? monitor::activity(cache.sample.current_a) : "Unknown");
    if (cache.attempted_ms)
        json.number("last_attempt_age_ms", now - cache.attempted_ms);
    else
        json.null("last_attempt_age_ms");
    json.string("last_check_result", !cache.attempted_ms ? "never" : *cache.error ? "error" : "ok");
    if (store.interval_minutes && !store.pending(entry.address)) {
        const auto due = store.next_check_ms(index);
        json.number("next_check_in_ms", due > now ? due - now : 0);
    } else
        json.null("next_check_in_ms");
    if (view == View::Serial) {
        if (cache.valid)
            json.number("age_ms", now - cache.sampled_ms);
        else
            json.null("age_ms");
        json.number("index", index);
        return;
    }
    if (!cache.valid) {
        json.null("age_ms");
        json.null("soc_pct");
        json.null("voltage_v");
        json.null("current_a");
        return;
    }
    const auto &sample = cache.sample;
    json.number("age_ms", now - cache.sampled_ms);
    json.number("soc_pct", sample.soc_pct);
    json.number("voltage_v", sample.voltage_v);
    json.number("current_a", sample.current_a);
    if (view != View::Detail)
        return;
    json.string("current_sign_verification", "negative_discharge_confirmed_positive_charge_pending");
    json.string("provisional_fields",
                "capacity, SOH, temperature-slot meaning, raw status flags; not calibrated measurements");
    json.number("soh_raw", sample.soh_raw);
    json.number("remaining_ah", sample.remaining_ah);
    json.number("reported_capacity_ah", sample.reported_capacity_ah);
    json.number("cycles", sample.cycles);
    json.array("cells_v");
    for (double value : sample.cells_v)
        json.number(nullptr, value);
    json.end_array();
    json.array("temperature_slots_raw_c");
    for (int value : sample.temperatures_raw_c)
        json.number(nullptr, value);
    json.end_array();
    char protection[19];
    std::snprintf(protection, sizeof(protection), "0x%016" PRIx64, sample.protection_raw);
    json.string("protection_raw", protection);
    json.number("balancing_raw", sample.balancing_raw);
    json.number("heater_raw", sample.heater_raw);
}
const char *text(const cJSON *body, const char *key) {
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body, key));
}
bool label(const cJSON *body, const char *key, char *out, size_t size, bool optional = false) {
    const auto *value = cJSON_GetObjectItemCaseSensitive(body, key);
    const char *string = text(body, key);
    if (!value && optional)
        string = "";
    if (!string || std::strlen(string) >= size || !monitor::valid_label(string, size, optional))
        return false;
    std::snprintf(out, size, "%s", string);
    return true;
}
} // namespace

bool initialize() {
    interval_error = false;
    mutex = xSemaphoreCreateMutex();
    if (!mutex)
        return false;
    monitor::Config config;
    store.initialize(config, save, nullptr);
    if (nvs_flash_init() != ESP_OK) {
        storage_error = "registry_storage_unavailable";
        return false;
    }
    nvs_handle_t handle;
    const esp_err_t open = nvs_open("batdog_registry", NVS_READONLY, &handle);
    if (open == ESP_ERR_NVS_NOT_FOUND) {
        storage_error = nullptr;
        return true;
    }
    if (open != ESP_OK) {
        storage_error = "registry_storage_unavailable";
        return false;
    }
    size_t size = sizeof(config);
    const esp_err_t read = nvs_get_blob(handle, "config", &config, &size);
    uint32_t interval = store.interval_minutes;
    const esp_err_t settings = nvs_get_u32(handle, "interval_min", &interval);
    nvs_close(handle);
    if (read != ESP_ERR_NVS_NOT_FOUND &&
        (read != ESP_OK || size != sizeof(config) || !monitor::valid_config(config))) {
        storage_error = "invalid_saved_registry_not_erased";
        return false;
    }
    if (read == ESP_OK)
        store.initialize(config, save, nullptr);
    if (settings == ESP_OK)
        interval_error = !store.set_interval(interval);
    else
        interval_error = settings != ESP_ERR_NVS_NOT_FOUND;
    if (interval_error) {
        ESP_LOGE(kTag, "Saved interval unavailable; using default of %u minutes", store.interval_minutes);
    }
    for (size_t i = 0; i < store.config.count; ++i)
        load_capacity(i);
    storage_error = nullptr;
    ESP_LOGI(kTag, "Registry loaded: %u/%u batteries; monitoring interval=%u minutes",
             unsigned(store.config.count), unsigned(monitor::kMaxBatteries), store.interval_minutes);
    return true;
}
void poll() {
    if (!mutex || storage_error)
        return;
    {
        Lock lock;
        store.analytics_tick(now_ms());
    }
    if (battery_ble::is_busy())
        return;
    monitor::Job operation;
    {
        Lock lock;
        store.schedule(now_ms());
        auto *job = store.next(now_ms());
        if (!job)
            return;
        operation = *job;
    }
    battery::Discovery device;
    device.address = operation.entry.address;
    std::memcpy(device.name, operation.entry.advertised_name, sizeof(device.name));
    void *context = reinterpret_cast<void *>(static_cast<uintptr_t>(operation.id));
    const auto admission = operation.kind == monitor::Kind::Scan
                               ? battery_ble::scan(completion, context)
                               : battery_ble::read_address(device, completion, context);
    if (admission != battery_ble::Admission::Accepted) {
        Lock lock;
        if (admission == battery_ble::Admission::Busy)
            store.defer(operation.id);
        else {
            battery::Result result;
            result.error = battery::Error::diagnostic(battery_ble::admission_text(admission));
            store.complete(operation.id, result, now_ms());
        }
    } else
        ESP_LOGI(kTag, "Operation %" PRIu32 " started: %s %s attempt=%u", operation.id,
                 monitor::kind_name(operation.kind), operation.entry.alias, operation.attempts);
}
void snapshot(JsonResponse &json, bool serial) {
    if (!mutex)
        return;
    Lock lock;
    json.object();
    json.string("firmware", esp_app_get_description()->version);
    json.number("uptime_ms", now_ms());
    json.number("heap_free", esp_get_free_heap_size());
    json.boolean("available", !storage_error);
    json.string("error", storage_error ? storage_error : "");
    json.boolean("ble_busy", battery_ble::is_busy());
    json.boolean("ble_faulted", battery_ble::is_faulted());
    if (const char *reason = battery_ble::last_cleanup_failure())
        json.string("ble_cleanup_error", reason);
    json.number("capacity", monitor::kMaxBatteries);
    json.number("freshness_ms", store.freshness_ms());
    json.number("stale_after_ms", store.stale_ms());
    json.object("monitoring");
    json.number("interval_minutes", store.interval_minutes);
    json.boolean("enabled", store.interval_minutes != 0);
    if (interval_error)
        json.string("interval_error", "invalid_saved_monitor_settings_not_erased");
    json.end_object();
    json.array("batteries");
    for (size_t i = 0; i < store.config.count; ++i) {
        json.object();
        battery_json(json, i, serial ? View::Serial : View::Card);
        json.end_object();
    }
    json.end_array();
    json.number("scan_generation", store.scan_generation);
    json.boolean("scan_pending", store.scan_pending());
    if (serial) {
        json.end_object();
        return;
    }
    json.array("operations");
    for (const auto &job : store.jobs) {
        if (!job.id)
            continue;
        json.object();
        json.number("id", job.id);
        json.string("kind", monitor::kind_name(job.kind));
        json.string("state", monitor::state_name(job.state));
        json.string("name", job.entry.alias);
        json.string("error", job.error);
        json.string("retry_error", job.retry_error);
        json.number("attempts", job.attempts);
        json.number("duration_ms", job.duration_ms);
        json.boolean("scheduled", job.scheduled);
        json.end_object();
    }
    json.end_array();
    json.array("discovered");
    for (size_t i = 0; i < store.discovered_count; ++i) {
        const auto &device = store.discovered[i];
        if (!device.candidate)
            continue;
        json.object();
        char address[18];
        monitor::address_text(device.address, address, sizeof(address));
        json.string("address", address);
        json.number("address_type", device.address.type);
        json.string("name", device.name);
        json.number("rssi", device.rssi);
        json.number("manufacturer_id", device.manufacturer);
        json.boolean("connectable", device.connectable);
        json.boolean("registered", store.find(device.address) >= 0);
        json.end_object();
    }
    json.end_array();
    json.end_object();
}
bool detail(const char *id, JsonResponse &json) {
    if (!mutex)
        return false;
    Lock lock;
    const int index = store.find_id(id);
    if (index < 0)
        return false;
    json.object();
    battery_json(json, index, View::Detail);
    json.end_object();
    return true;
}
Error action(const char *path, const cJSON *body, JsonResponse &response) {
    if (!mutex || storage_error)
        return Error::RegistryUnavailable;
    Lock lock;
    uint32_t job_id = 0;
    Error error = Error::None;
    // Acknowledgements fit in the first block. Reserve it before changing state.
    response.object();
    if (!response.first())
        return Error::OutOfMemory;
    bool multiple = false;
    if (std::strcmp(path, "/api/settings") == 0) {
        const auto *interval = cJSON_GetObjectItemCaseSensitive(body, "interval_minutes");
        if (!cJSON_IsNumber(interval) || interval->valuedouble < 0 || interval->valuedouble > 60 ||
            interval->valuedouble != interval->valueint)
            error = Error::InvalidInterval;
        else
            error = set_interval(unsigned(interval->valueint));
    } else if (std::strcmp(path, "/api/scan") == 0)
        error = store.scan(job_id);
    else if (std::strcmp(path, "/api/register") == 0) {
        monitor::Entry entry;
        const auto *type = cJSON_GetObjectItemCaseSensitive(body, "address_type");
        const auto *generation = cJSON_GetObjectItemCaseSensitive(body, "scan_generation");
        if (!cJSON_IsNumber(type) || type->valuedouble != type->valueint ||
            !monitor::parse_address(text(body, "address"), type->valueint, entry.address) ||
            !cJSON_IsNumber(generation) || generation->valuedouble < 1 ||
            generation->valuedouble > UINT32_MAX ||
            generation->valuedouble != static_cast<uint32_t>(generation->valuedouble) ||
            !label(body, "name", entry.alias, sizeof(entry.alias)) ||
            !label(body, "app_suffix", entry.app_suffix, sizeof(entry.app_suffix), true))
            error = Error::InvalidRegistration;
        else
            error = store.add(static_cast<uint32_t>(generation->valuedouble), entry, job_id);
    } else if (std::strcmp(path, "/api/refresh") == 0) {
        const bool only_stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "only_stale"));
        multiple = true;
        response.array("operations");
        for (size_t i = 0; i < store.config.count && error == Error::None; ++i) {
            uint32_t id = 0;
            error = store.refresh(i, now_ms(), only_stale, id);
            if (id)
                response.number(nullptr, id);
        }
        response.end_array();
    } else if (std::strncmp(path, "/api/batteries/", 15) == 0) {
        const char *tail = path + 15;
        const char *slash = std::strchr(tail, '/');
        char id[18]{};
        if (!slash || slash - tail >= static_cast<int>(sizeof(id)))
            return Error::NotFound;
        std::memcpy(id, tail, slash - tail);
        const int index = store.find_id(id);
        if (index < 0)
            return Error::NotFound;
        if (std::strcmp(slash, "/refresh") == 0)
            error = store.refresh(index, now_ms(), false, job_id);
        else if (std::strcmp(slash, "/remove") == 0)
            error = store.remove(index);
        else if (std::strcmp(slash, "/rename") == 0) {
            char name[49], suffix[17];
            if (!label(body, "name", name, sizeof(name)) ||
                !label(body, "app_suffix", suffix, sizeof(suffix), true))
                error = Error::InvalidName;
            else
                error = store.rename(index, name, suffix);
        } else
            error = Error::NotFound;
    } else
        error = Error::NotFound;
    if (error == Error::None && job_id)
        response.number("operation", job_id);
    if (error == Error::None && !job_id && !multiple)
        response.boolean("saved", true);
    response.end_object();
    return error;
}
static void print_response(const char *prefix, const JsonResponse &json, const char *failure) {
    if (!json.first()) {
        std::puts(failure);
        return;
    }
    flockfile(stdout);
    std::fputs(prefix, stdout);
    for (auto *block = json.first(); block; block = block->next)
        std::fwrite(block->data, 1, block->used, stdout);
    std::putchar('\n');
    funlockfile(stdout);
}
bool command(const char *line) {
    if (std::strcmp(line, "monitor capacities") == 0) {
        if (!mutex || storage_error) {
            std::puts("error monitor_unavailable");
            std::fflush(stdout);
            return true;
        }
        JsonResponse json;
        {
            Lock lock;
            json.object();
            json.array("batteries");
            for (size_t i = 0; i < store.config.count; ++i) {
                char id[18];
                monitor::identity(store.config.entries[i].address, id, sizeof(id));
                json.object();
                json.string("id", id);
                json.string("name", store.config.entries[i].alias);
                if (store.nominal_ah[i] == kUnavailableAh) {
                    json.null("nominal_capacity_ah");
                    json.string("capacity_error", kCapacityError);
                } else
                    json.number("nominal_capacity_ah", store.nominal_ah[i]);
                json.end_object();
            }
            json.end_array();
            json.end_object();
        }
        print_response("monitor_capacities ", json, "error out_of_memory");
    } else if (std::strncmp(line, "monitor capacity ", 17) == 0) {
        char id[18]{};
        const char *space = std::strchr(line + 17, ' ');
        if (!space || space - (line + 17) >= int(sizeof(id)) || !mutex || storage_error)
            std::puts("error invalid_capacity");
        else {
            std::memcpy(id, line + 17, space - (line + 17));
            char *end = nullptr;
            const double ah = std::strtod(space + 1, &end);
            Lock lock;
            const int index = store.find_id(id);
            const auto error = index < 0                  ? Error::NotFound
                               : end == space + 1 || *end ? Error::InvalidCapacity
                                                          : set_capacity(size_t(index), ah);
            if (error != Error::None)
                std::printf("error %s\n", error_name(error));
            else
                std::puts("monitor_capacity saved");
        }
    } else if (std::strcmp(line, "monitor status") == 0) {
        JsonResponse json;
        snapshot(json, true);
        print_response("monitor_state ", json, "error monitor_unavailable");
    } else if (std::strncmp(line, "monitor interval ", 17) == 0) {
        char *end = nullptr;
        const auto minutes = std::strtoul(line + 17, &end, 10);
        if (end == line + 17 || *end || minutes > 60 || !mutex || storage_error)
            std::printf("error invalid_interval\n");
        else {
            Lock lock;
            const auto error = set_interval(unsigned(minutes));
            std::printf("monitor_settings %s\n", error == Error::None ? "saved" : error_name(error));
        }
    } else
        return false;
    std::fflush(stdout);
    return true;
}
} // namespace monitor_service
