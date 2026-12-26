#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <thread>
#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#include "platform/vita_perfstats.h"
#else
#include "platform/stand_still.h"
#endif
#if defined(__linux__) && !defined(__ANDROID__)
#include <sched.h>
#endif

namespace fsw::render {
inline constexpr unsigned maxThreads = 8;
enum class WorkerRole { Helper, Commands, Poses };

inline unsigned threadLimit(std::string_view value, unsigned available, unsigned limit = maxThreads) {
    limit = std::clamp(limit, 1u, maxThreads);
    unsigned n = 0;
    if (!value.empty()) {
        auto r = std::from_chars(value.data(), value.data() + value.size(), n);
        if (r.ec == std::errc{} && r.ptr == value.data() + value.size() && n) return std::min(n, limit);
    }
    return std::clamp(available, 1u, std::min(4u, limit));
}

#ifdef __vita__
// Set once at boot before creating any helpers. Newlib does not report
// the number of application cores through hardware_concurrency().
inline constexpr unsigned vitaCores = 3;
inline unsigned vitaThreads = vitaCores;
inline unsigned threadCount() { return vitaThreads; }

inline thread_local bool recordingCommands;
inline void bindLane(unsigned lane, WorkerRole role = WorkerRole::Helper) {
    constexpr int masks[vitaCores] = {SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1, SCE_KERNEL_CPU_MASK_USER_2};
    if (lane >= vitaCores) return;
    recordingCommands = role == WorkerRole::Commands;
    const auto id = sceKernelGetThreadId();
    const int result = sceKernelChangeThreadCpuAffinityMask(id, masks[lane]);
    static constexpr const char* names[vitaCores] = {"main", "lane1", "lane2"};
    if (lane == 2 && !recordingCommands) {
        // The SDK starts both workers at 191. The kernel rejects 192,
        // so raise the short jobs one step instead. The simulation and
        // world builder can both be waiting for them on the other cores.
        const int priority = sceKernelGetThreadCurrentPriority();
        const int rc = priority < 0 ? priority : sceKernelChangeThreadPriority(id, priority - 1);
        if (rc < 0) std::fprintf(stderr, "render helper priority refused (0x%08x)\n", unsigned(rc));
    }
    fsw::vita::perf::registerThread(recordingCommands ? "gxm" : role == WorkerRole::Poses ? "poses" : names[lane]);
    std::fprintf(stderr, "render lane %u thread %x affinity %x priority %d%s\n", lane, unsigned(id),
                 unsigned(result < 0 ? result : sceKernelGetThreadCpuAffinityMask(id)),
                 sceKernelGetThreadCurrentPriority(), recordingCommands ? " (GXM)" : "");
}
#else
inline unsigned threadCount() {
    static const unsigned n = [] {
        const char* value = std::getenv("FSW_THREADS");
        unsigned available = std::thread::hardware_concurrency();
#if defined(__linux__) && !defined(__ANDROID__)
        cpu_set_t mask;
        if (sched_getaffinity(0, sizeof mask, &mask) == 0) available = unsigned(CPU_COUNT(&mask));
#endif
        return threadLimit(value ? value : "", available);
    }();
    return n;
}
#endif

// One producer, one outstanding job per helper. The producer owns the
// payload until wait() returns. Nothing on the hot path allocates.
class Worker {
#ifdef __vita__
    // A posted job and its acknowledgement must survive a context
    // switch before the other thread enters the kernel wait.
    SceUID posted = -1, completed = -1;

    void closeSignals() {
        if (posted >= 0) sceKernelDeleteSema(posted);
        if (completed >= 0) sceKernelDeleteSema(completed);
        posted = completed = -1;
    }
#else
    std::mutex mutex;
    std::condition_variable changed;
#endif
    void (*job)(void*) = nullptr;
    void* data = nullptr;
    bool pending = false;  // producer only, until the completion is consumed
    bool stop = false;
    std::thread thread;

