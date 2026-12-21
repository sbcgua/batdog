#pragma once
#include "monitor_test_sdk.hpp"
#include <sys/time.h>
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
struct esp_netif_t {};
struct ip4_addr_t {
    uint32_t addr;
};
struct esp_netif_ip_info_t {
    ip4_addr_t ip, netmask, gw;
};
#define IPSTR "%u.%u.%u.%u"
#define IP2STR(p)                                                                                            \
    unsigned((p)->addr & 255), unsigned(((p)->addr >> 8) & 255), unsigned(((p)->addr >> 16) & 255),          \
        unsigned(((p)->addr >> 24) & 255)
struct esp_sntp_config_t {
    bool wait_for_sync;
    void (*sync_cb)(timeval *);
    const char *server;
};
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(s) {true, nullptr, s}
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *);
esp_err_t esp_netif_set_hostname(esp_netif_t *, const char *);
bool esp_netif_is_netif_up(esp_netif_t *);
esp_err_t esp_netif_get_ip_info(esp_netif_t *, esp_netif_ip_info_t *);
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *);
void esp_netif_sntp_deinit();
esp_err_t mdns_init();
void mdns_free();
esp_err_t mdns_hostname_set(const char *);
constexpr unsigned MDNS_NAME_BUF_LEN = 65;
esp_err_t mdns_hostname_get(char *);
esp_err_t mdns_instance_name_set(const char *);
esp_err_t mdns_service_add(const char *, const char *, const char *, unsigned, const void *, unsigned);
