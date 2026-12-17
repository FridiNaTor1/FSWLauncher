#pragma once
// Full-screen effects: the passes Bolt3d runs over the finished draw target (MMI::, P2Renderer files), as native
// render-to-texture passes of the display list.
//
// Each original builds GS packets once (Setup) and sends them per frame (Draw): sprites that sample the draw target,
// its Z buffer or a half-resolution render texture (DISPLAY::AllocateRenderTexture) and write another of them, in
// strips of 32 pixels (AddStripBlitChunk) to stay inside the GS texture cache. The port translates every packet by
// hand into `FxPass`es: the same sources, targets, texture coordinates, blends and tests, in the original's own
// buffer units, which the backend (engine/platform/vk_gs) replays at the output's resolution. Nothing here builds or
// reads a GS packet at run time.
//   FSBLOOM  Create 0x3edbd8  Setup 0x3ede38  Draw 0x3eeb40   the sky's glow (frame alpha 0xff), blurred, added
//   FSBLUR   Create 0x3ec9c8  Setup 0x3eca70  Draw 0x3ed3d8   the depth of field (MMI::gDepthOfField)
//   FSFOG    Create 0x3eb200  Setup 0x3eb288  DoFog 0x3eba00  (not created by FSW's main)
//   FSFOW    Create 0x2aca60  Setup 0x2acc00  Draw 0x2ad8d0   fog of war (CFogOfWar, not in the training levels)
//   STENCIL  Create 0x3ebe60  Setup 0x3ebee8  Activate 0x3ec478  Draw 0x3ec680  the stencil shadows' mask
//   RGBREMAP Create 0x3d8f18  Setup 0x3d8fb0  DoRemap 0x3da148  (EndFrame: render/display_remap.h)
//
// Buffers: the frame (the 640 x 448 PSMCT32 draw target with its Z buffer) and render targets that cover the same
// picture at a fraction of its size (FSBLOOM / FSBLUR: 320 x 224). Quads are in the original's units: destination
// corners in pixels of the target (GS XYZ minus XYOFFSET), texture corners in texels of the source (GS UV), with the
// GS's sampling convention (a pixel at integer position p takes the texture coordinate interpolated at p; texel k is
// centred on k + 0.5). On wide outputs the frame shows more to the sides (render/frame_layout.h): the setups extend
// their strips over `FxFrame`'s horizontal range, continuing each strip pattern, so the 4:3 part is the original's.
#include <cstdint>
#include <vector>

#include "render/draw_state.h"

