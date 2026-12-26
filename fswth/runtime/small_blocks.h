#pragma once
// Small pieces of memory from lists of the calling thread. A malloc and the free after it take 1.5 microseconds on the PS Vita at
// 333 MHz, most of it for the lock of each, and a step with its picture asks some 500 times, mostly for a short list that is gone
// before the next one. There new and delete go this way (small_blocks.cpp); elsewhere malloc does the same by itself.
#include <cstddef>
#include <cstdint>

namespace fswth::small_blocks {

constexpr size_t STEP = 16, MOST = 512;  // bytes

// From here on the calling thread has lists of its own, for good. Any other one goes to malloc as before
void Open();
// What lies in all the lists goes back to malloc, between two levels: strewn over the heap it would split what the old one leaves
// free. The other threads that have lists must have nothing to do
void GiveBack();
void *New(size_t nBytes);  // null: there is no more memory
void Delete(void *p);  // of New, by whichever thread
void Delete(void *p, size_t nBytes);

struct Count {
    uint32_t taken = 0, asked = 0;  // from a list, from malloc
};
Count GetCount();  // the calling thread's

}  // namespace fswth::small_blocks
