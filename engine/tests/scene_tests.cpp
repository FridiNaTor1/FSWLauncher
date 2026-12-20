// The 3D scene's pure parts: viewport math (XBVideo::SetProjMatrix / MMI::VIEWPORT), Trig_Atan, the matrix inverse,
// material states / buckets / shader choice, ZeroBucket::Sort, LIGHTMANAGER::Upload, the pass states (blend types and
// layer textures against the PS2 importer's register path), and the native mesh path (PS2 import of a synthetic
// record + scene/mesh_shading.h) against the original's programs (test reference: VIF1 + vu1u / vu1dualfsw /
// vu1lightmapfsw) for every program, lighting setup, colour combine, fog and cull mode.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <vector>

#include "import/ps2/gs_state.h"
#include "platform/gxm_rigid.h"
#include "render/display_list.h"
#include "render/mesh_batch.h"
#include "render/mesh_indices.h"
#include "render/workers.h"
#include "render/frame_layout.h"
#include "import/ps2/layer.h"
#include "import/ps2/mesh_records.h"
#include "reference/mesh_compare.h"
#include "reference/vif.h"
#include "reference/vu1dual.h"
#include "reference/vu1mesh.h"
#include "scene/light_manager.h"
#include "scene/mesh_shading.h"
#include "scene/pass_state.h"
#include "scene/material.h"
#include "scene/scene.h"
#include "scene/preload.h"
#include "scene/viewport.h"

using namespace fsw::scene;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)
static bool near(float a, float b, float e) { return std::fabs(a - b) <= e * (1.0f + std::fabs(b)); }

static void TransparentDepth() {
    // PAL landing3, ZeroVideo +0x10/+0x50 and bucket 6 entries 7 and 28.
    ZeroCameraView cam;
    cam.nearZ = 0.1f;
    cam.farZ = 240.0f;
    cam.proj = {{{0, 0, 1.000416875f, 1}, {0, 1.58900487f, 0, 0},
                 {1.19175363f, 0, 0, 0}, {0, 0, -0.1000416875f, 0}}};
    cam.view = {{{0.926080704f, 0.000230985f, -0.377325833f, 0}, {-0.00024942169f, 1, 0, 0},
                 {0.377325863f, 0.000094113f, 0.926080644f, 0}, {4.57133961f, -1.76796f, 140.93977f, 1}}};
    Scene scene;
    scene.SetCamera(cam);
    const Vec3 front{53.03762054f, 1.247018814f, -131.69252014f};
    const Vec3 back{111.22915649f, -0.044700999f, -137.86813354f};
    CHECK(scene.DepthKey(back) < scene.DepthKey(front));
    CHECK(scene.DepthKey(front) == 0x3267a00);
    CHECK(scene.DepthKey(back) == 0x2d5900);
    CHECK(scene.DepthKey(front, true) == scene.DepthKey(front));
    CHECK(scene.DepthKey({-10, 0, 0}, true) == 0);
    CHECK(scene.DepthKey({-10, 0, 0}) == uint32_t(0.9999f * 2147483648.0f));
}

static void Viewport() {
    CHECK(near(TrigAtan(0.0f), 0.0f, 1e-6f));
    CHECK(near(TrigAtan(1.0f), 1.0f / 1.28f, 1e-6f));
    CHECK(near(TrigAtan(2.0f), 1.5707964f - 2.0f / 4.28f, 1e-6f));
    // the live Train1 camera (m1_500 state): Zero projection cot 1.19175363, half extents 319.99 x 239.99, near 0.1,
    // far 1500 -> the VIEWPORT values read from the EE (vp +0x80 / +0xc0)
    ViewportState vp;
    ZeroCameraView cam;
    cam.proj.m[2][0] = 1.19175363f;
    cam.proj.m[1][1] = 1.58900487f;
    cam.proj.m[0][0] = 0.0f;
    XbSetCamera(&vp, cam);
    CHECK(near(vp.fov, 1.40183f, 1e-4f));
    CHECK(near(vp.ratio, 1.0714f, 1e-3f));
    CHECK(near(vp.r, 320.99f, 1e-4f) && near(vp.t, -224.924f, 1e-3f));
    CHECK(near(vp.proj.m[0][0], 418.4224f, 1e-4f));
    CHECK(near(vp.proj.m[1][1], -379.8768f, 1e-4f));
    CHECK(near(vp.proj.m[2][2], 7074.5366f, 1e-4f));
    CHECK(near(vp.proj.m[3][2], 1676194.75f, 1e-5f));
    CHECK(near(vp.clip.m[0][0], 1.18503f, 1e-4f));
    CHECK(near(vp.clip.m[1][1], 0.77502f, 1e-4f));
    CHECK(near(vp.clip.m[2][2], 1.000133f, 1e-5f));
    CHECK(near(vp.clip.m[3][2], -0.200013f, 1e-4f));
    // the view: x and z swapped in every row
    Mat4 v;
    float k = 1;
    for (auto& r : v.m)
        for (float& c : r) c = k++;
    cam.view = v;
    XbSetCamera(&vp, cam);
    for (int i = 0; i < 4; ++i)
        CHECK(vp.view.m[i][0] == v.m[i][2] && vp.view.m[i][2] == v.m[i][0] && vp.view.m[i][1] == v.m[i][1]);
}

static void Inverse() {
    Mat4 a;
    a.m[0][0] = 2, a.m[1][1] = 3, a.m[2][2] = 4, a.m[3][0] = 5, a.m[3][1] = -6, a.m[3][2] = 7, a.m[0][1] = 0.5f;
    Mat4 inv;
    CHECK(fsw::scene::Inverse(a, &inv));
    const Mat4 p = Mul(a, inv);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) CHECK(std::fabs(p.m[i][j] - (i == j ? 1.0f : 0.0f)) < 1e-5f);
    Mat4 z;
    z.m[2][2] = 0;
    CHECK(!fsw::scene::Inverse(z, &inv));
}

static void Materials() {
    MaterialDesc d;
    d.type = 9, d.b5c = 1;
    Material m = CreateMaterial(d);
    CHECK(m.bucket == 1 && m.states[RS_CULL] == 3 && m.states[RS_ZWRITE] == 1 && m.states[RS_ALPHABLEND] == 0);
    d.b5c = 2; CHECK(CreateMaterial(d).bucket == 0);
    d.b5c = 3; CHECK(CreateMaterial(d).bucket == 9);
    d.b5c = 0; CHECK(CreateMaterial(d).bucket == 3);
    d.b5c = 0x21; CHECK(CreateMaterial(d).states[RS_CULL] == 1);           // no culling
    d.b5c = 0x81; CHECK(CreateMaterial(d).states[RS_ZWRITE] == 0);         // no Z write
    d.b5c = 0x89; CHECK(CreateMaterial(d).states[RS_ZWRITE] == 1);         // 0x08: the bit is ignored
    d.type = 5, d.b5c = 1;
    m = CreateMaterial(d);
    CHECK(m.bucket == 6 && m.b5c == 0xb1 && m.states[RS_ALPHAREF] == 10 && m.states[RS_ALPHABLEND] == 1);
    d.b5e = 0xea; CHECK(CreateMaterial(d).states[RS_ALPHAREF] == 0);
    d.type = 6, d.b5e = 0;
    m = CreateMaterial(d);
    CHECK(m.bucket == 5 && m.states[RS_ALPHAREF] == 200 && m.states[RS_ALPHATEST] == 1);
    d.type = 7; CHECK(CreateMaterial(d).bucket == 5);
    d.type = 0xa;
    m = CreateMaterial(d);
    CHECK(m.bucket == 4 && m.b8 == 2 && m.states[RS_ZWRITE] == 0 && m.states[RS_DEPTHBIAS] == 2);
    d.type = 0x11; CHECK(CreateMaterial(d).bucket == 8);
    // XBEnvMaterial::Create: the +0x5c bits kept, alpha blend adds no culling / no Z write
    d.b5c = 3; m = CreateMaterial(d);
    CHECK(m.bucket == 8 && m.b5c == 3 && m.states[RS_CULL] == 3 && m.states[RS_ZWRITE] == 1);
    d.b5c = 0x12; m = CreateMaterial(d);
    CHECK(m.bucket == 8 && m.b5c == 0xb2 && m.states[RS_CULL] == 1 && m.states[RS_ZWRITE] == 0 && m.states[RS_ALPHABLEND] == 1);
    d.b5c = 1;
    d.type = 0x1a; CHECK(CreateMaterial(d).b8 == 4);
    d.type = 8; CHECK(CreateMaterial(d).b8 == 1);
    // XBMaterial::Setup's texture groups: a lightmapped normal material (bucket 9) keeps the pak's group (base,
    // lightmap: three layers with the base copy); a lightmapped alpha-class material (bucket 5) gets the first
    // surface only (one layer: not DecalTL); lighting mode 1 also (two surfaces with w60 bit 5)
    d = MaterialDesc{};
    d.type = 9, d.b5c = 3;
    m = CreateMaterial(d);
    CHECK(m.setupSurfaces == -1 && TextureLayers(m, 2) == 3 && TextureLayers(m, 1) == 1);
    d.type = 6;
    m = CreateMaterial(d);
    CHECK(m.bucket == 5 && m.setupSurfaces == 1 && TextureLayers(m, 2) == 1);
    d.type = 9, d.b5c = 1;
    CHECK(TextureLayers(CreateMaterial(d), 2) == 1);
    d.w60 = 0x20;
    CHECK(TextureLayers(CreateMaterial(d), 2) == 2);
    d.w60 = 0, d.b5c = 2;
    CHECK(CreateMaterial(d).setupSurfaces == -1);  // bucket 0
    d.type = 6, d.b5c = 0;
    CHECK(CreateMaterial(d).setupSurfaces == -1);  // lighting mode 0: uStack_6c stays 0
    // shader choice: the XBShader of the gfx mode the material's bucket draws with (buckets 9 / 0: 3, 1 / 4 / 5: 4,
    // 8 / 6 / 7: 0)
    const float sun2x[4] = {0.5f, 0.6f, 0.7f, 1.0f};
    d = MaterialDesc{};
    d.type = 9, d.b5c = 3;
    m = CreateMaterial(d);
    CHECK(m.shaders.Get(3, 0) && m.shaders.Get(3, 0)->flags == 0x3000100 && m.shaders.Get(3, 0)->ps == 0x11);
    ShaderChoice c = ChooseShader(m, 3, m.shaders.Get(3, 0), sun2x);
    CHECK(c.shader == PS2Shader::DecalTL && c.lights == LightSetup::Ambient2x && c.layerColour[1] == 0.6f && c.fogOffLayer0);
    CHECK(GetShaderDef(c.shader).textured == ShadingProgram::Lightmap && GetShaderDef(c.shader).layers == 3);
    c = ChooseShader(m, 1, m.shaders.Get(3, 0), sun2x);
    CHECK(c.shader == PS2Shader::Decal && c.lights == LightSetup::Sun2x);
    d.b5c = 2;
    m = CreateMaterial(d);
    c = ChooseShader(m, 1, m.shaders.Get(3, 0), sun2x);
    CHECK(c.shader == PS2Shader::Decal && c.lights == LightSetup::Ambient1x && c.layerColour[0] == 2.0f);
    // alpha blend on a bucket-0 material: its gfx-3 shader (pixel 0x11) keeps the choice at Decal
    d.b5c = 0x12;
    m = CreateMaterial(d);
    CHECK(m.bucket == 0 && m.states[RS_ALPHABLEND] == 1 && ChooseShader(m, 1, m.shaders.Get(3, 0), sun2x).shader == PS2Shader::Decal);
    // lighting mode 1: the damage class with +0x60 bit 3 has flag 0x2000 (0x3002168): two layers DecalBlend
    d.type = 0x1a, d.b5c = 1, d.w60 = 8;
    m = CreateMaterial(d);
    CHECK(m.bucket == 1 && m.shaders.Get(4, 0) && m.shaders.Get(4, 0)->flags == 0x3002168);
    CHECK(ChooseShader(m, 2, m.shaders.Get(4, 0), sun2x).shader == PS2Shader::DecalBlend);
    CHECK(ChooseShader(m, 1, m.shaders.Get(4, 0), sun2x).shader == PS2Shader::Decal);
    CHECK(ChooseShader(m, 1, m.shaders.Get(4, 0), sun2x, true).shader == PS2Shader::Blend);
    CHECK(ChooseShader(m, 2, m.shaders.Get(4, 0), sun2x, true).shader == PS2Shader::BlendBlend);
    CHECK(ChooseShader(m, 1, m.shaders.Get(4, 0), sun2x).shader == PS2Shader::Decal);
    // ... without it no shader exists (0x3002108): the fixed-function choice, unlit
    d.w60 = 0;
    m = CreateMaterial(d);
    CHECK(!m.shaders.Get(4, 0) && ChooseShader(m, 2, nullptr, sun2x).lights == LightSetup::Unlit);
    d.type = 9, d.b5c = 1;
    m = CreateMaterial(d);
    CHECK(m.shaders.Get(4, 0) && m.shaders.Get(4, 0)->flags == 0x3000108);
    CHECK(ChooseShader(m, 2, m.shaders.Get(4, 0), sun2x).shader == PS2Shader::Decal);
    // point lights: SetLightShaders' flags | n << 16
    CHECK(m.shaders.Get(4, 2) && m.shaders.Get(4, 2)->flags == 0x3020108 && m.shaders.Get(4, 4)->flags == 0x3040108);
    d.b5c = 0;
    m = CreateMaterial(d);
    CHECK(m.shaders.Get(0, 0) && m.shaders.Get(0, 0)->flags == 0x103);
    CHECK(ChooseShader(m, 1, m.shaders.Get(0, 0), sun2x).lights == LightSetup::Unlit);
    d.type = 5, d.b5c = 1;
    m = CreateMaterial(d);
    CHECK(m.bucket == 6 && m.shaders.Get(0, 0) && m.shaders.Get(0, 0)->flags == 0x100);
    CHECK(ChooseShader(m, 1, m.shaders.Get(0, 0), sun2x).shader == PS2Shader::Blend);
    // an untextured lightmapped material: no gfx-3 shader (0x3000000)
    d = MaterialDesc{};
    d.type = 9, d.b5c = 3, d.textured = false;
    CHECK(!CreateMaterial(d).shaders.Get(3, 0));
    // the Env class (bucket 8, gfx 0): 0x4000 with the mode (+0x60 bit 5: 0x200)
    d.type = 0x11, d.b5c = 2, d.textured = true, d.w60 = 0x20;
    m = CreateMaterial(d);
    CHECK(m.shaders.Get(0, 0) && m.shaders.Get(0, 0)->flags == 0x4201 && m.shaders.Get(0, 0)->ps == 5);
    // the factory: group 0 sorted by pixel / vertex shader (the sort key's shader byte), the others in order
    CHECK(FindXbShader(0x4200) && FindXbShader(0x4200)->index == 0 && FindXbShader(0x3)->index == 3);
    CHECK(FindXbShader(0x1000102) && FindXbShader(0x1000102)->index == 0 && !FindXbShader(0x3002108));
}

static void Sort() {
    uint32_t seed = 12345;
    for (int n : {0, 1, 2, 5, 6, 7, 31, 200}) {
        std::vector<uint32_t> keys(static_cast<size_t>(n));
        std::vector<int> order(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            seed = seed * 1103515245u + 12345u;
            keys[size_t(i)] = (seed >> 16) % 17;  // many equal keys
            order[size_t(i)] = i;
        }
        const std::vector<uint32_t> orig = keys;
        BucketSort(keys, order);
        for (int i = 1; i < n; ++i) CHECK(keys[size_t(i - 1)] <= keys[size_t(i)]);
        for (int i = 0; i < n; ++i) CHECK(orig[size_t(order[size_t(i)])] == keys[size_t(i)]);
    }
    // insertion sort alone (<= 5 items) is stable
    std::vector<uint32_t> k = {3, 1, 3, 1, 2};
    std::vector<int> o = {0, 1, 2, 3, 4};
    BucketSort(k, o);
    CHECK((o == std::vector<int>{1, 3, 4, 0, 2}));
}

