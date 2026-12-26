#include "platform/file_bytes.h"

#include <array>
#include <mutex>
#include <new>
#include <psp2/kernel/sysmem.h>

namespace fsw {
namespace {
constexpr size_t kOwnBlock = 256 * 1024;
struct Block { void* base = nullptr; SceUID id = -1; };
std::mutex mutex;
std::array<Block, 16> blocks;
}  // namespace

void* AllocateFileBlock(size_t bytes) {
    if (bytes >= kOwnBlock && bytes <= UINT32_MAX - 4095u) {
        std::lock_guard lock(mutex);
        for (auto& block : blocks) {
            if (block.base) continue;
            const SceUID id = sceKernelAllocMemBlock("FSW file", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (bytes + 4095u) & ~4095u, nullptr);
            if (id < 0) break;
            if (sceKernelGetMemBlockBase(id, &block.base) >= 0) {
                block.id = id;
                return block.base;
            }
            block.base = nullptr;
            sceKernelFreeMemBlock(id);
            break;
        }
    }
    return ::operator new(bytes);
}

void FreeFileBlock(void* p) noexcept {
    if (!p) return;
    {
        std::lock_guard lock(mutex);
        for (auto& block : blocks)
            if (block.base == p) {
                sceKernelFreeMemBlock(block.id);
                block = {};
                return;
            }
    }
    ::operator delete(p);
}

}  // namespace fsw
