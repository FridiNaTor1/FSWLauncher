#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"

#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static unsigned char g__lightLUT[GFXMODE_COUNT][5] = {{0, 7, 8, 9, 10}, {1, 1, 1, 1, 1}, {2, 11, 12, 13, 14},
        {3, 3, 3, 3, 3}, {4, 15, 16, 17, 18}, {5, 5, 5, 5, 5}, {6, 6, 6, 6, 6}, {19, 20, 21, 22, 23}, {24, 25, 26, 27, 28},
        {29, 30, 31, 32, 33}};
static TGfxMode g__prioModeLUT[13] = {GFXMODE_COLOR, GFXMODE_COLOR, GFXMODE_NORMAL, GFXMODE_NORMAL,
        GFXMODE_NORMAL, GFXMODE_NORMAL, GFXMODE_NORMAL, GFXMODE_NORMAL, GFXMODE_NORMAL, GFXMODE_NORMAL,
        GFXMODE_NORMAL, GFXMODE_NORMAL, GFXMODE_NORMAL};
bool g_DebugBufferingAllowed = true;
static MtlPrio g_MtlPrioSetup[34] = {MtlPrio(MTL_TYPE_GENERIC, 0), MtlPrio(MTL_TYPE_NORMAL, 1),
        MtlPrio(MTL_TYPE_NORMAL_AMBIENT, 2), MtlPrio(MTL_TYPE_ENVMAP, 3), MtlPrio(MTL_TYPE_BUMP, 4),
        MtlPrio(MTL_TYPE_BUMPSKIN, 5), MtlPrio(MTL_TYPE_SKIN, 6), MtlPrio(MTL_TYPE_SKIN_AMBIENT, 7),
        MtlPrio(MTL_TYPE_ANIMATED, 8), MtlPrio(MTL_TYPE_SCROLLING, 9), MtlPrio(MTL_TYPE_DECAL, 10),
        MtlPrio(MTL_TYPE_DECAL_CLAMP, 11), MtlPrio(MTL_TYPE_SCROLLING_DECAL, 12), MtlPrio(MTL_TYPE_ANIMATED_DECAL,
        13), MtlPrio(MTL_TYPE_EMISSIVE, 14), MtlPrio(MTL_TYPE_ALPHATEST, 15), MtlPrio(MTL_TYPE_SKIN_ALPHATEST, 16),
        MtlPrio(MTL_TYPE_ALPHAKILL, 17), MtlPrio(MTL_TYPE_ALPHAADD, 18), MtlPrio(MTL_TYPE_WINDOW, 19),
        MtlPrio(MTL_TYPE_ALPHABLEND, 20), MtlPrio(MTL_TYPE_ALPHA_AMBIENT, 21), MtlPrio(MTL_TYPE_HEAT, 22),
        MtlPrio(MTL_TYPE_BLUR, 23), MtlPrio(MTL_TYPE_BUMPSPEC, 24), MtlPrio(MTL_TYPE_BUMPSPECSKIN, 25),
        MtlPrio(MTL_TYPE_SPECSKIN, 26), MtlPrio(MTL_TYPE_SPEC, 27), MtlPrio(MTL_TYPE_DMG, 28),
        MtlPrio(MTL_TYPE_FLESH, 29), MtlPrio(MTL_TYPE_BUMPFLESH, 30), MtlPrio(MTL_TYPE_WATER, 31),
        MtlPrio(MTL_TYPE_VOLUMETRIC, 32), MtlPrio(MTL_TYPE_CUSTOM, 33)};
