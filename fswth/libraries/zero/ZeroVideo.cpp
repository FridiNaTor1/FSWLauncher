#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/zero/ZeroVideo.h"

#include <algorithm>
#include <cfloat>
#include <utility>

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/managers/StandingScene.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"

namespace fswth {

int ZeroVideo::LastSlot;

ZeroTextureStage g_TexStatesWrap[7] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesMirror[7] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesBorder[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, -1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesBorderBlack[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesPointClamp[7] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesClamp[7] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesClampAlphaKill[8] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAKILL, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesDisable[3] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesVColorTexture[7] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage g_TexStatesVColor[7] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
uint32_t ZeroVideo::s_nRenderedObjects;
uint32_t ZeroVideo::s_nRenderedGeometries;
uint32_t ZeroVideo::s_nBoundingTests;
uint32_t ZeroVideo::s_lRenderTime;
ZeroStateGroup *g_pDefaultStates;
ZeroTexGroup *g_pDefaultTexGroup;
ZeroVideo *ZeroVideo::s_pVideo;
ZeroVideo *ZeroVideo::s_pSecond;
bool ZeroVideo::s_bMakesSecond;
bool ZeroStateGroup::_bUseGroup2;
ZeroList<ZeroObject> ZeroVideo::s_TempObjects;
ZeroList<ZeroObject>::Iterator ZeroVideo::s_CurrTempObject(ZeroVideo::s_TempObjects);
ZeroTextureStage g_TexStatesNop[1] = {ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroTextureStage *g_DefaultTStates = g_TexStatesNop;
ZeroRenderState g_DefaultRStates[1] = {ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroDynArray<ZeroStateGroup *,16> ZeroStateGroup::_StateGroups1;
ZeroDynArray<ZeroRenderState *,16> ZeroStateGroup::_RStates1;
ZeroDynArray<ZeroTextureStage *,16> ZeroStateGroup::_TStates1;
ZeroDynArray<ZeroStateGroup *,128> ZeroStateGroup::_StateGroups2;
ZeroDynArray<ZeroRenderState *,64> ZeroStateGroup::_RStates2;
ZeroDynArray<ZeroTextureStage *,64> ZeroStateGroup::_TStates2;
bool ZeroStateGroup::_bOwn;
ZeroDynArray<ZeroStateGroup *,128> ZeroStateGroup::_OwnGroups[2];

ZeroVideo::ZeroVideo() {
    win = nullptr;
    _nFrameNr = 0;
    _GfxMode = GFXMODE_NORMAL;
    _nSettings = Setting(SETTING_MODE, GFXMODE_NORMAL);
    _DebugFlags = 0;
    _nLighting = 0;
    _CurrLighting = 0;
    _bRenderingEnabled = true;
    _mProjMatrix = GetIdentityMatrix();
    _mViewMatrix = GetIdentityMatrix();
    _ViewProjMatrix = GetIdentityMatrix();
    _shadowScale = 0.25f;
    _pCamera = nullptr;
    _AmbientColor.Set(0.2f, 0.2f, 0.2f, 1.0f);
    _SunColor.Set(0.6f, 0.5f, 0.2f, 1.0f);
    _SunDir.Set(0.707f, -0.707f, 0.0f);
    _TweakSunDir = _SunDir;
    _SunColor2.Set(0.2f, 0.2f, 0.2f, 1.0f);
    _SunDir2.Set(-0.707f, -0.707f, 0.0f);
    _TweakColor = 0xffffffff;
    _MtlPaintOverride = 0;
    _MaxZ = 16777215.0f;
    (s_bMakesSecond ? s_pSecond : s_pVideo) = this;
    _pKnown = &XBKnownDraws::Get();
    _DirtyFlags = 0;
    _Width = 0;
    _Height = 0;
    opaqueIndex = translucentIndex = showShadows = 0;
    _scrollingOverride = FLT_MAX;
    _bIgnoreScrollingOverride = false;
    _DefaultLights[0]._Pos.Set(0.0f, 100.0f, 0.0f, 1000.0f);
    _DefaultLights[0]._Color.Set(0.8f, 0.8f, 0.8f, 1.0f);
    for (int i = 1; i < 4; i++) {
        _DefaultLights[i]._Pos.Set(0.0f, 0.0f, 0.0f, 1.0f);
        _DefaultLights[i]._Color.Set(0.0f, 0.0f, 0.0f, 1.0f);
    }
    for (int i = 0; i < 4; i++)
        _pDefaultLights[i] = &_DefaultLights[i];
    _ScreenGfx = GFX_SCREEN_DEPTHBLUR;
    for (bool &enable : _EnableGfx)
        enable = false;
    _EnableGfx[GFX_ENABLE_SHADOWS] = true;
    for (ZeroLighting &lighting : _Lighting) {
        lighting._nLights = 0;
        for (ZeroPointLight *&light : lighting._pLights)
            light = nullptr;
        lighting._SunColor.Set(0.0f, 0.0f, 0.0f, 0.0f);
    }
    // 0: out of the sun, 1: in the sun
    _Lighting[0]._SunColor.Set(0.0f, 0.0f, 0.0f, 1.0f);
    _Lighting[1]._SunColor = _SunColor;
    _bucketOverride = 0;
    _bOverrideBucket = false;
    _nDirtyRStates = 0;
    for (int &dirty : _nDirtyTStates)
        dirty = 0;
    _MtlAlphaBlend = _MtlZWriteEnable = _MtlCullMode = 0;
    _CommitFlags = 0;
    _TweakAlpha_ZWrite = 1;
    _TweakAlpha_CullMode = 0;
    _nUsedRegs = 0;
    _CurrTweakAlpha = false;
    for (float &blend : _DmgBlend)
        blend = 0.0f;
    _DmgBlendHW = 0.0f;
    _pCurrTex = nullptr;
    _pCurrStates = nullptr;
    _pCurrRStates = nullptr;
    for (ZeroTextureStage *&states : _pCurrTStates)
        states = nullptr;
    _pEasyPolyMaterial = nullptr;
    _nLighting = 2;
}

bool ZeroVideo::Create(const ZeroVideoDesc &Desc) {
    win = Desc._hWnd;
    return true;
}

void ZeroVideo::InitStates() {
    const CState initial = {1, 0, 0, 0, 0, static_cast<int>(0xdeadbeef)};
    for (CState &state : _RStates)
        state = initial;
    for (auto &stage : _TStates)
        for (CState &state : stage)
            state = initial;
    SetupDefaultStates();
    _MtlAlphaBlend = _RStates[ZERO_RENDERSTATE_ALPHABLENDENABLE]._Default;
    _MtlZWriteEnable = _RStates[ZERO_RENDERSTATE_ZWRITEENABLE]._Default;
    _MtlCullMode = _RStates[ZERO_RENDERSTATE_CULLMODE]._Default;
    _CommitFlags = 0;
    _nUsedRegs = 0;
    _nDirtyRStates = 0;
    _pCurrRStates = g_DefaultRStates;
    for (int i = 0; i < 4; i++) {
        _nDirtyTStates[i] = 0;
        _pCurrTStates[i] = g_DefaultTStates;
    }
    g_pDefaultStates = ZeroStateGroup::Create(MTL_FLAG_CUSTOM, g_DefaultRStates, nullptr, nullptr, nullptr, nullptr);
    ZeroSurface *const none[4] = {};
    g_pDefaultTexGroup = ZeroTexGroup::Create(none, 0);
    _TweakAlpha_CullMode = 0;
    _pCurrStates = g_pDefaultStates;
    _pCurrTex = g_pDefaultTexGroup;
    _TweakAlpha_ZWrite = 1;
}

void ZeroVideo::EasyScreenPoly(ZeroCamera *pCamera, float x, float y, float w, float h, const ZeroColor &color) {
    ZeroVideo *pVideo = GetVideo();
    if (!_pEasyPolyMaterial) {
        static ZeroRenderState renderstates[] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
                ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
                ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
                ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
        ZeroTextureStage stages[] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
                ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
                ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 2),
                ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 2),
                ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 2),
                ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
        ZeroStateGroup *pStates =
            ZeroStateGroup::Create(MTL_FLAG_CUSTOM, renderstates, stages, nullptr, nullptr, nullptr);
        _pEasyPolyMaterial =
            pVideo->CreateMaterial(ZeroMaterialDesc(CRC("EasyScreenMtl"), AttribData(0u), 0, nullptr, 0));
        _pEasyPolyMaterial->SetStateGroup(pStates);
    }
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    desc.format = 0x11;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(x, y, 0.0f, 1.0f);
    rec.AddVertexPos(x, y + h, 0.0f, 1.0f);
    rec.AddVertexPos(x + w, y, 0.0f, 1.0f);
    rec.AddVertexPos(x + w, y + h, 0.0f, 1.0f);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(color);
    desc.Unlock();
    pVideo->Render(desc, _pEasyPolyMaterial);
}

void ZeroVideo::ClearStatistics() {
    s_nRenderedObjects = 0;
    s_nRenderedGeometries = 0;
    s_nBoundingTests = 0;
}

void ZeroVideo::FlushLighting() {
    _CurrLighting = 0x201;
    _nLighting = 2;
    SubmitLighting(_pDefaultLights);
}

void ZeroVideo::SubmitLighting(ZeroPointLight **pLights) {
    _nLighting++;
    if (_nLighting >= 512) {
        _DebugFlags |= 1;
        _nLighting = 0;
        _nPictureLighting = 511;
        return;
    }
    _nMostLighting = std::max(_nMostLighting, _nLighting);
    _nPictureLighting = std::max(_nPictureLighting, _nLighting);
    ZeroLighting &lighting = _Lighting[_nLighting];
    lighting._nScene = 0;
    lighting._nLights = 0;
    for (int i = 0; i < 4; i++) {
        lighting._pLights[i] = pLights[i];
        if (pLights[i])
            lighting._nLights++;
    }
}

void ZeroVideo::SetLighting(unsigned short nLighting) {
    if (_CurrLighting != nLighting) {
        _CurrLighting = nLighting;
        _DirtyFlags |= 0x3e;
    }
}

void ZeroVideo::SetDefaultLighting(ZeroPointLight **pLights) {
    for (int i = 0; i < 4; i++)
        _pDefaultLights[i] = pLights[i];
}

void ZeroVideo::Submit(ZeroObject &Obj, short nPrim) {
    ZeroMesh *pMesh = Obj._pMesh;
    ZeroMaterial *pMaterial = pMesh->_paMaterials[nPrim];
    ZeroRenderDescriptor *pDesc = pMesh->GetPrimitiveEx(nPrim);
    unsigned int bucket;
    const uint32_t prio = pMaterial->GetRenderPriority(Obj, bucket, pDesc->_Order != 0);
    const unsigned int own = bucket;
    if (_bOverrideBucket)
        bucket = _bucketOverride;
    const short nLighting = static_cast<short>(pDesc->lightIndex < 3 ? _nLighting : pDesc->lightIndex);
    // Of those with the same key: things whose triangles lie next to each other are drawn together when they follow each other.
    // Where parts stand (StandingScene) no two are alike, or which of two layers in one plane is drawn last would hang on
    // whether they stand. Into the mirror no lamp shines
    const uint64_t number = picture::g_Options.standing ? Obj._nNumber & 0x3fffff : 0;
    const bool lamps = _Lighting[nLighting]._nLights && !(number && _bOverrideBucket);
    const uint64_t even = static_cast<const XBMaterial *>(pMaterial)->IsEven(*pDesc) ? ORDER_EVEN : 0;
    const uint64_t order = pDesc->_Order ? uint64_t{1} << 63 | static_cast<uint64_t>(lamps ? nLighting : 0) << ORDER_LAMP_SHIFT |
                    even | static_cast<uint64_t>(pDesc->_Order) << 22 | number
            : number ? even | number << 16 | static_cast<uint16_t>(nPrim) : 0;
    ZeroRenderItem &item = _Buckets[bucket].Add(prio, order);
    item._pObject = &Obj;
    item._nPrim = nPrim;
    item._Color = _TweakColor;
    item._DmgValue = _DmgBlend[3];
    item._SunDir = _TweakSunDir;
    item._MtlPaint = _MtlPaintOverride != 0 && pMaterial->_Diffuse != 0xffffffff ? _MtlPaintOverride
                                                                                 : pMaterial->_Diffuse;
    item._ScrollingOverride = _scrollingOverride;
    item._nLighting = nLighting;
    item._pDesc = _EnableGfx[GFX_ENABLE_CPUMESHPALETTE] ? nullptr : pDesc;
    item._pMaterial = static_cast<XBMaterial *>(pMaterial);
    item._nPlace = XBKnownDraws::NO_PLACE;
    item._nStanding = ZeroRenderItem::NOT_STANDING;
    item._pKnown = _pKnown->Find(item);
    pDesc->lightIndex = 1;
    if (_pTaken)
        _pTaken->parts.push_back({static_cast<uint8_t>(bucket), static_cast<uint8_t>(own), prio, order, &item - &ZeroBucket::s_Items[0]});
}

ZeroRenderItem &ZeroVideo::SubmitCallback(ZeroObject &Obj, uint32_t Bucket, uint32_t Prio) {
    if (_pTaken)
        _pTaken->whole = false;
    ZeroRenderItem &item = _Buckets[Bucket].Add(Prio);
    _Buckets[Bucket]._bCallbacks = true;
    item._nStanding = ZeroRenderItem::NOT_STANDING;
    item._pObject = &Obj;
    item._pDesc = nullptr;
    item._pMaterial = nullptr;
    item._pKnown = nullptr;
    item._nPlace = XBKnownDraws::NO_PLACE;
    item._nPrim = -1;
    item._Color = _TweakColor;
    item._MtlPaint = 0;
    item._SunDir.Set(0.0f, 0.0f, 0.0f);
    item._nLighting = _nLighting;
    item._DmgValue = _DmgBlend[3];
    item._ScrollingOverride = _scrollingOverride;
    item._bLitByPicture = false;
    return item;
}

void ZeroVideo::SetMatrices(const ZeroMatrix *pMatrices, int nCount) {
    SetMatrices(pMatrices, nCount, ZeroVector3(0.0f, 0.0f, 0.0f));
}

void ZeroVideo::SetMatrices(const ZeroMatrix *pMatrices, int nCount, const ZeroVector3 &Offset) {
    _nUsedRegs = 0;
    for (int n = 0; n < nCount; n++)
        SetMatrix(n, pMatrices[n], Offset);
}

void ZeroVideo::SetMatrix(int n, const ZeroMatrix &Matrix, const ZeroVector3 &Offset) {
    for (int i = 0; i < 3; i++)
        _MatrixRegs[n * 3 + i].Set(Matrix.front___[i], Matrix.up___[i], Matrix.right___[i],
                Matrix.posit___[i] + Offset[i]);
    _nUsedRegs = n * 3 + 3;
}

void ZeroVideo::SetTexGroup(ZeroTexGroup *pTexGroup) {
    for (int i = 0; i < 4; i++)
        if (_pCurrTex->_pTextures[i] != pTexGroup->_pTextures[i])
            Commit(i, pTexGroup->_pTextures[i]);
    _pCurrTex = pTexGroup;
}

void ZeroVideo::CommitRStates() {
    // What is not at its default now goes back to it with the next commit
    int nDirty = 0;
    for (int i = 0; i < _nDirtyRStates; i++) {
        const ZeroRenderStateType state = _DirtyRStates[i];
        CState &s = _RStates[state];
        if (!(s._Flags & 1) && s._Curr != s._Pending)
            Commit(state, s._Pending);
        if (s._Curr == s._Default) {
            s._Dirty = 1;
        } else {
            s._Pending = s._Default;
            _DirtyRStates[nDirty++] = state;
        }
    }
    _nDirtyRStates = nDirty;
    _CommitFlags &= ~1u;
}

void ZeroVideo::CommitTStates(int nStage) {
    int nDirty = 0;
    for (int i = 0; i < _nDirtyTStates[nStage]; i++) {
        const ZeroTextureStageType state = _DirtyTStates[nStage][i];
        CState &s = _TStates[nStage][state];
        if (s._Curr != s._Pending)
            Commit(nStage, state);
        if (s._Curr == s._Default) {
            s._Dirty = 1;
        } else {
            s._Dirty = 0;
            s._Pending = s._Default;
            _DirtyTStates[nStage][nDirty++] = state;
        }
    }
    _nDirtyTStates[nStage] = nDirty;
}

void ZeroVideo::SetStateGroup(ZeroStateGroup *pStates) {
    _CurrTweakAlpha = _TweakColor.a != 0xff;
    _pCurrStates = pStates;
    if (static_cast<int>(_CurrTweakAlpha) != _MtlAlphaBlend || _pCurrRStates != pStates->_pRStates) {
        _pCurrRStates = pStates->_pRStates;
        for (const ZeroRenderState *s = _pCurrRStates; s->state != ZERO_RENDERSTATE_END; s++)
            SetRenderState(s->state, s->value);
        _MtlAlphaBlend = _RStates[ZERO_RENDERSTATE_ALPHABLENDENABLE]._Pending;
        _MtlZWriteEnable = _RStates[ZERO_RENDERSTATE_ZWRITEENABLE]._Pending;
        _MtlCullMode = _RStates[ZERO_RENDERSTATE_CULLMODE]._Pending;
        if (_MtlAlphaBlend == 0 && _CurrTweakAlpha) {
            SetRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1);
            SetRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, static_cast<int>(_TweakAlpha_ZWrite));
            SetRenderState(ZERO_RENDERSTATE_CULLMODE, static_cast<int>(_TweakAlpha_CullMode));
        }
        CommitRStates();
    }
    for (int i = 0; i < 4; i++) {
        if (_pCurrTStates[i] == pStates->_pTStates[i])
            continue;
        _pCurrTStates[i] = pStates->_pTStates[i];
        for (const ZeroTextureStage *s = _pCurrTStates[i]; s->op != ZERO_TEXTURESTAGE_END; s++)
            SetTextureState(i, s->op, s->value);
        CommitTStates(i);
    }
}

