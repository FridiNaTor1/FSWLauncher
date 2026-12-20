#pragma once
// VIF1 as the game's mesh packets drive it: the data path from a MMI::MESH packet (MESH+0x18, built by
// XBVertexBuffer::XBVertexBuffer 0x402318 from a "PDMA" record of the level .pak) into VU1 data memory, and the
// microprogram starts (MSCAL / MSCNT) the packet requests.
//
// The original sends the packet by DMA (FUN_004e0ea8, called from MMI::MESH::Draw 0x4e12a0): a CALL into the packet,
// whose first qword is its own DMA tag (RET, qwc) with two VIF codes, then VIF codes and data. The port reads the
// same bytes: the VIF commands are executed on a VU1 data-memory model (1024 qwords) and every MSCAL / MSCNT hands the
// memory to the caller (the microprogram port, engine/mmi/vu1mesh.h), as VU1 would run it.
//
// Commands (VIF User's Manual): NOP, STCYCL, OFFSET, BASE, ITOP, STMOD, MSKPATH3, MARK, FLUSHE / FLUSH / FLUSHA,
// MSCAL / MSCALF / MSCNT, STMASK, STROW, STCOL, MPG (skipped: the programs are fixed), DIRECT / DIRECTHL (skipped),
// UNPACK (all formats; USN, FLG = + TOPS, mask with STMASK / STROW / STCOL, STMOD offset / difference modes,
// CL / WL skipping and filling writes). Double buffering: BASE / OFFSET give TOPS, swapped on every MSCAL / MSCNT.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace MMI {

struct VuQword {
    uint32_t w[4];
    float f(int i) const;
};

class Vif1 {
public:
    static constexpr int kMemQwords = 1024;  // VU1 data memory: 16 KiB

    VuQword mem[kMemQwords]{};
    // registers
    uint32_t cl = 1, wl = 1, mode = 0, mask = 0, row[4]{}, col[4]{};
    uint32_t base = 0, offset = 0, tops = 0, top = 0, itop = 0, itops = 0;
    bool dbf = false;

    // Called on MSCAL / MSCALF (start at `addr`, a byte address in micro memory) and MSCNT (addr = -1: continue at
    // the program's own next address). The memory then holds the batch at `top` (XTOP) as VU1 sees it.
    std::function<void(Vif1& vif, int addr)> onStart;

    // Runs `qwords` qwords of VIF data (codes + payload) starting at `data` (the packet without its DMA tag qword,
    // or a whole stream). The first two words of a DMA tag qword are skipped when `withTag` (the tag's own VIF
    // codes, words 2 and 3, are run). Returns false on a malformed packet (Error()).
    bool Run(const uint8_t* data, size_t qwords, bool withTag);
    const std::string& Error() const { return m_error; }

    // UNPACK element size helpers (exposed for tests)
    static int UnpackBits(int vn, int vl);  // bits per vector in the stream

private:
    bool Unpack(uint32_t code, const uint32_t* words, size_t avail, size_t* used);
    void Start(int addr);
    std::string m_error;
};

}  // namespace MMI
