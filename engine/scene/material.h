#pragma once
// XBMaterial (C:/FSW/LIBRARIES/SOURCE/GRAPHIC/PS2/PS2Material*.cpp) as the scene renderer needs it: the render
// states a material sets, its bucket (draw pass) and sort key, and the PS2 shader InternalUpdate picks for it.
//
// Pak fields (0xbc bytes): +0x04 name CRC, +0x28 surface count, +0x44.. XBSurface pointers, +0x54 colour, +0x5c the
// state byte (bits 0..1 lighting mode, 0x10 alpha blend, 0x20 no culling, 0x40 no fog, 0x80 no Z write, 0x08 keep
// the base list's states), +0x5d the class (XBVideo::CreateMaterial 0x403a30), +0x5e, +0x5f, +0x60.
//
//   class Create (vtable +0x44)    the class's base render-state list and changes to +0x5c:
//     Normal 9 / Spec 0x16..0x19   XBNormalMaterial::Create 0x40bce0: empty lists (groups gp-0x5ccc..)
//     Alpha 5 / 6 / 7 / 0xf        XBAlphaMaterial::Create 0x40b110: +0x5c | 0xb0 (6: & ~0x90, 7: & ~0x80); lists
//                                  5 {cull none, Z write off, alpha test, alpha blend, ref 10} (ref 0 when +0x5e is
//                                  0xea), 6 {cull none, alpha test, ref 200}, 7 {cull none, alpha test, ref 0},
//                                  0xf {cull none, Z write off, alpha blend, srcblend 2}; buckets 6 / 5 / 5 / 5
//     Decal 0xa / 0x10             XBDecalMaterial::Create 0x40b788: +0x5c | 0x90; {Z write off, depth bias 2,
//                                  alpha blend, state 0x27 1}; bucket 4, flags +0xb8 = 2
//     Skin 8 / 0x13                XBSkinMaterial::Create 0x40d640: flags +0xb8 = 1
//     Damage 0x1a                  {state 0x27 1}, flags +0xb8 = 4 (renders through RenderPrimitiveFP)
//     Env 0x11                     XBEnvMaterial::Create 0x40ba50: empty lists; alpha blend (0x10) -> | 0xa0;
//                                  bucket 8. Pak materials named "evm_*" get this class (ConstructMaterial 0x403cc0)
//   ZeroStateGroup::AddRStates 0x432b98   the +0x5c bits as states (0x20 -> cull 1, 0x80 -> Z write 0,
//                                  0x10 -> alpha blend 1, 0x40 -> fog 0; each only without 0x08) plus the base
//                                  list's states that differ from the defaults (video+0x4a68), states 0xd / 2 / 7 /
//                                  0x14 of the list only with 0x08
//   XBMaterial::Setup 0x40c2e8      the bucket: lighting mode 1 -> 1, 2 -> 0, 3 -> 9 (lightmapped), 0 -> 3; class
//                                  overrides 0x11 -> 8, 0x12 / 0 -> 3, Decal -> 4, Alpha -> 5 / 6
//   XBMaterial::UpdatePrio 0x40c090 the sort key: state group id (bits 0..5), texture group id (6..15), shader
//                                  (bits 24..31); GetRenderPriority 0x40c160 adds the lighting set's light count
//                                  (byte 2) and replaces the key by the depth for bucket 6
#include <cstdint>

#include "scene/xb_shader.h"

