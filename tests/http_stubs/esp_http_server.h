#pragma once
#include <cstddef>
#include <cstdint>
using esp_err_t = int;
using httpd_handle_t = void *;
constexpr int ESP_OK = 0, ESP_FAIL = -1;
constexpr int HTTPD_RESP_USE_STRLEN = -1;
enum httpd_method_t { HTTP_GET, HTTP_POST };
struct httpd_req_t {
    const char *uri;
    size_t content_len;
    void *test_context;
};
using Handler = esp_err_t (*)(httpd_req_t *);
struct httpd_uri_t {
    const char *uri;
    httpd_method_t method;
    Handler handler;
    void *user_ctx;
};
struct httpd_config_t {
    unsigned stack_size, max_uri_handlers, max_open_sockets;
    bool lru_purge_enable;
    unsigned recv_wait_timeout, send_wait_timeout;
    bool (*uri_match_fn)(const char *, const char *, size_t);
};
#define HTTPD_DEFAULT_CONFIG()                                                                               \
    {                                                                                                        \
    }
esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *, const char *);
esp_err_t httpd_resp_set_status(httpd_req_t *, const char *);
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *);
esp_err_t httpd_resp_send(httpd_req_t *, const char *, int);
esp_err_t httpd_resp_send_chunk(httpd_req_t *, const char *, int);
esp_err_t httpd_resp_sendstr(httpd_req_t *, const char *);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *, const char *, char *, size_t);
int httpd_req_recv(httpd_req_t *, char *, size_t);
esp_err_t httpd_start(httpd_handle_t *, const httpd_config_t *);
esp_err_t httpd_stop(httpd_handle_t);
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *);
bool httpd_uri_match_wildcard(const char *, const char *, size_t);
