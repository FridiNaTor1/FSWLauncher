// Every program the materials can ask for on the PS Vita, a number each (graphicxb/gxm/programs.h), as a source for
// the compiled ones (tools/vita/th-shaders.py).
//   th_program_list > fswth/libraries/graphic/graphicxb/gxm/programs.txt
#include <cstdio>
#include <map>
#include <set>

#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/effects/xbeffects/HeatEffect.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/gxm/programs.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/runtime/picture.h"
#include "fswth/sky/SkyDome.h"
#include "fswth/sky/SkyFlat.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sky/SkyPlanet.h"

using namespace fswth;
using namespace fswth::gxm_programs;

// The test of the alpha a material's states ask for (XBDrawState::Draw): "greater", 8: texels without alpha are left out
static int TestOf(const ZeroStateGroup &states) {
    int test = 0;
    for (const ZeroRenderState *s = states._pRStates; s && s->state != ZERO_RENDERSTATE_END; s++)
        if (s->state == ZERO_RENDERSTATE_ALPHATESTENABLE)
            test = (test & 8) | (s->value ? 1 : 0);
    for (const ZeroTextureStage *s = states._pTStates[0]; s && s->op != ZERO_TEXTURESTAGE_END; s++)
        if (s->op == ZERO_TEXTURESTAGE_ALPHAKILL)
            test = (test & 1) | (s->value ? 8 : 0);
    return test;
}

// The bits of that test and of what `short_programs` may leave of it (XBDrawState.cpp, WithoutNeedless): one question, or none
static uint32_t WithShorter(int test) { return 1u << test | 1u << (test & 8) | 1u << (test & 7) | 1u; }

