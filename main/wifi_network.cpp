#include "wifi_network.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "cJSON.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/base64.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace wifi_network {
void clear_buffer(void *buffer, unsigned size) {
    auto *bytes = static_cast<volatile uint8_t *>(buffer);
    while (size--)
        *bytes++ = 0;
}

namespace {
constexpr char kTag[] = "network";
constexpr char kNamespace[] = "batdog_wifi";
constexpr size_t kTokenSize = 12;
constexpr int64_t kSetupTimeoutUs = 60LL * 1000000;
ESP_EVENT_DEFINE_BASE(kNetworkEvent);
enum { kApply, kRestore, kForget, kRetry };

struct Credentials {
    uint32_t version = 1;
    uint8_t ssid_length = 0;
    uint8_t password_length = 0;
    char ssid[33]{};
    char password[65]{};
};
struct Snapshot {
    bool available = false;
    bool configured = false;
    const char *state = "unavailable";
    char ssid[33]{};
    char ip[16]{};
    uint16_t disconnect_reason = 0;
    int64_t retry_at_us = 0;
};
SemaphoreHandle_t mutex = nullptr;
Snapshot snapshot;
esp_netif_t *station = nullptr;
esp_timer_handle_t retry_timer = nullptr;
esp_event_handler_instance_t wifi_handler = nullptr, ip_handler = nullptr, app_handler = nullptr;
// Network runtime is owned by the default event loop. UART reads snapshots only.
std::atomic<bool> started{false};
bool connecting = false;
unsigned backoff_seconds = 1;
int64_t timer_due_us = 0;
bool pending = false;
char pending_token[kTokenSize + 1]{};
Credentials pending_credentials;
// Provisioning staging is owned exclusively by the UART console task.
enum class Setup { None, Ssid, Password };
Setup setup = Setup::None;
char setup_token[kTokenSize + 1]{};
Credentials staged;
int64_t setup_deadline = 0;

void result(const char *token, const char *outcome, const char *error = nullptr) {
    std::printf("wifi_result %s %s%s%s\n", token, outcome, error ? " " : "", error ? error : "");
    std::fflush(stdout);
}
void reply(const char *message) {
    std::printf("%s\n", message);
    std::fflush(stdout);
}
void set_state(const char *state, const char *ip = "", int64_t retry_at = 0) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    snapshot.state = state;
    std::snprintf(snapshot.ip, sizeof(snapshot.ip), "%s", ip);
    snapshot.retry_at_us = retry_at;
    xSemaphoreGive(mutex);
}
Snapshot read_snapshot() {
    if (!mutex)
        return {};
    xSemaphoreTake(mutex, portMAX_DELAY);
    const auto copy = snapshot;
    xSemaphoreGive(mutex);
    return copy;
}
bool valid_credentials(const Credentials &value) {
    if (value.version != 1 || !value.ssid_length || value.ssid_length > 32 || value.password_length < 8 ||
        value.password_length > 64 || value.ssid[value.ssid_length] ||
        value.password[value.password_length] || std::strlen(value.ssid) != value.ssid_length ||
        std::strlen(value.password) != value.password_length)
        return false;
    if (value.password_length == 64) {
        for (unsigned i = 0; i < 64; ++i) {
            const char c = value.password[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                return false;
        }
    }
    return true;
}
esp_err_t load(Credentials &value) {
    nvs_handle_t handle;
    esp_err_t error = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (error != ESP_OK)
        return error;
    size_t length = sizeof(value);
    error = nvs_get_blob(handle, "credentials", &value, &length);
    nvs_close(handle);
    if (error == ESP_OK && (length != sizeof(value) || !valid_credentials(value)))
        error = ESP_ERR_INVALID_ARG;
    return error;
}
esp_err_t persist(const Credentials *value) {
    nvs_handle_t handle;
    esp_err_t error = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (error != ESP_OK)
        return error;
    error = value ? nvs_set_blob(handle, "credentials", value, sizeof(*value))
                  : nvs_erase_key(handle, "credentials");
    if (error == ESP_ERR_NVS_NOT_FOUND && !value)
        error = ESP_OK;
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    return error;
}
void cancel_timer() {
    timer_due_us = 0;
    if (retry_timer)
        esp_timer_stop(retry_timer);
}
void schedule_retry() {
    cancel_timer();
    connecting = false;
    const unsigned delay = backoff_seconds;
    backoff_seconds = std::min(backoff_seconds * 2, 60U);
    set_state("retrying", "", esp_timer_get_time() + int64_t(delay) * 1000000);
    ESP_LOGI(kTag, "Wi-Fi retry scheduled in %u seconds", delay);
    timer_due_us = esp_timer_get_time() + int64_t(delay) * 1000000;
    const esp_err_t error = esp_timer_start_once(retry_timer, uint64_t(delay) * 1000000);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Retry timer failed: %s", esp_err_to_name(error));
        set_state("error");
    }
}
void connect() {
    cancel_timer();
    const esp_err_t error = esp_wifi_connect();
    if (error != ESP_OK) {
        ESP_LOGW(kTag, "Wi-Fi connection could not start: %s", esp_err_to_name(error));
        schedule_retry();
        return;
    }
    connecting = true;
    set_state("connecting");
    // A lost event, association stall, or absent DHCP must not stop recovery.
    timer_due_us = esp_timer_get_time() + 20LL * 1000000;
    if (esp_timer_start_once(retry_timer, 20ULL * 1000000) != ESP_OK) {
        ESP_LOGE(kTag, "Connection watchdog could not start");
        set_state("error");
    }
    ESP_LOGI(kTag, "Wi-Fi connection attempt started");
}
esp_err_t configure(const Credentials &value) {
    cancel_timer();
    connecting = false;
    if (started) {
        const esp_err_t error = esp_wifi_stop();
        if (error != ESP_OK)
            return error;
        started = false;
    }
    wifi_config_t config{};
    std::memcpy(config.sta.ssid, value.ssid, value.ssid_length);
    std::memcpy(config.sta.password, value.password, value.password_length);
    config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    const esp_err_t error = esp_wifi_set_config(WIFI_IF_STA, &config);
    clear_buffer(&config, sizeof(config));
    if (error != ESP_OK)
        return error;
    xSemaphoreTake(mutex, portMAX_DELAY);
    snapshot.configured = true;
    std::memcpy(snapshot.ssid, value.ssid, sizeof(snapshot.ssid));
    snapshot.disconnect_reason = 0;
    xSemaphoreGive(mutex);
    backoff_seconds = 1;
    set_state("starting");
    const esp_err_t start_error = esp_wifi_start();
    started = start_error == ESP_OK;
    return start_error;
}
void network_event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == kNetworkEvent) {
        if (id == kRetry) {
            // A timer event queued before a cancel/reconfigure must not expire
            // the replacement connection's new deadline.
            if (!timer_due_us || esp_timer_get_time() + 1000 < timer_due_us)
                return;
            if (!read_snapshot().configured || !started)
                return;
            if (connecting) {
                ESP_LOGW(kTag, "Wi-Fi association/IP deadline reached");
                esp_wifi_disconnect();
                schedule_retry();
            } else if (std::strcmp(read_snapshot().state, "connected") != 0) {
                connect();
            }
            return;
        }
        Credentials value;
        char token[kTokenSize + 1];
        xSemaphoreTake(mutex, portMAX_DELAY);
        value = pending_credentials;
        std::memcpy(token, pending_token, sizeof(token));
        clear_buffer(&pending_credentials, sizeof(pending_credentials));
        xSemaphoreGive(mutex);
        // Restore does not rewrite flash on every boot.
        const esp_err_t storage_error = id == kRestore ? ESP_OK : persist(id == kApply ? &value : nullptr);
        if (storage_error != ESP_OK) {
            ESP_LOGE(kTag, "Saving Wi-Fi configuration failed: %s", esp_err_to_name(storage_error));
            result(token, "error", "storage_failed");
        } else if (id == kApply || id == kRestore) {
            xSemaphoreTake(mutex, portMAX_DELAY);
            snapshot.configured = true;
            std::memcpy(snapshot.ssid, value.ssid, sizeof(snapshot.ssid));
            xSemaphoreGive(mutex);
            const esp_err_t error = configure(value);
            if (error != ESP_OK) {
                ESP_LOGE(kTag, "Saved Wi-Fi configuration could not start: %s", esp_err_to_name(error));
                set_state("error");
                result(token, "error", "saved_but_start_failed");
            } else {
                ESP_LOGI(kTag, "Wi-Fi configuration applied; connection is asynchronous");
                result(token, id == kApply ? "saved" : "restored");
            }
        } else {
            cancel_timer();
            connecting = false;
            xSemaphoreTake(mutex, portMAX_DELAY);
            snapshot.configured = false;
            clear_buffer(snapshot.ssid, sizeof(snapshot.ssid));
            snapshot.disconnect_reason = 0;
            xSemaphoreGive(mutex);
            const esp_err_t error = started ? esp_wifi_stop() : ESP_OK;
            if (error == ESP_OK) {
                started = false;
                wifi_config_t empty{};
                esp_wifi_set_config(WIFI_IF_STA, &empty);
                set_state("unconfigured");
                ESP_LOGI(kTag, "Saved Wi-Fi configuration removed");
                result(token, "forgotten");
            } else {
                set_state("error");
                ESP_LOGE(kTag, "Credentials removed but Wi-Fi stop failed: %s", esp_err_to_name(error));
                result(token, "error", "forgotten_but_stop_failed");
            }
        }
        clear_buffer(&value, sizeof(value));
        xSemaphoreTake(mutex, portMAX_DELAY);
        pending = false;
        clear_buffer(pending_token, sizeof(pending_token));
        xSemaphoreGive(mutex);
        return;
    }
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (read_snapshot().configured)
            connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_ap_record_t ap{};
        // A stop/reconfigure can leave an old disconnect event queued behind a
        // successful new association. Do not erase that connection's IP/state.
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
            return;
        const auto *event = static_cast<wifi_event_sta_disconnected_t *>(data);
        xSemaphoreTake(mutex, portMAX_DELAY);
        snapshot.disconnect_reason = event->reason;
        const bool configured = snapshot.configured;
        xSemaphoreGive(mutex);
        if (configured && started) {
            ESP_LOGW(kTag, "Wi-Fi disconnected: reason=%u", unsigned(event->reason));
            schedule_retry();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        if (!read_snapshot().configured || !started)
            return;
        const auto *event = static_cast<ip_event_got_ip_t *>(data);
        wifi_ap_record_t ap{};
        const auto desired = read_snapshot();
        if (event->esp_netif != station || esp_wifi_sta_get_ap_info(&ap) != ESP_OK ||
            std::strncmp(reinterpret_cast<const char *>(ap.ssid), desired.ssid, 32) != 0)
            return;
        char ip[16];
        std::snprintf(ip, sizeof(ip), IPSTR, IP2STR(&event->ip_info.ip));
        cancel_timer();
        connecting = false;
        backoff_seconds = 1;
        set_state("connected", ip);
        ESP_LOGI(kTag, "Wi-Fi connected; IP=%s", ip);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (!read_snapshot().configured || !started)
            return;
        esp_netif_ip_info_t info{};
        if (esp_netif_get_ip_info(station, &info) == ESP_OK && info.ip.addr)
            return;
        cancel_timer();
        connecting = true;
        set_state("waiting_ip");
        timer_due_us = esp_timer_get_time() + 20LL * 1000000;
        if (esp_timer_start_once(retry_timer, 20ULL * 1000000) != ESP_OK)
            set_state("error");
        ESP_LOGW(kTag, "Wi-Fi IP lost; waiting before reconnecting");
    }
}
void timer_callback(void *) {
    // The timer task must never wait for a full event queue.
    if (esp_event_post(kNetworkEvent, kRetry, nullptr, 0, 0) != ESP_OK) {
        esp_timer_start_once(retry_timer, 1000000);
    }
}
void reset_setup() {
    setup = Setup::None;
    setup_deadline = 0;
    clear_buffer(setup_token, sizeof(setup_token));
    clear_buffer(&staged, sizeof(staged));
}
bool valid_token(const char *token) {
    if (std::strlen(token) != kTokenSize)
        return false;
    for (unsigned i = 0; i < kTokenSize; ++i) {
        if (!((token[i] >= '0' && token[i] <= '9') || (token[i] >= 'a' && token[i] <= 'f')))
            return false;
    }
    return true;
}
bool decode(const char *text, char *target, size_t capacity, uint8_t &length) {
    size_t size = 0;
    if (std::strlen(text) > ((capacity + 2) / 3) * 4 ||
        mbedtls_base64_decode(reinterpret_cast<unsigned char *>(target), capacity, &size,
                              reinterpret_cast<const unsigned char *>(text), std::strlen(text)) != 0 ||
        size == 0 || size > capacity || std::memchr(target, 0, size))
        return false;
    target[size] = '\0';
    length = static_cast<uint8_t>(size);
    return true;
}
bool submit(int32_t operation, const char *token, const Credentials *value) {
    xSemaphoreTake(mutex, portMAX_DELAY);
    if (pending) {
        xSemaphoreGive(mutex);
        return false;
    }
    pending = true;
    std::memcpy(pending_token, token, sizeof(pending_token));
    if (value)
        pending_credentials = *value;
    xSemaphoreGive(mutex);
    if (esp_event_post(kNetworkEvent, operation, nullptr, 0, 0) != ESP_OK) {
        xSemaphoreTake(mutex, portMAX_DELAY);
        pending = false;
        clear_buffer(&pending_credentials, sizeof(pending_credentials));
        clear_buffer(pending_token, sizeof(pending_token));
        xSemaphoreGive(mutex);
        return false;
    }
    std::printf("wifi accepted %s\n", token);
    std::fflush(stdout);
    return true;
}
void status() {
    const auto state = read_snapshot();
    auto *json = cJSON_CreateObject();
    if (!json) {
        reply("error out_of_memory");
        return;
    }
    cJSON_AddBoolToObject(json, "available", state.available);
    cJSON_AddBoolToObject(json, "configured", state.configured);
    cJSON_AddStringToObject(json, "state", state.state);
    cJSON_AddStringToObject(json, "ssid", state.ssid);
    cJSON_AddStringToObject(json, "ip", state.ip);
    cJSON_AddNumberToObject(json, "disconnect_reason", state.disconnect_reason);
    const int64_t remaining = std::max<int64_t>(0, state.retry_at_us - esp_timer_get_time());
    cJSON_AddNumberToObject(json, "retry_in_s", (remaining + 999999) / 1000000);
    char *text = cJSON_PrintUnformatted(json);
    if (text) {
        std::printf("wifi_status %s\n", text);
        cJSON_free(text);
    } else
        reply("error out_of_memory");
    cJSON_Delete(json);
    std::fflush(stdout);
}
} // namespace

