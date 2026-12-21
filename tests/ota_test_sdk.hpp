#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdio>
using esp_err_t = int;
constexpr int ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NVS_NOT_FOUND = 2, ESP_ERR_INVALID_SIZE = 3,
              ESP_ERR_NOT_FOUND = 4;
constexpr int NVS_READWRITE = 1, NVS_READONLY = 0, MALLOC_CAP_8BIT = 0;
using nvs_handle_t = int;
using httpd_handle_t = void *;
using esp_ota_handle_t = unsigned;
constexpr size_t OTA_WITH_SEQUENTIAL_WRITES = 0xfffffffe;
enum esp_ota_img_states_t {
    ESP_OTA_IMG_UNDEFINED,
    ESP_OTA_IMG_NEW,
    ESP_OTA_IMG_PENDING_VERIFY,
    ESP_OTA_IMG_VALID
};
struct esp_partition_t {
    size_t size;
    const char *label;
};
struct esp_app_desc_t {
    char version[32];
};
struct httpd_req_t {
    size_t content_len;
    void *test;
};
enum httpd_method_t { HTTP_GET, HTTP_POST };
struct httpd_uri_t {
    const char *uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t *);
};
struct httpd_ssl_config_t {
    struct {
        unsigned max_open_sockets, max_uri_handlers, stack_size, recv_wait_timeout, send_wait_timeout;
        bool lru_purge_enable;
    } httpd;
    unsigned tls_handshake_timeout_ms;
    const uint8_t *servercert, *prvtkey_pem;
    size_t servercert_len, prvtkey_len;
};
#define HTTPD_SSL_CONFIG_DEFAULT()                                                                           \
    {                                                                                                        \
    }
#define ESP_LOGI(tag, ...) ((void)(tag))
#define ESP_LOGW(tag, ...) ((void)(tag))
#define ESP_LOGE(tag, ...) ((void)(tag))
struct mbedtls_sha256_context {
    uint8_t digest[32];
    size_t n;
};
// Deterministic seam for control-flow tests; Python TLS/image tests exercise real
// cryptography. No claim that this fake hash is cryptographically meaningful.
inline void mbedtls_sha256_init(mbedtls_sha256_context *s) {
    std::memset(s, 0, sizeof(*s));
}
inline void mbedtls_sha256_free(mbedtls_sha256_context *) {
}
inline int mbedtls_sha256_starts(mbedtls_sha256_context *s, int) {
    mbedtls_sha256_init(s);
    return 0;
}
inline int mbedtls_sha256_update(mbedtls_sha256_context *s, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        size_t at = s->n++ % 32;
        s->digest[at] = uint8_t(s->digest[at] * 33 + p[i]);
    }
    return 0;
}
inline int mbedtls_sha256_finish(mbedtls_sha256_context *s, uint8_t *p) {
    std::memcpy(p, s->digest, 32);
    return 0;
}
inline int mbedtls_sha256(const uint8_t *p, size_t n, uint8_t *out, int) {
    mbedtls_sha256_context s{};
    mbedtls_sha256_update(&s, p, n);
    return mbedtls_sha256_finish(&s, out);
}
struct mbedtls_pk_context {};
struct mbedtls_x509_crt {
    mbedtls_pk_context pk;
};
inline void mbedtls_x509_crt_init(mbedtls_x509_crt *) {
}
inline void mbedtls_pk_init(mbedtls_pk_context *) {
}
inline void mbedtls_x509_crt_free(mbedtls_x509_crt *) {
}
inline void mbedtls_pk_free(mbedtls_pk_context *) {
}
inline int mbedtls_x509_crt_parse_der(mbedtls_x509_crt *, const uint8_t *, size_t) {
    return 0;
}
inline int mbedtls_pk_parse_key(mbedtls_pk_context *, const uint8_t *, size_t, const uint8_t *, size_t,
                                int (*)(void *, unsigned char *, size_t), void *) {
    return 0;
}
inline int mbedtls_pk_check_pair(mbedtls_pk_context *, mbedtls_pk_context *,
                                 int (*)(void *, unsigned char *, size_t), void *) {
    return 0;
}
inline int mbedtls_base64_encode(unsigned char *out, size_t, size_t *n, const uint8_t *, size_t) {
    out[0] = 0;
    *n = 0;
    return 0;
}
esp_err_t nvs_open(const char *, int, nvs_handle_t *);
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *, size_t *);
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *, size_t);
esp_err_t nvs_erase_key(nvs_handle_t, const char *);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
void esp_fill_random(void *, size_t);
int64_t esp_timer_get_time();
uint32_t esp_get_free_heap_size();
uint32_t esp_get_minimum_free_heap_size();
size_t heap_caps_get_largest_free_block(int);
int esp_reset_reason();
void esp_restart();
const esp_app_desc_t *esp_app_get_description();
const esp_partition_t *esp_ota_get_running_partition();
const esp_partition_t *esp_ota_get_next_update_partition(const void *);
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *);
esp_err_t esp_partition_get_sha256(const esp_partition_t *, uint8_t *);
esp_err_t esp_ota_begin(const esp_partition_t *, size_t, esp_ota_handle_t *);
esp_err_t esp_ota_write(esp_ota_handle_t, const void *, size_t);
esp_err_t esp_ota_abort(esp_ota_handle_t);
esp_err_t esp_ota_end(esp_ota_handle_t);
esp_err_t esp_ota_set_boot_partition(const esp_partition_t *);
esp_err_t esp_ota_mark_app_valid_cancel_rollback();
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot();
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *, const char *, char *, size_t);
int httpd_req_recv(httpd_req_t *, char *, size_t);
esp_err_t httpd_resp_set_status(httpd_req_t *, const char *);
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *);
esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *, const char *);
esp_err_t httpd_resp_sendstr(httpd_req_t *, const char *);
esp_err_t httpd_ssl_start(httpd_handle_t *, httpd_ssl_config_t *);
esp_err_t httpd_ssl_stop(httpd_handle_t);
esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *);
