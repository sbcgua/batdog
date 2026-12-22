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
bool reject_queue = false;
enum class Link {
    Normal,
    AlreadyGone,
    Terminating,
    Delayed,
    Reset,
    Retry,
    Stuck,
    Rejected,
    Cancel,
    CancelConnect,
    MissedConnect,
    StuckCancel,
    RemoteDrop,
    StartFailed,
    EarlyDrop,
    ResetBeforeStart,
    ResetWhileWaiting
};
Link link_case = Link::Normal;
bool connecting = false, connected = false;
int terminations = 0;
void *link_cookie, *retired_cookie = nullptr;
GapCallback link_callback;

void connect_event(int status = 0) {
    connecting = false;
    connected = status == 0;
    ble_gap_event e{};
    e.type = BLE_GAP_EVENT_CONNECT;
    e.connect = {status, 1};
    link_callback(&e, link_cookie);
}

void disconnect_event(void *arg) {
    ble_gap_event e{};
    e.type = BLE_GAP_EVENT_DISCONNECT;
    e.disconnect.conn.conn_handle = 1;
    link_callback(&e, arg);
}

std::string execute(Admission accepted) {
    assert(accepted == Admission::Accepted);
    assert(!std::strcmp(admission_text(accepted), "ble accepted"));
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
    while (std::fgets(line, sizeof(line), log))
        output += line;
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
    if (mode == Scan::Normal)
        assert(!error);
    else
        assert(error && !std::strcmp(error, "scan_timeout_or_reset"));
    assert(cancels == expected_cancels && cleanup_waits == expected_waits);
    assert(is_faulted() == (mode == Scan::Failed));
    // The retired cookie cannot signal a subsequent stage or change results.
    begin_stage();
    ble_gap_event late{};
    late.type = BLE_GAP_EVENT_DISC;
    scan_callback(&late, scan_cookie);
    if (mode != Scan::Failed)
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
    if (++allocations == fail_at)
        return nullptr;
    ++outstanding;
    return std::malloc(n);
}
void release(void *p) {
    if (p)
        --outstanding;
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
            assert(output.find("ble_rx ") != std::string::npos &&
                   output.find("ble_frame ") != std::string::npos);
            if (!failure)
                assert(output.find("\"soc_pct\":75") != std::string::npos);
        }
        if (failure)
            assert(output.find("battery_sample ") == std::string::npos);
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
    if (!diagnostics || expected)
        assert(!allocations);
    else
        assert(allocations >= failure);
}

void link_read(Link mode, const char *expected = nullptr) {
    link_case = mode;
    reply = Reply::Good;
    battery::Result result;
    bool received = false;
    struct Context {
        battery::Result &result;
        bool &received;
    } context{result, received};
    const auto complete = [](const battery::Result &value, void *opaque) {
        auto &out = *static_cast<Context *>(opaque);
        assert(!out.received);
        out.result = value;
        out.received = true;
    };
    assert(execute(read_address({}, complete, &context)).empty() && received);
    const auto expected_code = !expected ? battery::Error::Code::None
                               : !std::strcmp(expected, "connect_failed")
                                   ? battery::Error::Code::ConnectFailed
                                   : battery::Error::Code::Other;
    assert(result.error.code() == expected_code);
    if (expected && (!result.error || std::strcmp(result.error.text(), expected)))
        std::fprintf(stderr, "link case %d expected %s, got %s\n", int(mode), expected,
                     result.error ? result.error.text() : "success");
    if (expected)
        assert(result.error && !std::strcmp(result.error.text(), expected));
    else
        assert(!result.error && result.has_sample && result.sample.soc_pct == 75);
}

void blocked(const char *reason) {
    assert(is_faulted() && !std::strcmp(last_cleanup_failure(), reason));
    assert(scan() == Admission::CleanupFault);
    assert(read_address({}, nullptr, nullptr) == Admission::CleanupFault);
    assert(!std::strcmp(admission_text(Admission::CleanupFault), "error ble_cleanup_fault_reboot_required"));
    assert(!is_busy() && !queued_work);
}

