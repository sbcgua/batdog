// Exercise the actual firmware handlers with SDK I/O seams and real cJSON.
// These assertions verify request consumption/lifecycle, not physical TCP timing.
#include "http_fixture.hpp"
int actions = 0;
int64_t esp_timer_get_time() { return clock_us; }
namespace monitor_service {
void snapshot(JsonResponse &json, bool) { json.object(); json.end_object(); }
bool detail(const char *, JsonResponse &) { return false; }
const char *action(const char *, const cJSON *, JsonResponse &response) {
    ++actions;
    response.object();
    response.number("operation", 1);
    response.end_object();
    return nullptr;
}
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
