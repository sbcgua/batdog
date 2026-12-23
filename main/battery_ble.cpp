#include "resource_metrics.hpp"
#include "battery_ble.hpp"
#include "battery_discovery.hpp"
#include "battery_diagnostics.hpp"
#include "redodo_protocol.hpp"

#include <array>
#include <atomic>
#include <cstdio>

#ifdef BATDOG_BLE_HOST_TEST
#include "ble_test_sdk.hpp"
#else
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_att.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs_flash.h"
#include "os/os_mbuf.h"
#endif

namespace battery_ble {
namespace {
constexpr char kTag[] = "battery_ble";
constexpr int kScanMs = 8000;
constexpr EventBits_t kSynced = BIT0;
constexpr EventBits_t kDone = BIT1;
constexpr EventBits_t kDisconnected = BIT2;
constexpr EventBits_t kFrame = BIT3;
const ble_uuid16_t kRx = BLE_UUID16_INIT(0xffe1);
const ble_uuid16_t kTx = BLE_UUID16_INIT(0xffe2);
const ble_uuid16_t kCccd = BLE_UUID16_INIT(0x2902);

enum class Kind { Scan, Read, AddressRead };
struct Operation {
    Kind kind;
    unsigned index;
    battery::Discovery device{};
    battery::Completion callback = nullptr;
    void *context = nullptr;
};
EventGroupHandle_t events = nullptr;
SemaphoreHandle_t rx_mutex = nullptr;
QueueHandle_t operations = nullptr;
std::atomic<bool> initialized{false}, busy{false}, faulted{false};
std::atomic<const char *> last_cleanup_error{nullptr};
enum class ConnectState { Idle, Starting, Waiting };
std::atomic<ConnectState> connect_state{ConnectState::Idle};
bool connect_pending() {
    return connect_state.load() != ConnectState::Idle;
}
std::atomic<uintptr_t> generation{0};
std::atomic<uint16_t> connection{BLE_HS_CONN_HANDLE_NONE};
std::atomic<int> operation_status{0};
std::atomic<bool> awaiting_frame{false};
std::atomic<uint8_t> own_address_type{0};
discovery::Table table;
bool serial_scan_valid = false;
uint16_t service_start = 0, service_end = 0, rx_handle = 0, rx_end = 0, tx_handle = 0, cccd_handle = 0;
uint8_t tx_properties = 0, rx_properties = 0;
redodo::Assembler assembler;
redodo::Frame response;

diagnostics::NotificationTrace *capture = nullptr; // Protected by rx_mutex.

void *cookie() {
    return reinterpret_cast<void *>(generation.load());
}
bool current(void *arg) {
    return reinterpret_cast<uintptr_t>(arg) == generation.load();
}
// Retire the previous operation under the same mutex as its callbacks.
// Never call NimBLE or wait for events while holding this mutex.
struct CallbackLock {
    CallbackLock() { xSemaphoreTake(rx_mutex, portMAX_DELAY); }
    ~CallbackLock() { xSemaphoreGive(rx_mutex); }
};

void cleanup_failed(const char *reason) {
    last_cleanup_error = reason;
    faulted = true;
}

void done(int status) {
    operation_status = status;
    xEventGroupSetBits(events, kDone);
}

void begin_stage() {
    operation_status = 0;
    xEventGroupClearBits(events, kDone);
}

bool wait_stage(const char *stage, int milliseconds = 6000) {
    const auto flags =
        xEventGroupWaitBits(events, kDone | kDisconnected, pdTRUE, pdFALSE, pdMS_TO_TICKS(milliseconds));
    if ((flags & kDisconnected) || !(flags & kDone) || operation_status.load() != 0) {
        ESP_LOGW(kTag, "%s failed: status=%d disconnected=%d timeout=%d", stage, operation_status.load(),
                 !!(flags & kDisconnected), !(flags & kDone));
        return false;
    }
    return true;
}

bool stage_result(int rc, const char *stage, int milliseconds = 6000) {
    if (rc != 0) {
        ESP_LOGW(kTag, "%s could not start: status=%d", stage, rc);
        return false;
    }
    return wait_stage(stage, milliseconds);
}

int scan_event(ble_gap_event *event, void *arg) {
    // A callback can already be in flight when the worker cancels discovery.
    // Retire its cookie under the same lock before reusing the device table.
    xSemaphoreTake(rx_mutex, portMAX_DELAY);
    if (current(arg)) {
        if (event->type == BLE_GAP_EVENT_DISC)
            table.advertisement(event->disc);
        if (event->type == BLE_GAP_EVENT_DISC_COMPLETE)
            done(event->disc_complete.reason);
    }
    xSemaphoreGive(rx_mutex);
    return 0;
}

int gap_event(ble_gap_event *event, void *arg) {
    bool terminate_late = false;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT: {
            CallbackLock lock;
            if (!current(arg))
                break;
            if (event->connect.status == 0) {
                connection = event->connect.conn_handle;
                // A successful connection can beat cancellation, even after
                // the worker timed out. Keep its handle until it is gone.
                terminate_late = faulted.load();
            }
            connect_state = ConnectState::Idle;
            done(event->connect.status);
            break;
        }
        case BLE_GAP_EVENT_DISCONNECT: {
            CallbackLock lock;
            if (!current(arg))
                break;
            // A peer can drop during setup, before CONNECT reports a handle.
            if (!connect_pending() && event->disconnect.conn.conn_handle != connection.load())
                break;
            connection = BLE_HS_CONN_HANDLE_NONE;
            connect_state = ConnectState::Idle;
            xEventGroupSetBits(events, kDisconnected);
            break;
        }
        case BLE_GAP_EVENT_NOTIFY_RX: {
            if (!current(arg) || !awaiting_frame.load())
                break;
            const auto *buffer = event->notify_rx.om;
            if (!buffer) {
                ESP_LOGW(kTag, "Ignoring notification without a receive buffer");
                break;
            }
            // Notification payloads need not retain a packet header. Measure the
            // actual chain instead of reading OS_MBUF_PKTLEN's header metadata.
            const size_t length = os_mbuf_len(buffer);
            std::array<uint8_t, redodo::kMaxFrame> bytes{};
            if (length > bytes.size() || os_mbuf_copydata(buffer, 0, length, bytes.data()) != 0) {
                ESP_LOGW(kTag, "Ignoring oversized/unreadable notification: %u bytes", unsigned(length));
                break;
            }
            xSemaphoreTake(rx_mutex, portMAX_DELAY);
            if (current(arg) && awaiting_frame.load() && event->notify_rx.attr_handle == rx_handle &&
                event->notify_rx.conn_handle == connection.load()) {
                if (capture)
                    capture->append(bytes.data(), length);
                for (size_t i = 0; i < length; ++i) {
                    if (assembler.push(bytes[i], response)) {
                        awaiting_frame = false;
                        xEventGroupSetBits(events, kFrame);
                        break;
                    }
                }
            }
            xSemaphoreGive(rx_mutex);
            break;
        }
        default:
            break;
    }
    if (terminate_late)
        ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
}

int services_cb(uint16_t handle, const ble_gatt_error *error, const ble_gatt_svc *service, void *arg) {
    CallbackLock lock;
    if (!current(arg) || handle != connection.load())
        return 0;
    if (error->status == 0 && service) {
        if (ble_uuid_cmp(&service->uuid.u, &discovery::kService.u) == 0) {
            service_start = service->start_handle;
            service_end = service->end_handle;
        }
    } else {
        done(error->status == BLE_HS_EDONE ? 0 : error->status);
    }
    return 0;
}

int characteristics_cb(uint16_t handle, const ble_gatt_error *error, const ble_gatt_chr *chr, void *arg) {
    CallbackLock lock;
    if (!current(arg) || handle != connection.load())
        return 0;
    if (error->status == 0 && chr) {
        if (rx_handle && chr->def_handle > rx_handle && chr->def_handle <= rx_end)
            rx_end = chr->def_handle - 1;
        if (ble_uuid_cmp(&chr->uuid.u, &kRx.u) == 0) {
            rx_handle = chr->val_handle;
            rx_end = service_end;
            rx_properties = chr->properties;
        }
        if (ble_uuid_cmp(&chr->uuid.u, &kTx.u) == 0) {
            tx_handle = chr->val_handle;
            tx_properties = chr->properties;
        }
    } else {
        done(error->status == BLE_HS_EDONE ? 0 : error->status);
    }
    return 0;
}

int descriptors_cb(uint16_t handle, const ble_gatt_error *error, uint16_t, const ble_gatt_dsc *descriptor,
                   void *arg) {
    CallbackLock lock;
    if (!current(arg) || handle != connection.load())
        return 0;
    if (error->status == 0 && descriptor) {
        if (ble_uuid_cmp(&descriptor->uuid.u, &kCccd.u) == 0)
            cccd_handle = descriptor->handle;
    } else {
        done(error->status == BLE_HS_EDONE ? 0 : error->status);
    }
    return 0;
}

int write_cb(uint16_t handle, const ble_gatt_error *error, ble_gatt_attr *, void *arg) {
    CallbackLock lock;
    if (current(arg) && handle == connection.load())
        done(error->status);
    return 0;
}

void host_task(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void host_reset(int reason) {
    xEventGroupClearBits(events, kSynced);
    connection = BLE_HS_CONN_HANDLE_NONE;
    // A reset can precede acceptance while ble_gap_connect is still starting.
    // Only an already accepted procedure is known to have been cancelled.
    auto waiting = ConnectState::Waiting;
    connect_state.compare_exchange_strong(waiting, ConnectState::Idle);
    xEventGroupSetBits(events, kDisconnected);
    ESP_LOGE(kTag, "NimBLE reset: reason=%d", reason);
}

void host_sync() {
    uint8_t address_type = 0;
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0)
        rc = ble_hs_id_infer_auto(0, &address_type);
    if (rc != 0) {
        xEventGroupClearBits(events, kSynced);
        ESP_LOGE(kTag, "Cannot establish local BLE identity: %d", rc);
        return;
    }
    own_address_type = address_type;
    xEventGroupSetBits(events, kSynced);
    ESP_LOGI(kTag, "BLE ready; use ble scan, then ble read <index>");
}

bool stop_scan() {
    // NimBLE fully stops discovery on successful cancellation. The timer or
    // host reset may also have stopped it before this task got to cancel.
    if (!ble_gap_disc_active())
        return true;
    const int rc = ble_gap_disc_cancel();
    if (rc == 0 || !ble_gap_disc_active())
        return true;
    ESP_LOGW(kTag, "Discovery still active after cancel: %d", rc);
    xEventGroupWaitBits(events, kDone | kDisconnected, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000));
    return !ble_gap_disc_active();
}

