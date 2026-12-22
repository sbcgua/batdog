#include "monitor_core.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

struct Disk {
    monitor::Config config;
    bool writable = true;
    unsigned writes = 0;
};
bool persist(const monitor::Config &config, void *context) {
    auto &disk = *static_cast<Disk *>(context);
    if (!disk.writable || !monitor::valid_config(config))
        return false;
    disk.config = config;
    ++disk.writes;
    return true;
}
battery::Result scan_result(unsigned count) {
    battery::Result result;
    result.scan = true;
    result.device_count = count;
    for (unsigned i = 0; i < count; ++i) {
        auto &device = result.devices[i];
        device.address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        std::snprintf(device.name, sizeof(device.name), "Fixture %u", i);
        device.candidate = device.connectable = true;
    }
    return result;
}
battery::Result reading(unsigned soc = 70) {
    battery::Result result;
    result.has_sample = true;
    result.sample.soc_pct = soc;
    result.sample.current_a = -4.5;
    result.sample.voltage_v = 13.1;
    result.duration_ms = 1500;
    return result;
}
void fleet(unsigned size) {
    Disk disk;
    monitor::Store store;
    store.initialize({}, persist, &disk);
    store.set_interval(0); // Preserve explicit coverage of legacy freshness requests.
    uint32_t scan_id, duplicate;
    assert(store.scan(scan_id) == monitor::Error::None);
    assert(store.scan(duplicate) == monitor::Error::None && duplicate == scan_id);
    auto *job = store.next(0);
    assert(job && job->id == scan_id && !store.next(0));
    const auto discovered = scan_result(size);
    store.complete(scan_id, discovered, 10);
    for (unsigned i = 0; i < size; ++i) {
        monitor::Entry entry;
        entry.address = discovered.devices[i].address;
        std::snprintf(entry.alias, sizeof(entry.alias), "Battery %u", i);
        uint32_t id;
        assert(store.add(scan_id, entry, id) == monitor::Error::None);
        assert(store.config.count == i); // Not registered before protocol verification.
        assert(store.add(scan_id, entry, duplicate) == monitor::Error::None && duplicate == id);
        job = store.next(20);
        assert(job && job->id == id);
        store.complete(id, reading(), 1000);
        assert(store.config.count == i + 1 && store.runtime[i].cache.valid);
    }
    assert(disk.writes == size);
    monitor::Store rebooted;
    rebooted.initialize(disk.config, persist, &disk);
    assert(rebooted.config.count == size && !rebooted.runtime[0].cache.valid);
    for (unsigned i = 0; i < size; ++i) {
        uint32_t id;
        assert(store.refresh(i, 1001, true, id) == monitor::Error::None && id == 0);
        assert(store.refresh(i, 60000, true, id) == monitor::Error::None && id);
        assert(store.refresh(i, 60000, false, duplicate) == monitor::Error::None && duplicate == id);
    }
    for (unsigned i = 0; i < size; ++i) {
        job = store.next(60000);
        assert(job && job->attempts == 1);
        const auto id = job->id;
        assert(!store.next(60000));
        auto result = reading(80);
        if (i % 3 == 0) {
            result.error = battery::Error::diagnostic("response_timeout_or_disconnect");
            result.has_sample = false;
        }
        store.complete(id, result, 61000 + i);
        assert(store.runtime[i].cache.valid);
        assert(store.runtime[i].cache.sample.soc_pct == (i % 3 == 0 ? 70 : 80));
        assert(bool(*store.runtime[i].cache.error) == (i % 3 == 0));
    }
    assert(!store.next(99999));
    const unsigned before = disk.writes;
    disk.writable = false;
    assert(store.rename(0, "Changed", "ABC") == monitor::Error::StorageFailed);
    assert(std::strcmp(store.config.entries[0].alias, "Battery 0") == 0);
    assert(store.remove(0) == monitor::Error::StorageFailed && store.config.count == size &&
           disk.writes == before);
    disk.writable = true;
    assert(store.rename(0, "Changed", "ABC") == monitor::Error::None);
    assert(store.remove(0) == monitor::Error::None && store.config.count == size - 1);
    assert(store.runtime[0].cache.sample.soc_pct == 80); // Cache follows shifted identity.
}
void removal(unsigned removed) {
    Disk disk;
    monitor::Store store;
    store.initialize({}, persist, &disk);
    uint32_t scan, id;
    assert(store.scan(scan) == monitor::Error::None && store.next(0));
    store.complete(scan, scan_result(3), 1);
    for (unsigned i = 0; i < 3; ++i) {
        monitor::Entry entry;
        entry.address = store.discovered[i].address;
        std::snprintf(entry.alias, sizeof(entry.alias), "Pack %u", i);
        assert(store.add(scan, entry, id) == monitor::Error::None && store.next(10 + i));
        store.complete(id, reading(40 + i), 11 + i);
        store.runtime[i].nominal_ah = 50 + i;
    }
    battery::Result failed;
    failed.error = battery::Error::diagnostic("timeout");
    assert(store.refresh(2, 20, false, id) == monitor::Error::None && store.next(20));
    store.complete(id, failed, 21);

    const auto original = store.config;
    auto check = [&](unsigned slot, unsigned pack) {
        assert(store.config.entries[slot].address == original.entries[pack].address);
        const auto &cache = store.runtime[slot].cache;
        const auto &stats = store.runtime[slot].analytics;
        assert(cache.valid && cache.sample.soc_pct == 40 + pack && cache.sampled_ms == 11 + pack);
        assert(cache.attempted_ms == (pack == 2 ? 21 : 11 + pack));
        assert(!std::strcmp(cache.error, pack == 2 ? "timeout" : ""));
        assert(stats.failures == (pack == 2 ? 1U : 0U) && stats.minimum == 40 + pack);
        assert(stats.history(21, analytics::kSlots - 1) == 40 + pack);
        assert(store.runtime[slot].nominal_ah == 50 + pack);
    };
    disk.writable = false;
    assert(store.remove(removed) == monitor::Error::StorageFailed);
    assert(store.config.count == 3 && disk.writes == 3);
    for (unsigned i = 0; i < 3; ++i)
        check(i, i);
    disk.writable = true;
    assert(store.remove(removed) == monitor::Error::None && store.config.count == 2 && disk.writes == 4);
    for (unsigned i = 0; i < 2; ++i)
        check(i, i < removed ? i : i + 1);

    // Reuse the vacated slot in a later bucket. No previous minimum, history or error may survive.
    const auto later = analytics::kSlotMs + 100;
    assert(store.add(scan, original.entries[removed], id) == monitor::Error::None && store.next(later));
    store.complete(id, reading(90), later);
    assert(store.find(original.entries[removed].address) == 2 && disk.writes == 5);
    assert(store.runtime[2].cache.sample.soc_pct == 90 && !*store.runtime[2].cache.error &&
           store.runtime[2].nominal_ah == 100);
    const auto &stats = store.runtime[2].analytics;
    assert(stats.minimum == 90 && stats.observations() == 1 && !stats.failures);
    assert(stats.history(later, analytics::kSlots - 2) == analytics::kMissing);
}
void shift_during_batch() {
    Disk disk;
    monitor::Config config;
    config.count = 5;
    for (unsigned i = 0; i < config.count; ++i) {
        auto &entry = config.entries[i];
        entry.address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        std::snprintf(entry.alias, sizeof(entry.alias), "Pack %u", i);
    }
    monitor::Store store;
    store.initialize(config, persist, &disk);
    store.schedule(5000);
    auto *first = store.next(5000);
    assert(first && first->scheduled);
    const auto first_id = first->id;
    store.complete(first_id, reading(50), 5100);
    auto *second = store.next(5100);
    assert(second);
    store.complete(second->id, reading(51), 5200);
    auto *retry = store.next(5200);
    assert(retry);
    battery::Result failed;
    failed.error = battery::Error::connect_failed();
    failed.duration_ms = 100;
    store.complete(retry->id, failed, 5300);
    auto *running = store.next(5300);
    assert(running);
    uint32_t queued_id;
    assert(store.refresh(4, 5300, true, queued_id) == monitor::Error::None && queued_id);

    assert(store.remove(0) == monitor::Error::None);
    assert(first->id == first_id && first->state == monitor::State::Done &&
           !std::strcmp(first->entry.alias, "Pack 0"));
    for (unsigned i = 1; i < 4; ++i)
        assert(store.remove(i) == monitor::Error::BatteryBusy);
    assert(disk.writes == 1 && store.next_check_ms(0) == 305200);
    store.complete(running->id, reading(53), 5400);
    auto *queued = store.next(5400);
    assert(queued && queued->id == queued_id && queued->scheduled);
    store.complete(queued_id, reading(54), 5500);
    assert(!store.next(6299) && store.next(6300) == retry);
    store.schedule(305200); // The second pack is due, but the retry still owns this batch.
    assert(!store.pending(config.entries[1].address));
    store.complete(retry->id, reading(52), 305201);
    assert(retry->state == monitor::State::Done && retry->attempts == 2 && retry->duration_ms == 1600);
    assert(!std::strcmp(retry->retry_error, "connect_failed") && !*retry->error);
    for (unsigned i = 0; i < 4; ++i) {
        assert(store.config.entries[i].address == config.entries[i + 1].address);
        assert(store.runtime[i].cache.sample.soc_pct == 51 + i &&
               store.runtime[i].analytics.minimum == 51 + i);
    }
    store.schedule(305201);
    auto *next = store.next(305201);
    assert(next && next->scheduled && next->entry.address == config.entries[1].address);
}
void periodic() {
    Disk disk;
    monitor::Config config;
    config.count = 10;
    for (unsigned i = 0; i < 10; ++i) {
        config.entries[i].address.bytes = {2, 0, 0, 0, 0, uint8_t(i + 1)};
        std::strcpy(config.entries[i].alias, "Periodic fixture");
    }
    monitor::Store store;
    store.initialize(config, persist, &disk);
    assert(store.interval_minutes == 5 && store.stale_ms() == 360000);
    assert(!store.set_interval(61) && store.interval_minutes == 5);
    assert(store.next_check_ms(0) == 5000);
    store.schedule(4999);
    assert(!store.next(4999));
    store.schedule(5000);
    auto *job = store.next(5000);
    assert(job && job->scheduled);
    uint32_t first = job->id, manual = 0;
    assert(store.refresh(0, 5001, false, manual) == monitor::Error::None && manual == first);
    assert(!job->scheduled); // Manual requests share the read but survive Off.
    battery::Result failed;
    failed.error = battery::Error::diagnostic("response_timeout_or_disconnect");
    store.complete(first, failed, 6000);
    for (unsigned i = 1; i < 10; ++i) {
        job = store.next(7000 + i);
        assert(job && job->scheduled);
        store.complete(job->id, reading(), 8000 + i);
    }
    assert(!store.runtime[0].cache.valid &&
           !std::strcmp(store.runtime[0].cache.error, "response_timeout_or_disconnect"));
    store.schedule(305999);
    assert(!store.next(305999));
    assert(store.refresh(0, 10000, true, manual) == monitor::Error::None &&
           !manual); // Error does not cause tab-driven retry storms.
    store.schedule(306000);
    job = store.next(306000);
    assert(job && job->entry.address == config.entries[0].address);
    store.schedule(400000); // No second batch while the first is running.
    store.complete(job->id, reading(91), 400000);
    assert(store.next_check_ms(0) == 700000);
    store.schedule(400000); // Other batteries are due; one read per entry, no catch-up.
    job = store.next(400000);
    assert(job);
    uint32_t keep = 0;
    assert(store.refresh(2, 400000, false, keep) == monitor::Error::None);
    assert(store.set_interval(0));
    assert(store.next_check_ms(0) == 0);
    unsigned cancelled = 0;
    for (const auto &item : store.jobs)
        if (item.state == monitor::State::Cancelled)
            ++cancelled;
    assert(cancelled == 7); // One running and one manual read remain.
    store.complete(job->id, failed, 401000);
    assert(store.runtime[1].cache.valid && store.runtime[1].cache.sample.soc_pct == 70 &&
           *store.runtime[1].cache.error);
    job = store.next(401000);
    assert(job && job->id == keep);
    store.complete(keep, reading(), 402000);
    store.schedule(9999999);
    assert(!store.next(9999999));
    assert(store.set_interval(1));
    store.schedule(9999999);
    unsigned queued = 0;
    for (const auto &item : store.jobs)
        if (item.state == monitor::State::Queued)
            ++queued;
    assert(queued == 10 && disk.writes == 0); // Scheduling never persists telemetry.
    assert(store.stale_ms() == 120000);
    monitor::Store rebooted;
    rebooted.initialize(config, persist, &disk);
    rebooted.set_interval(0);
    rebooted.schedule(5000);
    assert(!rebooted.next(5000) && !rebooted.runtime[0].cache.valid);
}
void refresh_retries() {
    monitor::Config config;
    config.count = 1;
    auto &address = config.entries[0].address;
    address.bytes = {2, 0, 0, 0, 0, 1};
    std::strcpy(config.entries[0].alias, "Retry fixture");
    monitor::Store store;
    store.initialize(config, nullptr, nullptr);
    const auto &cache = store.runtime[0].cache;
    const auto &analytics = store.runtime[0].analytics;
    battery::Result failed;
    failed.error = battery::Error::connect_failed();
    failed.duration_ms = 500;

    // The first scheduled check stays unreported throughout backoff.
    store.schedule(5000);
    auto *job = store.next(5000);
    assert(job && job->scheduled);
    store.complete(job->id, failed, 5500);
    assert(job->state == monitor::State::Queued && store.pending(address));
    assert(job->attempts == 1 && !*job->error && !std::strcmp(job->retry_error, "connect_failed"));
    assert(!cache.attempted_ms && !*cache.error && !analytics.failures);
    assert(!store.next(6499) && store.next(6500) == job);
    store.complete(job->id, reading(75), 8000);
    assert(job->state == monitor::State::Done && job->attempts == 2 && job->duration_ms == 2000);
    assert(!*job->error && !std::strcmp(job->retry_error, "connect_failed"));
    assert(!store.pending(address) && cache.valid && cache.attempted_ms == 8000 && !*cache.error);
    assert(store.next_check_ms(0) == 308000 && !analytics.failures);

    // A manual refresh must keep the previous good result until both attempts fail.
    uint32_t id;
    assert(store.refresh(0, 9000, false, id) == monitor::Error::None);
    job = store.next(9000);
    assert(job && job->id == id);
    store.complete(id, failed, 9500);
    assert(store.pending(address) && !*cache.error && cache.attempted_ms == 8000);
    assert(!analytics.failures && store.next_check_ms(0) == 308000);
    assert(store.next(10500) == job);
    store.complete(id, failed, 11000);
    assert(job->state == monitor::State::Error && !store.pending(address));
    assert(cache.attempted_ms == 11000 && !std::strcmp(cache.error, "connect_failed"));
    assert(cache.valid && cache.sampled_ms == 8000 && cache.sample.soc_pct == 75);
    assert(analytics.failures == 1 && store.next_check_ms(0) == 311000);

    // Turning checks off during backoff cancels the job without publishing its attempt.
    store.schedule(311000);
    job = store.next(311000);
    assert(job && job->scheduled);
    store.complete(job->id, failed, 311500);
    assert(store.set_interval(0) && job->state == monitor::State::Cancelled);
    assert(!store.pending(address) && cache.attempted_ms == 11000 && analytics.failures == 1);

    // An identical diagnostic from a different stage must not trigger a retry.
    assert(store.refresh(0, 312000, false, id) == monitor::Error::None);
    job = store.next(312000);
    assert(job && job->id == id);
    failed.error = battery::Error::diagnostic("connect_failed");
    store.complete(id, failed, 312500);
    assert(job->state == monitor::State::Error && job->attempts == 1 && !*job->retry_error);
    assert(!std::strcmp(job->error, "connect_failed") && !store.pending(address));
}
int main() {
    fleet(5);
    fleet(10);
    for (unsigned i = 0; i < 3; ++i)
        removal(i);
    shift_during_batch();
    periodic();
    refresh_retries();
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
    Disk disk;
    monitor::Store store;
    store.initialize({}, persist, &disk);
    uint32_t id;
    assert(store.scan(id) == monitor::Error::None);
    store.next(0);
    store.complete(id, scan_result(11), 1);
    const uint32_t generation = id;
    for (unsigned i = 0; i < 10; ++i) {
        monitor::Entry entry;
        entry.address = store.discovered[i].address;
        std::strcpy(entry.alias, "Fixture");
        assert(store.add(generation, entry, id) == monitor::Error::None);
    }
    monitor::Entry extra;
    extra.address = store.discovered[10].address;
    std::strcpy(extra.alias, "Extra");
    assert(store.add(generation, extra, id) == monitor::Error::RegistryFull);
    auto *job = store.next(10);
    assert(job);
    const uint32_t retry_id = job->id;
    battery::Result failed;
    failed.error = battery::Error::connect_failed();
    store.complete(retry_id, failed, 20);
    job = store.next(20);
    assert(job && job->id != retry_id); // Others proceed during retry backoff.
    store.complete(job->id, reading(), 30);
    job = store.next(1020);
    assert(job && job->id == retry_id && job->attempts == 2);
    store.complete(retry_id, failed, 1100);
    for (const auto &item : store.jobs)
        if (item.id == retry_id)
            assert(item.state == monitor::State::Error);
    assert(store.config.count == 1); // Failed registration was not persisted.
    disk.writable = false;
    job = store.next(1200);
    assert(job && job->kind == monitor::Kind::Register);
    store.complete(job->id, reading(), 1300);
    assert(job->state == monitor::State::Error && !std::strcmp(job->error, "storage_failed"));
    assert(store.config.count == 1 && disk.config.count == 1 && disk.writes == 1);
    monitor::Config corrupt = disk.config;
    corrupt.version = 99;
    assert(!monitor::valid_config(corrupt));
    corrupt = disk.config;
    corrupt.count = 11;
    assert(!monitor::valid_config(corrupt));
    std::puts(
        "PASS monitor core: 5/10 fixtures, dedup, periodic timing/Off/manual sharing, no catch-up, stale retention, bounded retry, atomic storage, limits, labels, activity");
}
