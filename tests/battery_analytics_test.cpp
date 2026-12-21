#include "battery_analytics.hpp"
#include <cassert>
#include <cstdio>

int main() {
    constexpr uint64_t minute = 60000, hour = 60 * minute, gap = 16 * minute;
    analytics::Battery stats;
    redodo::Sample sample;
    sample.soc_pct = 80;
    sample.remaining_ah = 80;
    sample.current_a = -10;
    stats.record(sample, minute, gap);
    assert(stats.minimum == 80 && stats.minimum_ms == minute && stats.observations() == 1);
    assert(stats.estimate_hours(sample, 100) == 8 && stats.history(minute, 143) == 80);
    assert(stats.history(minute, 142) == analytics::kMissing);
    sample.current_a = -12;
    sample.soc_pct = 79;
    stats.record(sample, 6 * minute, gap);
    assert(stats.observations() == 2 && stats.average_a() == 11 && stats.minimum == 79);
    assert(stats.history(6 * minute, 143) == 79); // Last real sample wins within a slot.
    sample.current_a = -8;
    stats.record(sample, 11 * minute, gap);
    assert(stats.average_a() == 10 && stats.observations() == 3 && stats.minimum_ms == 6 * minute);
    sample.current_a = -4;
    stats.record(sample, 16 * minute, gap);
    assert(stats.average_a() == 8 && stats.observations() == 3); // Sliding window, not whole-session average.
    sample.current_a = 0;
    stats.record(sample, 21 * minute, gap);
    assert(stats.observations() == 0 && stats.estimate_hours(sample, 100) < 0 && stats.session);
    stats.record(sample, 26 * minute, gap);
    assert(stats.duration_ms(31 * minute) == 30 * minute); // Idle belongs to the discharge session.
    sample.current_a = -5;
    stats.record(sample, 31 * minute, gap);
    assert(stats.observations() == 1 && stats.average_a() == 5);
    stats.failed();
    stats.failed();
    assert(!stats.paused());
    stats.failed();
    assert(stats.paused() && stats.interrupted && stats.duration_ms(40 * minute) == 30 * minute);
    assert(stats.observations() == 0);
    stats.record(sample, 41 * minute, gap);
    assert(stats.duration_ms(46 * minute) == 35 * minute && stats.interrupted);
    stats.expire(60 * minute, gap);
    assert(stats.paused() &&
           stats.duration_ms(60 * minute) == 30 * minute); // No readings/Off/OTA also stop unknown time.
    sample.current_a = 10;
    sample.remaining_ah = 40;
    sample.soc_pct = 40;
    stats.record(sample, 61 * minute, gap);
    assert(!stats.session && !stats.interrupted && stats.duration_ms(62 * minute) == 0);
    assert(stats.direction() == 1 && stats.observations() == 1 && stats.estimate_hours(sample, 100) == 6);
    assert(stats.estimate_hours(sample, 50) == 1); // Per-battery nominal fallback handles 50 Ah packs.
    sample.current_a = 20;
    stats.record(sample, 66 * minute, gap);
    assert(stats.average_a() == 15);
    sample.current_a = -10;
    stats.record(sample, 71 * minute, gap);
    assert(stats.direction() == -1 && stats.average_a() == 10 && stats.observations() == 1);
    sample.current_a = 10;
    sample.remaining_ah = 105;
    sample.soc_pct = 99;
    stats.record(sample, 76 * minute, gap);
    assert(stats.estimate_hours(sample, 100) <
           0); // Do not clamp inconsistent capacity into a false zero-hour estimate.
    sample.soc_pct = 100;
    stats.record(sample, 81 * minute, gap);
    assert(stats.estimate_hours(sample, 100) == 0);
    sample.current_a = -5;
    sample.soc_pct = 0;
    sample.remaining_ah = 1;
    stats.record(sample, 86 * minute, gap);
    assert(stats.estimate_hours(sample, 100) == 0);
    assert(stats.minimum == 0 && stats.minimum_ms == 86 * minute);
    stats.record(sample, 30 * hour, gap);
    assert(stats.minimum_ms == 86 * minute); // Lifetime minimum survives history rollover and ties.
    assert(stats.history(30 * hour, 0) == analytics::kMissing && stats.history(30 * hour, 143) == 0);
    assert(stats.history(55 * hour, 143) == analytics::kMissing);
    stats = analytics::Battery{};
    assert(stats.minimum == analytics::kMissing && !stats.session &&
           stats.history(0, 143) == analytics::kMissing);
    for (uint64_t t = 0; t <= 6 * hour; t += 5 * minute) {
        sample.current_a = t < 2 * hour || t >= 5 * hour ? -5 : 0;
        stats.record(sample, t, gap);
    }
    assert(stats.duration_ms(6 * hour) == 6 * hour); // Two discharge hours + three idle + one discharge.
    std::printf(
        "PASS analytics: history rollover/gaps, lifetime minimum, idle sessions, missed checks, smoothing, both estimates; %zu bytes/battery\n",
        sizeof(stats));
}
