#pragma once

#include "battery_types.hpp"
#ifdef BATDOG_BLE_HOST_TEST
#include "ble_test_sdk.hpp"
#else
#include "host/ble_hs.h"
#endif

namespace battery_ble::discovery {
inline const ble_uuid16_t kService = BLE_UUID16_INIT(0xffe0);

struct Device {
    ble_addr_t address{};
    char name[40] = "";
    int rssi = 0;
    bool connectable = false;
    bool candidate = false;
    bool ffe0 = false;
    uint16_t manufacturer = 0;
    std::array<ble_uuid_any_t, 8> services{};
    size_t service_count = 0;

    battery::Discovery snapshot() const;
};

// The worker owns the table. Only the current scan callback may add reports.
struct Table {
    std::array<Device, battery::kMaxDiscovered> devices{};
    size_t count = 0;
    unsigned dropped = 0;

    void reset();
    void advertisement(const ble_gap_disc_desc &advert);
};

ble_addr_t to_ble(const battery::Address &address);
} // namespace battery_ble::discovery