namespace fsw::render {

struct FrameLayout;

enum class FsEffect : uint8_t { Bloom, Blur, Fog, FogOfWar, Stencil, RgbRemap };
const char* FsEffectName(FsEffect effect);

// What a pass samples
enum class FxSource : uint8_t {
    None,    // untextured: the pass colour
    Frame,   // the draw target (colour + the stored alpha byte)
    Target,  // a render target (FxPass::sourceTarget)
};

// How the pixel colour is made (the GS texture function and the two packet tricks FSBLUR uses)
enum class FxMode : uint8_t {
    Colour,      // the pass colour (untextured sprite)
    Decal,       // TFX DECAL: the texel (its alpha with texAlpha, else the colour's)
    Modulate,    // TFX MODULATE: colour x texel / 128
    DepthAlpha,  // FSBLUR: frame alpha bits 1..7 <- Z bits 9..15 (the Z buffer read as PSMZ16 into the frame as
                 // PSMCT16 under FBMSK 0x7fff: alpha = (Z >> 8) & 0xfe | alpha & 1); writes alpha only
    AlphaClut,   // FSBLUR: the render target's alpha byte through the "FOV CLUT" (PSMT8H index -> CLUT entry:
                 // a < 2 ? 0x80 : a >> 1), the looked-up texels filtered; colour unchanged
    DepthColour, // tools (vkgs::setRemapBypass): the frame's Z as colour, R = bits 0..7, G 8..15, B 16..23
    MonoRemap,   // FSFOW's RGBREMAP (flags 0x120, MonochromeRegs) on its render target in place: three passes over
                 // the source's R, G, B (nearest, through the identity CLUT) with ALPHA Cs x FIX, then Cs x FIX + Cd
                 // twice, FBMSK 0xff000000 (RGB written, alpha kept). Source and destination being the same buffer,
                 // each pass reads the byte the previous one wrote: g = R x c0 >> 7; g += g x c1 >> 7; g += g x c2 >> 7
                 // (clamped). The FIX values come in the pass colour's R, G, B
    DepthThreshold, // FSFOW's seven alpha sprites: the frame's Z (ZBufferInvert'ed: 0xffffff - z) as the GS reads it
                 // after copying it at a quarter size into a PSMZ24 buffer (bilinear per byte, 4-bit weights), the
                 // sprite drawn (Z test GEQUAL) where `depthZ` >= that value; writes the pass colour
    BloomMask, BloomBlur, BloomFinal, FowTransfer, FowBlur, FowFinal,  // PC full-resolution passes
};

struct FxQuad {
    float x0, y0, x1, y1;  // target pixels
    float u0, v0, u1, v1;  // source texels
};

struct FxPass {
    int target = 0;  // 0 = the frame, n = render target n (FxSetup::targets[n - 1])
    FxSource source = FxSource::None;
    int sourceTarget = 0;
    FxMode mode = FxMode::Decal;
    bool texAlpha = true;   // TCC
    bool linear = true;     // TEX1 MMAG / MMIN linear
    uint8_t colour[4] = {0x80, 0x80, 0x80, 0x80};  // RGBAQ
    BlendDesc blend;
    CompareOp alphaTest = CompareOp::Always;
    uint8_t alphaRef = 0;
    CompareOp depthTest = CompareOp::Always;  // against the frame's Z buffer (frame targets only), Z never written
    uint32_t depthZ = 0;                      // the sprites' 24-bit Z
    uint8_t colourMask = 0xf;                 // R G B A
    // DATE (DATM 0) on the frame after CFogOfWar's STENCIL::Draw: drawn only where the frame's alpha bit 7 is clear,
    // which STENCIL::Draw made "no volume covers the pixel" (stencil count bit 4 clear)
    bool unseenOnly = false;
    std::vector<FxQuad> quads;
};

struct FxTargetDesc {
    int width = 0, height = 0;  // logical size relative to the 640 x 448 frame
    FxTargetDesc outputSize(int frameWidth, int frameHeight) const;
};

// The passes of one effect draw (plus the render targets it uses)
struct FxSetup {
    FsEffect effect = FsEffect::Bloom;
    std::vector<FxTargetDesc> targets;
    std::vector<FxPass> passes;
};

// The frame's horizontal extent in frame pixels: 0..640 on 4:3, wider outputs reach further to both sides.
struct FxFrame {
    float x0 = 0, x1 = 640;
};
FxFrame FxFrameFor(const FrameLayout& layout);

// FSBLOOM (main 0x16e380: Create(target, Z buffer, 1, 0x80, 0x20)): flags bit 0 enables, bit 1 modulates the final
// add by RGBAQ 0 (decal otherwise). Render_Xbox patches the two fixed alphas each frame: the final add's FIX =
// (int)(g_Intensity * g_Brightness * 576), the first copy's FIX = (that - 0x30) * 3 + (int)(g_IntensityScale * 64)
// (both cut to the GS's 8 bits).
struct BloomParams {
    uint32_t flags = 1;
    float intensity = 0, brightness = 0, intensityScale = 1;
};
// D3D9 Ping / Pong passes. Both operate on the entire view, with one texel per rendered pixel.
FxSetup PcBloomPasses(const FxFrame& frame);
FxSetup PcFowPasses(const FxFrame& frame);
FxSetup BloomPasses(const BloomParams& p, const FxFrame& frame);
// The two FIX values Render_Xbox computes
void BloomFix(const BloomParams& p, uint8_t* firstCopy, uint8_t* finalAdd);

// FSBLUR (main: MMI::gDepthOfField = Create(target, Z buffer, 2, 0x7ffff, 3)): flags bit 0 enables, bit 1 = depth of
// field (the Z buffer into the frame alpha, the FOV CLUT, a 50 % blend where the blurred alpha < 0x80); `shift` the
// downsample's tap distance (param 3 & 0xf, 0 -> 1), `z` the final sprites' Z (param 4 & 0xffffff: blurred where the
// frame is farther).
struct BlurParams {
    uint32_t flags = 3;
    int shift = 2;
    uint32_t z = 0x7ffff;
};
FxSetup BlurPasses(const BlurParams& p, const FxFrame& frame);

// FSFOW (main: MMI::gFOWEffect = Create(target, Z buffer, 0x13); Setup adds 4 with the monochrome RGBREMAP):
// CFogOfWar::renderVolumes's Draw after STENCIL::Draw marked the seen pixels. The frame at half then quarter size,
// blurred (five, then four offset copies), made grey (MonoRemap), its alpha from the depth (DepthThreshold with
// the table at 0x4fe980), scaled up twice and blended over the frame by that alpha where no soldier sees.
struct FowParams {
    uint32_t flags = 0x17;  // bit 0 enabled, 1 grey remap, 2 the remap made, 3 MODULATE, 4 the depth alpha
};
FxSetup FowPasses(const FowParams& p, const FxFrame& frame);
// The grey of one pixel as the in-place monochrome remap leaves it (MonochromeRegs FIX 0x26, 0x4c, 0x0e)
// (only the red byte survives into the second and third passes, so the grey depends on R alone)
uint8_t FowMonochrome(uint8_t r);
// FSFOW's depth alpha of a (non-inverted) GS Z value: the last of the seven sprites (alpha 0x80 - 16 i, Z
// 0x4fe980[i]) whose Z >= 0xffffff - z
uint8_t FowDepthAlpha(uint32_t z);

}  // namespace fsw::render
