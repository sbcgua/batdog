#pragma once
#include "redodo_protocol.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace analytics {
constexpr uint64_t kSlotMs = 10 * 60 * 1000;
constexpr size_t kSlots = 144;
constexpr uint8_t kMissing = 255;

// Fixed RAM budget; no sample history, counters or timestamps are persisted.
class Battery {
  public:
    uint8_t minimum = kMissing;
    uint64_t minimum_ms = 0;
    uint64_t last_good_ms = 0;
    bool session = false;
    bool interrupted = false;
    unsigned failures = 0;

    void expire(uint64_t now, uint64_t limit) {
        if (seen_ && now - last_good_ms > limit)
            pause();
    }
    void failed() {
        failures = std::min(failures + 1, 3U);
        if (failures == 3)
            pause();
    }
    void record(const redodo::Sample &sample, uint64_t now, uint64_t gap_limit) {
        expire(now, gap_limit);
        const uint64_t bucket = now / kSlotMs;
        if (!seen_ || bucket - last_bucket_ >= kSlots)
            history_.fill(kMissing);
        else
            for (uint64_t b = last_bucket_ + 1; b <= bucket; ++b)
                history_[b % kSlots] = kMissing;
        history_[bucket % kSlots] = uint8_t(sample.soc_pct);
        last_bucket_ = bucket;
        if (sample.soc_pct < minimum) {
            minimum = uint8_t(sample.soc_pct);
            minimum_ms = now;
        }

        if (session && !paused_)
            elapsed_ms_ += now - last_good_ms;
        const int direction = sample.current_a > 0.05 ? 1 : sample.current_a < -0.05 ? -1 : 0;
        if (direction > 0) {
            session = false;
            elapsed_ms_ = 0;
            interrupted = false;
        } else if (direction < 0 && !session) {
            session = true;
            elapsed_ms_ = 0;
            interrupted = false;
        }
        if (direction != direction_ || !direction)
            clear_average();
        direction_ = direction;
        if (direction) {
            currents_[next_current_] = std::abs(sample.current_a);
            next_current_ = (next_current_ + 1) % currents_.size();
            count_ = std::min(count_ + 1, unsigned(currents_.size()));
        }
        last_good_ms = now;
        seen_ = true;
        paused_ = false;
        failures = 0;
    }
    // Oldest-to-newest slots, anchored to boot time; no cached values fill gaps.
    uint8_t history(uint64_t now, size_t index) const {
        const uint64_t end = now / kSlotMs, back = kSlots - 1 - index;
        if (!seen_ || index >= kSlots || end < back)
            return kMissing;
        const uint64_t bucket = end - back;
        if (bucket > last_bucket_ || last_bucket_ - bucket >= kSlots)
            return kMissing;
        return history_[bucket % kSlots];
    }
    uint64_t duration_ms(uint64_t now) const {
        return session ? elapsed_ms_ + (!paused_ ? now - last_good_ms : 0) : 0;
    }
    bool paused() const { return session && paused_; }
    unsigned observations() const { return count_; }
    int direction() const { return direction_; }
    double average_a() const {
        double total = 0;
        for (unsigned i = 0; i < count_; ++i)
            total += currents_[i];
        return count_ ? total / count_ : 0;
    }
    double estimate_hours(const redodo::Sample &sample, double nominal_ah) const {
        const double current = average_a();
        if (!direction_ || !count_ || current <= 0.05 || !std::isfinite(sample.remaining_ah) ||
            sample.remaining_ah < 0)
            return -1;
        // Only time to full depends on the saved nominal capacity.
        if (direction_ > 0 && (!std::isfinite(nominal_ah) || nominal_ah <= 0))
            return -1;
        if ((direction_ < 0 && sample.soc_pct == 0) || (direction_ > 0 && sample.soc_pct == 100))
            return 0;
        // An unverified BMS reading above nominal capacity cannot yield a useful charge estimate.
        if (direction_ > 0 && sample.remaining_ah > nominal_ah)
            return -1;
        return (direction_ < 0 ? sample.remaining_ah : nominal_ah - sample.remaining_ah) / current;
    }

  private:
    std::array<uint8_t, kSlots> history_{};
    std::array<double, 3> currents_{};
    uint64_t last_bucket_ = 0, elapsed_ms_ = 0;
    unsigned count_ = 0, next_current_ = 0;
    int direction_ = 0;
    bool seen_ = false, paused_ = false;
    void clear_average() {
        currents_ = {};
        count_ = next_current_ = 0;
    }
    void pause() {
        if (session)
            interrupted = true;
        paused_ = true;
        clear_average();
        direction_ = 0;
    }
};
static_assert(sizeof(Battery) <= 240, "Analytics RAM budget must remain bounded");
} // namespace analytics
