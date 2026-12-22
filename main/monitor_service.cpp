#include "monitor_service.hpp"
#include "json_response.hpp"
#include "monitor_storage.hpp"
#include "battery_ble.hpp"
#include "monitor_json.hpp"
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#ifdef BATDOG_MONITOR_HOST_TEST
#include "monitor_test_sdk.hpp"
#else
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#endif

namespace monitor_service {
using monitor::Error;
namespace {
monitor::Store store;
SemaphoreHandle_t mutex = nullptr;
const char *storage_error = "not_initialized";
bool interval_error = false;
constexpr char kTag[] = "monitor";
uint64_t now_ms() {
    return esp_timer_get_time() / 1000;
}
struct Lock {
    Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(mutex); }
};
void load_capacity(size_t index) {
    auto &nominal_ah = store.runtime[index].nominal_ah;
    if (monitor_storage::load_capacity(store.config.entries[index].address, nominal_ah))
        return;
    nominal_ah = monitor::kUnavailableAh;
    ESP_LOGE(kTag, "Saved nominal capacity unavailable for battery %u; time to full disabled",
             unsigned(index));
}
Error set_capacity(size_t index, double ah) {
    if (!std::isfinite(ah) || ah < 1 || ah > 1000)
        return Error::InvalidCapacity;
    const uint32_t mah = uint32_t(std::lround(ah * 1000));
    auto &nominal_ah = store.runtime[index].nominal_ah;
    if (nominal_ah == mah / 1000.0)
        return Error::None;
    if (!monitor_storage::save_capacity(store.config.entries[index].address, mah))
        return Error::CapacityStorageFailed;
    nominal_ah = mah / 1000.0;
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
} // namespace

bool initialize() {
    interval_error = false;
    mutex = xSemaphoreCreateMutex();
    if (!mutex)
        return false;
    monitor::Config config;
    store.initialize(config, monitor_storage::save_registry, nullptr);
    uint32_t interval = store.interval_minutes;
    using monitor_storage::Registry;
    switch (monitor_storage::load_registry(config, interval, interval_error)) {
        case Registry::Unavailable:
            storage_error = "registry_storage_unavailable";
            return false;
        case Registry::Invalid:
            storage_error = "invalid_saved_registry_not_erased";
            return false;
        case Registry::MissingNamespace:
            storage_error = nullptr;
            return true;
        case Registry::Loaded:
            store.initialize(config, monitor_storage::save_registry, nullptr);
            break;
        case Registry::MissingConfig:
            break;
    }
    if (!interval_error && interval != store.interval_minutes)
        interval_error = !store.set_interval(interval);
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
    if (!registry_available())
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
    monitor_json::snapshot(json, store, serial, storage_error, interval_error);
}
bool detail(const char *id, JsonResponse &json) {
    if (!mutex)
        return false;
    Lock lock;
    const int index = store.find_id(id);
    if (index < 0)
        return false;
    monitor_json::detail(json, store, index);
    return true;
}
bool registry_available() {
    return mutex && !storage_error;
}
Error set_interval(unsigned minutes) {
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    if (minutes > 60)
        return Error::InvalidInterval;
    if (!interval_error && minutes == store.interval_minutes)
        return Error::None;
    if (!monitor_storage::save_interval(minutes))
        return Error::SettingsStorageFailed;
    interval_error = false;
    store.set_interval(minutes);
    ESP_LOGI(kTag, "Monitoring interval saved: %u minutes (0=off)", minutes);
    return Error::None;
}
Error scan(uint32_t &job_id) {
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    return store.scan(job_id);
}
Error register_battery(uint32_t generation, const monitor::Entry &entry, uint32_t &job_id) {
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    return store.add(generation, entry, job_id);
}
Error refresh(const char *id, uint32_t &job_id) {
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    const int index = store.find_id(id);
    return index < 0 ? Error::NotFound : store.refresh(index, now_ms(), false, job_id);
}
Error rename(const char *id, const char *name, const char *suffix) {
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    const int index = store.find_id(id);
    return index < 0 ? Error::NotFound : store.rename(index, name, suffix);
}
Error remove(const char *id) {
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    const int index = store.find_id(id);
    return index < 0 ? Error::NotFound : store.remove(index);
}
Error refresh_all(bool only_stale, RefreshJobs &jobs) {
    jobs.count = 0;
    if (!registry_available())
        return Error::RegistryUnavailable;
    Lock lock;
    for (size_t i = 0; i < store.config.count; ++i) {
        uint32_t id = 0;
        const auto error = store.refresh(i, now_ms(), only_stale, id);
        if (error != Error::None)
            return error;
        if (id)
            jobs.ids[jobs.count++] = id;
    }
    return Error::None;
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
        if (!registry_available()) {
            std::puts("error monitor_unavailable");
            std::fflush(stdout);
            return true;
        }
        JsonResponse json;
        {
            Lock lock;
            monitor_json::capacities(json, store);
        }
        print_response("monitor_capacities ", json, "error out_of_memory");
    } else if (std::strncmp(line, "monitor capacity ", 17) == 0) {
        char id[18]{};
        const char *space = std::strchr(line + 17, ' ');
        if (!space || space - (line + 17) >= int(sizeof(id)) || !registry_available())
            std::puts("error invalid_capacity");
        else {
            std::memcpy(id, line + 17, space - (line + 17));
            char *end = nullptr;
            const double ah = std::strtod(space + 1, &end);
            Error error;
            {
                Lock lock;
                const int index = store.find_id(id);
                if (index < 0)
                    error = Error::NotFound;
                else if (end == space + 1 || *end)
                    error = Error::InvalidCapacity;
                else
                    error = set_capacity(size_t(index), ah);
            }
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
        if (end == line + 17 || *end || minutes > 60 || !registry_available())
            std::printf("error invalid_interval\n");
        else {
            const auto error = set_interval(unsigned(minutes));
            std::printf("monitor_settings %s\n", error == Error::None ? "saved" : error_name(error));
        }
    } else
        return false;
    std::fflush(stdout);
    return true;
}
} // namespace monitor_service
