#include "fswth/runtime/small_blocks.h"

#if defined(__APPLE__)
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iterator>
#include <new>
#include <utility>

#include "fswth/runtime/large_blocks.h"
#include "platform/this_thread.h"

namespace fswth::small_blocks {

namespace {

struct Free {
    Free *next;
};

struct Lists {
    Free *first[MOST / STEP] = {};
    uint8_t length[MOST / STEP] = {};
    Count count;
};

// The game's thread and the one that records the second half of a picture have some. Whose they are (0: nobody's yet) is asked at
// each piece
std::atomic<uintptr_t> g_Threads[4];
Lists g_Lists[std::size(g_Threads)];

Lists *Own() {
    const uintptr_t thread = fsw::ThisThread();
    for (size_t i = 0; i < std::size(g_Threads); i++)
        if (g_Threads[i].load(std::memory_order_relaxed) == thread)
            return &g_Lists[i];
    return nullptr;
}

size_t LengthOf(void *p) {
#if defined(__APPLE__)
    return malloc_size(p);
#elif defined(_WIN32)
    return _msize(p);
#else
    return malloc_usable_size(p);
#endif
}

// All blocks of a list are as long as its longest, whoever asked for them
constexpr size_t ListOf(size_t nBytes) {
    return nBytes ? (nBytes - 1) / STEP : 0;
}

// 4 KiB of each length, but no more than 64
constexpr size_t Longest(size_t nList) {
    return std::min<size_t>(4096 / ((nList + 1) * STEP), 64);
}

void Keep(Lists &lists, void *p, size_t nList) {
    if (lists.length[nList] >= Longest(nList)) {
        std::free(p);
        return;
    }
    lists.length[nList]++;
    lists.first[nList] = new (p) Free{lists.first[nList]};
}

}  // namespace

void Open() {
    if (Own())
        return;
    for (std::atomic<uintptr_t> &thread : g_Threads)
        if (uintptr_t nobody = 0; thread.compare_exchange_strong(nobody, fsw::ThisThread()))
            return;
}

void GiveBack() {
    for (Lists &lists : g_Lists)
        for (size_t nList = 0; nList < std::size(lists.first); nList++) {
            lists.length[nList] = 0;
            for (Free *p = std::exchange(lists.first[nList], nullptr); p;)
                std::free(std::exchange(p, p->next));
        }
}

void *New(size_t nBytes) {
    if (nBytes > MOST)
        return std::malloc(nBytes);
    const size_t nList = ListOf(nBytes);
    if (Lists *lists = Own()) {
        if (Free *p = lists->first[nList]) {
            lists->first[nList] = p->next;
            lists->length[nList]--;
            lists->count.taken++;
            return p;
        }
        lists->count.asked++;
    }
    return std::malloc((nList + 1) * STEP);
}

void Delete(void *p) {
    if (!p)
        return;
    Lists *lists = Own();
    const size_t nBytes = lists ? LengthOf(p) : 0;
    // One of malloc's own may be a little longer than it was asked for
    if (nBytes < STEP || nBytes >= MOST + STEP)
        std::free(p);
    else
        Keep(*lists, p, nBytes / STEP - 1);
}

void Delete(void *p, size_t nBytes) {
    if (!p)
        return;
    Lists *lists = nBytes > MOST ? nullptr : Own();
    if (lists)
        Keep(*lists, p, ListOf(nBytes));
    else
        std::free(p);
}

Count GetCount() {
    const Lists *lists = Own();
    return lists ? lists->count : Count{};
}

}  // namespace fswth::small_blocks

#if defined(__vita__)
using namespace fswth;

static void *Take(std::size_t nBytes) {
    if (void *p = large_blocks::New(nBytes))
        return p;
    if (void *p = small_blocks::New(nBytes))
        return p;
    return large_blocks::New(nBytes, true);
}

void *operator new(std::size_t nBytes) {
    for (;;) {
        if (void *p = Take(nBytes))
            return p;
        const std::new_handler handler = std::get_new_handler();
        if (!handler)
            throw std::bad_alloc();
        handler();
    }
}

void operator delete(void *p) noexcept {
    if (!large_blocks::Delete(p))
        small_blocks::Delete(p);
}

void operator delete(void *p, std::size_t nBytes) noexcept {
    if (!large_blocks::Delete(p))
        small_blocks::Delete(p, nBytes);
}
#endif
