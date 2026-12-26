#pragma once
// The 2D path: what XBVideo's orthographic mode (g_OrthoFlag, PS2VertexRecord::Render 0x408ac8) does with
// screen-space vertices, into the display list.
//
// XBVideo::Create3DDevice 0x402e20 sets the 2D space to 640 x 480 (+0xd8 / +0xdc); XBVideo::CreateViewport 0x402e38
// builds a VIEWPORT over it (-320..320, 240..-240) and derives g_OrthoProjection (scratchpad 0x1330) from the
// viewport's scale, x scale * 1.1 and y scale * 1.07 about the centre (the original's overscan margin), with
// g_OrthoView the identity. So a 2D point lands in the 640 x 448 frame at
//     fx = (x - 320) * 1.1 * 640 / 640 + 320,  fy = (y - 240) * 1.07 * 448 / 480 + 224.
// Vertex colours are ZeroColor values (0xAARRGGBB, 0..255 per channel); the GS gets them halved (0x80 = 1.0): see
// kZeroColourShift. (The channel order is the D3D one the menu code writes, e.g. TextColor 0xffaaaaaa in
// MenuHelper.cpp; the swap to the GS's RGBA order happens in code not in the export: unverified for non-grey.)
#include <cstdint>
#include <vector>

#include "interface/font.h"
#include "render/display_list.h"

namespace fsw::render {

inline constexpr float kOrthoWidth = 640.0f, kOrthoHeight = 480.0f;  // XBVideo +0xd8 / +0xdc
inline constexpr float kOrthoScaleX = 1.1f, kOrthoScaleY = 1.07f;    // CreateViewport
// ZeroColor -> GS RGBAQ: >> 1. The conversion happens in the VU1 microcode (not in the decompiled export); the
// value is the one that reproduces PCSX2's output of the language menu's text (TextColor 165 -> ~0x52 * 0xff / 0x80).
inline constexpr int kZeroColourShift = 1;

struct OrthoPoint { float x, y; };
OrthoPoint OrthoToFrame(float x, float y);
// The front-end menus (CUI* controls) do not go through g_OrthoProjection: CUIIcon3D / Font::Draw3D draw them as 3D
// quads on the UI camera's plane (fsw/ui/ui_core.h ProjectUi: the UI projection through XBVideo::SetProjMatrix, with
// its 1.1 / 1.07 scale, as every 3D draw) and hand the display list frame coordinates (Space2D::Frame).
enum class Space2D { Ortho, Frame };  // Frame: vertices already in frame pixels (640 x 448)

// A 2D material: the draw state the 2D draw uses (texture function, sampler, blend, alpha test), from a LAYER /
// blend type. Defaults: LAYER's untextured / blend type 0 setup (modulate with the colour's alpha, bilinear, clamped,
// Cs As + Cd (1 - As), alpha test "greater than 0", no depth test).
struct Material2D {
    Space2D space = Space2D::Ortho;
    TextureId texture = 0;
    int texWidth = 0, texHeight = 0;
    TexFunc texFunc = TexFunc::Modulate;
    bool texAlpha = false;  // the texel's alpha takes part (TEX0.TCC)
    SamplerDesc sampler = {Filter::Linear, Filter::Linear, false, false, Wrap::Clamp, Wrap::Clamp};
    float region[4] = {0, 0, 0, 0};
    MipLod lod = {0, 1, 0, false, false, false};
    BlendDesc blend = {true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha, BlendOp::Add, 0.0f, true};
    CompareOp alphaTest = CompareOp::Greater;
    uint8_t alphaRef = 0;
    AlphaFail alphaFail = AlphaFail::Keep;
    Anchor anchor = Anchor::Centre;
    // positioned by the widened 3D view (markers over world points): clipped to the whole output, not the 4:3 frame
    bool wide = false;
};

// Triangles in 2D (640 x 480) space (frame pixels with Space2D::Frame) with ZeroColor colours, as
// PS2VertexRecord::Render with g_OrthoFlag. Projected quads can supply one reciprocal depth per vertex.
// `height`: each vertex's place before the plane, for a list that spatial::mount puts into a headset's level.
void DrawTriangles2D(DisplayList& list, const Material2D& m, const Font::Vertex* v, size_t n,
                     const float* reciprocalDepth = nullptr, const float* height = nullptr);
// Lines (vertex pairs) in the same space: PS2VertexRecord's line lists (GetLineZDisableMaterial)
void DrawLines2D(DisplayList& list, const Material2D& m, const Font::Vertex* v, size_t n);
// A textured rectangle (two triangles, Font::Draw's vertex order).
void DrawQuad2D(DisplayList& list, const Material2D& m, float x0, float y0, float x1, float y1, float u0, float v0,
                float u1, float v1, uint32_t zeroColour);

}  // namespace fsw::render