static ZeroTextureStage g_TexStatesBorderVol[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, 8355711), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroRenderState g_DefaultNMRStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState ffpStates[13] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771), ZeroRenderState(ZERO_RENDERSTATE_SHADEMODE, 7425),
        ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2304), ZeroRenderState(ZERO_RENDERSTATE_ZBIAS, 0),
        ZeroRenderState(ZERO_RENDERSTATE_DIFFUSEMATERIALSOURCE, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage ffpStage0[14] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS,
        0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
static uint32_t g_MtlPrio[34];
ZeroTexGroup *XBMaterial::s_pLightmap;
ZeroTexGroup *XBMaterial::s_pDiffuseTexGroups[4];
ZeroStateGroup *XBMaterial::s_pDiffuseStateGroups[4];
ZeroStateGroup *XBMaterial::s_pDiffuseStateGroupsNM[3];
ZeroTexGroup *XBMaterial::s_pSpecTexGroups[4];
ZeroStateGroup *XBMaterial::s_pSpecStateGroups[4];
XBShader *XBBlurMaterial::s_pShader[2];
ZeroStateGroup *XBScrollingMaterial::s_pAlpha;
ZeroStateGroup *XBScrollingMaterial::s_pSolid;
ZeroStateGroup *XBScrollingMaterial::s_pAlphaDecal;
ZeroStateGroup *XBScrollingMaterial::s_pSolidDecal;
const ZeroRttiInfo XBMaterial::rtti("XBMaterial");

XBShaderGroup::XBShaderGroup() : _lpShaders{} {}

XBShader *XBShaderGroup::getShader(TGfxMode mode, uint32_t dwNumLights) const {
    return _lpShaders[g__lightLUT[mode][dwNumLights]];
}

void XBShaderGroup::setShader(XBShader *lpShader, TGfxMode mode, uint32_t dwNumLights) {
    XBShader *&shader = _lpShaders[g__lightLUT[mode][dwNumLights]];
    if (shader != lpShader)
        _Known.Change();
    shader = lpShader;
}

void XBShaderGroup::setShaders(XBShader *lpShader0, XBShader *lpShader1, XBShader *lpShader2, XBShader *lpShader3,
        XBShader *lpShader4, TGfxMode mode) {
    setShader(lpShader0, mode, 0);  // inlined
    setShader(lpShader1, mode, 1);
    setShader(lpShader2, mode, 2);
    setShader(lpShader3, mode, 3);
    setShader(lpShader4, mode, 4);
}

XBMaterial::XBMaterial() : _Caps{}, _Prio{}, _Bucket(0), _dwFlags(0) {
    UpdatePrio(3);
}

XBMaterial::XBMaterial(const XBMaterial &Mtl) = default;

// Every figure has materials of its own, and they go with it: only their draws are forgotten then
XBMaterial::~XBMaterial() {
    if (_Known.Stands() || !(_Known.IsSet() || _ShaderGroup._Known.IsSet()))
        return;
    XBKnownDraws::Get().Gone(*this);
    _Known.Leave(), _ShaderGroup._Known.Leave();
}

void XBMaterial::UpdatePrio(uint32_t Bucket) {
    const XBShader *shader = _ShaderGroup.getShader(g__prioModeLUT[Bucket], 0);
    _Prio.State.Prio4 = _pStateGroups[0] ? _pStateGroups[0]->_Key & 0x3f : 0;
    _Prio.State.Prio3 = _pTexGroups[0] ? _pTexGroups[0]->_ID & 0x3ff : 0;
    _Prio.State.Prio2 = 0;
    _Prio.State.Prio1 = shader ? shader->_Key & 0xff : 0;
    _Bucket = Bucket;
}

uint32_t XBMaterial::GetRenderPriority(ZeroObject &Obj, unsigned int &bucket, bool bMerged) {
    const ZeroVideo *video = ZeroVideo::GetVideo();
    if (_dwFlags & 2) {
        bucket = _Bucket;
    } else if (Obj._pMesh->_Flags & 1) {
        bucket = 2;
    } else if (_Bucket == 6 || _Bucket == 10) {
        _Prio.Value = ZeroVideo::GetVideo()->CalcDepthPrio(Obj._WorldMtx.posit___);
        bucket = _Bucket;
    } else if (video->_TweakColor.a != 0xff) {
        bucket = 7;
    } else {
        // Those of one state and shader: by the object, or by the number of the lights on it. Merged things of several
        // objects draw together. The original takes bits 4 to 11 of the object's address: which of two layers in one plane is
        // drawn last was chance there. The order in which they were made is the same in every run
        if (_dwFlags & 1 && !bMerged)
            _Prio.State.Prio2 = Obj._nNumber & 0xff;
        else
            _Prio.State.Prio2 = static_cast<uint32_t>(video->_Lighting[video->_nLighting]._nLights & 0xff);
        bucket = _Bucket;
    }
    return _Prio.Value;
}

// Fewer lights than asked for when there is no program for so many
void XBMaterial::SetLightShaders(TGfxMode Mode, XBShader *pShader, uint32_t ShaderCode) {
    XBShaderFactory &factory = XBShaderFactory::Get();
    XBShader *shaders[5] = {pShader};
    for (uint32_t i = 1; i < 5; i++) {
        shaders[i] = factory.FindShader(ShaderCode | i << 16);
        if (!shaders[i])
            shaders[i] = shaders[i - 1];
    }
    _ShaderGroup.setShaders(shaders[0], shaders[1], shaders[2], shaders[3], shaders[4], Mode);
}

void XBMaterial::InitAll() {
    for (const MtlPrio &prio : g_MtlPrioSetup)
        g_MtlPrio[prio.MtlType] = prio.Prio;
    // The group with 1..4 volume textures of the lights' attenuation and the one with the normaliser in front of them.
    // Both were tables of functions the programs now calculate, so the groups are empty.
    for (ZeroTexGroup *&group : s_pDiffuseTexGroups)
        group = g_pDefaultTexGroup;
    for (ZeroTexGroup *&group : s_pSpecTexGroups)
        group = g_pDefaultTexGroup;
    const auto states = [](ZeroRenderState *render, ZeroTextureStage *t0, ZeroTextureStage *t1, ZeroTextureStage *t2,
                                ZeroTextureStage *t3) { return ZeroStateGroup::Create(8, render, t0, t1, t2, t3); };
    ZeroTextureStage *volume = g_TexStatesBorderVol, *clamp = g_TexStatesClamp, *wrap = g_TexStatesWrap;
    s_pDiffuseStateGroups[0] = states(g_DefaultRStates, clamp, volume, nullptr, nullptr);
    s_pDiffuseStateGroups[1] = states(g_DefaultRStates, clamp, volume, volume, nullptr);
    s_pDiffuseStateGroups[2] = states(g_DefaultRStates, clamp, volume, volume, volume);
    s_pDiffuseStateGroups[3] = states(g_DefaultRStates, volume, volume, volume, volume);
    s_pDiffuseStateGroupsNM[0] = states(g_DefaultNMRStates, wrap, volume, nullptr, nullptr);
    s_pDiffuseStateGroupsNM[1] = states(g_DefaultNMRStates, wrap, volume, volume, nullptr);
    s_pDiffuseStateGroupsNM[2] = states(g_DefaultNMRStates, wrap, volume, volume, volume);
    s_pSpecStateGroups[0] = states(g_DefaultRStates, wrap, clamp, clamp, wrap);
    for (int i = 1; i < 4; i++)
        s_pSpecStateGroups[i] = states(g_DefaultRStates, clamp, clamp, volume, nullptr);
}

void XBMaterial::Cleanup() {
    s_pLightmap = nullptr;
}

// What the sun's or a lamp's shine adds: with alpha it also feeds the bloom
static ZeroRenderState specBloomRS[2] = {ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0x1010101),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState specNoBloomRS[2] = {ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0x10101),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

// The programs, textures and states of every pass, from the attributes. The original gives the stages of a lit pass a
// texture that normalises vectors (and one with a lamp's fall-off); the programs calculate both, so those stages stay
// empty here: "none" below.
void XBMaterial::Setup(ZeroStateGroup *pStates, bool bAlphaBlend, bool bAlphaTest, bool bDecal) {
    ZeroSurface *const none = nullptr;
    XBVideo *video = XBVideo::GetVideo();
    const uint32_t attribs = _AttribFlags;
    const uint8_t type = _Attrib.type;
    uint32_t env = type == MTL_TYPE_ENVMAP ? 0x4000u : attribs >> 2 & 0x4000;
    const uint32_t textured = _NumTextures ? 0x10u : 0u;
    uint32_t detail = (attribs & 0x20) << 22;
    uint32_t blend = (attribs & 8) << 20;
    const uint32_t gloss = attribs & 0x6000 ? 0x200000u : 0u;
    const uint32_t bump = (attribs & 0x80) << 15;
    const uint32_t envMap = type == MTL_TYPE_ENVMAP ? 0x200000u : 0u;
    uint32_t specMap = (attribs & 0x8000) << 5;
    const uint32_t alphaTest = bAlphaTest || (attribs & 0x200) ? 0x80u : 0u;
    const bool translucent = type == MTL_TYPE_ALPHABLEND || (attribs & 0x100);
    uint32_t spec = (attribs & 2) << 4;
    const uint32_t water = attribs & 0x4000000;
    const uint32_t flesh = attribs >> 15 & 0x8000;
    const uint32_t palette = (attribs & 0x1000) << 7;
    const uint32_t voxel = attribs >> 14 & 0x2000;
    const uint32_t scroll = type == MTL_TYPE_SCROLLING ? attribs >> 14 & 0x8000 : 0u;

    enum { SUN, BAKED, LIGHTMAP, UNLIT };
    uint32_t lighting, bucket = 0;
    switch (_Attrib.flags & 3) {
    case MTL_FLAG_LIGHTING_RT: lighting = SUN, bucket = 1; break;
    case MTL_FLAG_LIGHTING_VCOLOR: lighting = BAKED; break;
    case MTL_FLAG_LIGHTING_TEXTURE: lighting = LIGHTMAP; break;
    default: lighting = UNLIT, bucket = 3; break;
    }
    if (lighting == LIGHTMAP && !s_pLightmap) {
        ZeroTexGroup *group = _pTexGroups[0];
        ZeroSurface *lightmap = group->_pTextures[group->_nTextures - (env ? 2 : 1)];
        s_pLightmap = ZeroTexGroup::Create(&lightmap, lightmap ? 1 : 0);
    }
    // the stage of the lightmap, or of the normal map
    uint32_t stage = 0;
    if (lighting == LIGHTMAP)
        stage = static_cast<uint32_t>(_NumTextures - (env ? 2 : 1)) << 8;
    else if (bump && lighting != UNLIT)
        stage = static_cast<uint32_t>(_NumTextures - (env ? 1 : 0)) << 8;

    uint32_t skin = attribs >> 23 & 4;
    switch (type) {
    case MTL_TYPE_SKIN: case MTL_TYPE_SKIN_ALPHATEST: case MTL_TYPE_BUMPSKIN: case MTL_TYPE_BUMPSPECSKIN:
    case MTL_TYPE_SPECSKIN: case MTL_TYPE_SKIN_AMBIENT: skin = 4; break;
    default: break;
    }
    if (palette)
        skin = 0;

    uint32_t shadow = 0;  // the light with its shadows is in the screen's copy
    if (water) {
        bucket = 9;
    } else if (voxel) {
        bucket = 10;
    } else {
        if (bDecal && lighting != UNLIT)
            bucket = 4;
        else if (bAlphaBlend)
            bucket = 6;
        else if (env)
            bucket = 8;
        else if (type == MTL_TYPE_CUSTOM || type == MTL_TYPE_GENERIC)
            bucket = 3;
        else if (bAlphaTest)
            bucket = 5;
        if ((bucket == 1 || bucket == 4 || bucket == 5) && lighting != UNLIT)
            shadow = 8;
    }

    const uint32_t moves = scroll | palette | skin;
    uint32_t colour = lighting | moves | stage | envMap | blend | detail | textured | env;
    uint32_t ambient = 0x10000000 | (lighting == UNLIT ? 0 : lighting) | moves | stage | alphaTest;
    uint32_t lit = 0x30000000 | moves | shadow | bump | blend | detail | textured;
    uint32_t lamps = 0x20000000 | skin;
    if (!bDecal)
        lit &= ~bump;
    if (water || voxel) {
        colour = water ? water : voxel;
        blend = spec = specMap = env = detail = 0;
    } else if (env) {
        colour &= ~detail;
        if (translucent)
            colour = attribs & 0x4000 ? colour | 0x80 : colour & ~envMap;
    }
    if (bump) {
        if (lighting != UNLIT) {
            ambient |= bump;
            colour &= ~stage;
        }
    } else if (lighting != LIGHTMAP) {
        ambient &= ~stage;
        colour &= ~stage;
    }
    if (lighting == UNLIT)
        lit = colour;
    if (scroll && !alphaTest && !bump)
        ambient &= ~scroll;
    if (lighting == LIGHTMAP) {
        if (blend && stage < 0x200) {
            colour &= ~blend;
            lit &= ~blend;
        }
        if (bump || spec)
            colour |= stage;
    }
    if (scroll && (lighting == LIGHTMAP || lighting == BAKED)) {
        if (bucket == 6)
            colour |= 0x40;
        else if (bucket == 4)
            lit |= 0x40;
    }
    if (bucket != 6) {
        if (colour == 0x10)
            colour = 0x8000;
        if (bucket != 4 && lighting != UNLIT)
            colour |= 0x200000;
    }

    XBShaderFactory &factory = XBShaderFactory::Get();
    const auto all = [this](XBShader *shader, TGfxMode mode) {
        _ShaderGroup.setShaders(shader, shader, shader, shader, shader, mode);  // inlined
    };
    XBShader *const colourShader = factory.FindShader(colour);
    XBShader *const litShader = factory.FindShader(lit);
    all(factory.FindShader(ambient), GFXMODE_AMBIENT);
    all(factory.FindShader(0x40000000 | skin), GFXMODE_SHADOWVOLUME);
    SetLightShaders(GFXMODE_NORMAL, colourShader, colour);
    if (bucket == 0) {
        all(litShader, GFXMODE_COLOR);
        if (bump)
            lamps |= stage | bump;
        SetLightShaders(GFXMODE_LIGHT, colourShader, lamps);
    } else {
        all(nullptr, GFXMODE_LIGHT);
        all(nullptr, GFXMODE_COLOR);
        SetLightShaders(GFXMODE_COLOR_FB, litShader, lit);
    }
    for (uint32_t &caps : _Caps)
        caps = 0;
    _fvf = colourShader ? colourShader->_pVSH->_ZeroFmt : 0x10000;

    ZeroTextureStage *const wrap = g_TexStatesWrap, *const clamp = g_TexStatesClamp;
    ZeroRenderState *const render = pStates->_pRStates;
    const auto states = [render](ZeroTextureStage *t0, ZeroTextureStage *t1 = nullptr, ZeroTextureStage *t2 = nullptr,
                                ZeroTextureStage *t3 = nullptr) { return ZeroStateGroup::Create(8, render, t0, t1, t2,
                                        t3); };
    ZeroTextureStage *const *own = pStates->_pTStates;
    ZeroSurface *const lightmap = s_pLightmap ? s_pLightmap->_pTextures[0] : nullptr;
    ZeroTexGroup *base = _pTexGroups[0];
    // The base textures with one more behind them
    const int count = (textured ? 1 : 0) + (detail ? 1 : 0) + (blend ? 1 : 0);
    const auto baseAnd = [&base, count](ZeroSurface *last) {
        ZeroSurface *const *t = base->_pTextures;
        return count == 1 ? ZeroTexGroup::Create(t[0], last, nullptr, nullptr)
               : count == 2 ? ZeroTexGroup::Create(t[0], t[1], last, nullptr)
                            : ZeroTexGroup::Create(t[0], t[1], t[2], last);
    };
    const auto baseStates = [&]() {
        return count == 1 ? states(own[0], clamp) : count == 2 ? states(own[0], own[1], clamp) : states(own[0], own[1],
                own[2], clamp);
    };

    if (lighting == SUN && !env && !water && !voxel) {
        _pTexGroups[0] = count ? baseAnd(none) : ZeroTexGroup::Create(none, none, none, none);
        _pStateGroups[0] = count ? baseStates() : states(clamp);
    } else if (blend) {
        _pTexGroups[0] = ZeroTexGroup::Create(base->_pTextures[0], base->_pTextures[1], base->_pTextures[2], none);
    } else if (lighting == LIGHTMAP && (bump || spec)) {
        _pTexGroups[0] = detail ? ZeroTexGroup::Create(base->_pTextures[0], base->_pTextures[1], lightmap, nullptr)
                                : ZeroTexGroup::Create(base->_pTextures[0], lightmap, nullptr, nullptr);
    } else {
        SetStateGroup(pStates);
    }
    base = _pTexGroups[0];

    if (bucket == 0) {
        if (!bump) {
            ZeroStateGroup *lights = ZeroStateGroup::Create(_Attrib.flags, s_pDiffuseStateGroups[3]);
            for (int i = 4; i < 8; i++) {
                _pTexGroups[i] = s_pDiffuseTexGroups[i == 7 ? 3 : 2];
                _pStateGroups[i] = lights;
            }
            _pTexGroups[1] = ZeroTexGroup::Create(nullptr, none, lightmap, none);
            _pStateGroups[1] = states(wrap, clamp, clamp, clamp);
        } else {
            ZeroSurface *normals = _pTexGroups[2]->_pTextures[1];
            ZeroTexGroup *textures = ZeroTexGroup::Create(normals, none, none, none);
            ZeroStateGroup *lights = ZeroStateGroup::Create(_Attrib.flags, s_pDiffuseStateGroupsNM[2]);
            for (int i = 4; i < 8; i++) {
                _pTexGroups[i] = textures;
                _pStateGroups[i] = lights;
            }
            _pTexGroups[1] = ZeroTexGroup::Create(alphaTest ? base->_pTextures[0] : nullptr, normals, lightmap, none);
            _pStateGroups[1] = states(wrap, wrap, clamp, clamp);
        }
    } else if (shadow) {
        ZeroTexGroup *textures = nullptr;
        ZeroStateGroup *group = nullptr;
        ZeroSurface *const *t = base->_pTextures;
        ZeroSurface *screen = bucket == 4 ? video->_pBlurTexture : video->GetScreenCopy();
        if (bucket == 4 && bump) {
            group = pStates;
            const bool solid = !translucent && !alphaTest;
            textures = detail ? ZeroTexGroup::Create(t[0], t[1], t[2], screen) : ZeroTexGroup::Create(t[0], t[1],
                    screen, none);
            if (solid)
                group = detail ? states(own[0], own[1], own[2], clamp) : states(own[0], own[1], clamp, clamp);
        } else if (count) {
            textures = baseAnd(screen);
            group = baseStates();
        }
        _pTexGroups[3] = textures;
        _pStateGroups[3] = group;
        ZeroSurface *normals = bump ? _pTexGroups[2]->_pTextures[1] : nullptr;
        if (bucket == 1) {
            _pTexGroups[1] = bump ? ZeroTexGroup::Create(nullptr, normals, none,
                    none) : video->_pTexGroups[XBVIDEO_TEX_NORMALIZER];
            _pStateGroups[1] = bump ? states(nullptr, wrap, clamp, clamp) : states(clamp);
        } else if (bucket == 5) {
            if (bump) {
                _pTexGroups[1] = ZeroTexGroup::Create(t[0], normals, lighting == LIGHTMAP ? lightmap : none, none);
                _pStateGroups[1] = states(own[0], wrap, clamp, clamp);
            } else if (lighting == LIGHTMAP || lighting == BAKED) {
                _pTexGroups[1] = ZeroTexGroup::Create(t[0], nullptr, lightmap, nullptr);
                _pStateGroups[1] = states(own[0], nullptr, clamp);
            } else {
                _pTexGroups[1] = ZeroTexGroup::Create(t[0], none, nullptr, nullptr);
                _pStateGroups[1] = states(own[0], clamp);
            }
        }
    } else {
        _pStateGroups[5] = states(clamp);
        _pTexGroups[5] = s_pLightmap;
    }

    all(nullptr, GFXMODE_SPECULAR);
    if (spec) {
        // the exponent: 1..4 one, 8 two, 16 and 32 the third program
        const uint32_t power = _Attrib.arg == 8 ? 0x2000000u : _Attrib.arg == 16 || _Attrib.arg == 32 ? 0x3000000u
                : 0x1000000u;
        static const uint32_t stages[3] = {0, 0x800, 0x1000};
        const uint32_t where = lighting == LIGHTMAP ? stage : stages[(detail ? 1 : 0) + (blend ? 1 : 0)];
        XBShader *shader = factory.FindShader(where | moves | power | lighting | bump | specMap | gloss | 0x20);
        _pStateGroups[2] = ZeroStateGroup::Modify(states(wrap, bump ? wrap : clamp, clamp, clamp),
                attribs & 0x80000000 ? specBloomRS : specNoBloomRS);
        all(shader, GFXMODE_SPECULAR);
    }
    SetupWhole(pStates, bucket, detail != 0, lighting == LIGHTMAP ? lightmap : nullptr, bump ? _pTexGroups[2]->_pTextures[1] : nullptr);
    if (flesh) {
        const uint8_t arg = _Attrib.arg;
        const uint32_t power = arg == 1 || arg == 2 || arg == 4 ? 0x1000000u : arg == 8 ? 0x2000000u : 0x3000000u;
        all(factory.FindShader(power | skin | bump | 0x8020), GFXMODE_SPECULAR);
        _pStateGroups[2] = states(wrap, bump ? wrap : clamp, clamp, clamp);
        _pTexGroups[2] = ZeroTexGroup::Create(_pTextures[0], bump ? _pTextures[1] : none, none, video->GetScreenCopy());
        UpdatePrio(11);
        return;
    }
    UpdatePrio(bucket);
}

void XBMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo::GetVideo()->Draw(Desc);
}

