#include "scene/material.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace fsw::scene {

int DefaultRenderState(int s) {
    switch (s) {
    case 1: return 3;
    case 2: return 3;
    case 3: return 2;
    case 4: return 1;
    case 6: return 1;
    case 7: return 1;
    case 8: return 4;
    case 10: return 0x3f800000;
    case 14: return 5;
    case 15: return 6;
    case 16: return 1;
    case 18: return 5;
    case 19: return 0xf0;
    case 21: return int(0xff808080u);
    case 22: return 3;
    case 23: return -1;
    case 24: return -1;
    case 25: return 0x3f800000;
    case 28: return 1;
    case 29: return 1;
    case 30: return 1;
    case 31: return 8;
    case 33: return -1;
    case 34: return -1;
    case 38: return 1;
    case 40: return 1;
    case 42: return 1;
    case 43: return 2;
    case 44: return -1;
    case 49: return 0x3f800000;
    case 50: return 0x3f800000;
    case 51: return 0x3f800000;
    case 54: return 0xf;
    case 55: return 4;
    case 60: return -1;
    case 61: return 1;
    default: return 0;
    }
}

RenderStates::RenderStates() {
    for (int s = 0; s < kRenderStateCount; ++s) v[s] = DefaultRenderState(s);
}

RenderStates EffectiveStates(uint8_t b, const StatePair* base, int count) {
    std::vector<StatePair> list;
    if (b & 0x20) list.push_back({RS_CULL, 1});
    if ((b & 0x88) == 0x80) list.push_back({RS_ZWRITE, 0});
    if ((b & 0x18) == 0x10) list.push_back({RS_ALPHABLEND, 1});
    if ((b & 0x48) == 0x40) list.push_back({RS_FOG, 0});
    for (int i = 0; i < count; ++i) {
        const StatePair& p = base[i];
        if (p.state <= 0 || p.state >= kRenderStateCount) continue;
        if (DefaultRenderState(p.state) == p.value) continue;
        if (!(b & 8) && (p.state == RS_ALPHABLEND || p.state == RS_CULL || p.state == RS_ZWRITE || p.state == RS_FOG))
            continue;
        list.push_back(p);
    }
    RenderStates r;
    for (const StatePair& p : list) r.v[p.state] = p.value;
    return r;
}

MaterialClass ClassOf(uint8_t t) {
    switch (t) {
    case 9: return MC_NORMAL;
    case 8: case 0x13: return MC_SKIN;
    case 5: case 6: case 7: case 0xf: return MC_ALPHA;
    case 0xa: case 0x10: return MC_DECAL;
    case 0x11: return MC_ENV;
    case 0x12: return MC_CUSTOM;
    case 0x16: case 0x17: case 0x18: case 0x19: return MC_SPEC;
    case 0x1a: return MC_DAMAGE;
    default: return MC_GENERIC;
    }
}

namespace {
// the class base lists (static ZeroStateGroups of the classes, 0x501ed8..0x501f0c)
const StatePair kAlpha5[] = {{2, 1}, {7, 0}, {12, 1}, {13, 1}, {19, 10}};   // DAT_00501ed8
const StatePair kAlpha5ea[] = {{2, 1}, {7, 0}, {12, 1}, {13, 1}, {19, 0}};  // DAT_00501ee0 (+0x5e == 0xea)
const StatePair kAlpha6[] = {{2, 1}, {12, 1}, {19, 200}};                    // DAT_00501ee8
const StatePair kAlpha7[] = {{2, 1}, {12, 1}, {19, 0}};                      // DAT_00501ef0
const StatePair kAlphaF[] = {{2, 1}, {7, 0}, {13, 1}, {15, 2}};              // DAT_00501ef8
const StatePair kDecal[] = {{7, 0}, {9, 2}, {13, 1}, {39, 1}};               // DAT_00501f00..0c
const StatePair kDamage[] = {{39, 1}};
}  // namespace

Material CreateMaterial(const MaterialDesc& d) {
    Material m;
    m.desc = d;
    m.cls = ClassOf(d.type);
    uint8_t b = d.b5c;
    const StatePair* base = nullptr;
    int n = 0;
    bool p2 = false, p3 = false, p4 = false;  // Setup's three flags
    switch (m.cls) {
    case MC_ALPHA:
        b |= 0xb0;
        if (d.type == 6) b &= 0x6f, base = kAlpha6, n = 3, p3 = true;
        else if (d.type == 5) {
            if (d.b5e == 0xea) base = kAlpha5ea, n = 5;
            else base = kAlpha5, n = 5;
            p2 = true;
        } else if (d.type == 7) b &= 0x7f, base = kAlpha7, n = 3, p2 = p3 = true;
        else base = kAlphaF, n = 4, p2 = true;
        break;
    case MC_DECAL:
        b |= 0x90;
        base = kDecal, n = 4;
        p4 = true;
        m.b8 = 2;
        break;
    case MC_SKIN: m.b8 = 1; break;
    case MC_DAMAGE:
        base = kDamage, n = 1;
        m.b8 = 4;
        break;
    case MC_ENV:
        // XBEnvMaterial::Create 0x40ba50: the solid / alpha lists are empty (g__lpSolidRS / g__lpAlphaRS 0); with
        // alpha blend (0x10) also no culling / no Z write (| 0xa0) and Setup's second flag (the alpha bucket rule,
        // overridden by the class's bucket 8). (Lighting mode 1 adds a null surface: the importer's part.)
        if (b & 0x10) b |= 0xa0, p2 = true;
        break;
    default: break;
    }
    m.b5c = b;
    m.states = EffectiveStates(b, base, n);
    // XBMaterial::Setup: the bucket
    int bucket;
    switch (b & 3) {
    case 1: bucket = 1; break;
    case 2: bucket = 0; break;
    case 3: bucket = 9; break;
    default: bucket = 3; break;
    }
    if (d.type == 0x11) bucket = 8;
    else if (d.type == 0x12 || d.type == 0) bucket = 3;
    else if (p4) bucket = 4;
    else if (p3 && !p2) bucket = 5;
    else if (p3) bucket = 5;
    else if (p2) bucket = 6;
    m.bucket = bucket;
    // ... and its shaders
    XbSetupDesc sd;
    sd.cls = d.type, sd.b5c = b, sd.b5f = d.b5f, sd.w60 = d.w60, sd.textured = d.textured, sd.bucket = bucket, sd.p3 = p3;
    m.shaders = SetupXbShaders(sd);
    // ... and its texture groups: lighting mode 1 (pXStack_68 0) replaces every slot's group by one of the first
    // surface (the first two with w60 bit 5 (uVar17 0x200) or the damage class; none without surfaces); so do buckets
    // 1 / 4 / 5 (uStack_6c 8, not with lighting mode 0) outside the lightmapped buckets 0 / 9. The lightmap surface
    // is not in it: a lightmapped alpha-class material (bucket 5) has one layer and InternalUpdate draws it with the
    // one-layer shader lit by the sun, not DecalTL.
    const int kind = (b & 3) == 2 ? 1 : (b & 3) == 1 ? 0 : (b & 3) == 3 ? 2 : 3;
    const bool b6c = (bucket == 1 || bucket == 4 || bucket == 5) && kind != 3;
    if (kind == 0 || (bucket != 0 && bucket != 9 && b6c))
        m.setupSurfaces = ((d.w60 & 0x20) || d.type == 0x1a) ? 2 : d.textured ? 1 : 0;
    return m;
}

