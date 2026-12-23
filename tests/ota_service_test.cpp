#define BATDOG_OTA_HOST_TEST
#include "../main/ota_service.cpp"
#include <cassert>
#include <map>
#include <string>
#include <vector>

namespace {
struct Request {
    std::map<std::string, std::string> headers;
    std::vector<uint8_t> body;
    size_t offset = 0, chunk = 1024;
    int reads = 0;
    std::string status;
};
int64_t clock_us = 10000000;
bool reserved = false, selected = false, aborted = false, confirmed = false, rolled_back = false;
int begin_count = 0, end_result = 0, write_result = 0, restarts = 0;
esp_ota_img_states_t boot_state = ESP_OTA_IMG_VALID;
bool state_missing = false;
bool synced = true, faulted = false;
bool station = true, state_read_failed = false;
std::vector<uint8_t> written;
const esp_partition_t current{0x1e0000, "ota_0"}, next{0x1e0000, "ota_1"};
Request &req(httpd_req_t *r) {
    return *static_cast<Request *>(r->test);
}
void reset() {
    clock_us = 10000000;
    synced = true;
    faulted = false;
    station = true;
    state_read_failed = false;
    ota_service::server = reinterpret_cast<void *>(1);
    ota_service::boot_check = ota_service::BootCheck::Waiting;
    reserved = selected = aborted = confirmed = rolled_back = false;
    begin_count = 0;
    end_result = write_result = 0;
    boot_state = ESP_OTA_IMG_VALID;
    state_missing = false;
    written.clear();
    ota_service::failures = 0;
    ota_service::auth_after = 0;
    ota_service::reboot_at = 0;
    ota_service::updating = false;
    ota_service::restart_required = false;
    restarts = 0;
}
Request valid() {
    Request r;
    r.body.resize(1500);
    r.body[0] = 0xe9;
    r.body[1] = 6;
    r.body[23] = 1;
    r.body[32] = 0x32;
    r.body[33] = 0x54;
    r.body[34] = 0xcd;
    r.body[35] = 0xab;
    std::memcpy(r.body.data() + 48, "0.4.0", 6);
    std::memcpy(r.body.data() + 80, "batdog", 7);
    uint8_t token[32]{};
    char text[65];
    ota_service::hex(token, 32, text);
    r.headers["Authorization"] = std::string("Bearer ") + text;
    mbedtls_sha256(token, 32, ota_service::active.data() + 20, 0);
    uint8_t digest[32];
    mbedtls_sha256(r.body.data(), r.body.size(), digest, 0);
    ota_service::hex(digest, 32, text);
    r.headers["X-Batdog-SHA256"] = text;
    r.headers["Content-Type"] = "application/octet-stream";
    return r;
}
void run(Request &r, size_t total = 0) {
    httpd_req_t request{total ? total : r.body.size(), &r};
    ota_service::upload(&request);
}
} // namespace
namespace battery_ble {
bool is_synced() {
    return synced;
}
bool is_faulted() {
    return faulted;
}
bool reserve_maintenance() {
    if (reserved)
        return false;
    reserved = true;
    return true;
}
void release_maintenance() {
    reserved = false;
}
} // namespace battery_ble
namespace wifi_network {
bool station_started() {
    return station;
}
void clear_buffer(void *p, unsigned n) {
    std::memset(p, 0, n);
}
} // namespace wifi_network
esp_err_t nvs_open(const char *, int, nvs_handle_t *) {
    return ESP_ERR_NVS_NOT_FOUND;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *, size_t *) {
    return ESP_FAIL;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *, size_t) {
    return ESP_OK;
}
esp_err_t nvs_erase_key(nvs_handle_t, const char *) {
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t) {
    return ESP_OK;
}
void nvs_close(nvs_handle_t) {
}
void esp_fill_random(void *p, size_t n) {
    std::memset(p, 1, n);
}
int64_t esp_timer_get_time() {
    return clock_us;
}
uint32_t esp_get_free_heap_size() {
    return 90000;
}
uint32_t esp_get_minimum_free_heap_size() {
    return 80000;
}
size_t heap_caps_get_largest_free_block(int) {
    return 60000;
}
int esp_reset_reason() {
    return 1;
}
void esp_restart() {
    ++restarts;
}
const esp_app_desc_t *esp_app_get_description() {
    static esp_app_desc_t d{"0.4.0"};
    return &d;
}
const esp_partition_t *esp_ota_get_running_partition() {
    return &current;
}
const esp_partition_t *esp_ota_get_next_update_partition(const void *) {
    return &next;
}
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *out) {
    if (state_read_failed)
        return ESP_FAIL;
    *out = boot_state;
    return state_missing ? ESP_ERR_NOT_FOUND : ESP_OK;
}
esp_err_t esp_partition_get_sha256(const esp_partition_t *, uint8_t *out) {
    std::memset(out, 0, 32);
    return ESP_OK;
}
esp_err_t esp_ota_begin(const esp_partition_t *p, size_t, esp_ota_handle_t *h) {
    assert(p == &next);
    ++begin_count;
    *h = 1;
    return ESP_OK;
}
esp_err_t esp_ota_write(esp_ota_handle_t, const void *p, size_t n) {
    auto *b = static_cast<const uint8_t *>(p);
    written.insert(written.end(), b, b + n);
    return write_result;
}
esp_err_t esp_ota_abort(esp_ota_handle_t) {
    aborted = true;
    return ESP_OK;
}
esp_err_t esp_ota_end(esp_ota_handle_t) {
    return end_result;
}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t *) {
    selected = true;
    return ESP_OK;
}
esp_err_t esp_ota_mark_app_valid_cancel_rollback() {
    confirmed = true;
    return ESP_OK;
}
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot() {
    rolled_back = true;
    return ESP_OK;
}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *key, char *out, size_t n) {
    auto it = req(r).headers.find(key);
    if (it == req(r).headers.end() || it->second.size() >= n)
        return ESP_FAIL;
    std::strcpy(out, it->second.c_str());
    return ESP_OK;
}
int httpd_req_recv(httpd_req_t *r, char *out, size_t n) {
    auto &q = req(r);
    ++q.reads;
    n = std::min({n, q.chunk, q.body.size() - q.offset});
    if (!n)
        return -1;
    std::memcpy(out, q.body.data() + q.offset, n);
    q.offset += n;
    return int(n);
}
esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *s) {
    req(r).status = s;
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *) {
    return ESP_OK;
}
esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *, const char *) {
    return ESP_OK;
}
esp_err_t httpd_resp_sendstr(httpd_req_t *, const char *) {
    return ESP_OK;
}
esp_err_t httpd_ssl_start(httpd_handle_t *p, httpd_ssl_config_t *) {
    *p = reinterpret_cast<void *>(1);
    return ESP_OK;
}
esp_err_t httpd_ssl_stop(httpd_handle_t) {
    return ESP_OK;
}
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *) {
    return ESP_OK;
}

