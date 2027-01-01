#include "monitor_json.hpp"
#include "json_response.hpp"
#include "battery_ble.hpp"
#include "network_services.hpp"
#include "resource_metrics.hpp"
#include <cinttypes>
#include <cmath>
#include <cstdio>
#ifdef BATDOG_MONITOR_HOST_TEST
#include "monitor_test_sdk.hpp"
#else
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#endif

namespace monitor_json {
namespace {
constexpr char kCapacityError[] = "invalid_saved_capacity_not_erased";

uint64_t now_ms() {
    return esp_timer_get_time() / 1000;
}

void add_identity(JsonResponse &json, const monitor::Entry &entry) {
    char id[18], address[18];
    monitor::identity(entry.address, id, sizeof(id));
    monitor::address_text(entry.address, address, sizeof(address));
    json.string("id", id);
    json.string("address", address);
    json.number("address_type", entry.address.type);
    json.string("name", entry.alias);
    json.string("advertised_name", entry.advertised_name);
    json.string("app_suffix", entry.app_suffix);
}
void add_estimate(JsonResponse &json, const monitor::Store &store, size_t index, uint64_t now) {
    const auto &pack = store.runtime[index];
    const auto &stats = pack.analytics;
    const auto &cache = pack.cache;
    json.string("estimate_target", stats.direction() > 0 ? "full" : stats.direction() < 0 ? "empty" : "none");
    const double hours = cache.valid ? stats.estimate_hours(cache.sample, pack.nominal_ah) : -1;
    if (hours >= 0 && std::isfinite(hours) && !*cache.error && now - cache.sampled_ms <= store.stale_ms())
        json.number("estimate_hours", hours);
    else
        json.null("estimate_hours");
}
void add_analytics(JsonResponse &json, const monitor::Store &store, size_t index, uint64_t now) {
    const auto &pack = store.runtime[index];
    const auto &stats = pack.analytics;
    json.object("analytics");
    if (stats.minimum != analytics::kMissing) {
        json.number("minimum_soc_pct", stats.minimum);
        json.number("minimum_age_ms", now - stats.minimum_ms);
        const int64_t epoch = network_services::unix_ms_at(stats.minimum_ms);
        if (epoch > 0)
            json.number("minimum_unix_ms", double(epoch));
        else
            json.null("minimum_unix_ms");
    } else {
        json.null("minimum_soc_pct");
        json.null("minimum_age_ms");
        json.null("minimum_unix_ms");
    }
    json.boolean("discharge_session", stats.session);
    json.number("discharge_hours", stats.duration_ms(now) / 3600000.0);
    json.boolean("discharge_paused", stats.paused());
    json.boolean("discharge_interrupted", stats.interrupted);
    json.number("missed_checks", stats.failures);
    if (pack.nominal_ah == monitor::kUnavailableAh) {
        json.null("nominal_capacity_ah");
        json.string("capacity_source", "unavailable");
    } else {
        json.number("nominal_capacity_ah", pack.nominal_ah);
        json.string("capacity_source", "nominal_unverified_bms");
    }
    json.number("estimate_observations", stats.observations());
    add_estimate(json, store, index, now);
    json.object("history");
    json.number("slot_ms", analytics::kSlotMs);
    json.number("end_age_ms", now % analytics::kSlotMs);
    // Two hex characters per slot, ff=missing: bounded response without 144 cJSON nodes.
    char hex[analytics::kSlots * 2 + 1];
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < analytics::kSlots; ++i) {
        const auto soc = stats.history(now, i);
        hex[i * 2] = digits[soc >> 4];
        hex[i * 2 + 1] = digits[soc & 15];
    }
    hex[sizeof(hex) - 1] = 0;
    json.string("soc_hex", hex);
    json.end_object();
    json.end_object();
}
enum class View { Card, Detail, Serial };
void battery_json(JsonResponse &json, monitor::Store &store, size_t index, View view) {
    const auto &entry = store.config.entries[index];
    auto &pack = store.runtime[index];
    const auto &cache = pack.cache;
    const uint64_t now = now_ms();
    if (view != View::Serial)
        add_identity(json, entry);
    if (pack.nominal_ah == monitor::kUnavailableAh)
        json.string("capacity_error", kCapacityError);
    if (view != View::Serial) {
        // A read can precede the next scheduler tick. Keep the update even if JSON allocation failed.
        pack.analytics.expire(now, store.analytics_gap_ms());
        if (view == View::Detail)
            add_analytics(json, store, index, now);
        else
            add_estimate(json, store, index, now);
    }
    json.boolean("has_sample", cache.valid);
    json.boolean("pending", store.pending(entry.address));
    json.boolean("stale", !cache.valid || *cache.error || now - cache.sampled_ms > store.stale_ms());
    json.string("last_error", cache.error);
    if (view != View::Serial)
        json.string("activity", cache.valid ? monitor::activity(cache.sample.current_a) : "Unknown");
    if (cache.attempted_ms)
        json.number("last_attempt_age_ms", now - cache.attempted_ms);
    else
        json.null("last_attempt_age_ms");
    json.string("last_check_result", !cache.attempted_ms ? "never" : *cache.error ? "error" : "ok");
    if (store.interval_minutes && !store.pending(entry.address)) {
        const auto due = store.next_check_ms(index);
        json.number("next_check_in_ms", due > now ? due - now : 0);
    } else
        json.null("next_check_in_ms");
    if (view == View::Serial) {
        if (cache.valid)
            json.number("age_ms", now - cache.sampled_ms);
        else
            json.null("age_ms");
        json.number("index", index);
        return;
    }
    if (!cache.valid) {
        json.null("age_ms");
        json.null("soc_pct");
        json.null("voltage_v");
        json.null("current_a");
        return;
    }
    const auto &sample = cache.sample;
    json.number("age_ms", now - cache.sampled_ms);
    json.number("soc_pct", sample.soc_pct);
    json.number("voltage_v", sample.voltage_v);
    json.number("current_a", sample.current_a);
    if (view != View::Detail)
        return;
    json.string("current_sign_verification", "negative_discharge_confirmed_positive_charge_pending");
    json.string("provisional_fields",
                "capacity, SOH, temperature-slot meaning, raw status flags; not calibrated measurements");
    json.number("soh_raw", sample.soh_raw);
    json.number("remaining_ah", sample.remaining_ah);
    json.number("reported_capacity_ah", sample.reported_capacity_ah);
    json.number("cycles", sample.cycles);
    json.array("cells_v");
    for (double value : sample.cells_v)
        json.number(nullptr, value);
    json.end_array();
    json.array("temperature_slots_raw_c");
    for (int value : sample.temperatures_raw_c)
        json.number(nullptr, value);
    json.end_array();
    char protection[19];
    std::snprintf(protection, sizeof(protection), "0x%016" PRIx64, sample.protection_raw);
    json.string("protection_raw", protection);
    json.number("balancing_raw", sample.balancing_raw);
    json.number("heater_raw", sample.heater_raw);
}

void ble_status(JsonResponse &json) {
    json.boolean("ble_busy", battery_ble::is_busy());
    json.boolean("ble_faulted", battery_ble::is_faulted());
    if (const char *reason = battery_ble::last_cleanup_failure())
        json.string("ble_cleanup_error", reason);
}
} // namespace

