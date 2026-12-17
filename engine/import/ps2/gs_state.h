#pragma once
// PS2 importer: GS register values -> the native draw state (render/draw_state.h). Only for data or setup code that
// the original keeps as GS register images (LAYER::SetRenderBlendState 0x4e18c0 / LAYER::Render 0x4e1f30 results,
// TEXTURE::tex0, the tests' reference values); they are decoded once, where a material or texture is created. The
// renderer and the display list never see register values.
#include <cstdint>

#include "import/ps2/gs_regs.h"
#include "render/draw2d.h"
#include "render/draw_state.h"

namespace fsw::render {

// ALPHA + PRIM.ABE -> fixed-function blend. Cv = (A - B) * C / 0x80 + D with A, B, D in {Cs, Cd, 0} and C in
// {As, Ad, FIX}, rewritten as Cs * f_src (op) Cd * f_dst.
BlendDesc TranslateBlend(const gs::Alpha& alpha, bool abe);

// TEST.ZTST (0 NEVER, 1 ALWAYS, 2 GEQUAL, 3 GREATER; larger Z is nearer) with ZTE; ZTE 0 behaves as ALWAYS.
CompareOp DepthCompare(const gs::Test& test);

// TEST.ATE / ATST / AREF / AFAIL: the test (Always when ATE is 0), its reference and the fail behaviour
struct AlphaTestDesc {
    CompareOp test = CompareOp::Always;
    uint32_t ref = 0;
    AlphaFail fail = AlphaFail::Keep;
};
AlphaTestDesc TranslateAlphaTest(const gs::Test& test);

// TEX0.TFX
TexFunc TranslateTexFunc(const gs::Tex0& tex0);

// TEX1 / CLAMP -> sampler (REGION_* wraps carry the window: TranslateRegion)
SamplerDesc TranslateSampler(const gs::Tex1& tex1, const gs::Clamp& clamp);
// CLAMP's MINU / MAXU / MINV / MAXV (texels) for the region wraps
void TranslateRegion(const gs::Clamp& clamp, float out[4]);

// TEX1 -> mip level choice (render/draw_state.h MipLod), `levels` = the texture's levels present
MipLod TranslateLod(const gs::Tex1& tex1, int levels);

// A 2D material's texture / blend / alpha test from LAYER::Render (TEX0, TEX1, CLAMP) and LAYER::SetRenderBlendState
// (ALPHA, TEST) values, the alpha blend switched by `abe`; `levels` = the texture's levels present. The material's
// texture, size, space and anchor are left as they are.
void TranslateMaterial2D(uint64_t tex0, uint64_t tex1, uint64_t clamp, uint64_t alpha, uint64_t test, bool abe,
                         int levels, Material2D* m);

}  // namespace fsw::render
