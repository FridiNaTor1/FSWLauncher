#pragma once
// The PS2 Graphics Synthesizer's register formats, as the original's renderer (Bolt3d `MMI::`) packs them into its
// GIF packets: TEX0, TEX1, CLAMP, ALPHA, TEST, FBA, PRIM, SCISSOR, XYOFFSET, FRAME, ZBUF, TEXA, FOGCOL, DIMX, ...
// Field layouts are the GS's (Sony's GS User's Manual); the values come from the game. Decoders only: the native
// renderer (engine/render) translates them into Vulkan state.
#include <cstdint>

namespace fsw::gs {

// GS register addresses (A+D), as used in the original's packets.
enum Reg : uint8_t {
    PRIM = 0x00, RGBAQ = 0x01, ST = 0x02, UV = 0x03, XYZF2 = 0x04, XYZ2 = 0x05, TEX0_1 = 0x06, TEX0_2 = 0x07,
    CLAMP_1 = 0x08, CLAMP_2 = 0x09, FOG = 0x0a, XYZF3 = 0x0c, XYZ3 = 0x0d, TEX1_1 = 0x14, TEX1_2 = 0x15,
    TEX2_1 = 0x16, TEX2_2 = 0x17, XYOFFSET_1 = 0x18, XYOFFSET_2 = 0x19, PRMODECONT = 0x1a, PRMODE = 0x1b,
    TEXCLUT = 0x1c, SCANMSK = 0x22, MIPTBP1_1 = 0x34, MIPTBP1_2 = 0x35, MIPTBP2_1 = 0x36, MIPTBP2_2 = 0x37,
    TEXA = 0x3b, FOGCOL = 0x3d, TEXFLUSH = 0x3f, SCISSOR_1 = 0x40, SCISSOR_2 = 0x41, ALPHA_1 = 0x42, ALPHA_2 = 0x43,
    DIMX = 0x44, DTHE = 0x45, COLCLAMP = 0x46, TEST_1 = 0x47, TEST_2 = 0x48, PABE = 0x49, FBA_1 = 0x4a, FBA_2 = 0x4b,
    FRAME_1 = 0x4c, FRAME_2 = 0x4d, ZBUF_1 = 0x4e, ZBUF_2 = 0x4f, BITBLTBUF = 0x50, TRXPOS = 0x51, TRXREG = 0x52,
    TRXDIR = 0x53,
};

// Pixel storage modes (TEX0.PSM, FRAME.PSM, BITBLTBUF.SPSM/DPSM).
enum Psm : uint8_t {
    PSMCT32 = 0x00, PSMCT24 = 0x01, PSMCT16 = 0x02, PSMCT16S = 0x0a, PSMT8 = 0x13, PSMT4 = 0x14, PSMT8H = 0x1b,
    PSMT4HL = 0x24, PSMT4HH = 0x2c, PSMZ32 = 0x30, PSMZ24 = 0x31, PSMZ16 = 0x32, PSMZ16S = 0x3a,
};

inline uint64_t bits(uint64_t v, int lo, int n) { return (v >> lo) & ((n >= 64) ? ~0ull : ((1ull << n) - 1)); }

struct Tex0 {
    uint32_t tbp0 = 0;   // texture base, in 64-word (256-byte) blocks
    uint32_t tbw = 1;    // buffer width in 64 pixels
    uint32_t psm = 0;
    uint32_t tw = 0, th = 0;  // log2 size
    bool tcc = false;    // RGBA (texture alpha used) vs RGB
    uint32_t tfx = 0;    // 0 modulate, 1 decal, 2 highlight, 3 highlight2
    uint32_t cbp = 0, cpsm = 0, csm = 0, csa = 0, cld = 0;
    static Tex0 decode(uint64_t v) {
        Tex0 t;
        t.tbp0 = uint32_t(bits(v, 0, 14));
        t.tbw = uint32_t(bits(v, 14, 6));
        t.psm = uint32_t(bits(v, 20, 6));
        t.tw = uint32_t(bits(v, 26, 4));
        t.th = uint32_t(bits(v, 30, 4));
        t.tcc = bits(v, 34, 1) != 0;
        t.tfx = uint32_t(bits(v, 35, 2));
        t.cbp = uint32_t(bits(v, 37, 14));
        t.cpsm = uint32_t(bits(v, 51, 4));
        t.csm = uint32_t(bits(v, 55, 1));
        t.csa = uint32_t(bits(v, 56, 5));
        t.cld = uint32_t(bits(v, 61, 3));
        return t;
    }
    uint64_t encode() const {
        return uint64_t(tbp0) | uint64_t(tbw) << 14 | uint64_t(psm) << 20 | uint64_t(tw) << 26 | uint64_t(th) << 30 |
               uint64_t(tcc) << 34 | uint64_t(tfx) << 35 | uint64_t(cbp) << 37 | uint64_t(cpsm) << 51 |
               uint64_t(csm) << 55 | uint64_t(csa) << 56 | uint64_t(cld) << 61;
    }
};

struct Tex1 {
    uint32_t lcm = 0, mxl = 0, mmag = 0, mmin = 0, mtba = 0, l = 0;
    int32_t k = 0;  // signed 7.4 fixed point
    static Tex1 decode(uint64_t v) {
        Tex1 t;
        t.lcm = uint32_t(bits(v, 0, 1));
        t.mxl = uint32_t(bits(v, 2, 3));
        t.mmag = uint32_t(bits(v, 5, 1));
        t.mmin = uint32_t(bits(v, 6, 3));
        t.mtba = uint32_t(bits(v, 9, 1));
        t.l = uint32_t(bits(v, 19, 2));
        t.k = int32_t(bits(v, 32, 12) << 20) >> 20;
        return t;
    }
};

// Wrap modes: 0 REPEAT, 1 CLAMP, 2 REGION_CLAMP, 3 REGION_REPEAT.
struct Clamp {
    uint32_t wms = 0, wmt = 0, minu = 0, maxu = 0, minv = 0, maxv = 0;
    static Clamp decode(uint64_t v) {
        Clamp c;
        c.wms = uint32_t(bits(v, 0, 2));
        c.wmt = uint32_t(bits(v, 2, 2));
        c.minu = uint32_t(bits(v, 4, 10));
        c.maxu = uint32_t(bits(v, 14, 10));
        c.minv = uint32_t(bits(v, 24, 10));
        c.maxv = uint32_t(bits(v, 34, 10));
        return c;
    }
};

// Blend: Cv = (A - B) * C >> 7 + D. A, B, D: 0 Cs, 1 Cd, 2 zero; C: 0 As, 1 Ad, 2 FIX.
struct Alpha {
    uint32_t a = 0, b = 1, c = 0, d = 1, fix = 0x80;
    static Alpha decode(uint64_t v) {
        Alpha r;
        r.a = uint32_t(bits(v, 0, 2));
        r.b = uint32_t(bits(v, 2, 2));
        r.c = uint32_t(bits(v, 4, 2));
        r.d = uint32_t(bits(v, 6, 2));
        r.fix = uint32_t(bits(v, 32, 8));
        return r;
    }
    uint64_t encode() const { return a | b << 2 | c << 4 | d << 6 | uint64_t(fix) << 32; }
};

// Alpha test (ATST 0 NEVER 1 ALWAYS 2 LESS 3 LEQUAL 4 EQUAL 5 GEQUAL 6 GREATER 7 NOTEQUAL; AFAIL 0 KEEP 1 FB_ONLY
// 2 ZB_ONLY 3 RGB_ONLY), destination alpha test, depth test (ZTST 0 NEVER 1 ALWAYS 2 GEQUAL 3 GREATER).
struct Test {
    bool ate = false;
    uint32_t atst = 1, aref = 0, afail = 0;
    bool date = false;
    uint32_t datm = 0;
    bool zte = true;
    uint32_t ztst = 1;
    static Test decode(uint64_t v) {
        Test t;
        t.ate = bits(v, 0, 1) != 0;
        t.atst = uint32_t(bits(v, 1, 3));
        t.aref = uint32_t(bits(v, 4, 8));
        t.afail = uint32_t(bits(v, 12, 2));
        t.date = bits(v, 14, 1) != 0;
        t.datm = uint32_t(bits(v, 15, 1));
        t.zte = bits(v, 16, 1) != 0;
        t.ztst = uint32_t(bits(v, 17, 2));
        return t;
    }
};

// PRIM: 0 point, 1 line, 2 line strip, 3 triangle, 4 strip, 5 fan, 6 sprite.
struct Prim {
    uint32_t prim = 0;
    bool iip = false, tme = false, fge = false, abe = false, aa1 = false, fst = false, ctxt = false, fix = false;
    static Prim decode(uint64_t v) {
        Prim p;
        p.prim = uint32_t(bits(v, 0, 3));
        p.iip = bits(v, 3, 1) != 0;
        p.tme = bits(v, 4, 1) != 0;
        p.fge = bits(v, 5, 1) != 0;
        p.abe = bits(v, 6, 1) != 0;
        p.aa1 = bits(v, 7, 1) != 0;
        p.fst = bits(v, 8, 1) != 0;
        p.ctxt = bits(v, 9, 1) != 0;
        p.fix = bits(v, 10, 1) != 0;
        return p;
    }
};

struct Scissor {
    uint32_t x0 = 0, x1 = 0, y0 = 0, y1 = 0;  // inclusive, frame pixels
    static Scissor decode(uint64_t v) {
        return {uint32_t(bits(v, 0, 11)), uint32_t(bits(v, 16, 11)), uint32_t(bits(v, 32, 11)), uint32_t(bits(v, 48, 11))};
    }
};

struct XyOffset {
    uint32_t ofx = 0, ofy = 0;  // 12.4 fixed point
    static XyOffset decode(uint64_t v) { return {uint32_t(bits(v, 0, 16)), uint32_t(bits(v, 32, 16))}; }
};

struct Frame {
    uint32_t fbp = 0, fbw = 0, psm = 0, fbmsk = 0;  // fbp in 2048-word units, fbw in 64 pixels
    static Frame decode(uint64_t v) {
        return {uint32_t(bits(v, 0, 9)), uint32_t(bits(v, 16, 6)), uint32_t(bits(v, 24, 6)), uint32_t(bits(v, 32, 32))};
    }
};

struct Zbuf {
    uint32_t zbp = 0, psm = 0;
    bool zmsk = false;
    static Zbuf decode(uint64_t v) { return {uint32_t(bits(v, 0, 9)), uint32_t(bits(v, 24, 4)), bits(v, 32, 1) != 0}; }
};

// TEXA: alpha of PSMCT24 / PSMCT16 texels (TA0 when the 16-bit A bit is 0 or always for 24-bit, TA1 when it is 1;
// AEM: black (RGB 0) is transparent, alpha 0).
struct Texa {
    uint32_t ta0 = 0, ta1 = 0x80;
    bool aem = false;
    static Texa decode(uint64_t v) { return {uint32_t(bits(v, 0, 8)), uint32_t(bits(v, 32, 8)), bits(v, 15, 1) != 0}; }
    uint64_t encode() const { return uint64_t(ta0) | uint64_t(aem) << 15 | uint64_t(ta1) << 32; }
};

// DIMX: 4x4 dither offsets, 3-bit signed each (-4..3), row-major.
struct Dimx {
    int8_t m[4][4]{};
    static Dimx decode(uint64_t v) {
        Dimx d;
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) d.m[y][x] = int8_t(int(bits(v, y * 16 + x * 4, 3) << 29) >> 29);
        return d;
    }
};

}  // namespace fsw::gs
