// Real monitor, HTTP handlers and pinned cJSON. Only SDK, I/O and time are simulated.
#include "monitor_fixture.hpp"
#include "http_fixture.hpp"
#include "resource_metrics.hpp"
#include <chrono>
#include <cstdlib>
#include <fstream>

namespace {
struct Costs {
    size_t calls = 0, live = 0, peak = 0, largest = 0, fail_at = 0;
} costs;
struct alignas(std::max_align_t) Header {
    size_t size;
};
void *allocate(size_t size) {
    if (++costs.calls == costs.fail_at)
        return nullptr;
    auto *p = static_cast<Header *>(std::malloc(sizeof(Header) + size));
    assert(p);
    p->size = size;
    costs.live += size;
    costs.peak = std::max(costs.peak, costs.live);
    costs.largest = std::max(costs.largest, size);
    return p + 1;
}
void release(void *data) {
    if (!data)
        return;
    auto *p = static_cast<Header *>(data) - 1;
    assert(p->size <= costs.live);
    costs.live -= p->size;
    std::free(p);
}
Request request_api(const char *path, httpd_method_t method, size_t fail_at, int fail_chunk = 0) {
    Request request;
    request.before_send = [](const Request &r) {
        assert(!locked);
        if (r.status == "503 Service Unavailable")
            assert(costs.live == 0);
    };
    request.fail_chunk = fail_chunk;
    httpd_req_t raw{path, 0, &request};
    costs = {};
    costs.fail_at = fail_at;
    cJSON_Hooks hooks{allocate, release};
    cJSON_InitHooks(&hooks);
    assert(get_handler(method)(&raw) == (fail_chunk ? ESP_FAIL : ESP_OK));
    cJSON_InitHooks(nullptr);
    assert(costs.live == 0);
    return request;
}
Request get(const char *path, size_t fail_at = 0, int fail_chunk = 0) {
    return request_api(path, HTTP_GET, fail_at, fail_chunk);
}
void measure(const char *path) {
    auto response = get(path);
    assert(response.status == "200 OK");
    assert(!response.chunks || response.finished);
    assert(costs.peak <= 24 * 1024 && costs.largest <= 1024);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) {
        Request normal;
        httpd_req_t raw{path, 0, &normal};
        assert(get_handler(HTTP_GET)(&raw) == ESP_OK);
        assert(normal.response == response.response);
    }
    const auto us =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start)
            .count();
    std::printf("HTTP host %s bytes=%zu calls=%zu peak=%zu largest=%zu mean_us=%.1f\n", path,
                response.response.size(), costs.calls, costs.peak, costs.largest, us / 100.0);
}

battery::Result good() {
    battery::Result read;
    read.has_sample = true;
    read.sample.soc_pct = 73;
    read.sample.remaining_ah = 73.123;
    read.sample.current_a = -4.56;
    read.sample.voltage_v = 13.26;
    read.duration_ms = 2500;
    return read;
}
std::string post(const char *path, const char *body, const char *status = "202 Accepted") {
    Request request;
    request.body = body;
    request.before_send = [](const Request &) { assert(!locked); };
    httpd_req_t raw{path, request.body.size(), &request};
    assert(get_handler(HTTP_POST)(&raw) == ESP_OK);
    assert(request.status == status);
    return request.response;
}
void check_acknowledgement_failures() {
    const auto before = get("/api/state").response;
    const auto saved_writes = writes;
    auto fail_ack = [&](const char *path, const char *body = "{}") {
        Request request;
        request.body = body;
        request.before_send = [](const Request &) { assert(!locked && !costs.live); };
        httpd_req_t raw{path, request.body.size(), &request};
        // Allow parsing to succeed, then fail the first response block.
        cJSON_Hooks hooks{[](size_t n) -> void * {
                              assert(!locked);
                              return n == sizeof(JsonResponse::Block) ? nullptr : allocate(n);
                          },
                          release};
        cJSON_InitHooks(&hooks);
        assert(get_handler(HTTP_POST)(&raw) == ESP_OK);
        cJSON_InitHooks(nullptr);
        assert(request.status == "503 Service Unavailable");
        assert(request.response == R"({"error":"out_of_memory"})");
        assert(writes == saved_writes && get("/api/state").response == before);
    };
    fail_ack("/api/scan");
    fail_ack("/api/register",
             R"({"address":"02:00:00:00:00:02","address_type":0,"scan_generation":1,"name":"New"})");
    fail_ack("/api/settings", R"({"interval_minutes":0})");
    fail_ack("/api/refresh");
    fail_ack("/api/batteries/020000000001-0/refresh");
    fail_ack("/api/batteries/020000000001-0/rename", R"({"name":"Changed"})");
    fail_ack("/api/batteries/020000000001-0/remove");
}