bool initialize() {
    mutex = xSemaphoreCreateMutex();
    if (!mutex)
        return false;
    esp_err_t error = nvs_flash_init();
    if (error == ESP_OK)
        error = esp_netif_init();
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Network storage/netif initialization failed: %s; no automatic erase",
                 esp_err_to_name(error));
        return false;
    }
    error = esp_event_loop_create_default();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE)
        return false;
    station = esp_netif_create_default_wifi_sta();
    if (!station)
        return false;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    error = esp_wifi_init(&config);
    if (error != ESP_OK)
        return false;
    error = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (error == ESP_OK)
        error = esp_wifi_set_mode(WIFI_MODE_STA);
    if (error != ESP_OK)
        return false;
    esp_timer_create_args_t args{};
    args.callback = timer_callback;
    args.name = "wifi_retry";
    if (esp_timer_create(&args, &retry_timer) != ESP_OK ||
        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, network_event, nullptr,
                                            &wifi_handler) != ESP_OK ||
        esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, network_event, nullptr,
                                            &ip_handler) != ESP_OK ||
        esp_event_handler_instance_register(kNetworkEvent, ESP_EVENT_ANY_ID, network_event, nullptr,
                                            &app_handler) != ESP_OK)
        return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    snapshot.available = true;
    xSemaphoreGive(mutex);
    set_state("unconfigured");
    Credentials saved;
    error = load(saved);
    if (error == ESP_OK) {
        if (!submit(kRestore, "000000000000", &saved)) {
            clear_buffer(&saved, sizeof(saved));
            return false;
        }
        ESP_LOGI(kTag, "Restoring saved Wi-Fi configuration");
    } else if (error == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(kTag, "Wi-Fi unconfigured; use tools/wifi.py setup through USB");
    } else {
        ESP_LOGE(kTag, "Saved Wi-Fi configuration unreadable: %s; preserving stored data",
                 esp_err_to_name(error));
        set_state("storage_error");
    }
    clear_buffer(&saved, sizeof(saved));
    return true;
}

