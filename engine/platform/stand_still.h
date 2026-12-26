#pragma once
// Development, FSW_DEV_STANDSTILL=MS: what does the thread that makes the pictures stand still for? It says where it is (at);
// a thread of its own looks every other millisecond, and what takes MS or longer at one place gets a line in the log: the
// place, whether the thread runs, could run or sleeps, its core, the system call it sleeps in, and which of the program's
// other threads are busy meanwhile. (stand_still.cpp)
#include <atomic>
#include <chrono>
#include <cstdint>
#ifdef __linux__  // (Android too)
#include <sys/prctl.h>
#endif

namespace fsw::standstill {
inline thread_local bool watched = false;
struct Mark {
    std::atomic<const char*> place{nullptr}, around{nullptr};  // `around`: where that place was gone to from
    std::atomic<int64_t> since{0};                             // steady clock, nanoseconds
};
inline Mark mark;

inline int64_t now() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// The text has to stay. Null: a wait that is meant.
inline void at(const char* place, const char* around = nullptr) {
    if (!watched) return;
    mark.since.store(0, std::memory_order_relaxed);
    mark.place.store(place, std::memory_order_release);
    mark.around.store(around, std::memory_order_release);
    mark.since.store(now(), std::memory_order_release);
}
// At another place until the end of the scope
class Place {
    const char *place, *around;

public:
    explicit Place(const char* p)
        : place(mark.place.load(std::memory_order_relaxed)), around(mark.around.load(std::memory_order_relaxed)) {
        at(p, place);
    }
    ~Place() { at(place, around); }
    Place(const Place&) = delete;
    Place& operator=(const Place&) = delete;
};
// The calling thread is looked after, when the variable is set
void start();
// What the calling thread is called there and by a profiler, 15 characters
inline void name([[maybe_unused]] const char* what) {
#ifdef __linux__
    prctl(PR_SET_NAME, what);
#endif
}
}  // namespace fsw::standstill