bool XBMaterial::IsFixedPipeline() {
    return (_dwFlags & 4) != 0;  // inlined
}

uint32_t XBMaterial::GetCaps() const {
    return _Caps[ZeroVideo::GetVideo()->_GfxMode];  // inlined
}

uint32_t XBMaterial::GetStatePrio() const {
    return _Prio.Value;  // inlined
}

XBShader *XBMaterial::GetShader(uint32_t nLights) const {
    return _ShaderGroup.getShader(ZeroVideo::GetVideo()->_GfxMode, nLights);  // inlined
}

void XBMaterial::SetShader(XBShader *pShader, TGfxMode mode, uint32_t nLights) {
    _ShaderGroup.setShader(pShader, mode, nLights);  // inlined
}

uint32_t XBMaterial::GetFlagsXB() {
    return _dwFlags;  // inlined
}

ZeroTexGroup *XBMaterial::GetLightmap() {
    return s_pLightmap;  // inlined
}

uint32_t XBMaterial::GetBucket() {
    return _Bucket;
}

void XBMaterial::OverrideBucket(uint32_t bucket) {
    _Bucket = bucket;
}

bool XBMaterial::IsTypeID(CRC idcrc) const {
    return idcrc == rtti.typeId || idcrc == ZeroUnknown::rtti.typeId;
}

