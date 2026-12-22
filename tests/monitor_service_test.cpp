#include "monitor_fixture.hpp"
#include "monitor_registry_fixture.hpp"
#include <algorithm>
#include <cstdlib>
#include <unistd.h>

std::string serial_line(const char *command) {
    std::fflush(stdout);
    const int original = dup(fileno(stdout));
    auto *log = std::tmpfile();
    assert(original >= 0 && log && dup2(fileno(log), fileno(stdout)) >= 0);
    assert(monitor_service::command(command));
    std::fflush(stdout);
    assert(dup2(original, fileno(stdout)) >= 0);
    close(original);
    std::rewind(log);
    char line[4096];
    assert(std::fgets(line, sizeof(line), log) && std::strchr(line, '\n'));
    assert(std::fgetc(log) == EOF);
    std::fclose(log);
    return line;
}
void expect_serial(const char *command, const char *expected) {
    assert(serial_line(command) == expected);
}
void serial_responses() {
    auto parse = [](const char *command, const char *prefix) {
        const auto line = serial_line(command);
        assert(line.find(prefix) == 0);
        auto *root = cJSON_ParseWithOpts(line.c_str() + std::strlen(prefix), nullptr, true);
        assert(cJSON_IsObject(root));
        return root;
    };
    auto field = cJSON_GetObjectItemCaseSensitive;
    auto *capacities = parse("monitor capacities", "monitor_capacities ");
    auto *packs = field(capacities, "batteries");
    assert(cJSON_GetArraySize(packs) == 2);
    auto *first = cJSON_GetArrayItem(packs, 0);
    auto *second = cJSON_GetArrayItem(packs, 1);
    assert(!std::strcmp(field(first, "id")->valuestring, "020000000001-0"));
    assert(!std::strcmp(field(first, "name")->valuestring, "Fixture"));
    assert(cJSON_IsNull(field(first, "nominal_capacity_ah")));
    assert(!std::strcmp(field(first, "capacity_error")->valuestring, "invalid_saved_capacity_not_erased"));
    assert(field(second, "nominal_capacity_ah")->valuedouble == 50 && !field(second, "capacity_error"));
    cJSON_Delete(capacities);

    auto *status = parse("monitor status", "monitor_state ");
    assert(!field(status, "operations") && !field(status, "discovered"));
    packs = field(status, "batteries");
    assert(cJSON_GetArraySize(packs) == 2);
    first = cJSON_GetArrayItem(packs, 0);
    assert(!field(first, "id") && !field(first, "name") && !field(first, "analytics"));
    assert(field(first, "capacity_error") && cJSON_IsTrue(field(first, "has_sample")));
    assert(field(cJSON_GetArrayItem(packs, 1), "index")->valueint == 1);
    cJSON_Delete(status);

    cJSON_Hooks hooks{[](size_t) -> void * {
                          assert(locked);
                          return nullptr;
                      },
                      std::free};
    cJSON_InitHooks(&hooks);
    expect_serial("monitor capacities", "error out_of_memory\n");
    expect_serial("monitor status", "error monitor_unavailable\n");
    cJSON_InitHooks(nullptr);
}
cJSON *parsed_response(const char *id = nullptr) {
    JsonResponse json;
    if (id)
        assert(monitor_service::detail(id, json));
    else
        monitor_service::snapshot(json);
    std::string text;
    for (auto *p = json.first(); p; p = p->next)
        text.append(p->data, p->used);
    auto *result = cJSON_ParseWithOpts(text.c_str(), nullptr, true);
    assert(result);
    return result;
}
void storage_failures() {
    using monitor::Error;
    auto &store = monitor_service::store;
    const auto original = disk;
    disk.clear();
    for (auto *failure : {&nvs.init, &nvs.registry}) {
        *failure = ESP_FAIL;
        assert(!monitor_service::initialize());
        assert(!std::strcmp(monitor_service::storage_error, "registry_storage_unavailable"));
        assert(monitor_service::set_interval(1) == Error::RegistryUnavailable);
        *failure = ESP_OK;
    }
    nvs.registry = ESP_ERR_NVS_NOT_FOUND;
    assert(monitor_service::initialize() && store.config.count == 0 && store.interval_minutes == 5);
    nvs.registry = ESP_OK;
    disk["interval_min"] = {12, 0, 0, 0}; // Settings can exist before the first registration.
    assert(monitor_service::initialize() && store.config.count == 0 && store.interval_minutes == 12);

    disk = original;
    nvs.capacity = ESP_ERR_NVS_NOT_FOUND;
    assert(monitor_service::initialize() && store.runtime[0].nominal_ah == 100);
    nvs.capacity = ESP_FAIL;
    disk["interval_min"] = {1}; // Unreadable, not a valid one-minute setting.
    assert(monitor_service::initialize() && store.interval_minutes == 5 && monitor_service::interval_error);
    assert(store.runtime[0].nominal_ah == monitor::kUnavailableAh);
    nvs.registry = ESP_FAIL;
    assert(store.rename(0, "Changed", "") == Error::StorageFailed);
    assert(monitor_service::set_interval(5) == Error::SettingsStorageFailed);
    assert(monitor_service::set_capacity(0, 100) == Error::CapacityStorageFailed);
    nvs.registry = nvs.capacity = ESP_OK;
    assert(writes == 0 && commits == 0);

    // The mock applies sets immediately. A commit error must still prevent publication in RAM.
    store.schedule(5000);
    nvs.commit = ESP_FAIL;
    assert(store.rename(0, "Changed", "") == Error::StorageFailed);
    assert(!std::strcmp(store.config.entries[0].alias, "Fixture"));
    assert(monitor_service::set_interval(0) == Error::SettingsStorageFailed);
    assert(store.interval_minutes == 5 && monitor_service::interval_error);
    assert(store.pending(store.config.entries[0].address));
    assert(monitor_service::set_capacity(0, 100) == Error::CapacityStorageFailed);
    assert(store.runtime[0].nominal_ah == monitor::kUnavailableAh);
    assert(writes == 3 && commits == 3);
    nvs.commit = ESP_OK;

    // A repair must write even the fallback value. Subsequent equal settings skip the write.
    assert(monitor_service::set_interval(5) == Error::None && !monitor_service::interval_error);
    assert(monitor_service::set_interval(5) == Error::None);
    assert(disk.at("interval_min") == std::vector<uint8_t>({5, 0, 0, 0}));
    assert(monitor_service::set_capacity(0, 50.0006) == Error::None);
    assert(monitor_service::set_capacity(0, 50.0014) == Error::None);
    assert(disk.at("c020000000001-0") == std::vector<uint8_t>({0x51, 0xc3, 0, 0}));
    assert(writes == 5 && commits == 5 && !nvs.handle);
    disk = original;
}
void optional_settings(const monitor::Config &config, const battery::Result &good) {
    auto &store = monitor_service::store;
    constexpr auto key = "c020000000001-0";
    char id[18];
    monitor::identity(config.entries[0].address, id, sizeof(id));
    disk[key] = {0xe7, 0x03, 0, 0}; // 999 mAh
    disk["interval_min"] = {61, 0, 0, 0};
    const auto before = disk;
    const unsigned saved_writes = writes;
    assert(monitor_service::initialize() && store.interval_minutes == 5);
    assert(store.runtime[1].nominal_ah == 50); // A valid override after the bad entry still loads.
    auto reading = good;
    reading.sample.remaining_ah = 40;
    run_next(reading);
    run_next(reading);
    serial_responses();
    auto *state = parsed_response();
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(state, "available")));
    auto *monitoring = cJSON_GetObjectItemCaseSensitive(state, "monitoring");
    assert(cJSON_HasObjectItem(monitoring, "interval_error"));
    auto *batteries = cJSON_GetObjectItemCaseSensitive(state, "batteries");
    auto *first = cJSON_GetArrayItem(batteries, 0);
    auto *second = cJSON_GetArrayItem(batteries, 1);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(first, "has_sample")));
    assert(cJSON_HasObjectItem(first, "capacity_error"));
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(first, "estimate_hours")));
    assert(!cJSON_HasObjectItem(second, "capacity_error"));
    assert(cJSON_GetObjectItemCaseSensitive(second, "estimate_hours")->valuedouble == 2);
    cJSON_Delete(state);
    auto *details = parsed_response(id);
    auto *stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(stats, "nominal_capacity_ah")));
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")));
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(stats, "capacity_source")),
                        "unavailable"));
    cJSON_Delete(details);

    // A failed repair must leave the warnings and all persisted settings intact.
    writable = false;
    assert(monitor_service::set_interval(5) == monitor::Error::SettingsStorageFailed);
    assert(monitor_service::set_capacity(0, 100) == monitor::Error::CapacityStorageFailed);
    assert(monitor_service::interval_error && store.runtime[0].nominal_ah == monitor::kUnavailableAh);
    writable = true;
    assert(disk == before && writes == saved_writes);
    assert(monitor_service::set_interval(5) == monitor::Error::None && !monitor_service::interval_error);

    // Removing/re-adding an identity must neither leak the fault to another pack nor mask it.
    assert(store.remove(0) == monitor::Error::None && store.runtime[0].nominal_ah == 50);
    uint32_t scan_id, add_id;
    assert(store.scan(scan_id) == monitor::Error::None);
    battery::Result scan;
    scan.scan = true;
    scan.device_count = 1;
    scan.devices[0].address = config.entries[0].address;
    scan.devices[0].candidate = scan.devices[0].connectable = true;
    run_next(scan);
    assert(store.add(scan_id, config.entries[0], add_id) == monitor::Error::None);
    run_next(reading);
    assert(store.runtime[1].nominal_ah == monitor::kUnavailableAh);
    assert(disk[key] == before.at(key));

    // Time to empty depends only on remaining Ah and measured current.
    uint32_t refresh_id;
    assert(store.refresh(1, now, false, refresh_id) == monitor::Error::None);
    reading.sample.current_a = -5;
    run_next(reading);
    details = parsed_response(id);
    stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")->valuedouble == 8);
    cJSON_Delete(details);
    assert(store.refresh(1, now, false, refresh_id) == monitor::Error::None);
    run_next(good);
    char command[80];
    std::snprintf(command, sizeof(command), "monitor capacity %s 100", id);
    assert(monitor_service::command(command));
    details = parsed_response(id);
    assert(!cJSON_HasObjectItem(details, "capacity_error"));
    stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")->valuedouble == 5);
    cJSON_Delete(details);
    assert(monitor_service::initialize() && store.interval_minutes == 5 && !monitor_service::interval_error);
    assert(store.runtime[0].nominal_ah == 50 && store.runtime[1].nominal_ah == 100);

    // A read error is distinct from an absent key. A valid Off setting still applies.
    assert(monitor_service::set_interval(0) == monitor::Error::None);
    disk[key] = {0, 0, 0, 0, 0}; // Too large for the mock NVS uint32_t read.
    assert(monitor_service::initialize() && !monitor_service::interval_error && store.interval_minutes == 0);
    assert(store.runtime[0].nominal_ah == 50 && store.runtime[1].nominal_ah == monitor::kUnavailableAh);

    // Re-adding the valid pack must reload its override into the former warning slot.
    const auto prior_writes = writes;
    assert(monitor_service::remove("020000000002-0") == monitor::Error::None);
    assert(monitor_service::scan(scan_id) == monitor::Error::None);
    scan.devices[0].address = config.entries[1].address;
    run_next(scan);
    assert(monitor_service::register_battery(scan_id, config.entries[1], add_id) == monitor::Error::None);
    run_next(good);
    assert(store.find(config.entries[1].address) == 1 && store.runtime[1].nominal_ah == 50);
    assert(store.runtime[0].nominal_ah == monitor::kUnavailableAh && writes == prior_writes + 2);
}
void admission_race() {
    using battery_ble::Admission;
    auto &store = monitor_service::store;
    // The worker becomes busy after poll's initial check, before submission.
    battery_ble::admission = Admission::Busy;
    now = 5000;
    monitor_service::poll();
    const auto first = std::find_if(store.jobs.begin(), store.jobs.end(), [&store](const auto &item) {
        return item.scheduled && item.entry.address == store.config.entries[0].address;
    });
    assert(first != store.jobs.end());
    const auto &job = *first;
    const auto id = job.id;
    assert(id && job.scheduled && job.state == monitor::State::Queued && job.attempts == 0);
    assert(!busy && !callback && !store.runtime[0].cache.attempted_ms && !*job.error);
    battery_ble::admission = Admission::Accepted;
    battery::Result good;
    good.has_sample = true;
    run_next(good);
    assert(job.id == id && job.attempts == 1 && job.state == monitor::State::Done);
    run_next(good);

    for (auto rejection : {Admission::Unavailable, Admission::CleanupFault, Admission::QueueFull}) {
        battery_ble::admission = rejection;
        uint32_t refresh;
        assert(store.refresh(0, ++now, false, refresh) == monitor::Error::None);
        monitor_service::poll();
        const auto failed = std::find_if(store.jobs.begin(), store.jobs.end(),
                                         [refresh](const auto &item) { return item.id == refresh; });
        assert(refresh && failed != store.jobs.end());
        assert(failed->state == monitor::State::Error && failed->attempts == 1);
        assert(!busy && !*failed->retry_error && !std::strcmp(failed->error, admission_text(rejection)));
        assert(store.runtime[0].cache.valid && !std::strcmp(store.runtime[0].cache.error, failed->error));
    }
    battery_ble::admission = Admission::Accepted;
    callback = nullptr;
    now = 1000;
}
int main() {
    registry_compatibility();
    writes = commits = 0;
    monitor::Config config;
    config.count = 2;
    for (unsigned i = 0; i < 2; ++i) {
        config.entries[i].address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        std::strcpy(config.entries[i].alias, "Fixture");
    }
    const auto *bytes = reinterpret_cast<const uint8_t *>(&config);
    disk["config"] = {bytes, bytes + sizeof(config)};
    const auto registry = disk["config"];
    storage_failures();
    writes = commits = 0;
    assert(monitor_service::initialize());
    admission_race();
    assert(monitor_service::initialize() && monitor_service::store.interval_minutes == 5);
    auto *initial = parsed_response();
    assert(!cJSON_HasObjectItem(initial, "ble_cleanup_error"));
    cJSON_Delete(initial);
    cleanup_error = "disconnect_timeout";
    auto *recovered = parsed_response();
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(recovered, "ble_faulted")));
    assert(
        !std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(recovered, "ble_cleanup_error")),
                     "disconnect_timeout"));
    cJSON_Delete(recovered);
    cleanup_error = nullptr;
    assert(monitor_service::set_interval(61) == monitor::Error::InvalidInterval);
    assert(writes == 0 && disk["config"] == registry);
    expect_serial("monitor interval 61", "error invalid_interval\n");
    expect_serial("monitor interval 5", "monitor_settings saved\n");
    expect_serial("monitor capacity 020000000001-0 0", "error invalid_capacity\n");
    expect_serial("monitor capacity 020000000001-0 bad", "error invalid_capacity\n");
    expect_serial("monitor capacity 0200000000ff-0 bad", "error not_found\n");
    expect_serial("monitor capacity 0200000000ff-0 5", "error not_found\n");
    assert(monitor_service::set_interval(1) == monitor::Error::None && writes == 1);
    assert(monitor_service::set_interval(1) == monitor::Error::None &&
           writes == 1); // Unchanged settings do not wear flash.
    assert(monitor_service::initialize() && monitor_service::store.interval_minutes == 1);
    writable = false;
    assert(monitor_service::set_interval(0) == monitor::Error::SettingsStorageFailed);
    expect_serial("monitor interval 0", "monitor_settings settings_storage_failed\n");
    assert(monitor_service::store.interval_minutes == 1);
    writable = true;
    assert(monitor_service::set_interval(0) == monitor::Error::None);
    assert(monitor_service::initialize() && monitor_service::store.interval_minutes == 0);
    now = 5000;
    monitor_service::poll();
    assert(!busy);
    assert(monitor_service::set_interval(1) == monitor::Error::None);
    busy = true;
    monitor_service::poll();
    assert(!callback); // OTA/worker reservation suppresses scheduling.
    busy = false;
    monitor_service::poll();
    assert(busy && callback);
    battery::Result failed;
    failed.error = battery::Error::diagnostic("response_timeout_or_disconnect");
    now = 6000;
    busy = false;
    callback(failed, callback_context);
    monitor_service::poll();
    assert(busy); // Unavailable first battery does not stop the next one.
    battery::Result good;
    good.has_sample = true;
    good.sample.soc_pct = 75;
    good.sample.remaining_ah = 75;
    good.sample.current_a = 5;
    now = 7000;
    busy = false;
    callback(good, callback_context);
    auto *snapshot = parsed_response();
    const auto *first = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(snapshot, "batteries"), 0);
    const auto *second = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(snapshot, "batteries"), 1);
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(first, "last_check_result")),
                        "error"));
    assert(cJSON_GetObjectItemCaseSensitive(first, "next_check_in_ms")->valueint == 59000);
    assert(cJSON_GetObjectItemCaseSensitive(second, "next_check_in_ms")->valueint == 60000);
    assert(cJSON_GetObjectItemCaseSensitive(snapshot, "stale_after_ms")->valueint == 120000);
    assert(
        !cJSON_GetObjectItemCaseSensitive(second, "analytics")); // Never allocate history for overview cards.
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(first, "estimate_target")),
                        "none"));
    assert(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(first, "estimate_hours")));
    assert(!std::strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(second, "estimate_target")),
                        "full"));
    assert(cJSON_GetObjectItemCaseSensitive(second, "estimate_hours")->valuedouble == 5);
    cJSON_Delete(snapshot);
    char battery_id[18];
    monitor::identity(config.entries[1].address, battery_id, sizeof(battery_id));
    auto *details = parsed_response(battery_id);
    auto *stats = cJSON_GetObjectItemCaseSensitive(details, "analytics");
    assert(cJSON_GetObjectItemCaseSensitive(stats, "estimate_hours")->valuedouble == 5);
    assert(cJSON_GetObjectItemCaseSensitive(stats, "minimum_soc_pct")->valueint == 75);
    assert(cJSON_GetObjectItemCaseSensitive(stats, "minimum_unix_ms")->valuedouble == 1700000007000.0);
    assert(std::strlen(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(
               cJSON_GetObjectItemCaseSensitive(stats, "history"), "soc_hex"))) == 288);
    cJSON_Delete(details);
    now += 121000;
    snapshot = parsed_response();
    second = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(snapshot, "batteries"), 1);
    assert(cJSON_IsNull(
        cJSON_GetObjectItemCaseSensitive(second, "estimate_hours"))); // Stale readings cannot retain an ETA.
    cJSON_Delete(snapshot);
    char capacity_command[80];
    std::snprintf(capacity_command, sizeof(capacity_command), "monitor capacity %s 50", battery_id);
    expect_serial(capacity_command, "monitor_capacity saved\n");
    assert(monitor_service::store.runtime[1].nominal_ah == 50);
    writable = false;
    std::snprintf(capacity_command, sizeof(capacity_command), "monitor capacity %s 75", battery_id);
    expect_serial(capacity_command, "error capacity_storage_failed\n");
    assert(monitor_service::store.runtime[1].nominal_ah == 50);
    writable = true;
    const unsigned saved_writes = writes;
    assert(monitor_service::initialize() && !monitor_service::store.runtime[1].cache.valid &&
           writes == saved_writes);
    assert(monitor_service::store.runtime[1].nominal_ah == 50 &&
           monitor_service::store.runtime[1].analytics.minimum == analytics::kMissing);
    assert(disk["config"] == registry);
    optional_settings(config, good);
    disk["config"] = {1, 2, 3};
    assert(!monitor_service::initialize()); // A corrupt registry must still fail closed.
    assert(disk["config"].size() == 3);
    assert(writes == commits && !nvs.handle);
    std::puts(
        "PASS monitor service: settings validation, persistence and repair, registry isolation, Off, OTA reservation, background failures and diagnostics");
}
