#define BATDOG_BLE_HOST_TEST
#include "../main/battery_ble.cpp"
#include <cstdlib>
#include <string>
#include <unistd.h>

namespace {
using namespace battery_ble;
enum class Scan { Normal, Cancel, AlreadyStopped, Reset, LateStop, Failed, Preempted };
Scan scenario;
bool active = false;
int cancels = 0, cleanup_waits = 0, identity_error = 0;
void *scan_cookie;
GapCallback scan_callback;
struct QueueEmpty {};
Operation queued{};
bool queued_work = false;

std::string execute(const char *accepted) {
    assert(!std::strcmp(accepted, "ble accepted"));
    std::fflush(stdout);
    const int original = dup(fileno(stdout));
    auto *log = std::tmpfile();
    assert(original >= 0 && log && dup2(fileno(log), fileno(stdout)) >= 0);
    try {
        worker(nullptr);
    } catch (QueueEmpty &) {
        assert(!is_busy());
    }
    std::fflush(stdout);
    assert(dup2(original, fileno(stdout)) >= 0);
    close(original);
    std::rewind(log);
    std::string output;
    char line[1024];
    while (std::fgets(line, sizeof(line), log)) output += line;
    std::fclose(log);
    return output;
}

void complete_scan(int reason = 0) {
    active = false;
    ble_gap_event e{};
    e.type = BLE_GAP_EVENT_DISC_COMPLETE;
    e.disc_complete.reason = reason;
    scan_callback(&e, scan_cookie);
}

void scan_case(Scan mode, int expected_cancels, int expected_waits) {
    scenario = mode;
    cancels = cleanup_waits = 0;
    assert(is_synced() && !is_faulted());
    const char *error = run_scan(false);
    if (mode == Scan::Normal) assert(!error);
    else assert(error && !std::strcmp(error, "scan_timeout_or_reset"));
    assert(cancels == expected_cancels && cleanup_waits == expected_waits);
    assert(is_faulted() == (mode == Scan::Failed));
    // The retired cookie cannot signal a subsequent stage or change results.
    begin_stage();
    ble_gap_event late{};
    late.type = BLE_GAP_EVENT_DISC;
    scan_callback(&late, scan_cookie);
    complete_scan();
    assert(!device_count && !(*events & kDone));
    if (mode == Scan::Reset) {
        assert(!is_synced());
        ble_hs_cfg.sync_cb();
    }
}

enum class Reply { Good, Noisy, Invalid, Timeout, WriteFailure };
Reply reply;
size_t allocations = 0, fail_at = 0, outstanding = 0;
void *allocate(size_t n) {
    assert(!*rx_mutex);
    if (++allocations == fail_at) return nullptr;
    ++outstanding;
    return std::malloc(n);
}
void release(void *p) {
    if (p) --outstanding;
    std::free(p);
}

void notification(void *arg, const uint8_t *data, size_t length) {
    os_mbuf buffer{data, length};
    ble_gap_event e{};
    e.type = BLE_GAP_EVENT_NOTIFY_RX;
    e.notify_rx = {3, 1, &buffer};
    gap_event(&e, arg);
}

void read_case(Reply mode, bool diagnostics, size_t failure, const char *expected = nullptr) {
    reply = mode;
    allocations = 0;
    fail_at = failure;
    if (diagnostics) {
        const auto output = execute(battery_ble::read(1));
        assert(output.find("ble_result ") != std::string::npos);
        if (expected) {
            assert(output.find(expected) != std::string::npos);
        } else {
            assert(output.find("\"status\":\"ok\"") != std::string::npos);
            assert(output.find("ble_rx ") != std::string::npos && output.find("ble_frame ") != std::string::npos);
            if (!failure) assert(output.find("\"soc_pct\":75") != std::string::npos);
        }
        if (failure) assert(output.find("battery_sample ") == std::string::npos);
    } else {
        bool called = false;
        const auto received = [](const battery::Result &result, void *context) {
            assert(!result.error && result.has_sample);
            assert(result.sample.soc_pct == 75 && result.sample.voltage_v == 13.2);
            *static_cast<bool *>(context) = true;
        };
        assert(execute(read_address({}, received, &called)).empty() && called);
    }
    assert(!capture && !awaiting_frame && !*rx_mutex && !outstanding);
    if (!diagnostics || expected) assert(!allocations);
    else assert(allocations >= failure);
}
}  // namespace

int xQueueSend(QueueHandle_t, void *item, int) {
    assert(!queued_work);
    queued = *static_cast<Operation *>(item);
    queued_work = true;
    return pdTRUE;
}
int xQueueReceive(QueueHandle_t, void *item, int) {
    if (!queued_work) throw QueueEmpty{};
    *static_cast<Operation *>(item) = queued;
    queued_work = false;
    return pdTRUE;
}

