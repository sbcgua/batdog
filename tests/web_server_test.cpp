// Exercise the actual firmware handlers with SDK I/O seams and real cJSON.
// These assertions verify request consumption/lifecycle, not physical TCP timing.
#include "esp_http_server.h"
#include "web_server.hpp"
#include "monitor_service.hpp"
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
    std::map<std::string, std::string> headers{{"Content-Type", "application/json"}, {"X-Batdog-Request", "1"}};
    std::map<std::string, std::string> response_headers;
    size_t consumed = 0, fragment = 7;
    int calls = 0;
    int64_t receive_time_us = 1;
};
std::vector<httpd_uri_t> routes;
int actions = 0;
int64_t clock_us = 0;
Request &state(httpd_req_t *request) { return *static_cast<Request *>(request->test_context); }
int64_t esp_timer_get_time() { return clock_us; }
esp_err_t httpd_resp_set_hdr(httpd_req_t *r, const char *key, const char *value) { state(r).response_headers[key] = value; return ESP_OK; }
esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *status) { state(r).status = status; return ESP_OK; }
esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type) { state(r).response_headers["Content-Type"] = type; return ESP_OK; }
esp_err_t httpd_resp_send(httpd_req_t *r, const char *text, int length) {
    state(r).response.assign(text, length == HTTPD_RESP_USE_STRLEN ? std::strlen(text) : size_t(length)); return ESP_OK;
}
esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *text) { return httpd_resp_send(r, text, -1); }
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *key, char *out, size_t size) {
    const auto found = state(r).headers.find(key);
    if (found == state(r).headers.end() || found->second.size() >= size) return ESP_FAIL;
    std::snprintf(out, size, "%s", found->second.c_str()); return ESP_OK;
}
int httpd_req_recv(httpd_req_t *r, char *out, size_t size) {
    auto &value = state(r); ++value.calls; clock_us += value.receive_time_us;
    const size_t count = std::min({size, value.fragment, value.body.size() - value.consumed});
    std::memcpy(out, value.body.data() + value.consumed, count); value.consumed += count;
    return count;
}
esp_err_t httpd_start(httpd_handle_t *server, const httpd_config_t *) { *server = reinterpret_cast<void *>(1); return ESP_OK; }
esp_err_t httpd_stop(httpd_handle_t) { return ESP_OK; }
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *route) { routes.push_back(*route); return ESP_OK; }
bool httpd_uri_match_wildcard(const char *, const char *, size_t) { return true; }
namespace monitor_service {
cJSON *snapshot() { return cJSON_CreateObject(); }
cJSON *detail(const char *) { return nullptr; }
const char *action(const char *, const cJSON *, cJSON *&response) {
    ++actions; response = cJSON_CreateObject(); cJSON_AddNumberToObject(response, "operation", 1); return nullptr;
}
}
Handler get_handler(httpd_method_t method) {
    for (const auto &route : routes) if (route.method == method && std::strcmp(route.uri, "/api/*") == 0) return route.handler;
    return nullptr;
}
esp_err_t post(Request &value, size_t declared = 0) {
    httpd_req_t request{"/api/scan", declared ? declared : value.body.size(), &value};
    return get_handler(HTTP_POST)(&request);
}
void assert_status(const Request &value, const char *expected) {
    assert(value.status.substr(0, 3) == expected);
    auto *parsed = cJSON_Parse(value.response.c_str()); assert(parsed); cJSON_Delete(parsed);
}
int main() {
    assert(web_server::initialize()); assert(get_handler(HTTP_POST));
    Request favicon;
    httpd_req_t icon_request{"/favicon.ico", 0, &favicon};
    Handler icon_handler = nullptr;
    for (const auto &route : routes) if (!std::strcmp(route.uri, "/favicon.ico") && route.method == HTTP_GET) icon_handler = route.handler;
    assert(icon_handler && icon_handler(&icon_request) == ESP_OK);
    assert(favicon.response == std::string("\0\0\1\0\2\0\xff\0", 8));
    assert(favicon.response_headers.at("Content-Type") == "image/vnd.microsoft.icon");
    assert(favicon.response_headers.at("X-Content-Type-Options") == "nosniff");
    Request oversized; oversized.body.assign(513, 'x');
    assert(post(oversized) == ESP_OK); assert_status(oversized, "413");
    assert(oversized.consumed == 513 && actions == 0);
    assert(!oversized.response_headers.count("Connection")); // Normal cleanup, not forced TCP close.
    Request boundary; boundary.body = "{\"pad\":\"" + std::string(502, 'x') + "\"}";
    assert(boundary.body.size() == 512); assert(post(boundary) == ESP_OK); assert_status(boundary, "202");
    assert(boundary.consumed == 512 && actions == 1);
    Request missing; missing.body.assign(513, 'x'); missing.headers.erase("X-Batdog-Request");
    assert(post(missing) == ESP_OK); assert_status(missing, "403"); assert(missing.consumed == 513);
    Request wrong; wrong.body.assign(513, 'x'); wrong.headers["Content-Type"] = "text/plain";
    assert(post(wrong) == ESP_OK); assert_status(wrong, "415"); assert(wrong.consumed == 513);
    Request malformed; malformed.body = "{} trailing";
    assert(post(malformed) == ESP_OK); assert_status(malformed, "400"); assert(malformed.consumed == malformed.body.size());
    Request unknown; unknown.body.assign(513, 'x');
    httpd_req_t get{"/api/unknown", unknown.body.size(), &unknown};
    assert(get_handler(HTTP_GET)(&get) == ESP_OK); assert_status(unknown, "404"); assert(unknown.consumed == 513);
    Request huge; huge.body.assign(16, 'x');
    assert(post(huge, 1000000) == ESP_FAIL); assert_status(huge, "413");
    assert(huge.calls == 0 && huge.response_headers.at("Connection") == "close");
    Request incomplete; incomplete.body = "{\"a\":1}";
    assert(post(incomplete, 50) == ESP_FAIL); assert_status(incomplete, "400");
    Request slow; slow.body.assign(513, 'x'); slow.receive_time_us = 1100000;
    assert(post(slow) == ESP_FAIL); assert_status(slow, "413"); assert(slow.calls == 2);
    Request valid; valid.body = "{}";
    assert(post(valid) == ESP_OK); assert_status(valid, "202"); assert(actions == 2);
    std::puts("PASS HTTP handlers: 512/513 boundary, fragmented reject drain, normal error lifecycle, malformed JSON, bounded large/slow/incomplete bodies");
}
