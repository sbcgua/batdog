#pragma once
#include <cstddef>
#include <cstdint>
#include "http_stubs/esp_http_server.h"
using nvs_handle_t = int;
using SemaphoreHandle_t = void *;
constexpr int ESP_ERR_NVS_NOT_FOUND = 2, NVS_READWRITE = 1, NVS_READONLY = 0;
constexpr int portMAX_DELAY = 0;
struct esp_app_desc_t {
    char version[32];
};
#define ESP_LOGI(tag, ...) ((void)(tag))
#define ESP_LOGE(tag, ...) ((void)(tag))
SemaphoreHandle_t xSemaphoreCreateMutex();
int xSemaphoreTake(SemaphoreHandle_t, int);
int xSemaphoreGive(SemaphoreHandle_t);
int64_t esp_timer_get_time();
uint32_t esp_get_free_heap_size();
constexpr int MALLOC_CAP_8BIT = 4;
struct multi_heap_info_t {
    size_t total_free_bytes, minimum_free_bytes, largest_free_block;
};
void heap_caps_get_info(multi_heap_info_t *, int);
const esp_app_desc_t *esp_app_get_description();
const char *esp_err_to_name(int);
esp_err_t nvs_flash_init();
esp_err_t nvs_open(const char *, int, nvs_handle_t *);
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *, size_t *);
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *, size_t);
esp_err_t nvs_get_u32(nvs_handle_t, const char *, uint32_t *);
esp_err_t nvs_set_u32(nvs_handle_t, const char *, uint32_t);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