void ZeroVideo::UpdateTweakAlpha(bool TweakAlpha) {
    _CurrTweakAlpha = TweakAlpha;
    if (_MtlAlphaBlend != 0)
        return;
    const struct {
        ZeroRenderStateType state;
        int value;
    } states[] = {{ZERO_RENDERSTATE_ALPHABLENDENABLE, TweakAlpha ? 1 : 0},
            {ZERO_RENDERSTATE_ZWRITEENABLE, TweakAlpha ? static_cast<int>(_TweakAlpha_ZWrite) : _MtlZWriteEnable},
            {ZERO_RENDERSTATE_CULLMODE, TweakAlpha ? static_cast<int>(_TweakAlpha_CullMode) : _MtlCullMode}};
    for (const auto &s : states)
        if (!(_RStates[s.state]._Flags & 1))
            Commit(s.state, s.value);
    for (const auto &s : states)
        if (!(_RStates[s.state]._Flags & 1))
            SetRenderState(s.state, _RStates[s.state]._Default);
}

static int Key(const ZeroRenderState &s) { return s.state; }
static int Key(const ZeroTextureStage &s) { return s.op; }

// Keeps a list of states sorted; equal ones stay in the order they came
template <typename T>
static void InsertState(T *states, short &n, const T &state, int key) {
    short i = n++;
    for (; i > 0 && Key(states[i - 1]) > key; i--)
        states[i] = states[i - 1];
    states[i] = state;
}

