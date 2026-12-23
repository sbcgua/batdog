#pragma once
// Synthetic parsed advertisements delivered synchronously through the production
// GAP callback. These cases exercise merging, not NimBLE's byte parser or radio.

ble_addr_t discovery_address(unsigned id, uint8_t type = 0) {
    return {type, {uint8_t(id), 0x05, 0x04, 0x03, 0x02, 0x02}};
}

ble_hs_adv_fields named_fields(const char *name) {
    ble_hs_adv_fields fields{};
    fields.name = reinterpret_cast<const uint8_t *>(name);
    fields.name_len = std::strlen(name);
    return fields;
}

void report(unsigned id, const ble_hs_adv_fields &fields = {},
            int event_type = BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, uint8_t type = 0, int rssi = -40,
            int parse_status = 0) {
    const BleTestAdvertisement parsed{fields, parse_status};
    ble_gap_event event{};
    event.type = BLE_GAP_EVENT_DISC;
    event.disc = {discovery_address(id, type), rssi, event_type, sizeof(parsed),
                  reinterpret_cast<const uint8_t *>(&parsed)};
    assert(!scan_callback(&event, scan_cookie));
}

void merging_reports() {
    report(99, {}, BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, 0, -1, -1);
    assert(!table.count);
    uint8_t name[] = "R-12 owned";
    uint8_t manufacturer[]{0x5a, 0x58, 0x99};
    ble_uuid16_t small[]{BLE_UUID16_INIT(0x1800), BLE_UUID16_INIT(0x1800)};
    ble_uuid32_t medium[]{
        {{BLE_UUID_TYPE_32}, 0x1800}, {{BLE_UUID_TYPE_32}, 0xffe0}, {{BLE_UUID_TYPE_32}, 0x1800}};
    ble_uuid128_t large[3]{};
    for (auto &uuid : large) {
        uuid.u.type = BLE_UUID_TYPE_128;
        uuid.value[0] = 0xa0;
        uuid.value[15] = 0x91;
    }
    large[1].value[15] = 0x92;
    auto fields = named_fields(reinterpret_cast<const char *>(name));
    fields.mfg_data = manufacturer;
    fields.mfg_data_len = sizeof(manufacturer);
    fields.uuids16 = small;
    fields.num_uuids16 = 2;
    fields.uuids32 = medium;
    fields.num_uuids32 = 3;
    fields.uuids128 = large;
    fields.num_uuids128 = 3;
    report(1, fields, BLE_HCI_ADV_RPT_EVTYPE_NONCONN_IND);
    assert(table.count == 1 && table.devices[0].candidate && !table.devices[0].connectable &&
           !table.devices[0].ffe0);
    assert(table.devices[0].manufacturer == 0x585a && table.devices[0].service_count == 5);
    // All parser-owned storage can change immediately after the callback.
    std::memset(name, 'x', sizeof(name));
    manufacturer[0] = 0;
    small[0].value = 0;
    medium[0].value = 0;
    std::memset(large, 0, sizeof(large));
    assert(!std::strcmp(table.devices[0].name, "R-12 owned"));
    assert(table.devices[0].manufacturer == 0x585a);
    assert(table.devices[0].services[0].u16.value == 0x1800);
    assert(table.devices[0].services[1].u32.value == 0x1800 &&
           table.devices[0].services[2].u32.value == 0xffe0);
    assert(table.devices[0].services[3].u128.value[0] == 0xa0 &&
           table.devices[0].services[3].u128.value[15] == 0x91 &&
           table.devices[0].services[4].u128.value[15] == 0x92);

    fields = named_fields("ordinary");
    const uint8_t other_manufacturer[]{0x34, 0x12};
    fields.mfg_data = other_manufacturer;
    fields.mfg_data_len = sizeof(other_manufacturer);
    report(1, fields, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, 0, -51);
    assert(table.count == 1 && !table.devices[0].candidate && !table.devices[0].connectable);
    assert(!std::strcmp(table.devices[0].name, "ordinary") && table.devices[0].manufacturer == 0x1234);
    fields.name_len = 0;
    fields.mfg_data_len = 1;
    report(1, fields, BLE_HCI_ADV_RPT_EVTYPE_DIR_IND, 0, -52);
    assert(table.devices[0].connectable && !std::strcmp(table.devices[0].name, "ordinary") &&
           table.devices[0].manufacturer == 0x1234);
    fields = {};
    const ble_uuid16_t service[]{BLE_UUID16_INIT(0xffe0), BLE_UUID16_INIT(0xffe0)};
    fields.uuids16 = service;
    fields.num_uuids16 = 2;
    report(1, fields, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, 0, -53);
    assert(table.devices[0].ffe0 && table.devices[0].candidate && table.devices[0].service_count == 6);
    fields = named_fields("replacement");
    const uint8_t zero_manufacturer[]{0, 0};
    fields.mfg_data = zero_manufacturer;
    fields.mfg_data_len = 2;
    report(1, fields, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, 0, -54);
    report(1, {}, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, 0, -55);
    assert(table.devices[0].ffe0 && table.devices[0].candidate && table.devices[0].connectable);
    assert(!std::strcmp(table.devices[0].name, "replacement") && !table.devices[0].manufacturer);
    report(1, named_fields("bad parse"), BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, 0, -1, -1);
    assert(table.devices[0].rssi == -55 && !std::strcmp(table.devices[0].name, "replacement"));

    // Address type is part of identity; a changed address retains arrival order.
    report(1, named_fields("RO-12 random"), BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, 1);
    report(2, named_fields("ordinary"));
    ble_uuid16_t many[9]{};
    for (unsigned i = 0; i < 9; ++i)
        many[i] = {{BLE_UUID_TYPE_16}, uint16_t(0x1800 + i)};
    many[8].value = 0xffe0;
    fields = {};
    fields.uuids16 = many;
    fields.num_uuids16 = 9;
    report(3, fields, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP);
    report(3, fields, BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP);
    assert(table.count == 4 && !table.dropped);
    assert(table.devices[0].address.type == 0 && table.devices[1].address.type == 1 &&
           table.devices[2].address.val[0] == 2);
    assert(table.devices[3].service_count == 8 && table.devices[3].ffe0 && table.devices[3].candidate &&
           !table.devices[3].connectable);
    for (unsigned i = 0; i < 8; ++i)
        assert(table.devices[3].services[i].u16.value == 0x1800 + i);
}

