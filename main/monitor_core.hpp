#pragma once
#include "battery_types.hpp"
#include "battery_analytics.hpp"
#include "monitor_error.hpp"

// SDK-independent policy/store; the adapter serializes access with one mutex.
namespace monitor {
constexpr size_t kMaxBatteries = 10;
constexpr size_t kMaxJobs = 24;
constexpr uint64_t kFreshMs = 30000;
constexpr uint64_t kStaleMs = 60000;
// Saved capacities are 1..1000 Ah. Keep the error with the value as entries move.
constexpr double kUnavailableAh = 0;
struct Entry {
    battery::Address address;
    char advertised_name[40]{};
    char alias[49]{};
    char app_suffix[17]{};
};
struct Config {
    uint32_t version = 1;
    uint32_t count = 0;
    std::array<Entry, kMaxBatteries> entries{};
};
struct Cache {
    bool valid = false;
    redodo::Sample sample;
    uint64_t sampled_ms = 0;
    uint64_t attempted_ms = 0;
    char error[64]{};
};
struct BatteryRuntime {
    Cache cache;
    analytics::Battery analytics;
    double nominal_ah = 100;
};
enum class Kind { Scan, Register, Refresh };
enum class State { Empty, Queued, Running, Done, Error, Cancelled };
struct Job {
    uint32_t id = 0;
    Kind kind = Kind::Scan;
    State state = State::Empty;
    Entry entry;
    unsigned attempts = 0;
    uint64_t eligible_ms = 0;
    uint32_t duration_ms = 0;
    char error[64]{};
    char retry_error[64]{};
    bool scheduled = false;
};
using Save = bool (*)(const Config &, void *);
bool valid_label(const char *text, size_t capacity, bool empty = false);
bool valid_config(const Config &config);
bool parse_address(const char *text, int type, battery::Address &out);
void address_text(const battery::Address &address, char *out, size_t size);
void identity(const battery::Address &address, char *out, size_t size);
const char *activity(double current);
const char *state_name(State state);
const char *kind_name(Kind kind);

class Store {
  public:
    Config config;
    // Matches config.entries by index. Jobs keep the address and type across removals.
    std::array<BatteryRuntime, kMaxBatteries> runtime{};
    std::array<Job, kMaxJobs> jobs{};
    std::array<battery::Discovery, battery::kMaxDiscovered> discovered{};
    size_t discovered_count = 0;
    uint32_t scan_generation = 0;
    unsigned interval_minutes = 5;
    void initialize(const Config &value, Save save, void *context);
    Error scan(uint32_t &id);
    Error add(uint32_t scan_id, const Entry &entry, uint32_t &id);
    Error refresh(size_t index, uint64_t now, bool only_stale, uint32_t &id);
    Error rename(size_t index, const char *alias, const char *suffix);
    Error remove(size_t index);
    int find(const battery::Address &address) const;
    int find_id(const char *id) const;
    Job *next(uint64_t now);
    void defer(uint32_t id);
    void complete(uint32_t id, const battery::Result &result, uint64_t now);
    bool pending(const battery::Address &address) const;
    bool scan_pending() const;
    bool set_interval(unsigned minutes);
    void schedule(uint64_t now);
    void analytics_tick(uint64_t now);
    uint64_t analytics_gap_ms() const { return (interval_minutes ? freshness_ms() : kStaleMs) * 3 + 60000; }
    uint64_t next_check_ms(size_t index) const;
    uint64_t freshness_ms() const { return interval_minutes ? uint64_t(interval_minutes) * 60000 : kFreshMs; }
    uint64_t stale_ms() const { return interval_minutes ? freshness_ms() + 60000 : kStaleMs; }

  private:
    Save save_ = nullptr;
    void *context_ = nullptr;
    uint32_t sequence_ = 0;
    std::array<uint32_t, kMaxBatteries> periodic_jobs_{}; // IDs in the current batch, independent of shifts.
    Job *allocate(Kind kind);
};
} // namespace monitor