// Feed the browser both real response shapes during a single pack's retry and recovery.
void check_read_sequence(const char *output) {
    std::ofstream file;
    if (output)
        file.open(output);
    auto snapshot = [&] {
        auto state = get("/api/state");
        auto detail = get("/api/batteries/020000000001-0");
        assert(state.status == "200 OK" && detail.status == "200 OK");
        if (output)
            file << R"({"state":)" << state.response << R"(,"detail":)" << detail.response << "}\n";
    };
    post("/api/settings", R"({"interval_minutes":5})");
    snapshot();
    post("/api/refresh", "{}");
    battery::Result failure;
    failure.error = battery::Error::connect_failed();
    run_next(failure);
    snapshot();
    now += 1000;
    run_next(failure);
    snapshot();
    post("/api/refresh", "{}");
    auto recovered = good();
    recovered.sample.soc_pct = 72;
    run_next(recovered);
    snapshot();
    if (output) {
        file.close();
        assert(file.good());
    }
}

void check_post_operations(const char *output) {
    auto &store = monitor_service::store;
    assert(post("/api/scan", "{}") == R"({"operation":1})");
    battery::Result scan;
    scan.scan = true;
    scan.device_count = 2;
    for (size_t i = 0; i < scan.device_count; ++i) {
        auto &device = scan.devices[i];
        device.address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        device.candidate = device.connectable = true;
    }
    run_next(scan);
    constexpr auto first =
        R"({"address":"02:00:00:00:00:01","address_type":0,"scan_generation":1,"name":"Original"})";
    assert(post("/api/register", first) == R"({"operation":2})");
    assert(store.config.count == 0);
    run_next(good());
    assert(store.config.count == 1);
    // One registered pack and a second candidate make all seven requests actionable.
    check_acknowledgement_failures();
    constexpr auto rename_new = "/api/batteries/020000000001-0/rename";
    assert(post(rename_new, R"({"name":"Pack","app_suffix":"123"})") == R"({"saved":true})");
    const auto &entry = store.config.entries[0];
    assert(!std::strcmp(entry.app_suffix, "123"));
    assert(post(rename_new, R"({"name":"Workshop"})") == R"({"saved":true})");
    assert(!std::strcmp(entry.alias, "Workshop") && !*entry.app_suffix);
    assert(post("/api/settings", R"({"interval_minutes":0})") == R"({"saved":true})");
    assert(store.interval_minutes == 0);
    assert(post("/api/refresh", R"({"only_stale":true})") == R"({"operations":[]})");
    assert(post("/api/refresh", R"({"only_stale":"true"})") == R"({"operations":[3]})");
    assert(post("/api/batteries/020000000001-0/refresh", "{}") == R"({"operation":3})");
    assert(post("/api/refresh", R"({"only_stale":true})") == R"({"operations":[3]})");
    run_next(good());
    check_read_sequence(output);
    assert(post("/api/batteries/020000000001-0/remove", "{}") == R"({"saved":true})");
    assert(store.config.count == 0);
    disk.clear();
}

void fill() {
    auto &store = monitor_service::store;
    monitor::Config config;
    config.count = config.entries.size();
    for (size_t i = 0; i < config.count; ++i) {
        auto &entry = config.entries[i];
        entry.address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        std::memset(entry.alias, '"', sizeof(entry.alias) - 1);
        std::memset(entry.app_suffix, '\\', sizeof(entry.app_suffix) - 1);
        std::memset(entry.advertised_name, '"', sizeof(entry.advertised_name) - 1);
    }
    assert(monitor::valid_config(config));
    const auto *bytes = reinterpret_cast<const uint8_t *>(&config);
    disk["config"] = {bytes, bytes + sizeof(config)};
    assert(monitor_service::initialize());
    uint32_t id;
    assert(store.scan(id) == monitor::Error::None);
    battery::Result scan;
    scan.scan = true;
    scan.device_count = scan.devices.size();
    for (size_t i = 0; i < scan.device_count; ++i) {
        auto &device = scan.devices[i];
        device.address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        device.candidate = device.connectable = true;
        device.rssi = -101;
        device.manufacturer = 65535;
        std::memset(device.name, '\\', sizeof(device.name) - 1);
    }
    run_next(scan);
    now = 259200000;
    for (int i = 0; i < 10; ++i)
        run_next(good());
    battery::Result failure;
    failure.duration_ms = 10000;
    for (int i = 0; i < 24; ++i) {
        assert(store.refresh(i % 10, now, false, id) == monitor::Error::None);
        failure.error = battery::Error::connect_failed();
        run_next(failure);
        now += 1000;
        failure.error = battery::Error::diagnostic("response_timeout_or_disconnect");
        run_next(failure);
    }
}