// The same list (n states and the end mark) is there only once
template <typename T, int Step>
static T *FindAddList(ZeroDynArray<T *, Step> &lists, const T *states, short n, bool *pExisted) {
    for (short i = 0; i < lists.GetCount(); i++) {
        short k = 0;
        while (k <= n && Key(lists[i][k]) == Key(states[k]) && (k == n || lists[i][k].value == states[k].value))
            k++;
        if (k > n)
            return lists[i];
    }
    T *list = new T[n + 1];
    for (short k = 0; k <= n; k++)
        list[k] = states[k];
    lists.Add(list);
    if (pExisted)
        *pExisted = false;
    return list;
}

ZeroStateGroup *ZeroStateGroup::Create(unsigned char Flags, ZeroRenderState *pRStates, ZeroTextureStage *pTex0,
        ZeroTextureStage *pTex1, ZeroTextureStage *pTex2, ZeroTextureStage *pTex3) {
    bool existed[5];
    ZeroRenderState *pSorted = AddRStates(pRStates, Flags, &existed[4]);
    ZeroTextureStage *pStages[4] = {AddTStates(0, pTex0, &existed[0]), AddTStates(1, pTex1, &existed[1]),
            AddTStates(2, pTex2, &existed[2]), AddTStates(3, pTex3, &existed[3])};
    if (existed[0] && existed[1] && existed[2] && existed[3] && existed[4])
        return FindAddStates(pSorted, pStages);
    return AddStates(pSorted, pStages);
}