const char *run_scan(bool print_devices) {
    table.reset();
    ble_gap_disc_params params{};
    params.passive = 0; // Obtain names and services supplied in scan responses too.
    params.filter_duplicates = 0;
    begin_stage();
    const int rc = ble_gap_disc(own_address_type, kScanMs, &params, scan_event, cookie());
    if (rc != 0) {
        ESP_LOGW(kTag, "Scan start failed: %d", rc);
        return "scan_start_failed";
    }
    const bool completed = wait_stage("scan", kScanMs + 2000);
    if (!completed && !stop_scan()) {
        ESP_LOGE(kTag, "Cannot confirm discovery stopped");
        cleanup_failed("scan_cancel_failed");
    }
    xSemaphoreTake(rx_mutex, portMAX_DELAY);
    generation.fetch_add(1);
    xSemaphoreGive(rx_mutex);
    if (!completed) {
        table.count = 0;
        return "scan_timeout_or_reset";
    }
    if (print_devices) {
        for (size_t i = 0; i < table.count; ++i)
            diagnostics::print_device(i, table.devices[i]);
    }
    ESP_LOGI(kTag, "Scan complete: %u devices; %u reports dropped at capacity", unsigned(table.count),
             table.dropped);
    return nullptr;
}

// Only the current owner of busy may reconcile our cached handle. NimBLE
// removes the host entry before delivering the disconnect callback.
bool link_gone() {
    const auto handle = connection.load();
    if (handle == BLE_HS_CONN_HANDLE_NONE)
        return true;
    if (ble_gap_conn_find(handle, nullptr) != BLE_HS_ENOTCONN)
        return false;
    connection = BLE_HS_CONN_HANDLE_NONE;
    return true;
}

