#include "network_services.hpp"
#include <cstdio>
#include <cstring>
#ifdef BATDOG_NETWORK_HOST_TEST
#include "network_test_sdk.hpp"
#else
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "mdns.h"
#include "nvs.h"
#include "nvs_flash.h"
#endif

namespace network_services {
namespace {
struct Settings {
    uint32_t version = 1;
    char hostname[64] = "batdog";
    char ntp[64] = "router";
};
Settings settings;
portMUX_TYPE clock_lock = portMUX_INITIALIZER_UNLOCKED;
int64_t epoch_offset_ms = 0;
bool available = false, mdns_ready = false, sntp_ready = false, dirty = true;
uint32_t gateway = 0;
char active_server[64]{};
uint64_t mdns_retry_ms = 0, sntp_retry_ms = 0;

bool valid_host(const char *s, bool single) {
    const size_t n = std::strlen(s);
    if (!n || n > 63)
        return false;
    bool first = true;
    char previous = 0;
    for (size_t i = 0; i < n; ++i) {
        const char c = s[i];
        const bool alnum =
            (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (!single && c >= 'A' && c <= 'Z');
        if (c == '.' && !single) {
            if (first || previous == '-')
                return false;
            first = true;
        } else {
            if (!alnum && c != '-')
                return false;
            if (first && !alnum)
                return false;
            first = false;
        }
        previous = c;
    }
    return !first && previous != '-';
}
void synchronized(timeval *value) {
    if (value->tv_sec < 1577836800LL)
        return;
    portENTER_CRITICAL(&clock_lock);
    epoch_offset_ms = int64_t(value->tv_sec) * 1000 + value->tv_usec / 1000 - esp_timer_get_time() / 1000;
    portEXIT_CRITICAL(&clock_lock);
    ESP_LOGI("time", "NTP synchronized; calendar timestamps available");
}
void status() {
    char responder[MDNS_NAME_BUF_LEN]{};
    if (mdns_ready)
        mdns_hostname_get(responder);
    std::printf(
        "network_status {\"hostname\":\"%s\",\"mdns_hostname\":\"%s\",\"ntp_server\":\"%s\",\"active_ntp_server\":\"%s\","
        "\"available\":%s,\"mdns_ready\":%s,\"ntp_ready\":%s,\"time_synchronized\":%s}\n",
        settings.hostname, responder, settings.ntp, active_server, available ? "true" : "false",
        mdns_ready ? "true" : "false", sntp_ready ? "true" : "false", unix_ms_at(0) ? "true" : "false");
}
bool persist(const Settings &value) {
    nvs_handle_t handle;
    if (nvs_open("batdog_network", NVS_READWRITE, &handle) != ESP_OK)
        return false;
    esp_err_t error = nvs_set_blob(handle, "settings", &value, sizeof(value));
    if (error == ESP_OK)
        error = nvs_commit(handle);
    nvs_close(handle);
    return error == ESP_OK;
}
} // namespace
bool initialize() {
    available = false;
    if (nvs_flash_init() != ESP_OK)
        return false;
    nvs_handle_t handle;
    const esp_err_t open = nvs_open("batdog_network", NVS_READONLY, &handle);
    if (open != ESP_ERR_NVS_NOT_FOUND) {
        if (open != ESP_OK)
            return false;
        Settings saved;
        size_t size = sizeof(saved);
        const auto read = nvs_get_blob(handle, "settings", &saved, &size);
        nvs_close(handle);
        if (read != ESP_ERR_NVS_NOT_FOUND) {
            if (read != ESP_OK || size != sizeof(saved) || saved.version != 1 ||
                !std::memchr(saved.hostname, 0, sizeof(saved.hostname)) ||
                !std::memchr(saved.ntp, 0, sizeof(saved.ntp)) || !valid_host(saved.hostname, true) ||
                !valid_host(saved.ntp, false))
                return false;
            settings = saved;
        }
    }
    available = true;
    dirty = true;
    return true;
}
void poll() {
    if (!available)
        return;
    const uint64_t now = esp_timer_get_time() / 1000;
    auto *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!station)
        return;
    if (dirty) {
        if (sntp_ready) {
            esp_netif_sntp_deinit();
            sntp_ready = false;
        }
        if (mdns_ready) {
            mdns_free();
            mdns_ready = false;
        }
        esp_netif_set_hostname(station, settings.hostname);
        *active_server = 0;
        gateway = 0;
        dirty = false;
        mdns_retry_ms = sntp_retry_ms = 0;
    }
    if (!mdns_ready && now >= mdns_retry_ms) {
        if (mdns_init() == ESP_OK) {
            const bool ok = mdns_hostname_set(settings.hostname) == ESP_OK &&
                            mdns_instance_name_set("Batdog battery monitor") == ESP_OK &&
                            mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0) == ESP_OK;
            if (ok)
                mdns_ready = true;
            else
                mdns_free();
        }
        if (!mdns_ready) {
            ESP_LOGE("network", "mDNS unavailable; retrying in 30 seconds");
            mdns_retry_ms = now + 30000;
        }
    }
    esp_netif_ip_info_t ip{};
    if (!esp_netif_is_netif_up(station) || esp_netif_get_ip_info(station, &ip) != ESP_OK || !ip.ip.addr)
        return;
    const bool router = std::strcmp(settings.ntp, "router") == 0;
    if (router && !ip.gw.addr)
        return;
    if (router && gateway != ip.gw.addr && sntp_ready) {
        esp_netif_sntp_deinit();
        sntp_ready = false;
    }
    if (!sntp_ready && now >= sntp_retry_ms) {
        gateway = ip.gw.addr;
        if (router)
            std::snprintf(active_server, sizeof(active_server), IPSTR, IP2STR(&ip.gw));
        else
            std::snprintf(active_server, sizeof(active_server), "%s", settings.ntp);
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(active_server);
        config.wait_for_sync = false;
        config.sync_cb = synchronized;
        sntp_ready = esp_netif_sntp_init(&config) == ESP_OK;
        if (!sntp_ready)
            sntp_retry_ms = now + 30000;
    }
}
int64_t unix_ms_at(uint64_t monotonic_ms) {
    portENTER_CRITICAL(&clock_lock);
    const auto offset = epoch_offset_ms;
    portEXIT_CRITICAL(&clock_lock);
    return offset ? offset + int64_t(monotonic_ms) : 0;
}
bool command(const char *line) {
    if (!std::strcmp(line, "network status"))
        status();
    else if (!std::strncmp(line, "network hostname ", 17) || !std::strncmp(line, "network ntp ", 12)) {
        const bool hostname = !std::strncmp(line, "network hostname ", 17);
        const char *value = line + (hostname ? 17 : 12);
        if (!available)
            std::puts("error network_settings_unavailable");
        else if (!valid_host(value, hostname))
            std::puts("error invalid_network_setting");
        else {
            Settings next = settings;
            std::snprintf(hostname ? next.hostname : next.ntp, 64, "%s", value);
            if (!std::memcmp(&next, &settings, sizeof(next)))
                std::puts("network_settings saved");
            else if (!persist(next))
                std::puts("error network_storage_failed");
            else {
                settings = next;
                dirty = true;
                std::puts("network_settings saved");
            }
        }
    } else
        return false;
    std::fflush(stdout);
    return true;
}
} // namespace network_services