void cleanup_cases() {
    constexpr auto failure = "disconnect_cleanup_failed_reboot_required";
    // The previous handle can be reused before its delayed callback arrives.
    retired_cookie = link_cookie;
    link_read(Link::Normal);
    assert(!retired_cookie);
    link_read(Link::RemoteDrop, "response_timeout_or_disconnect");
    assert(!terminations);
    link_read(Link::Terminating);
    link_read(Link::Delayed);
    link_read(Link::Retry);
    assert(terminations == 2);
    link_read(Link::Reset);
    assert(!is_faulted() && !is_synced());
    ble_hs_cfg.sync_cb();
    link_read(Link::StartFailed, "connect_failed");
    link_read(Link::EarlyDrop, "connect_failed");
    link_read(Link::ResetBeforeStart, "connect_failed");
    assert(!connecting && !connected && !is_faulted());
    link_read(Link::ResetWhileWaiting, "connect_failed");
    assert(!connecting && !connected && !is_faulted() && !is_synced());
    ble_hs_cfg.sync_cb();
    link_read(Link::Cancel, "connect_failed");
    assert(!terminations);
    link_read(Link::CancelConnect, "connect_failed");
    assert(terminations == 1 && !connected);
    link_read(Link::MissedConnect, "connect_failed");
    assert(terminations == 1 && !connected);
    assert(!is_faulted() && !last_cleanup_failure());

    link_read(Link::Stuck, failure);
    assert(terminations == 1);
    blocked("disconnect_timeout");
    connected = false; // Even a missing callback can be reconciled on the next request.
    link_read(Link::Normal);
    assert(!is_faulted() && !std::strcmp(last_cleanup_failure(), "disconnect_timeout"));

    link_read(Link::Rejected, failure);
    assert(terminations == 2);
    blocked("disconnect_start_failed");
    connected = false;
    disconnect_event(link_cookie);
    link_read(Link::Normal);

    link_read(Link::StuckCancel, failure);
    blocked("connect_cancel_timeout");
    connecting = false; // Host has finished but has not dispatched the result yet.
    blocked("connect_cancel_timeout");
    connect_event();
    assert(terminations == 1 && !connected);
    link_read(Link::Normal);
    assert(!is_faulted());

    link_read(Link::StuckCancel, failure);
    connecting = false;
    disconnect_event(link_cookie);
    link_read(Link::Normal);
    assert(!is_faulted());

    link_read(Link::StuckCancel, failure);
    connecting = false;
    ble_hs_cfg.reset_cb(1);
    blocked("connect_cancel_timeout");
    ble_hs_cfg.sync_cb();
    link_read(Link::Normal);
    assert(!is_faulted());
}
} // namespace

int xQueueSend(QueueHandle_t, void *item, int) {
    assert(!queued_work);
    if (reject_queue)
        return 0;
    queued = *static_cast<Operation *>(item);
    queued_work = true;
    return pdTRUE;
}
int xQueueReceive(QueueHandle_t, void *item, int) {
    if (!queued_work)
        throw QueueEmpty{};
    *static_cast<Operation *>(item) = queued;
    queued_work = false;
    return pdTRUE;
}