bool disconnect() {
    awaiting_frame = false;
    if (connect_pending()) {
        // Inactive can also mean CONNECT is still being delivered. Wait for
        // its result before deciding whether there is a link to terminate.
        if (ble_gap_conn_active())
            ble_gap_conn_cancel();
        if (connect_pending())
            xEventGroupWaitBits(events, kDone | kDisconnected, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000));
        CallbackLock lock;
        if (connect_pending()) {
            cleanup_failed("connect_cancel_timeout");
            return false;
        }
    }

    const auto handle = connection.load();
    if (handle == BLE_HS_CONN_HANDLE_NONE)
        return true;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const int rc = ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
        if (link_gone())
            return true;
        const bool terminating = rc == 0 || rc == BLE_HS_EALREADY;
        xEventGroupWaitBits(events, kDisconnected, pdTRUE, pdFALSE, pdMS_TO_TICKS(terminating ? 3000 : 200));
        if (link_gone())
            return true;
        if (terminating || attempt == 1) {
            ESP_LOGE(kTag, "Disconnect unresolved: status=%d", rc);
            cleanup_failed(terminating ? "disconnect_timeout" : "disconnect_start_failed");
            return false;
        }
    }
    return false;
}

const char *request_status() {
    // The only battery command emitted by this firmware: known status query 0x13.
    if (tx_properties & BLE_GATT_CHR_PROP_WRITE) {
        begin_stage();
        const int rc = ble_gattc_write_flat(connection.load(), tx_handle, redodo::kStatusRequest.data(),
                                            redodo::kStatusRequest.size(), write_cb, cookie());
        if (!stage_result(rc, "status_write"))
            return "status_write_failed";
    } else {
        const int rc = ble_gattc_write_no_rsp_flat(
            connection.load(), tx_handle, redodo::kStatusRequest.data(), redodo::kStatusRequest.size());
        if (rc != 0)
            return "status_write_failed";
    }
    const auto flags =
        xEventGroupWaitBits(events, kFrame | kDisconnected, pdFALSE, pdFALSE, pdMS_TO_TICKS(8000));
    return (flags & kFrame) ? nullptr : "response_timeout_or_disconnect";
}

