#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

namespace resource_metrics {
// Same reset label as the boot banner.
const char *reset_name();

// One writer per counter. Status can read these from the other server or USB.
struct Metric {
    std::atomic<int> value{-1};
    void minimum(int sample) {
        const int previous = value.load();
        if (previous < 0 || sample < previous)
            value = sample;
    }
    const char *format(char (&text)[12]) const {
        const int current = value.load();
        if (current < 0)
            return "null";
        std::snprintf(text, sizeof(text), "%d", current);
        return text;
    }
};

// Each task samples its own lifetime low-water mark, in ESP-IDF bytes.
// Never inspect another task via a handle that could have gone stale.
struct Stack : Metric {
    void sample() {
#ifdef ESP_PLATFORM
        minimum(int(uxTaskGetStackHighWaterMark(nullptr)));
#endif
    }
};
inline Stack main_task, http, https, ble;
inline Metric state_heap, state_block, state_build_us;
inline std::atomic<unsigned> state_failures{0};

// Called only by HTTP after releasing the monitor lock, before the first send.
inline void state_built(bool complete, int64_t elapsed_us) {
    if (!complete) {
        ++state_failures;
        return;
    }
    if (elapsed_us > state_build_us.value.load())
        state_build_us.value = elapsed_us > INT32_MAX ? INT32_MAX : int(elapsed_us);
#ifdef ESP_PLATFORM
    multi_heap_info_t info{};
    heap_caps_get_info(&info, MALLOC_CAP_8BIT);
    state_heap.minimum(int(info.total_free_bytes));
    state_block.minimum(int(info.largest_free_block));
#endif
}
} // namespace resource_metrics
