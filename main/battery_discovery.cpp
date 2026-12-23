#include "battery_discovery.hpp"
#include <cstring>

namespace battery_ble::discovery {
namespace {
void add_service(Device &device, const ble_uuid_t *uuid) {
    if (ble_uuid_cmp(uuid, &kService.u) == 0)
        device.ffe0 = true;
    for (size_t i = 0; i < device.service_count; ++i)
        if (ble_uuid_cmp(uuid, &device.services[i].u) == 0)
            return;
    if (device.service_count == device.services.size())
        return;
    auto &destination = device.services[device.service_count++];
    // Copy into fixed storage: advertisement parser pointers expire after the callback.
    if (uuid->type == BLE_UUID_TYPE_16) {
        std::memcpy(&destination, uuid, sizeof(ble_uuid16_t));
    } else if (uuid->type == BLE_UUID_TYPE_32) {
        std::memcpy(&destination, uuid, sizeof(ble_uuid32_t));
    } else {
        std::memcpy(&destination, uuid, sizeof(ble_uuid128_t));
    }
}

bool name_candidate(const char *name) {
    return std::strncmp(name, "R-12", 4) == 0 || std::strncmp(name, "RO-12", 5) == 0 ||
           std::strncmp(name, "BDR12", 5) == 0;
}

void update_advertisement(Device &device, const ble_gap_disc_desc &advert, const ble_hs_adv_fields &fields) {
    device.rssi = advert.rssi;
    device.connectable |= advert.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                          advert.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
    if (fields.name && fields.name_len) {
        const size_t length =
            fields.name_len < sizeof(device.name) - 1 ? fields.name_len : sizeof(device.name) - 1;
        for (size_t i = 0; i < length; ++i)
            device.name[i] = fields.name[i] >= 32 && fields.name[i] <= 126 ? fields.name[i] : '_';
        device.name[length] = '\0';
    }
    if (fields.mfg_data && fields.mfg_data_len >= 2)
        device.manufacturer = fields.mfg_data[0] | (uint16_t(fields.mfg_data[1]) << 8);
    for (int i = 0; i < fields.num_uuids16; ++i)
        add_service(device, &fields.uuids16[i].u);
    for (int i = 0; i < fields.num_uuids32; ++i)
        add_service(device, &fields.uuids32[i].u);
    for (int i = 0; i < fields.num_uuids128; ++i)
        add_service(device, &fields.uuids128[i].u);
    device.candidate = device.ffe0 || device.manufacturer == 0x585a || name_candidate(device.name);
}

} // namespace

void Table::reset() {
    count = 0;
    dropped = 0;
}

void Table::advertisement(const ble_gap_disc_desc &advert) {
    ble_hs_adv_fields fields{};
    if (ble_hs_adv_parse_fields(&fields, advert.data, advert.length_data) != 0)
        return;
    size_t index = 0;
    while (index < count && (devices[index].address.type != advert.addr.type ||
                             std::memcmp(devices[index].address.val, advert.addr.val, 6) != 0))
        ++index;
    if (index < count) {
        update_advertisement(devices[index], advert, fields);
        return;
    }
    Device incoming{};
    incoming.address = advert.addr;
    update_advertisement(incoming, advert, fields);
    if (count < devices.size()) {
        devices[count++] = incoming;
        return;
    }
    // Nearby phones/random-address advertisers cannot crowd out likely batteries.
    if (incoming.candidate) {
        for (size_t i = 0; i < devices.size(); ++i) {
            if (!devices[i].candidate) {
                devices[i] = incoming;
                return;
            }
        }
    }
    ++dropped;
}

battery::Discovery Device::snapshot() const {
    battery::Discovery out;
    for (size_t i = 0; i < out.address.bytes.size(); ++i)
        out.address.bytes[i] = address.val[5 - i];
    out.address.type = address.type;
    std::memcpy(out.name, name, sizeof(out.name));
    out.rssi = rssi;
    out.candidate = candidate;
    out.connectable = connectable;
    out.manufacturer = manufacturer;
    return out;
}

ble_addr_t to_ble(const battery::Address &address) {
    ble_addr_t out{};
    out.type = address.type;
    for (size_t i = 0; i < address.bytes.size(); ++i)
        out.val[5 - i] = address.bytes[i];
    return out;
}
} // namespace battery_ble::discovery