ZeroStateGroup *ZeroStateGroup::Create(unsigned char Flags, ZeroStateGroup *pStates) {
    if (!Flags)
        return pStates;
    bool existed;
    ZeroRenderState *pSorted = AddRStates(pStates->_pRStates, Flags, &existed);
    return existed ? FindAddStates(pSorted, pStates->_pTStates) : AddStates(pSorted, pStates->_pTStates);
}

ZeroStateGroup *ZeroStateGroup::Modify(ZeroStateGroup *pStates, ZeroRenderState *pAddRStates) {
    if (!pAddRStates || pAddRStates->state == ZERO_RENDERSTATE_END)
        return pStates;
    bool existed;
    ZeroRenderState *pSorted = AddRStates(pStates->_pRStates, pAddRStates, &existed);
    return existed ? FindAddStates(pSorted, pStates->_pTStates) : AddStates(pSorted, pStates->_pTStates);
}

OwnGroups::OwnGroups() {
    ZeroTexGroup::_bOwn = ZeroStateGroup::_bOwn = true;
}

OwnGroups::~OwnGroups() {
    ZeroTexGroup::_bOwn = ZeroStateGroup::_bOwn = false;
}

ZeroStateGroup *ZeroStateGroup::AddStates(ZeroRenderState *pRStates, ZeroTextureStage **pStages) {
    auto *pGroup = new ZeroStateGroup;
    pGroup->_pRStates = pRStates;
    for (int i = 0; i < 4; i++)
        pGroup->_pTStates[i] = pStages[i];
    pGroup->_Key = static_cast<uint32_t>(_bOwn ? _OwnGroups[_bUseGroup2].Add(pGroup)
                                         : _bUseGroup2 ? _StateGroups2.Add(pGroup) : _StateGroups1.Add(pGroup));
    return pGroup;
}