static void Lights() {
    LightManager lm;
    Light sun, pt;
    sun.SetDirectional({0, -2, 0}, {0.5f, 0.25f, 2.0f});
    CHECK(sun.direction.y == -1.0f && sun.colour.z == 1.0f);
    pt.SetOmni({10, 0, 0}, {1, 1, 1}, 0, 2, 0);
    lm.directional.push_back(&sun);
    lm.omni.push_back(&pt);
    lm.flags |= LightManager::kManual;
    lm.SetAmbient({0.1f, 0.2f, 0.3f});
    lm.Select(&sun);
    lm.Select(&pt);
    lm.Choose({0, 0, 0});
    CHECK(lm.DirectionalCount() == 1 && lm.PointCount() == 1);
    LightRows rows;
    Mat4 world;  // a translation by (1, 2, 3)
    world.m[3][0] = 1, world.m[3][1] = 2, world.m[3][2] = 3;
    lm.Upload(world, &rows);
    CHECK(rows.ambient.x == 0.1f && rows.ambient.z == 0.3f && !rows.unlit);
    CHECK(rows.dirColour[0][0] == 0.5f && rows.dirColour[0][2] == 1.0f && rows.dirColour[1][0] == 0.0f);
    CHECK(rows.dirCount == 1 && rows.pointCount == 1);
    CHECK(rows.c1[0] == 2.0f);                                          // c1 of point light 0
    CHECK(near(rows.dirY[0], 1.0f, 1e-6f));                              // -direction y, model space
    CHECK(near(rows.pointX[0], 9.0f, 1e-5f) && near(rows.pointY[0], -2.0f, 1e-5f));  // point in model space
    // nothing uploads without the dirty flag; unlit sets only the unlit flag
    rows.dirCount = 7;
    lm.Upload(world, &rows);
    CHECK(rows.dirCount == 7);
    lm.flags |= LightManager::kUnlit | LightManager::kDirty;
    lm.Upload(world, &rows);
    CHECK(rows.unlit && rows.dirCount == 7 && rows.ambient.x == 0.1f);
}

// LAYER::SetRenderBlendState / LAYER::Render (the register path the PS2 importer decodes) against the native pass
// states the scene uses
static void PassStates() {
    using namespace fsw::render;
    CHECK(AlphaFromFloat(1.0f) == 0x7f && AlphaFromFloat(0.0f) == 0 && AlphaFromFloat(0.5f) == 0x3f);
    for (float aref : {0.0f, 10.0f / 255.0f, 200.0f / 255.0f}) {
        for (int type = 0; type <= 0x13; ++type) {
            MMI::LAYER layer;
            layer.alphaRef = aref;
            layer.fix = 1.0f;
            const MMI::BlendRegs br = MMI::SetRenderBlendState(layer, type, 2);
            const fsw::scene::PassBlend pb = BlendTypeState(type, aref, 1.0f, true);
            CHECK(pb.known == br.set);
            if (!br.set) continue;
            BlendDesc want = TranslateBlend(fsw::gs::Alpha::decode(br.alpha), true);
            CHECK(pb.blend == want);
            const AlphaTestDesc at = TranslateAlphaTest(fsw::gs::Test::decode(br.test));
            CHECK(pb.alphaTest == at.test && pb.alphaFail == at.fail);
            CHECK(at.test == CompareOp::Always || pb.alphaRef == at.ref);
            CHECK(pb.depthTest == DepthCompare(fsw::gs::Test::decode(br.test)));
            if (!(pb.blend == want) || pb.alphaTest != at.test || pb.depthTest != DepthCompare(fsw::gs::Test::decode(br.test)))
                std::fprintf(stderr, "  blend type %d (aref %g) differs\n", type, double(aref));
        }
    }
    // LayerTexture against LAYER::Render's TEX0 / TEX1 / CLAMP
    static const uint8_t clut[0x400] = {};
    for (int mips : {1, 3})
        for (int filter = 0; filter <= 5; ++filter)
            for (uint16_t flags : {uint16_t(0x106), uint16_t(0x906), uint16_t(0x306), uint16_t(0x8b16), uint16_t(0x186),
                                   uint16_t(0x100)}) {
                MMI::TEXTURE t;
                t.type = MMI::TT_T8;
                t.width = t.height = 64;
                t.mips = uint8_t(mips);
                t.blocks = 64;
                t.clut = clut;
                MMI::FillPS2Fields(t);
                MMI::LAYER ly;
                ly.texture = &t;
                ly.textureCount = 1;
                ly.filter = uint8_t(filter);
                ly.l = 1;
                ly.k = -24;
                ly.flags = flags;
                const MMI::LayerRegs lr = MMI::LayerRender(ly, 0);
                DrawState s;
                fsw::scene::TextureSampling ts;
                ts.levels = mips, ts.filter = filter, ts.l = 1, ts.k = -24;
                LayerTexture(ts, flags, &s);
                const fsw::gs::Tex0 t0 = fsw::gs::Tex0::decode(lr.tex0);
                const fsw::gs::Tex1 t1 = fsw::gs::Tex1::decode(lr.tex1);
                const bool same = s.texFunc == TranslateTexFunc(t0) && s.texAlpha == t0.tcc &&
                                  s.sampler == TranslateSampler(t1, fsw::gs::Clamp::decode(lr.clamp)) &&
                                  s.lod == TranslateLod(t1, mips);
                CHECK(same);
                if (!same) std::fprintf(stderr, "  layer texture mips %d filter %d flags 0x%x differs\n", mips, filter, flags);
            }
}

// --- the native mesh path against the original's programs ----------------------------------------------------------
static void PutW(std::vector<uint8_t>& b, uint32_t w) {
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(w >> (8 * i)));
}
static void PutF(std::vector<uint8_t>& b, float f) {
    uint32_t w;
    std::memcpy(&w, &f, 4);
    PutW(b, w);
}

// A static "PDMA" record: two batches (a 6-vertex strip with a restart and integer positions; a 4-vertex strip with
// float positions, one colour, sign -1), the codes as the original's records have them
static std::vector<uint8_t> SyntheticRecord() {
    std::vector<uint8_t> c;  // the codes after the packet's tag qword
    // batch 1: header V4-32 (flags 4 = fixed UVs, 6 vertices, many colours, sign 1), scale / offset V4-32
    PutW(c, 0x01000104);                     // STCYCL 4, 1
    PutW(c, 0x6c018000);                     // V4-32 header -> 0
    PutW(c, 4), PutW(c, 6), PutW(c, 0), PutW(c, 1);
    PutW(c, 0x01000101);                     // STCYCL 1, 1
    PutW(c, 0x6c028001);                     // V4-32 x2 -> 1: scale, offset
    PutF(c, 0.01f), PutF(c, 0.02f), PutF(c, 0.015f), PutF(c, 0);
    PutF(c, -0.5f), PutF(c, 1.0f), PutF(c, 4.0f), PutF(c, 0);
    PutW(c, 0x01000104);                     // STCYCL 4, 1
    PutW(c, 0x69068003);                     // V3-16 signed x6 -> 3: positions
    const int16_t pos[6][3] = {{0, 0, 0}, {50, 0, 10}, {0, 50, 20}, {60, 55, -30}, {10, 90, 5}, {70, 100, 0}};
    for (auto& p : pos)
        for (int16_t v : p) c.push_back(uint8_t(v)), c.push_back(uint8_t(uint16_t(v) >> 8));
    while (c.size() % 4) c.push_back(0);
    PutW(c, 0x6f068004);                     // V4-5 x6 -> 4: normals (vertex 3: restart)
    const uint16_t nrm[6] = {0x7fff & (15 | 15 << 5 | 31 << 10), 20 | 3 << 5 | 25 << 10, 31 | 15 << 5 | 15 << 10,
                             0x8000 | 15 | 31 << 5 | 15 << 10, 15 | 15 << 5 | 31 << 10, 5 | 10 << 5 | 30 << 10};
    for (uint16_t n : nrm) c.push_back(uint8_t(n)), c.push_back(uint8_t(n >> 8));
    while (c.size() % 4) c.push_back(0);
    PutW(c, 0x6e06c005);                     // V4-8 USN x6 -> 5: colours
    for (int k = 0; k < 6; ++k) c.push_back(uint8_t(40 + 30 * k)), c.push_back(uint8_t(200 - 20 * k)), c.push_back(0x80), c.push_back(uint8_t(0x60 + k));
    PutW(c, 0x6d068006);                     // V4-16 signed x6 -> 6: UVs (12-bit fixed point; lightmap 15-bit)
    for (int k = 0; k < 6; ++k)
        for (int16_t v : {int16_t(k * 700), int16_t(4096 - k * 300), int16_t(k * 3000), int16_t(16000 - k * 1000)})
            c.push_back(uint8_t(v)), c.push_back(uint8_t(uint16_t(v) >> 8));
    PutW(c, 0x17000000);                     // MSCNT
    // batch 2: float positions, one colour, sign -1, float UVs
    PutW(c, 0x6c018000);
    PutW(c, 2), PutW(c, 4), PutW(c, 1), PutW(c, uint32_t(-1));
    PutW(c, 0x68048003);                     // V3-32 x4 -> 3
    const float fp[4][3] = {{0, 0, 0}, {0, 1, 0.2f}, {1, 0, -0.1f}, {1, 1, 0.3f}};
    for (auto& p : fp)
        for (float v : p) PutF(c, v);
    PutW(c, 0x6f048004);
    for (uint16_t n : {uint16_t(15 | 15 << 5 | 31 << 10), uint16_t(15 | 31 << 5 | 15 << 10), uint16_t(31 | 15 << 5 | 15 << 10),
                       uint16_t(15 | 15 << 5 | 0 << 10)})
        c.push_back(uint8_t(n)), c.push_back(uint8_t(n >> 8));
    PutW(c, 0x6e01c005);                     // the one colour (vertex 0's)
    c.push_back(0x70), c.push_back(0x30), c.push_back(0x10), c.push_back(0x80);
    PutW(c, 0x6c048006);                     // V4-32 float UVs
    for (int k = 0; k < 4; ++k) PutF(c, 0.25f * float(k)), PutF(c, 1.0f - 0.2f * float(k)), PutF(c, 0.5f), PutF(c, 0.125f * float(k));
    PutW(c, 0x14000000);                     // MSCAL
    while (c.size() % 16) PutW(c, 0);
    std::vector<uint8_t> rec(16, 0);
    std::memcpy(rec.data(), "PDMA", 4);
    PutW(rec, 0x30000000u | uint32_t(c.size() / 16));  // the packet's own tag qword
    PutW(rec, 0), PutW(rec, 0), PutW(rec, 0);
    rec.insert(rec.end(), c.begin(), c.end());
    return rec;
}

static void MeshPath() {
    using namespace fsw::render;
    const std::vector<uint8_t> rec = SyntheticRecord();
    MeshGeometry g;
    MeshColours col;
    std::string err;
    fsw::import::ps2::MeshRecordStats st;
    CHECK(fsw::import::ps2::DecodeStaticRecord(rec.data(), rec.size(), false, nullptr, 0, &g, &col, &err, &st));
    CHECK(err.empty() && st.batches == 2 && st.vertices == 10 && g.vertices.size() == 10 && col.rgba.size() == 10);
    CHECK(st.staleReads == 0 && st.staleUvReads == 0 && st.colourOutOfRange == 0);
    // batch 1: vertex 3 restarts -> triangles end at 2, 4, 5; batch 2 at 2, 3
    CHECK(st.triangles == 5 && g.indices.size() == 15 && g.runs.size() == 2 && g.runs[0].culled && g.runs[1].first == 9);
    CHECK((g.vertices[7].flags & kVertexUniformColour) && col.rgba[7] == col.rgba[6] && col.rgba[6] == 0x80103070u);
    CHECK(near(g.vertices[1].pos[0], 50 * 0.01f - 0.5f, 1e-6f) && near(g.vertices[0].normal[2], 248 * 0.00806452f - 1, 1e-6f));
    CHECK(near(g.vertices[1].uv[0], 700.0f / 4096.0f, 1e-7f) && near(g.vertices[1].uvLightmap[0], 3000.0f / 32768.0f, 1e-7f));
    // a truncated record fails cleanly
    MeshGeometry g2;
    MeshColours c2;
    CHECK(!fsw::import::ps2::DecodeStaticRecord(rec.data(), 40, false, nullptr, 0, &g2, &c2, &err) && !err.empty());

    // the parameters: the m1_500 camera looking at the record from 5 units, lights in model space
    ViewportState vp;
    ZeroCameraView cam;
    cam.proj.m[2][0] = 1.19175363f, cam.proj.m[1][1] = 1.589f, cam.proj.m[0][0] = 0;
    cam.view.m[3][0] = 5.0f;
    XbSetCamera(&vp, cam);
    MeshUniforms base{};
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) base.proj[r][k] = vp.proj.m[r][k], base.modelView[r][k] = vp.view.m[r][k];
    base.modelView[0][3] = base.modelView[1][3] = base.modelView[2][3] = 0;
    base.frame[0] = 2048 - 320, base.frame[1] = 2048 - 224, base.frame[2] = -20.0f, base.frame[3] = 300.0f;
    const float ambient[4] = {0.2f, 0.25f, 0.3f, 0};
    std::memcpy(base.ambient, ambient, 16);
    for (int i = 0; i < 4; ++i) {
        const float dc[4] = {0.3f + 0.1f * float(i), 0.4f, 0.5f - 0.1f * float(i), 0}, pc[4] = {0.6f, 0.5f * float(i), 0.7f, 0};
        std::memcpy(base.dirColour[i], dc, 16), std::memcpy(base.pointColour[i], pc, 16);
        base.atten[0][i] = 0.5f, base.atten[1][i] = 0.1f * float(i + 1), base.atten[2][i] = 0.02f;
        base.dirAxis[0][i] = 0.6f, base.dirAxis[1][i] = i & 1 ? -0.8f : 0.8f, base.dirAxis[2][i] = 0.0f;
        base.pointAxis[0][i] = 1.0f + float(i), base.pointAxis[1][i] = -1.0f, base.pointAxis[2][i] = 2.0f - float(i);
    }
    const float mat[4] = {0.9f, 1.0f, 0.75f, 1.0f};
    std::memcpy(base.material, mat, 16);
    const float tm[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}}, tm2[3][4] = {{0.5f, 0, 0, 0}, {0, 2, 0, 0}, {0.25f, 0.125f, 0, 1}};
    std::memcpy(base.texMatrix, tm, sizeof tm), std::memcpy(base.texMatrix2, tm2, sizeof tm2);
    auto feed = [&](MMI::Vif1& v, std::string* e) {
        return fsw::testref::FeedStaticRecord(v, rec.data(), rec.size(), false, nullptr, 0, e);
    };
    int cases = 0, failed = 0, drawn = 0, culled = 0, ambiguous = 0;
    for (int program : {kMeshLit, kMeshDual, kMeshLightmap})
        for (int layers : {1, 2}) {
            if (program != kMeshDual && layers == 2) continue;
            for (int light = 0; light < 5; ++light)   // unlit, ambient only, directional, one point, four points
                for (int combine = 0; combine < 3; ++combine)  // normal, light only, additive
                    for (CullMode cull : {CullMode::Back, CullMode::None, CullMode::Front})
                        for (bool fog : {false, true}) {
                            MeshUniforms u = base;
                            u.mode[0] = program;
                            int fl = fog ? kMeshFog : 0;
                            if (light == 0) fl |= kMeshUnlit;
                            if (combine == 1) fl |= kMeshLightOnly;
                            if (combine == 2) fl |= kMeshAdditive;
                            u.mode[2] = fl;
                            u.lights[0] = light == 2 ? 2 : light >= 3 ? 1 : 0;
                            u.lights[1] = light == 3 ? 1 : light == 4 ? 4 : 0;
                            const fsw::testref::MeshCompare r =
                                fsw::testref::CompareMesh(g, col, u, layers, cull, nullptr, feed);
                            ++cases;
                            drawn += r.triangles, culled += r.culled, ambiguous += r.ambiguousFacing;
                            if (!r.ok() || r.vertices != 10) {
                                if (failed++ < 6)
                                    std::fprintf(stderr,
                                                 "  program %d layers %d light %d combine %d cull %d fog %d: %s%s (colour %d "
                                                 "max %d, clip %d max %g, uv %d max %g, fog %d, triangles %d)\n",
                                                 program, layers, light, combine, int(cull), int(fog), r.error.c_str(),
                                                 r.firstMismatch.c_str(), r.colourMismatches, r.maxColourError,
                                                 r.clipMismatches, double(r.maxClipError), r.uvMismatches,
                                                 double(r.maxUvError), r.fogMismatches, r.triangleMismatches);
                            }
                        }
        }
    std::printf("scene_tests: %d mesh shading cases against the reference programs, %d differ (%d triangles drawn, %d "
                "culled, %d of unclear facing)\n", cases, failed, drawn, culled, ambiguous);
    CHECK(failed == 0 && culled > 0 && drawn > culled && ambiguous == 0);
}