battery::Error query(const ble_addr_t &address, redodo::Sample &sample, bool capture_enabled) {
    service_start = service_end = rx_handle = rx_end = tx_handle = cccd_handle = 0;
    rx_properties = tx_properties = 0;
    begin_stage();
    connect_state = ConnectState::Starting;
    int rc = ble_gap_connect(own_address_type, &address, 10000, nullptr, gap_event, cookie());
    // A synchronous callback may already have moved Starting to Idle.
    auto starting = ConnectState::Starting;
    connect_state.compare_exchange_strong(starting, rc == 0 ? ConnectState::Waiting : ConnectState::Idle);
    if (!stage_result(rc, "connect", 12000))
        return battery::Error::connect_failed();
    begin_stage();
    rc = ble_gattc_disc_all_svcs(connection.load(), services_cb, cookie());
    if (!stage_result(rc, "services"))
        return battery::Error::diagnostic("service_discovery_failed");
    if (!service_start)
        return battery::Error::diagnostic("ffe0_service_missing");
    begin_stage();
    rc = ble_gattc_disc_all_chrs(connection.load(), service_start, service_end, characteristics_cb, cookie());
    if (!stage_result(rc, "characteristics"))
        return battery::Error::diagnostic("characteristic_discovery_failed");
    if (!rx_handle || !tx_handle || !(rx_properties & BLE_GATT_CHR_PROP_NOTIFY) ||
        !(tx_properties & (BLE_GATT_CHR_PROP_WRITE | BLE_GATT_CHR_PROP_WRITE_NO_RSP)))
        return battery::Error::diagnostic("required_characteristics_missing");
    begin_stage();
    rc = ble_gattc_disc_all_dscs(connection.load(), rx_handle, rx_end, descriptors_cb, cookie());
    if (!stage_result(rc, "descriptors"))
        return battery::Error::diagnostic("descriptor_discovery_failed");
    if (!cccd_handle)
        return battery::Error::diagnostic("rx_cccd_missing");
    const uint8_t subscribe[2] = {1, 0};
    begin_stage();
    rc = ble_gattc_write_flat(connection.load(), cccd_handle, subscribe, sizeof(subscribe), write_cb,
                              cookie());
    if (!stage_result(rc, "subscribe"))
        return battery::Error::diagnostic("notification_subscribe_failed");

    if (capture_enabled) {
        ESP_LOGI(kTag, "Status request: RX=%u TX=%u CCCD=%u MTU=%u", rx_handle, tx_handle, cccd_handle,
                 unsigned(ble_att_mtu(connection.load())));
    }
    diagnostics::NotificationTrace trace;
    xSemaphoreTake(rx_mutex, portMAX_DELAY);
    assembler.reset();
    response = redodo::Frame{};
    capture = capture_enabled ? &trace : nullptr;
    xEventGroupClearBits(events, kFrame);
    awaiting_frame = true;
    xSemaphoreGive(rx_mutex);

    const char *error = request_status();
    // Detach even on a failed write or timeout. No callback can update the
    // frame or the worker's trace after this point.
    xSemaphoreTake(rx_mutex, portMAX_DELAY);
    awaiting_frame = false;
    capture = nullptr;
    xSemaphoreGive(rx_mutex);

    if (!error)
        redodo::decode_rg24(response, sample, error);
    if (capture_enabled)
        diagnostics::print_read(address, trace, response, assembler.discarded(), error ? nullptr : &sample);
    return battery::Error::diagnostic(error);
}

