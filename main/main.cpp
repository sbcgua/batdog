#include "resource_metrics.hpp"
#include <array>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "battery_ble.hpp"
#include "board.hpp"
#include "wifi_network.hpp"
#include "monitor_service.hpp"
#include "web_server.hpp"
#include "ota_service.hpp"
#include "network_services.hpp"

#include "driver/uart.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_err.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_rom_uart.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

const char *resource_metrics::reset_name() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:
            return "power_on";
        case ESP_RST_EXT:
            return "external";
        case ESP_RST_SW:
            return "software";
        case ESP_RST_PANIC:
            return "panic";
        case ESP_RST_INT_WDT:
            return "interrupt_watchdog";
        case ESP_RST_TASK_WDT:
            return "task_watchdog";
        case ESP_RST_WDT:
            return "watchdog";
        case ESP_RST_DEEPSLEEP:
            return "deep_sleep";
        case ESP_RST_BROWNOUT:
            return "brownout";
        case ESP_RST_SDIO:
            return "sdio";
        default:
            return "unknown";
    }
}

namespace {
constexpr char kTag[] = "batdog";
constexpr auto kUart = UART_NUM_0;
constexpr size_t kMaxToken = 48;

void reply(const char *text) {
    std::printf("%s\n", text);
    std::fflush(stdout);
}

bool valid_token(const char *token) {
    const size_t length = std::strlen(token);
    if (length == 0 || length > kMaxToken)
        return false;
    for (size_t i = 0; i < length; ++i) {
        const char c = token[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
              c == '_'))
            return false;
    }
    return true;
}

void command(const char *line) {
    if (ota_service::command(line))
        return;
    if (ota_service::maintenance() && std::strcmp(line, "status") && std::strncmp(line, "ping", 4)) {
        reply("error ota_busy");
        return;
    }
    if (wifi_network::command(line))
        return;
    if (monitor_service::command(line))
        return;
    if (network_services::command(line))
        return;
    if (std::strcmp(line, "ping") == 0) {
        reply("pong");
    } else if (std::strncmp(line, "ping ", 5) == 0) {
        if (!valid_token(line + 5)) {
            reply("error invalid_ping_token");
            return;
        }
        std::printf("pong %s\n", line + 5);
        std::fflush(stdout);
    } else if (std::strcmp(line, "status") == 0) {
        std::printf("status board=%s uptime_ms=%" PRId64 " heap_free=%" PRIu32 " heap_min=%" PRIu32 "\n",
                    board::kName, esp_timer_get_time() / 1000, esp_get_free_heap_size(),
                    esp_get_minimum_free_heap_size());
        std::fflush(stdout);
    } else if (std::strcmp(line, "reboot") == 0) {
        ESP_LOGI(kTag, "Software reboot requested through serial console");
        reply("rebooting");
        // Let both the acknowledgement and log leave the UART before resetting.
        uart_wait_tx_done(kUart, pdMS_TO_TICKS(200));
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    } else if (std::strcmp(line, "ble scan") == 0) {
        reply(battery_ble::admission_text(battery_ble::scan()));
    } else if (std::strcmp(line, "ble status") == 0) {
        battery_ble::status();
    } else if (std::strncmp(line, "ble read ", 9) == 0) {
        char *end = nullptr;
        const auto index = std::strtoul(line + 9, &end, 10);
        if (end == line + 9 || *end != '\0' || index == 0 || index > 32) {
            reply("error invalid_scan_index");
        } else {
            reply(battery_ble::admission_text(battery_ble::read(static_cast<unsigned>(index))));
        }
    } else if (std::strcmp(line, "help") == 0) {
        reply(
            "commands: ping [token], status, reboot, ble status, ble scan, ble read <index>, wifi status, ota status, monitor status, monitor interval <0..60>, monitor capacity <id> <Ah>, network status, network hostname <name>, network ntp <router|server>, help; setup: tools/wifi.py, tools/ota.py; settings: tools/settings.py");
    } else {
        // Do not echo arbitrary input: future configuration commands may contain secrets.
        reply("error unknown_command");
    }
}
} // namespace