void check_failures(const char *path) {
    auto response = get(path);
    const size_t calls = costs.calls;
    assert(calls > 1 && response.finished);
    for (size_t i = 1; i <= calls; ++i) {
        const auto failed = get(path, i);
        assert(failed.status == "503 Service Unavailable");
        assert(failed.chunks == 0 && failed.response == R"({"error":"out_of_memory"})");
    }
    for (int i = 1; i <= response.chunks; ++i) {
        const auto failed = get(path, 0, i);
        assert(failed.chunks == i && !failed.finished);
    }
    assert(get(path).response == response.response);
}

const cJSON *field(const cJSON *parent, const char *name) {
    const auto *value = cJSON_GetObjectItemCaseSensitive(parent, name);
    assert(value);
    return value;
}
void check_diagnostics() {
    constexpr auto path = "/api/diagnostics";
    const auto saved_writes = writes;
    const auto failures = resource_metrics::state_failures.load();
    const auto before = get("/api/state").response;
    assert(before.find("heap_min") == std::string::npos);
    assert(get(path, 1).status == "503 Service Unavailable");
    assert(resource_metrics::state_failures == failures);
    const auto response = get(path);
    assert(response.status == "200 OK" && costs.calls == 1 && costs.peak == 1024 && !response.chunks);
    auto *root = cJSON_ParseWithOpts(response.response.c_str(), nullptr, true);
    assert(cJSON_GetArraySize(root) == 10);
    assert(!std::strcmp(field(root, "firmware")->valuestring, esp_app_get_description()->version));
    assert(field(root, "uptime_ms")->valuedouble == now);
    assert(!std::strcmp(field(root, "reset_cause")->valuestring, "software"));
    assert(field(root, "heap_free")->valueint == 60000);
    assert(field(root, "heap_min")->valueint == 2004);
    assert(field(root, "largest_free_block")->valueint == 32768);
    assert(field(root, "state_failures")->valuedouble == failures);
    assert(cJSON_IsTrue(field(root, "ble_synced")) && cJSON_IsFalse(field(root, "ble_busy")));
    assert(cJSON_IsFalse(field(root, "ble_faulted")));
    cJSON_Delete(root);
    cleanup_error = "disconnect_timeout";
    busy = true;
    measure(path);
    assert(costs.calls == 1);
    root = cJSON_Parse(get(path).response.c_str());
    assert(cJSON_IsTrue(field(root, "ble_busy")) && cJSON_IsFalse(field(root, "ble_faulted")));
    assert(!std::strcmp(field(root, "ble_cleanup_error")->valuestring, cleanup_error));
    cJSON_Delete(root);
    cleanup_error = nullptr;
    busy = false;
    assert(get("/api/state").response == before && writes == saved_writes);
}
void check_full() {
    auto response = get("/api/state");
    auto *root = cJSON_ParseWithOpts(response.response.c_str(), nullptr, true);
    const auto *packs = field(root, "batteries");
    const auto *jobs = field(root, "operations");
    const auto *devices = field(root, "discovered");
    assert(cJSON_GetArraySize(packs) == 10 && cJSON_GetArraySize(jobs) == 24 &&
           cJSON_GetArraySize(devices) == 32);
    for (int i = 0; i < 10; ++i) {
        const auto *pack = cJSON_GetArrayItem(packs, i);
        assert(field(pack, "name")->valuestring == std::string(48, '"'));
        assert(field(pack, "app_suffix")->valuestring == std::string(16, '\\'));
        assert(cJSON_IsTrue(field(pack, "has_sample")) && cJSON_IsTrue(field(pack, "stale")));
        assert(field(pack, "soc_pct")->valueint == 73 && cJSON_IsNull(field(pack, "estimate_hours")));
        assert(!std::strcmp(field(pack, "last_error")->valuestring, "response_timeout_or_disconnect"));
    }
    for (int i = 0; i < 24; ++i) {
        const auto *job = cJSON_GetArrayItem(jobs, i);
        assert(field(job, "attempts")->valueint == 2);
        assert(!std::strcmp(field(job, "retry_error")->valuestring, "connect_failed"));
        assert(!std::strcmp(field(job, "state")->valuestring, "error"));
    }
    for (int i = 0; i < 32; ++i) {
        const auto *device = cJSON_GetArrayItem(devices, i);
        assert(field(device, "name")->valuestring == std::string(39, '\\'));
        assert(bool(cJSON_IsTrue(field(device, "registered"))) == (i < 10));
    }
    cJSON_Delete(root);
    JsonResponse serial;
    monitor_service::snapshot(serial, true);
    std::string text;
    for (auto *p = serial.first(); p; p = p->next)
        text.append(p->data, p->used);
    root = cJSON_ParseWithOpts(text.c_str(), nullptr, true);
    assert(!cJSON_HasObjectItem(root, "operations") && !cJSON_HasObjectItem(root, "discovered"));
    const auto *last = cJSON_GetArrayItem(field(root, "batteries"), 9);
    assert(field(last, "index")->valueint == 9);
    assert(!cJSON_HasObjectItem(last, "name") && !cJSON_HasObjectItem(last, "id"));
    cJSON_Delete(root);
}