// ZeroObject::ReplaceTexture: only the given object's tree changes; a shared mesh / material is copied first
static void ReplaceTextureTest() {
    using namespace fsw::scene;
    Scene sc;
    sc.surfaceNames = {0x111u, 0x222u, 0x333u};  // 0x222 = "skin", 2 = the head's surface
    SceneMaterial skin, other;
    skin.surfaceCount = 1, skin.surfaces[0] = 1;
    other.surfaceCount = 1, other.surfaces[0] = 0;
    sc.materials = {skin, other};
    Mesh m;
    m.prims.resize(2);
    m.prims[0].material = 0, m.prims[1].material = 1;
    sc.meshes = {m};
    sc.nodes.resize(3);
    for (Node& n : sc.nodes) n.mesh = 0;  // node 0 with child 1; node 2 another object sharing the mesh
    sc.nodes[0].child = 1, sc.nodes[1].parent = 0;
    CHECK(sc.MeshHasTexture(0, 0x222u) && !sc.MeshHasTexture(0, 0x444u));
    sc.ReplaceTexture(0, 0x222u, 2);
    const auto surf = [&](int node, int prim) {
        return sc.materials[size_t(sc.meshes[size_t(sc.nodes[size_t(node)].mesh)].prims[size_t(prim)].material)].surfaces[0];
    };
    CHECK(surf(0, 0) == 2 && surf(1, 0) == 2 && surf(2, 0) == 1);  // the other object keeps its skin
    CHECK(surf(0, 1) == 0 && sc.nodes[2].mesh == 0 && sc.nodes[0].mesh != 0 && sc.nodes[1].mesh != 0);
    CHECK(sc.materials[0].surfaces[0] == 1);  // the shared material untouched
    const size_t meshes = sc.meshes.size(), mats = sc.materials.size();
    sc.ReplaceTexture(0, 0x222u, 2);  // nothing named "skin" left: no more copies
    CHECK(sc.meshes.size() == meshes && sc.materials.size() == mats);
}

static void PictureEffects() {
    using namespace fsw::render;
    Scene sc;
    sc.shadows = false;
    DisplayList list;
    const auto& effects = list.effects();
    size_t beforeEffects = 0;
    sc.drawEffects = [&](DisplayList& draws, RenderStats*) { beforeEffects = draws.effects().size(); };
    auto frame = [&] {
        list.clear();
        beforeEffects = size_t(-1);
        sc.Render(list, FrameLayout{}, nullptr);
    };

    // PC Render_Xbox includes the effects manager's draws in the bloom input.
    frame();
    CHECK(beforeEffects == 0 && effects.size() == 1 && effects[0].passes.front().mode == FxMode::BloomMask);
    sc.renderFlags &= ~0x200u;
    frame();
    CHECK(effects.empty());
    sc.renderFlags |= 0x200u;
    sc.bloomEnabled = false;
    frame();
    CHECK(effects.empty());

    // PAL applies depth blur before the effects manager even with bloom disabled.
    sc.ps2Picture = true;
    frame();
    CHECK(beforeEffects == 1 && effects.size() == 1 && effects[0].effect == FsEffect::Blur);
    sc.bloomEnabled = true;
    frame();
    CHECK(beforeEffects == 2 && effects.size() == 2 && effects[0].effect == FsEffect::Bloom &&
          effects[1].effect == FsEffect::Blur);
}

static void ImmediatePolygons() {
    using namespace fsw::render;
    Scene sc;
    MaterialDesc desc{};
    desc.type = 5;
    desc.b5c = 1;
    sc.materials.resize(1);
    sc.materials[0].m = CreateMaterial(desc);
    sc.materials[0].m.states.v[RS_FOG] = 1;
    sc.fog.linear[1] = 1;
    ZeroCameraView camera;
    camera.proj.m[2][0] = 1.2f;
    for (auto& row : camera.view.m) std::swap(row[0], row[2]);
    sc.SetCamera(camera);
    std::vector<ImmediateVertex> points(1031);
    for (size_t i = 0; i < points.size(); ++i) {
        auto& p = points[i];
        p.pos = {float(i % 7), float(i % 19), float(i + 1)};
        p.colour = 0x80403020u + uint32_t(i) * 0x01020305u;
        p.u = float(i);
        p.v = -float(i);
    }
    // Compare uneven partitions, trailing vertices and shorter draws
    // reusing fogged scratch against independent triangle submissions.
    for (size_t width : {4, 3}) {
        for (size_t count : {points.size(), size_t(263), size_t(7)}) {
            DisplayList batch, reference;
            RenderStats stats;
            sc.fog.viewportFog = count == points.size();
            if (width == 4) sc.RenderQuadList(0, points.data(), count, batch, &stats);
            else sc.RenderTriList(0, points.data(), count, batch, &stats);
            for (size_t i = 0; i + width <= count; i += width) {
                sc.RenderTriList(0, &points[i], 3, reference, nullptr);
                if (width == 4) sc.RenderTriList(0, &points[i + 1], 3, reference, nullptr);
            }
            const auto& vertices = batch.vertices();
            CHECK(batch.draws().size() == 1 && stats.kicks == 1 && stats.triangles * 3 == vertices.size());
            CHECK(vertices.size() == reference.vertices().size());
            if (vertices.size() != reference.vertices().size()) continue;
            for (size_t i = 0; i < vertices.size(); ++i) {
                const auto& a = vertices[i];
                const auto& b = reference.vertices()[i];
                CHECK(a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w && a.fog == b.fog);
                CHECK(a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a);
                CHECK(a.s == b.s && a.t == b.t && a.q == b.q);
                if (count < points.size()) CHECK(a.fog == 0xff);
            }
        }
    }
}

static void FogLock() {
    // Render_Xbox's Commit(0x14, 1) writes g_FogEnable at once: the fog is on after a frame even with nothing drawn
    // (the savestates show g_FogEnable 1 at vsync), so the next frame's first RenderViewport makes the fog row
    using namespace fsw::scene;
    Scene sc;
    sc.shadows = false;
    CHECK(!sc.fog.enable);
    fsw::render::DisplayList list;
    fsw::render::FrameLayout layout;
    sc.Render(list, layout, nullptr);
    CHECK(sc.fog.enable);
}

// XBMaterial::GetRenderPriority 0x40c160: an item drawn with colour alpha below 255 (CHuman::Render's near-camera
// fade) leaves its material's bucket for bucket 7, drawn after the opaque buckets; a decal keeps its bucket, a
// shadow volume mesh goes to 2 and a bucket-6 material stays depth sorted whatever the alpha
static void FadedBucket() {
    using namespace fsw::scene;
    Scene sc;
    sc.cull = sc.shadows = false;
    sc.materials.resize(3);
    sc.materials[0].m.bucket = 1;                                // a skinned soldier's material
    sc.materials[1].m.bucket = 4, sc.materials[1].m.b8 = 2;      // decal
    sc.materials[2].m.bucket = 6;                                // depth-sorted alpha material
    const int mats[4] = {0, 1, 2, 0};
    sc.meshes.resize(4);
    sc.nodes.resize(4);
    for (int i = 0; i < 4; ++i) {
        sc.meshes[size_t(i)].prims.resize(1);
        sc.meshes[size_t(i)].prims[0].material = mats[i];
        sc.nodes[size_t(i)].mesh = i;
        sc.AddObject(i);
    }
    sc.meshes[3].flags = 1;  // shadow volume
    for (uint32_t colour : {0x33ffffffu, 0xffffffffu}) {
        for (auto& o : sc.objects) o.colour = colour;
        RenderStats st;
        fsw::render::DisplayList list;
        sc.Render(list, {}, &st);
        const bool faded = colour >> 24 != 0xff;
        CHECK(st.perBucket[7] == (faded ? 1 : 0) && st.perBucket[1] == (faded ? 0 : 1));
        CHECK(st.perBucket[4] == 1 && st.perBucket[6] == 1 && st.perBucket[2] == 1);
    }
}

// PAL landing3 camera planes, ZeroSphere::VisibilityTestLow 0x426d88. Rotating the long
// axis into the horizontal plane puts the same object across the edge of the frustum.
static void ObjectVisibility() {
    Scene scene;
    ZeroCameraView camera;
    camera.nearZ = 0.1f;
    camera.proj.m[2][0] = 1.19175363f;
    camera.proj.m[1][1] = 1.58900487f;
    scene.SetCamera(camera);
    scene.farPlane = 240;
    scene.nodes.resize(1);
    scene.AddObject(0, 0);
    Node& node = scene.nodes[0];
    node.dims[0] = 0.2f, node.dims[1] = 3, node.dims[2] = 0.25f;
    node.radius = std::sqrt(9.1025f);
    auto visible = [&](float x, float y, float z) {
        node.local.m[3][0] = x, node.local.m[3][1] = y, node.local.m[3][2] = z;
        scene.SetLocal(0, node.local);
        fsw::render::DisplayList list;
        scene.Render(list, {}, nullptr, false);
        return scene.objects[0].visible;
    };
    CHECK(!visible(4, 0, 6) && !visible(4, 0, -6));
    CHECK(visible(2, 4, 0) && visible(2, -4, 0));
    CHECK(!visible(-0.3f, 0, 0) && !visible(240.3f, 0, 0));
    CHECK(visible(4, 0, 0) && visible(0, 0, 0));
    node.local.m[1][1] = node.local.m[2][2] = 0;
    node.local.m[1][2] = 1, node.local.m[2][1] = -1;
    CHECK(visible(4, 0, 6));
}

static void PaletteUpload() {
    using namespace fsw::render;
    using fsw::gxm::PaletteStream;
    MeshVertex v[3]{};
    for (unsigned i = 0; i < 3; ++i) {
        v[i].pos[2] = -3.5f + i;
        v[i].normal[0] = float(i);
        v[i].uv[3] = .37f;
        v[i].flags = (1u << 8) | (i << meshTransformShift) | kVertexUniformColour;
        v[i].bones[0] = 255 - i;
        v[i].weights[0] = 1;
    }
    const auto* src = reinterpret_cast<const uint8_t*>(v);
    CHECK(PaletteStream::accepts(src, 3));
    uint8_t packed[3 * PaletteStream::stride + 1]{};
    packed[sizeof packed - 1] = 0xa5;
    PaletteStream::write(packed, src, 3);
    CHECK(packed[sizeof packed - 1] == 0xa5);
    for (unsigned i = 0; i < 3; ++i) {
        const auto* dst = packed + i * PaletteStream::stride;
        CHECK(!std::memcmp(dst, &v[i], offsetof(MeshVertex, uvLightmap)));
        CHECK(!std::memcmp(dst + PaletteStream::flags, &v[i].flags, sizeof v[i].flags));
        CHECK(!std::memcmp(dst + PaletteStream::bones, v[i].bones, sizeof v[i].bones));
        CHECK(!dst[PaletteStream::flags + 2] && !dst[PaletteStream::flags + 3]);
    }
    v[2].uvLightmap[1] = .125f;
    CHECK(!PaletteStream::accepts(src, 3));
    v[2].uvLightmap[1] = 0;
    for (auto flags : {0u, 0x200u, 0x300u, 0x10100u}) {
        v[1].flags = flags;
        CHECK(!PaletteStream::accepts(src, 3));
    }
}

// One visible root spans the view and has a rigid piece outside its
// right edge. Clipping is a draw decision, after one-use light selection.
static void RigidVisibility() {
    using namespace fsw::render;
    const bool saved = clipRigidMeshes;
    clipRigidMeshes = true;
    Scene sc;
    ZeroCameraView camera;
    camera.proj.m[0][0] = 0;
    camera.proj.m[2][0] = 1;
    camera.zoomX = 1;
    sc.SetCamera(camera);
    sc.bloomEnabled = sc.shadows = false;
    sc.materials.resize(1);
    sc.materials[0].m.bucket = 0;
    sc.meshes.resize(1);
    auto geo = std::make_shared<MeshGeometry>();
    geo->vertices.resize(2);
    geo->vertices[0].pos[2] = 12;
    geo->vertices[1].pos[2] = 13;
    auto& p = sc.meshes[0].prims.emplace_back();
    p.material = 0;
    p.geometry = geo;
    p.kind = PrimitiveKind::Static;
    p.lighting = 4;
    sc.nodes.resize(1);
    auto& node = sc.nodes[0];
    node.mesh = 0;
    node.dims[2] = 20;
    node.local.m[3][0] = 10;
    sc.AddObject(0);
    sc.TrackPrimitiveLights();
    auto count = [&](float extend) {
        DisplayList list;
        RenderStats st;
        FrameLayout layout;
        layout.hExtend = extend;
        sc.Render(list, layout, &st);
        CHECK(sc.objects[0].visible);
        return st.perBucket[sc.materials[0].m.bucket] + st.perBucket[2];
    };
    CHECK(count(1) == 0 && p.lighting == 1);
    CHECK(count(1.5f) == 1);
    Mat4 m = node.local;
    m.m[3][2] = -2.5f;
    sc.SetLocal(0, m);
    CHECK(count(1) == 1);  // straddling the edge
    // Inside a draw occluder. The root remains visible and consumes
    // its single-use light override even when no draw is submitted.
    auto& hidden = sc.drawOccluders.emplace_back();
    hidden.planes[0] = {{-1, 0, 0}, -5};
    hidden.count = 1;
    sc.SetPrimitiveLight(0, 0, 4);
    CHECK(count(1) == 0 && p.lighting == 1);
    // A pending light forces the ordered walk. Split the subsequent
    // tests across both halves, keeping callbacks and visible roots.
    const bool savedParallel = parallelDrawOcclusion;
    parallelDrawOcclusion = true;
    int callbacks = 0;
    sc.preSubmit = [&] { sc.SubmitCallback(0, 0, [&](DisplayList&, RenderStats*) { ++callbacks; }); };
    for (int i = 0; i < 4; ++i) sc.AddObject(0);
    sc.SetPrimitiveLight(0, 0, 4);
    CHECK(count(1) == 1 && p.lighting == 1 && callbacks == 1);
    hidden.planes[0].distance = -20;
    sc.SetPrimitiveLight(0, 0, 4);
    CHECK(count(1) == 6 && p.lighting == 1 && callbacks == 2);
    hidden.planes[0].distance = -5;
    sc.objects.resize(1);
    sc.preSubmit = {};
    parallelDrawOcclusion = savedParallel;
    for (int sorted : {4, 6, 7, 8}) {
        sc.materials[0].m.bucket = sorted;
        CHECK(count(1) == 1);
    }
    sc.materials[0].m.bucket = 0;
    p.descFlags = 1;
    CHECK(count(1) == 1);
    p.descFlags = 0;
    sc.meshes[0].flags = 1;
    CHECK(count(1) == 1);
    sc.meshes[0].flags = 0;
    geo->dynamic = true;
    CHECK(count(1) == 1);
    geo->dynamic = false;
    sc.drawOccluders.clear();
    CHECK(count(1) == 1);
    m.m[3][2] = 0;
    sc.SetLocal(0, m);
    sc.meshes[0].flags = 1;
    CHECK(count(1) == 1);  // extrusion may reach into the view
    sc.meshes[0].flags = 0;
    p.kind = PrimitiveKind::Skinned;
    CHECK(count(1) == 1);
    // A palette draw with two differently placed pieces. The first
    // piece misses. A dirty second piece brings the whole draw back.
    sc.meshes[0].palette = true;
    sc.meshes[0].skin = true;
    sc.meshes[0].bind.resize(2);
    sc.nodes.resize(3);
    sc.nodes[0].bones = {1, 2};
    sc.nodes[1].parent = sc.nodes[2].parent = 0;
    geo->skinned = true;
    geo->vertices[0].flags = geo->vertices[1].flags = 1 << 8;
    geo->vertices[1].bones[0] = 1;
    geo->indices = {0, 0, 0, 1, 1, 1};
    geo->measureParts(2);
    CHECK(geo->parts.size() == 2 && count(1) == 0);
    Mat4 part;
    part.m[3][2] = -10;
    sc.SetLocal(2, part);
    CHECK(count(1) == 1);
    sc.nodes[2].flags |= 2;
    CHECK(count(1) == 0);
    sc.nodes[2].flags &= ~2u;
    sc.nodes[0].skinMatrices.resize(2);
    CHECK(count(1) == 1);
    sc.nodes[0].skinMatrices.clear();
    geo->indices[2] = 1;
    geo->measureParts(2);
    CHECK(geo->parts.empty() && count(1) == 1);
    sc.meshes[0].skin = sc.meshes[0].palette = geo->skinned = false;
    geo->indices.clear();
    p.kind = PrimitiveKind::Static;
    geo->dynamic = true;
    CHECK(count(1) == 1);
    geo->dynamic = false;
    clipRigidMeshes = false;
    CHECK(count(1) == 1);
    clipRigidMeshes = saved;
}

