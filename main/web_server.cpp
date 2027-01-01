#include "resource_metrics.hpp"
#include "web_server.hpp"
#include "monitor_service.hpp"
#include "monitor_json.hpp"
#include "json_response.hpp"
#include "ota_service.hpp"
#include <cstdio>
#include <cstring>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"

extern const unsigned char index_start[] asm("_binary_index_html_start");
extern const unsigned char script_start[] asm("_binary_app_js_start");
extern const unsigned char style_start[] asm("_binary_style_css_start");
extern const unsigned char favicon_start[] asm("_binary_favicon_ico_start");
extern const unsigned char favicon_end[] asm("_binary_favicon_ico_end");

namespace web_server {
namespace {
httpd_handle_t server = nullptr;
void headers(httpd_req_t *request) {
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(
        request, "Content-Security-Policy",
        "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'");
}
esp_err_t send_json(httpd_req_t *request, const JsonResponse &json, const char *status = "200 OK") {
    resource_metrics::http.sample();
    headers(request);
    httpd_resp_set_type(request, "application/json");
    const auto *block = json.first();
    if (!block) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "{\"error\":\"out_of_memory\"}");
    }
    httpd_resp_set_status(request, status);
    if (!block->next)
        return httpd_resp_send(request, block->data, block->used);
    for (; block; block = block->next) {
        const auto result = httpd_resp_send_chunk(request, block->data, block->used);
        if (result != ESP_OK)
            return result;
    }
    return httpd_resp_send_chunk(request, nullptr, 0);
}
esp_err_t error(httpd_req_t *request, const char *message, const char *status, bool close = false) {
    JsonResponse json;
    json.object();
    json.string("error", message);
    json.end_object();
    if (close)
        httpd_resp_set_hdr(request, "Connection", "close");
    const esp_err_t sent = send_json(request, json, status);
    // A successfully delivered HTTP 4xx is not a failed handler. ESP_FAIL skips
    // the SDK's normal request cleanup and immediately tears down the socket.
    return close ? ESP_FAIL : sent;
}
bool read_body(httpd_req_t *request, char *buffer, size_t size, int64_t deadline) {
    size_t received = 0;
    while (received < size) {
        if (esp_timer_get_time() >= deadline)
            return false;
        const int count = httpd_req_recv(request, buffer + received, size - received);
        if (count <= 0)
            return false;
        received += count;
    }
    return true;
}
esp_err_t reject(httpd_req_t *request, const char *message, const char *status) {
    // Consume small rejected bodies before replying. Closing with unread TCP
    // data can reset the peer and hide the error response, notably a 513-byte
    // request just above our 512-byte JSON limit. Never drain an unbounded body.
    if (request->content_len > 4096)
        return error(request, message, status, true);
    const int64_t deadline = esp_timer_get_time() + 2000000;
    size_t remaining = request->content_len;
    char discard[128];
    while (remaining) {
        const size_t chunk = remaining < sizeof(discard) ? remaining : sizeof(discard);
        if (!read_body(request, discard, chunk, deadline))
            return error(request, message, status, true);
        remaining -= chunk;
    }
    return error(request, message, status);
}
esp_err_t asset(httpd_req_t *request) {
    headers(request);
    const char *uri = request->uri;
    if (std::strcmp(uri, "/favicon.ico") == 0) {
        httpd_resp_set_type(request, "image/vnd.microsoft.icon");
        return httpd_resp_send(request, reinterpret_cast<const char *>(favicon_start),
                               favicon_end - favicon_start);
    }
    if (std::strcmp(uri, "/") == 0) {
        httpd_resp_set_type(request, "text/html; charset=utf-8");
        return httpd_resp_sendstr(request, reinterpret_cast<const char *>(index_start));
    }
    if (std::strcmp(uri, "/app.js") == 0) {
        httpd_resp_set_type(request, "text/javascript; charset=utf-8");
        return httpd_resp_sendstr(request, reinterpret_cast<const char *>(script_start));
    }
    httpd_resp_set_type(request, "text/css; charset=utf-8");
    return httpd_resp_sendstr(request, reinterpret_cast<const char *>(style_start));
}
esp_err_t api_get(httpd_req_t *request) {
    JsonResponse json;
    if (std::strcmp(request->uri, "/api/state") == 0) {
        const int64_t start = esp_timer_get_time();
        monitor_service::snapshot(json);
        resource_metrics::state_built(json.first() != nullptr, esp_timer_get_time() - start);
        return send_json(request, json);
    }
    if (std::strcmp(request->uri, "/api/diagnostics") == 0) {
        monitor_json::diagnostics(json);
        return send_json(request, json);
    }
    if (std::strncmp(request->uri, "/api/batteries/", 15) == 0 &&
        monitor_service::detail(request->uri + 15, json))
        return send_json(request, json);
    return reject(request, "not_found", "404 Not Found");
}
// Consumes the parsed body and releases it before sending the reply.
esp_err_t restart(httpd_req_t *request, cJSON *body) {
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "confirm")) || body->child->next) {
        cJSON_Delete(body);
        return error(request, "invalid_confirmation", "400 Bad Request");
    }
    JsonResponse response;
    response.object();
    response.boolean("rebooting", true);
    response.end_object();
    // With no acknowledgement block, send_json emits the fixed 503 instead.
    const char *reason = response.first() ? ota_service::request_restart() : nullptr;
    cJSON_Delete(body);
    if (reason) {
        response.clear();
        return error(request, reason, "409 Conflict");
    }
    return send_json(request, response, "202 Accepted");
}
using monitor::Error;
const char *text(const cJSON *body, const char *key, const char *missing = nullptr) {
    const auto *value = cJSON_GetObjectItemCaseSensitive(body, key);
    return value ? cJSON_GetStringValue(value) : missing;
}
Error register_battery(const cJSON *body, uint32_t &job_id) {
    monitor::Entry entry;
    const auto *type = cJSON_GetObjectItemCaseSensitive(body, "address_type");
    const auto *generation = cJSON_GetObjectItemCaseSensitive(body, "scan_generation");
    const char *name = text(body, "name");
    const char *suffix = text(body, "app_suffix", "");
    if (!cJSON_IsNumber(type) || type->valuedouble != type->valueint ||
        !monitor::parse_address(text(body, "address"), type->valueint, entry.address) ||
        !cJSON_IsNumber(generation) || generation->valuedouble < 1 || generation->valuedouble > UINT32_MAX ||
        generation->valuedouble != static_cast<uint32_t>(generation->valuedouble) ||
        !monitor::valid_label(name, sizeof(entry.alias)) ||
        !monitor::valid_label(suffix, sizeof(entry.app_suffix), true))
        return Error::InvalidRegistration;
    std::snprintf(entry.alias, sizeof(entry.alias), "%s", name);
    std::snprintf(entry.app_suffix, sizeof(entry.app_suffix), "%s", suffix);
    return monitor_service::register_battery(static_cast<uint32_t>(generation->valuedouble), entry, job_id);
}
Error battery_action(const char *tail, const cJSON *body, uint32_t &job_id) {
    const char *slash = std::strchr(tail, '/');
    char id[18]{};
    if (!slash || slash - tail >= static_cast<int>(sizeof(id)))
        return Error::NotFound;
    std::memcpy(id, tail, slash - tail);
    if (std::strcmp(slash, "/refresh") == 0)
        return monitor_service::refresh(id, job_id);
    if (std::strcmp(slash, "/remove") == 0)
        return monitor_service::remove(id);
    if (std::strcmp(slash, "/rename") == 0) {
        // Look up the battery before validating labels. Omission clears the suffix, null is invalid.
        return monitor_service::rename(id, text(body, "name"), text(body, "app_suffix", ""));
    }
    return Error::NotFound;
}
Error monitor_action(const char *path, const cJSON *body, JsonResponse &response) {
    if (!monitor_service::registry_available())
        return Error::RegistryUnavailable;
    // Even ten uint32_t job IDs fit in the first block. Reserve it before changing state.
    response.object();
    if (!response.first())
        return Error::OutOfMemory;
    uint32_t job_id = 0;
    Error result;
    if (std::strcmp(path, "/api/settings") == 0) {
        const auto *interval = cJSON_GetObjectItemCaseSensitive(body, "interval_minutes");
        if (!cJSON_IsNumber(interval) || interval->valuedouble < 0 || interval->valuedouble > 60 ||
            interval->valuedouble != interval->valueint)
            return Error::InvalidInterval;
        result = monitor_service::set_interval(unsigned(interval->valueint));
    } else if (std::strcmp(path, "/api/scan") == 0)
        result = monitor_service::scan(job_id);
    else if (std::strcmp(path, "/api/register") == 0)
        result = register_battery(body, job_id);
    else if (std::strcmp(path, "/api/refresh") == 0) {
        monitor_service::RefreshJobs jobs;
        const bool only_stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "only_stale"));
        result = monitor_service::refresh_all(only_stale, jobs);
        if (result != Error::None)
            return result;
        response.array("operations");
        for (size_t i = 0; i < jobs.count; ++i)
            response.number(nullptr, jobs.ids[i]);
        response.end_array();
        response.end_object();
        return Error::None;
    } else if (std::strncmp(path, "/api/batteries/", 15) == 0)
        result = battery_action(path + 15, body, job_id);
    else
        return Error::NotFound;
    if (result != Error::None)
        return result;
    if (job_id)
        response.number("operation", job_id);
    else
        response.boolean("saved", true);
    response.end_object();
    return Error::None;
}
const char *monitor_status(Error result) {
    switch (result) {
        case Error::None:
            return "202 Accepted";
        case Error::InvalidInterval:
        case Error::InvalidRegistration:
        case Error::InvalidName:
        case Error::InvalidCapacity:
            return "400 Bad Request";
        case Error::NotFound:
            return "404 Not Found";
        case Error::QueueFull:
        case Error::RegistryFull:
        case Error::AlreadyRegistered:
        case Error::ScanExpired:
        case Error::NotDiscovered:
        case Error::BatteryBusy:
            return "409 Conflict";
        case Error::RegistryUnavailable:
        case Error::StorageFailed:
        case Error::SettingsStorageFailed:
        case Error::CapacityStorageFailed:
        case Error::OutOfMemory:
            return "503 Service Unavailable";
    }
    return "500 Internal Server Error";
}
esp_err_t api_post(httpd_req_t *request) {
    // No CORS support. This custom header prevents cross-origin form submissions
    // from mutating a trusted-LAN monitor; it is not an authentication password.
    char marker[8];
    if (httpd_req_get_hdr_value_str(request, "X-Batdog-Request", marker, sizeof(marker)) != ESP_OK ||
        std::strcmp(marker, "1"))
        return reject(request, "same_origin_request_required", "403 Forbidden");
    char content_type[64];
    if (httpd_req_get_hdr_value_str(request, "Content-Type", content_type, sizeof(content_type)) != ESP_OK ||
        (std::strcmp(content_type, "application/json") &&
         std::strncmp(content_type, "application/json;", 17)))
        return reject(request, "json_required", "415 Unsupported Media Type");
    if (request->content_len > 512)
        return reject(request, "body_too_large", "413 Content Too Large");
    char buffer[513]{};
    const size_t received = request->content_len;
    if (!read_body(request, buffer, received, esp_timer_get_time() + 2000000))
        return error(request, "incomplete_body", "400 Bad Request", true);
    if (std::memchr(buffer, 0, received) || std::strstr(buffer, "\\u0000"))
        return error(request, "invalid_json_string", "400 Bad Request");
    cJSON *body =
        received ? cJSON_ParseWithLengthOpts(buffer, received + 1, nullptr, true) : cJSON_CreateObject();
    if (!cJSON_IsObject(body)) {
        cJSON_Delete(body);
        return error(request, "invalid_json", "400 Bad Request");
    }
    if (std::strcmp(request->uri, "/api/restart") == 0)
        return restart(request, body);
    JsonResponse response;
    const auto result = monitor_action(request->uri, body, response);
    cJSON_Delete(body);
    const char *status = monitor_status(result);
    if (result == monitor::Error::None || result == monitor::Error::OutOfMemory)
        return send_json(request, response, status);
    response.clear();
    return error(request, monitor::error_name(result), status);
}
bool route(const char *uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t *)) {
    httpd_uri_t definition{};
    definition.uri = uri;
    definition.method = method;
    definition.handler = handler;
    return httpd_register_uri_handler(server, &definition) == ESP_OK;
}
} // namespace
bool initialize() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_uri_handlers = 8;
    config.max_open_sockets = 5;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = config.send_wait_timeout = 2;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE("http", "HTTP server could not start");
        return false;
    }
    if (!route("/", HTTP_GET, asset) || !route("/app.js", HTTP_GET, asset) ||
        !route("/style.css", HTTP_GET, asset) || !route("/favicon.ico", HTTP_GET, asset) ||
        !route("/api/*", HTTP_GET, api_get) || !route("/api/*", HTTP_POST, api_post)) {
        httpd_stop(server);
        server = nullptr;
        ESP_LOGE("http", "Cannot register HTTP routes");
        return false;
    }
    ESP_LOGI("http", "Monitor ready on port 80; open the Wi-Fi IP in a browser");
    return true;
}
} // namespace web_server
