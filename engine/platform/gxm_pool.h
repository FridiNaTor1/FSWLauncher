#pragma once
// Memory of the graphics chip (PS Vita).
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include <cstdint>
#include <iterator>
#include <list>
#include <map>

namespace fsw::gxm {

// A block of main (or, Video, of its own) memory the graphics chip sees
struct Memory {
    SceUID id = -1;
    void* ptr = nullptr;
    enum Kind { Data, VertexCode, FragmentCode, Video } kind = Data;
    bool init(unsigned bytes, Kind k = Data, unsigned* offset = nullptr) {
        kind = k;
        const unsigned unit = k == Video ? 256 * 1024 : 4096;
        bytes = (bytes + unit - 1) & ~(unit - 1);
        id = sceKernelAllocMemBlock("FSW draw", k == Video ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW
                                                           : SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, bytes, nullptr);
        void* base = nullptr;
        if (id < 0 || sceKernelGetMemBlockBase(id, &base) < 0) return false;
        int rc = k == VertexCode ? sceGxmMapVertexUsseMemory(base, bytes, offset) :
                 k == FragmentCode ? sceGxmMapFragmentUsseMemory(base, bytes, offset) :
                 sceGxmMapMemory(base, bytes, SCE_GXM_MEMORY_ATTRIB_RW);
        if (rc < 0) return false;
        ptr = base;
        return true;
    }
    ~Memory() {
        if (ptr) {
            if (kind == VertexCode) sceGxmUnmapVertexUsseMemory(ptr);
            else if (kind == FragmentCode) sceGxmUnmapFragmentUsseMemory(ptr);
            else sceGxmUnmapMemory(ptr);
        }
        if (id >= 0) sceKernelFreeMemBlock(id);
    }
};

// CDRAM allocations are multiples of 256 KiB. Suballocate small surfaces,
// vertex streams and indices together, coalescing holes on store eviction.
struct Page {
    SceUID id = -1;
    uint8_t* base = nullptr;
    std::map<unsigned, unsigned> holes;
    unsigned live = 0;

    bool init(unsigned size) {
        size = (size + 0x3ffff) & ~0x3ffffu;
        id = sceKernelAllocMemBlock("FSW resources", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size, nullptr);
        if (id < 0) return false;
        void* ptr = nullptr;
        if (sceKernelGetMemBlockBase(id, &ptr) < 0 || sceGxmMapMemory(ptr, size, SCE_GXM_MEMORY_ATTRIB_READ) < 0)
            return false;
        base = static_cast<uint8_t*>(ptr);
        holes.emplace(0, size);
        return true;
    }

    ~Page() {
        if (base) sceGxmUnmapMemory(base);
        if (id >= 0) sceKernelFreeMemBlock(id);
    }
};

struct Range {
    Page* page = nullptr;
    unsigned start = 0, size = 0;
    uint8_t* data() const { return page->base + start; }
};

struct Pool {
    std::list<Page> pages;

    static bool take(Page& p, unsigned size, Range& out) {
        for (auto it = p.holes.begin(); it != p.holes.end(); ++it) {
            auto [start, available] = *it;
            if (available < size) continue;
            p.holes.erase(it);
            if (available > size) p.holes.emplace(start + size, available - size);
            ++p.live;
            out = {&p, start, size};
            return true;
        }
        return false;
    }

    bool allocate(unsigned bytes, Range& out) {
        const unsigned size = (bytes + 63) & ~63u;
        for (auto& page : pages) if (take(page, size, out)) return true;
        auto& page = pages.emplace_back();
        if (page.init(size)) return take(page, size, out);
        pages.pop_back();
        return false;
    }

    void release(Range& r) {
        auto* page = r.page;
        if (!page) return;
        if (--page->live == 0) {
            pages.remove_if([page](const Page& p) { return &p == page; });
        } else {
            auto& holes = page->holes;
            auto next = holes.lower_bound(r.start);
            if (next != holes.end() && next->first == r.start + r.size) {
                r.size += next->second;
                next = holes.erase(next);
            }
            if (next != holes.begin()) {
                auto prev = std::prev(next);
                if (prev->first + prev->second == r.start) {
                    r.start = prev->first;
                    r.size += prev->second;
                    holes.erase(prev);
                }
            }
            holes.emplace(r.start, r.size);
        }
        r = {};
    }
};

}  // namespace fsw::gxm
