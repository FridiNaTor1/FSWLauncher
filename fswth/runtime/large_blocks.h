#pragma once
// Large pieces of memory for a level. The PS Vita's heap is one block of a fixed size, and what lies in it can't be moved: what
// outlives a level is strewn over it, and after some missions a part of the next one, up to 16 MB in one piece, found no gap
// that was long enough with two thirds of the heap free. So a large piece is a block of its own from the system there, as
// malloc makes one elsewhere by itself. new and delete are in small_blocks.cpp.
#include <cstddef>
#include <cstdint>

namespace fswth::large_blocks {

constexpr size_t PAGE = 4096, LEAST = 256 * 1024;  // bytes

// The system takes its time over a block, so it is asked for one, and gets it back, only between these two, the first time from
// the program's start on. In play the heap has to do, and what goes then waits for the next level.
void BeginLevel();
void EndLevel();
struct Level {
    Level() { BeginLevel(); }
    ~Level() { EndLevel(); }
    Level(const Level &) = delete;
};

// Null: it is the heap's turn. bAnyway: that one has nothing left
void *New(size_t nBytes, bool bAnyway = false);
bool DeletePage(void *p);
// False: it is of the heap
inline bool Delete(void *p) {
    return p && reinterpret_cast<uintptr_t>(p) % PAGE == 0 && DeletePage(p);
}

struct Use {
    size_t now = 0, most = 0;  // bytes; the most since BeginLevel
    size_t left = 0;  // of the system's memory, when it was least since then; 0: not known
    uint32_t blocks = 0;
};
Use GetUse();

}  // namespace fswth::large_blocks