void check_refresh() {
    // An empty POST allocates its body first, then reserves the acknowledgement.
    const auto failed = request_api("/api/refresh", HTTP_POST, 2);
    assert(failed.status == "503 Service Unavailable");
    assert(failed.response == R"({"error":"out_of_memory"})");
    auto &store = monitor_service::store;
    for (const auto &entry : store.config.entries)
        assert(!store.pending(entry.address));
    const auto accepted = request_api("/api/refresh", HTTP_POST, 0);
    assert(accepted.status == "202 Accepted" && costs.calls == 2);
    auto *root = cJSON_ParseWithOpts(accepted.response.c_str(), nullptr, true);
    assert(cJSON_GetArraySize(field(root, "operations")) == 10);
    cJSON_Delete(root);
    for (const auto &entry : store.config.entries)
        assert(store.pending(entry.address));
}

void mixed_checks() {
    // Advance a virtual clock in one-second steps. Run real scheduling, retries,
    // callbacks and HTTP polling with three unavailable packs, then recover.
    auto &store = monitor_service::store;
    const auto start = now;
    std::array<uint64_t, monitor::kMaxBatteries> last_good_ms{};
    for (size_t i = 0; i < store.runtime.size(); ++i)
        last_good_ms[i] = store.runtime[i].cache.sampled_ms;
    const unsigned saved_writes = writes;
    unsigned attempts = 0, failures = 0, polls = 0;
    constexpr int hour = 3600;
    for (int second = 0; second < 72 * hour; ++second) {
        now = start + second * 1000;
        monitor_service::poll();
        if (second % 60 == 0) {
            ++polls;
            const auto state_response = get("/api/state");
            assert(state_response.status == "200 OK" && costs.peak <= 24 * 1024);
            auto *root = cJSON_ParseWithOpts(state_response.response.c_str(), nullptr, true);
            assert(bool(cJSON_IsTrue(field(root, "ble_busy"))) == busy);
            assert(cJSON_GetArraySize(field(root, "operations")) == 24);
            const auto *packs = field(root, "batteries");
            assert(cJSON_GetArraySize(packs) == 10);
            for (int i = 0; i < 10; ++i) {
                const auto *pack = cJSON_GetArrayItem(packs, i);
                assert(cJSON_IsTrue(field(pack, "has_sample")));
                if (second < 600)
                    continue;
                const bool outage = i < 3 && second < 71 * hour;
                if (outage) {
                    assert(!std::strcmp(field(pack, "last_error")->valuestring, "connect_failed"));
                    assert(cJSON_IsTrue(field(pack, "stale")) && cJSON_IsNull(field(pack, "estimate_hours")));
                    assert(field(pack, "soc_pct")->valueint == 73);
                    assert(field(pack, "age_ms")->valuedouble == now - last_good_ms[i]);
                } else if (second >= 71 * hour + 600 || i >= 3) {
                    assert(!std::strcmp(field(pack, "last_check_result")->valuestring, "ok"));
                    assert(field(pack, "soc_pct")->valueint == 65);
                    assert(cJSON_IsNumber(field(pack, "estimate_hours")));
                }
            }
            cJSON_Delete(root);
        }
        if (!busy)
            continue;
        ++attempts;
        const auto running = std::find_if(store.jobs.begin(), store.jobs.end(), [](const auto &job) {
            return job.state == monitor::State::Running;
        });
        assert(running != store.jobs.end());
        const int index = store.find(running->entry.address);
        assert(index >= 0);
        auto result = good();
        result.sample.soc_pct = 65;
        if (index < 3 && second < 71 * hour) {
            result.has_sample = false;
            result.error = battery::Error::connect_failed();
            if (running->attempts == 2)
                ++failures;
        }
        busy = false;
        callback(result, callback_context);
    }
    assert(writes == saved_writes && failures > 2400);
    for (const auto &pack : store.runtime)
        assert(pack.cache.valid && !*pack.cache.error);
    std::printf("HTTP virtual 72h polls=%u attempts=%u terminal_failures=%u\n", polls, attempts, failures);
}