extern "C" void app_main() {
    // Preserve SDK startup output already queued on the ROM console UART.
    std::fflush(stdout);
    esp_rom_output_tx_wait_idle(0);
    uart_config_t config{};
    config.baud_rate = 115200;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(kUart, &config));
    ESP_ERROR_CHECK(
        uart_set_pin(kUart, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(kUart, 1024, 0, 0, nullptr, 0));

    esp_chip_info_t chip{};
    esp_chip_info(&chip);
    uint32_t flash_bytes = 0;
    uint32_t configured_flash_bytes = 0;
    ESP_ERROR_CHECK(esp_flash_get_physical_size(nullptr, &flash_bytes));
    ESP_ERROR_CHECK(esp_flash_get_size(nullptr, &configured_flash_bytes));
    const auto *app = esp_app_get_description();
    ESP_LOGI(kTag, "Boot: board=%s firmware=%s IDF=%s built=%s %s", board::kName, app->version,
             esp_get_idf_version(), app->date, app->time);
    ESP_LOGI(kTag, "Hardware: target=esp32 model=%d revision=%d cores=%d flash_bytes=%" PRIu32,
             static_cast<int>(chip.model), chip.revision, chip.cores, flash_bytes);
    ESP_LOGI(kTag, "Configured flash limit=%" PRIu32 " bytes; UART0=115200 8N1", configured_flash_bytes);
    ESP_LOGI(kTag, "Reset: %s (%d); free_heap=%" PRIu32 "; PSRAM is not required",
             resource_metrics::reset_name(), static_cast<int>(esp_reset_reason()), esp_get_free_heap_size());
    if (flash_bytes < 4U * 1024U * 1024U) {
        ESP_LOGE(kTag, "This partition layout requires at least 4 MiB flash");
        reply("error flash_too_small");
        return;
    }
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
    const bool ble_ok = battery_ble::initialize();
    if (!ble_ok) {
        ESP_LOGE(kTag, "BLE unavailable; serial diagnostics remain usable");
    }
    const bool wifi_ok = wifi_network::initialize();
    if (!wifi_ok) {
        ESP_LOGE(kTag, "Wi-Fi unavailable; BLE and serial diagnostics remain usable");
    }
    if (!network_services::initialize())
        ESP_LOGE(kTag, "Network settings unavailable; monitoring remains usable");
    const bool monitor_ok = monitor_service::initialize();
    if (!monitor_ok)
        ESP_LOGE(kTag, "Battery registry unavailable; HTTP will report the error");
    const bool web_ok = web_server::initialize();
    if (!web_ok)
        ESP_LOGE(kTag, "HTTP unavailable; USB diagnostics remain usable");
    const bool ota_ok = ota_service::initialize();
    if (!ota_ok)
        ESP_LOGE(kTag, "OTA unavailable; USB setup remains usable");
    ESP_LOGI(kTag, "Serial ready at 115200 8N1; type help for commands");
    std::printf("ready board=%s firmware=%s protocol=1\n", board::kName, app->version);
    std::fflush(stdout);

    std::array<char, 128> line{};
    int64_t next_stack_sample = 0;
    size_t length = 0;
    bool discard = false;
    while (true) {
        esp_task_wdt_reset();
        ota_service::poll(ble_ok && wifi_ok && monitor_ok && web_ok && ota_ok);
        monitor_service::poll();
        network_services::poll();
        wifi_network::poll_serial();
        if (esp_timer_get_time() >= next_stack_sample) {
            resource_metrics::main_task.sample();
            next_stack_sample = esp_timer_get_time() + 10000000;
        }
        uint8_t byte = 0;
        const int received = uart_read_bytes(kUart, &byte, 1, pdMS_TO_TICKS(100));
        if (received < 0) {
            ESP_LOGE(kTag, "UART receive failed");
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (received == 0)
            continue;
        if (byte == '\r' || byte == '\n') {
            if (!discard && length > 0) {
                line[length] = '\0';
                command(line.data());
            }
            wifi_network::clear_buffer(line.data(), line.size());
            length = 0;
            discard = false;
        } else if (!discard) {
            if (byte < 32 || byte > 126) {
                reply("error invalid_input");
                discard = true;
            } else if (length == line.size() - 1) {
                reply("error line_too_long");
                discard = true;
            } else {
                line[length++] = static_cast<char>(byte);
            }
        }
    }
}
