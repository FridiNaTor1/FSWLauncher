#pragma once
// Asks for the cache line at `p` ahead of its use. The Vita's cores fetch nothing ahead on their own: a loop over
// scattered records waits about 270 ns for every line it has not asked for (notes/VITA.md, What the memory costs).
#include <cstddef>

namespace fsw {

inline void Prefetch(const void* p) {
#if defined(__GNUC__) || defined(__clang__)
    __builtin_prefetch(p);
#else
    (void)p;
#endif
}

// A whole record, or nothing for null
template <class T>
inline void PrefetchAll(const T* p) {
    for (size_t i = 0; p && i < sizeof(T); i += 32) Prefetch(reinterpret_cast<const char*>(p) + i);
}

}  // namespace fsw