int main() {
    picture::g_Options.onePass = true;
    // The video makes those of the tables, the rest have an owner each
    (new XBVideo)->Create(ZeroVideoDesc(nullptr), true, false);
    CUIFont::InitShaders();
    CDecalManager::Get().InitShaders();
    XBHeatEffect::Get();
    XBMovieEffect::Get();
    CScreenBloom::Get().initShaders();
    CSkyDomeEnvironment::Get().init();
    SkyFlat::Build();
    SkyDome::Build();
    SkyPlanet::Build();
    XBCustomMaterial quads;  // SceneManager's
    quads.AttachShader(VSH2D_T1, &PSH_FogQuad, 0);
    quads.AttachShader(VSH_SHADOWQUAD_SUN2, PSH_SHADOWQUAD_SUN2);
    static const PixelProgram black = {GPU_SHADER_ZERO, PIXEL_BLACK, 0};
    quads.AttachShader(VSH2D_T1, &black, 0);

    // The tests that come with a program, a bit each; from 16 on with the alpha 0 (or a wall's) written
    constexpr uint32_t PLAIN = 1u << 0 | 1u << 1 | 1u << 8 | 1u << 9, EMPTY = PLAIN << 16;
    std::map<XBShader *, uint32_t> tests;

    // The materials put the programs of the one-pass way together when they are made: one of every kind that is lit
    ZeroSurface *surface = XBVideo::GetVideo()->GetBlurTexture();
    ZeroSurface *const textures[8] = {surface, surface, surface, surface, surface, surface, surface, surface};
    const uint32_t speeds[3] = {};
    for (int lighting : {0, +MTL_FLAG_LIGHTING_RT, +MTL_FLAG_LIGHTING_VCOLOR, +MTL_FLAG_LIGHTING_TEXTURE})
        for (MaterialTypes type : {MTL_TYPE_NORMAL, MTL_TYPE_SPEC, MTL_TYPE_BUMP, MTL_TYPE_BUMPSPEC, MTL_TYPE_SKIN, MTL_TYPE_BUMPSKIN,
                     MTL_TYPE_SPECSKIN, MTL_TYPE_BUMPSPECSKIN, MTL_TYPE_DECAL, MTL_TYPE_ALPHATEST, MTL_TYPE_SKIN_ALPHATEST})
            for (uint32_t bits = 0; bits < 256; bits++) {
                // a second texture, a normal map, several objects in one, holes; moving textures (and as a decal); of what
                // shines also a map for it, one more texture before the light map, and figures. Without a light it is what has
                // holes, by its type or by the flag alone (grass), or the plainest.
                const bool unlit = type == MTL_TYPE_ALPHATEST || type == MTL_TYPE_NORMAL || type == MTL_TYPE_SKIN_ALPHATEST || type == MTL_TYPE_SKIN;
                if ((!lighting && (!unlit || bits & 2)) || (bits & 192 && type != MTL_TYPE_SPEC))
                    continue;
                const uint32_t flags = (bits & 1 ? 0x20u : 0) | (bits & 2 ? 0x80u : 0) | (bits & 4 ? 0x1000u : 0) |
                                       (bits & 8 ? 0x200u : 0) | (bits & 16 ? 0x20000000u : 0) | (bits & 32 ? 0x400000u : 0) |
                                       (bits & 64 ? 0x4002u : 0) | (bits & 128 ? 0x2000000u : 0);
                const int count = 1 + (bits & 1 ? 1 : 0) + (bits & 2 ? 1 : 0) + (bits & 64 ? 1 : 0) + (lighting == MTL_FLAG_LIGHTING_TEXTURE ? 1 : 0);
                {
                    AttribData attrib(0u);
                    attrib.type = static_cast<unsigned char>(bits & 16 ? MTL_TYPE_SCROLLING : type);
                    attrib.flags = static_cast<unsigned char>(lighting);
                    const auto *material = static_cast<XBMaterial *>(XBVideo::GetVideo()->ConstructMaterial(
                            ZeroMaterialDesc(CRC("whole"), attrib, flags, textures, count), ZeroColor::WHITE, bits & 16 ? speeds : nullptr));
                    // Decals keep the alpha, and so does what has holes if it blends as well (some figures' parts do)
                    const uint32_t bucket = material->_Bucket, test = WithShorter(TestOf(*material->_pStateGroups[8]));
                    const bool kept = bucket == 4 || bucket == 5, emptied = bucket == 0 || bucket == 1 || bucket == 0xb || bucket == 5;
                    for (uint32_t i = 0; i < 5 && (kept || emptied); i++) {
                        tests[material->_ShaderGroup.getShader(GFXMODE_WHOLE, i)] |= (kept ? test : 0) | (emptied ? test << 16 : 0);
                        tests[material->_ShaderGroup.getShader(GFXMODE_SHADE, i)] |= (kept ? 1u : 0) | (emptied ? 1u << 16 : 0);
                        tests[material->_ShaderGroup.getShader(GFXMODE_COVERED, i)] |= 1u << 16;
                    }
                    if (bucket == 4)  // one that hides all it lies on
                        tests[material->_ShaderGroup.getShader(GFXMODE_WHOLE, 0)] |= 1u << 16;
                }
            }
    const CSkyDomeEnvironment &sky = CSkyDomeEnvironment::Get();
    for (XBShader *shader : {sky._lpATM_T1_Sun, sky._lpATM_T1_VL_Own, sky._lpATM_T1_TL_Own})
        tests[shader] = PLAIN | EMPTY;
    for (const auto &dome : sky._lpDome)
        for (XBShader *shader : dome)
            tests[shader] |= 1;
    tests[XBShaderFactory::Get().FindWholeDecal(XBShaderFactory::Get().FindShader(VSH_FB_T1_L0_RGB, PSH_FB_T1_DIFFUSE), nullptr)] = PLAIN;

    std::set<uint64_t> keys;
    const auto Insert = [&](uint32_t program) {
        if (!program)
            return;
        for (uint64_t key : gxm_programs::KeyOf(fsw::gpu::Get().Programs()[program]))
            keys.insert(key);
    };
    const auto Add = [&](XBShader &shader) {
        // Those of the first pass, and those that only the one-pass way has
        const uint32_t kind = shader.GetID() >> 28, used = tests[&shader] | (kind == 1 ? PLAIN | EMPTY : kind == 7 ? 0 : PLAIN) |
                                                           (shader.IsShine() ? 1u << 16 : 0);
        for (int alphaTest = 0; alphaTest < 32; alphaTest++)
            for (int flat : {0, +XBShader::EVEN})
                if (const uint32_t program = used >> alphaTest & 1 && (!flat || shader.HasEven()) ? shader.GetProgram(alphaTest, flat) : 0) {
                    Insert(program);
                    Insert(XBShader::WithoutFog(program));
                }
    };
    for (auto &list : XBShaderFactory::Get()._pShaders)
        for (short i = 0; i < list.GetCount(); i++)
            Add(*list[i]);
    for (int i = 0; i < 8; i++)
        Add(*XBVideo::GetFixedShader((i & 1) != 0, (i & 2) != 0, (i & 4) != 0));
    for (uint64_t key : keys)
        std::printf("%016llx\n", static_cast<unsigned long long>(key));
}