// All bands share both the leaf and its dirty parent. Visibility must be
// final before lighting, including while a previous submission owns lane 1.
static void SharedRootVisibility() {
    Scene scene;
    scene.SetCamera({});
    scene.nodes.resize(2);
    scene.nodes[0].child = 1;
    scene.nodes[1].parent = 0;
    for (int i = 0; i < 397; ++i) {
        scene.AddObject(i % 11 == 0 ? -1 : 1);
        scene.objects.back().active = i % 5 != 0;
        scene.objects.back().alwaysVisible = i % 7 == 0;
    }
    fsw::render::DisplayList list;
    auto& worker = fsw::render::helpers()[0];
    for (int frame = 0; frame < 4; ++frame) {
        if (frame == 2) worker.start([](void*) {}, nullptr);
        Mat4 m;
        m.m[3][0] = frame % 2 ? -4.f : 4.f;
        scene.SetLocal(0, m);
        int seen = 0;
        scene.updateLighting = [&] {
            for (const auto& o : scene.objects) {
                const bool expected = o.active && o.node >= 0 && (o.alwaysVisible || frame % 2 == 0);
                CHECK(o.visible == expected);
                seen += expected;
            }
        };
        RenderStats stats;
        scene.Render(list, {}, &stats, false);
        CHECK(stats.objects == 397 && stats.visibleObjects == seen);
    }
    worker.wait();
}

// Compare the staged test to all six original plane projections, including
// nonuniform scales, rotated cameras, asymmetric boxes and contact at a plane.
static void BoxPlaneOrder() {
    Scene sc;
    sc.farPlane = 240;
    ZeroCameraView cam;
    cam.proj.m[2][0] = 1.19175363f;
    cam.proj.m[1][1] = 1.58900487f;
    cam.nearZ = 0.125f;
    cam.proj.m[0][0] = 0;
    auto check = [&](const Mat4& world, Vec3 half) {
        const auto v = Mul(world, cam.view);
        auto outside = [&](Vec3 n, float d) {
            const float extent = half.x * std::fabs(Dot(v.Row(0), n)) +
                                 half.y * std::fabs(Dot(v.Row(1), n)) +
                                 half.z * std::fabs(Dot(v.Row(2), n));
            return Dot(v.Translation(), n) + d + extent < 0;
        };
        const float h = cam.proj.m[2][0], y = cam.proj.m[1][1];
        const bool visible = !outside({1, 0, 0}, -cam.nearZ) && !outside({-1, 0, 0}, sc.farPlane) &&
                             !outside({1, 0, h}, 0) && !outside({1, 0, -h}, 0) &&
                             !outside({1, y, 0}, 0) && !outside({1, -y, 0}, 0);
        CHECK(sc.BoxVisible(world, half) == visible);
    };
    sc.SetCamera(cam);
    Mat4 world;
    for (float x : {cam.nearZ, sc.farPlane, cam.nearZ - 0.25f, sc.farPlane + 0.25f}) {
        world.m[3][0] = x;
        check(world, {});
        check(world, {0.25f, 1, 1});
    }
    uint32_t seed = 5;
    auto sample = [&] {
        seed = 1664525u * seed + 1013904223u;
        return float(seed >> 8) / 8388608.0f - 1.0f;
    };
    for (int i = 0; i < 4096; ++i) {
        const float a = sample() * 3.14f;
        cam.view.m[0][0] = cam.view.m[2][2] = std::cos(a);
        cam.view.m[0][2] = std::sin(a);
        cam.view.m[2][0] = -cam.view.m[0][2];
        for (int k = 0; k < 3; ++k) {
            cam.view.m[3][k] = sample() * 20;
            for (int j = 0; j < 3; ++j) world.m[j][k] = sample() * 2;
            world.m[3][k] = sample() * 250;
        }
        sc.SetCamera(cam);
        check(world, {std::fabs(sample()) * 10, std::fabs(sample()) * 15, std::fabs(sample()) * 30});
    }
}

static void BoxVisibility() {
    using namespace fsw::scene;
    Scene scene;
    ZeroCameraView camera;
    camera.nearZ = 0.1f;
    camera.proj.m[2][0] = camera.proj.m[1][1] = 1.0f;
    scene.SetCamera(camera);
    const Vec3 halfExtent{0.2f, 3.0f, 0.25f};
    CHECK(scene.SphereVisible({4, 0, 6}, 3.0f));
    scene.farPlane = 10;
    CHECK(scene.BoundVisible({8, 0, 6}, 1));
    CHECK(!scene.BoundVisible({8, 0, 7}, 1));
    CHECK(scene.SphereVisible({8, 0, 7}, 1));
    CHECK(!scene.BoundVisible({8, 0, 0}, 0));
    CHECK(scene.BoundVisible({-1, 0, 0}, 1));
    CHECK(!scene.SphereVisible({-1, 0, 0}, 1));
    CHECK(!scene.BoundVisible({2, 4, 0}, 1));
    CHECK(!scene.AxisAlignedBoxVisible({4, 0, 6}, halfExtent));
    CHECK(scene.AxisAlignedBoxVisible({4, 0, 4.2f}, halfExtent));
    CHECK(!scene.AxisAlignedBoxVisible({-0.3f, 0, 0}, halfExtent));
}

// RenderAll's order: the culling, then the lighting hook (it sees `visible` and sets the sets), then the submission;
// ZeroVideo::Submit takes a primitive's own set (3 and above) once and sets it back to 1
static void LightingHook() {
    using namespace fsw::scene;
    Scene sc;
    sc.shadows = false;
    sc.cull = false;
    sc.materials.resize(1);
    Mesh m;
    m.prims.resize(1);
    m.prims[0].material = 0, m.prims[0].lighting = 7;
    sc.meshes = {m};
    sc.nodes.resize(1);
    sc.nodes[0].mesh = 0;
    sc.AddObject(0, 0);
    sc.lightingSets.resize(0x200);
    bool sawVisible = false;
    sc.updateLighting = [&] {
        sawVisible = sc.objects[0].visible;
        sc.objects[0].lighting = 5;
    };
    fsw::render::DisplayList list;
    fsw::render::FrameLayout layout;
    sc.Render(list, layout, nullptr);
    CHECK(sawVisible && sc.objects[0].lighting == 5 && sc.meshes[0].prims[0].lighting == 1);
    sawVisible = false;
    sc.meshes[0].prims[0].lighting = 7;
    bool prepared = false;
    sc.drawEffects = [&](auto&, auto*) { prepared = !sc.Drawing(); };
    sc.drawSky = [&](auto&, auto*) { CHECK(false); };
    fsw::render::DisplayList skipped;
    sc.Render(skipped, layout, nullptr, false);
    CHECK(prepared && sc.Drawing() && sawVisible && sc.meshes[0].prims[0].lighting == 1);
    CHECK(skipped.draws().empty() && skipped.effects().empty());
    CHECK(sc.pointAtten[0] == 0.0f && sc.pointAtten[1] == 2.0f && sc.pointAtten[2] == 0.0f);
}

// Skipped views must consume exactly the descriptors reached by a drawn view, including
// shared meshes, detail cross-fades and subtrees that the parent hides.
static void SkippedLighting() {
    using namespace fsw::scene;
    Scene sc;
    sc.cull = sc.shadows = sc.pcProps = false;
    sc.materials.resize(1);
    sc.meshes.resize(28);
    sc.nodes.resize(sc.meshes.size());
    for (size_t i = 0; i < sc.nodes.size(); ++i) {
        sc.nodes[i].mesh = int(i);
        auto& prims = sc.meshes[i].prims;
        prims.resize(3);
        prims[0].material = prims[1].material = 0;
        prims[2].material = 1;  // missing material
    }
    sc.nodes[0].child = 1;
    sc.nodes[1].sibling = 2;
    sc.nodes[2].distantOnly = true;
    sc.nodes[0].distantNode = 3;
    sc.nodes[0].detailAlpha = .5f;
    sc.nodes[4].distantNode = 5;
    sc.nodes[4].detailAlpha = 0;
    sc.nodes[6].flags = 2;
    sc.nodes[6].child = 7;
    sc.nodes[8].pcOnly = 1;
    for (int i = 0; i < 97; ++i) sc.AddObject(0);
    for (int i : {4, 6, 8, 9, 10}) sc.AddObject(i);
    sc.objects.back().active = false;
    sc.objects[sc.objects.size() - 2].drawn = false;
    fsw::render::DisplayList list;
    // Distinct meshes on both sides of the caller/helper split. Keep
    // the prior job outstanding until after the skipped view returns.
    const size_t extra = sc.objects.size();
    for (size_t i = 11; i < sc.meshes.size(); ++i) sc.AddObject(int(i));
    auto& worker = fsw::render::helpers()[0];
    for (int frame = 0; frame < 4; ++frame) {
        const bool draw = frame == 0;
        if (frame == 2) {
            worker.start([](void*) {}, nullptr);
            // The first skipped frame left reset pointers in every lane.
            // Hide one object so a stale lane would consume its light.
            sc.objects[extra + 1].active = false;  // mesh 12, lane 1 on three cores
        }
        const bool owned = worker.outstanding();
        for (auto& mesh : sc.meshes) {
            mesh.prims[0].lighting = 7;
            mesh.prims[1].lighting = 0;
            mesh.prims[2].lighting = 5;
        }
        sc.Render(list, {}, nullptr, draw);
        CHECK(worker.outstanding() == owned);
        if (owned) worker.wait();
        for (size_t i = 0; i < sc.meshes.size(); ++i) {
            const bool submitted = i == 0 || i == 1 || i == 3 || i == 5 || (i >= 11 && (i != 12 || frame < 2));
            const auto& prims = sc.meshes[i].prims;
            CHECK(prims[0].lighting == (submitted ? 1 : 7));
            CHECK(prims[1].lighting == (submitted ? 1 : 0));
            CHECK(prims[2].lighting == 5);
        }
    }
}

// Only mission scenes opt into tracking. Set 2 blocks a new dynamic
// light and must survive until a visible submission, as must sets >= 3.
static void TrackedLighting() {
    Scene sc;
    sc.cull = sc.shadows = false;
    sc.materials.resize(1);
    sc.meshes.resize(1);
    sc.nodes.resize(1);
    sc.nodes[0].mesh = 0;
    sc.AddObject(0);
    auto& initial = sc.meshes[0].prims;
    for (int set : {0, 1, 2, 8}) {
        auto& p = initial.emplace_back();
        p.material = 0;
        p.lighting = uint16_t(set);
    }
    sc.TrackPrimitiveLights();
    fsw::render::DisplayList list;
    auto skip = [&] { sc.Render(list, {}, nullptr, false); };
    sc.objects[0].drawn = false;
    skip();
    CHECK(initial[0].lighting == 1 && initial[1].lighting == 1);
    CHECK(initial[2].lighting == 2 && initial[3].lighting == 8);
    sc.objects[0].drawn = true;
    skip();
    CHECK(initial[2].lighting == 1 && initial[3].lighting == 1);
    skip();
    // A new light may arrive in the callback after the old one was
    // consumed. Do not lose it on a skipped frame or an inactive root.
    sc.updateLighting = [&] { sc.SetPrimitiveLight(0, 1, 9); };
    skip();
    CHECK(initial[1].lighting == 1);
    sc.objects[0].active = false;
    skip();
    sc.updateLighting = {};
    skip();
    CHECK(initial[1].lighting == 9);
    sc.meshes.push_back(sc.meshes[0]);  // ReplaceTexture clone
    sc.objects[0].active = true;
    sc.Render(list, {}, nullptr);
    CHECK(sc.meshes[0].prims[1].lighting == 1 && sc.meshes[1].prims[1].lighting == 9);
    sc.nodes[0].mesh = 1;
    skip();
    CHECK(sc.meshes[1].prims[1].lighting == 1);
    sc.updateLighting = [&] {
        sc.meshes.push_back(sc.meshes[1]);
        sc.nodes[0].mesh = 2;
        sc.SetPrimitiveLight(2, 3, 10);
    };
    skip();
    CHECK(sc.meshes[2].prims[3].lighting == 1);
    sc.updateLighting = {};
    sc.ClearNodes();
    sc.nodes.resize(1);
    sc.nodes[0].mesh = 0;
    sc.meshes[0].prims[2].lighting = 7;
    skip();
    CHECK(sc.meshes[0].prims[2].lighting == 1);
}

static void SceneUploads() {
    using namespace fsw::render;
    Scene scene;
    auto& store = Textures();
    const auto light = store.create(1, 1, {{0x80080000}});
    const auto shared = store.create(1, 1, {{22}});
    const auto movie = store.createDynamic(1, 1);
    const auto early = store.create(1, 1, {{33}});
    const auto hud = store.create(1, 1, {{44}});
    scene.lightmap.id = light;
    for (auto id : {TextureId(0), movie, early, shared, store.retain(shared)})
        scene.textures.emplace_back().id = id;
    store.uploaded(early);
    store.finishImport();
    std::vector<TextureId> ids;
    auto upload = [&](TextureId id) {
        CHECK(bool(store.get(id)->compact) == (id == light));
        ids.push_back(id);
        store.uploaded(id);
        return true;
    };
    PreloadTextures(scene, [&](TextureId id) {
        CHECK(id == light);
        return false;
    });
    CHECK(!store.get(light)->levels.empty() && !store.get(shared)->levels.empty());
    PreloadTextures(scene, upload);
    PreloadTextures(scene, upload);
    CHECK(ids == std::vector<TextureId>({light, shared}));
    CHECK(store.texels(movie) && !store.get(hud)->levels.empty());
    store.destroy(hud);
}