namespace fsw::scene {

// D3D-style render states the PS2 port interprets (SetPS2RenderState 0x402530)
enum RenderState : int {
    RS_CULL = 2,         // 1 none, 2 CW (flip), 3 CCW
    RS_ZENABLE = 6,
    RS_ZWRITE = 7,
    RS_ZFUNC = 8,        // 4 LESSEQUAL -> GS GEQUAL
    RS_DEPTHBIAS = 9,
    RS_ALPHATEST = 12,
    RS_ALPHABLEND = 13,
    RS_SRCBLEND = 14,
    RS_DESTBLEND = 15,
    RS_ALPHAREF = 19,    // alphaCompare = value / 255
    RS_FOG = 20,
    RS_FOGCOLOR = 21,
    RS_FOGDENSITY = 25,
};
constexpr int kRenderStateCount = 64;
// the default table (video+0x4a68 + state * 0x14) the state groups are relative to
int DefaultRenderState(int state);

struct StatePair {
    int state = 0, value = 0;
};

struct RenderStates {
    int v[kRenderStateCount];
    RenderStates();
    int operator[](int s) const { return v[s]; }
};
// ZeroStateGroup::AddRStates + the defaults: the effective state table of a group
RenderStates EffectiveStates(uint8_t b5c, const StatePair* base, int count);

enum MaterialClass : int { MC_GENERIC, MC_NORMAL, MC_ALPHA, MC_DECAL, MC_SKIN, MC_SPEC, MC_DAMAGE, MC_ENV, MC_CUSTOM };
MaterialClass ClassOf(uint8_t type);

struct MaterialDesc {
    uint32_t nameCrc = 0;
    uint8_t b5c = 0, type = 9, b5e = 0, b5f = 0;
    uint32_t w60 = 0;
    uint32_t colour = 0xffffffff;  // +0x54
    int surfaceCount = 0;
    bool textured = true;  // the texture group has surfaces (Setup reads its count, +0x28 -> +0x10)
};

struct Material {
    MaterialDesc desc;
    MaterialClass cls = MC_NORMAL;
    uint8_t b5c = 0;       // runtime +0x5c
    int bucket = 1;        // +0xb4
    uint32_t b8 = 0;       // +0xb8 (1 skin, 2 decal, 4 fixed-function render)
    RenderStates states;   // the group the material's slots use
    XbShaderGroup shaders; // +0x68: XBMaterial::Setup's XBShaders by gfx mode and point-light count
    // XBMaterial::Setup's texture groups (+0x28 slots): -1 = the pak's group, else the surfaces Setup kept (the first,
    // or the first two) when it replaced the group (lighting mode 1; buckets 1 / 4 / 5 without lighting mode 0)
    int setupSurfaces = -1;
    int lightingMode() const { return b5c & 3; }
};

Material CreateMaterial(const MaterialDesc& d);

// The layers of the material's MMI MATERIAL (the texture group's, InternalUpdate's uVar18): its surfaces (the pak's
// `surfaceCount`, or Setup's), plus the base copy for lighting mode 3 (ZeroTexGroup::Create: base, lightmap surface,
// base again) when there are two or more
int TextureLayers(const Material& m, int surfaceCount);

// The PS2 shaders (globals 0x7117f0.., SHADER objects): layer count, the blend type of each layer
// (LAYER::SetRenderBlendState), the shading program (vertex path) of a textured / untextured material.
enum class PS2Shader : uint8_t { None, Blend, Decal, BlendBlend, DecalBlend, DecalDecal, DecalTL, StencilInc, StencilDec, ShadowVolume };
enum class ShadingProgram : uint8_t { None, Lit, Dual, Lightmap, Stencil, ShadowVolume };
struct ShaderDef {
    int layers;
    uint8_t blend[3];
    ShadingProgram textured, untextured;
};
const ShaderDef& GetShaderDef(PS2Shader s);

// XBVideo::InternalUpdate 0x4051a0: the PS2 shader, the layer colour and the lights for the XBShader of the item
// (Material::shaders at the gfx mode and point-light count; null: ChooseFixedShader). `layers`: the texture group's
// layer count. The shader's pixel shader 0x11..0x13 turns the alpha blend off for the choice; its flag 0x2000 gives
// lighting mode 1 with two layers DecalBlend / BlendBlend; flag 0x200 (mode 2: one layer) changes no choice.
// Unlit: LIGHTMANAGER flags | 0x31; Sun2x: sun2x light + ambient2x + point2x lights (modes 1, 3 without DecalTL);
// Ambient2x: ambient2x + point2x (DecalTL: the sun is in the layer colour); Ambient1x: ambient + point lights (mode 2)
enum class LightSetup : uint8_t { Unlit, Sun2x, Ambient2x, Ambient1x };
struct ShaderChoice {
    PS2Shader shader = PS2Shader::Decal;
    float layerColour[4] = {1, 1, 1, 1};  // first layer +0x10 (white, white2x, or the sun2x colour for DecalTL)
    LightSetup lights = LightSetup::Unlit;
    bool fogOffLayer0 = false;            // DecalTL: layer flag 0x800
};
ShaderChoice ChooseShader(const Material& m, int layers, const XbShader* shader, const float sun2xColour[4],
                          bool tweakAlpha = false);
// InternalUpdate's path for a material without an XBShader (XBVideo::SetShader(0), e.g. the sky's custom materials):
// the shader by the source blend: 0xe StencilInc, 0xf StencilDec, 5 (source alpha) Blend with one layer and
// BlendBlend with more, else Decal; the lights unlit (LIGHTMANAGER flags | 0x31). (In the PCSX2 rig at m1_500: the
// dome, source blend 2 and one layer, draws with Decal; the flat, source blend 5 and two layers, with BlendBlend.)
ShaderChoice ChooseFixedShader(const Material& m, int layers);

}  // namespace fsw::scene