CRC XBMaterial::GetTypeID() const {
    return rtti.typeId;
}

CRC XBMaterial::GetRttiTypeID() {
    return rtti.typeId;  // inlined
}

void XBGenericMaterial::Create(const ZeroMaterialDesc &Desc) {
    _dwFlags = 4;
    ZeroMaterial::Create(Desc);
    SetStateGroup(ZeroStateGroup::Create(0, ffpStates, ffpStage0, nullptr, nullptr, nullptr));
}

// Drawn without a shader: the vertex colour, with the texture as stage 0 tells
void XBGenericMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo::GetVideo()->Draw(Desc);
}

MtlPrio::MtlPrio(MaterialTypes type, uint32_t prio) : MtlType(type), Prio(prio) {}  // inlined

XBGenericMaterial::XBGenericMaterial() {}

XBGenericMaterial::XBGenericMaterial(const XBGenericMaterial &) = default;

ZeroUnknown *XBGenericMaterial::CreateClone() {
    return new XBGenericMaterial(*this);
}

XBCustomMaterial::XBCustomMaterial() {}

XBCustomMaterial::XBCustomMaterial(const XBCustomMaterial &) = default;

ZeroUnknown *XBCustomMaterial::CreateClone() {
    return new XBCustomMaterial(*this);
}