void prefix_reports() {
    const struct {
        const char *name;
        bool candidate;
    } cases[]{{"R-12", true},   {"R-12 synthetic", true},  {"RO-12", true}, {"RO-12 synthetic", true},
              {"BDR12", true},  {"BDR12 synthetic", true}, {"r-12", false}, {"ro-12", false},
              {"bdr12", false}, {"XR-12", false},          {"R-1", false},  {"RO-1", false},
              {"BDR1", false},  {"R-13", false},           {"", false}};
    unsigned id = 1;
    for (const auto &item : cases) {
        report(id++, named_fields(item.name));
        assert(table.devices[table.count - 1].candidate == item.candidate);
    }
    const uint8_t dirty[]{'R', '-', '1', '2', 0, 31, 32, 126, 127, 255};
    ble_hs_adv_fields fields{};
    fields.name = dirty;
    fields.name_len = sizeof(dirty);
    report(id++, fields);
    assert(!std::strcmp(table.devices[table.count - 1].name, "R-12__ ~__"));
    assert(table.devices[table.count - 1].candidate);
    char long_name[60];
    std::memset(long_name, 'x', sizeof(long_name));
    std::memcpy(long_name, "RO-12", 5);
    long_name[38] = 'Z';
    fields.name = reinterpret_cast<const uint8_t *>(long_name);
    fields.name_len = sizeof(long_name);
    report(id++, fields);
    assert(std::strlen(table.devices[table.count - 1].name) == 39 &&
           table.devices[table.count - 1].name[38] == 'Z' && table.devices[table.count - 1].candidate);
    const uint8_t manufacturer[]{0x5a, 0x58};
    fields = {};
    fields.mfg_data = manufacturer;
    fields.mfg_data_len = 2;
    report(id++, fields);
    assert(table.devices[table.count - 1].candidate && table.devices[table.count - 1].manufacturer == 0x585a);
    const uint8_t reversed[]{0x58, 0x5a};
    fields.mfg_data = reversed;
    report(id++, fields);
    assert(!table.devices[table.count - 1].candidate &&
           table.devices[table.count - 1].manufacturer == 0x5a58);
    fields.mfg_data_len = 1;
    report(id, fields);
    assert(!table.devices[table.count - 1].candidate && !table.devices[table.count - 1].manufacturer);
}