void worker(void *) {
    Operation operation{};
    while (true) {
        if (xQueueReceive(operations, &operation, portMAX_DELAY) != pdTRUE)
            continue;
        const int64_t started = esp_timer_get_time();
        battery::Result completion;
        completion.scan = operation.kind == Kind::Scan;
        // A web scan also reuses the device table, without printing indices.
        if (completion.scan)
            serial_scan_valid = false;
        {
            CallbackLock lock;
            generation.fetch_add(1);
            xEventGroupClearBits(events, kDone | kDisconnected | kFrame);
        }
        auto &error = completion.error;
        if (!(xEventGroupWaitBits(events, kSynced, pdFALSE, pdTRUE, pdMS_TO_TICKS(5000)) & kSynced)) {
            error = battery::Error::diagnostic("ble_not_synced");
        } else if (operation.kind == Kind::Scan) {
            error = battery::Error::diagnostic(run_scan(!operation.callback));
            if (!error) {
                serial_scan_valid = !operation.callback;
                completion.device_count = table.count;
                for (size_t i = 0; i < table.count; ++i)
                    completion.devices[i] = table.devices[i].snapshot();
            }
        } else if (operation.kind == Kind::AddressRead) {
            error = query(discovery::to_ble(operation.device.address), completion.sample, false);
            completion.has_sample = !error;
        } else if (!serial_scan_valid || operation.index == 0 || operation.index > table.count) {
            error = battery::Error::diagnostic("scan_index_not_found");
        } else if (!table.devices[operation.index - 1].candidate ||
                   !table.devices[operation.index - 1].connectable) {
            error = battery::Error::diagnostic("not_a_connectable_battery_candidate");
        } else {
            error = query(table.devices[operation.index - 1].address, completion.sample, true);
            completion.has_sample = !error;
        }
        if (!disconnect()) {
            error = battery::Error::diagnostic("disconnect_cleanup_failed_reboot_required");
        }
        completion.duration_ms = (esp_timer_get_time() - started) / 1000;
        if (!operation.callback)
            diagnostics::print_result(completion, operation.index, table.count);
        busy = false;
        if (operation.callback)
            operation.callback(completion, operation.context);
        resource_metrics::ble.sample();
    }
}

