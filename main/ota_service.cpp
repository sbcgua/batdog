#include "resource_metrics.hpp"
#include "ota_service.hpp"
#include "ota_policy.hpp"
#include "battery_ble.hpp"
#include "board.hpp"
#include "wifi_network.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#ifdef BATDOG_OTA_HOST_TEST
#include "ota_test_sdk.hpp"
#else
#include "esp_app_desc.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "mbedtls/base64.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include "mbedtls/x509_crt.h"
#include "nvs.h"
#endif

namespace ota_service {
namespace {
using Identity = std::array<uint8_t, ota_policy::kIdentitySize>;
Identity active{}, staged{};
httpd_handle_t server = nullptr;
bool available = false, configured = false;
std::atomic<bool> restart_required{false};
std::atomic<bool> updating{false};
std::atomic<int64_t> reboot_at{0};
char setup_token[13]{};
size_t staged_size = 0;
int64_t setup_deadline = 0;
unsigned failures = 0;
int64_t auth_after = 0;
enum class BootCheck { Waiting, Failed, Finished };
BootCheck boot_check = BootCheck::Waiting;
constexpr int64_t kEarliestConfirmationUs = 5'000'000;
constexpr int64_t kStartupDeadlineUs = 15'000'000;
constexpr char kTag[] = "ota";

void clear_setup() {
    wifi_network::clear_buffer(staged.data(), staged.size());
    setup_token[0] = 0;
    staged_size = 0;
    setup_deadline = 0;
}
esp_err_t storage(Identity &value, bool write) {
    nvs_handle_t h;
    esp_err_t e = nvs_open("batdog_ota", write ? NVS_READWRITE : NVS_READONLY, &h);
    if (e != ESP_OK)
        return e;
    size_t size = value.size();
    e = write ? nvs_set_blob(h, "identity", value.data(), value.size())
              : nvs_get_blob(h, "identity", value.data(), &size);
    if (write && e == ESP_OK)
        e = nvs_commit(h);
    nvs_close(h);
    return e == ESP_OK && size != value.size() ? ESP_ERR_INVALID_SIZE : e;
}
int rng(void *, unsigned char *out, size_t n) {
    esp_fill_random(out, n);
    return 0;
}
bool valid_identity(const Identity &value) {
    if (!ota_policy::identity(value.data(), value.size()))
        return false;
    mbedtls_x509_crt cert;
    mbedtls_x509_crt_init(&cert);
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    bool valid =
        mbedtls_x509_crt_parse_der(&cert, value.data() + 56, ota_policy::little16(value.data() + 52)) == 0 &&
        mbedtls_pk_parse_key(&key, value.data() + 56 + ota_policy::kCertMax,
                             ota_policy::little16(value.data() + 54), nullptr, 0, rng, nullptr) == 0 &&
        mbedtls_pk_check_pair(&cert.pk, &key, rng, nullptr) == 0;
    mbedtls_pk_free(&key);
    mbedtls_x509_crt_free(&cert);
    return valid;
}
void hex(const uint8_t *bytes, size_t n, char *out) {
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out[i * 2] = digits[bytes[i] >> 4];
        out[i * 2 + 1] = digits[bytes[i] & 15];
    }
    out[n * 2] = 0;
}
int digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
bool unhex(const char *in, uint8_t *out, size_t n) {
    if (std::strlen(in) != n * 2)
        return false;
    for (size_t i = 0; i < n; ++i) {
        int a = digit(in[2 * i]), b = digit(in[2 * i + 1]);
        if (a < 0 || b < 0)
            return false;
        out[i] = (a << 4) | b;
    }
    return true;
}
esp_err_t respond(httpd_req_t *r, const char *status, const char *json, bool close = false) {
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "Connection", "close");
    const auto e = httpd_resp_sendstr(r, json);
    // Do not drain unauthorized/unbounded uploads or reuse their connection.
    return close ? ESP_FAIL : e;
}
bool authorized(httpd_req_t *r) {
    const int64_t now = esp_timer_get_time();
    if (now < auth_after) {
        respond(r, "429 Too Many Requests", "{\"error\":\"try_later\"}", true);
        return false;
    }
    char header[80]{};
    uint8_t token[32]{}, digest[32]{};
    bool valid = httpd_req_get_hdr_value_str(r, "Authorization", header, sizeof(header)) == ESP_OK &&
                 std::strncmp(header, "Bearer ", 7) == 0 && unhex(header + 7, token, sizeof(token));
    if (valid)
        valid = mbedtls_sha256(token, sizeof(token), digest, 0) == 0 &&
                ota_policy::equal(digest, active.data() + 20, 32);
    wifi_network::clear_buffer(header, sizeof(header));
    wifi_network::clear_buffer(token, sizeof(token));
    wifi_network::clear_buffer(digest, sizeof(digest));
    if (!valid) {
        auth_after = now + (++failures >= 5 ? 30000000 : 1000000);
        respond(r, "401 Unauthorized", "{\"error\":\"unauthorized\"}", true);
        return false;
    }
    failures = 0;
    auth_after = 0;
    return true;
}
constexpr size_t kDiagnosticSize = 768;
void diagnostic(char *out, size_t size) {
    const auto *p = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(p, &state);
    uint8_t digest[32]{};
    char hash[65];
    esp_partition_get_sha256(p, digest);
    hex(digest, 32, hash);
    const auto *app = esp_app_get_description();
    char http[12], https[12], ble[12], main_task[12], heap[12], block[12], build[12];
    std::snprintf(
        out, size,
        "{\"firmware\":\"%s\",\"board\":\"%s\",\"image_digest\":\"%s\",\"partition\":\"%s\","
        "\"boot_confirmed\":%s,\"configured\":%s,\"https_ready\":%s,\"restart_required\":%s,"
        "\"updating\":%s,\"reboot_pending\":%s,\"uptime_ms\":%" PRId64 ",\"heap_free\":%" PRIu32 ","
        "\"heap_min\":%" PRIu32 ",\"largest_free_block\":%u,\"reset_reason\":%d,"
        "\"http_stack_min\":%s,\"https_stack_min\":%s,\"ble_stack_min\":%s,\"main_stack_min\":%s,"
        "\"state_heap_min\":%s,\"state_block_min\":%s,\"state_build_max_us\":%s,\"state_failures\":%u}",
        app->version, board::kName, hash, p->label, state == ESP_OTA_IMG_VALID ? "true" : "false",
        configured ? "true" : "false", server ? "true" : "false", restart_required ? "true" : "false",
        updating ? "true" : "false", reboot_at ? "true" : "false", esp_timer_get_time() / 1000,
        esp_get_free_heap_size(), esp_get_minimum_free_heap_size(),
        unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)), int(esp_reset_reason()),
        resource_metrics::http.format(http), resource_metrics::https.format(https),
        resource_metrics::ble.format(ble), resource_metrics::main_task.format(main_task),
        resource_metrics::state_heap.format(heap), resource_metrics::state_block.format(block),
        resource_metrics::state_build_us.format(build), resource_metrics::state_failures.load());
}
esp_err_t status_handler(httpd_req_t *r) {
    if (!authorized(r))
        return ESP_FAIL;
    resource_metrics::https.sample();
    char json[kDiagnosticSize];
    diagnostic(json, sizeof(json));
    return respond(r, "200 OK", json);
}
bool boot_confirmed() {
    esp_ota_img_states_t current_state = ESP_OTA_IMG_UNDEFINED;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &current_state) == ESP_OK &&
           current_state == ESP_OTA_IMG_VALID;
}
esp_err_t upload(httpd_req_t *r) {
    if (!authorized(r))
        return ESP_FAIL;
    if (!boot_confirmed())
        return respond(r, "409 Conflict", "{\"error\":\"boot_unconfirmed\"}", true);
    if (updating || reboot_at || restart_required)
        return respond(r, "409 Conflict", "{\"error\":\"restart_pending\"}", true);
    if (r->content_len < ota_policy::kPrefixSize + 32 || r->content_len > ota_policy::kSlotSize)
        return respond(r, "413 Content Too Large", "{\"error\":\"image_size\"}", true);
    char content[40]{}, hash_header[65]{};
    uint8_t expected[32]{};
    if (httpd_req_get_hdr_value_str(r, "Content-Type", content, sizeof(content)) != ESP_OK ||
        std::strcmp(content, "application/octet-stream") ||
        httpd_req_get_hdr_value_str(r, "X-Batdog-SHA256", hash_header, sizeof(hash_header)) != ESP_OK ||
        !unhex(hash_header, expected, sizeof(expected)))
        return respond(r, "400 Bad Request", "{\"error\":\"upload_headers\"}", true);
    if (!battery_ble::reserve_maintenance())
        return respond(r, "409 Conflict", "{\"error\":\"ble_busy\"}", true);
    updating = true;
    struct Guard {
        ~Guard() {
            updating = false;
            if (!reboot_at)
                battery_ble::release_maintenance();
        }
    } guard;
    const auto *target = esp_ota_get_next_update_partition(nullptr);
    if (!target || r->content_len > target->size || target == esp_ota_get_running_partition())
        return respond(r, "503 Service Unavailable", "{\"error\":\"slot_unavailable\"}", true);
    esp_ota_handle_t handle = 0;
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    struct HashGuard {
        mbedtls_sha256_context *sha;
        ~HashGuard() { mbedtls_sha256_free(sha); }
    } hash_guard{&sha};
    char buffer[1024];
    size_t received = 0, prefix_size = 0;
    uint8_t prefix[ota_policy::kPrefixSize]{};
    const int64_t deadline = esp_timer_get_time() + 120LL * 1000000;
    const char *error = nullptr;
    while (received < r->content_len) {
        if (esp_timer_get_time() >= deadline) {
            error = "upload_deadline";
            break;
        }
        const size_t wanted = std::min(sizeof(buffer), r->content_len - received);
        const int n = httpd_req_recv(r, buffer, wanted);
        if (n <= 0) {
            error = "upload_incomplete";
            break;
        }
        mbedtls_sha256_update(&sha, reinterpret_cast<uint8_t *>(buffer), n);
        if (!handle) {
            const size_t take = std::min(size_t(n), sizeof(prefix) - prefix_size);
            std::memcpy(prefix + prefix_size, buffer, take);
            prefix_size += take;
            if (prefix_size == sizeof(prefix)) {
                if (!ota_policy::image(prefix, sizeof(prefix), r->content_len)) {
                    error = "wrong_application";
                    break;
                }
                if (esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) {
                    error = "begin_failed";
                    break;
                }
                if (esp_ota_write(handle, prefix, sizeof(prefix)) != ESP_OK ||
                    (size_t(n) > take && esp_ota_write(handle, buffer + take, n - take) != ESP_OK)) {
                    error = "write_failed";
                    break;
                }
            }
        } else if (esp_ota_write(handle, buffer, n) != ESP_OK) {
            error = "write_failed";
            break;
        }
        received += n;
    }
    uint8_t actual[32]{};
    mbedtls_sha256_finish(&sha, actual);
    if (!error && !ota_policy::equal(actual, expected, sizeof(actual)))
        error = "hash_mismatch";
    if (error) {
        if (handle)
            esp_ota_abort(handle);
        ESP_LOGW(kTag, "Upload rejected: %s", error);
        return respond(r, "400 Bad Request", "{\"error\":\"upload_rejected\"}", true);
    }
    if (esp_ota_end(handle) != ESP_OK)
        return respond(r, "400 Bad Request", "{\"error\":\"invalid_image\"}", true);
    if (esp_ota_set_boot_partition(target) != ESP_OK)
        return respond(r, "500 Internal Server Error", "{\"error\":\"boot_selection_failed\"}", true);
    reboot_at = esp_timer_get_time() + 1000000;
    ESP_LOGI(kTag, "Verified application staged in %s; reboot scheduled", target->label);
    return respond(r, "202 Accepted", "{\"accepted\":true,\"rebooting\":true}");
}
bool start_server() {
    httpd_ssl_config_t config = HTTPD_SSL_CONFIG_DEFAULT();
    config.httpd.max_open_sockets = 1;
    config.httpd.max_uri_handlers = 2;
    config.httpd.stack_size = 8192;
    config.httpd.recv_wait_timeout = config.httpd.send_wait_timeout = 3;
    config.httpd.lru_purge_enable = true;
    config.tls_handshake_timeout_ms = 5000;
    config.servercert = active.data() + 56;
    config.servercert_len = ota_policy::little16(active.data() + 52);
    config.prvtkey_pem = active.data() + 56 + ota_policy::kCertMax;
    config.prvtkey_len = ota_policy::little16(active.data() + 54);
    if (httpd_ssl_start(&server, &config) != ESP_OK) {
        server = nullptr;
        return false;
    }
    httpd_uri_t status{};
    status.uri = "/ota/status";
    status.method = HTTP_GET;
    status.handler = status_handler;
    httpd_uri_t post{};
    post.uri = "/ota/upload";
    post.method = HTTP_POST;
    post.handler = upload;
    if (httpd_register_uri_handler(server, &status) != ESP_OK ||
        httpd_register_uri_handler(server, &post) != ESP_OK) {
        httpd_ssl_stop(server);
        server = nullptr;
        return false;
    }
    ESP_LOGI(kTag, "Authenticated HTTPS ready on port 443 (one TLS client)");
    return true;
}
} // namespace
bool initialize() {
    const auto e = storage(active, false);
    if (e == ESP_ERR_NVS_NOT_FOUND) {
        available = true;
        ESP_LOGI(kTag, "OTA disabled until private USB setup");
        return true;
    }
    if (e != ESP_OK || !valid_identity(active)) {
        ESP_LOGE(kTag, "Saved OTA identity invalid/unavailable; use USB setup");
        return false;
    }
    configured = true;
    available = start_server();
    return available;
}
bool maintenance() {
    return updating || reboot_at;
}
const char *request_restart() {
    if (maintenance())
        return "restart_pending";
    if (!boot_confirmed())
        return "boot_unconfirmed";
    // This atomic reservation excludes both active BLE work and an upload
    // racing the checks above. Keep it until reboot, even if the client leaves.
    if (!battery_ble::reserve_maintenance())
        return "ble_busy";
    reboot_at = esp_timer_get_time() + 1'000'000;
    ESP_LOGI(kTag, "Software restart requested through dashboard");
    return nullptr;
}
void poll(bool services_initialized) {
    const int64_t now = esp_timer_get_time();
    if (setup_deadline && now >= setup_deadline)
        clear_setup();
    if (reboot_at && now >= reboot_at)
        esp_restart();
    if (boot_check == BootCheck::Finished || now < kEarliestConfirmationUs)
        return;
    // Keep polling the console and watchdog during asynchronous startup.
    // Latch failures so a transient partition read error can't extend the deadline.
    if (!services_initialized || battery_ble::is_faulted())
        boot_check = BootCheck::Failed;
    if (boot_check == BootCheck::Waiting && !battery_ble::is_synced()) {
        if (now < kStartupDeadlineUs)
            return;
        ESP_LOGE(kTag, "BLE host did not synchronize before the startup deadline");
        boot_check = BootCheck::Failed;
    }
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    const auto *running = esp_ota_get_running_partition();
    const auto state_error = esp_ota_get_state_partition(running, &state);
    if (state_error != ESP_OK && state_error != ESP_ERR_NOT_FOUND) {
        // Without the partition state we cannot safely select USB setup or
        // rollback. Retry classification, but never grant extra startup time.
        if (now >= kStartupDeadlineUs && boot_check == BootCheck::Waiting) {
            ESP_LOGE(kTag, "Cannot verify running partition before the startup deadline");
            boot_check = BootCheck::Failed;
        }
        return;
    }
    const bool pending = state_error == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
    // Only a remote update needs an enrolled HTTPS service and a locally
    // started Wi-Fi station. A fresh USB installation can be unprovisioned.
    if (pending && boot_check == BootCheck::Waiting && (!server || !wifi_network::station_started())) {
        if (server && now < kStartupDeadlineUs)
            return;
        ESP_LOGE(kTag, "OTA service or Wi-Fi station unavailable after update");
        boot_check = BootCheck::Failed;
    }
    if (boot_check == BootCheck::Failed) {
        boot_check = BootCheck::Finished;
        if (pending) {
            ESP_LOGE(kTag, "Local startup health failed; rolling back");
            if (esp_ota_mark_app_invalid_rollback_and_reboot() != ESP_OK)
                ESP_LOGE(kTag, "Rollback failed; image remains unconfirmed");
        }
        return;
    }
    // Also mark the initial USB baseline valid so it is a rollback candidate.
    if (state_error == ESP_ERR_NOT_FOUND && esp_ota_set_boot_partition(running) != ESP_OK)
        return;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        boot_check = BootCheck::Finished;
        ESP_LOGI(kTag, "Local startup confirmed; no battery/network reachability required");
    }
}
bool command(const char *line) {
    if (std::strncmp(line, "ota ", 4))
        return false;
    if (std::strcmp(line, "ota status") == 0) {
        char json[kDiagnosticSize];
        diagnostic(json, sizeof(json));
        std::printf("ota_status %s\n", json);
    } else if (std::strcmp(line, "ota trust") == 0) {
        Identity saved{};
        if (storage(saved, false) == ESP_OK && ota_policy::identity(saved.data(), saved.size())) {
            unsigned char encoded[1025]{};
            size_t n = 0;
            char salt[33];
            hex(saved.data() + 4, 16, salt);
            mbedtls_base64_encode(encoded, sizeof(encoded), &n, saved.data() + 56,
                                  ota_policy::little16(saved.data() + 52));
            std::printf("ota_trust {\"certificate_der\":\"%s\",\"salt\":\"%s\",\"iterations\":100000}\n",
                        encoded, salt);
        } else
            std::printf("error ota_unconfigured\n");
        wifi_network::clear_buffer(saved.data(), saved.size());
    } else if (maintenance())
        std::printf("error ota_busy\n");
    else if (std::strcmp(line, "ota forget") == 0) {
        nvs_handle_t h;
        esp_err_t e = nvs_open("batdog_ota", NVS_READWRITE, &h);
        if (e == ESP_OK) {
            e = nvs_erase_key(h, "identity");
            if (e == ESP_ERR_NVS_NOT_FOUND)
                e = ESP_OK;
            if (e == ESP_OK)
                e = nvs_commit(h);
            nvs_close(h);
        }
        if (e == ESP_OK)
            restart_required = true;
        std::printf("ota_forgotten %s\n", e == ESP_OK ? "saved" : "failed");
    } else if (std::strncmp(line, "ota begin ", 10) == 0 && std::strlen(line + 10) == 12 &&
               std::strspn(line + 10, "0123456789abcdef") == 12) {
        clear_setup();
        std::memcpy(setup_token, line + 10, 12);
        setup_deadline = esp_timer_get_time() + 60000000;
        std::printf("ota_ready %s\n", setup_token);
    } else if (std::strncmp(line, "ota chunk ", 10) == 0 && setup_deadline && std::strlen(line) > 23 &&
               !std::strncmp(line + 10, setup_token, 12) && line[22] == ' ') {
        const size_t n = std::strlen(line + 23) / 2;
        if (!n || n > 40 || staged_size + n > staged.size() ||
            !unhex(line + 23, staged.data() + staged_size, n)) {
            clear_setup();
            std::printf("error ota_chunk\n");
        } else {
            staged_size += n;
            std::printf("ota_chunk %s %u\n", setup_token, unsigned(staged_size));
        }
    } else if (std::strncmp(line, "ota commit ", 11) == 0 && setup_deadline &&
               !std::strcmp(line + 11, setup_token)) {
        bool saved =
            staged_size == staged.size() && valid_identity(staged) && storage(staged, true) == ESP_OK;
        std::printf("ota_result %s %s\n", setup_token, saved ? "saved" : "failed");
        if (saved)
            restart_required = true;
        clear_setup();
    } else if (std::strcmp(line, "ota cancel") == 0) {
        clear_setup();
        std::printf("ota_cancelled\n");
    } else
        std::printf("error ota_command\n");
    std::fflush(stdout);
    return true;
}
} // namespace ota_service
