#pragma once
// Which thread is this? Asked so often that a thread_local would be too much on the PS Vita, where each look at one is a call
#include <cstdint>

namespace fsw {

// Never 0; no other thread that lives has the same number
inline uintptr_t ThisThread() {
#ifdef __vita__
    uintptr_t id;
    __asm__("mrc p15, 0, %0, c13, c0, 3" : "=r"(id));  // where the system keeps the thread's own words
    return id;
#else
    static thread_local char mark;
    return reinterpret_cast<uintptr_t>(&mark);
#endif
}

}  // namespace fsw
