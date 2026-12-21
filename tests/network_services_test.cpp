#define BATDOG_NETWORK_HOST_TEST
#include "../main/network_services.cpp"
#include <cassert>
#include <map>
#include <string>
#include <vector>
namespace {
std::vector<uint8_t> saved;
bool writable = true, up = true, mdns_works = true;
unsigned writes = 0, ntp_starts = 0, ntp_stops = 0, mdns_starts = 0;
int64_t now_us = 1000000;
uint32_t router = 0x0101a8c0;
std::string hostname, server;
void (*sync_callback)(timeval *) = nullptr;
} // namespace
int64_t esp_timer_get_time() {
    return now_us;
}
esp_err_t nvs_flash_init() {
    return ESP_OK;
}
esp_err_t nvs_open(const char *, int, nvs_handle_t *h) {
    *h = 1;
    return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *data, size_t *n) {
    if (saved.empty())
        return ESP_ERR_NVS_NOT_FOUND;
    if (*n < saved.size())
        return ESP_FAIL;
    *n = saved.size();
    std::memcpy(data, saved.data(), *n);
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *data, size_t n) {
    if (!writable)
        return ESP_FAIL;
    const auto *bytes = static_cast<const uint8_t *>(data);
    saved.assign(bytes, bytes + n);
    ++writes;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t) {
    return writable ? ESP_OK : ESP_FAIL;
}
void nvs_close(nvs_handle_t) {
}
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *) {
    static esp_netif_t netif;
    return &netif;
}
esp_err_t esp_netif_set_hostname(esp_netif_t *, const char *s) {
    hostname = s;
    return ESP_OK;
}
bool esp_netif_is_netif_up(esp_netif_t *) {
    return up;
}
esp_err_t esp_netif_get_ip_info(esp_netif_t *, esp_netif_ip_info_t *ip) {
    ip->ip.addr = 123;
    ip->gw.addr = router;
    return ESP_OK;
}
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config) {
    assert(!config->wait_for_sync);
    server = config->server;
    sync_callback = config->sync_cb;
    ++ntp_starts;
    return ESP_OK;
}
void esp_netif_sntp_deinit() {
    ++ntp_stops;
}
esp_err_t mdns_init() {
    ++mdns_starts;
    return mdns_works ? ESP_OK : ESP_FAIL;
}
void mdns_free() {
}
esp_err_t mdns_hostname_set(const char *s) {
    hostname = s;
    return ESP_OK;
}
esp_err_t mdns_hostname_get(char *s) {
    std::strcpy(s, hostname.c_str());
    return ESP_OK;
}
esp_err_t mdns_instance_name_set(const char *) {
    return ESP_OK;
}
esp_err_t mdns_service_add(const char *, const char *service, const char *proto, unsigned port, const void *,
                           unsigned) {
    assert(!std::strcmp(service, "_http") && !std::strcmp(proto, "_tcp") && port == 80);
    return ESP_OK;
}
int main() {
    assert(network_services::initialize());
    network_services::poll();
    assert(hostname == "batdog" && server == "192.168.1.1" && writes == 0 && mdns_starts == 1 &&
           ntp_starts == 1);
    assert(!network_services::unix_ms_at(1000));
    timeval value{};
    value.tv_sec = 1700000000;
    sync_callback(&value);
    assert(network_services::unix_ms_at(500) == 1699999999500LL);
    up = false;
    now_us += 1000000;
    network_services::poll();
    assert(network_services::unix_ms_at(2000) ==
           1700000001000LL); // Time remains usable through NTP/network outages.
    up = true;
    router = 0x0201a8c0;
    network_services::poll();
    assert(server == "192.168.1.2" && ntp_starts == 2 && ntp_stops == 1);
    for (const char *line : {"network hostname bad.local", "network hostname -bad", "network hostname bad-",
                             "network ntp bad..host"})
        assert(network_services::command(line));
    assert(writes == 0);
    assert(network_services::command("network hostname batdog-2"));
    network_services::poll();
    assert(hostname == "batdog-2" && writes == 1);
    assert(network_services::command("network hostname batdog-2") && writes == 1);
    writable = false;
    assert(network_services::command("network hostname changed"));
    network_services::poll();
    assert(hostname == "batdog-2" && writes == 1);
    writable = true;
    assert(network_services::command("network ntp time.example.org"));
    network_services::poll();
    assert(server == "time.example.org");
    mdns_works = false;
    assert(network_services::command("network ntp router"));
    network_services::poll();
    assert(server == "192.168.1.2" && !network_services::mdns_ready && network_services::sntp_ready);
    const auto attempts = mdns_starts;
    network_services::poll();
    assert(mdns_starts == attempts); // Failure retries are bounded and NTP remains independent.
    assert(network_services::initialize());
    assert(network_services::command("network status"));
    network_services::Settings corrupt;
    corrupt.version = 99;
    saved.assign(reinterpret_cast<uint8_t *>(&corrupt),
                 reinterpret_cast<uint8_t *>(&corrupt) + sizeof(corrupt));
    assert(!network_services::initialize()); // Preserve corrupt storage; never erase it.
    assert(!network_services::available);
    std::puts(
        "PASS network services: saved names/server, router changes, nonblocking SNTP, time before/after sync/outage, validation/storage errors");
}