static void SurfaceLifetime() {
    auto& store = fsw::render::Textures();
    const auto surface = store.createDynamic(1, 1);
    const auto light = store.createDynamic(1, 1);
    {
        Scene sc;
        sc.textures.emplace_back().id = surface;
        sc.textures.resize(32);
        CHECK(store.get(surface));
        sc.lightmap.id = light;
        sc.lightmap = std::move(sc.textures.front());
        sc.textures.clear();
        CHECK(!store.get(light) && store.get(surface));
    }
    CHECK(!store.get(surface));
}

static void MeshIndices() {
    using namespace fsw::render;
    std::vector<MeshVertex> source(7);
    source[2].normal[1] = 1;
    source[2].pos[1] = 1;
    source[4].flags = kVertexUniformColour;
    source[5] = source[2];
    source[6].pos[0] = 23;  // Unreferenced, still contributes to bounds.
    const std::vector<uint32_t> indices{0, 1, 2, 5, 3, 4, 4, 0, 1};
    std::vector<uint32_t> rgba(source.size(), 0x10203040);
    rgba[3] = 0x10203041;
    auto vertices = source;
    auto colours = rgba;
    auto out = indices;
    CHECK(CompactMeshVertices(vertices, colours, out));
    CHECK(out == std::vector<uint32_t>({0, 0, 1, 1, 2, 3, 3, 0, 0}));
    CHECK(vertices.size() == 5 && colours.size() == 5 && vertices.back().pos[0] == 23);
    for (size_t i = 0; i < indices.size(); ++i) {
        CHECK(colours.at(out.at(i)) == rgba[indices[i]]);
        CHECK(!std::memcmp(&vertices.at(out.at(i)), &source[indices[i]], sizeof(MeshVertex)));
    }
    // A second instance changes which coincident vertices can be shared.
    vertices = source;
    colours = rgba;
    colours[1] = 0x20203041;
    out = indices;
    CHECK(CompactMeshVertices(vertices, colours, out));
    CHECK(out == std::vector<uint32_t>({0, 1, 2, 2, 3, 4, 4, 0, 1}));
    for (size_t i = 0; i < sizeof(MeshVertex); ++i) {
        vertices = source;
        reinterpret_cast<unsigned char*>(&vertices[1])[i] ^= 1;
        colours = rgba;
        out = indices;
        CHECK(CompactMeshVertices(vertices, colours, out));
        CHECK(out[0] != out[1]);
    }
    vertices = source;
    colours = rgba;
    out = indices;
    colours.pop_back();
    CHECK(!CompactMeshVertices(vertices, colours, out));
    colours = rgba;
    out.push_back(uint32_t(vertices.size()));
    CHECK(!CompactMeshVertices(vertices, colours, out));
    CHECK(vertices.size() == source.size() && colours == rgba && out[1] == 1);
    // The last one-based table entry must fit, or leave a wide mesh alone.
    for (unsigned size : {65535u, 65536u}) {
        vertices.assign(size, {});
        colours.resize(size);
        for (unsigned i = 0; i < size; ++i) colours[i] = i;
        colours[1] = colours[0];
        out = {0, 1, size - 1};
        CHECK(CompactMeshVertices(vertices, colours, out));
        CHECK(out[1] == (size == 65535 ? 0u : 1u) && out[2] + 1 == vertices.size());
    }
}

// The last short index is valid. A 64001st vertex, a skin, or an
// out-of-range index must leave the caller on the regular mesh path.
static void RigidUpload() {
    using namespace fsw::render;
    using fsw::gxm::RigidStream;
    MeshStore store;
    std::vector<MeshVertex> vertices(32000);
    vertices[3].pos[0] = -17;
    vertices[4].pos[1] = 6;
    vertices[10].pos[2] = -INFINITY;
    vertices.back().uv[2] = 0.5f;
    vertices.back().flags = kVertexUniformColour;
    const uint32_t ix[] = {32000, 31999, 7, 0, 11};
    const RigidMeshPart part{vertices, std::span(ix).subspan(1, 3)};
    CHECK(!store.createRigidBatch({}));
    CHECK(!store.createRigidBatch({{vertices, ix}}));
    CHECK(!store.createRigidBatch({part, part, {std::span(vertices).first(1), std::span(ix).subspan(3, 1)}}));
    vertices[0].flags = 0x100;
    CHECK(!store.createRigidBatch({part}));
    vertices[0].flags = 0;
    auto id = store.createRigidBatch({part, part});
    const auto* buffer = store.get(id);
    CHECK(buffer && buffer->parts.size() == 2 && buffer->vertices.empty() && buffer->indices.empty());
    if (!buffer) return;
    std::vector<uint8_t> bytes(64000 * RigidStream::stride + 1, 0x77);
    uint16_t indices[7]{0, 0, 0, 0, 0, 0, 0xffff};
    RigidStream stream(bytes.data());
    stream.batch(buffer->parts, indices);
    const uint16_t expected[] = {31999, 7, 0, 63999, 32007, 32000, 0xffff};
    CHECK(!std::memcmp(indices, expected, sizeof indices) && bytes.back() == 0x77);
    std::array<float, 4> extent;
    stream.writeExtent(extent);
    CHECK(extent[0] == 17 && extent[1] == 6 && extent[2] == INFINITY);
    for (unsigned i = 0; i < 64000; ++i) {
        auto v = vertices[i % 32000];
        v.flags |= (i / 32000) << meshTransformShift;
        CHECK(!std::memcmp(bytes.data() + i * RigidStream::stride, &v, RigidStream::stride));
    }
    const auto* source = reinterpret_cast<const uint8_t*>(vertices.data());
    CHECK(RigidStream::compact(source, vertices.size()));
    constexpr unsigned step = RigidStream::compactStride;
    static_assert(step == 44);
    std::vector<uint8_t> packed(64000 * step + 1, 0x77);
    RigidStream compact(packed.data(), step);
    compact.batch(buffer->parts, indices);
    CHECK(!std::memcmp(indices, expected, sizeof indices) && packed.back() == 0x77);
    compact.writeExtent(extent);
    CHECK(extent[0] == 17 && extent[1] == 6 && extent[2] == INFINITY);
    for (unsigned i = 0; i < 64000; ++i) {
        const auto* v = packed.data() + i * step;
        const auto* full = bytes.data() + i * RigidStream::stride;
        CHECK(!std::memcmp(v, full, 40) && !std::memcmp(v + 40, full + 48, 4));
        CHECK(!v[42] && !v[43]);
    }
    vertices.back().uvLightmap[1] = .25f;
    CHECK(!RigidStream::compact(source, vertices.size()));
    vertices.back().uvLightmap[1] = -0.0f;
    CHECK(!RigidStream::compact(source, vertices.size()));
    store.uploaded(id);
    CHECK(buffer->parts.empty());
    store.destroy(id);
    CHECK(store.create({1, 2, 3, 4}, 4) == id && store.get(id)->parts.empty());
}

static void IndexedShadows() {
    using namespace fsw::render;
    Scene sc;
    sc.cull = sc.bloomEnabled = false;
    sc.materials.resize(1);
    sc.meshes.resize(1);
    sc.meshes[0].flags = 1;
    auto volume = std::make_shared<ShadowVolumeGeometry>();
    volume->boneCount = 1;
    volume->vertices.resize(3);
    volume->vertices[1].pos[0] = volume->vertices[2].pos[1] = 1;
    volume->faces = {{0, 1, 2}, {0, 2, 1}};
    // Nine corners exercise a full vector and a scalar tail.
    volume->triangles = {{{0, 1, 2}, {0, 0, 0}}, {{0, 1, 2}, {1, 1, 1}}, {{0, 1, 2}, {1, 0, 1}}};
    auto& p = sc.meshes[0].prims.emplace_back();
    p.material = 0;
    p.kind = PrimitiveKind::ShadowVolume;
    p.shadow = volume;
    sc.nodes.resize(3);
    for (int i = 0; i < 3; ++i) {
        sc.nodes[i].mesh = 0;
        sc.nodes[i].skinMatrices.emplace_back().m[3][0] = float(i);
        sc.AddObject(i, 0);
    }
    const bool saved = indexedShadowVolumes;
    indexedShadowVolumes = true;
    DisplayList list;
    auto check = [&](size_t vertices, unsigned count) {
        list.clear();
        volume->vertices.resize(vertices);
        volume->triangles.back().v[1] = uint32_t(vertices - 1);
        sc.Render(list, {}, nullptr);
        std::vector<Draw> indexed;
        for (const auto& draw : list.draws()) if (draw.indexCount) indexed.push_back(draw);
        const unsigned perDraw = unsigned(65536 / (2 * vertices));
        CHECK(indexed.size() == 2 * ((count + perDraw - 1) / perDraw));
        CHECK(list.indices().size() == count * 9);
        if (list.indices().size() != count * 9) return;
        for (size_t i = 0; i + 1 < indexed.size(); i += 2) {
            const auto& a = indexed[i];
            const auto& b = indexed[i + 1];
            CHECK(a.first == b.first && a.count == b.count && a.count <= 65536);
            CHECK(a.firstIndex == b.firstIndex && a.indexCount == b.indexCount);
            CHECK(a.state.stencil == StencilMode::Increment && b.state.stencil == StencilMode::Decrement);
            for (unsigned k = 0; k < a.indexCount; ++k) {
                const auto index = list.indices()[a.firstIndex + k];
                const auto vertex = volume->triangles[(k / 3) % 3].v[k % 3];
                CHECK(index < a.count && index / 2u == (k / 9) * vertices + vertex);
                CHECK(index % 2 == list.indices()[k % 9] % 2);
            }
        }
    };
    check(3, 3);
    check(16384, 3);  // Exactly 65,536 endpoints, then a new pair of passes.
    sc.nodes[1].skinMatrices.clear();
    check(3, 2);  // A skipped job must leave no gap in the indices.
    indexedShadowVolumes = saved;
}