void diagnostics(JsonResponse &json) {
    // Sample all three heap values before allocating the response block.
    multi_heap_info_t heap{};
    heap_caps_get_info(&heap, MALLOC_CAP_8BIT);
    json.object();
    json.string("firmware", esp_app_get_description()->version);
    json.number("uptime_ms", now_ms());
    json.string("reset_cause", resource_metrics::reset_name());
    json.number("heap_free", heap.total_free_bytes);
    json.number("heap_min", heap.minimum_free_bytes);
    json.number("largest_free_block", heap.largest_free_block);
    json.number("state_failures", resource_metrics::state_failures.load());
    json.boolean("ble_synced", battery_ble::is_synced());
    ble_status(json);
    json.end_object();
}

void snapshot(JsonResponse &json, monitor::Store &store, bool serial, const char *storage_error,
              bool interval_error) {
    json.object();
    json.string("firmware", esp_app_get_description()->version);
    json.number("uptime_ms", now_ms());
    json.number("heap_free", esp_get_free_heap_size());
    json.boolean("available", !storage_error);
    json.string("error", storage_error ? storage_error : "");
    ble_status(json);
    json.number("capacity", monitor::kMaxBatteries);
    json.number("freshness_ms", store.freshness_ms());
    json.number("stale_after_ms", store.stale_ms());
    json.object("monitoring");
    json.number("interval_minutes", store.interval_minutes);
    json.boolean("enabled", store.interval_minutes != 0);
    if (interval_error)
        json.string("interval_error", "invalid_saved_monitor_settings_not_erased");
    json.end_object();
    json.array("batteries");
    for (size_t i = 0; i < store.config.count; ++i) {
        json.object();
        battery_json(json, store, i, serial ? View::Serial : View::Card);
        json.end_object();
    }
    json.end_array();
    json.number("scan_generation", store.scan_generation);
    json.boolean("scan_pending", store.scan_pending());
    if (serial) {
        json.end_object();
        return;
    }
    json.array("operations");
    for (const auto &job : store.jobs) {
        if (!job.id)
            continue;
        json.object();
        json.number("id", job.id);
        json.string("kind", monitor::kind_name(job.kind));
        json.string("state", monitor::state_name(job.state));
        json.string("name", job.entry.alias);
        json.string("error", job.error);
        json.string("retry_error", job.retry_error);
        json.number("attempts", job.attempts);
        json.number("duration_ms", job.duration_ms);
        json.boolean("scheduled", job.scheduled);
        json.end_object();
    }
    json.end_array();
    json.array("discovered");
    for (size_t i = 0; i < store.discovered_count; ++i) {
        const auto &device = store.discovered[i];
        if (!device.candidate)
            continue;
        json.object();
        char address[18];
        monitor::address_text(device.address, address, sizeof(address));
        json.string("address", address);
        json.number("address_type", device.address.type);
        json.string("name", device.name);
        json.number("rssi", device.rssi);
        json.number("manufacturer_id", device.manufacturer);
        json.boolean("connectable", device.connectable);
        json.boolean("registered", store.find(device.address) >= 0);
        json.end_object();
    }
    json.end_array();
    json.end_object();
}

void detail(JsonResponse &json, monitor::Store &store, size_t index) {
    json.object();
    battery_json(json, store, index, View::Detail);
    json.end_object();
}

void capacities(JsonResponse &json, const monitor::Store &store) {
    json.object();
    json.array("batteries");
    for (size_t i = 0; i < store.config.count; ++i) {
        char id[18];
        monitor::identity(store.config.entries[i].address, id, sizeof(id));
        json.object();
        json.string("id", id);
        json.string("name", store.config.entries[i].alias);
        const auto nominal_ah = store.runtime[i].nominal_ah;
        if (nominal_ah == monitor::kUnavailableAh) {
            json.null("nominal_capacity_ah");
            json.string("capacity_error", kCapacityError);
        } else
            json.number("nominal_capacity_ah", nominal_ah);
        json.end_object();
    }
    json.end_array();
    json.end_object();
}

} // namespace monitor_json