XBWaterMaterial::XBWaterMaterial() {}

XBWaterMaterial::XBWaterMaterial(const XBWaterMaterial &) = default;

ZeroUnknown *XBWaterMaterial::CreateClone() {
    return new XBWaterMaterial(*this);
}

XBVolumetricMaterial::XBVolumetricMaterial() {}

XBVolumetricMaterial::XBVolumetricMaterial(const XBVolumetricMaterial &) = default;

ZeroUnknown *XBVolumetricMaterial::CreateClone() {
    return new XBVolumetricMaterial(*this);
}

XBSpecMaterial::XBSpecMaterial() {}

XBSpecMaterial::XBSpecMaterial(const XBSpecMaterial &) = default;

ZeroUnknown *XBSpecMaterial::CreateClone() {
    return new XBSpecMaterial(*this);
}

XBDamageMaterial::XBDamageMaterial() {}

XBDamageMaterial::XBDamageMaterial(const XBDamageMaterial &) = default;

ZeroUnknown *XBDamageMaterial::CreateClone() {
    return new XBDamageMaterial(*this);
}

XBBumpMaterial::XBBumpMaterial() {}

XBBumpMaterial::XBBumpMaterial(const XBBumpMaterial &) = default;

ZeroUnknown *XBBumpMaterial::CreateClone() {
    return new XBBumpMaterial(*this);
}