int TextureLayers(const Material& m, int surfaceCount) {
    const int n = m.setupSurfaces >= 0 ? std::min(m.setupSurfaces, surfaceCount) : surfaceCount;
    return (m.lightingMode() == 3 && n >= 2) ? n + 1 : std::max(n, 1);
}

const ShaderDef& GetShaderDef(PS2Shader s) {
    static const ShaderDef defs[] = {
        {0, {0, 0, 0}, ShadingProgram::None, ShadingProgram::None},                    // None
        {1, {0, 0, 0}, ShadingProgram::Dual, ShadingProgram::Lit},                    // Blend
        {1, {1, 0, 0}, ShadingProgram::Dual, ShadingProgram::Lit},                    // Decal
        {2, {0, 0, 0}, ShadingProgram::Dual, ShadingProgram::None},                    // BlendBlend
        {2, {1, 0, 0}, ShadingProgram::Dual, ShadingProgram::None},                    // DecalBlend
        {2, {1, 1, 0}, ShadingProgram::Dual, ShadingProgram::None},                    // DecalDecal
        {3, {1, 8, 6}, ShadingProgram::Lightmap, ShadingProgram::None},                // DecalTL
        {1, {0x12, 0, 0}, ShadingProgram::None, ShadingProgram::Stencil},              // StencilInc
        {1, {0x11, 0, 0}, ShadingProgram::None, ShadingProgram::Stencil},              // StencilDec
        {1, {0x12, 0, 0}, ShadingProgram::None, ShadingProgram::ShadowVolume},         // ShadowVolume
    };
    return defs[int(s)];
}

ShaderChoice ChooseShader(const Material& m, int layers, const XbShader* shader, const float sun2x[4], bool tweakAlpha) {
    if (!shader) return ChooseFixedShader(m, layers);
    ShaderChoice c;
    // g_PS2alphaBlend, off for the pixel shaders 0x11..0x13
    const bool blend = (tweakAlpha || m.states[RS_ALPHABLEND] != 0) && !(shader->ps > 0x10 && shader->ps < 0x14);
    auto white = [&](float k) { c.layerColour[0] = c.layerColour[1] = c.layerColour[2] = k, c.layerColour[3] = 1.0f; };
    switch (m.lightingMode()) {
    case 2:
        c.shader = blend ? PS2Shader::Blend : PS2Shader::Decal;
        white(2.0f);
        c.lights = LightSetup::Ambient1x;
        break;
    case 3:
        if (layers == 1 || blend) {
            c.shader = blend ? PS2Shader::Blend : PS2Shader::Decal;
            white(1.0f);
            c.lights = LightSetup::Sun2x;
        } else {
            c.shader = PS2Shader::DecalTL;
            std::memcpy(c.layerColour, sun2x, sizeof c.layerColour);
            c.fogOffLayer0 = true;
            c.lights = LightSetup::Ambient2x;
        }
        break;
    case 1:
        if ((shader->flags & 0x2000) && layers == 2) c.shader = blend ? PS2Shader::BlendBlend : PS2Shader::DecalBlend;
        else c.shader = blend ? PS2Shader::Blend : PS2Shader::Decal;
        white(1.0f);
        c.lights = LightSetup::Sun2x;
        break;
    default:
        c.shader = blend ? PS2Shader::Blend : PS2Shader::Decal;
        white(1.0f);
        c.lights = LightSetup::Unlit;
        break;
    }
    return c;
}

ShaderChoice ChooseFixedShader(const Material& m, int layers) {
    ShaderChoice c;
    switch (m.states[RS_SRCBLEND]) {
    case 0xe: c.shader = PS2Shader::StencilInc; break;
    case 0xf: c.shader = PS2Shader::StencilDec; break;
    case 5: c.shader = layers == 1 ? PS2Shader::Blend : PS2Shader::BlendBlend; break;
    default: c.shader = PS2Shader::Decal; break;
    }
    c.lights = LightSetup::Unlit;
    return c;
}

}  // namespace fsw::scene