static void MeshBatches() {
    using namespace fsw::render;
    Scene sc;
    sc.shadows = sc.cull = sc.bloomEnabled = false;
    sc.materials.resize(1);
    MaterialDesc desc{};
    desc.type = 9;
    desc.b5c = 3;
    auto& mat = sc.materials[0];
    mat.m = CreateMaterial(desc);
    mat.surfaceCount = 2;
    for (int i = 0; i < 2; ++i) {
        sc.textures.emplace_back().id = Textures().createDynamic(1, 1);
        mat.surfaces[i] = i;
    }
    auto geo = std::make_shared<MeshGeometry>();
    geo->vertices.resize(3);
    geo->vertices[1].flags = kVertexUniformColour;
    geo->vertices[1].uvLightmap[0] = 0.25f;
    geo->vertices[2].normal[1] = -1;
    geo->indices = {0, 1, 2};
    geo->runs.push_back({0, 3, true});
    auto colours = std::make_shared<MeshColours>();
    colours->rgba = {1, 2, 3};
    sc.meshes.resize(1);
    auto& p = sc.meshes.front().prims.emplace_back();
    p.material = 0;
    p.kind = PrimitiveKind::Static;
    p.geometry = geo;
    p.colours = colours;
    sc.nodes.resize(2);
    for (int i = 0; i < 2; ++i) {
        sc.nodes[i].mesh = 0;
        sc.AddObject(i, 0);
    }
    DisplayList list;
    auto render = [&] {
        list.clear();
        sc.Render(list, {}, nullptr);
    };
    // The flag simulation edits a dynamic mesh between capture and
    // upload. The late draw must see the old vertices, without borrowing
    // a mutable upload handle. RenderNow forces the 3D HUD boundary.
    sc.deferWorldFrom = 3;
    render();
    CHECK(!list.hasWorld() && list.draws().size() == 6);
    sc.deferWorldFrom = 2;
    geo->dynamic = true;
    geo->vertices[0].pos[0] = 27;
    list.clear();
    sc.Render(list, {}, nullptr);
    CHECK(list.hasWorld());
    Meshes().destroy(geo->gpu);  // The flag update invalidates the previous upload.
    geo->gpu = 0;
    geo->vertices[0].pos[0] = 38;
    sc.RenderNow(0, list, nullptr);
    CHECK(!list.hasWorld() && list.draws().size() == 9);
    if (list.draws().size() == 9) {
        auto position = [&](size_t index) {
            const auto* buffer = Meshes().get(list.draws()[index].mesh.geometry);
            float x = 0;
            if (buffer && buffer->vertices.size() >= sizeof x) std::memcpy(&x, buffer->vertices.data(), sizeof x);
            return x;
        };
        CHECK(position(0) == 27 && position(6) == 38);
    }
    sc.deferWorldFrom = -1;
    geo->dynamic = false;
    geo->vertices[0].pos[0] = 0;
    Meshes().destroy(geo->gpu);
    geo->gpu = 0;
    // Leading rigid HUD draws stay after the last world material,
    // even if the caller changes the same marker for the next icon.
    // A subsequent sprite is an ordering barrier for another marker.
    const auto savedMaterial = sc.materials[0];
    const auto savedLocal = sc.nodes[0].local;
    auto markers = [&](bool defer, bool barrier) {
        sc.deferWorldFrom = defer ? 2 : -1;
        sc.SetLocal(0, savedLocal);
        sc.materials[0] = savedMaterial;
        render();
        Mat4 local;
        for (int i = 1; i <= 2; ++i) {
            local.m[3][0] = float(i * 8);
            sc.SetLocal(0, local);
            sc.materials[0].m.desc.colour = 0xffffff00u + i;
            sc.RenderNow(0, list, nullptr);
            CHECK(list.hasWorld() == defer);
            if (i == 1) {
                ImmediateVertex ring[4]{};
                ring[0].pos = {4, 0, 0};
                ring[1].pos = {4, 1, 0};
                ring[2].pos = {4, 1, 1};
                ring[3].pos = {4, 0, 1};
                sc.RenderQuadList(0, ring, 4, list, nullptr);
                CHECK(list.hasWorld() == defer);
            }
        }
        Vertex sprite[2]{};
        list.add(Display::defaults(), PrimType::Sprites, sprite, 2);
        if (barrier) {
            sc.RenderNow(0, list, nullptr);
            CHECK(!list.hasWorld());
        }
        sc.SetLocal(0, savedLocal);
        sc.materials[0] = savedMaterial;
        list.finishWorld();
    };
    for (bool barrier : {false, true}) {
        markers(false, barrier);
        const auto reference = list.meshUniforms();
        const auto draws = list.draws();
        const auto vertices = list.vertices();
        markers(true, barrier);
        CHECK(reference.size() == (barrier ? 15 : 12));
        CHECK(reference.size() == list.meshUniforms().size() &&
              !std::memcmp(reference.data(), list.meshUniforms().data(), reference.size() * sizeof(MeshUniforms)));
        CHECK(list.draws().size() == draws.size());
        for (size_t i = 0; i < std::min(draws.size(), list.draws().size()); ++i) {
            CHECK(draws[i].kind == list.draws()[i].kind && draws[i].state == list.draws()[i].state);
            if (draws[i].kind == DrawKind::Vertices) {
                const auto& d = list.draws()[i];
                CHECK(draws[i].count == d.count && !std::memcmp(&vertices[draws[i].first],
                      &list.vertices()[d.first], d.count * sizeof(Vertex)));
            }
            CHECK(draws[i].mesh.geometry == list.draws()[i].mesh.geometry &&
                  draws[i].mesh.uniform == list.draws()[i].mesh.uniform);
        }
    }
    sc.deferWorldFrom = -1;
    // The first dynamic instance consumes the light override. Only
    // material-sorted buckets should move it behind the unlit instances.
    sc.lightingSets.resize(4);
    sc.lightingSets[3].count = 1;
    sc.lightingSets[3].pointPos[0].x = 10;
    sc.preSubmit = [&] {
        sc.SetPrimitiveLight(0, 0, 3);
        Mat4 world;
        world.m[3][0] = 7;
        world.m[3][2] = 0.25f;
        sc.SubmitDynamic(0, world, 0xffffffffu, 0);
        CHECK(sc.meshes[0].prims[0].lighting == 1);
        world.m[3][0] = 13;
        world.m[3][2] = 0.75f;
        sc.SubmitDynamic(0, world, 0xffffff00u, 0);
    };
    const auto originalBucket = mat.m.bucket;
    mat.surfaceCount = 1;
    auto checkOrder = [&](int bucket, size_t first, size_t second) {
        mat.m.bucket = bucket;
        sc.deferWorldFrom = -1;
        render();
        const auto serial = list.meshUniforms();
        CHECK(serial.size() == 4 && serial[first].modelView[3][0] == 7 && serial[second].modelView[3][0] == 13);
        sc.deferWorldFrom = 2;
        render();
        CHECK(list.hasWorld());
        list.finishWorld();
        CHECK(list.meshUniforms().size() == serial.size() &&
              !std::memcmp(list.meshUniforms().data(), serial.data(), serial.size() * sizeof(MeshUniforms)));
    };
    for (int bucket : {9, 0, 1, 5}) checkOrder(bucket, 0, 1);
    for (int bucket : {4, 7, 8}) checkOrder(bucket, 3, 0);
    checkOrder(6, 1, 0);  // Identity projection sorts by decreasing z.
    // Pre-submitted dynamic instances keep their depth keys when the
    // remaining visible roots contribute to the same bucket in parallel.
    sc.TrackPrimitiveLights();
    checkOrder(6, 1, 0);
    for (int bucket : {9, 0, 1, 5}) checkOrder(bucket, 0, 1);
    for (int bucket : {4, 7, 8}) checkOrder(bucket, 3, 0);
    sc.preSubmit = {};
    // An override installed after culling belongs to the first visible
    // instance alone, even when both ranges reference the same mesh.
    mat.m.bucket = 0;
    sc.updateLighting = [&] { sc.SetPrimitiveLight(0, 0, 3); };
    sc.deferWorldFrom = -1;
    render();
    const auto lit = list.meshUniforms();
    sc.deferWorldFrom = 2;
    render();
    list.finishWorld();
    CHECK(sc.meshes[0].prims[0].lighting == 1 && lit.size() == 2);
    CHECK(list.meshUniforms().size() == lit.size() &&
          !std::memcmp(list.meshUniforms().data(), lit.data(), lit.size() * sizeof(MeshUniforms)));
    sc.updateLighting = {};
    mat.m.bucket = originalBucket;
    mat.surfaceCount = 2;
    sc.lightingSets.clear();
    sc.deferWorldFrom = -1;
    render();
    CHECK(list.draws().size() == 6);
    indexedMeshTransforms = true;
    meshBatchLimit = 1;
    render();
    CHECK(list.draws().size() == 6);
    meshBatchLimit = 0;
    render();
    CHECK(list.draws().size() == 3 && list.meshUniforms().size() == 6);
    if (list.draws().size() == 3 && list.meshUniforms().size() == 6) {
        auto id = list.draws()[0].mesh.geometry;
        const auto* buffer = Meshes().get(id);
        CHECK(buffer && buffer->indices == std::vector<uint32_t>({0, 1, 2, 3, 4, 5}));
        if (buffer && buffer->vertices.size() == 6 * sizeof(MeshVertex)) {
            for (unsigned i = 0; i < 6; ++i) {
                auto expected = geo->vertices[i % 3];
                expected.flags |= (i / 3) << meshTransformShift;
                CHECK(!std::memcmp(buffer->vertices.data() + i * sizeof expected, &expected, sizeof expected));
            }
        } else CHECK(false);
        for (unsigned i = 0; i < 3; ++i) {
            const auto& ref = list.draws()[i].mesh;
            CHECK(ref.geometry == id && ref.indexCount == 6 && ref.uniform == i * 2);
            CHECK(list.meshUniforms()[i * 2 + 1].mode[1] == int(i));
        }
        render();
        CHECK(list.draws()[0].mesh.geometry == id);
        const auto tint = list.meshUniforms()[0].material[0];
        sc.objects[0].colour = 0xffffff00u;
        Mat4 moved;
        moved.m[3][0] = 23;
        sc.SetLocal(0, moved);
        render();
        CHECK(list.meshUniforms()[0].material[0] == 0 && tint != 0);
        CHECK(list.meshUniforms()[0].modelView[3][0] == 23);
        sc.objects[0].colour = 0xffffffffu;
        render();
        CHECK(list.meshUniforms()[0].material[0] == tint);
        // Changing a live sampler or fog colour must invalidate the material
        // record without rebuilding the static vertex and index buffers.
        sc.textures[0].sampling.k = 16;
        sc.fog.colour = 0x112233;
        render();
        CHECK(list.draws()[0].mesh.geometry == id);
        CHECK(list.draws()[0].state.lod.k == 1.f && list.draws()[0].state.fogColour[2] == 0x33);
        sc.objects[1].active = false;
        render();
        CHECK(list.draws()[0].mesh.indexCount == 3);
        sc.objects[1].active = true;
        geo->dynamic = true;
        render();
        CHECK(list.draws().size() == 6);
        geo->dynamic = false;
        mat.m.states.v[RS_ZWRITE] = 0;
        render();
        CHECK(list.draws().size() == 6);
        CHECK(list.meshUniforms()[1].mode[1] == 1);
    }
    sc.meshes[0].flags = 1;
    sc.shadows = true;
    render();
    const auto& draws = list.draws();
    CHECK(draws.size() == 4);
    if (draws.size() == 4) {
        CHECK(draws[1].state.stencil == StencilMode::Increment && draws[1].state.cull == CullMode::Back);
        CHECK(draws[2].state.stencil == StencilMode::Decrement && draws[2].state.cull == CullMode::Front);
        CHECK(draws[1].mesh.geometry == draws[2].mesh.geometry && draws[1].mesh.indexCount == 6);
    }
    // Two distinct rigid meshes share one bounded transform window.
    // Hide the first, render the second alone, then reuse the whole batch.
    sc.shadows = false;
    sc.meshes[0].flags = 0;
    mat.m = CreateMaterial(desc);
    sc.meshes.resize(2);
    sc.meshes[1].prims.push_back(sc.meshes[0].prims.front());
    sc.nodes[1].mesh = 1;
    // Already uploaded partial runs retain the original buffers.
    for (int i = 0; i < 2; ++i) {
        auto g = std::make_shared<MeshGeometry>();
        g->vertices = geo->vertices;
        g->indices = {0, 1, 2, 2, 1, 0};
        g->runs = {{0, 3, true}, {3, 3, false}};
        sc.meshes[i].prims[0].geometry = g;
    }
    meshBatchLimit = 1;
    render();
    meshBatchLimit = 2;
    render();
    CHECK(list.draws().size() == 12);
    for (const auto& d : list.draws()) CHECK(d.mesh.objects == 1 && d.mesh.indexCount == 3);

    for (int i = 0; i < 2; ++i) {
        sc.nodes[i].mesh = i;
        auto g = std::make_shared<MeshGeometry>();
        g->vertices = geo->vertices;
        g->indices = geo->indices;
        g->runs = geo->runs;
        sc.meshes[i].prims.front().geometry = g;
    }
    meshBatchLimit = 2;
    streamRigidBatches = true;
    // First seen in separate views. Uploading either mesh on its own
    // must not keep this pair apart for the rest of the mission.
    MeshBufferId standalone[2]{};
    for (int i = 0; i < 2; ++i) {
        sc.objects[0].active = i == 0;
        sc.objects[1].active = i == 1;
        render();
        CHECK(list.draws().size() == 3);
        standalone[i] = sc.meshes[i].prims[0].geometry->gpu;
        CHECK(standalone[i] && !list.draws().empty() && list.draws()[0].mesh.geometry == standalone[i]);
        Meshes().uploaded(standalone[i]);
    }
    sc.objects[0].active = true;
    render();
    for (auto handle : standalone) CHECK(Meshes().get(handle));
    for (const auto& u : list.meshUniforms()) CHECK(u.lights[3] == 1);
    CHECK(list.draws().size() == 3);
    if (!list.draws().empty()) {
        const auto packed = list.draws()[0].mesh.geometry;
        const auto* buffer = Meshes().get(packed);
        CHECK(buffer && buffer->parts.size() == 2 && buffer->vertices.empty());
        if (buffer && buffer->parts.size() == 2) {
            for (unsigned i = 0; i < 2; ++i) {
                const auto& source = *sc.meshes[i].prims.front().geometry;
                CHECK(buffer->parts[i].vertices.data() == source.vertices.data());
                CHECK(buffer->parts[i].indices.data() == source.indices.data());
            }
            Meshes().uploaded(packed);
        }
        shareLightmapUniforms = true;
        render();
        CHECK(list.meshUniforms().size() == 2 && list.draws().size() == 3);
        for (size_t i = 0; i < list.draws().size(); ++i) {
            const auto& r = list.draws()[i].mesh;
            CHECK(r.uniform == 0 && r.layer == i && r.objects == 2);
        }
        // Changing visibility can leave the next span in a different
        // order from the resident slots. A new batch must start at slot
        // zero, preserve stream order and leave the old one usable.
        std::swap(sc.nodes[0].mesh, sc.nodes[1].mesh);
        render();
        CHECK(list.draws().size() == 3 && list.meshUniforms().size() == 2);
        if (!list.draws().empty()) {
            const auto joined = list.draws()[0].mesh;
            CHECK(joined.geometry != packed && !joined.firstIndex && joined.indexCount == 6 && joined.objects == 2);
            const auto* streams = Meshes().get(joined.geometry);
            CHECK(streams && streams->parts.size() == 2);
            if (streams && streams->parts.size() == 2) {
                for (unsigned i = 0; i < 2; ++i)
                    CHECK(streams->parts[i].vertices.data() == sc.meshes[1 - i].prims[0].geometry->vertices.data());
            }
            for (const auto& u : list.meshUniforms()) CHECK(u.lights[2] == 0);
            render();
            CHECK(list.draws().size() == 3 && list.draws()[0].mesh.geometry == joined.geometry);
        }
        std::swap(sc.nodes[0].mesh, sc.nodes[1].mesh);
        render();
        CHECK(list.draws().size() == 3 && list.draws()[0].mesh.geometry == packed);
        // Warm the three-pass state comparison, then replace only the
        // second material. The primary sort keys remain identical.
        render();
        sc.materials.push_back(sc.materials[0]);
        sc.meshes[1].prims[0].material = 1;
        sc.materials[1].combine = TextureCombine::Dome;
        render();
        CHECK(list.draws().size() == 6);
        if (list.draws().size() == 6) {
            CHECK(list.draws()[0].state.combine != list.draws()[3].state.combine);
            CHECK(list.draws()[3].mesh.firstIndex == 3);
        }
        sc.meshes[1].prims[0].material = 0;
        render();
        CHECK(list.draws().size() == 3 && list.draws()[0].mesh.indexCount == 6);
        shareLightmapUniforms = false;
        sc.objects[0].active = false;
        render();
        CHECK(list.draws().size() == 3);
        if (!list.draws().empty()) {
            const auto ref = list.draws()[0].mesh;
            CHECK(ref.geometry == packed && ref.firstIndex == 3 && ref.indexCount == 3);
            CHECK(list.meshUniforms()[ref.uniform].lights[2] == 1);
        }
        sc.objects[0].active = true;
        render();
        CHECK(!list.draws().empty() && list.draws()[0].mesh.geometry == packed &&
              list.draws()[0].mesh.indexCount == 6);
    }
    list.clear();
    streamRigidBatches = false;
    Mat4 uv[2];
    uv[1].m[3][0] = .5f;
    sc.RenderNow(0, list, nullptr, 15, uv);
    CHECK(!list.meshUniforms().empty());
    for (const auto& u : list.meshUniforms()) CHECK(!u.lights[3] && u.texMatrix2[2][0] == .5f);
    meshBatchLimit = 0;
    indexedMeshTransforms = false;

    // Compare a large bucket to the same opaque items rendered one by
    // one. Alternate rigid and skinned inputs to catch stale palettes.
    meshBatchLimit = 1;
    sc.materials[0].m.bucket = 0;
    ZeroCameraView initial;
    initial.proj.m[2][0] = 1.2f;
    for (auto& row : initial.view.m) std::swap(row[0], row[2]);
    sc.SetCamera(initial);
    sc.nodes.resize(97);
    sc.objects.clear();
    sc.meshes[1].prims.front().kind = PrimitiveKind::Skinned;
    sc.meshes[1].bind.emplace_back();
    for (int i = 0; i < 97; ++i) {
        sc.nodes[i].mesh = i % 2;
        if (i % 2) sc.nodes[i].bones = {i - 1};
        Mat4 transform;
        transform.m[3][0] = float(i);
        sc.SetLocal(i, transform);
        sc.AddObject(i, 0);
        sc.objects.back().active = false;
    }
    // A transform can first appear as a shared bone and later as a
    // drawable in its own right. Its mesh must still be captured.
    sc.nodes[3].bones = sc.nodes[5].bones = {6};
    std::vector<MeshUniforms> expected;
    std::vector<float> bones;
    for (auto& o : sc.objects) {
        o.active = true;
        render();
        o.active = false;
        for (auto u : list.meshUniforms()) {
            if (u.mode[2] & kMeshSkinned) u.mode[3] += int(bones.size() / 16);
            expected.push_back(u);
        }
        bones.insert(bones.end(), list.boneMatrices().begin(), list.boneMatrices().end());
    }
    CHECK(expected.size() == 97 * 3 && bones.size() == 48 * 16);
    for (auto& o : sc.objects) o.active = true;
    for (int frame = 0; frame < 2; ++frame) {
        for (int i = 0; i < 97; ++i) sc.SetLocal(i, sc.nodes[i].local);
        render();
        CHECK(list.boneMatrices() == bones);
        CHECK(list.meshUniforms().size() == expected.size() &&
              !std::memcmp(list.meshUniforms().data(), expected.data(), expected.size() * sizeof(MeshUniforms)));
    }
    // Desktop batches record one opaque skin for each odd node. Node 1
    // follows bone 0. A zero bone count here used to leave it at x=1 for
    // all four presents even though the camera interpolated normally.
    {
        meshBatchLimit = 0;
        render();
        const auto previous = list;
        const auto start = sc.nodes[0].local;
        auto moved = start;
        moved.m[3][0] += 1;
        sc.SetLocal(0, moved);
        render();
        std::vector<MeshUniforms> rows(list.uniformCount());
        auto palette = list.boneMatrices();
        CHECK(!palette.empty() && palette[12] == 1);
        for (float alpha : {.25f, .50f, .75f, 1.f}) {
            list.writePose(rows.data(), palette.data(), &previous, alpha);
            CHECK(!palette.empty() && std::abs(palette[12] - alpha) < 1e-5f);
        }
        sc.SetLocal(0, start);
        meshBatchLimit = 1;
    }
    // Consume a submitted view after the next tick has overwritten
    // camera, material, live bones and callback-owned vertex arrays.
    deferBatchUniforms = true;
    sc.deferWorldFrom = 0;
    sc.SetCamera(initial);
    ImmediateVertex points[4]{};
    points[0].pos.x = 2;
    int callbacks = 0;
    sc.preSubmit = [&] {
        sc.SubmitCallback(6, 10, [&](DisplayList& target, RenderStats* stats) {
            ++callbacks;
            // This material first exists during capture and is only
            // referenced by the immediate quad, never by a mesh.
            auto effect = sc.materials[0];
            effect.m.states.v[RS_ZWRITE] = 0;
            sc.RenderQuadList(sc.AddMaterial(effect), points, 4, target, stats);
        });
    };
    sc.drawEffects = [&](DisplayList& target, RenderStats* stats) {
        sc.RenderPointList(points, 1, target, stats);
        sc.RenderLineList(points, 2, false, target, stats);
        StatePair state[] = {{RS_FOG, 1}};
        sc.RenderColourStrip(points, 4, 0xb0, state, 1, target, stats);
    };
    list.clear();
    DrawState overlay;
    Vertex sprite[2]{};
    sprite[1].x = 23;
    list.add(overlay, PrimType::Sprites, sprite, 2);
    sc.Render(list, {}, nullptr);
    list.add(overlay, PrimType::Sprites, sprite, 2);
    CHECK(list.hasWorld() && callbacks == 1 && list.draws().size() == 2);
    sc.materials.pop_back();
    sc.preSubmit = {};
    sc.drawEffects = {};
    const auto oldMaterial = sc.materials[0];
    sc.materials[0].m.desc.colour = 0;
    const auto oldLocal = sc.nodes[0].local;
    Mat4 changed = oldLocal;
    changed.m[3][0] = -100;
    sc.SetLocal(0, changed);
    const auto sixth = sc.nodes[6].local;
    sc.SetLocal(6, changed);
    sc.nodes[1].bones.clear();
    points[0].pos.x = -5;
    ZeroCameraView camera;
    camera.view.m[3][1] = 12;
    sc.SetCamera(camera);
    Worker recorder;
    recorder.start([](void* p) { static_cast<DisplayList*>(p)->finishWorld(); }, &list);
    DisplayList skippedView;
    sc.Render(skippedView, {}, nullptr, false);
    recorder.wait();
    list.finishWorld();
    CHECK(!list.hasWorld() && callbacks == 1);
    CHECK(list.draws().front().count == 6 && list.draws().back().count == 6);
    CHECK(list.draws()[1].kind == DrawKind::Mesh && list.draws()[list.draws().size() - 2].kind == DrawKind::Vertices);
    CHECK(!list.draws()[list.draws().size() - 2].state.depthWrite);
    CHECK(list.boneMatrices() == bones);
    CHECK(list.meshUniforms().size() == expected.size() &&
          !std::memcmp(list.meshUniforms().data(), expected.data(), expected.size() * sizeof(MeshUniforms)));
    sc.SetCamera(initial);
    sc.SetLocal(0, oldLocal);
    sc.SetLocal(6, sixth);
    sc.nodes[1].bones = {0};
    sc.materials[0] = oldMaterial;
    sc.deferWorldFrom = -1;
    // Keep the first view unread across a second render of the same
    // scene. The second view invalidates one cached rigid transform.
    deferBatchUniforms = true;
    list.clear();
    list.beginSplit(SplitLayout::Automatic);
    sc.Render(list, {}, nullptr);
    CHECK(list.uniformCount() == expected.size());
    list.secondView();
    Mat4 moved = sc.nodes[0].local;
    moved.m[3][0] = -11;
    sc.SetLocal(0, moved);
    sc.Render(list, {}, nullptr);
    list.endSplit();
    CHECK(list.uniformCount() == 2 * expected.size());
    std::vector<MeshUniforms> stream(list.uniformCount());
    std::vector<DisplayList::MeshBinding> bindings(list.uniformCount());
    list.writeMeshStream(stream.data(), bindings.data());
    if (list.meshUniforms().size() == 2 * expected.size()) {
        CHECK(!std::memcmp(stream.data(), list.meshUniforms().data(), stream.size() * sizeof(MeshUniforms)));
        CHECK(!std::memcmp(list.meshUniforms().data(), expected.data(), expected.size() * sizeof(MeshUniforms)));
        CHECK(list.meshUniforms()[expected.size()].modelView[3][0] == -11);
    }
    sc.SetLocal(0, Mat4{});
    render();
    CHECK(list.meshUniforms().size() == expected.size() &&
          !std::memcmp(list.meshUniforms().data(), expected.data(), expected.size() * sizeof(MeshUniforms)));
    // A sorted span of identical keys with distinct transforms. Reusing a
    // slot after a visibility change would bind the wrong transform.
    // Compare each layer with the independently sorted node indices.
    sc.materials[0].m.bucket = 8;
    sc.meshes[1].prims.front().kind = PrimitiveKind::Static;
    for (auto& node : sc.nodes) node.mesh = 0;
    shareLightmapUniforms = true;
    // Keep the same destination rows through warm hits, changed
    // materials, reordered nodes and the switch to a frozen view.
    std::vector<uint64_t> revisions;
    auto checkSorted = [&] {
        std::vector<uint32_t> keys;
        std::vector<int> order, visible;
        for (int i = 0; i < 97; ++i) {
            if (!sc.objects[i].active) continue;
            keys.push_back(0);
            order.push_back(int(order.size()));
            visible.push_back(i);
        }
        BucketSort(keys, order);
        render();
        if (sc.deferWorldFrom == 0) {
            CHECK(list.hasWorld());
            auto& worker = helpers()[0];
            worker.start([](void* data) { static_cast<DisplayList*>(data)->finishWorld(); }, &list);
            worker.wait();
        }
        revisions.resize(list.uniformCount());
        stream.resize(list.uniformCount());
        bindings.resize(list.uniformCount());
        list.writeMeshStream(stream.data(), bindings.data(), revisions.data());
        CHECK(!std::memcmp(stream.data(), list.meshUniforms().data(), stream.size() * sizeof(MeshUniforms)));
        CHECK(list.meshUniforms().size() == order.size());
        CHECK(list.draws().size() == order.size() * 3);
        if (list.meshUniforms().size() != order.size() || list.draws().size() != order.size() * 3) return;
        for (size_t i = 0; i < order.size(); ++i) {
            const auto& u = list.meshUniforms()[i];
            const auto& object = sc.objects[visible[order[i]]];
            CHECK(u.modelView[3][0] == float(object.node));
            CHECK((u.material[0] == 0) == ((object.colour & 0xff) == 0));
            CHECK((u.material[1] == 0) == ((object.colour & 0xff00) == 0));
            CHECK(bool(u.mode[2] & kMeshLightOnly) == !(sc.displayFlags & 1));
            for (size_t pass = 0; pass < 3; ++pass) {
                const auto& d = list.draws()[3 * i + pass];
                CHECK(d.mesh.uniform == i && d.mesh.layer == pass);
                CHECK(d.state.fogColour[2] == uint8_t(sc.fog.colour));
            }
        }
    };
    checkSorted();
    checkSorted();
    CHECK(std::any_of(revisions.begin(), revisions.end(), [](uint64_t id) { return id != 0; }));
    // Retain one list across the next build to rotate the two banks.
    // Occasionally retain a third, or release both for a few views.
    // Compare against immediate emission, including material changes
    // made while there was no handoff and a growing set of objects.
    {
        const auto before = sc.objects;
        DisplayList held[3];
        std::vector<MeshUniforms> reference[3];
        auto consume = [&](int slot) {
            const auto& rows = held[slot].meshUniforms();
            const auto& ref = reference[slot];
            CHECK(rows.size() == ref.size());
            if (!ref.empty() && rows.size() == ref.size())
                CHECK(!std::memcmp(rows.data(), ref.data(), rows.size() * sizeof(MeshUniforms)));
            held[slot].clear();
            reference[slot].clear();
        };
        for (int frame = 0; frame < 18; ++frame) {
            const int slot = frame % 3;
            consume(slot);
            if (frame != 6 && frame != 7) consume((slot + 1) % 3);
            if (frame == 3 || frame == 4) consume((slot + 2) % 3);
            if (frame % 2 == 0) sc.objects[frame / 2].colour ^= 0xffu;
            if (frame == 5) sc.objects.push_back(sc.objects.front());
            auto cam = initial;
            cam.view.m[3][1] = float(frame);
            sc.SetCamera(cam);
            sc.deferWorldFrom = -1;
            render();
            reference[slot] = list.meshUniforms();
            sc.deferWorldFrom = 0;
            sc.Render(held[slot], {}, nullptr);
            held[slot].finishWorld();
        }
        for (int i = 0; i < 3; ++i) consume(i);
        sc.objects = before;
        sc.SetCamera(initial);
        sc.deferWorldFrom = -1;
        checkSorted();
    }
    // A bit change in the cached inputs must replace the row even
    // when it compares equal as a float. Check the end of the sampler
    // and light data separately, without changing the camera.
    auto invalidate = [&](auto& field, auto value) {
        auto before = revisions;
        auto saved = field;
        field = value;
        checkSorted();
        CHECK(revisions != before);
        before = revisions;
        checkSorted();
        CHECK(revisions == before);
        field = saved;
        checkSorted();
        CHECK(revisions != before);
    };
    invalidate(sc.sunDirection.z, -0.0f);
    invalidate(sc.ambient.z, 0.5f);
    invalidate(sc.sun2xColour.z, 0.75f);
    invalidate(sc.textures[0].sampling.gradients, !sc.textures[0].sampling.gradients);
    // Reuse the same address after the cached owner expires.
    // The replacement has twice as many indices and must not
    // inherit the previous range or its revision.
    {
        auto& geometry = sc.meshes[0].prims[0].geometry;
        const auto originalGeometry = geometry;
        std::optional<MeshGeometry> storage;
        auto attach = [&](std::vector<uint32_t> indices) {
            auto& replacement = storage.emplace();
            replacement.vertices = originalGeometry->vertices;
            replacement.indices = std::move(indices);
            replacement.runs = {{0, uint32_t(replacement.indices.size()), true}};
            geometry = std::shared_ptr<const MeshGeometry>(&replacement, [](const MeshGeometry*) {});
        };
        attach({0, 1, 2});
        checkSorted();
        const auto saved = revisions;
        std::weak_ptr<const MeshGeometry> retired = geometry;
        geometry.reset();
        CHECK(retired.expired());
        attach({0, 1, 2, 2, 1, 0});
        checkSorted();
        CHECK(revisions != saved);
        for (const auto& draw : list.draws()) CHECK(draw.mesh.indexCount == 6);
        geometry = originalGeometry;
        checkSorted();
    }
    // Isolated misses among warm hits on several lanes. Each miss must
    // retain its own material and transform until the caller emits it.
    const auto warmObjects = sc.objects;
    for (size_t i = 2; i < sc.objects.size(); i += 7)
        sc.objects[i].colour = i % 2 ? 0xffffff00u : 0xffff00ffu;
    checkSorted();
    checkSorted();
    sc.objects = warmObjects;
    checkSorted();
    sc.displayFlags ^= 1;
    checkSorted();
    sc.fog.colour = 0x7755aa;
    checkSorted();
    sc.objects[3].active = false;
    checkSorted();
    sc.objects[3].active = true;
    checkSorted();
    // Reorder the entire warm set. Equal material keys must still break
    // ties by the current submission, regardless of where each row lives.
    const auto original = sc.objects;
    for (int i = 0; i < 97; ++i) sc.objects[i].node = (i * 31) % 97;
    checkSorted();
    checkSorted();
    // Multiple lanes see the same node with different tints. Neither
    // may overwrite a row already referenced by a previous submission.
    sc.objects[48].node = sc.objects[96].node = sc.objects[0].node;
    sc.objects[48].colour = 0xffffff00u;
    sc.objects[96].colour = 0xffff00ffu;
    checkSorted();
    const auto repeated = list.meshUniforms();
    checkSorted();
    CHECK(repeated.size() == list.uniformCount() &&
          !std::memcmp(list.meshUniforms().data(), repeated.data(), repeated.size() * sizeof(MeshUniforms)));
    // Replay the duplicate submissions on a cold and then a warm
    // recorder. Both must preserve the serial order and every byte.
    sc.deferWorldFrom = 0;
    for (int i = 0; i < 2; ++i) {
        checkSorted();
        CHECK(repeated.size() == list.uniformCount() &&
              !std::memcmp(list.meshUniforms().data(), repeated.data(), repeated.size() * sizeof(MeshUniforms)));
    }
    // Keep the helper occupied across an entire frozen span. Any
    // prefix prepared inline must retain its own fallback records.
    CHECK(!secondHelper.test_and_set(std::memory_order_acquire));
    checkSorted();
    CHECK(secondHelper.test_and_set(std::memory_order_acquire));
    secondHelper.clear(std::memory_order_release);
    CHECK(repeated.size() == list.uniformCount() &&
          !std::memcmp(list.meshUniforms().data(), repeated.data(), repeated.size() * sizeof(MeshUniforms)));
    sc.lightingSets.resize(2);
    sc.lightingSets[1].sun = {0.75f, 0.5f, 0.25f};
    // Unsorted buckets can reuse the snapshot's mesh walk. Compare
    // against live submission as a bucket gains and loses a callback,
    // with a repeated node on each lane and a changing visible set.
    for (int bucket : {9, 0, 1, 5}) {
        sc.materials[0].m.bucket = bucket;
        for (int frame = 0; frame < 4; ++frame) {
            sc.objects[3].active = frame != 1;
            sc.objects[48].lighting = frame == 1 ? 1 : 0;
            sc.preSubmit = {};
            if (frame == 2) sc.preSubmit = [&] {
                sc.SubmitCallback(bucket, 0, [&](DisplayList& target, RenderStats* stats) {
                    sc.RenderPointList(points, 1, target, stats);
                });
            };
            sc.deferWorldFrom = -1;
            render();
            const auto live = list.meshUniforms();
            const auto draws = list.draws().size();
            sc.deferWorldFrom = 0;
            render();
            CHECK(list.hasWorld());
            list.finishWorld();
            CHECK(list.draws().size() == draws);
            CHECK(list.meshUniforms().size() == live.size() &&
                  !std::memcmp(list.meshUniforms().data(), live.data(), live.size() * sizeof(MeshUniforms)));
        }
    }
    sc.lightingSets.clear();
    sc.materials[0].m.bucket = 8;
    // Freeze a new view while the first lane still owns the old list.
    // Do not consume its completion or overwrite its deferred uniforms.
    render();
    list.finishWorld();
    auto& prior = helpers()[0];
    prior.start([](void*) {}, nullptr);
    const bool pending = prior.outstanding();
    DisplayList nextView;
    sc.objects = original;
    sc.Render(nextView, {}, nullptr);
    CHECK(prior.outstanding() == pending && nextView.hasWorld());
    prior.wait();
    // The GXM recorder can still be gathering the old view when
    // retire() on the builder sees its uniform bank. Compare both
    // the concurrent stream and the rows retained after the build.
    struct Upload {
        const DisplayList& source;
        std::vector<MeshUniforms> rows;
        std::vector<DisplayList::MeshBinding> bindings;
    } upload{list, std::vector<MeshUniforms>(list.uniformCount()),
             std::vector<DisplayList::MeshBinding>(list.uniformCount())};
    recorder.start([](void* p) {
        auto& u = *static_cast<Upload*>(p);
        u.source.writeMeshStream(u.rows.data(), u.bindings.data());
    }, &upload);
    prior.start([](void* p) { static_cast<DisplayList*>(p)->finishWorld(); }, &nextView);
    prior.wait();
    recorder.wait();
    CHECK(repeated.size() == upload.rows.size() &&
          !std::memcmp(upload.rows.data(), repeated.data(), repeated.size() * sizeof(MeshUniforms)));
    CHECK(repeated.size() == list.uniformCount() &&
          !std::memcmp(list.meshUniforms().data(), repeated.data(), repeated.size() * sizeof(MeshUniforms)));
    checkSorted();
    CHECK(nextView.uniformCount() == list.uniformCount() &&
          !std::memcmp(nextView.meshUniforms().data(), list.meshUniforms().data(), list.uniformCount() * sizeof(MeshUniforms)));
    // Keep the prior view unread as the next one freezes. Both views
    // must notice each change independently, even a replacement at the
    // same index. Unchanged worlds keep their revisions.
    {
        DisplayList views[2];
        const Node saved = sc.nodes[0];
        const uint64_t unchanged = sc.nodes[2].worldRevision;
        CHECK(unchanged != 0);
        uint64_t version = 0;
        const float positions[] = {-10, -10, -10, -20, -20, -30, -30, -30};
        auto consume = [&](int frame) {
            auto& view = views[frame % 2];
            view.finishWorld();
            const auto& rows = view.meshUniforms();
            CHECK(std::count_if(rows.begin(), rows.end(), [&](const auto& u) {
                return u.modelView[3][0] == positions[frame];
            }) == 1);
        };
        for (int i = 0; i < 8; ++i) {
            const bool moved = !i || positions[i] != positions[i - 1];
            if (i == 5) {
                Node replacement;
                replacement.mesh = saved.mesh;
                replacement.local.m[3][0] = positions[i];
                sc.nodes[0] = std::move(replacement);
            } else if (moved) {
                Mat4 m = saved.local;
                m.m[3][0] = positions[i];
                sc.SetLocal(0, m);
            }
            auto& view = views[i % 2];
            view.clear();
            sc.Render(view, {}, nullptr);
            CHECK(view.hasWorld());
            CHECK(sc.nodes[2].worldRevision == unchanged);
            CHECK((sc.nodes[0].worldRevision != version) == moved);
            version = sc.nodes[0].worldRevision;
            if (i) consume(i - 1);
        }
        consume(7);
        sc.nodes[0] = saved;
    }
    sc.deferWorldFrom = -1;
    // A non-depth-writing multipass mesh takes no batch slot. Changing its state
    // shifts the suffix while every other input can still match. Compare
    // the warm view with one rebuilt from scratch after changing flags.
    sc.materials[0].m.bucket = sc.materials[1].m.bucket = 0;
    sc.materials[1].combine = sc.materials[0].combine;
    sc.meshes[1].prims[0].material = 1;
    sc.nodes[32].mesh = 1;
    sc.materials[1].m.states.v[RS_ZWRITE] = 0;
    render();
    render();
    ZeroCameraView cam;
    cam.proj.m[2][0] = 1.19175363f;
    cam.proj.m[1][1] = 1.58900487f;
    cam.proj.m[0][0] = 0;
    for (int write : {1, 1, 0, 0}) {
        sc.materials[1].m.states.v[RS_ZWRITE] = write;
        sc.materials[0].m.states.v[RS_DEPTHBIAS] += 1;
        cam.view.m[3][0] += 2;
        sc.SetCamera(cam);
        list.clear();
        RenderStats stats;
        sc.Render(list, {}, &stats);
        CHECK(stats.items == 97 && stats.triangles == 291 && stats.kicks == 291);
        const auto warm = list.meshUniforms();
        CHECK(warm.size() == (write ? 97u : 99u));
        sc.displayFlags ^= 1;
        render();
        sc.displayFlags ^= 1;
        render();
        CHECK(list.meshUniforms().size() == warm.size() &&
              !std::memcmp(list.meshUniforms().data(), warm.data(), warm.size() * sizeof(MeshUniforms)));
    }
    // A single-pass decal retains its draw position. The unlit items
    // that follow it still inherit the last full light upload.
    // Compare the gathered stream with immediate draws after visibility,
    // order, texture, lighting and depth changes, including repeated nodes.
    desc.type = 0xa;
    desc.b5c = 1;
    sc.materials[0].m = CreateMaterial(desc);
    sc.materials[0].surfaceCount = 1;
    sc.materials[1].m.bucket = 4;
    sc.materials[1].m.states.v[RS_ZWRITE] = 1;
    sc.lightingSets.resize(2);
    sc.lightingSets[1].sun = {0.25f, 0.5f, 0.75f};
    sc.nodes[12].mesh = sc.nodes[54].mesh = 1;
    sc.objects[88].node = sc.objects[7].node;
    sc.objects[88].colour = 0xffffff00;
    for (int frame = 0; frame < 9; ++frame) {
        // Contiguous runs with matching culling coalesce. A culling
        // change within the same primitive requires two draws.
        if (frame == 0 || frame == 6) {
            auto g = std::make_shared<MeshGeometry>();
            g->vertices = geo->vertices;
            g->indices = {0, 1, 2, 2, 1, 0};
            g->runs = {{0, 3, true}, {3, 3, frame == 0}};
            sc.meshes[0].prims[0].geometry = g;
        }
        auto& decal = sc.materials[0];
        decal.m.states.v[RS_DEPTHBIAS] = frame;
        decal.surfaces[0] = frame / 3 % 2;
        sc.objects[18].active = frame != 2;
        sc.objects[44].lighting = frame & 1;
        cam.view.m[3][0] = float(frame);
        sc.SetCamera(cam);
        deferBatchUniforms = false;
        sc.deferWorldFrom = -1;
        RenderStats expectedStats, actualStats;
        DisplayList direct;
        sc.Render(direct, {}, &expectedStats);
        deferBatchUniforms = true;
        sc.deferWorldFrom = frame < 3 ? -1 : 0;
        list.clear();
        sc.Render(list, {}, &actualStats);
        list.finishWorld();
        if (frame < 3) {
            CHECK(actualStats.kicks == expectedStats.kicks && actualStats.triangles == expectedStats.triangles);
        }
        CHECK(list.uniformCount() == direct.uniformCount() &&
              !std::memcmp(list.meshUniforms().data(), direct.meshUniforms().data(),
                           direct.uniformCount() * sizeof(MeshUniforms)));
        CHECK(list.draws().size() == direct.draws().size() && list.draws().size() >= 96);
        for (size_t i = 0; i < std::min(list.draws().size(), direct.draws().size()); ++i) {
            const auto& a = list.draws()[i];
            const auto& b = direct.draws()[i];
            CHECK(a.state == b.state && a.mesh.geometry == b.mesh.geometry && a.mesh.colours == b.mesh.colours &&
                  a.mesh.uniform == b.mesh.uniform && a.mesh.layer == b.mesh.layer &&
                  a.mesh.firstIndex == b.mesh.firstIndex && a.mesh.indexCount == b.mesh.indexCount);
        }
    }
    deferBatchUniforms = false;
    shareLightmapUniforms = false;
    meshBatchLimit = 0;
}