int ble_hs_id_infer_auto(int, uint8_t *type) { *type = 1; return identity_error; }
int ble_gap_disc(uint8_t type, int, ble_gap_disc_params *, GapCallback cb, void *arg) {
    assert(type == 1 && !active);
    scan_cookie = arg;
    scan_callback = cb;
    active = true;
    if (scenario == Scan::Normal) {
        ble_gap_event e{};
        e.type = BLE_GAP_EVENT_DISC;
        cb(&e, arg);
        complete_scan();
    }
    if (scenario == Scan::Preempted) complete_scan(99);
    if (scenario == Scan::Reset) {
        active = false;
        ble_hs_cfg.reset_cb(1);
    }
    return 0;
}
int ble_gap_disc_active() { return active; }
int ble_gap_terminate(uint16_t, int) {
    ble_gap_event e{};
    e.type = BLE_GAP_EVENT_DISCONNECT;
    return gap_event(&e, cookie());
}
int ble_gap_disc_cancel() {
    ++cancels;
    if (scenario == Scan::Failed || scenario == Scan::LateStop) return -1;
    active = false;  // No completion callback on success.
    return scenario == Scan::AlreadyStopped ? BLE_HS_EALREADY : 0;
}
EventBits_t xEventGroupWaitBits(EventGroupHandle_t e, unsigned mask, bool clear, bool, int timeout) {
    if (timeout == 2000) {
        ++cleanup_waits;
        if (scenario == Scan::LateStop) complete_scan();
    }
    const auto bits = *e;
    if (clear) *e &= ~mask;
    return bits;
}
int ble_gattc_write_flat(uint16_t h, uint16_t attr, const uint8_t *data, size_t n, WriteCallback cb, void *arg) {
    if (attr == 4) return cb(h, &ok, nullptr, arg);
    assert(attr == 6 && n == redodo::kStatusRequest.size());
    assert(!std::memcmp(data, redodo::kStatusRequest.data(), n));
    if (reply == Reply::WriteFailure) return -1;
    cb(h, &ok, nullptr, arg);
    if (reply == Reply::Timeout) return 0;
    // Synthetic 13.2 V frame, delivered in fragments after optional noise.
    uint8_t frame[104]{0, 0, 100, 1, 0x93, 0x55, 0xaa};
    frame[12] = 0x90; frame[13] = 0x33;
    for (int i = 16; i < 24; i += 2) { frame[i] = 0xe4; frame[i + 1] = 0x0c; }
    frame[90] = reply == Reply::Invalid ? 101 : 75;
    for (int i = 0; i < 103; ++i) frame[103] += frame[i];
    if (reply == Reply::Noisy) {
        uint8_t noise[redodo::kMaxFrame]{};
        notification(arg, noise, sizeof(noise));
        notification(arg, noise, sizeof(noise));
    }
    notification(arg, frame, 20);
    notification(arg, frame + 20, sizeof(frame) - 20);
    if (reply == Reply::Noisy) assert(capture && capture->count == 2 && capture->received == 4);
    return 0;
}

int main() {
    assert(!is_synced() && initialize() && !is_synced());
    identity_error = 1;
    ble_hs_cfg.sync_cb();
    assert(!is_synced());
    identity_error = 0;
    ble_hs_cfg.sync_cb();
    scan_case(Scan::Cancel, 1, 0);
    scan_case(Scan::AlreadyStopped, 1, 0);
    scan_case(Scan::Reset, 0, 0);
    scan_case(Scan::LateStop, 1, 1);
    scan_case(Scan::Preempted, 0, 0);
    scenario = Scan::Normal;
    assert(execute(scan()).find("ble_device ") != std::string::npos);
    assert(serial_scan_valid);
    const auto monitor_scan = [](const battery::Result &result, void *) {
        assert(!result.error && result.scan && result.device_count == 1);
    };
    assert(execute(scan(monitor_scan, nullptr)).empty());
    assert(execute(battery_ble::read(1)).find("scan_index_not_found") != std::string::npos);
    execute(scan());
    scenario = Scan::Cancel;
    assert(execute(scan()).find("scan_timeout_or_reset") != std::string::npos);
    assert(execute(battery_ble::read(1)).find("scan_index_not_found") != std::string::npos);

    scenario = Scan::Normal;
    execute(scan());
    devices[0].candidate = devices[0].connectable = true;
    cJSON_Hooks hooks{allocate, release};
    cJSON_InitHooks(&hooks);
    read_case(Reply::Good, false, 1);
    read_case(Reply::Good, true, 0);
    const size_t total = allocations;
    assert(total > 10);
    read_case(Reply::Good, true, 1);      // No root object.
    read_case(Reply::Good, true, 10);     // Partially built sample.
    read_case(Reply::Good, true, total);  // Final formatting allocation.
    read_case(Reply::Noisy, true, 1);
    read_case(Reply::Invalid, true, 1, "implausible_pack_values");
    read_case(Reply::Timeout, true, 1, "response_timeout_or_disconnect");
    read_case(Reply::WriteFailure, true, 1, "status_write_failed");
    cJSON_InitHooks(nullptr);
    scan_case(Scan::Failed, 1, 1);
    assert(!std::strcmp(scan(), "error ble_cleanup_fault_reboot_required"));
    std::puts("PASS BLE host readiness, scan cleanup and late events, fragmented reads and diagnostic failures");
}