ZeroStateGroup *ZeroStateGroup::FindStates(ZeroRenderState *pRStates, ZeroTextureStage **pStages) {
    const auto find = [&](auto &groups) -> ZeroStateGroup * {
        for (short i = 0; i < groups.GetCount(); i++)
            if (groups[i]->_pRStates == pRStates && std::equal(pStages, pStages + 4, groups[i]->_pTStates))
                return groups[i];
        return nullptr;
    };
    ZeroStateGroup *pGroup = _bUseGroup2 ? find(_StateGroups2) : find(_StateGroups1);
    return pGroup || !_bOwn ? pGroup : find(_OwnGroups[_bUseGroup2]);
}

ZeroStateGroup *ZeroStateGroup::FindAddStates(ZeroRenderState *pRStates, ZeroTextureStage **pStages) {
    ZeroStateGroup *pGroup = FindStates(pRStates, pStages);
    return pGroup ? pGroup : AddStates(pRStates, pStages);
}

ZeroRenderState *ZeroStateGroup::AddRStates(ZeroRenderState *pSortedStates, ZeroRenderState *rExtraRStates,
        bool *pExisted) {
    if (pExisted)
        *pExisted = true;
    ZeroRenderState states[64];
    short n = 0;
    for (; pSortedStates && pSortedStates->state != ZERO_RENDERSTATE_END; pSortedStates++)
        states[n++] = *pSortedStates;
    for (const ZeroRenderState *s = rExtraRStates; s->state != ZERO_RENDERSTATE_END; s++)
        if (ZeroVideo::GetVideo()->GetDefaultRenderState(s->state) != s->value)
            InsertState(states, n, *s, s->state);
    if (!n)
        return g_DefaultRStates;
    states[n].Set(ZERO_RENDERSTATE_END, 0);
    return _bUseGroup2 ? FindAddList(_RStates2, states, n, pExisted) : FindAddList(_RStates1, states, n, pExisted);
}

ZeroRenderState *ZeroStateGroup::AddRStates(ZeroRenderState *pStates, unsigned char Flags, bool *pExisted) {
    if (pExisted)
        *pExisted = true;
    if (!pStates)
        pStates = g_DefaultRStates;
    ZeroRenderState states[64];
    short n = 0;
    // The states the flags of a material stand for; a custom one brings its own
    const bool custom = (Flags & MTL_FLAG_CUSTOM) != 0;
    if (Flags & MTL_FLAG_DOUBLESIDED)
        states[n++].Set(ZERO_RENDERSTATE_CULLMODE, 0);
    if ((Flags & MTL_FLAG_DISABLEZWRITE) && !custom)
        states[n++].Set(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
    if ((Flags & MTL_FLAG_TRANSLUCENT) && !custom)
        states[n++].Set(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1);
    if ((Flags & MTL_FLAG_DISABLEFOG) && !custom)
        states[n++].Set(ZERO_RENDERSTATE_FOGENABLE, 0);
    for (const ZeroRenderState *s = pStates; s->state != ZERO_RENDERSTATE_END; s++) {
        if (ZeroVideo::GetVideo()->GetDefaultRenderState(s->state) == s->value)
            continue;
        if (custom || (s->state != ZERO_RENDERSTATE_ALPHABLENDENABLE && s->state != ZERO_RENDERSTATE_CULLMODE &&
                          s->state != ZERO_RENDERSTATE_ZWRITEENABLE && s->state != ZERO_RENDERSTATE_FOGENABLE))
            InsertState(states, n, *s, s->state);
    }
    if (!n)
        return g_DefaultRStates;
    states[n].Set(ZERO_RENDERSTATE_END, 0);
    return _bUseGroup2 ? FindAddList(_RStates2, states, n, pExisted) : FindAddList(_RStates1, states, n, pExisted);
}

ZeroTextureStage *ZeroStateGroup::AddTStates(int nStage, ZeroTextureStage *pStates, bool *pExisted) {
    if (pExisted)
        *pExisted = true;
    if (!pStates)
        return g_DefaultTStates;
    ZeroTextureStage states[ZERO_TEXTURESTAGE_COUNT];
    short n = 0;
    for (const ZeroTextureStage *s = pStates; s->op != ZERO_TEXTURESTAGE_END; s++)
        if (ZeroVideo::GetVideo()->GetDefaultTextureState(nStage, s->op) != s->value)
            InsertState(states, n, *s, s->op);
    if (!n)
        return g_DefaultTStates;
    states[n] = ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0);
    return _bUseGroup2 ? FindAddList(_TStates2, states, n, pExisted) : FindAddList(_TStates1, states, n, pExisted);
}