// Consecutive decals (no depth write) of one state share a resident draw on
// the bounded backend. Expand every draw into its triangles with the uniform
// row each vertex selects: the merged list must give the same sequence as
// one draw per decal, including after a visibility change splits the run.
static void OrderedDecalRuns() {
    using namespace fsw::render;
    Scene sc;
    sc.shadows = sc.cull = sc.bloomEnabled = false;
    MaterialDesc desc{};
    desc.type = 0xa;
    desc.b5c = 1;
    sc.materials.resize(2);
    for (int m = 0; m < 2; ++m) {
        sc.materials[m].m = CreateMaterial(desc);
        sc.materials[m].m.bucket = 4;
        sc.materials[m].m.b8 = 2;
        sc.materials[m].m.states.v[RS_ZWRITE] = 0;
        sc.materials[m].surfaceCount = 1;
        sc.materials[m].surfaces[0] = int(sc.textures.size());
        sc.textures.emplace_back().id = Textures().createDynamic(1, 1);
    }
    constexpr int count = 12;
    sc.meshes.resize(count);
    sc.nodes.resize(count);
    for (int i = 0; i < count; ++i) {
        auto g = std::make_shared<MeshGeometry>();
        g->vertices.resize(3);
        for (int v = 0; v < 3; ++v) g->vertices[size_t(v)].pos[0] = float(i * 3 + v);
        g->indices = {0, 1, 2};
        g->runs.push_back({0, 3, true});
        auto c = std::make_shared<MeshColours>();
        c->rgba = {uint32_t(i), 2, 3};
        auto& p = sc.meshes[size_t(i)].prims.emplace_back();
        // A different material in the middle ends the run.
        p.material = i == 7 ? 1 : 0;
        p.kind = PrimitiveKind::Static;
        p.geometry = g;
        p.colours = c;
        sc.nodes[size_t(i)].mesh = i;
        sc.nodes[size_t(i)].local.m[3][1] = float(i);
        sc.AddObject(i, 0);
    }
    struct Triangle {
        DrawState state;
        float pos[3][3];
        MeshUniforms row;
    };
    auto expand = [](DisplayList& list) {
        std::vector<MeshUniforms> rows(list.uniformCount());
        std::vector<DisplayList::MeshBinding> bindings(list.uniformCount());
        list.writeMeshStream(rows.data(), bindings.data());
        std::vector<Triangle> out;
        for (const auto& d : list.draws()) {
            if (d.kind != DrawKind::Mesh) continue;
            const auto* b = Meshes().get(d.mesh.geometry);
            CHECK(b != nullptr);
            if (!b) continue;
            std::vector<std::pair<unsigned, const MeshVertex*>> corners;
            if (!b->parts.empty()) {
                unsigned slot = 0;
                for (const auto& part : b->parts) {
                    for (auto i : part.indices) corners.push_back({slot, &part.vertices[i]});
                    ++slot;
                }
            } else {
                const auto* v = reinterpret_cast<const MeshVertex*>(b->vertices.data());
                for (auto i : b->indices) corners.push_back({0, v + i});
            }
            const unsigned base = unsigned(bindings[d.mesh.uniform].lights[2]);
            for (uint32_t k = d.mesh.firstIndex; k + 2 < d.mesh.firstIndex + d.mesh.indexCount; k += 3) {
                Triangle t{};
                t.state = d.state;
                for (int c = 0; c < 3; ++c) std::memcpy(t.pos[c], corners[k + c].second->pos, sizeof t.pos[c]);
                const unsigned slot = corners[k].first;
                t.row = rows[d.mesh.uniform + slot - base];
                t.row.mode[1] = 0;
                t.row.lights[2] = 0;
                out.push_back(t);
            }
        }
        return out;
    };
    deferBatchUniforms = true;
    indexedMeshTransforms = true;
    meshBatchLimit = 32;
    for (int frame = 0; frame < 4; ++frame) {
        sc.objects[3].active = frame != 2;
        sc.objects[10].active = frame != 3;
        DisplayList separate, merged;
        streamRigidBatches = false;
        sc.Render(separate, {}, nullptr);
        streamRigidBatches = true;
        sc.Render(merged, {}, nullptr);
        const auto a = expand(separate), b = expand(merged);
        CHECK(a.size() == b.size() && a.size() == size_t(count - (frame >= 2)));
        for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
            CHECK(a[i].state == b[i].state && !std::memcmp(a[i].pos, b[i].pos, sizeof a[i].pos) &&
                  !std::memcmp(&a[i].row, &b[i].row, sizeof a[i].row));
        CHECK(separate.draws().size() == a.size());
        // 0..6, 7 and 8..11 (or the parts a hidden decal leaves)
        CHECK(merged.draws().size() < separate.draws().size() && merged.draws().size() <= 5);
    }
    streamRigidBatches = false;
    meshBatchLimit = 0;
    indexedMeshTransforms = false;
    deferBatchUniforms = false;
}

