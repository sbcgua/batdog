#pragma once
#include "esp_http_server.h"
#include "web_server.hpp"
#include "monitor_service.hpp"
#include "ota_service.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern const unsigned char index_fixture[] asm("_binary_index_html_start") = "fixture";
extern const unsigned char script_fixture[] asm("_binary_app_js_start") = "fixture";
extern const unsigned char style_fixture[] asm("_binary_style_css_start") = "fixture";
// Linker-style binary boundaries with embedded NULs, matching EMBED_FILES.
asm(".pushsection .rodata\n"
    ".global _binary_favicon_ico_start\n_binary_favicon_ico_start:\n"
    ".byte 0,0,1,0,2,0,255,0\n"
    ".global _binary_favicon_ico_end\n_binary_favicon_ico_end:\n"
    ".popsection\n");
struct Request {
    std::string body, status, response;
    std::map<std::string, std::string> headers{{"Content-Type", "application/json"},
                                               {"X-Batdog-Request", "1"}};
    std::map<std::string, std::string> response_headers;
    size_t consumed = 0, fragment = 7;
    int calls = 0, chunks = 0, fail_chunk = 0;
    bool finished = false;
    void (*before_send)(const Request &) = nullptr;
    int64_t receive_time_us = 1;
};
std::vector<httpd_uri_t> routes;
int64_t clock_us = 0;
namespace ota_service {
int restart_requests = 0;
const char *restart_error = nullptr;
const char *request_restart() {
    ++restart_requests;
    return restart_error;
}
} // namespace ota_service
Request &state(httpd_req_t *request) {
    return *static_cast<Request *>(request->test_context);
}
esp_err_t httpd_resp_set_hdr(httpd_req_t *r, const char *key, const char *value) {
    state(r).response_headers[key] = value;
    return ESP_OK;
}
esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *status) {
    state(r).status = status;
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type) {
    state(r).response_headers["Content-Type"] = type;
    return ESP_OK;
}
esp_err_t httpd_resp_send(httpd_req_t *r, const char *text, int length) {
    if (state(r).before_send)
        state(r).before_send(state(r));
    state(r).response.assign(text, length == HTTPD_RESP_USE_STRLEN ? std::strlen(text) : size_t(length));
    return ESP_OK;
}
esp_err_t httpd_resp_send_chunk(httpd_req_t *r, const char *text, int length) {
    auto &value = state(r);
    if (value.before_send)
        value.before_send(value);
    assert(!value.finished);
    if (++value.chunks == value.fail_chunk)
        return ESP_FAIL;
    if (length)
        value.response.append(text, length);
    else
        value.finished = true;
    return ESP_OK;
}
esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *text) {
    return httpd_resp_send(r, text, -1);
}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *key, char *out, size_t size) {
    const auto found = state(r).headers.find(key);
    if (found == state(r).headers.end() || found->second.size() >= size)
        return ESP_FAIL;
    std::snprintf(out, size, "%s", found->second.c_str());
    return ESP_OK;
}
int httpd_req_recv(httpd_req_t *r, char *out, size_t size) {
    auto &value = state(r);
    ++value.calls;
    clock_us += value.receive_time_us;
    const size_t count = std::min({size, value.fragment, value.body.size() - value.consumed});
    std::memcpy(out, value.body.data() + value.consumed, count);
    value.consumed += count;
    return count;
}
esp_err_t httpd_start(httpd_handle_t *server, const httpd_config_t *) {
    *server = reinterpret_cast<void *>(1);
    return ESP_OK;
}
esp_err_t httpd_stop(httpd_handle_t) {
    return ESP_OK;
}
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *route) {
    routes.push_back(*route);
    return ESP_OK;
}
bool httpd_uri_match_wildcard(const char *, const char *, size_t) {
    return true;
}
Handler get_handler(httpd_method_t method) {
    for (const auto &route : routes)
        if (route.method == method && std::strcmp(route.uri, "/api/*") == 0)
            return route.handler;
    return nullptr;
}
