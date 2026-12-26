#pragma once
#include "platform/frame_profile.h"
#if defined(__linux__) && !defined(__ANDROID__)
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#include <cstdint>
#include <cstring>

namespace fsw::profile {
// The instructions a thread has executed outside the kernel, in millions (frame_profile.h: counter). False where the
// system does not let a program count its own.
inline bool countInstructions() {
#if defined(__linux__) && !defined(__ANDROID__)
    static const auto open = [] {
        perf_event_attr event{};
        event.type = PERF_TYPE_HARDWARE;
        event.size = sizeof event;
        event.config = PERF_COUNT_HW_INSTRUCTIONS;
        event.exclude_kernel = event.exclude_hv = 1;
        return int(syscall(SYS_perf_event_open, &event, 0, -1, -1, 0ul));
    };
    if (const int test = open(); test < 0) return false;
    else close(test);
    counter = [] {
        thread_local const int file = open();
        uint64_t count = 0;
        return file >= 0 && read(file, &count, sizeof count) == sizeof count ? double(count) * 1e-6 : 0.;
    };
    return true;
#else
    return false;
#endif
}
}  // namespace fsw::profile