void check_read_expiration() {
    // No scheduler ticks between the last good samples and these reads.
    now = 1000;
    assert(monitor_service::initialize());
    auto &store = monitor_service::store;
    for (size_t i = 0; i < 3; ++i) {
        uint32_t id;
        assert(store.refresh(i, now, false, id) == monitor::Error::None);
        run_next(good());
    }
    constexpr auto first = "/api/batteries/020000000001-0";
    auto check_detail = [&](bool expired) {
        const auto response = get(first);
        assert(response.status == "200 OK");
        auto *root = cJSON_Parse(response.response.c_str());
        const auto *stats = field(root, "analytics");
        assert(bool(cJSON_IsTrue(field(stats, "discharge_paused"))) == expired);
        assert(bool(cJSON_IsTrue(field(stats, "discharge_interrupted"))) == expired);
        assert(field(stats, "estimate_observations")->valueint == (expired ? 0 : 1));
        assert(!std::strcmp(field(stats, "estimate_target")->valuestring, expired ? "none" : "empty"));
        assert(cJSON_IsNull(field(stats, "estimate_hours"))); // Already stale at the gap limit.
        cJSON_Delete(root);
    };
    now += store.analytics_gap_ms();
    check_detail(false);
    ++now;
    JsonResponse serial;
    monitor_service::snapshot(serial, true);
    assert(serial.first() && !store.runtime[0].analytics.paused());
    check_detail(true);
    assert(store.runtime[0].analytics.paused() && !store.runtime[1].analytics.paused());
    // A failed response still updates expiration for the battery it visited.
    assert(get("/api/batteries/020000000002-0", 1).status == "503 Service Unavailable");
    assert(store.runtime[1].analytics.paused() && !store.runtime[2].analytics.paused());
    const auto state = get("/api/state");
    auto *root = cJSON_Parse(state.response.c_str());
    const auto *third = cJSON_GetArrayItem(field(root, "batteries"), 2);
    assert(store.runtime[2].analytics.paused() &&
           !std::strcmp(field(third, "estimate_target")->valuestring, "none"));
    assert(cJSON_IsTrue(field(third, "has_sample")) && cJSON_IsNull(field(third, "estimate_hours")));
    cJSON_Delete(root);
}