void test_dashboard_restart() {
    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    assert(!std::strcmp(ota_service::request_restart(), "boot_unconfirmed"));
    assert(!reserved && !ota_service::maintenance());
    reset();
    state_read_failed = true;
    assert(!std::strcmp(ota_service::request_restart(), "boot_unconfirmed"));
    assert(!reserved && !ota_service::maintenance());
    reset();
    reserved = true;
    assert(!std::strcmp(ota_service::request_restart(), "ble_busy"));
    assert(reserved && !ota_service::maintenance());
    ota_service::updating = true;
    assert(!std::strcmp(ota_service::request_restart(), "restart_pending"));
    assert(!ota_service::reboot_at && reserved);

    reset();
    faulted = true; // Idle but cleanup could not be confirmed.
    assert(!ota_service::request_restart());
    assert(reserved && ota_service::maintenance() && !ota_service::updating);
    clock_us += 999999;
    ota_service::poll(true);
    assert(!restarts);
    assert(!std::strcmp(ota_service::request_restart(), "restart_pending"));
    auto r = valid();
    run(r);
    assert(r.status == "409 Conflict" && !r.reads && !begin_count && reserved);
    ++clock_us;
    ota_service::poll(true);
    assert(restarts == 1 && !selected && !rolled_back);
    reset();
}

