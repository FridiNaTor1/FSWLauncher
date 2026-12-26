#pragma once
// The C library's heap in use, in bytes; 0 where the library cannot say. For the log line between two levels: what a
// level leaves behind shows there, on any platform.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#if defined(__vita__) || defined(__GLIBC__)
#include <malloc.h>
#endif
#if defined(__vita__)
extern unsigned int _newlib_heap_size_user __attribute__((weak));  // the program says how much it wants
#endif

namespace fsw {

inline size_t HeapInUse() {
#if defined(__vita__)
    return size_t(mallinfo().uordblks);
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
    const auto heap = mallinfo2();
    return heap.uordblks + heap.hblkhd;
#else
    return 0;
#endif
}

// How much more there can be; where the heap has no end of its own, any amount
inline size_t HeapLeft() {
#if defined(__vita__)
    if (&_newlib_heap_size_user) return _newlib_heap_size_user - std::min(size_t(_newlib_heap_size_user), HeapInUse());
#endif
    return SIZE_MAX;
}

}  // namespace fsw