Admission submit(Kind kind, unsigned index, battery::Completion callback = nullptr, void *context = nullptr,
                 const battery::Discovery *device = nullptr) {
    if (!initialized.load())
        return Admission::Unavailable;
    bool expected = false;
    if (!busy.compare_exchange_strong(expected, true))
        return Admission::Busy;
    // No polling task or forced reset. A later request can resume only after
    // the previous procedure and any link have verifiably ended.
    if (faulted.load()) {
        if (!is_synced() || connect_pending() || ble_gap_conn_active() || ble_gap_disc_active() ||
            !link_gone()) {
            busy = false;
            return Admission::CleanupFault;
        }
        faulted = false;
        ESP_LOGI(kTag, "BLE cleanup confirmed; monitoring can resume");
    }
    Operation operation{kind, index};
    operation.callback = callback;
    operation.context = context;
    if (device)
        operation.device = *device;
    if (xQueueSend(operations, &operation, 0) != pdTRUE) {
        busy = false;
        return Admission::QueueFull;
    }
    return Admission::Accepted;
}
} // namespace

bool initialize() {
    const esp_err_t nvs = nvs_flash_init();
    if (nvs != ESP_OK) {
        ESP_LOGE(kTag, "NVS init failed: %s; not erasing saved configuration", esp_err_to_name(nvs));
        return false;
    }
    events = xEventGroupCreate();
    rx_mutex = xSemaphoreCreateMutex();
    operations = xQueueCreate(1, sizeof(Operation));
    if (!events || !rx_mutex || !operations) {
        ESP_LOGE(kTag, "Cannot allocate BLE worker resources");
        return false;
    }
    const esp_err_t result = nimble_port_init();
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "NimBLE init failed: %s", esp_err_to_name(result));
        return false;
    }
    ble_hs_cfg.reset_cb = host_reset;
    ble_hs_cfg.sync_cb = host_sync;
    if (xTaskCreate(worker, "battery_worker", 10240, nullptr, 5, nullptr) != pdPASS) {
        ESP_LOGE(kTag, "Cannot create battery worker");
        nimble_port_deinit();
        return false;
    }
    nimble_port_freertos_init(host_task);
    initialized = true;
    return true;
}

Admission scan() {
    return submit(Kind::Scan, 0);
}
Admission read(unsigned index) {
    return submit(Kind::Read, index);
}
Admission scan(battery::Completion callback, void *context) {
    return submit(Kind::Scan, 0, callback, context);
}
Admission read_address(const battery::Discovery &device, battery::Completion callback, void *context) {
    return submit(Kind::AddressRead, 0, callback, context, &device);
}
bool is_busy() {
    return busy.load();
}
bool reserve_maintenance() {
    bool expected = false;
    return busy.compare_exchange_strong(expected, true);
}
void release_maintenance() {
    busy = false;
}
bool is_faulted() {
    return faulted.load();
}
const char *last_cleanup_failure() {
    return last_cleanup_error.load();
}
bool is_synced() {
    return events && (xEventGroupGetBits(events) & kSynced);
}
void status() {
    std::printf("ble_status initialized=%d synced=%d busy=%d faulted=%d\n", initialized.load(), is_synced(),
                busy.load(), faulted.load());
    std::fflush(stdout);
}
} // namespace battery_ble
