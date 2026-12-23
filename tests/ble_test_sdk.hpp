#pragma once
// Synchronous SDK seam for the actual BLE transport. The test drives host
// callbacks explicitly and advances waits without sleeping or running tasks.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

using esp_err_t = int;
constexpr int ESP_OK = 0;
inline void log_stub(const char *, const char *, ...) {
}
#define ESP_LOGE log_stub
#define ESP_LOGW log_stub
#define ESP_LOGI log_stub
inline const char *esp_err_to_name(int) {
    return "error";
}
inline int nvs_flash_init() {
    return ESP_OK;
}
inline int64_t esp_timer_get_time() {
    return 0;
}

using EventBits_t = unsigned;
using EventGroupHandle_t = EventBits_t *;
using SemaphoreHandle_t = bool *;
using QueueHandle_t = void *;
constexpr unsigned BIT0 = 1, BIT1 = 2, BIT2 = 4, BIT3 = 8;
constexpr int pdFALSE = 0, pdTRUE = 1, pdPASS = 1, portMAX_DELAY = -1;
inline int pdMS_TO_TICKS(int ms) {
    return ms;
}
inline EventGroupHandle_t xEventGroupCreate() {
    static EventBits_t bits;
    return &bits;
}
inline EventBits_t xEventGroupGetBits(EventGroupHandle_t e) {
    return *e;
}
inline void xEventGroupSetBits(EventGroupHandle_t e, unsigned mask) {
    *e |= mask;
}
inline void xEventGroupClearBits(EventGroupHandle_t e, unsigned mask) {
    *e &= ~mask;
}
EventBits_t xEventGroupWaitBits(EventGroupHandle_t, unsigned, bool, bool, int);
inline SemaphoreHandle_t xSemaphoreCreateMutex() {
    static bool locked;
    return &locked;
}
inline void xSemaphoreTake(bool *locked, int) {
    assert(!*locked);
    *locked = true;
}
inline void xSemaphoreGive(bool *locked) {
    assert(*locked);
    *locked = false;
}
inline int xTaskCreate(void (*)(void *), const char *, int, void *, int, void *) {
    return pdPASS;
}
inline QueueHandle_t xQueueCreate(int, size_t) {
    static int queue;
    return &queue;
}
int xQueueReceive(QueueHandle_t, void *, int);
int xQueueSend(QueueHandle_t, void *, int);

inline struct BleHostConfig {
    void (*reset_cb)(int);
    void (*sync_cb)();
} ble_hs_cfg;
inline int nimble_port_init() {
    return ESP_OK;
}
inline void nimble_port_deinit() {
}
inline void nimble_port_run() {
}
inline void nimble_port_freertos_init(void (*)(void *)) {
}
inline void nimble_port_freertos_deinit() {
}
inline int ble_hs_util_ensure_addr(int) {
    return 0;
}
int ble_hs_id_infer_auto(int, uint8_t *);

