#include "render/fs_effects.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "render/frame_layout.h"

namespace fsw::render {

const char* FsEffectName(FsEffect effect) {
    switch (effect) {
    case FsEffect::Bloom: return "FSBLOOM";
    case FsEffect::Blur: return "FSBLUR";
    case FsEffect::Fog: return "FSFOG";
    case FsEffect::FogOfWar: return "FSFOW";
    case FsEffect::Stencil: return "STENCIL";
    case FsEffect::RgbRemap: return "RGBREMAP";
    }
    return "?";
}

FxFrame FxFrameFor(const FrameLayout& l) {
    FxFrame f;
    if (l.scaleX <= 0.0f || l.outW <= 0) return f;
    const float left = (0.0f - l.centreX) / l.scaleX + kFrameWidth * 0.5f;
    const float right = (float(l.outW) - l.centreX) / l.scaleX + kFrameWidth * 0.5f;
    f.x0 = std::fmin(0.0f, std::floor(left));
    f.x1 = std::fmax(kFrameWidth, std::ceil(right));
    return f;
}

namespace {

constexpr int kW = 640, kH = 448, kW2 = kW / 2, kH2 = kH / 2;  // the draw target and the render textures

// GS ALPHA (A - B) * C >> 7 + D as a native blend. The effects use four: 0xa8 Cs * FIX, 0x68 Cs * FIX + Cd,
// 0x21 (Cd - Cs) * FIX + Cs, 0x11 (Cd - Cs) * Ad + Cs.
BlendDesc CsFix(uint8_t fix) {
    BlendDesc b;
    b.enable = true;
    b.src = BlendFactor::Constant, b.dst = BlendFactor::Zero;
    b.constant = float(fix) / 128.0f;
    return b;
}
BlendDesc CsFixPlusCd(uint8_t fix) {
    BlendDesc b = CsFix(fix);
    b.dst = BlendFactor::One;
    return b;
}
BlendDesc LerpFix(uint8_t fix) {  // Cs + (Cd - Cs) f = Cs (1 - f) + Cd f
    BlendDesc b;
    b.enable = true;
    b.src = BlendFactor::OneMinusConstant, b.dst = BlendFactor::Constant;
    b.constant = float(fix) / 128.0f;
    return b;
}
BlendDesc LerpDstAlpha() {
    BlendDesc b;
    b.enable = true;
    b.src = BlendFactor::OneMinusDstAlpha, b.dst = BlendFactor::DstAlpha;
    return b;
}

// How far the frame reaches past 0..640 on each side, in pixels of a buffer `w` pixels wide
struct Extra {
    float left = 0, right = 0;
};
Extra ExtraFor(const FxFrame& f, int w) {
    const float s = float(w) / float(kW);
    return {-f.x0 * s, (f.x1 - float(kW)) * s};
}

// A sprite with a linear mapping (1/16 units as in the packets) widened by `e` pixels on each side, the mapping kept
void Sprite(FxPass* p, int x0, int y0, int x1, int y1, int u0, int v0, int u1, int v1, const Extra& e) {
    const float du = float(u1 - u0) / float(x1 - x0);
    FxQuad q;
    q.x0 = float(x0) / 16.0f - e.left, q.x1 = float(x1) / 16.0f + e.right;
    q.y0 = float(y0) / 16.0f, q.y1 = float(y1) / 16.0f;
    q.u0 = (float(u0) - e.left * 16.0f * du) / 16.0f, q.u1 = (float(u1) + e.right * 16.0f * du) / 16.0f;
    q.v0 = float(v0) / 16.0f, q.v1 = float(v1) / 16.0f;
    p->quads.push_back(q);
}

// FSBLOOM::AddStripBlitChunk 0x3edd38: w >> 5 strips of 32 pixels, the texture coordinates advanced by
// (u1 - u0) / strips (integer division in 1/16 texels) per strip; continued past both edges for the wider frame
void Strips(FxPass* p, int x0, int y0, int w, int h, int u0, int v0, int u1, int v1, const Extra& e) {
    const int n = w >> 5;
    const int du = (u1 - u0) / n;
    const int kl = int(std::ceil(e.left / 32.0f)), kr = int(std::ceil(e.right / 32.0f));
    for (int k = -kl; k < n + kr; ++k) {
        FxQuad q;
        q.x0 = float(x0 + 0x200 * k) / 16.0f, q.x1 = float(x0 + 0x200 * (k + 1)) / 16.0f;
        q.y0 = float(y0) / 16.0f, q.y1 = float(y0 + h * 16) / 16.0f;
        q.u0 = float(u0 + du * k) / 16.0f, q.u1 = float(u0 + du * (k + 1)) / 16.0f;
        q.v0 = float(v0) / 16.0f, q.v1 = float(v1) / 16.0f;
        p->quads.push_back(q);
    }
}

FxPass TexturePass(int target, FxSource src, int srcTarget) {
    FxPass p;
    p.target = target;
    p.source = src;
    p.sourceTarget = srcTarget;
    p.mode = FxMode::Decal;
    p.texAlpha = true;
    p.linear = true;
    return p;
}

}  // namespace

FxTargetDesc FxTargetDesc::outputSize(int frameWidth, int frameHeight) const {
    if (width <= 0 || height <= 0) return {};
    return {int(std::ceil(float(frameWidth) / (kFrameWidth / float(width)))),
            int(std::ceil(float(frameHeight) / (kFrameHeight / float(height))))};
}

// CScreenBloom (0x101e2730) and CFogOfWar (0x101d4680) share D3D9_Ping and D3D9_Pong.
// Launcher.exe 0x401248 scales both axes by 0.33f. We deliberately keep full resolution.
// A single quad maps the view without the PAL strip insets. The filter offsets are in actual target texels.
static FxSetup PcFilter(FsEffect effect, const FxFrame& frame, int iterations, FxMode copy, FxMode blur, FxMode final) {
    FxSetup s;
    s.effect = effect;
    s.targets = {{kW, kH}, {kW, kH}};
    int src = 0, dst = 1;
    for (int i = 0; i <= iterations + 1; ++i) {
        const bool last = i == iterations + 1;
        FxPass p = TexturePass(last ? 0 : dst, src ? FxSource::Target : FxSource::Frame, src);
        p.mode = last ? final : i ? blur : copy;
        // Replace the mixing lost when skipping the PC downsample. Integer
        // diagonal taps alone never mix even and odd rows or columns.
        p.linear = i == 1;
        p.quads.push_back({frame.x0, 0, frame.x1, kH, frame.x0, 0, frame.x1, kH});
        if (last) {
            p.blend.enable = true;
            p.blend.src = BlendFactor::SrcAlpha;
            p.blend.dst = effect == FsEffect::Bloom ? BlendFactor::One : BlendFactor::OneMinusSrcAlpha;
            p.colourMask = 7;
        }
        s.passes.push_back(std::move(p));
        src = dst;
        dst = 3 - src;
    }
    return s;
}

FxSetup PcBloomPasses(const FxFrame& frame) {
    return PcFilter(FsEffect::Bloom, frame, 8, FxMode::BloomMask, FxMode::BloomBlur, FxMode::BloomFinal);
}

FxSetup PcFowPasses(const FxFrame& frame) {
    return PcFilter(FsEffect::FogOfWar, frame, 6, FxMode::FowTransfer, FxMode::FowBlur, FxMode::FowFinal);
}

void BloomFix(const BloomParams& p, uint8_t* firstCopy, uint8_t* finalAdd) {
    // Render_Xbox 0x1a83f0: iVar7 = (int)(g_Intensity * g_Brightness * 576.0), written over the final ALPHA_2's FIX;
    // (iVar7 - 0x30) * 3 + (int)(g_IntensityScale * 64.0) over the first strip chunk's FIX (32-bit stores into the
    // upper half of the register qwords: FIX is the low byte)
    const int i7 = int(p.intensity * p.brightness * 576.0f);
    *finalAdd = uint8_t(i7 & 0xff);
    *firstCopy = uint8_t(((i7 - 0x30) * 3 + int(p.intensityScale * 64.0f)) & 0xff);
}

FxSetup BloomPasses(const BloomParams& bp, const FxFrame& frame) {
    FxSetup s;
    s.effect = FsEffect::Bloom;
    if (!(bp.flags & 1)) return s;
    uint8_t fixCopy = 0, fixAdd = 0;
    BloomFix(bp, &fixCopy, &fixAdd);
    // FSBLOOM::Draw: AllocateRenderTexture(w / 2, h / 2) twice: A (this+0x30, FRAME_1 / TEX0_2), B (this+0x80,
    // FRAME_2 / TEX0_1)
    s.targets = {{kW2, kH2}, {kW2, kH2}};
    const int A = 1, B = 2;
    const Extra eh = ExtraFor(frame, kW2), ef = ExtraFor(frame, kW);
    const int w16 = kW2 * 16, h16 = kH2 * 16;

    // Setup packet 1 (this+0xc): context 1 on A, XYOFFSET / SCISSOR the half size, Z masked, TEST always.
    // PRIM 6 / RGBAQ 0: A cleared to black, alpha 0 (strips of 32 pixels)
    {
        FxPass p;
        p.target = A;
        p.mode = FxMode::Colour;
        p.colour[0] = p.colour[1] = p.colour[2] = p.colour[3] = 0;
        Strips(&p, 0, 0, kW2, kH2, 0, 0, 0, 0, eh);
        s.passes.push_back(p);
    }
    // TEX1 bilinear, TEST_1 0x30ff9 (alpha EQUAL 0xff, fail KEEP), TEX0_1 the draw target (DECAL, TCC):
    // AddBlitChunk UV (0.5, 0.5)..(w + 0.5, h + 0.5) onto A: the frame's pixels whose alpha is 0xff (the sky dome's)
    {
        FxPass p = TexturePass(A, FxSource::Frame, 0);
        p.alphaTest = CompareOp::Equal;
        p.alphaRef = 0xff;
        Sprite(&p, 0, 0, w16, h16, 8, 8, kW * 16 + 8, kH * 16 + 8, eh);
        s.passes.push_back(p);
    }
    // Setup packet 2 (this+0x14): context 1 draws into A from B (TEX0_1 = B in Draw), context 2 into B from A.
    // First: B = A x FIX (the patched first copy)
    {
        FxPass p = TexturePass(B, FxSource::Target, A);
        p.blend = CsFix(fixCopy);
        Strips(&p, 0, 0, kW2, kH2, 8, 8, w16 + 8, h16 + 8, eh);
        s.passes.push_back(p);
    }
    // then twenty offset copies, Cs x 13 / 128 + Cd, as listed in Setup (context, XYZ offset, UV start, UV end)
    struct Tap {
        int ctx, dx, dy, u0, v0, u1, v1;
    };
    const int U8 = w16 + 8, V8 = h16 + 8, U12 = w16 + 12, U4 = w16 + 4, V4 = h16 + 4, V12 = h16 + 12;
    const Tap taps[20] = {
        {0, -0x40, 0, 4, 8, U12, V8},    {0, 0x40, 0, 0xc, 8, U4, V8},    {0, 0, 0x40, 8, 0xc, U8, V4},
        {0, 0, -0x40, 8, 4, U8, V12},    {0, -0x40, -0x40, 4, 8, U12, V8}, {0, 0x40, -0x40, 0xc, 8, U4, V8},
        {0, -0x40, 0x40, 8, 0xc, U8, V4}, {0, 0x40, 0x40, 8, 4, U8, V12},  {1, -0x30, 0, 4, 8, U12, V8},
        {1, 0x30, 0, 0xc, 8, U4, V8},    {1, 0, 0x30, 8, 0xc, U8, V4},    {1, 0, -0x30, 8, 4, U8, V12},
        {0, -0x20, 0, 4, 8, U12, V8},    {0, 0x20, 0, 0xc, 8, U4, V8},    {0, 0, 0x20, 8, 0xc, U8, V4},
        {0, 0, -0x20, 8, 4, U8, V12},    {1, -0x10, 0, 4, 8, U12, V8},    {1, 0x10, 0, 0xc, 8, U4, V8},
        {1, 0, 0x10, 8, 0xc, U8, V4},    {1, 0, -0x10, 8, 4, U8, V12}};
    for (const Tap& t : taps) {
        FxPass p = t.ctx == 0 ? TexturePass(A, FxSource::Target, B) : TexturePass(B, FxSource::Target, A);
        p.blend = CsFixPlusCd(0x0d);
        Strips(&p, t.dx, t.dy, kW2, kH2, t.u0, t.v0, t.u1, t.v1, eh);
        s.passes.push_back(p);
    }
    // End of packet 2: FRAME_2 = the draw target, TEST_2 0x70000 (Z GREATER), SCISSOR_2 full, ALPHA_2 = Cs x FIX +
    // Cd (the patched final add). Packet 3 (this+0x1c): PRIM 0x356 (context 2, ABE), RGBAQ 0, TEX0_2 = B (DECAL, or
    // MODULATE with flags bit 1), Z 0xffffff; w / 32 strips of 32 pixels over the full height, UV per strip:
    // k = 0: (1.5, 1.5)..(16.5, h / 2 - 1.5), k > 0: (16 k + 0.75, 1.5)..(16 k + 15.75, h / 2 - 1.5)
    {
        FxPass p = TexturePass(0, FxSource::Target, B);
        p.mode = (bp.flags & 2) ? FxMode::Modulate : FxMode::Decal;
        p.colour[0] = p.colour[1] = p.colour[2] = p.colour[3] = 0;
        p.blend = CsFixPlusCd(fixAdd);
        p.depthTest = CompareOp::Greater;
        p.depthZ = 0xffffff;
        const int n = kW2 >> 4;
        const int kl = int(std::ceil(ef.left / 32.0f)), kr = int(std::ceil(ef.right / 32.0f));
        const int v0 = 0x18, v1 = (kH2 - 2) * 16 + 8;
        for (int k = -kl; k < n + kr; ++k) {
            const int u0 = k == 0 ? 0x18 : 0x100 * k + 12, u1 = k == 0 ? 0x108 : 0x100 * k + 0xfc;
            p.quads.push_back({float(32 * k), 0.0f, float(32 * (k + 1)), float(kH), u0 / 16.0f, v0 / 16.0f, u1 / 16.0f,
                               v1 / 16.0f});
        }
        s.passes.push_back(p);
    }
    return s;
}

FxSetup BlurPasses(const BlurParams& bp, const FxFrame& frame) {
    FxSetup s;
    s.effect = FsEffect::Blur;
    if (!(bp.flags & 1)) return s;
    const bool dof = (bp.flags & 2) != 0;
    const int sh = (bp.shift & 0xf) ? (bp.shift & 0xf) : 1;
    // FSBLUR::Draw: AllocateRenderTexture(w / 2, h / 2) (this+0x28) = C; the CLUT pass's output is D here (the
    // original rewrites C's alpha in place under FBMSK 0x00ffffff; its colour stays C's)
    s.targets = {{kW2, kH2}, {kW2, kH2}};
    const int C = 1, D = 2;
    const Extra eh = ExtraFor(frame, kW2), ef = ExtraFor(frame, kW);
    if (dof) {
        // packet this+0xc: FRAME_1 = the draw target as PSMCT16 (twice the rows, FBMSK 0x7fff), TEX0_1 = the Z buffer
        // as PSMZ16 (DECAL, TCC, TEXA.TA1 0x80), 40 strips copying source columns 16k..16k+7 onto 16k+8..16k+15: in
        // PSMCT32 / PSMZ24 terms every pixel's alpha bits 1..7 get its Z bits 9..15 (bit 0 kept)
        FxPass p;
        p.target = 0;
        p.mode = FxMode::DepthAlpha;
        p.colourMask = 0x8;
        p.quads.push_back({frame.x0, 0.0f, frame.x1, float(kH), frame.x0, 0.0f, frame.x1, float(kH)});
        s.passes.push_back(p);
    }
    // packet this+0x14: FRAME_1 = C, TEX0_1 = the draw target (DECAL, TCC), TEX1 bilinear, PRIM 0x156 (ABE): four
    // sprites onto C, weights 0x25 + 0x21 + 0x1b + 0x1f = 0x80, taps at (0, 0), (0, s), (s, 0), (s, s)
    {
        struct Tap {
            uint8_t fix;
            bool add;
            int u0, v0, u1, v1;
        };
        const Tap taps[4] = {
            {0x25, false, 8, 8, (kW - sh) * 16 + 8, (kH - sh) * 16 + 8},
            {0x21, true, 8, sh * 16 + 8, kW * 16 + 8, kH * 16 + 8},
            {0x1b, true, sh * 16 + 8, 8, kW * 16 + 8, kH * 16 + 8},
            {0x1f, true, sh * 16 + 8, sh * 16 + 8, kW * 16 + 8, kH * 16 + 8}};
        for (const Tap& t : taps) {
            FxPass p = TexturePass(C, FxSource::Frame, 0);
            p.blend = t.add ? CsFixPlusCd(t.fix) : CsFix(t.fix);
            Sprite(&p, 0, 0, kW2 * 16, kH2 * 16, t.u0, t.v0, t.u1, t.v1, eh);
            s.passes.push_back(p);
        }
    }
    int finalSource = C;
    if (dof) {
        // FOV CLUT (Setup: entry i = (i >> 1) << 24, entries 0 and 1 = 0x80 << 24; uploaded per Draw with BITBLT),
        // TEX0_1 = C as PSMT8H through it, FRAME_1 = C under FBMSK 0x00ffffff, PRIM 0x116, TEX1 still bilinear:
        // w / 64 strips UV (32 k + 0.5, 0.5)..(32 k + 32.5, h / 2 - 0.5)
        FxPass p = TexturePass(D, FxSource::Target, C);
        p.mode = FxMode::AlphaClut;
        const int n = kW >> 6;
        const int kl = int(std::ceil(eh.left / 32.0f)), kr = int(std::ceil(eh.right / 32.0f));
        for (int k = -kl; k < n + kr; ++k)
            p.quads.push_back({float(32 * k), 0.0f, float(32 * (k + 1)), float(kH2), (0x200 * k + 8) / 16.0f, 0.5f,
                               (0x200 * k + 0x208) / 16.0f, ((kH2 - 1) * 16 + 8) / 16.0f});
        s.passes.push_back(p);
        finalSource = D;
    }
    // packet this+0x1c / Draw's tail: FRAME_1 = the draw target, TEST_1 0x70000 (Z GREATER) or 0x70805 with the
    // depth of field (also alpha LESS 0x80), ALPHA_1 0x11 ((Cd - Cs) Ad + Cs) or 0x4000000021 ((Cd - Cs) 0x40 + Cs),
    // TEX0_1 = C (DECAL, TCC), TEX1 bilinear, PRIM 0x156, RGBAQ 0x80808080, Z = param 4; 20 strips of 32 pixels over
    // the full height, UV k = 0: (2.5, 1.5)..(14.5, h / 2 - 0.5), k > 0: (16 k + 0.75, 1.5)..(16 k + 16.25, ..)
    {
        FxPass p = TexturePass(0, FxSource::Target, finalSource);
        p.blend = dof ? LerpFix(0x40) : LerpDstAlpha();
        p.depthTest = CompareOp::Greater;
        p.depthZ = bp.z & 0xffffff;
        if (dof) {
            p.alphaTest = CompareOp::Less;
            p.alphaRef = 0x80;
        }
        const int n = 0x14;
        const int kl = int(std::ceil(ef.left / 32.0f)), kr = int(std::ceil(ef.right / 32.0f));
        const int v0 = 0x18, v1 = (kH2 - 1) * 16 + 8;
        for (int k = -kl; k < n + kr; ++k) {
            const int u0 = k == 0 ? 0x28 : 0x100 * k + 12, u1 = k == 0 ? 0xe8 : 0x100 * k + 0x104;
            p.quads.push_back({float(32 * k), 0.0f, float(32 * (k + 1)), float(kH), u0 / 16.0f, v0 / 16.0f, u1 / 16.0f,
                               v1 / 16.0f});
        }
        s.passes.push_back(p);
    }
    return s;
}

namespace {
// FSFOW::Draw's depth sprites: Z (DAT_004fe980) and alpha 0x80 - 16 i
constexpr uint32_t kFowZ[7] = {0xffffff, 0xfe0000, 0xfd0000, 0xfb0000, 0xf90000, 0xf60000, 0xf30000};
// RGBREMAP::MonochromeRegs 0x531f00: ALPHA 0xa8 / 0x68 / 0x68 with FIX 0x26 / 0x4c / 0x0e, FBMSK 0xff000000
constexpr uint8_t kMonoFix[3] = {0x26, 0x4c, 0x0e};
}  // namespace

uint8_t FowMonochrome(uint8_t r) {
    int g = (int(r) * kMonoFix[0]) >> 7;
    g = std::min(255, g + ((g * kMonoFix[1]) >> 7));
    g = std::min(255, g + ((g * kMonoFix[2]) >> 7));
    return uint8_t(g);
}

uint8_t FowDepthAlpha(uint32_t z) {
    const uint32_t inv = 0xffffff - (z & 0xffffff);
    uint8_t a = 0;
    bool any = false;
    for (int i = 0; i < 7; ++i)
        if (kFowZ[i] >= inv) a = uint8_t(0x80 - 16 * i), any = true;
    return any ? a : 0;
}

FxSetup FowPasses(const FowParams& fp, const FxFrame& frame) {
    FxSetup s;
    s.effect = FsEffect::FogOfWar;
    if (!(fp.flags & 1)) return s;
    // FSFOW::Draw: two AllocateRenderTexture(w / 2, h / 2): A (this+0x30) and B (this+0x80). The passes use A and B at
    // half size (320 x 224) and their top-left quarter (160 x 112); here each size is its own target covering the
    // frame: 1 = A at half size, 2 = B's quarter, 3 = A's quarter, 4 = A's quarter after the grey remap (the remap
    // works in place: a separate target here), 5 = B at half size
    s.targets = {{kW2, kH2}, {kW2 / 2, kH2 / 2}, {kW2 / 2, kH2 / 2}, {kW2 / 2, kH2 / 2}, {kW2, kH2}};
    const int A2 = 1, B4 = 2, A4 = 3, G4 = 4, B2 = 5;
    const int qw = kW2 / 2, qh = kH2 / 2;  // 160 x 112
    const Extra eh = ExtraFor(frame, kW2), eq = ExtraFor(frame, qw), ef = ExtraFor(frame, kW);
    // Setup packet this+0xc (sent by Draw with FRAME_1 = A, FRAME_2 = B, TEX0_2 = A, TEX0_1 = the frame; CLAMP 5,
    // TEX1 bilinear, Z always / masked): the frame onto A at half size, UV (0.5, 0.5)..(640.5, 448.5) ...
    {
        FxPass p = TexturePass(A2, FxSource::Frame, 0);
        Sprite(&p, 0, 0, kW2 * 16, kH2 * 16, 8, 8, kW * 16 + 8, kH * 16 + 8, eh);
        s.passes.push_back(p);
    }
    // ... then (PRIM 0x316, context 2) A onto B at a quarter, UV (0.5, 0.5)..(320.5, 224.5)
    {
        FxPass p = TexturePass(B4, FxSource::Target, A2);
        Sprite(&p, 0, 0, qw * 16, qh * 16, 8, 8, kW2 * 16 + 8, kH2 * 16 + 8, eq);
        s.passes.push_back(p);
    }
    // Setup packet this+0x14 (TEX0_1 = B, SCISSOR_1 the quarter): AddStripBlitChunk(A from B) with ALPHA 0xa8 FIX
    // 0x15 (Cs x 21 / 128), then four offset copies Cs x FIX + Cd (0x68): FIX 0x18 / 0x19 / 0x1e / 0x1c (the five
    // weights add up to 0x80)
    {
        FxPass p = TexturePass(A4, FxSource::Target, B4);
        p.blend = CsFix(0x15);
        Strips(&p, 0, 0, qw, qh, 8, 8, qw * 16 + 8, qh * 16 + 8, eq);
        s.passes.push_back(p);
        struct Tap {
            uint8_t fix;
            int dx, dy, u0, v0, u1, v1;
        };
        const Tap taps[4] = {{0x18, -16, -16, 4, 8, qw * 16 + 12, qh * 16 + 8},
                             {0x19, 16, -16, 0xc, 8, qw * 16 + 4, qh * 16 + 8},
                             {0x1e, -16, 16, 8, 0xc, qw * 16 + 8, qh * 16 + 4},
                             {0x1c, 16, 16, 8, 4, qw * 16 + 8, qh * 16 + 12}};
        for (const Tap& t : taps) {
            FxPass q = TexturePass(A4, FxSource::Target, B4);
            q.blend = CsFixPlusCd(t.fix);
            Strips(&q, t.dx, t.dy, qw, qh, t.u0, t.v0, t.u1, t.v1, eq);
            s.passes.push_back(q);
        }
    }
    // ALPHA_2 0x4000000064, PRIM 0x316 (context 2, no blending): A copied onto B, UV (1.5, 1.5)..(158.5, 110.5)
    {
        FxPass p = TexturePass(B4, FxSource::Target, A4);
        Sprite(&p, 0, 0, qw * 16, qh * 16, 0x18, 0x18, (qw - 2) * 16 + 8, (qh - 2) * 16 + 8, eq);
        s.passes.push_back(p);
    }
    // four offset copies from B onto A with ALPHA 0x64 FIX 0x40: (Cs - Cd) x 0x40 + Cd, half of each
    {
        struct Tap {
            int dx, dy, u0, v0, u1, v1;
        };
        const int u9 = (qw - 1) * 16, v9 = (qh - 1) * 16;
        const Tap taps[4] = {{-16, 0, 4, 8, u9 + 0xc, v9 + 8},
                             {16, 0, 0xc, 8, u9 + 4, v9 + 8},
                             {0, 16, 8, 0xc, u9 + 8, v9 + 4},
                             {0, -16, 8, 4, u9 + 8, v9 + 0xc}};
        for (const Tap& t : taps) {
            FxPass q = TexturePass(A4, FxSource::Target, B4);
            q.blend = LerpFix(0x40);
            Strips(&q, t.dx, t.dy, qw, qh, t.u0, t.v0, t.u1, t.v1, eq);
            s.passes.push_back(q);
        }
    }
    // flags bit 1: RGBREMAP::DoRemap of the monochrome remap set up on A (in place, 320 x 128: the quarter's rows)
    int grey = A4;
    if (fp.flags & 2) {
        FxPass p = TexturePass(G4, FxSource::Target, A4);
        p.mode = FxMode::MonoRemap;
        p.linear = false;
        for (int k = 0; k < 3; ++k) p.colour[k] = kMonoFix[k];
        Sprite(&p, 0, 0, qw * 16, qh * 16, 8, 8, qw * 16 + 8, qh * 16 + 8, eq);
        s.passes.push_back(p);
        grey = G4;
    }
    // flags bit 4: the Z buffer copied as PSMZ24 onto B at a quarter (context 2, UV (0.5, 0.5)..(639.5, 447.5),
    // bilinear), ZBUF_1 = B (masked), TEST_1 0x50000 (Z GEQUAL), FRAME_1 = A under FBMSK 0x00ffffff: seven untextured
    // sprites over the quarter with alpha 0x80 - 16 i at Z 0x4fe980[i]. Each pass here samples the frame's Z the way
    // B holds it and draws where its Z passes
    if (fp.flags & 0x10) {
        for (int i = 0; i < 7; ++i) {
            FxPass p;
            p.target = grey;
            p.source = FxSource::Frame;
            p.mode = FxMode::DepthThreshold;
            p.linear = true;
            p.colourMask = 0x8;
            p.colour[0] = p.colour[1] = p.colour[2] = 0;
            p.colour[3] = uint8_t(0x80 - 16 * i);
            p.depthZ = kFowZ[i];
            Sprite(&p, 0, 0, qw * 16, qh * 16, 8, 8, (kW - 1) * 16 + 8, (kH - 1) * 16 + 8, eq);
            s.passes.push_back(p);
        }
    }
    // Setup packet this+0x1c (TEX0_2 = A, FRAME_2 = B, PRIM 0x316, TEX1 bilinear): A's quarter onto B at half size in
    // ten 32-pixel strips, UV k = 0 (1, 0.5).., last ..(16 k + 15.5, 111.5), others (16 k + 0.5, 0.5)..(16 k + 16.5,
    // 111.5); continued past both edges for the wider frame
    {
        FxPass p = TexturePass(B2, FxSource::Target, grey);
        const int n = kW2 >> 5;
        const int kl = int(std::ceil(eh.left / 32.0f)), kr = int(std::ceil(eh.right / 32.0f));
        for (int k = -kl; k < n + kr; ++k) {
            const int u0 = k == 0 ? 0x10 : 0x100 * k + 8, u1 = k == n - 1 ? 0x100 * k + 0xf8 : 0x100 * k + 0x108;
            p.quads.push_back({float(32 * k), 0.0f, float(32 * (k + 1)), float(kH2), u0 / 16.0f, 0.5f, u1 / 16.0f,
                               ((qh - 1) * 16 + 8) / 16.0f});
        }
        s.passes.push_back(p);
    }
    // Draw's tail: TEX0_1 = B (DECAL; MODULATE with flags bit 3), RGBAQ 0x80808080, ALPHA_1 0x44 ((Cs - Cd) x As + Cd);
    // Setup packet this+0x24: FRAME_1 = the frame, TEST_1 0x34000 (DATE, DATM 0: where the frame's alpha bit 7 is
    // clear; Z always), PRIM 0x156: twenty strips over the frame, UV (16 k + 0.5, 0.5)..(16 k + 16.5, 223.5), Z 0x3ffff
    // (ZBUF masked)
    {
        FxPass p = TexturePass(0, FxSource::Target, B2);
        p.mode = (fp.flags & 8) ? FxMode::Modulate : FxMode::Decal;
        p.blend.enable = true;
        p.blend.src = BlendFactor::SrcAlpha;
        p.blend.dst = BlendFactor::OneMinusSrcAlpha;
        p.unseenOnly = true;
        const int n = kW2 >> 4;
        const int kl = int(std::ceil(ef.left / 32.0f)), kr = int(std::ceil(ef.right / 32.0f));
        for (int k = -kl; k < n + kr; ++k)
            p.quads.push_back({float(32 * k), 0.0f, float(32 * (k + 1)), float(kH), (0x100 * k + 8) / 16.0f, 0.5f,
                               (0x100 * k + 0x108) / 16.0f, ((kH2 - 1) * 16 + 8) / 16.0f});
        s.passes.push_back(p);
    }
    return s;
}

}  // namespace fsw::render
