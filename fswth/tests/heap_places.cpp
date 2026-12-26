#include "fswth/tests/heap_places.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include <malloc.h>
#include <sys/mman.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <new>

namespace heap_places {

constexpr size_t kLargest = 0x10000, kRoom = size_t{1} << 42, kPart = 0x40000;

struct Free {
    Free *next;
};

static std::atomic<Places> g_Places = ANY;
static std::atomic<size_t> g_nRefused = 0;
static std::mutex g_Lock;
static Free *g_Free[kLargest / 16 + 2];  // by the size that malloc really gave
static uintptr_t g_First, g_Next;
static uint32_t g_nUsed[kRoom / kPart];  // blocks in each part of the room: an empty one goes back to the system, its addresses don't

bool Set(Places places) {
    if (places == NEVER && !g_First) {
        void *const room = mmap(nullptr, kRoom, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (room == MAP_FAILED)
            return false;
        g_First = (reinterpret_cast<uintptr_t>(room) + kPart - 1) & ~(kPart - 1);
        g_Next = g_First + kRoom - kPart;
    }
    g_Places = places;
    return true;
}

bool Refuse(size_t least) {
    g_nRefused = least;
    return true;
}

bool HasRefused() {
    return !g_nRefused;
}

static void *New(size_t size) {
    if (size_t least = g_nRefused.load(std::memory_order_relaxed); least && size >= least && g_nRefused.compare_exchange_strong(least, 0))
        throw std::bad_alloc();
    const Places places = g_Places.load(std::memory_order_relaxed);
    if (places == NEVER && size <= kLargest) {
        const size_t room = (size + 31) & ~size_t{15};
        const std::lock_guard lock(g_Lock);
        if (g_Next % kPart < room)
            g_Next -= g_Next % kPart;  // a block lies in one part
        if (g_Next < g_First + room)
            std::abort();
        g_Next -= room;
        g_nUsed[(g_Next - g_First) / kPart]++;
        return reinterpret_cast<void *>(g_Next);
    }
    if (places == LAST && size <= kLargest) {
        const size_t slot = size <= 24 ? 1 : (size + 7) / 16;
        const std::lock_guard lock(g_Lock);
        if (Free *const place = g_Free[slot]) {
            g_Free[slot] = place->next;
            return place;
        }
    }
    void *const memory = std::malloc(size ? size : 1);
    if (!memory)
        throw std::bad_alloc();
    return memory;
}

static void Delete(void *memory) {
    if (!memory)
        return;
    if (const uintptr_t at = reinterpret_cast<uintptr_t>(memory) - g_First; g_First && at < kRoom - kPart) {
        const std::lock_guard lock(g_Lock);
        if (!--g_nUsed[at / kPart] && at / kPart != (g_Next - g_First) / kPart)
            madvise(reinterpret_cast<void *>(g_First + at / kPart * kPart), kPart, MADV_DONTNEED);
        return;
    }
    if (g_Places.load(std::memory_order_relaxed) == LAST) {
        const size_t slot = (malloc_usable_size(memory) - 8) / 16;
        if (slot && slot <= kLargest / 16) {
            const std::lock_guard lock(g_Lock);
            g_Free[slot] = new (memory) Free{g_Free[slot]};
            return;
        }
    }
    std::free(memory);
}

}  // namespace heap_places

void *operator new(size_t size) { return heap_places::New(size); }
void *operator new[](size_t size) { return heap_places::New(size); }
void operator delete(void *memory) noexcept { heap_places::Delete(memory); }
void operator delete[](void *memory) noexcept { heap_places::Delete(memory); }
void operator delete(void *memory, size_t) noexcept { heap_places::Delete(memory); }
void operator delete[](void *memory, size_t) noexcept { heap_places::Delete(memory); }
#else
bool heap_places::Set(Places places) {
    return places == ANY;
}
bool heap_places::Refuse(size_t) {
    return false;
}
bool heap_places::HasRefused() {
    return false;
}
#endif
