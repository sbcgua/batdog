#include "battery_diagnostics.hpp"
#include <cinttypes>
#include <cstdio>
#include "cJSON.h"
#ifndef BATDOG_BLE_HOST_TEST
#include "esp_log.h"
#endif

namespace battery_ble::diagnostics {
namespace {
constexpr char kTag[] = "battery_ble";
void json_line(const char *prefix, cJSON *object) {
    if (!object) {
        ESP_LOGE(kTag, "Cannot allocate JSON output");
        return;
    }
    char *text = cJSON_PrintUnformatted(object);
    if (text) {
        std::printf("%s %s\n", prefix, text);
        std::fflush(stdout);
        cJSON_free(text);
    } else {
        ESP_LOGE(kTag, "Cannot format JSON output");
    }
    cJSON_Delete(object);
}

void address_text(const ble_addr_t &address, char *out, size_t size) {
    std::snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X", address.val[5], address.val[4], address.val[3],
                  address.val[2], address.val[1], address.val[0]);
}

void hex_text(const uint8_t *bytes, size_t size, char *out) {
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 15];
    }
    out[2 * size] = '\0';
}

void print_trace(const NotificationTrace &trace, const char *address, const redodo::Frame &response,
                 size_t discarded) {
    std::array<char, redodo::kMaxFrame * 2 + 1> hex{};
    size_t offset = 0;
    for (size_t i = 0; i < trace.count; ++i) {
        const unsigned length = trace.lengths[i];
        hex_text(trace.bytes.data() + offset, length, hex.data());
        offset += length;
        std::printf("ble_rx {\"notification\":%u,\"bytes\":%u,\"hex\":\"%s\"}\n", unsigned(i + 1), length,
                    hex.data());
    }
    if (trace.count < trace.received)
        ESP_LOGW(kTag, "Notification capture truncated");
    if (!response.size)
        return;
    hex_text(response.bytes.data(), response.size, hex.data());
    std::printf("ble_frame {\"address\":\"%s\",\"hex\":\"%s\",\"bytes\":%u,"
                "\"notifications\":%u,\"discarded_bytes\":%u}\n",
                address, hex.data(), unsigned(response.size), trace.received, unsigned(discarded));
}

template <typename Values> bool add_numbers(cJSON *json, const char *key, const Values &values) {
    auto *array = cJSON_AddArrayToObject(json, key);
    if (!array)
        return false;
    for (auto value : values) {
        if (!cJSON_AddItemToArray(array, cJSON_CreateNumber(value)))
            return false;
    }
    return true;
}

void print_sample(const char *address, const redodo::Sample &sample) {
    char protection[19];
    std::snprintf(protection, sizeof(protection), "0x%016" PRIx64, sample.protection_raw);
    auto *json = cJSON_CreateObject();
    if (json && cJSON_AddStringToObject(json, "address", address) &&
        cJSON_AddStringToObject(json, "verification", "provisional_until_app_comparison") &&
        cJSON_AddNumberToObject(json, "voltage_v", sample.voltage_v) &&
        cJSON_AddNumberToObject(json, "current_a", sample.current_a) &&
        cJSON_AddStringToObject(json, "current_sign", "unverified") &&
        cJSON_AddNumberToObject(json, "soc_pct", sample.soc_pct) &&
        cJSON_AddNumberToObject(json, "soh_raw", sample.soh_raw) &&
        cJSON_AddNumberToObject(json, "remaining_ah", sample.remaining_ah) &&
        cJSON_AddNumberToObject(json, "reported_capacity_ah", sample.reported_capacity_ah) &&
        cJSON_AddNumberToObject(json, "cycles", sample.cycles) &&
        add_numbers(json, "cells_v", sample.cells_v) &&
        add_numbers(json, "temperature_slots_raw_c", sample.temperatures_raw_c) &&
        cJSON_AddStringToObject(json, "protection_raw", protection) &&
        cJSON_AddNumberToObject(json, "balancing_raw", sample.balancing_raw) &&
        cJSON_AddNumberToObject(json, "heater_raw", sample.heater_raw)) {
        json_line("battery_sample", json);
    } else {
        cJSON_Delete(json);
        ESP_LOGW(kTag, "Skipping incomplete sample diagnostics");
    }
}

} // namespace

void print_device(size_t index, const discovery::Device &device) {
    char address[18];
    address_text(device.address, address, sizeof(address));
    auto *json = cJSON_CreateObject();
    if (!json || !cJSON_AddNumberToObject(json, "index", index + 1) ||
        !cJSON_AddStringToObject(json, "address", address) ||
        !cJSON_AddNumberToObject(json, "address_type", device.address.type) ||
        !cJSON_AddNumberToObject(json, "rssi", device.rssi) ||
        !cJSON_AddStringToObject(json, "name", device.name) ||
        !cJSON_AddBoolToObject(json, "connectable", device.connectable) ||
        !cJSON_AddBoolToObject(json, "candidate", device.candidate) ||
        !cJSON_AddNumberToObject(json, "manufacturer_id", device.manufacturer)) {
        cJSON_Delete(json);
        return;
    }
    auto *services = cJSON_AddArrayToObject(json, "services");
    for (size_t i = 0; services && i < device.service_count; ++i) {
        char uuid[BLE_UUID_STR_LEN];
        ble_uuid_to_str(&device.services[i].u, uuid);
        if (!cJSON_AddItemToArray(services, cJSON_CreateString(uuid))) {
            cJSON_Delete(json);
            return;
        }
    }
    if (services)
        json_line("ble_device", json);
    else
        cJSON_Delete(json);
}

void print_read(const ble_addr_t &address, const NotificationTrace &trace, const redodo::Frame &frame,
                size_t discarded, const redodo::Sample *sample) {
    char text[18];
    address_text(address, text, sizeof(text));
    print_trace(trace, text, frame, discarded);
    if (sample)
        print_sample(text, *sample);
}

void print_result(const battery::Result &completion, unsigned index, size_t device_count) {
    const auto error = completion.error;
    // Operation names and error codes are firmware constants. Report
    // completion even when optional diagnostic JSON could not be built.
    std::printf("ble_result {\"operation\":\"%s\",\"status\":\"%s\","
                "\"index\":%u,\"devices\":%u,\"duration_ms\":%" PRIu32 "%s%s%s}\n",
                completion.scan ? "scan" : "read", error ? "error" : "ok", index, unsigned(device_count),
                completion.duration_ms, error ? ",\"error\":\"" : "", error ? error.text() : "",
                error ? "\"" : "");
    std::fflush(stdout);
}
} // namespace battery_ble::diagnostics
