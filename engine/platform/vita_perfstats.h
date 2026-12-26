#pragma once
// Counters for boot.log's perf2 line (real-console performance tests): per-thread CPU time, the main thread's
// wait on its render helpers and file reads. Vita only; every counter is a relaxed atomic add or a store at
// thread start, nothing changes the game's work.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cstdint>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

namespace fsw::vita::perf {
// Set once before workers start. Normal play only collects the
// coarse tick and presentation totals for the five-second line.
inline bool detailed = false;

struct ThreadSlot {
    std::atomic<int> id{0};  // SceUID, 0 until the thread registered
    const char* name = "";
    uint64_t lastRun = 0;    // runClocks (microseconds) at the previous perf2 line, main thread only
};
inline constexpr unsigned maxThreads = 10;
inline ThreadSlot threads[maxThreads];
inline std::atomic<unsigned> threadSlots{0};

// Called once by each of our long-lived threads (main / render lanes, audio device).
// A name already listed keeps its slot while that thread lives (a movie's own threads bind to lanes 1 and 2 too).
inline void registerThread(const char* name) {
    const unsigned used = std::min(threadSlots.load(std::memory_order_acquire), maxThreads);
    for (unsigned i = 0; i < used; ++i) {
        if (std::strcmp(threads[i].name, name) != 0) continue;
        SceKernelThreadInfo info{};
        info.size = sizeof info;
        const int id = threads[i].id.load(std::memory_order_acquire);
        if (id > 0 && sceKernelGetThreadInfo(id, &info) >= 0) return;
        threads[i].lastRun = 0;
        threads[i].id.store(sceKernelGetThreadId(), std::memory_order_release);
        return;
    }
    const unsigned slot = threadSlots.fetch_add(1, std::memory_order_relaxed);
    if (slot >= maxThreads) return;
    threads[slot].name = name;
    threads[slot].id.store(sceKernelGetThreadId(), std::memory_order_release);
}

inline std::atomic<uint64_t> helperWaitUs{0};          // main thread blocked in render::parallel's join
inline std::atomic<uint64_t> ioUs{0}, ioBytes{0}, ioCalls{0};  // sceIoRead / sceIoPread, all threads
}
