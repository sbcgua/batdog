#pragma once
#include "monitor_fixture.hpp"
#include <algorithm>

void registry_compatibility() {
    // Synthetic little-endian v1 bytes. Keep these offsets independent of the C++ types.
    constexpr size_t first = 8, second = first + 113;
    constexpr size_t type = 6, advertised = 7, alias = 47, suffix = 96;
    std::vector<uint8_t> blob(1140);
    blob[0] = 1; // Version
    blob[4] = 2; // Count
    const uint8_t address[] = {0x02, 0xab, 0x30, 0xcd, 0x45, 0xef};
    for (size_t offset : {first, second}) {
        std::memcpy(blob.data() + offset, address, 6);
        std::memcpy(blob.data() + offset + advertised, "Fixture", 8);
    }
    blob[second + type] = 1;
    std::memcpy(blob.data() + first + alias, "Alpha", 6);
    std::memcpy(blob.data() + second + alias, "Beta", 5);
    std::memcpy(blob.data() + second + suffix, "123", 4);
    disk["config"] = blob;
    disk["c02ab30cd45ef-0"] = {0x50, 0xc3, 0, 0}; // 50,000 mAh
    disk["c02ab30cd45ef-1"] = {0xf8, 0x24, 1, 0}; // 75,000 mAh
    auto &store = monitor_service::store;
    assert(monitor_service::initialize() && store.config.count == 2);
    assert(writes == 0 && commits == 0);
    assert(store.find_id("02ab30cd45ef-0") == 0 && store.find_id("02ab30cd45ef-1") == 1);
    assert(store.runtime[0].nominal_ah == 50 && store.runtime[1].nominal_ah == 75);
    const auto &entry = store.config.entries[1];
    assert(!std::strcmp(entry.advertised_name, "Fixture"));
    assert(!std::strcmp(entry.alias, "Beta") && !std::strcmp(entry.app_suffix, "123"));

    // Check the bytes a previous firmware would read, ignoring padding and string tails.
    assert(store.rename(1, "Workshop", "456") == monitor::Error::None);
    assert(writes == 1 && commits == 1);
    const auto &saved = disk.at("config");
    assert(saved.size() == 1140 && !std::memcmp(saved.data(), blob.data(), 8));
    assert(!std::memcmp(saved.data() + second + alias, "Workshop", 9));
    assert(!std::memcmp(saved.data() + second + suffix, "456", 4));
    // Unlike unchanged settings, an unchanged rename still saves the registry.
    assert(store.rename(1, "Workshop", "456") == monitor::Error::None);
    assert(writes == 2 && commits == 2);
    assert(store.remove(0) == monitor::Error::None);
    assert(writes == 3 && commits == 3);
    const auto &shifted = disk.at("config");
    const uint8_t header[] = {1, 0, 0, 0, 1, 0, 0, 0};
    assert(shifted.size() == 1140 && !std::memcmp(shifted.data(), header, 8));
    assert(!std::memcmp(shifted.data() + first, blob.data() + second, advertised + 8));
    assert(monitor_service::initialize() && store.config.count == 1);
    assert(store.find_id("02ab30cd45ef-1") == 0 && store.runtime[0].nominal_ah == 75);
    assert(!std::strcmp(store.config.entries[0].alias, "Workshop"));
    assert(!std::strcmp(store.config.entries[0].app_suffix, "456"));

    auto reject = [&](size_t offset, uint8_t value, size_t length = 1) {
        auto bad = blob;
        std::fill_n(bad.begin() + offset, length, value);
        disk["config"] = bad;
        assert(!monitor_service::initialize() && store.config.count == 0);
        assert(!std::strcmp(monitor_service::storage_error, "invalid_saved_registry_not_erased"));
        assert(disk.at("config") == bad);
    };
    reject(0, 2);             // Unknown version
    reject(4, 11);            // Too many entries
    reject(first, 0, 6);      // Empty address
    reject(second + type, 2); // Unknown type
    reject(second + type, 0); // Duplicate identity
    reject(first + advertised, 'x', 40);
    reject(first + alias, 'x', 49);
    reject(first + suffix, 'x', 17);
    reject(first + alias, 0);    // Empty alias
    reject(first + alias, 0xff); // Invalid UTF-8
    reject(second + suffix, 0xff);
    for (size_t size : {1139, 1141}) {
        disk["config"] = blob;
        disk.at("config").resize(size);
        assert(!monitor_service::initialize() && disk.at("config").size() == size);
    }
    assert(writes == 3 && commits == 3 && !nvs.handle);
    disk.clear();
}
