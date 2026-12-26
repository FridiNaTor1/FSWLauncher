#include "fswth/runtime/large_blocks.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <new>
#include <utility>

#if defined(__vita__)
#include <malloc.h>
#include <psp2/kernel/sysmem.h>

#include <cstdio>
#endif

namespace fswth::large_blocks {

namespace {

struct Block {
    void *p = nullptr;
    size_t nBytes = 0;
    int nId = 0;
    bool bGone = false;  // in play
};

std::mutex g_Lock;
std::array<Block, 256> g_Blocks;
size_t g_nBlocks = 0;
bool g_bLevel = false;
size_t g_nNow = 0, g_nMost = 0, g_nLeft = 0;

#if defined(__vita__)
size_t GetLeft() {
    SceKernelFreeMemorySizeInfo free{};
    free.size = sizeof free;
    return sceKernelGetFreeMemorySize(&free) >= 0 ? static_cast<size_t>(free.size_user) : 0;
}
#endif

bool Ask(Block &block) {
#if defined(__vita__)
    block.nId = sceKernelAllocMemBlock("Ten Hammers", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, block.nBytes, nullptr);
    if (block.nId < 0)
        return false;
    if (sceKernelGetMemBlockBase(block.nId, &block.p) < 0) {
        sceKernelFreeMemBlock(block.nId);
        return false;
    }
    g_nLeft = std::min(g_nLeft, GetLeft());
    return true;
#else
    block.p = ::operator new(block.nBytes, std::align_val_t{PAGE}, std::nothrow);
    return block.p;
#endif
}

void GiveBack(size_t i) {
    const Block block = std::exchange(g_Blocks[i], g_Blocks[g_nBlocks - 1]);
    g_Blocks[--g_nBlocks] = {};
    g_nNow -= block.nBytes;
#if defined(__vita__)
    sceKernelFreeMemBlock(block.nId);
#else
    ::operator delete(block.p, std::align_val_t{PAGE});
#endif
}

}  // namespace

void BeginLevel() {
    const std::lock_guard held(g_Lock);
    g_bLevel = true;
    for (size_t i = g_nBlocks; i--;)
        if (g_Blocks[i].bGone)
            GiveBack(i);
    g_nMost = g_nNow;
#if defined(__vita__)
    g_nLeft = GetLeft();
#endif
}

void EndLevel() {
    Use use;
    {
        const std::lock_guard held(g_Lock);
        g_bLevel = false;
        use = {g_nNow, g_nMost, g_nLeft, static_cast<uint32_t>(g_nBlocks)};
    }
#if defined(__vita__)
    const struct mallinfo heap = mallinfo();
    const auto KiB = [](size_t nBytes) { return static_cast<unsigned>(nBytes / 1024); };
    std::fprintf(stderr, "memory: heap %u KiB in use, %u taken; %u KiB in %u blocks of their own, %u at most; the system had %u left then, now %u\n",
            KiB(heap.uordblks), KiB(heap.arena), KiB(use.now), static_cast<unsigned>(use.blocks), KiB(use.most), KiB(use.left), KiB(GetLeft()));
#endif
}

void *New(size_t nBytes, bool bAnyway) {
    if (!bAnyway && nBytes < LEAST)
        return nullptr;
    const std::lock_guard held(g_Lock);
    if ((!bAnyway && !g_bLevel) || g_nBlocks == g_Blocks.size() || nBytes > SIZE_MAX / 2)
        return nullptr;
    Block block;
    block.nBytes = (std::max<size_t>(nBytes, 1) + PAGE - 1) / PAGE * PAGE;
    if (!Ask(block))
        return nullptr;
    g_Blocks[g_nBlocks++] = block;
    g_nNow += block.nBytes;
    g_nMost = std::max(g_nMost, g_nNow);
    return block.p;
}

bool DeletePage(void *p) {
    const std::lock_guard held(g_Lock);
    for (size_t i = 0; i < g_nBlocks; i++) {
        if (g_Blocks[i].p != p)
            continue;
        if (g_bLevel)
            GiveBack(i);
        else
            g_Blocks[i].bGone = true;
        return true;
    }
    return false;
}

Use GetUse() {
    const std::lock_guard held(g_Lock);
    return {g_nNow, g_nMost, g_nLeft, static_cast<uint32_t>(g_nBlocks)};
}

}  // namespace fswth::large_blocks