void ZeroStateGroup::Cleanup() {
    KnownMark::Forget();
    for (auto *pGroups : {&_StateGroups2, &_OwnGroups[1]}) {
        for (short i = 0; i < pGroups->GetCount(); i++)
            delete (*pGroups)[i];
        pGroups->Reset();
    }
    for (short i = 0; i < _RStates2.GetCount(); i++)
        delete[] _RStates2[i];
    _RStates2.Reset();
    for (short i = 0; i < _TStates2.GetCount(); i++)
        delete[] _TStates2[i];
    _TStates2.Reset();
}

ZeroObject *ZeroVideo::GetTempObject() {
    if (!s_CurrTempObject.ptr) {
        s_TempObjects.Prepend();
        s_CurrTempObject.Begin();
    }
    if (!s_CurrTempObject.ptr->next)
        s_TempObjects.InsertAfter(s_CurrTempObject.ptr);
    ++s_CurrTempObject;
    ZeroObject *pObject = &*s_CurrTempObject;
    pObject->AttachMesh(nullptr);
    return pObject;
}

void ZeroVideo::PurgeTempObjects() {
    for (auto *node = s_TempObjects.GetFirst(); node; node = node->next)
        node->info.AttachMesh(nullptr);
    s_TempObjects.RemoveAll();
    s_CurrTempObject.Begin();
}

void ZeroVideo::ResetTempObjects() {
    if (!XBTwoLists::IsSplit())
        s_CurrTempObject.Begin();
}

void ZeroVideo::Cleanup() {
    if (_pEasyPolyMaterial) {
        _pEasyPolyMaterial->Release();
        _pEasyPolyMaterial = nullptr;
    }
    _pCurrTex = g_pDefaultTexGroup;
    _pCurrRStates = g_DefaultRStates;
    for (ZeroBucket &bucket : _Buckets)
        bucket._Keys.Reset();
    ZeroBucket::ResetItems();
}

float ZeroVideo::GetDmgThreshold() {
    return 253.0f / 255.0f;
}

void ZeroVideo::OverrideScrolling(float speed) {
    _scrollingOverride = speed;
}

void ZeroVideo::ClearScrollingOverride() {
    _scrollingOverride = FLT_MAX;
}

float ZeroVideo::GetScrollingOverride() {
    return _scrollingOverride;
}

bool ZeroVideo::HasScrollingOverride() {
    return _scrollingOverride != FLT_MAX;
}

void ZeroVideo::IgnoreScrollingOverride(bool b) {
    _bIgnoreScrollingOverride = b;
}

bool ZeroVideo::IgnoreScrollingOverride() {
    return _bIgnoreScrollingOverride;
}

ZeroVideo *ZeroVideo::GetVideo() {
    return fsw::gpu::Device::Second::IsThis() ? s_pSecond : s_pVideo;
}

void ZeroVideo::ClearSurfaces() {}

void ZeroVideo::BeginScene() {}

void ZeroVideo::EndScene() {}

void ZeroVideo::AddSurface(CRC, ZeroSurface *) {}

ZeroSurface *ZeroVideo::GetSurface(CRC) {
    return nullptr;
}

const ZeroMatrix &ZeroVideo::GetViewMatrix() const {
    return _mViewMatrix;  // inlined
}

const ZeroMatrix &ZeroVideo::GetProjMatrix() const {
    return _mProjMatrix;  // inlined
}

const ZeroMatrix &ZeroVideo::GetViewProjTranspose() const {
    UNPORTED_RETURN("ZeroVideo::GetViewProjTranspose", const ZeroMatrix &);  // inlined
}

ZeroCamera *PlayerCamera::Copy(int player) const {
    return _pCameras[player] = static_cast<ZeroCamera *>(_pCameras[0]->CreateClone());
}

ZeroCamera *ZeroVideo::GetCamera() const {
    return _pCamera;  // inlined
}

ZeroCamera *ZeroVideo::SetCamera(ZeroCamera *pCamera) {
    ZeroCamera *pOld = _pCamera;  // inlined
    _pCamera = pCamera;
    return pOld;
}

void ZeroVideo::SetLightMask(uint32_t Mask) {}

unsigned short ZeroVideo::GetCurrLighting() const {
    return _CurrLighting;  // inlined
}

unsigned short ZeroVideo::GetDarkSunLighting() {
    return 0;  // inlined
}

unsigned short ZeroVideo::GetBrightSunLighting() {
    return 1;  // inlined
}

void ZeroVideo::SetCurrLighting(unsigned short value) {
    _CurrLighting = value;  // inlined
}

ZeroLighting *ZeroVideo::GetCurrLightGroup() {
    return &_Lighting[_CurrLighting];  // inlined
}

void ZeroVideo::SetSunLighting(ZeroPointLight **) {
    UNPORTED("ZeroVideo::SetSunLighting");  // inlined
}

void ZeroVideo::SubmitDefaultLighting() {
    SubmitLighting(_pDefaultLights);  // inlined
}

ZeroLighting &ZeroVideo::GetLighting(unsigned short nLighting) {
    return _Lighting[nLighting];  // inlined
}