bool station_started() {
    return started.load();
}

void poll_serial() {
    if (setup != Setup::None && esp_timer_get_time() > setup_deadline) {
        std::printf("wifi_setup_expired %s\n", setup_token);
        std::fflush(stdout);
        reset_setup();
    }
}
bool command(const char *line) {
    if (std::strncmp(line, "wifi ", 5) != 0)
        return false;
    poll_serial();
    if (std::strcmp(line, "wifi status") == 0) {
        status();
        return true;
    }
    if (!read_snapshot().available) {
        reply("error wifi_unavailable");
        return true;
    }
    const char *operation = line + 5;
    const char *token = std::strchr(operation, ' ');
    if (!token) {
        reply("error wifi_command");
        return true;
    }
    const size_t operation_length = token++ - operation;
    const char *payload = std::strchr(token, ' ');
    char id[kTokenSize + 1]{};
    const size_t token_length = payload ? size_t(payload - token) : std::strlen(token);
    if (token_length != kTokenSize) {
        reply("error wifi_token");
        return true;
    }
    std::memcpy(id, token, kTokenSize);
    if (!valid_token(id)) {
        reply("error wifi_token");
        return true;
    }
    if (operation_length == 5 && std::memcmp(operation, "setup", 5) == 0 && !payload) {
        if (setup != Setup::None) {
            reply("error wifi_setup_busy");
            return true;
        }
        reset_setup();
        staged.version = 1;
        std::memcpy(setup_token, id, sizeof(id));
        setup = Setup::Ssid;
        setup_deadline = esp_timer_get_time() + kSetupTimeoutUs;
        std::printf("wifi_ssid_ready %s\n", id);
    } else if (operation_length == 6 && std::memcmp(operation, "forget", 6) == 0 && !payload) {
        reset_setup();
        if (!submit(kForget, id, nullptr))
            reply("error wifi_busy");
    } else if (std::strcmp(id, setup_token) != 0 || setup == Setup::None) {
        reply("error wifi_session_mismatch");
    } else if (operation_length == 6 && std::memcmp(operation, "cancel", 6) == 0 && !payload) {
        reset_setup();
        std::printf("wifi_cancelled %s\n", id);
    } else if (operation_length == 4 && std::memcmp(operation, "ssid", 4) == 0 && setup == Setup::Ssid &&
               payload && decode(payload + 1, staged.ssid, 32, staged.ssid_length)) {
        setup = Setup::Password;
        std::printf("wifi_password_ready %s\n", id);
    } else if (operation_length == 8 && std::memcmp(operation, "password", 8) == 0 &&
               setup == Setup::Password && payload &&
               decode(payload + 1, staged.password, 64, staged.password_length) &&
               valid_credentials(staged)) {
        if (!submit(kApply, id, &staged))
            reply("error wifi_busy");
        reset_setup();
    } else {
        reset_setup();
        reply("error wifi_invalid_setup");
    }
    std::fflush(stdout);
    return true;
}
} // namespace wifi_network