int ble_hs_id_infer_auto(int, uint8_t *type) {
    *type = 1;
    return identity_error;
}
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
    if (scenario == Scan::Preempted)
        complete_scan(99);
    if (scenario == Scan::Reset) {
        active = false;
        ble_hs_cfg.reset_cb(1);
    }
    return 0;
}
int ble_gap_disc_active() {
    return active;
}
int ble_gap_connect(uint8_t, const ble_addr_t *, int, void *, GapCallback cb, void *arg) {
    assert(!connected && !connecting);
    link_cookie = arg;
    link_callback = cb;
    terminations = 0;
    if (link_case == Link::StartFailed)
        return -1;
    if (link_case == Link::ResetBeforeStart || link_case == Link::ResetWhileWaiting) {
        if (link_case == Link::ResetBeforeStart) {
            ble_hs_cfg.reset_cb(1);
            ble_hs_cfg.sync_cb();
        }
        connecting = true;
        return 0;
    }
    if (link_case == Link::EarlyDrop) {
        disconnect_event(link_cookie);
        return 0;
    }
    if (link_case == Link::Cancel || link_case == Link::CancelConnect || link_case == Link::StuckCancel)
        connecting = true;
    else if (link_case != Link::MissedConnect)
        connect_event();
    if (retired_cookie) {
        disconnect_event(retired_cookie);
        assert(connection == 1 && !(*events & kDisconnected));
        retired_cookie = nullptr;
    }
    return 0;
}
int ble_gap_conn_active() {
    return connecting;
}
int ble_gap_conn_cancel() {
    if (!connecting)
        return BLE_HS_EALREADY;
    if (link_case == Link::StuckCancel)
        return -1;
    connect_event(link_case == Link::CancelConnect ? 0 : -1);
    return 0;
}
int ble_gap_conn_find(uint16_t handle, ble_gap_conn_desc *) {
    assert(handle == 1);
    return connected ? 0 : BLE_HS_ENOTCONN;
}
int ble_gap_terminate(uint16_t handle, int) {
    assert(handle == 1 && !*rx_mutex);
    ++terminations;
    if (link_case == Link::AlreadyGone) {
        // The host removes the connection before dispatching the GAP callback.
        connected = false;
        return BLE_HS_ENOTCONN;
    }
    if (link_case == Link::Terminating)
        return BLE_HS_EALREADY;
    if (link_case == Link::Delayed || link_case == Link::Reset || link_case == Link::Stuck)
        return 0;
    if (link_case == Link::Rejected || (link_case == Link::Retry && terminations == 1))
        return -1;
    connected = false;
    disconnect_event(link_cookie);
    return 0;
}
int ble_gap_disc_cancel() {
    ++cancels;
    if (scenario == Scan::Failed || scenario == Scan::LateStop)
        return -1;
    active = false; // No completion callback on success.
    return scenario == Scan::AlreadyStopped ? BLE_HS_EALREADY : 0;
}
EventBits_t xEventGroupWaitBits(EventGroupHandle_t e, unsigned mask, bool clear, bool, int timeout) {
    assert(!*rx_mutex);
    if (timeout == 12000 && link_case == Link::ResetWhileWaiting) {
        connecting = false;
        ble_hs_cfg.reset_cb(1);
    }
    if ((mask & kFrame) && link_case == Link::RemoteDrop) {
        connected = false;
        disconnect_event(link_cookie);
    }
    if (mask == kDisconnected && timeout == 3000) {
        if (link_case == Link::Terminating || link_case == Link::Delayed) {
            connected = false;
            if (link_case == Link::Terminating)
                disconnect_event(link_cookie);
        } else if (link_case == Link::Reset) {
            connected = false;
            ble_hs_cfg.reset_cb(1);
        }
    }
    if (timeout == 2000) {
        ++cleanup_waits;
        if (scenario == Scan::LateStop)
            complete_scan();
        if (link_case == Link::MissedConnect)
            connect_event();
    }
    const auto bits = *e;
    if (clear)
        *e &= ~mask;
    return bits;
}
int ble_gattc_write_flat(uint16_t h, uint16_t attr, const uint8_t *data, size_t n, WriteCallback cb,
                         void *arg) {
    if (attr == 4)
        return cb(h, &ok, nullptr, arg);
    assert(attr == 6 && n == redodo::kStatusRequest.size());
    assert(!std::memcmp(data, redodo::kStatusRequest.data(), n));
    if (reply == Reply::WriteFailure)
        return -1;
    cb(h, &ok, nullptr, arg);
    if (link_case == Link::RemoteDrop)
        return 0;
    if (reply == Reply::Timeout)
        return 0;
    // Synthetic 13.2 V frame, delivered in fragments after optional noise.
    uint8_t frame[104]{0, 0, 100, 1, 0x93, 0x55, 0xaa};
    frame[12] = 0x90;
    frame[13] = 0x33;
    for (int i = 16; i < 24; i += 2) {
        frame[i] = 0xe4;
        frame[i + 1] = 0x0c;
    }
    frame[90] = reply == Reply::Invalid ? 101 : 75;
    for (int i = 0; i < 103; ++i)
        frame[103] += frame[i];
    if (reply == Reply::Noisy) {
        uint8_t noise[redodo::kMaxFrame]{};
        notification(arg, noise, sizeof(noise));
        notification(arg, noise, sizeof(noise));
    }
    notification(arg, frame, 20);
    notification(arg, frame + 20, sizeof(frame) - 20);
    if (reply == Reply::Noisy)
        assert(capture && capture->count == 2 && capture->received == 4);
    return 0;
}

int main() {
    assert(scan() == Admission::Unavailable);
    assert(!std::strcmp(admission_text(Admission::Unavailable), "error ble_unavailable"));
    assert(!is_synced() && initialize() && !is_synced());
    assert(reserve_maintenance());
    assert(battery_ble::read(1) == Admission::Busy && is_busy() && !queued_work);
    assert(!std::strcmp(admission_text(Admission::Busy), "error ble_busy"));
    release_maintenance();
    reject_queue = true;
    assert(scan() == Admission::QueueFull && !is_busy() && !queued_work);
    assert(!std::strcmp(admission_text(Admission::QueueFull), "error ble_queue_full"));
    reject_queue = false;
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
    read_case(Reply::Good, true, 1);     // No root object.
    read_case(Reply::Good, true, 10);    // Partially built sample.
    read_case(Reply::Good, true, total); // Final formatting allocation.
    read_case(Reply::Noisy, true, 1);
    read_case(Reply::Invalid, true, 1, "implausible_pack_values");
    read_case(Reply::Timeout, true, 1, "response_timeout_or_disconnect");
    read_case(Reply::WriteFailure, true, 1, "status_write_failed");
    cJSON_InitHooks(nullptr);
    link_case = Link::AlreadyGone;
    reply = Reply::Good;
    const auto output = execute(battery_ble::read(1));
    assert(!is_faulted());
    assert(output.find(R"("status":"ok")") != std::string::npos);
    cleanup_cases();
    scan_case(Scan::Failed, 1, 1);
    blocked("scan_cancel_failed");
    complete_scan();
    scenario = Scan::Normal;
    execute(scan());
    assert(!is_faulted());
    std::puts(
        "PASS BLE host readiness, scan and link cleanup, late events, recovery, fragmented reads and diagnostics");
}