const ZeroColorValue &ZeroVideo::GetAmbient() {
    return _AmbientColor;  // inlined
}

void ZeroVideo::SetInShadowScale(float scale) {
    _shadowScale = scale;  // inlined
}

float ZeroVideo::GetInShadowScale() {
    return _shadowScale;  // inlined
}

const ZeroVector3 &ZeroVideo::SetTweakSunDir() {
    return _TweakSunDir;  // inlined
}

const ZeroColorValue &ZeroVideo::GetSunColor() {
    return _SunColor;  // inlined
}

const ZeroVector3 &ZeroVideo::GetSunDir() {
    return _SunDir;  // inlined
}

const ZeroColorValue &ZeroVideo::GetSunColor2() {
    return _SunColor2;  // inlined
}

const ZeroVector3 &ZeroVideo::GetSunDir2() {
    return _SunDir2;  // inlined
}

void ZeroVideo::SetTweakColor_(ZeroColor color) {
    _TweakColor = color;  // inlined
}

void ZeroVideo::SetTweakAlpha(float alpha) {
    _TweakColor.a = static_cast<unsigned char>(static_cast<int>(alpha * 255.0f));  // inlined
}

void ZeroVideo::SetMtlPaintOverride(ZeroColor value) {
    _MtlPaintOverride = value;  // inlined
}

const ZeroColor &ZeroVideo::GetTweakColor_() {
    return _TweakColor;  // inlined
}

const ZeroColor &ZeroVideo::GetMtlPaintOverride() {
    return _MtlPaintOverride;  // inlined
}

bool ZeroVideo::HaveTweakAlpha() {
    return _TweakColor.a != 0xff;  // inlined
}

uint32_t ZeroVideo::GetDirtyFlags() {
    return _DirtyFlags;  // inlined
}

uint32_t ZeroVideo::IsDirty(uint32_t flags) {
    return _DirtyFlags & flags;  // inlined
}

void ZeroVideo::SetDirty(uint32_t flags) {
    _DirtyFlags |= flags;  // inlined
}

void ZeroVideo::ClearDirty(uint32_t flags) {
    _DirtyFlags &= ~flags;  // inlined
}

uint32_t ZeroVideo::GetWidth() const {
    return _Width;  // inlined
}

uint32_t ZeroVideo::GetHeight() const {
    return _Height;  // inlined
}

float ZeroVideo::GetMaxZ() const {
    return _MaxZ;  // inlined
}

void ZeroVideo::VerifyMesh(ZeroObject &Obj) {}

void ZeroVideo::SetShellEnvironment() {}

void ZeroVideo::UploadAllTextures() {}

void ZeroVideo::ExitShellEnvironment() {}

HWND__ *ZeroVideo::GetWindowHandle() {
    return win;  // inlined
}

TScreenEffect ZeroVideo::GetScreenEffect() {
    return _ScreenGfx;  // inlined
}

void ZeroVideo::SetScreenEffect(TScreenEffect effect) {
    _ScreenGfx = effect;  // inlined
}

void ZeroVideo::EnableGFX(TGfxEnable gfx, bool enable) {
    _EnableGfx[gfx] = enable;  // inlined
}

bool &ZeroVideo::GetGFXEnable(TGfxEnable gfx) {
    return _EnableGfx[gfx];  // inlined
}

bool ZeroVideo::IsGFXEnabled(TGfxEnable gfx) {
    return _EnableGfx[gfx];  // inlined
}

TGfxMode ZeroVideo::GetGfxMode() {
    return _GfxMode;  // inlined
}

void ZeroVideo::EnableRendering(bool enable) {
    _bRenderingEnabled = enable;  // inlined
}

bool ZeroVideo::IsRenderingEnabled() {
    return _bRenderingEnabled;  // inlined
}

uint32_t ZeroVideo::GetFrameNumber() const {
    return _nFrameNr;  // inlined
}

int ZeroVideo::GetOpaqueIndex() {
    return opaqueIndex;  // inlined
}

int ZeroVideo::GetTranslucentIndex() {
    return translucentIndex;  // inlined
}

void ZeroVideo::RefreshAllSurfaces() {}

void ZeroVideo::Flush() {}

void ZeroVideo::FlushDynamicBuffers() {}

void ZeroVideo::ClearStencilBuffer(unsigned int dwValue) {}

void ZeroVideo::ClearAll(ZeroColor, unsigned int) {}

void ZeroVideo::BeginFrame() {}

int ZeroVideo::GetPixelsFormats(ZeroPixelFormat *pixelsFormats, int maxCount) {
    return 0;
}

float ZeroVideo::CalcScreenDepth(const ZeroVector3 &) {
    UNPORTED_RETURN("ZeroVideo::CalcScreenDepth", float);  // inlined
}

int ZeroVideo::GetDefaultRenderState(ZeroRenderStateType State) {
    return _RStates[State]._Default;  // inlined
}

int ZeroVideo::GetDefaultTextureState(int nStage, ZeroTextureStageType State) {
    return _TStates[nStage][State]._Default;  // inlined
}

void ZeroVideo::SetTweakAlphaState_ZWrite(uint32_t value) {
    _TweakAlpha_ZWrite = value;  // inlined
    KnownMark::Forget();
}

void ZeroVideo::SetTweakAlphaState_CullMode(uint32_t value) {
    _TweakAlpha_CullMode = value;  // inlined
    KnownMark::Forget();
}