    void loop() {
#ifdef __vita__
        for (;;) {
            sceKernelWaitSema(posted, 1, nullptr);
            if (stop) return;
            job(data);
            sceKernelSignalSema(completed, 1);
        }
#else
        std::unique_lock lock(mutex);
        for (;;) {
            changed.wait(lock, [this] { return job || stop; });
            if (stop) return;
            lock.unlock();
            job(data);
            lock.lock();
            job = nullptr;
            changed.notify_one();
        }
#endif
    }

public:
    ~Worker() {
        if (!thread.joinable()) return;
        wait();
#ifdef __vita__
        stop = true;
        sceKernelSignalSema(posted, 1);
        thread.join();
        closeSignals();
#else
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        changed.notify_one();
        thread.join();
#endif
    }
    bool outstanding() const { return pending; }
    bool poll() {
        if (!pending) return true;
#ifdef __vita__
        if (sceKernelPollSema(completed, 1) < 0) return false;
#else
        std::lock_guard lock(mutex);
        if (job) return false;
#endif
        pending = false;
        return true;
    }
    void wait() {
#ifdef __vita__
        if (pending) {
            sceKernelWaitSema(completed, 1, nullptr);
            pending = false;
        }
#else
        const standstill::Place place("a helper thread's job");
        std::unique_lock lock(mutex);
        changed.wait(lock, [this] { return !job; });
        pending = false;
#endif
    }
    void start(void (*fn)(void*), void* input, unsigned lane = 1, WorkerRole role = WorkerRole::Helper) {
        if (!thread.joinable()) {
#ifdef __vita__
            posted = sceKernelCreateSema("render job", 0, 0, 1, nullptr);
            completed = sceKernelCreateSema("render done", 0, 0, 1, nullptr);
            if (posted < 0 || completed < 0) {
                closeSignals();
                fn(input);
                return;
            }
#endif
            try {
                thread = std::thread([this, lane, role] {
#ifdef __vita__
                    bindLane(lane, role);
#else
                    char name[16];
                    std::snprintf(name, sizeof name, "helper %u", lane);
                    standstill::name(name);
                    (void)role;
#endif
                    loop();
                });
            } catch (const std::system_error&) {
#ifdef __vita__
                closeSignals();
#endif
                fn(input);
                return;
            }
        }
#ifdef __vita__
        job = fn;
        data = input;
        pending = true;
        sceKernelSignalSema(posted, 1);
#else
        {
            std::lock_guard lock(mutex);
            job = fn;
            data = input;
            pending = true;
        }
        changed.notify_one();
#endif
    }
};

inline auto& helpers() {
    static std::array<Worker, maxThreads - 1> workers;
    return workers;
}

// Long asynchronous jobs pinned to the render cores own them until their workers join.
// Dispatching a short synchronous task to the same core can stall a whole simulation tick.
class ReserveHelpers {
    static inline std::atomic<unsigned> users{};
public:
    ReserveHelpers() { users.fetch_add(1, std::memory_order_relaxed); }
    ~ReserveHelpers() { users.fetch_sub(1, std::memory_order_relaxed); }
    ReserveHelpers(const ReserveHelpers&) = delete;
    ReserveHelpers& operator=(const ReserveHelpers&) = delete;
    static bool active() { return users.load(std::memory_order_relaxed) != 0; }
};

// CPU 0 owns the main dispatch and CPU 1 can be recording a frozen
// view. Both can borrow CPU 2 for short jobs. Never wait to acquire it:
// the simulation can be joining the recorder, or vice versa. Hold the
// claim until the producer has consumed the completion signal.
inline std::atomic_flag secondHelper = ATOMIC_FLAG_INIT;

template<class F>
void parallel(unsigned count, F fn, bool recorder = false) {
#ifdef __vita__
    // A dedicated command recorder already runs on CPU 2. Scheduling
    // another partition there only competes with itself and the mixer.
    if (recorder && recordingCommands) {
        for (unsigned i = 0; i < count; ++i) fn(i);
        return;
    }
#endif
    const bool borrow = recorder ? count == 2 : count >= 3;
    if (ReserveHelpers::active() || (recorder && !borrow) ||
        (borrow && secondHelper.test_and_set(std::memory_order_acquire))) {
        for (unsigned i = 0; i < count; ++i) fn(i);
        return;
    }
    struct Task { F* fn; unsigned index; };
    Task tasks[maxThreads];
    // A previous frame can still own the first helper. Do its partition
    // inline while the other helpers run. Never consume its completion.
    const unsigned first = !recorder && count > 1 && helpers()[0].outstanding() ? 2 : 1;
    const unsigned offset = recorder ? 1 : 0;
    for (unsigned i = first; i < count; ++i) {
        tasks[i] = {&fn, i};
        helpers()[i + offset - 1].start([](void* p) {
            auto& task = *static_cast<Task*>(p);
            (*task.fn)(task.index);
        }, &tasks[i], i + offset);
    }
    fn(0);
    if (first == 2) fn(1);
#ifdef __vita__
    const bool measureWait = !recorder && fsw::vita::perf::detailed;
    const uint64_t waitStart = measureWait ? sceKernelGetProcessTimeWide() : 0;
#endif
    for (unsigned i = first; i < count; ++i) helpers()[i + offset - 1].wait();
    if (borrow) secondHelper.clear(std::memory_order_release);
#ifdef __vita__
    if (measureWait) fsw::vita::perf::helperWaitUs.fetch_add(sceKernelGetProcessTimeWide() - waitStart, std::memory_order_relaxed);
#endif
}
}  // namespace fsw::render
