#include "monitor_core.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace monitor {
namespace {
bool active(const Job &job) {
    return job.state == State::Queued || job.state == State::Running;
}
void copy(char *out, size_t size, const char *value) {
    std::snprintf(out, size, "%s", value ? value : "");
}
bool address_valid(const battery::Address &value) {
    return value.type <= 1 &&
           std::any_of(value.bytes.begin(), value.bytes.end(), [](uint8_t x) { return x != 0; });
}
} // namespace
bool valid_label(const char *text, size_t capacity, bool empty) {
    if (!text || !std::memchr(text, 0, capacity) || (!empty && !*text))
        return false;
    // Validate UTF-8 as well as excluding control characters in persisted labels.
    const auto *p = reinterpret_cast<const unsigned char *>(text);
    while (*p) {
        uint32_t code = *p++;
        if (code < 0x80) {
            if (code < 32 || code == 127)
                return false;
            continue;
        }
        unsigned continuation;
        uint32_t minimum;
        if (code >= 0xc2 && code <= 0xdf) {
            continuation = 1;
            minimum = 0x80;
            code &= 31;
        } else if (code >= 0xe0 && code <= 0xef) {
            continuation = 2;
            minimum = 0x800;
            code &= 15;
        } else if (code >= 0xf0 && code <= 0xf4) {
            continuation = 3;
            minimum = 0x10000;
            code &= 7;
        } else
            return false;
        while (continuation--) {
            if ((*p & 0xc0) != 0x80)
                return false;
            code = (code << 6) | (*p++ & 63);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            return false;
    }
    return true;
}
bool valid_config(const Config &value) {
    if (value.version != 1 || value.count > kMaxBatteries)
        return false;
    for (size_t i = 0; i < value.count; ++i) {
        const auto &entry = value.entries[i];
        if (!address_valid(entry.address) || !valid_label(entry.alias, sizeof(entry.alias)) ||
            !valid_label(entry.app_suffix, sizeof(entry.app_suffix), true) ||
            !std::memchr(entry.advertised_name, 0, sizeof(entry.advertised_name)))
            return false;
        for (size_t j = 0; j < i; ++j)
            if (entry.address == value.entries[j].address)
                return false;
    }
    return true;
}
bool parse_address(const char *text, int type, battery::Address &out) {
    if (!text || std::strlen(text) != 17 || type < 0 || type > 1)
        return false;
    battery::Address parsed;
    parsed.type = type;
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < 6; ++i) {
        int high = hex(text[i * 3]), low = hex(text[i * 3 + 1]);
        if (high < 0 || low < 0 || (i < 5 && text[i * 3 + 2] != ':'))
            return false;
        parsed.bytes[i] = high * 16 + low;
    }
    if (!address_valid(parsed))
        return false;
    out = parsed;
    return true;
}
void address_text(const battery::Address &a, char *out, size_t size) {
    std::snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X", a.bytes[0], a.bytes[1], a.bytes[2], a.bytes[3],
                  a.bytes[4], a.bytes[5]);
}
void identity(const battery::Address &a, char *out, size_t size) {
    std::snprintf(out, size, "%02x%02x%02x%02x%02x%02x-%u", a.bytes[0], a.bytes[1], a.bytes[2], a.bytes[3],
                  a.bytes[4], a.bytes[5], a.type);
}
const char *activity(double current) {
    if (!std::isfinite(current))
        return "Unknown";
    return current > 0.05 ? "Charging" : current < -0.05 ? "Discharging" : "Idle";
}
const char *state_name(State state) {
    switch (state) {
        case State::Queued:
            return "queued";
        case State::Running:
            return "running";
        case State::Done:
            return "done";
        case State::Error:
            return "error";
        case State::Cancelled:
            return "cancelled";
        default:
            return "empty";
    }
}
const char *kind_name(Kind kind) {
    return kind == Kind::Scan ? "scan" : kind == Kind::Register ? "register" : "refresh";
}
void Store::initialize(const Config &value, Save save, void *context) {
    config = valid_config(value) ? value : Config{};
    cache = {};
    jobs = {};
    discovered_count = 0;
    scan_generation = 0;
    sequence_ = 0;
    analytics = {};
    nominal_ah.fill(100);
    interval_minutes = 5;
    periodic_jobs_ = {};
    save_ = save;
    context_ = context;
}
int Store::find(const battery::Address &address) const {
    for (size_t i = 0; i < config.count; ++i)
        if (config.entries[i].address == address)
            return i;
    return -1;
}
int Store::find_id(const char *id) const {
    for (size_t i = 0; i < config.count; ++i) {
        char candidate[18];
        identity(config.entries[i].address, candidate, sizeof(candidate));
        if (std::strcmp(candidate, id) == 0)
            return i;
    }
    return -1;
}
bool Store::pending(const battery::Address &address) const {
    for (const auto &job : jobs)
        if (active(job) && job.kind != Kind::Scan && job.entry.address == address)
            return true;
    return false;
}
bool Store::scan_pending() const {
    for (const auto &job : jobs)
        if (active(job) && job.kind == Kind::Scan)
            return true;
    return false;
}
Job *Store::allocate(Kind kind) {
    Job *slot = nullptr;
    for (auto &job : jobs)
        if (!active(job) && (!slot || job.id < slot->id))
            slot = &job;
    if (!slot)
        return nullptr;
    *slot = {};
    if (++sequence_ == 0)
        ++sequence_;
    slot->id = sequence_;
    slot->kind = kind;
    slot->state = State::Queued;
    return slot;
}
Error Store::scan(uint32_t &id) {
    for (const auto &job : jobs)
        if (active(job) && job.kind == Kind::Scan) {
            id = job.id;
            return Error::None;
        }
    auto *job = allocate(Kind::Scan);
    if (!job)
        return Error::QueueFull;
    id = job->id;
    return Error::None;
}
Error Store::add(uint32_t scan_id, const Entry &entry, uint32_t &id) {
    if (!valid_label(entry.alias, sizeof(entry.alias)) ||
        !valid_label(entry.app_suffix, sizeof(entry.app_suffix), true))
        return Error::InvalidName;
    if (find(entry.address) >= 0)
        return Error::AlreadyRegistered;
    for (const auto &job : jobs)
        if (active(job) && job.kind == Kind::Register && job.entry.address == entry.address) {
            id = job.id;
            return Error::None;
        }
    if (!scan_id || scan_id != scan_generation || scan_pending())
        return Error::ScanExpired;
    const battery::Discovery *device = nullptr;
    for (size_t i = 0; i < discovered_count; ++i)
        if (discovered[i].address == entry.address)
            device = &discovered[i];
    if (!device || !device->candidate || !device->connectable)
        return Error::NotDiscovered;
    unsigned reserved = config.count;
    for (const auto &job : jobs)
        if (active(job) && job.kind == Kind::Register)
            ++reserved;
    if (reserved >= kMaxBatteries)
        return Error::RegistryFull;
    auto *job = allocate(Kind::Register);
    if (!job)
        return Error::QueueFull;
    job->entry = entry;
    copy(job->entry.advertised_name, sizeof(job->entry.advertised_name), device->name);
    id = job->id;
    return Error::None;
}
Error Store::refresh(size_t index, uint64_t now, bool only_stale, uint32_t &id) {
    id = 0;
    if (index >= config.count)
        return Error::NotFound;
    const auto &entry = config.entries[index];
    for (auto &job : jobs)
        if (active(job) && job.kind != Kind::Scan && job.entry.address == entry.address) {
            if (!only_stale)
                job.scheduled = false; // A manual request keeps its shared job if monitoring is turned off.
            id = job.id;
            return Error::None;
        }
    const auto &sample = cache[index];
    if (only_stale &&
        (interval_minutes ? sample.attempted_ms && now - sample.attempted_ms < freshness_ms()
                          : sample.valid && !*sample.error && now - sample.sampled_ms < kFreshMs))
        return Error::None;
    auto *job = allocate(Kind::Refresh);
    if (!job)
        return Error::QueueFull;
    job->entry = entry;
    id = job->id;
    return Error::None;
}
bool Store::set_interval(unsigned minutes) {
    if (minutes > 60)
        return false;
    interval_minutes = minutes;
    if (!minutes)
        for (auto &job : jobs)
            if (job.scheduled && job.state == State::Queued)
                job.state = State::Cancelled;
    return true;
}
uint64_t Store::next_check_ms(size_t index) const {
    if (!interval_minutes || index >= config.count)
        return 0;
    return cache[index].attempted_ms ? cache[index].attempted_ms + freshness_ms() : 5000;
}
void Store::schedule(uint64_t now) {
    if (!interval_minutes)
        return;
    // Finish one due batch before starting another; no overlapping or catch-up cycles.
    for (uint32_t id : periodic_jobs_)
        if (id)
            for (const auto &job : jobs)
                if (job.id == id && active(job))
                    return;
    periodic_jobs_ = {};
    for (size_t i = 0; i < config.count; ++i) {
        if (pending(config.entries[i].address) || now < next_check_ms(i))
            continue;
        uint32_t id = 0;
        if (refresh(i, now, false, id) != Error::None)
            break; // Retry queue pressure on the next poll.
        periodic_jobs_[i] = id;
        for (auto &job : jobs)
            if (job.id == id)
                job.scheduled = true;
    }
}
void Store::analytics_tick(uint64_t now) {
    for (size_t i = 0; i < config.count; ++i)
        analytics[i].expire(now, analytics_gap_ms());
}
Error Store::rename(size_t index, const char *alias, const char *suffix) {
    if (index >= config.count)
        return Error::NotFound;
    if (!valid_label(alias, sizeof(Entry::alias)) || !valid_label(suffix, sizeof(Entry::app_suffix), true))
        return Error::InvalidName;
    Config next = config;
    copy(next.entries[index].alias, sizeof(next.entries[index].alias), alias);
    copy(next.entries[index].app_suffix, sizeof(next.entries[index].app_suffix), suffix);
    if (!save_ || !save_(next, context_))
        return Error::StorageFailed;
    config = next;
    return Error::None;
}
Error Store::remove(size_t index) {
    if (index >= config.count)
        return Error::NotFound;
    if (pending(config.entries[index].address))
        return Error::BatteryBusy;
    Config next = config;
    for (size_t i = index; i + 1 < next.count; ++i)
        next.entries[i] = next.entries[i + 1];
    next.entries[--next.count] = {};
    if (!save_ || !save_(next, context_))
        return Error::StorageFailed;
    for (size_t i = index; i + 1 < config.count; ++i) {
        cache[i] = cache[i + 1];
        analytics[i] = analytics[i + 1];
        nominal_ah[i] = nominal_ah[i + 1];
    }
    analytics[config.count - 1] = {};
    nominal_ah[config.count - 1] = 100;
    cache[config.count - 1] = {};
    config = next;
    return Error::None;
}
Job *Store::next(uint64_t now) {
    for (const auto &job : jobs)
        if (job.state == State::Running)
            return nullptr;
    Job *chosen = nullptr;
    for (auto &job : jobs)
        if (job.state == State::Queued && job.eligible_ms <= now && (!chosen || job.id < chosen->id))
            chosen = &job;
    if (chosen) {
        chosen->state = State::Running;
        ++chosen->attempts;
    }
    return chosen;
}
void Store::defer(uint32_t id) {
    for (auto &job : jobs)
        if (job.id == id && job.state == State::Running) {
            job.state = State::Queued;
            --job.attempts;
        }
}
void Store::complete(uint32_t id, const battery::Result &result, uint64_t now) {
    for (auto &job : jobs) {
        if (job.id != id || job.state != State::Running)
            continue;
        const char *error = result.error.text();
        job.duration_ms += result.duration_ms;
        // Only a completed check updates the battery's last result and schedule.
        if (result.error.code() == battery::Error::Code::ConnectFailed && job.attempts < 2) {
            copy(job.retry_error, sizeof(job.retry_error), error);
            job.state = State::Queued;
            job.eligible_ms = now + 1000;
            return;
        }
        int index = find(job.entry.address);
        if (!error && job.kind == Kind::Scan) {
            discovered_count = std::min(result.device_count, discovered.size());
            std::copy_n(result.devices.begin(), discovered_count, discovered.begin());
            scan_generation = job.id;
        } else if (!error && !result.has_sample)
            error = "no_valid_sample";
        else if (!error && job.kind == Kind::Register) {
            Config next = config;
            if (next.count >= kMaxBatteries)
                error = error_name(Error::RegistryFull);
            else {
                next.entries[next.count++] = job.entry;
                if (!save_ || !save_(next, context_))
                    error = error_name(Error::StorageFailed);
                else {
                    config = next;
                    index = config.count - 1;
                }
            }
        }
        if (!error && job.kind != Kind::Scan && index >= 0) {
            auto &sample = cache[index];
            sample.valid = true;
            sample.sample = result.sample;
            sample.sampled_ms = sample.attempted_ms = now;
            *sample.error = 0;
            analytics[index].record(result.sample, now, analytics_gap_ms());
        } else if (error && index >= 0 && job.kind != Kind::Scan) {
            cache[index].attempted_ms = now;
            copy(cache[index].error, sizeof(cache[index].error), error);
            analytics[index].failed();
        }
        copy(job.error, sizeof(job.error), error);
        job.state = error ? State::Error : State::Done;
        return;
    }
}
} // namespace monitor