void ZeroVideo::SetDmgBlend(float value) {
    _DmgBlend[3] = value;  // inlined
}

float ZeroVideo::GetDmgBlend() {
    return _DmgBlend[3];  // inlined
}

ZeroRenderItem &ZeroVideo::GetRenderItem(uint32_t, unsigned int) {
    UNPORTED_RETURN("ZeroVideo::GetRenderItem", ZeroRenderItem &);  // inlined
}

ZeroBucket *ZeroVideo::GetBuckets() {
    return _Buckets.data();  // inlined
}

void ZeroVideo::OverrideBucket(unsigned int bucket) {
    _bOverrideBucket = true;  // inlined
    _bucketOverride = bucket;
}

void ZeroVideo::ClearOverrideBucket() {
    _bOverrideBucket = false;  // inlined
}

ZeroVector4 *ZeroVideo::GetMatrixRegs(int &nUsed) {
    nUsed = _nUsedRegs;  // inlined
    return _MatrixRegs;
}

bool ZeroVideo::RequestWindowedMode(bool bWindowed) {
    return false;
}

bool ZeroVideo::RequestResolutionChange(unsigned int width, unsigned int height) {
    return false;
}

void ZeroVideo::SetTextureState(int nStage, ZeroTextureStageType State, int Value) {
    CState &s = _TStates[nStage][State];  // inlined
    s._Pending = Value;
    if (s._Dirty)
        _DirtyTStates[nStage][_nDirtyTStates[nStage]++] = State;
    s._Dirty = 0;
}

void ZeroStateGroup::UseGroup2() {
    _bUseGroup2 = true;  // inlined
}

ZeroLighting::ZeroLighting() : _nLights(0), _pLights{} {}  // inlined
ZeroRenderState::ZeroRenderState(ZeroRenderStateType s, int v) : state(s), value(v) {}  // inlined
ZeroRenderState::ZeroRenderState() : state(ZERO_RENDERSTATE_END), value(0) {}  // inlined
void ZeroRenderState::Set(ZeroRenderStateType s, int v) {
    state = s;  // inlined
    value = v;
}

ZeroTextureStage::ZeroTextureStage(ZeroTextureStageType s, int v) : op(s), value(v) {}  // inlined
ZeroTextureStage::ZeroTextureStage() : op(ZERO_TEXTURESTAGE_END), value(0) {}  // inlined
ZeroVector4 ZeroVideo::CalcWorldToScreen(const ZeroVector3 &WorldPos) {
    return ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f);
}

ZeroVector3 ZeroVideo::CalcViewToScreen(const ZeroVector3 &ViewPos) {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

ZeroVector3 ZeroVideo::CalcWorldToProj(const ZeroVector3 &WorldPos) {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

ZeroVector3 ZeroVideo::CalcViewToProj(const ZeroVector3 &ViewPos) {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

void ZeroVideo::SetAmbient(const ZeroColorValue &Color) {
    _AmbientColor = Color;
    _DirtyFlags |= 1;
}

void ZeroVideo::SetSun(const ZeroColorValue &Color, const ZeroVector3 &Dir) {
    _SunColor = Color;
    _SunDir = Dir;
    _Lighting[1]._SunColor = Color;
    _TweakSunDir = Dir;
}

void ZeroVideo::SetSun2(const ZeroColorValue &Color, const ZeroVector3 &Dir) {
    _SunColor2 = Color;
    _SunDir2 = Dir;
}

void ZeroVideo::SetTweakSunDir(const ZeroVector3 &dir) {
    _TweakSunDir = dir;
}

void ZeroVideo::SetGfxMode(TGfxMode Mode) {
    _GfxMode = Mode;
}

void ZeroVideo::EndFrame() {
    _nFrameNr++;
}

ZeroVideo::~ZeroVideo() {}

void ZeroVideo::SetRenderState(ZeroRenderStateType State, int Value) {
    CState &s = _RStates[State];
    s._Pending = Value;
    if (s._Dirty)
        _DirtyRStates[_nDirtyRStates++] = State;
    s._Dirty = 0;
}

// Of the states laid over those of the materials. The fog's numbers are the camera's: they are no part of a draw
static uint64_t SettingOf(ZeroRenderStateType State, int Value) {
    switch (State) {
    case ZERO_RENDERSTATE_FOGCOLOR: case ZERO_RENDERSTATE_FOGTABLEMODE: case ZERO_RENDERSTATE_FOGSTART: case ZERO_RENDERSTATE_FOGEND:
    case ZERO_RENDERSTATE_FOGDENSITY: case ZERO_RENDERSTATE_AMBIENT: return 0;
    default: return ZeroVideo::Setting(State, static_cast<uint32_t>(Value));
    }
}

void ZeroVideo::OverrideState(ZeroRenderStateType State, int Value) {
    if (_RStates[State]._Flags & 1)
        _nSettings -= SettingOf(State, _RStates[State]._Curr);
    _nSettings += SettingOf(State, Value);
    _RStates[State]._Flags |= 1;
    Commit(State, Value);
}

void ZeroVideo::ClearOverride(ZeroRenderStateType State) {
    if (_RStates[State]._Flags & 1)
        _nSettings -= SettingOf(State, _RStates[State]._Curr);
    _RStates[State]._Flags &= 0xfe;
    // The next group sets everything again
    _pCurrStates = nullptr;
    _pCurrRStates = nullptr;
    SetRenderState(State, _RStates[State]._Default);
}

}  // namespace fswth