// A small mesh submitted for several objects in a row (scorch marks): with a bounded transform window the objects
// join one draw of the mesh's repeated copies, each copy selecting its own row; the same triangles, states and rows
// in the same order as the separate draws.
static void RepeatedDynamicMeshes() {
    using namespace fsw::render;
    Scene sc;
    sc.shadows = sc.cull = sc.bloomEnabled = false;
    MaterialDesc desc{};
    desc.type = 0xa;
    desc.b5c = 1;
    sc.materials.resize(1);
    sc.materials[0].m = CreateMaterial(desc);
    sc.materials[0].m.bucket = 4;
    sc.materials[0].m.b8 = 2;
    sc.materials[0].m.states.v[RS_ZWRITE] = 0;
    sc.materials[0].surfaceCount = 1;
    sc.materials[0].surfaces[0] = int(sc.textures.size());
    sc.textures.emplace_back().id = Textures().createDynamic(1, 1);
    sc.meshes.resize(1);
    sc.nodes.resize(1);
    auto g = std::make_shared<MeshGeometry>();
    g->vertices.resize(4);
    for (int v = 0; v < 4; ++v) g->vertices[size_t(v)].pos[1] = float(v), g->vertices[size_t(v)].pos[2] = float(v * v);
    g->indices = {0, 1, 2, 0, 2, 3};
    g->runs.push_back({0, 6, false});
    auto c = std::make_shared<MeshColours>();
    c->rgba = {0xb0505050u, 0xb0505050u, 0xb0505050u, 0xb0505050u};
    auto& p = sc.meshes[0].prims.emplace_back();
    p.material = 0;
    p.kind = PrimitiveKind::Static;
    p.geometry = g;
    p.colours = c;
    sc.nodes[0].mesh = 0;
    constexpr int count = 40;
    sc.preSubmit = [&] {
        for (int i = 0; i < count; ++i) {
            Mat4 world;
            world.m[3][1] = float(i);
            world.m[3][2] = float(i % 3);
            sc.SubmitDynamic(0, world, i == 30 ? 0x80ffffffu : 0xffffffffu, 0);
        }
    };
    struct Triangle {
        DrawState state;
        float pos[3][3];
        MeshUniforms row;
    };
    auto expand = [](DisplayList& list) {
        std::vector<MeshUniforms> rows(list.uniformCount());
        std::vector<DisplayList::MeshBinding> bindings(list.uniformCount());
        list.writeMeshStream(rows.data(), bindings.data());
        std::vector<Triangle> out;
        for (const auto& d : list.draws()) {
            if (d.kind != DrawKind::Mesh) continue;
            const auto* b = Meshes().get(d.mesh.geometry);
            CHECK(b != nullptr && b->parts.empty());
            if (!b) continue;
            const auto* v = reinterpret_cast<const MeshVertex*>(b->vertices.data());
            for (uint32_t k = d.mesh.firstIndex; k + 2 < d.mesh.firstIndex + d.mesh.indexCount; k += 3) {
                Triangle t{};
                t.state = d.state;
                for (int n = 0; n < 3; ++n) std::memcpy(t.pos[n], v[b->indices[k + n]].pos, sizeof t.pos[n]);
                const unsigned slot = v[b->indices[k]].flags >> meshTransformShift;
                CHECK(slot < d.mesh.objects && slot == (v[b->indices[k + 2]].flags >> meshTransformShift));
                t.row = rows[d.mesh.uniform + slot];
                out.push_back(t);
            }
        }
        return out;
    };
    DisplayList separate, merged;
    meshBatchLimit = 32;
    repeatMeshes = false;
    sc.Render(separate, {}, nullptr);
    repeatMeshes = true;
    sc.Render(merged, {}, nullptr);
    const auto a = expand(separate), b = expand(merged);
    CHECK(a.size() == size_t(2 * count) && a.size() == b.size());
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        CHECK(a[i].state == b[i].state && !std::memcmp(a[i].pos, b[i].pos, sizeof a[i].pos) &&
              !std::memcmp(&a[i].row, &b[i].row, sizeof a[i].row));
    CHECK(separate.draws().size() == size_t(count));
    // 32 + 8 objects
    size_t meshes = 0, objects = 0;
    for (const auto& d : merged.draws())
        if (d.kind == DrawKind::Mesh) ++meshes, objects += d.mesh.objects;
    CHECK(meshes == 2 && objects == size_t(count));
    CHECK(g->repeat != 0 && c->repeat != 0);
    meshBatchLimit = 0;
}

int main() {
    OrderedDecalRuns();
    RepeatedDynamicMeshes();
    MeshIndices();
    RigidUpload();
    PaletteUpload();
    IndexedShadows();
    MeshBatches();
    SurfaceLifetime();
    SceneUploads();
    TransparentDepth();
    Viewport();
    Inverse();
    Materials();
    Sort();
    Lights();
    PassStates();
    MeshPath();
    ReplaceTextureTest();
    PictureEffects();
    ImmediatePolygons();
    FogLock();
    FadedBucket();
    ObjectVisibility();
    RigidVisibility();
    SharedRootVisibility();
    BoxPlaneOrder();
    BoxVisibility();
    LightingHook();
    SkippedLighting();
    TrackedLighting();
    if (g_failures == 0) std::puts("scene_tests: ok");
    return g_failures;
}