int main() {
    test_dashboard_restart();
    char json[ota_service::kDiagnosticSize];
    resource_metrics::http.value = 1024;
    resource_metrics::https.value = 2345;
    resource_metrics::main_task.value = 3210;
    ota_service::diagnostic(json, sizeof(json));
    assert(std::strstr(json, R"("board":"ttgo-t8","image_digest":)"));
    assert(std::strstr(json, R"("partition":"ota_0","boot_confirmed":true,)"));
    assert(std::strstr(
        json, R"("http_stack_min":1024,"https_stack_min":2345,"ble_stack_min":null,"main_stack_min":3210,)"));
    assert(std::strstr(
        json,
        R"("state_heap_min":null,"state_block_min":null,"state_build_max_us":null,"state_failures":0})"));
    resource_metrics::state_built(false, 200);
    resource_metrics::state_built(true, 150);
    resource_metrics::state_built(true, 140);
    resource_metrics::state_heap.minimum(14000);
    resource_metrics::state_heap.minimum(23000);
    resource_metrics::state_block.minimum(8192);
    resource_metrics::ble.value = 0;
    ota_service::diagnostic(json, sizeof(json));
    assert(std::strstr(json, R"("ble_stack_min":0,)"));
    assert(std::strstr(
        json,
        R"("state_heap_min":14000,"state_block_min":8192,"state_build_max_us":150,"state_failures":1})"));

    for (size_t chunk : {size_t(1), size_t(137), size_t(288), size_t(1024)}) {
        reset();
        auto r = valid();
        r.chunk = chunk;
        run(r);
        assert(r.status == "202 Accepted" && written == r.body && selected && reserved && !aborted);
        assert(!std::strcmp(ota_service::request_restart(), "restart_pending"));
    }
    reset();
    auto r = valid();
    r.headers.erase("Authorization");
    run(r);
    assert(r.status == "401 Unauthorized" && !r.reads && !begin_count);
    reset();
    r = valid();
    run(r, ota_policy::kSlotSize + 1);
    assert(!r.reads && !begin_count);
    reset();
    r = valid();
    r.headers["Content-Type"] = "text/plain";
    run(r);
    assert(!r.reads && !begin_count);
    reset();
    r = valid();
    reserved = true;
    run(r);
    assert(r.status == "409 Conflict" && !r.reads);
    reset();
    r = valid();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    run(r);
    assert(!r.reads && !begin_count);
    reset();
    r = valid();
    r.body[80] = 'x';
    run(r);
    assert(!begin_count && !reserved && !selected);
    reset();
    r = valid();
    r.headers["X-Batdog-SHA256"] = std::string(64, 'f');
    run(r);
    assert(aborted && !selected && !reserved);
    reset();
    r = valid();
    r.body.resize(600);
    run(r, 1500);
    assert(aborted && !selected && !reserved);
    reset();
    r = valid();
    write_result = ESP_FAIL;
    run(r);
    assert(aborted && !selected && !reserved);
    reset();
    r = valid();
    end_result = ESP_FAIL;
    run(r);
    assert(!selected && !reserved);
    reset();
    state_missing = true;
    station = false;
    ota_service::server = nullptr;
    ota_service::poll(true);
    assert(selected && confirmed); // First USB boot before Wi-Fi or OTA enrollment.

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    ota_service::server = nullptr;
    ota_service::poll(true);
    assert(rolled_back && !confirmed);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    station = false;
    ota_service::poll(true);
    assert(!rolled_back && !confirmed);
    station = true;
    ota_service::poll(true);
    assert(confirmed && !rolled_back);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    station = false;
    clock_us = 15'000'000;
    ota_service::poll(true);
    assert(rolled_back && !confirmed);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    state_read_failed = true;
    ota_service::poll(true);
    assert(!confirmed && !rolled_back);
    state_read_failed = false;
    ota_service::poll(true);
    assert(confirmed && !rolled_back);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    state_read_failed = true;
    station = false;
    clock_us = 15'000'000;
    ota_service::poll(true);
    assert(!confirmed && !rolled_back);
    state_read_failed = false;
    station = true;
    clock_us = 16'000'000;
    ota_service::poll(true);
    assert(rolled_back && !confirmed);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    state_read_failed = true;
    synced = false;
    clock_us = 15'000'000;
    ota_service::poll(true);
    assert(!confirmed && !rolled_back);
    state_read_failed = false;
    synced = true;
    clock_us = 16'000'000;
    ota_service::poll(true);
    assert(rolled_back && !confirmed);
    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    ota_service::poll(false);
    assert(rolled_back && !confirmed);
    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    clock_us = 4'999'999;
    ota_service::poll(true);
    assert(!confirmed && !rolled_back);
    synced = false;
    for (auto now : {5'000'000, 14'999'999}) {
        clock_us = now;
        ota_service::poll(true);
        assert(!confirmed && !rolled_back);
    }
    synced = true;
    ota_service::poll(true);
    assert(confirmed && !rolled_back);
    synced = false;
    clock_us = 16'000'000;
    ota_service::poll(true);
    assert(!rolled_back);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    faulted = true;
    ota_service::poll(true);
    assert(rolled_back && !confirmed);

    reset();
    boot_state = ESP_OTA_IMG_PENDING_VERIFY;
    synced = false;
    clock_us = 15'000'000;
    ota_service::poll(true);
    assert(rolled_back && !confirmed);
    synced = true;
    ota_service::poll(true);
    assert(!confirmed);

    reset();
    synced = false;
    clock_us = 15'000'000;
    ota_service::poll(true);
    assert(!rolled_back && !confirmed && !selected);
    reset();
    state_missing = true;
    synced = false;
    ota_service::poll(true);
    assert(!selected && !confirmed && !rolled_back);
    std::puts(
        "PASS actual OTA handlers: auth-before-read, bounded fragmented stream, inactive slot, BLE exclusion, hash/truncation/write/end failure, boot confirmation and rollback");
}