void check_post_errors() {
    // Reload the persisted fixture without the virtual run's jobs or discovery results.
    now = 1000; // Before the first automatic checks become due.
    assert(monitor_service::initialize());
    auto expect = [&](const char *path, const char *body, const char *status, const char *error) {
        assert(post(path, body, status) == std::string(R"({"error":")") + error + R"("})");
    };
    constexpr auto rename = "/api/batteries/020000000001-0/rename";
    constexpr auto remove = "/api/batteries/020000000001-0/remove";
    const unsigned before = writes;
    for (const char *body :
         {"{}", R"({"interval_minutes":-1})", R"({"interval_minutes":61})", R"({"interval_minutes":1.5})",
          R"({"interval_minutes":true})", R"({"interval_minutes":"5"})"})
        expect("/api/settings", body, "400 Bad Request", "invalid_interval");
    expect("/api/register", "{}", "400 Bad Request", "invalid_registration");
    expect("/api/register",
           R"({"address":"02:00:00:00:00:01","address_type":0,"scan_generation":4294967296,"name":"Pack"})",
           "400 Bad Request", "invalid_registration");
    expect("/api/register",
           R"({"address":"02:00:00:00:00:01","address_type":0,"scan_generation":1,"name":""})",
           "400 Bad Request", "invalid_registration");
    for (const char *body :
         {R"({"name":""})", R"({"name":"bad\nname"})", R"({"name":"Pack","app_suffix":null})",
          R"({"name":"Pack","app_suffix":"12345678901234567"})"})
        expect(rename, body, "400 Bad Request", "invalid_name");
    const auto long_name = R"({"name":")" + std::string(49, 'a') + R"("})";
    expect(rename, long_name.c_str(), "400 Bad Request", "invalid_name");
    expect("/api/batteries/missing/rename", R"({"name":""})", "404 Not Found", "not_found");
    expect("/api/batteries/missing/refresh", "{}", "404 Not Found", "not_found");
    assert(writes == before);
    expect("/api/register",
           R"({"address":"02:00:00:00:00:01","address_type":0,"scan_generation":1,"name":"Pack"})",
           "409 Conflict", "already_registered");
    constexpr auto extra =
        R"({"address":"02:00:00:00:00:0B","address_type":0,"scan_generation":1,"name":"Pack"})";
    expect("/api/register", extra, "409 Conflict", "scan_expired_scan_again");
    assert(request_api("/api/scan", HTTP_POST, 0).response == R"({"operation":1})");
    battery::Result scan;
    scan.scan = true;
    scan.device_count = 1;
    scan.devices[0].address.bytes = {2, 0, 0, 0, 0, 11};
    scan.devices[0].candidate = scan.devices[0].connectable = true;
    run_next(scan);
    expect("/api/register", extra, "409 Conflict", "registry_full");
    expect("/api/register",
           R"({"address":"02:00:00:00:00:0C","address_type":0,"scan_generation":1,"name":"Pack"})",
           "409 Conflict", "not_a_discovered_battery");

    writable = false;
    expect(rename, R"({"name":"Pack"})", "503 Service Unavailable", "storage_failed");
    expect(remove, "{}", "503 Service Unavailable", "storage_failed");
    expect("/api/settings", R"({"interval_minutes":0})", "503 Service Unavailable",
           "settings_storage_failed");
    writable = true;
    assert(request_api("/api/refresh", HTTP_POST, 0).status == "202 Accepted");
    expect(remove, "{}", "409 Conflict", "battery_busy");

    // Force exhaustion beyond what ordinary deduplication allows.
    for (auto &job : monitor_service::store.jobs) {
        job.kind = monitor::Kind::Refresh;
        job.state = monitor::State::Queued;
    }
    expect("/api/scan", "{}", "409 Conflict", "queue_full");

    disk["config"] = {1, 2, 3};
    assert(!monitor_service::initialize());
    expect("/api/scan", "{}", "503 Service Unavailable", "registry_unavailable");
    expect("/api/settings", "{}", "503 Service Unavailable", "registry_unavailable");
    expect("/api/unknown", "{}", "503 Service Unavailable", "registry_unavailable");
    expect("/api/settings", "[]", "400 Bad Request", "invalid_json");
}
} // namespace
int main(int argc, char **argv) {
    assert(web_server::initialize());
    assert(monitor_service::initialize());
    measure("/api/state");
    assert(resource_metrics::state_build_us.value == 0);
    check_post_operations(argc > 1 ? argv[1] : nullptr);
    fill();
    check_full();
    measure("/api/state");
    const auto state_blocks = costs.calls;
    check_failures("/api/state");
    assert(resource_metrics::state_failures == state_blocks);
    check_diagnostics();
    measure("/api/batteries/020000000001-0");
    check_failures("/api/batteries/020000000001-0");
    assert(resource_metrics::state_failures == state_blocks);
    assert(get("/api/batteries/missing").status == "404 Not Found");
    check_refresh();
    mixed_checks();
    check_read_expiration();
    check_post_errors();
    std::puts("PASS HTTP resources: 10 batteries, 24 operations, 32 candidates, OOM and send recovery");
}