XBSkinMaterial::XBSkinMaterial() {}

XBSkinMaterial::XBSkinMaterial(const XBSkinMaterial &) = default;

ZeroUnknown *XBSkinMaterial::CreateClone() {
    return new XBSkinMaterial(*this);
}

XBNormalMaterial::XBNormalMaterial() {}

XBNormalMaterial::XBNormalMaterial(const XBNormalMaterial &) = default;

ZeroUnknown *XBNormalMaterial::CreateClone() {
    return new XBNormalMaterial(*this);
}

XBDecalMaterial::XBDecalMaterial() {}

XBDecalMaterial::XBDecalMaterial(const XBDecalMaterial &) = default;

ZeroUnknown *XBDecalMaterial::CreateClone() {
    return new XBDecalMaterial(*this);
}

XBAlphaMaterial::XBAlphaMaterial() {}

XBAlphaMaterial::XBAlphaMaterial(const XBAlphaMaterial &) = default;

ZeroUnknown *XBAlphaMaterial::CreateClone() {
    return new XBAlphaMaterial(*this);
}

XBScrollingMaterial::XBScrollingMaterial() : _dwScrollFlags(0), _dwScrollDiffuse_Detail(0), _dwScrollSpec_Bump(0) {}

XBScrollingMaterial::XBScrollingMaterial(const XBScrollingMaterial &) = default;

ZeroUnknown *XBScrollingMaterial::CreateClone() {
    return new XBScrollingMaterial(*this);
}

XBAnimatedMaterial::XBAnimatedMaterial() {}

ZeroUnknown *XBAnimatedMaterial::CreateClone() {
    return new XBAnimatedMaterial(*this);
}

XBEnvMaterial::XBEnvMaterial() {}

XBEnvMaterial::XBEnvMaterial(const XBEnvMaterial &) = default;

ZeroUnknown *XBEnvMaterial::CreateClone() {
    return new XBEnvMaterial(*this);
}

XBBlurMaterial::XBBlurMaterial() : _Power(0.0f) {}

XBBlurMaterial::XBBlurMaterial(const XBBlurMaterial &) = default;

}  // namespace fswth
