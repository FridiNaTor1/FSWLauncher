#pragma once
// The native draw state of the display list: what one draw needs from the fixed-function pipeline and the pixel
// shader, in renderer terms (blend factors, compare functions, sampler, texture function). The original's materials
// and passes are expressed in these terms when they are created (engine/scene pass states, render/draw2d materials;
// the PS2 importer's GS register decoders in engine/import/ps2/gs_state.h for data stored as register values).
// Nothing here is a GS register image; engine/platform/vk_gs maps the enums 1:1 onto Vulkan.
//
// Colour model (the look of the original's 8-bit pixel pipeline): colour values are 0..255 with 0x80 = 1.0 for alpha
// and for the texture-function / blend coefficients. The target stores colour as UNORM (255 = 255) and alpha as
// min(A, 0x80) / 0x80, so a "destination alpha" factor is the stored alpha and "source alpha" the shader's output
// alpha / 0x80 clamped to 1. Coefficients above 1.0 clamp to 1.0 (`BlendDesc::exact` false when the equation itself
// needs a factor Vulkan's fixed blend cannot give).
#include <cstdint>
#include <span>

namespace fsw::render {

struct MeshUniforms;

enum class BlendFactor : uint8_t { Zero, One, SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha, Constant, OneMinusConstant };
enum class BlendOp : uint8_t { Add, Subtract, ReverseSubtract };

// colour = src * f_src (op) dst * f_dst; disabled: the source replaces the destination. The written alpha is always
// the source alpha.
struct BlendDesc {
    bool enable = false;
    BlendFactor src = BlendFactor::One, dst = BlendFactor::Zero;
    BlendOp op = BlendOp::Add;
    float constant = 1.0f;  // the constant factor (fixed alpha / 0x80)
    bool exact = true;
    bool operator==(const BlendDesc& o) const {
        return enable == o.enable && src == o.src && dst == o.dst && op == o.op && constant == o.constant && exact == o.exact;
    }
};

// Depth (larger Z is nearer) and alpha test functions
enum class CompareOp : uint8_t { Never, Always, Less, LessOrEqual, Equal, GreaterOrEqual, Greater, NotEqual };

// What a pixel failing the alpha test still writes: nothing, colour (RGBA) but not depth, depth only, RGB and depth
enum class AlphaFail : uint8_t { Keep, ColourOnly, DepthOnly, RgbOnly };

// Texture function: how the texel combines with the interpolated colour (0x80 = 1.0)
//   Modulate:   rgb = c * t / 128, a = useAlpha ? c.a * t.a / 128 : c.a
//   Decal:      rgb = t, a = useAlpha ? t.a : c.a
//   Highlight:  rgb = c * t / 128 + c.a, a = useAlpha ? t.a + c.a : c.a
//   Highlight2: rgb = c * t / 128 + c.a, a = useAlpha ? t.a : c.a
enum class TexFunc : uint8_t { Modulate, Decal, Highlight, Highlight2 };

// Sampler: filters and wrapping. Region modes (a window of the texture, clamped or repeated by texel masks) are done
// in the shader.
enum class Filter : uint8_t { Nearest, Linear };
enum class Wrap : uint8_t { Repeat, Clamp, RegionClamp, RegionRepeat };
struct SamplerDesc {
    Filter mag = Filter::Nearest, min = Filter::Nearest;
    bool mipmap = false, mipLinear = false;
    Wrap wrapU = Wrap::Repeat, wrapV = Wrap::Repeat;
    bool operator==(const SamplerDesc& o) const {
        return mag == o.mag && min == o.min && mipmap == o.mipmap && mipLinear == o.mipLinear && wrapU == o.wrapU && wrapV == o.wrapV;
    }
};

// The mip level choice of the original's texture unit (not derivative based): LOD = K when `fixed`, else
// log2(1 / Q) * 2^L + K with Q the pixel's interpolated 1 / w. LOD < 0 magnifies (level 0); LOD >= 0 minifies at
// LOD clamped to maxLevel, the integer part when `nearestLevel`, between two levels otherwise.
struct MipLod {
    float k = 0;          // K in levels
    float lScale = 1;     // 2^L
    float maxLevel = 0;   // min(the material's top level, levels present - 1)
    bool fixed = false;
    bool mipmap = false;  // the minifying filter uses mip levels
    bool nearestLevel = true;
    bool gradients = false;  // choose mip from the screen-space UV derivatives
    bool operator==(const MipLod& o) const {
        return k == o.k && lScale == o.lScale && maxLevel == o.maxLevel && fixed == o.fixed && mipmap == o.mipmap &&
               nearestLevel == o.nearestLevel && gradients == o.gradients;
    }
};
// The level the shader samples for a pixel with interpolated Q (CPU reference of the shader): < 0 = magnified
float MipLodLevel(const MipLod& lod, float q);

// Alpha test as the backend runs it: one pass when nothing is discarded or failing pixels write nothing (discard),
// two passes otherwise (the passing pixels with the full write mask, then the failing ones with the fail mask).
struct AlphaTestPass {
    bool test = false;
    bool invert = false;
    bool writeRGB = true, writeA = true, writeZ = true;
};
struct AlphaTestPlan {
    int passes = 1;
    AlphaTestPass pass[2];
};
// `test` Always = no test. `zWrite`: the draw writes depth at all; `writeAlpha`: alpha is not masked.
AlphaTestPlan PlanAlphaTest(CompareOp test, AlphaFail fail, bool zWrite, bool writeAlpha);
// The test on a 0..255 alpha value, as the shader runs it
bool AlphaTestPasses(CompareOp test, uint32_t ref, uint32_t alpha);
// Which draws need a program that can discard (tile GPUs lose early depth / hidden-surface removal with one): can a
// pixel alpha in [low, 255] fail the test; can any alpha pass it (the alpha-fail pass draws the failing pixels)
bool AlphaTestCanFail(CompareOp test, uint32_t ref, uint32_t low);
bool AlphaTestCanPass(CompareOp test, uint32_t ref);
// The lowest pixel alpha (0..255) of a draw from the lowest vertex and texel alphas, through the texture function
// (TEX0.TFX / TCC; the two-layer combines: 0, unknown)
uint32_t LowestPixelAlpha(bool textured, bool combine, TexFunc func, bool texAlpha, uint32_t colour, uint32_t texel);
// The lowest vertex alpha (0..255) a mesh draw's program writes (platform/shaders/mesh.vert) for vertex colours whose
// alpha is `vertex` or more: `rows` are its merged objects', `layer` replaces their pass when not 0
uint32_t LowestMeshAlpha(std::span<const MeshUniforms> rows, int32_t layer, uint32_t vertex);

// Texture function on 8-bit values (the shader's formulas; used by tests)
struct Rgba8 { uint32_t r = 0, g = 0, b = 0, a = 0; };
Rgba8 TextureFunction(TexFunc func, bool useAlpha, const Rgba8& colour, const Rgba8& texel);

enum class CullMode : uint8_t { None, Back, Front };

// The stencil shadows' count (MMI::STENCIL, render/fs_effects.h; the shadow volumes, scene/shadow_volume.h). The GS
// keeps it in the colour of a 16-bit render target: 5 bits per channel, added to without clamping (COLCLAMP 0). The
// port keeps it in the stencil buffer, whose low five bits are the same count modulo 32.
enum class StencilMode : uint8_t {
    Off,
    Set,         // the count := 15 (STENCIL::Activate's clear sprites: 0x78 per channel)
    Increment,   // + 1 where the depth test passes (the shadow volume programs' first pass adds colour 8)
    Decrement,   // - 1 (their second pass adds colour 248)
    TestShadow,  // drawn where bit 4 of the count is set (STENCIL::Draw: FBMSK 0x808080 keeps bit 7 of each channel,
                 // the masked target read back with TEXA AEM: black gives alpha 0)
};

// Inclusive frame-pixel rectangle the draw is clipped to (the 640 x 448 frame)
struct ScissorRect {
    int x0 = 0, x1 = 639, y0 = 0, y1 = 447;
    bool operator==(const ScissorRect& o) const { return x0 == o.x0 && x1 == o.x1 && y0 == o.y0 && y1 == o.y1; }
};

}  // namespace fsw::render
