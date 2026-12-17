#pragma once

#ifdef __vita__
#include "platform/vita_perfstats.h"
#include <cstdio>

namespace fsw::vita::perf {
// The builder may already be in the next frame at the window boundary.
// Publish a completed span and its count together, without joining it.
struct Span {
    std::atomic<uint64_t> samples{};

    struct Timer {
        Span& span;
        uint64_t start;
        explicit Timer(Span& s) : span(s), start(detailed ? sceKernelGetProcessTimeWide() : 0) {}
        ~Timer() {
            if (start) {
                const auto us = sceKernelGetProcessTimeWide() - start;
                span.samples.fetch_add((us << 32) | 1, std::memory_order_relaxed);
            }
        }
    };
    void report(const char* name) {
        const auto sum = samples.exchange(0, std::memory_order_relaxed);
        std::fprintf(stderr, " %s %u/%.2f", name, unsigned(sum), double(sum >> 32) / 1000.);
    }
};
inline Span liveJoin, liveStore, builderStore, uniformCopy;
}
#endif