void capacity_reports() {
    for (unsigned i = 1; i <= 32; ++i)
        report(i, named_fields(i == 1 || i == 4 ? "R-12 preserved" : "ordinary"));
    assert(table.count == 32 && !table.dropped);
    report(33);
    assert(table.count == 32 && table.dropped == 1);
    report(34, named_fields("RO-12 replacement"), BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, 1, -70);
    assert(table.devices[0].address.val[0] == 1 && table.devices[1].address.val[0] == 34 &&
           table.devices[1].address.type == 1 && !table.devices[1].connectable &&
           table.devices[1].rssi == -70 && table.devices[2].address.val[0] == 3 && table.dropped == 1);
    report(3, named_fields("BDR12 updated"));
    assert(table.devices[2].candidate && table.devices[2].address.val[0] == 3 && table.count == 32);
    report(35, named_fields("R-12 next"));
    assert(table.devices[3].address.val[0] == 4 && table.devices[4].address.val[0] == 35 &&
           table.dropped == 1);
    // Upgrade duplicates in place until every slot is a candidate.
    for (size_t i = 0; i < table.count; ++i) {
        const auto address = table.devices[i].address;
        report(address.val[0], named_fields("R-12 full"), BLE_HCI_ADV_RPT_EVTYPE_ADV_IND, address.type);
    }
    report(36, named_fields("R-12 dropped"));
    report(37);
    assert(table.count == 32 && table.dropped == 3);
    for (size_t i = 0; i < table.count; ++i)
        assert(table.devices[i].candidate && table.devices[i].connectable &&
               table.devices[i].address.val[0] != 36 && table.devices[i].address.val[0] != 37);
}

void discovery_cases() {
    scenario = Scan::Normal;
    scan_reports = merging_reports;
    auto output = execute(scan());
    assert(serial_scan_valid && output.find("\"address\":\"02:02:03:04:05:01\"") != std::string::npos);
    assert(execute(battery_ble::read(3)).find("not_a_connectable_battery_candidate") != std::string::npos);
    assert(execute(battery_ble::read(4)).find("not_a_connectable_battery_candidate") != std::string::npos);

    battery::Result result;
    const auto completed = [](const battery::Result &value, void *context) {
        *static_cast<battery::Result *>(context) = value;
    };
    assert(execute(scan(completed, &result)).empty() && !serial_scan_valid);
    assert(!result.error && result.scan && result.device_count == 4);
    for (size_t i = 0; i < result.device_count; ++i) {
        const auto &out = result.devices[i];
        const auto &source = table.devices[i];
        for (size_t j = 0; j < 6; ++j)
            assert(out.address.bytes[j] == source.address.val[5 - j]);
        assert(out.address.type == source.address.type && !std::strcmp(out.name, source.name) &&
               out.rssi == source.rssi && out.candidate == source.candidate &&
               out.connectable == source.connectable && out.manufacturer == source.manufacturer);
    }
    assert(execute(battery_ble::read(1)).find("scan_index_not_found") != std::string::npos);
    const auto target = result.devices[1];
    reply = Reply::Good;
    assert(execute(read_address(target, completed, &result)).empty());
    assert(!result.error && result.has_sample && !result.scan);
    assert(connected_address.type == 1);
    const auto expected_address = discovery_address(1, 1);
    assert(!std::memcmp(connected_address.val, expected_address.val, 6));

    scan_reports = prefix_reports;
    execute(scan());
    scan_reports = capacity_reports;
    output = execute(scan());
    assert(serial_scan_valid && table.count == 32);
    size_t position = 0;
    for (unsigned i = 1; i <= 32; ++i) {
        position = output.find("ble_device {\"index\":" + std::to_string(i) + ",", position);
        assert(position != std::string::npos);
        ++position;
    }
    assert(output.find("ble_device ", position) == std::string::npos);
    assert(execute(battery_ble::read(0)).find("scan_index_not_found") != std::string::npos);
    assert(execute(battery_ble::read(33)).find("scan_index_not_found") != std::string::npos);
    assert(execute(battery_ble::read(32)).find("\"status\":\"ok\"") != std::string::npos);
    assert(connected_address.val[0] == 32 && connected_address.type == 0);
    scan_reports = nullptr;
}
