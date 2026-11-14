#include "monitor_core.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

struct Disk { monitor::Config config; bool writable = true; unsigned writes = 0; };
bool persist(const monitor::Config &config, void *context) {
    auto &disk = *static_cast<Disk *>(context);
    if (!disk.writable || !monitor::valid_config(config)) return false;
    disk.config = config; ++disk.writes; return true;
}
battery::Result scan_result(unsigned count) {
    battery::Result result; result.scan = true; result.device_count = count;
    for (unsigned i = 0; i < count; ++i) {
        auto &device = result.devices[i]; device.address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        std::snprintf(device.name, sizeof(device.name), "Fixture %u", i);
        device.candidate = device.connectable = true;
    }
    return result;
}
battery::Result reading(unsigned soc = 70) {
    battery::Result result; result.has_sample = true;
    result.sample.soc_pct = soc; result.sample.current_a = -4.5; result.sample.voltage_v = 13.1;
    result.duration_ms = 1500; return result;
}
void fleet(unsigned size) {
    Disk disk;
    monitor::Store store; store.initialize({}, persist, &disk);
    uint32_t scan_id, duplicate;
    assert(!store.scan(scan_id)); assert(!store.scan(duplicate) && duplicate == scan_id);
    auto *job = store.next(0); assert(job && job->id == scan_id && !store.next(0));
    const auto discovered = scan_result(size);
    store.complete(scan_id, discovered, 10);
    for (unsigned i = 0; i < size; ++i) {
        monitor::Entry entry; entry.address = discovered.devices[i].address;
        std::snprintf(entry.alias, sizeof(entry.alias), "Battery %u", i);
        uint32_t id;
        assert(!store.add(scan_id, entry, id));
        assert(store.config.count == i); // Not registered before protocol verification.
        assert(!store.add(scan_id, entry, duplicate) && duplicate == id);
        job = store.next(20); assert(job && job->id == id);
        store.complete(id, reading(), 1000);
        assert(store.config.count == i + 1 && store.cache[i].valid);
    }
    assert(disk.writes == size);
    monitor::Store rebooted; rebooted.initialize(disk.config, persist, &disk);
    assert(rebooted.config.count == size && !rebooted.cache[0].valid);
    for (unsigned i = 0; i < size; ++i) {
        uint32_t id;
        assert(!store.refresh(i, 1001, true, id) && id == 0);
        assert(!store.refresh(i, 60000, true, id) && id);
        assert(!store.refresh(i, 60000, false, duplicate) && duplicate == id);
    }
    for (unsigned i = 0; i < size; ++i) {
        job = store.next(60000); assert(job && job->attempts == 1);
        const auto id = job->id;
        assert(!store.next(60000));
        auto result = reading(80);
        if (i % 3 == 0) { result.error = "response_timeout_or_disconnect"; result.has_sample = false; }
        store.complete(id, result, 61000 + i);
        assert(store.cache[i].valid);
        assert(store.cache[i].sample.soc_pct == (i % 3 == 0 ? 70 : 80));
        assert(bool(*store.cache[i].error) == (i % 3 == 0));
    }
    assert(!store.next(99999));
    const unsigned before = disk.writes;
    disk.writable = false;
    assert(store.rename(0, "Changed", "ABC"));
    assert(std::strcmp(store.config.entries[0].alias, "Battery 0") == 0);
    assert(store.remove(0) && store.config.count == size && disk.writes == before);
    disk.writable = true;
    assert(!store.rename(0, "Changed", "ABC"));
    assert(!store.remove(0) && store.config.count == size - 1);
    assert(store.cache[0].sample.soc_pct == 80); // Cache follows shifted identity.
}
int main() {
    fleet(5); fleet(10);
    assert(std::strcmp(monitor::activity(-0.051), "Discharging") == 0);
    assert(std::strcmp(monitor::activity(0.051), "Charging") == 0);
    assert(std::strcmp(monitor::activity(-0.04), "Idle") == 0);
    assert(std::strcmp(monitor::activity(NAN), "Unknown") == 0);
    assert(!monitor::valid_label("bad\nname", 49));
    assert(!monitor::valid_label("\xc0\x80", 49));
    assert(monitor::valid_label("\xd0\xa2\xd0\xb5\xd1\x81\xd1\x82", 49));
    battery::Address address;
    assert(!monitor::parse_address("00:00:00:00:00:00", 0, address));
    assert(!monitor::parse_address("02:00:00:00:00:gg", 0, address));
    assert(!monitor::parse_address("02:00:00:00:00:01", 3, address));
    assert(monitor::parse_address("02:00:00:00:00:01", 0, address));
    Disk disk; monitor::Store store; store.initialize({}, persist, &disk);
    uint32_t id; assert(!store.scan(id)); store.next(0); store.complete(id, scan_result(11), 1);
    const uint32_t generation = id;
    for (unsigned i = 0; i < 10; ++i) {
        monitor::Entry entry; entry.address = store.discovered[i].address; std::strcpy(entry.alias, "Fixture");
        assert(!store.add(generation, entry, id));
    }
    monitor::Entry extra; extra.address = store.discovered[10].address; std::strcpy(extra.alias, "Extra");
    assert(std::strcmp(store.add(generation, extra, id), "registry_full") == 0);
    auto *job = store.next(10); assert(job);
    const uint32_t retry_id = job->id;
    battery::Result failed; failed.error = "connect_failed";
    store.complete(retry_id, failed, 20);
    job = store.next(20); assert(job && job->id != retry_id); // Others proceed during retry backoff.
    store.complete(job->id, reading(), 30);
    job = store.next(1020); assert(job && job->id == retry_id && job->attempts == 2);
    store.complete(retry_id, failed, 1100);
    for (const auto &item : store.jobs) if (item.id == retry_id) assert(item.state == monitor::State::Error);
    assert(store.config.count == 1); // Failed registration was not persisted.
    monitor::Config corrupt = disk.config; corrupt.version = 99; assert(!monitor::valid_config(corrupt));
    corrupt = disk.config; corrupt.count = 11; assert(!monitor::valid_config(corrupt));
    std::puts("PASS monitor core: 5/10 fixtures, dedup, unknown reboot, stale retention, bounded retry, atomic storage, limits, labels, activity");
}
