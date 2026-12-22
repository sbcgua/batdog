#pragma once
#include <cstdint>

namespace monitor {
// Synchronous operation results. Completed jobs keep their own diagnostic text.
enum class Error : uint8_t {
    None,
    InvalidInterval,
    InvalidRegistration,
    InvalidName,
    InvalidCapacity,
    NotFound,
    QueueFull,
    RegistryFull,
    AlreadyRegistered,
    ScanExpired,
    NotDiscovered,
    BatteryBusy,
    RegistryUnavailable,
    StorageFailed,
    SettingsStorageFailed,
    CapacityStorageFailed,
    OutOfMemory,
};

constexpr const char *error_name(Error error) {
    switch (error) {
        case Error::None:
            return "";
        case Error::InvalidInterval:
            return "invalid_interval";
        case Error::InvalidRegistration:
            return "invalid_registration";
        case Error::InvalidName:
            return "invalid_name";
        case Error::InvalidCapacity:
            return "invalid_capacity";
        case Error::NotFound:
            return "not_found";
        case Error::QueueFull:
            return "queue_full";
        case Error::RegistryFull:
            return "registry_full";
        case Error::AlreadyRegistered:
            return "already_registered";
        case Error::ScanExpired:
            return "scan_expired_scan_again";
        case Error::NotDiscovered:
            return "not_a_discovered_battery";
        case Error::BatteryBusy:
            return "battery_busy";
        case Error::RegistryUnavailable:
            return "registry_unavailable";
        case Error::StorageFailed:
            return "storage_failed";
        case Error::SettingsStorageFailed:
            return "settings_storage_failed";
        case Error::CapacityStorageFailed:
            return "capacity_storage_failed";
        case Error::OutOfMemory:
            return "out_of_memory";
    }
    return "unknown";
}
} // namespace monitor