constexpr int BLE_HS_CONN_HANDLE_NONE = 0xffff, BLE_HS_EDONE = 1, BLE_HS_EALREADY = 2;
constexpr int BLE_HS_ENOTCONN = 3;
constexpr int BLE_ERR_REM_USER_CONN_TERM = 1;
constexpr int BLE_UUID_TYPE_16 = 16, BLE_UUID_TYPE_32 = 32, BLE_UUID_TYPE_128 = 128, BLE_UUID_STR_LEN = 37;
struct ble_uuid_t {
    uint8_t type;
};
struct ble_uuid16_t {
    ble_uuid_t u;
    uint16_t value;
};
struct ble_uuid32_t {
    ble_uuid_t u;
    uint32_t value;
};
struct ble_uuid128_t {
    ble_uuid_t u;
    uint8_t value[16];
};
union ble_uuid_any_t {
    ble_uuid_t u;
    ble_uuid16_t u16;
    ble_uuid32_t u32;
    ble_uuid128_t u128;
};
#define BLE_UUID16_INIT(value) {{BLE_UUID_TYPE_16}, value}
inline int ble_uuid_cmp(const ble_uuid_t *a, const ble_uuid_t *b) {
    if (a->type != b->type)
        return 1;
    if (a->type == BLE_UUID_TYPE_16)
        return reinterpret_cast<const ble_uuid16_t *>(a)->value !=
               reinterpret_cast<const ble_uuid16_t *>(b)->value;
    if (a->type == BLE_UUID_TYPE_32)
        return reinterpret_cast<const ble_uuid32_t *>(a)->value !=
               reinterpret_cast<const ble_uuid32_t *>(b)->value;
    assert(a->type == BLE_UUID_TYPE_128);
    return std::memcmp(reinterpret_cast<const ble_uuid128_t *>(a)->value,
                       reinterpret_cast<const ble_uuid128_t *>(b)->value, 16);
}
inline void ble_uuid_to_str(const ble_uuid_t *uuid, char *out) {
    if (uuid->type == BLE_UUID_TYPE_16)
        std::snprintf(out, BLE_UUID_STR_LEN, "0x%04x", reinterpret_cast<const ble_uuid16_t *>(uuid)->value);
    else if (uuid->type == BLE_UUID_TYPE_32)
        std::snprintf(out, BLE_UUID_STR_LEN, "0x%08x", reinterpret_cast<const ble_uuid32_t *>(uuid)->value);
    else {
        const auto *v = reinterpret_cast<const ble_uuid128_t *>(uuid)->value;
        std::snprintf(out, BLE_UUID_STR_LEN,
                      "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", v[15], v[14],
                      v[13], v[12], v[11], v[10], v[9], v[8], v[7], v[6], v[5], v[4], v[3], v[2], v[1], v[0]);
    }
}
struct ble_addr_t {
    uint8_t type, val[6];
};
struct ble_hs_adv_fields {
    const uint8_t *name, *mfg_data;
    uint8_t name_len, mfg_data_len, num_uuids16, num_uuids32, num_uuids128;
    const ble_uuid16_t *uuids16;
    const ble_uuid32_t *uuids32;
    const ble_uuid128_t *uuids128;
};
// Synthetic parsed fields, not raw advertising bytes or a parser implementation.
struct BleTestAdvertisement {
    ble_hs_adv_fields fields{};
    int status = 0;
};
inline int ble_hs_adv_parse_fields(ble_hs_adv_fields *out, const uint8_t *data, int size) {
    if (!data)
        return 0;
    assert(size == int(sizeof(BleTestAdvertisement)));
    const auto &input = *reinterpret_cast<const BleTestAdvertisement *>(data);
    *out = input.fields;
    return input.status;
}
constexpr int BLE_HCI_ADV_RPT_EVTYPE_ADV_IND = 0, BLE_HCI_ADV_RPT_EVTYPE_DIR_IND = 1;
constexpr int BLE_HCI_ADV_RPT_EVTYPE_NONCONN_IND = 3, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP = 4;
struct ble_gap_disc_desc {
    ble_addr_t addr;
    int rssi, event_type, length_data;
    const uint8_t *data;
};
struct ble_gap_disc_params {
    int passive, filter_duplicates;
};
struct os_mbuf {
    const uint8_t *data;
    size_t length;
};
inline size_t os_mbuf_len(const os_mbuf *m) {
    return m->length;
}
inline int os_mbuf_copydata(const os_mbuf *m, int offset, size_t n, uint8_t *out) {
    std::memcpy(out, m->data + offset, n);
    return 0;
}
enum {
    BLE_GAP_EVENT_DISC,
    BLE_GAP_EVENT_DISC_COMPLETE,
    BLE_GAP_EVENT_CONNECT,
    BLE_GAP_EVENT_DISCONNECT,
    BLE_GAP_EVENT_NOTIFY_RX
};
struct ble_gap_event {
    int type;
    ble_gap_disc_desc disc;
    struct {
        int reason;
    } disc_complete;
    struct {
        int status;
        uint16_t conn_handle;
    } connect;
    struct {
        struct {
            uint16_t conn_handle;
        } conn;
    } disconnect;
    struct {
        uint16_t attr_handle, conn_handle;
        os_mbuf *om;
    } notify_rx;
};
using GapCallback = int (*)(ble_gap_event *, void *);
int ble_gap_disc(uint8_t, int, ble_gap_disc_params *, GapCallback, void *);
int ble_gap_disc_active();
int ble_gap_disc_cancel();
int ble_gap_conn_active();
int ble_gap_conn_cancel();
struct ble_gap_conn_desc;
int ble_gap_conn_find(uint16_t, ble_gap_conn_desc *);
int ble_gap_terminate(uint16_t, int);
int ble_gap_connect(uint8_t, const ble_addr_t *, int, void *, GapCallback, void *);
constexpr int BLE_GATT_CHR_PROP_NOTIFY = 1, BLE_GATT_CHR_PROP_WRITE = 2, BLE_GATT_CHR_PROP_WRITE_NO_RSP = 4;
struct ble_gatt_error {
    int status;
};
struct ble_gatt_svc {
    ble_uuid_any_t uuid;
    uint16_t start_handle, end_handle;
};
struct ble_gatt_chr {
    ble_uuid_any_t uuid;
    uint16_t def_handle, val_handle;
    uint8_t properties;
};
struct ble_gatt_dsc {
    ble_uuid_any_t uuid;
    uint16_t handle;
};
struct ble_gatt_attr {};
inline int ble_att_mtu(uint16_t) {
    return 23;
}
enum class Profile {
    Normal,
    NoService,
    NoRx,
    NoTx,
    NoNotify,
    NoWrite,
    NoCccd,
    BothWrites,
    NoResponse,
    ServiceStartError,
    CharacteristicError,
    DescriptorTimeout,
    SubscribeError,
    StatusError,
    Disconnect
};
inline Profile profile = Profile::Normal;
inline int subscriptions, requests, unacknowledged;
void drop_during_discovery();
constexpr ble_gatt_error ok{0}, done_gatt{BLE_HS_EDONE}, failed_gatt{91};
template <class Callback> int ble_gattc_disc_all_svcs(uint16_t h, Callback cb, void *arg) {
    if (profile == Profile::ServiceStartError)
        return -1;
    ble_gatt_svc service{};
    service.uuid.u16 = BLE_UUID16_INIT(0xffe0);
    service.start_handle = 1;
    service.end_handle = 8;
    if (profile != Profile::NoService)
        cb(h, &ok, &service, arg);
    return cb(h, &done_gatt, nullptr, arg);
}
template <class Callback>
int ble_gattc_disc_all_chrs(uint16_t h, uint16_t start, uint16_t end, Callback cb, void *arg) {
    assert(start == 1 && end == 8);
    ble_gatt_chr rx{}, tx{};
    rx.uuid.u16 = BLE_UUID16_INIT(0xffe1);
    rx.def_handle = 2;
    rx.val_handle = 3;
    rx.properties = BLE_GATT_CHR_PROP_NOTIFY;
    tx.uuid.u16 = BLE_UUID16_INIT(0xffe2);
    tx.def_handle = 5;
    tx.val_handle = 6;
    tx.properties = BLE_GATT_CHR_PROP_WRITE;
    if (profile == Profile::NoNotify)
        rx.properties = 0;
    if (profile == Profile::NoWrite)
        tx.properties = 0;
    if (profile == Profile::BothWrites)
        tx.properties |= BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    if (profile == Profile::NoResponse)
        tx.properties = BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    if (profile != Profile::NoRx)
        cb(h, &ok, &rx, arg);
    if (profile != Profile::NoTx)
        cb(h, &ok, &tx, arg);
    return cb(h, profile == Profile::CharacteristicError ? &failed_gatt : &done_gatt, nullptr, arg);
}
template <class Callback>
int ble_gattc_disc_all_dscs(uint16_t h, uint16_t rx, uint16_t end, Callback cb, void *arg) {
    assert(rx == 3 && end == 4);
    if (profile == Profile::Disconnect) {
        drop_during_discovery();
        return 0;
    }
    if (profile == Profile::DescriptorTimeout)
        return 0;
    ble_gatt_dsc cccd{};
    cccd.uuid.u16 = BLE_UUID16_INIT(0x2902);
    cccd.handle = 4;
    if (profile != Profile::NoCccd)
        cb(h, &ok, rx, &cccd, arg);
    return cb(h, &done_gatt, rx, nullptr, arg);
}
using WriteCallback = int (*)(uint16_t, const ble_gatt_error *, ble_gatt_attr *, void *);
int ble_gattc_write_flat(uint16_t, uint16_t, const uint8_t *, size_t, WriteCallback, void *);
int ble_gattc_write_no_rsp_flat(uint16_t, uint16_t, const uint8_t *, size_t);
