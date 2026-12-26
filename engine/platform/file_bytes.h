#pragma once
// A file's bytes in one piece. The Vita gives a large one a block of the system's memory: a level file needs up to 45 MB
// in a row, and after some missions the heap has that much free but not in one gap.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fsw {

#ifdef __vita__
void* AllocateFileBlock(size_t bytes);  // (throws std::bad_alloc like the heap)
void FreeFileBlock(void* p) noexcept;
template<class T> struct FileBlockAllocator {
    using value_type = T;
    FileBlockAllocator() = default;
    template<class U> FileBlockAllocator(const FileBlockAllocator<U>&) {}
    T* allocate(size_t n) { return static_cast<T*>(AllocateFileBlock(n * sizeof(T))); }
    void deallocate(T* p, size_t) noexcept { FreeFileBlock(p); }
    template<class U> bool operator==(const FileBlockAllocator<U>&) const { return true; }
};
using FileBytes = std::vector<uint8_t, FileBlockAllocator<uint8_t>>;
#else
using FileBytes = std::vector<uint8_t>;
#endif

}  // namespace fsw
