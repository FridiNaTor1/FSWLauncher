#include "fswth/libraries/graphic/graphicxb/XBVideo.h"

#include <algorithm>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstring>

#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBCamera.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/zero/ZeroBucket.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/managers/StandingScene.h"
#include "fswth/managers/occlusion.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

// The display's ramp as a formula (picture.h: `curve`): the range is 0 when it isn't FixedGamma's
static const PixelProgram PSH_Curve = {GPU_SHADER_ZERO, PIXEL_CURVE, 0};
static const PixelProgram PSH_CurveHere = {GPU_SHADER_ZERO, PIXEL_CURVE, WITH_SCENE};
static const PixelProgram PSH_CurveLimited = {GPU_SHADER_ZERO, PIXEL_CURVE, WITH_SCENE | WITH_LIMIT};
static XBCustomMaterial *g_pCurveMtl, *g_pCurveHereMtl, *g_pCurveLimitedMtl;
static ZeroVector4 g_CurveRange;

// The middle of a pixel for the original's graphics chip
static const float KELVIN_BORDER = 0.53125f;
// The game's screen; the target it is drawn on has the size of the display
static const int SCREEN_WIDTH = 640, SCREEN_HEIGHT = 480;

static float max_static = 15.0f;
static float max_skin = 2.0f;
static float s__projDiff = 3.0f;
float XBVideo::s_InvNumLights[16] = {1.0f, 1.0f, 1.0f, 0.5f, 1.0f, 0.5f, 0.5f, 0.33333334f, 1.0f, 0.5f, 0.5f,
        0.33333334f, 0.5f, 0.33333334f, 0.33333334f, 0.25f};
float g_PosCodecLookup[16] = {0.03125f, 0.0625f, 0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f,
        128.0f, 256.0f, 512.0f, 1024.0f};
// The original's has no end of its own and is read into what follows it
ZeroRenderState g_UndoShadowStates[4] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2304),
        ZeroRenderState(ZERO_RENDERSTATE_BLENDOP, 32774),
        ZeroRenderState(ZERO_RENDERSTATE_MULTISAMPLERENDERTARGETMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_ShadowStatesRetailStates[15] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_BLENDOP, 61446), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 1),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 1), ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 516),
        ZeroRenderState(ZERO_RENDERSTATE_TWOSIDEDLIGHTING, 1), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_POLYGONOFFSETZOFFSET, 0),
        ZeroRenderState(ZERO_RENDERSTATE_POLYGONOFFSETZSLOPESCALE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_DEPTHCLIPCONTROL, 16),
        ZeroRenderState(ZERO_RENDERSTATE_MULTISAMPLERENDERTARGETMODE, 2), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroRenderState g_ShadowStatesDebugStates[9] = {ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_STENCILENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_POLYGONOFFSETZOFFSET, 0),
        ZeroRenderState(ZERO_RENDERSTATE_POLYGONOFFSETZSLOPESCALE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_DEPTHCLIPCONTROL, 16), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static const struct {
    ZeroTextureStageType state;
    uint32_t value;
} g_StagePairs[] = {
        {ZERO_TEXTURESTAGE_COLOROP, 0x1}, {ZERO_TEXTURESTAGE_COLORARG1, 0x2}, {ZERO_TEXTURESTAGE_COLORARG2, 0x1},
        {ZERO_TEXTURESTAGE_ALPHAOP, 0x1}, {ZERO_TEXTURESTAGE_ALPHAARG1, 0x2}, {ZERO_TEXTURESTAGE_ALPHAARG2, 0x1},
        {ZERO_TEXTURESTAGE_RESULTARG, 0x1}, {ZERO_TEXTURESTAGE_BUMPENVMAT00, 0x0},
        {ZERO_TEXTURESTAGE_BUMPENVMAT01, 0x0}, {ZERO_TEXTURESTAGE_BUMPENVMAT10, 0x0},
        {ZERO_TEXTURESTAGE_BUMPENVMAT11, 0x0}, {ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0x0},
        {ZERO_TEXTURESTAGE_ADDRESSU, 0x1}, {ZERO_TEXTURESTAGE_ADDRESSV, 0x1}, {ZERO_TEXTURESTAGE_ADDRESSW, 0x1},
        {ZERO_TEXTURESTAGE_BORDERCOLOR, 0x0}, {ZERO_TEXTURESTAGE_MAGFILTER, 0x2}, {ZERO_TEXTURESTAGE_MINFILTER, 0x2},
        {ZERO_TEXTURESTAGE_MIPFILTER, 0x2}, {ZERO_TEXTURESTAGE_MIPMAPLODBIAS, 0xbf800000},
        {ZERO_TEXTURESTAGE_MAXMIPLEVEL, 0x0}, {ZERO_TEXTURESTAGE_MAXANISOTROPY, 0x1},
        {ZERO_TEXTURESTAGE_BUMPENVLSCALE, 0x0}, {ZERO_TEXTURESTAGE_BUMPENVLOFFSET, 0x0},
        {ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0x0}, {ZERO_TEXTURESTAGE_ALPHAKILL, 0x0},
};
static const struct {
    ZeroRenderStateType state;
    uint32_t value;
} g_StatePairs[] = {
        {ZERO_RENDERSTATE_FILLMODE, 0x1b02}, {ZERO_RENDERSTATE_CULLMODE, 0x900}, {ZERO_RENDERSTATE_SHADEMODE, 0x1d01},
        {ZERO_RENDERSTATE_ANTIALIAS, 0x1}, {ZERO_RENDERSTATE_EDGEANTIALIAS, 0x0}, {ZERO_RENDERSTATE_ZENABLE, 0x1},
        {ZERO_RENDERSTATE_ZWRITEENABLE, 0x1}, {ZERO_RENDERSTATE_ZFUNC, 0x203}, {ZERO_RENDERSTATE_ZBIAS, 0x0},
        {ZERO_RENDERSTATE_LINEWIDTH, 0x3f800000}, {ZERO_RENDERSTATE_DITHERENABLE, 0x0},
        {ZERO_RENDERSTATE_ALPHATESTENABLE, 0x0}, {ZERO_RENDERSTATE_ALPHABLENDENABLE, 0x0},
        {ZERO_RENDERSTATE_SRCBLEND, 0x302}, {ZERO_RENDERSTATE_DESTBLEND, 0x303}, {ZERO_RENDERSTATE_BLENDOP, 0x8006},
        {ZERO_RENDERSTATE_BLENDCOLOR, 0x0}, {ZERO_RENDERSTATE_ALPHAFUNC, 0x204}, {ZERO_RENDERSTATE_ALPHAREF, 0xf0},
        {ZERO_RENDERSTATE_FOGENABLE, 0x1}, {ZERO_RENDERSTATE_FOGCOLOR, 0xff808080},
        {ZERO_RENDERSTATE_FOGTABLEMODE, 0x3}, {ZERO_RENDERSTATE_FOGSTART, 0x3e4ccccd},
        {ZERO_RENDERSTATE_FOGEND, 0x3f4ccccd}, {ZERO_RENDERSTATE_FOGDENSITY, 0x3f800000},
        {ZERO_RENDERSTATE_RANGEFOGENABLE, 0x0}, {ZERO_RENDERSTATE_STENCILENABLE, 0x0},
        {ZERO_RENDERSTATE_STENCILFAIL, 0x1e00}, {ZERO_RENDERSTATE_STENCILZFAIL, 0x1e00},
        {ZERO_RENDERSTATE_STENCILPASS, 0x1e00}, {ZERO_RENDERSTATE_STENCILFUNC, 0x207},
        {ZERO_RENDERSTATE_STENCILREF, 0x0}, {ZERO_RENDERSTATE_STENCILMASK, 0xffffffff},
        {ZERO_RENDERSTATE_STENCILWRITEMASK, 0xffffffff}, {ZERO_RENDERSTATE_TEXTUREFACTOR, 0x0},
        {ZERO_RENDERSTATE_LIGHTING, 0x0}, {ZERO_RENDERSTATE_AMBIENT, 0x0}, {ZERO_RENDERSTATE_COLORVERTEX, 0x1},
        {ZERO_RENDERSTATE_SPECULARENABLE, 0x0}, {ZERO_RENDERSTATE_LOCALVIEWER, 0x1},
        {ZERO_RENDERSTATE_NORMALIZENORMALS, 0x0}, {ZERO_RENDERSTATE_DIFFUSEMATERIALSOURCE, 0x1},
        {ZERO_RENDERSTATE_SPECULARMATERIALSOURCE, 0x2}, {ZERO_RENDERSTATE_AMBIENTMATERIALSOURCE, 0x2},
        {ZERO_RENDERSTATE_EMISSIVEMATERIALSOURCE, 0x0}, {ZERO_RENDERSTATE_VERTEXBLEND, 0x0},
        {ZERO_RENDERSTATE_POINTSPRITEENABLE, 0x0}, {ZERO_RENDERSTATE_POINTSCALEENABLE, 0x0},
        {ZERO_RENDERSTATE_POINTSIZE, 0x3f800000}, {ZERO_RENDERSTATE_POINTSIZE_MIN, 0x3f800000},
        {ZERO_RENDERSTATE_POINTSCALE_A, 0x3f800000}, {ZERO_RENDERSTATE_POINTSCALE_B, 0x0},
        {ZERO_RENDERSTATE_POINTSCALE_C, 0x0}, {ZERO_RENDERSTATE_SHADOWFUNC, 0x203},
        {ZERO_RENDERSTATE_SOLIDOFFSETENABLE, 0x0}, {ZERO_RENDERSTATE_POLYGONOFFSETZOFFSET, 0x0},
        {ZERO_RENDERSTATE_POLYGONOFFSETZSLOPESCALE, 0x0}, {ZERO_RENDERSTATE_COLORWRITEENABLE, 0x1010101},
        {ZERO_RENDERSTATE_TWOSIDEDLIGHTING, 0x0}, {ZERO_RENDERSTATE_FRONTFACE, 0x901},
        {ZERO_RENDERSTATE_DEPTHCLIPCONTROL, 0x1}, {ZERO_RENDERSTATE_YUVENABLE, 0x0},
        {ZERO_RENDERSTATE_MULTISAMPLEMODE, 0x0}, {ZERO_RENDERSTATE_MULTISAMPLERENDERTARGETMODE, 0x0},
};
uint32_t g_DebugShadows;
HWND__ *g_hWnd;
std::atomic<int> XBVideo::s_nPixelShaderChanges;
std::atomic<int> XBVideo::s_nPrimitiveRenders;
int XBVideo::s_nPolyCount;
std::atomic<int> XBVideo::s_nRenderItems;
static ZeroStateGroup *g_ShadowStatesDebug;
static ZeroStateGroup *g_ShadowStatesRetail;
static ZeroStateGroup *g_UndoShadowStatesGroup;
ZeroStateGroup *g_ShadowStates;
bool g_RenderBuffer;
bool g_RenderFrustum;

XBVideo::XBVideo()
    : _AspectRatio(4.0f / 3.0f), _ScreenScaleX(1.0f), _ScreenScaleY(1.0f), _XBFlags(0), _IsFixedPipeline(false),
      _Dirty(0), _MaskLights(0), _MaskLightsVSH(0), _MaskLightsPSH(0), _MaskLightsSun(0), _MaskLightsSun2(0),
      _pFrontbuffer(nullptr), _pBackbuffer(nullptr), _pPrimaryDepthbuffer(nullptr), _pScreenCopy(nullptr),
      _pRenderTarget(nullptr),
      _pDepthbuffer(nullptr), _pOldRenderTarget(nullptr), _pOldDepthbuffer(nullptr), _pReflection(nullptr),
      _pReflectionDepth(nullptr), _pMinnaert(nullptr), _pVoxelBuffer(nullptr), _pVoxelDepth(nullptr),
      _pSkinShadow(nullptr), _pRigidShadow(nullptr), _pSkinShadowDebug(nullptr), _pRigidShadowDebug(nullptr),
      _pSkinShadowRetail(nullptr), _pRigidShadowRetail(nullptr), _pCurrPixelShader(nullptr),
      _PaintMask(1.0f, 1.0f, 1.0f, 1.0f), _PaintOverride(0.0f, 0.0f, 0.0f, 0.0f), _PaintSettings{0xffff, 0xffff, 0xffff, 0xffff}, _CurrPaint(1.0f, 1.0f, 1.0f, 1.0f),
      _pBlurTexture(nullptr), _pTempBuffer(nullptr), _pCopyMtl(nullptr), _pCopyMtlT0(nullptr), _pRampMtl(nullptr),
      _pRamp(nullptr), _pCopyStates(nullptr),
      _pCopyStatesAlphaKill(nullptr), _pTexGroups{}, _pCurrObj(nullptr), _pCurrShader(nullptr),
      _pShaderOverride(nullptr), _OverrideShader(0), _CurrCodec(0), _OverrideTex(0xffffffff), _pReflectShader(nullptr),
      _pSkinReflectShader(nullptr), _pVoxelSkinShadow(nullptr), _Gamma() {
    for (int i = 0; i < 256; i++)
        _Gamma.red[i] = _Gamma.green[i] = _Gamma.blue[i] = static_cast<unsigned char>(i);
}

XBVideo::~XBVideo() {}

XBVideo *XBVideo::GetVideo() {
    return static_cast<XBVideo *>(ZeroVideo::GetVideo());  // inlined
}

XBVideo *XBVideo::MakeSecond() {
    s_bMakesSecond = true;
    auto *video = new XBVideo;
    s_bMakesSecond = false;
    return video;
}

float XBVideo::GetPictureTime() const {
    return _fPictureTime == FLT_MAX ? ZeroTime::GetVisTime().GetTime() : _fPictureTime;
}

const ZeroMatrix &XBVideo::GetEye() const {
    return _fPictureTime != FLT_MAX ? _Eye : _pCamera ? _pCamera->_WorldMtx : GetIdentityMatrix();
}

void XBVideo::KeepMoment() {
    _Eye = GetEye();
    _fPictureTime = GetPictureTime();
}

XBDrawState::Targets XBVideo::GetTargets() const {
    XBDrawState::Targets targets;
    size_t n = 0;
    for (XBSurface *surface : {_pBackbuffer, _pPrimaryDepthbuffer, _pScreenCopy})
        targets[n++] = {surface, surface->GetTexture(), surface->GetPixelWidth(), surface->GetPixelHeight()};
    return targets;
}

void XBVideo::CreateTargets() {
    int width, height;
    display::TargetSize(width, height);
    _AspectRatio = static_cast<float>(width) / static_cast<float>(height);
    _pBackbuffer = XBSurface::CreateTarget(CRC("XBVideo_Backbuffer"), SCREEN_WIDTH, SCREEN_HEIGHT, D3DFMT_LIN_A8R8G8B8,
            width, height, true);
    _pPrimaryDepthbuffer = XBSurface::CreateTarget(CRC("XBVideo_ZBuffer"), SCREEN_WIDTH, SCREEN_HEIGHT,
            D3DFMT_LIN_D24S8, width, height, true);
    _pScreenCopy = XBSurface::CreateTarget(CRC("XBVideo_ScreenCopy"), SCREEN_WIDTH, SCREEN_HEIGHT, D3DFMT_LIN_A8R8G8B8,
            width, height);
}

bool XBVideo::Create(const ZeroVideoDesc &Desc, bool bClear, bool bImmediate) {
    win = Desc._hWnd;
    _Width = _Height = 0;
    _MaxZ = 16777215.0f;
    translucentIndex = 0;
    opaqueIndex = 4;
    fsw::gpu::Get().Begin();
    XBShaderFactory::Get().InitShaders();
    InitStates();
    KnownMark::Forget();
    _nSettings = Setting(SETTING_MODE, static_cast<uint32_t>(_GfxMode));
    for (uint32_t i = 0; i < 4; i++)
        if (_PaintSettings[i] != 0xffff)
            _nSettings += Setting(SETTING_PAINT + i, _PaintSettings[i]);
    g_ShadowStatesDebug = ZeroStateGroup::Create(8, g_ShadowStatesDebugStates, g_TexStatesWrap, g_TexStatesWrap,
            g_TexStatesWrap, g_TexStatesWrap);
    g_ShadowStatesRetail = ZeroStateGroup::Create(8, g_ShadowStatesRetailStates, g_TexStatesWrap, g_TexStatesWrap,
            g_TexStatesWrap, g_TexStatesWrap);
    g_ShadowStates = g_ShadowStatesRetail;
    g_UndoShadowStatesGroup = ZeroStateGroup::Create(8, g_UndoShadowStates, g_TexStatesWrap, g_TexStatesWrap,
            g_TexStatesWrap, g_TexStatesWrap);
    CreateTargets();
    // Only the loading picture is written into this one (SplashScreen)
    _pFrontbuffer = new XBSurface(CRC("XBVideo_Frontbuffer"), SCREEN_WIDTH, SCREEN_HEIGHT, 1, D3DFMT_LIN_A8R8G8B8);
    SetRenderTarget(_pBackbuffer, _pPrimaryDepthbuffer);
    if (bClear)
        ClearAll(ZeroColor(0u), 0);
    _pTempBuffer = CreateTempBuffer(0x80);
    XBShaderFactory &factory = XBShaderFactory::Get();
    _pReflectShader = factory.FindShader(0x4004000);
    _pSkinReflectShader = factory.FindShader(0x4004004);
    _pVoxelSkinShadow = factory.FindShader(0x2004);
    _pBlurTexture = XBSurface::CreateTarget(CRC("XBVideo_BlurTexture"), 256, 256, D3DFMT_LIN_A8R8G8B8, 256, 256);
    SaveRenderTarget();
    SetRenderTarget(_pBlurTexture, nullptr);
    BlitFill(ZeroColor(0u));
    RestoreRenderTarget();
    _pTexGroups[XBVIDEO_TEX_BACKBUFFER] = ZeroTexGroup::Create(_pScreenCopy, nullptr, nullptr, nullptr);
    _pTexGroups[XBVIDEO_TEX_BLURTEX] = ZeroTexGroup::Create(_pBlurTexture, nullptr, nullptr, nullptr);
    // The logo has none, and the normaliser is a function of the shaders
    _pTexGroups[XBVIDEO_TEX_LOGO] = _pTexGroups[XBVIDEO_TEX_NORMALIZER] = g_pDefaultTexGroup;
    _pSkinShadowRetail = factory.FindShader(0x40000004);
    _pRigidShadowRetail = factory.FindShader(0x40000000);
    _pSkinShadowDebug = factory.FindShader(0x40000007);
    _pRigidShadowDebug = factory.FindShader(0x40000003);
    _OverrideShader = 0;
    XBMaterial::InitAll();
    XBNormalMaterial::InitAll();
    XBAlphaMaterial::InitAll();
    XBEnvMaterial::InitAll();
    XBBlurMaterial::InitAll();
    XBScrollingMaterial::InitAll();

    static ZeroRenderState copyRS[] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
            ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
    const auto copy = [](const char *name, uint32_t vsh, uint32_t psh) {
        auto *mtl = new XBCustomMaterial;
        mtl->Create(ZeroMaterialDesc(CRC(name), AttribData(8u), 0, nullptr, 0));
        mtl->AttachShader(vsh, psh);
        return mtl;
    };
    _pCopyMtl = copy("CopyMtl", VSH2D_T1, PSH_T1);
    _pCopyMtlT0 = copy("CopyMtlT0", VSH2D_T0, PSH_T0);
    _pRampMtl = copy("RampMtl", VSH2D_T1, PSH_T1);
    _pRampMtl->AttachShader(VSH2D_T1, &PSH_Ramp, 0);
    g_pCurveMtl = copy("CurveMtl", VSH2D_T1, PSH_T1);
    g_pCurveMtl->AttachShader(VSH2D_T1, &PSH_Curve, 0);
    g_pCurveHereMtl = copy("CurveHereMtl", VSH2D_T0, PSH_T0);
    g_pCurveHereMtl->AttachShader(VSH2D_T0, &PSH_CurveHere, 0);
    g_pCurveLimitedMtl = copy("CurveLimitedMtl", VSH2D_T0, PSH_T0);
    g_pCurveLimitedMtl->AttachShader(VSH2D_T0, &PSH_CurveLimited, 0);
    _pCopyStates = ZeroStateGroup::Create(0xc0, copyRS, g_TexStatesClamp, nullptr, nullptr, nullptr);
    _pCopyStatesAlphaKill = ZeroStateGroup::Create(0xc0, copyRS, g_TexStatesClampAlphaKill, nullptr, nullptr, nullptr);
    _pCopyMtl->SetStateGroup(_pCopyStates);
    _pCopyMtlT0->SetStateGroup(_pCopyStates);
    CommitCodec(0xfffff, 0);
    _DmgBlend[0] = 0.99215686f;
    _DmgBlend[1] = _DmgBlend[2] = _DmgBlend[3] = 0.0f;
    _DmgBlendHW = -1.0f;
    return true;
}

void XBVideo::Cleanup() {
    KnownMark::Forget();
    ZeroVideo::Cleanup();
    // The next context draws on the same screen; only what the level made goes.
    XBVideo::SetRenderTarget(_pBackbuffer, _pPrimaryDepthbuffer);
    for (XBSurface **surface : {&_pReflection, &_pReflectionDepth}) {
        if (*surface)
            (*surface)->Release();
        *surface = nullptr;
    }
}

void XBVideo::DebugShadows(uint32_t DebugFlags) {
    g_DebugShadows = DebugFlags;
    g_ShadowStates = DebugFlags ? g_ShadowStatesDebug : g_ShadowStatesRetail;
}

XBSurface *XBVideo::CreateTempBuffer(uint32_t nSize) {
    return XBSurface::CreateTarget(CRC("XBVideo_TempBuffer"), static_cast<int>(nSize), static_cast<int>(nSize),
            D3DFMT_A8R8G8B8, static_cast<int>(nSize), static_cast<int>(nSize));
}

XBSurface *XBVideo::GetReflectionBuffer() {
    if (!_pReflection)
        _pReflection = CreateReflectionBuffer(0x100);
    return _pReflection;
}

XBSurface *XBVideo::GetReflectionDepthBuffer() {
    if (!_pReflectionDepth)
        _pReflectionDepth = CreateReflectionDepthBuffer(0x100);
    return _pReflectionDepth;
}

XBSurface *XBVideo::CreateReflectionBuffer(uint32_t nSize) {
    const int size = static_cast<int>(nSize);
    return XBSurface::CreateTarget(CRC("ReflectionBuffer"), size, size, D3DFMT_LIN_A8R8G8B8, size, size);
}

XBSurface *XBVideo::CreateReflectionDepthBuffer(uint32_t nSize) {
    const int size = static_cast<int>(nSize);
    return XBSurface::CreateTarget(CRC("ReflectionDepthBuffer"), size, size, D3DFMT_LIN_D24S8, size, size);
}

XBSurface *XBVideo::GetVoxelBuffer() {
    return nullptr;
}

XBSurface *XBVideo::GetVoxelDepthBuffer() {
    return nullptr;
}

XBSurface *XBVideo::CreateVoxelBuffer(uint32_t nSize) {
    const int size = static_cast<int>(nSize);
    return XBSurface::CreateTarget(CRC("VoxelBuffer"), size, size, D3DFMT_LIN_A8R8G8B8, size, size);
}

XBSurface *XBVideo::CreateVoxelDepthBuffer(uint32_t nSize) {
    const int size = static_cast<int>(nSize);
    return XBSurface::CreateTarget(CRC("VoxelDepth"), size, size, D3DFMT_LIN_D24S8, size, size);
}

XBSurface *XBVideo::CreateMinnaertMap(uint32_t nSize) {
    const int size = static_cast<int>(nSize);
    return new XBSurface(CRC("Minnaert"), size, size, 1, D3DFMT_LIN_L8);
}

// Nothing makes the map in this version of the game, so this has none to fill
void XBVideo::RecalcMinnaertMap(float exp) {
    if (!_pMinnaert)
        return;
    UNPORTED("XBVideo::RecalcMinnaertMap");  // no map, see above
}

void XBVideo::UpdateScreenSpace() {
    _Width = static_cast<uint32_t>(_pRenderTarget->GetWidth());
    _Height = static_cast<uint32_t>(_pRenderTarget->GetHeight());
    _ScreenScaleX = _ScreenScaleY = 1.0f;
    // Pictures for the 4:3 screen stay in its shape on a wider one, and on a narrower one (a window of a split screen); one
    // that covers all of it covers this too
    const float wide = _pRenderTarget == _pBackbuffer ? _AspectRatio * 0.75f : 1.0f;
    _State.SetPixelScale(static_cast<float>(_Width), static_cast<float>(_Height), std::max(wide, 1.0f), std::max(1.0f / wide, 1.0f));
}

void XBVideo::SaveRenderTarget() {
    _pOldRenderTarget = _pRenderTarget;
    _pOldDepthbuffer = _pDepthbuffer;
}

void XBVideo::RestoreRenderTarget() {
    SetRenderTarget(_pOldRenderTarget, _pOldDepthbuffer);
    _pOldRenderTarget = _pOldDepthbuffer = nullptr;
}

void XBVideo::SetRenderTarget(ZeroSurface *pColor, ZeroSurface *pDepth) {
    if (pColor)
        _pRenderTarget = static_cast<XBSurface *>(pColor);
    _pDepthbuffer = static_cast<XBSurface *>(pDepth);
    _Dirty |= 1;  // the pixel's size
    _State.SetTarget(_pRenderTarget, _pDepthbuffer);
    UpdateScreenSpace();
}

// The display's gamma ramp: the finished picture goes through it into the copy of the screen, which is free by then
XBSurface *XBVideo::ShowThroughRamp(XBSurface *pPicture) {
    if (!_pRamp)
        return pPicture;
    SetGfxMode(GFXMODE_NORMAL);
    const bool bCurve = picture::g_Options.curve && g_CurveRange.x > 0.0f;
    if (bCurve)
        SetCustom(CURVE_RANGE, g_CurveRange);
    if (bCurve && _bAnew && fsw::gpu::Get().ReadsPicture()) {
        // 1.445 times as bright as the end of the range the formula falls below white again (gxm/zero.fp.in, Curve)
        const bool bLimit = g_CurveRange.x + g_CurveRange.y > 1.44f;
        const int nBlack = _nBlackSince == fsw::gpu::Get().CountDraws() ? _nBlackLines : 0;
        const float border = static_cast<float>(nBlack) / static_cast<float>(GetPictureHeight());
        DrawRect(bLimit ? g_pCurveLimitedMtl : g_pCurveHereMtl, nullptr, pPicture, {}, {0.0f, border, 1.0f, 1.0f - 2.0f * border},
                ZeroColor::WHITE, 1.0f, false);
        return pPicture;
    }
    DrawRect(bCurve ? g_pCurveMtl : _pRampMtl, pPicture, _pScreenCopy, {0.0f, 0.0f, static_cast<float>(pPicture->GetWidth()),
            static_cast<float>(pPicture->GetHeight())}, {0.0f, 0.0f, 1.0f, 1.0f}, ZeroColor::WHITE, 1.0f, false);
    return _pScreenCopy;
}

void XBVideo::Blit() {
    XBTwoLists::Get().Join();
    fsw::gpu::Device &device = fsw::gpu::Get();
    ShowScene();
    device.End(ShowThroughRamp(_pBackbuffer)->GetTexture());
    const bool resized = display::Present();
    TurnBack();
    _bAnew = false;
    device.Begin();
    _State.NewFrame();
    if (resized) {
        int width, height;
        display::TargetSize(width, height);
        _AspectRatio = static_cast<float>(width) / static_cast<float>(height);
        _pBackbuffer->ResizeTarget(width, height);
        _pPrimaryDepthbuffer->ResizeTarget(width, height);
        _pScreenCopy->ResizeTarget(width, height);
        _Dirty |= 1;
        UpdateScreenSpace();
    }
    XBVideo::ClearStatistics();
    ZeroVideo::ClearStatistics();
    FlushDynamicBuffers();
    EndFrame();
    BeginFrame();
    _CurrLighting = 0x201;
    _nLighting = 2;
    SubmitLighting(_pDefaultLights);
}

void XBVideo::BeginAnew() {
    if (_bTurned) {  // the last one wasn't shown
        TurnBack();
        BeginScreen();
    }
    _bAnew = picture::g_Options.shortEnd && _nWindow < 0;
    _nBlackLines = 0;
}

bool XBVideo::TurnPicture() {
    if (!_bAnew || _bTurned || _bScene || display::HasSamples())
        return false;
    _pBackbuffer->SwapTarget(*_pScreenCopy);
    return _bTurned = true;
}

void XBVideo::TurnBack() {
    if (_bTurned)
        _pBackbuffer->SwapTarget(*_pScreenCopy);
    _bTurned = false;
}

void XBVideo::CopyScreen(bool bSamples) {
    fsw::gpu::Get().Copy(_pBackbuffer->GetTexture(), _pScreenCopy->GetTexture(), {}, {}, false, bSamples);
}

// The original's front buffer is the screen itself. Here the display can have another shape: the picture keeps its own.
void XBVideo::ShowFrontbuffer() {
    XBTwoLists::Get().Join();
    fsw::gpu::Device &device = fsw::gpu::Get();
    int displayWidth, displayHeight;
    display::TargetSize(displayWidth, displayHeight);
    const float shape = static_cast<float>(_pFrontbuffer->GetWidth() * displayHeight) /
            static_cast<float>(_pFrontbuffer->GetHeight() * displayWidth);
    const float width = std::min(shape, 1.0f), height = std::min(1.0f / shape, 1.0f);
    BlitFill(ZeroColor(0xff000000));
    CopyTexturePosRect(_pFrontbuffer, _pBackbuffer, (1.0f - width) * 0.5f, (1.0f - height) * 0.5f, width, height, 1.0f,
            false);
    device.End(ShowThroughRamp(_pBackbuffer)->GetTexture());
    display::Present();
    device.Begin();
    _State.NewFrame();
}

void XBVideo::SwapScreen(Screen &screen) {
    _pBackbuffer->SwapTarget(*screen.pBackbuffer);
    _pPrimaryDepthbuffer->SwapTarget(*screen.pDepthbuffer);
    _pScreenCopy->SwapTarget(*screen.pCopy);
    std::swap(_AspectRatio, screen.fAspectRatio);
}

void XBVideo::SizeScreen(Screen &screen, int nWidth, int nHeight) {
    if (!screen.pBackbuffer) {
        screen.pBackbuffer = XBSurface::CreateTarget(CRC("XBVideo_Backbuffer"), SCREEN_WIDTH, SCREEN_HEIGHT,
                D3DFMT_LIN_A8R8G8B8, nWidth, nHeight, true);
        screen.pDepthbuffer = XBSurface::CreateTarget(CRC("XBVideo_ZBuffer"), SCREEN_WIDTH, SCREEN_HEIGHT,
                D3DFMT_LIN_D24S8, nWidth, nHeight, true);
        screen.pCopy = XBSurface::CreateTarget(CRC("XBVideo_ScreenCopy"), SCREEN_WIDTH, SCREEN_HEIGHT,
                D3DFMT_LIN_A8R8G8B8, nWidth, nHeight);
    } else if (screen.pBackbuffer->GetPixelWidth() != nWidth || screen.pBackbuffer->GetPixelHeight() != nHeight) {
        for (XBSurface *surface : {screen.pBackbuffer, screen.pDepthbuffer, screen.pCopy})
            surface->ResizeTarget(nWidth, nHeight);
    }
}

void XBVideo::FreeScreen(Screen &screen) {
    for (XBSurface *surface : {screen.pBackbuffer, screen.pDepthbuffer, screen.pCopy})
        if (surface)
            surface->Release();
    screen = Screen();
}

void XBVideo::UseWindow(int nPlayer, int nWidth, int nHeight) {
    ShowScene();
    if (_nWindow >= 0)
        SwapScreen(_Windows[_nWindow]);
    _nWindow = nPlayer;
    Screen &window = _Windows[nPlayer];
    SizeScreen(window, nWidth, nHeight);
    window.fAspectRatio = static_cast<float>(nWidth) / static_cast<float>(nHeight);
    SwapScreen(window);
    _State.SetView(static_cast<uint64_t>(nPlayer) + 1 + (window.nCuts << 8));
    BeginScreen();
}

void XBVideo::UseWholeScreen() {
    ShowScene();
    if (_nWindow < 0)
        return;
    SwapScreen(_Windows[_nWindow]);
    _nWindow = -1;
    _State.SetView(0);
    BeginScreen();
}

void XBVideo::FreeWindows() {
    UseWholeScreen();
    for (Screen &window : _Windows)
        FreeScreen(window);
    for (Screen &scene : _Scenes)
        FreeScreen(scene);
}

void XBVideo::UseScene() {
    ShowScene();
    const int percent = display::SceneScale();
    Screen &scene = _Scenes[_nWindow + 1];
    if (percent == 100) {
        if (scene.pBackbuffer)
            FreeScreen(scene);
        return;
    }
    SizeScreen(scene, std::max(_pBackbuffer->GetPixelWidth() * percent / 100, 1),
            std::max(_pBackbuffer->GetPixelHeight() * percent / 100, 1));
    scene.fAspectRatio = _AspectRatio;
    SwapScreen(scene);
    _bScene = true;
    BeginScreen();
}

void XBVideo::ShowScene() {
    if (!_bScene)
        return;
    _bScene = false;
    Screen &scene = _Scenes[_nWindow + 1];
    SwapScreen(scene);
    BeginScreen();
    fsw::gpu::Device &device = fsw::gpu::Get();
    device.Copy(scene.pBackbuffer->GetTexture(), _pBackbuffer->GetTexture(), {}, {}, display::SceneIsSharp());
    device.Copy(scene.pDepthbuffer->GetTexture(), _pPrimaryDepthbuffer->GetTexture());  // the cursors stand in the world
}

void XBVideo::BeginScreen() {
    _pCurrTex = g_pDefaultTexGroup;
    Commit(0, static_cast<ZeroSurface *>(nullptr));
    SetRenderTarget(_pBackbuffer, _pPrimaryDepthbuffer);
}

void XBVideo::ShowWindow(int nPlayer, int x, int y, int nWidth, int nHeight) {
    fsw::gpu::Get().Copy(_Windows[nPlayer].pBackbuffer->GetTexture(), _pBackbuffer->GetTexture(), {},
            {x, y, nWidth, nHeight});
}

void XBVideo::BlitFill(ZeroColor color) {
    _State.Clear(1, color, 1.0f, 0);
}

void XBVideo::CoverLines(int nLines) {
    // On a display that is taller than 4:3 what lies over the picture doesn't reach the edges
    _State.CoverLines(_State.GetTall() == 1.0f ? nLines : 0);
}

int XBVideo::GetPictureWidth() const {
    return _pBackbuffer->GetPixelWidth();
}

int XBVideo::GetPictureHeight() const {
    return _pBackbuffer->GetPixelHeight();
}

void XBVideo::LeaveBlack(int nLines) {
    _nBlackLines = nLines;
    _nBlackSince = fsw::gpu::Get().CountDraws();
}

void XBVideo::ClearZBuffer() {
    _State.Clear(2 | 4, ZeroColor(0u), 1.0f, 0);
}

void XBVideo::ClearStencilBuffer(uint32_t dwValue) {
    _State.Clear(4, ZeroColor(0u), 1.0f, dwValue);
}

void XBVideo::ClearAll(ZeroColor color, uint32_t dwStencil) {
    _State.Clear(1 | 2 | 4, color, 1.0f, dwStencil);
}

ZeroCamera *XBVideo::CreateCamera(float nearPlane, float farPlane, float fov, float zoom) {
    return new XBCamera(static_cast<int>(_Width), static_cast<int>(_Height), nearPlane, farPlane, fov, zoom);
}

void XBVideo::VerifyMesh(ZeroObject &Obj) {}

void XBVideo::AddSurface(CRC name, ZeroSurface *surface) {
    surfaceCache.AddItem(name, static_cast<XBSurface *>(surface));
}

ZeroSurface *XBVideo::GetSurface(CRC name) {
    return surfaceCache.FindItem(name);
}

ZeroSurface *XBVideo::UseSurface(CRC name, const ZeroTextureDesc &context) {
    XBSurface *surface = surfaceCache.UseItem(name, &context);
    if (!surface && defaultSurfaceCRC.crc) {
        surface = surfaceCache.FindItem(defaultSurfaceCRC);
        if (surface)
            surface->AddRef();
    }
    return surface;
}

ZeroSurface *XBVideo::UseSurface(CRC name) {
    XBSurface *surface = surfaceCache.FindItem(name);
    if (!surface)
        surface = surfaceCache.FindItem(defaultSurfaceCRC);
    if (surface)
        surface->AddRef();
    return surface;
}

ZeroSurface *XBVideo::MakeSurface(CRC sName, int width, int height, const ZeroTextureDesc &context) {
    return new XBSurface(sName, width, height, &context);
}

void XBVideo::CreateDefaultSurface(CRC name) {
    defaultSurfaceCRC = name;
}

void XBVideo::ClearSurfaces() {
    for (int i = 0; i < 4; i++)
        _State.SetTexture(i, nullptr);
    surfaceCache.Flush();
}

void XBVideo::FlushDynamicBuffers() {}

ZeroMaterial *XBVideo::CreateMaterial(const ZeroMaterialDesc &Desc) {
    XBMaterial *mtl = nullptr;
    switch (Desc.attrib.type) {
    case MTL_TYPE_GENERIC: mtl = new XBGenericMaterial; break;
    case MTL_TYPE_SCROLLING:
    case MTL_TYPE_SCROLLING_DECAL: mtl = new XBScrollingMaterial; break;
    case MTL_TYPE_ALPHABLEND:
    case MTL_TYPE_ALPHATEST:
    case MTL_TYPE_ALPHAKILL:
    case MTL_TYPE_ALPHAADD: mtl = new XBAlphaMaterial; break;
    case MTL_TYPE_SKIN:
    case MTL_TYPE_SKIN_ALPHATEST: mtl = new XBSkinMaterial; break;
    case MTL_TYPE_NORMAL:
    case MTL_TYPE_HEAT: mtl = new XBNormalMaterial; break;
    case MTL_TYPE_DECAL:
    case MTL_TYPE_DECAL_CLAMP: mtl = new XBDecalMaterial; break;
    case MTL_TYPE_BLUR: mtl = new XBBlurMaterial; break;
    case MTL_TYPE_ANIMATED:
    case MTL_TYPE_ANIMATED_DECAL: mtl = new XBAnimatedMaterial; break;
    case MTL_TYPE_ENVMAP: mtl = new XBEnvMaterial; break;
    case MTL_TYPE_CUSTOM: mtl = new XBCustomMaterial; break;
    case MTL_TYPE_BUMP: mtl = new XBBumpMaterial; break;
    case MTL_TYPE_BUMPSPEC:
    case MTL_TYPE_BUMPSPECSKIN:
    case MTL_TYPE_SPEC:
    case MTL_TYPE_SPECSKIN: mtl = new XBSpecMaterial; break;
    case MTL_TYPE_DMG: mtl = new XBDamageMaterial; break;
    case MTL_TYPE_WATER: mtl = new XBWaterMaterial; break;
    default: return nullptr;
    }
    mtl->Create(Desc);
    return mtl;
}

// The types are not the same as in CreateMaterial: here only 0x15 is a bump material
ZeroMaterial *XBVideo::ConstructMaterial(const ZeroMaterialDesc &Desc, const ZeroColor &Diffuse,
        const uint32_t *pScroll) {
    XBMaterial *mtl = nullptr;
    if (pScroll) {  // ConstructScrollingMaterial
        auto *scrolling = new XBScrollingMaterial;
        scrolling->_dwScrollFlags = pScroll[0];
        scrolling->_dwScrollDiffuse_Detail = pScroll[1];
        scrolling->_dwScrollSpec_Bump = pScroll[2];
        mtl = scrolling;
    } else {
        switch (Desc.attrib.type) {
        case MTL_TYPE_GENERIC: mtl = new XBGenericMaterial; break;
        case MTL_TYPE_SCROLLING:
        case MTL_TYPE_SCROLLING_DECAL: mtl = new XBScrollingMaterial; break;
        case MTL_TYPE_ALPHABLEND:
        case MTL_TYPE_ALPHATEST:
        case MTL_TYPE_ALPHAKILL:
        case MTL_TYPE_ALPHAADD: mtl = new XBAlphaMaterial; break;
        case MTL_TYPE_SKIN:
        case MTL_TYPE_SKIN_ALPHATEST: mtl = new XBSkinMaterial; break;
        case MTL_TYPE_NORMAL:
        case MTL_TYPE_HEAT: mtl = new XBNormalMaterial; break;
        case MTL_TYPE_DECAL:
        case MTL_TYPE_DECAL_CLAMP: mtl = new XBDecalMaterial; break;
        case MTL_TYPE_BLUR: mtl = new XBBlurMaterial; break;
        case MTL_TYPE_ANIMATED:
        case MTL_TYPE_ANIMATED_DECAL: mtl = new XBAnimatedMaterial; break;
        case MTL_TYPE_ENVMAP: mtl = new XBEnvMaterial; break;
        case MTL_TYPE_CUSTOM: mtl = new XBCustomMaterial; break;
        case MTL_TYPE_BUMPSKIN: mtl = new XBBumpMaterial; break;
        case MTL_TYPE_BUMP:
        case MTL_TYPE_BUMPSPEC:
        case MTL_TYPE_BUMPSPECSKIN:
        case MTL_TYPE_SPEC:
        case MTL_TYPE_SPECSKIN: mtl = new XBSpecMaterial; break;
        case MTL_TYPE_DMG: mtl = new XBDamageMaterial; break;
        case MTL_TYPE_WATER: mtl = new XBWaterMaterial; break;
        case MTL_TYPE_VOLUMETRIC: mtl = new XBVolumetricMaterial; break;
        default: return nullptr;
        }
    }
    mtl->_Diffuse = Diffuse;
    mtl->_Attrib = Desc.attrib;
    mtl->_AttribFlags = Desc.attribFlags;
    mtl->Create(Desc);
    return mtl;
}

ZeroMaterial *XBVideo::CreateCustomMaterial(ZeroRenderState *pStates, ZeroTextureStage *pTex0, ZeroTextureStage *pTex1,
        ZeroTextureStage *pTex2, ZeroTextureStage *pTex3) {
    auto *mtl = new XBCustomMaterial;
    mtl->Create(ZeroMaterialDesc(CRC("custom"), AttribData(0u), 0, nullptr, 0));
    mtl->SetStateGroup(ZeroStateGroup::Create(8, pStates, pTex0, pTex1, pTex2, pTex3));
    return mtl;
}

ZeroRenderCookie *XBVideo::CreateCookie() {
    return new XBRenderCookie;
}

unsigned int XBVideo::GetVertexSize(unsigned int ZeroFmt) {
    return XBRenderCookie::CalcSize(ZeroFmt);
}

void XBVideo::SetFixedPipeline(bool IsFixedPipeline) {
    if (_IsFixedPipeline == IsFixedPipeline)
        return;
    _IsFixedPipeline = IsFixedPipeline;
    if (IsFixedPipeline) {
        _pCurrShader = nullptr;
        if (_pCurrPixelShader) {
            _pCurrPixelShader = nullptr;
            _DirtyFlags |= 4;
        }
        _Dirty |= 99;
        // The original ends the lights here, and nothing begins them again before the next pass: all that follows has the light of
        // whatever was lit last, another one whenever something enters or leaves the picture
        if (AsOriginal()) {
            SetLightMask(0);
        } else {
            _pKnown->Leave(*this);
            _State.SetTouched();
        }
    }
    if (_nUsedRegs < 0)
        _nUsedRegs = -_nUsedRegs;
}

void XBVideo::SetViewMatrix(const ZeroMatrix &viewMatrix) {
    _mViewMatrix = viewMatrix;
    ZeroMatrix product;
    MatrixMultiply(product, _mViewMatrix, _mProjMatrix);
    _ViewProjMatrix = product.GetFullTranspose();
    _Dirty |= 1;
}

void XBVideo::SetProjMatrix(const ZeroMatrix &projMatrix) {
    _mProjMatrix = projMatrix;
    ZeroMatrix product;
    MatrixMultiply(product, _mViewMatrix, _mProjMatrix);
    _ViewProjMatrix = product.GetFullTranspose();
    _Dirty |= 2;
}

void XBVideo::CommitMatrices() {
    if (!(_Dirty & 3))
        return;
    FrameConstants &frame = _State.Frame();
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            frame.clipRow[i][k] = _ViewProjMatrix[i][k];
    // Pixels of the original's Direct3D have their centres at whole numbers, ours half a pixel further: all that goes
    // through the projection moves by this much. Texts and pictures of the menus count on it to hit their texels.
    const float half = 0.53125f * 2.0f;
    const XBDrawState::Target target = _State.GetTarget(*_pRenderTarget);
    const float x = half / static_cast<float>(target.nWidth);
    const float y = half / static_cast<float>(target.nHeight);
    for (int k = 0; k < 4; k++) {
        frame.clipRow[0][k] += x * _ViewProjMatrix[3][k];
        frame.clipRow[1][k] -= y * _ViewProjMatrix[3][k];
    }
    // The game's camera looks along the fourth row
    const ZeroMatrix &eye = GetEye();
    const ZeroVector3 ahead(_ViewProjMatrix[3][0], _ViewProjMatrix[3][1], _ViewProjMatrix[3][2]);
    const ZeroVector3 off = ahead - ZeroVector3(eye.front___);
    _State.SetMainView(off.Dot(off) < 1e-6f && std::fabs(ahead.Dot(ZeroVector3(eye.posit___)) + _ViewProjMatrix[3][3]) < 1e-2f);
    _Dirty &= ~3u;
}

void XBVideo::SetupDefaultStates() {
    _State.Reset();
    for (int stage = 0; stage < 4; stage++)
        for (const auto &pair : g_StagePairs) {
            const int value =
                pair.state == ZERO_TEXTURESTAGE_TEXCOORDINDEX ? stage : static_cast<int>(pair.value);
            _TStates[stage][pair.state] = {1, 0, value, value, value, 0};
            _State.SetTextureState(stage, pair.state, static_cast<uint32_t>(value));
        }
    for (const auto &pair : g_StatePairs) {
        const int value = static_cast<int>(pair.value);
        _RStates[pair.state] = {1, 0, value, value, value, 0};
        _State.SetRenderState(pair.state, pair.value);
    }
}

void XBVideo::RefreshCurrStates() {}

void XBVideo::Commit(ZeroRenderStateType State, int Value) {
    _RStates[State]._Curr = Value;
    if (State == ZERO_RENDERSTATE_ALPHAREF)
        Value = static_cast<int>(static_cast<float>(Value * _CurrTweakColor.a) * 0.003921569f);
    _State.SetRenderState(State, static_cast<uint32_t>(Value));
}

void XBVideo::Commit(int nStage, ZeroTextureStageType State) {
    CState &state = _TStates[nStage][State];
    state._Curr = state._Pending;
    _State.SetTextureState(nStage, State, static_cast<uint32_t>(state._Curr));
}

void XBVideo::Commit(int nStage, ZeroSurface *pTexture) {
    _State.SetTexture(nStage, static_cast<XBSurface *>(pTexture));
}

void XBVideo::ClearStatistics() {
    s_nPixelShaderChanges = s_nPrimitiveRenders = s_nPolyCount = s_nRenderItems = 0;
}

void XBVideo::GetGammaRamp(GammaRamp *pRamp) {
    *pRamp = _Gamma;
}

void XBVideo::SetGammaRamp(const GammaRamp *pRamp) {
    if (!std::memcmp(&_Gamma, pRamp, sizeof _Gamma))
        return;
    _Gamma = *pRamp;
    if (!_pRamp)
        _pRamp = new XBSurface(CRC("XBVideo_GammaRamp"), 256, 1, 1, D3DFMT_LIN_A8R8G8B8);
    _pRamp->Lock(0);
    for (int i = 0; i < 256; i++)
        _pRamp->SetPixel(i, 0, ZeroColor(_Gamma.red[i], _Gamma.green[i], _Gamma.blue[i], 255));
    _pRamp->Unlock(0);
    bool bFixed = !g_LinearGamma && g_MinGamma < g_MaxGamma;
    for (int i = 0; i < 256; i++)
        bFixed &= _Gamma.red[i] == FixedGamma(i) && _Gamma.green[i] == _Gamma.red[i] && _Gamma.blue[i] == _Gamma.red[i];
    const float width = static_cast<float>(g_MaxGamma - g_MinGamma);
    g_CurveRange = bFixed ? ZeroVector4(255.0f / width, static_cast<float>(-g_MinGamma) / width, 0.0f, 0.0f)
                          : ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f);
}

static float Dot4(const ZeroVector4 &a, const ZeroVector4 &b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

// Where a point is in the pictures' coordinates: what is beside the 4:3 screen is below 0 or above its width
ZeroVector4 XBVideo::CalcWorldToScreen(const ZeroVector3 &WorldPos) {
    const ZeroVector4 p(WorldPos, 1.0f);
    ZeroVector4 r;
    r.w = Dot4(_ViewProjMatrix[3], p);
    r.x = (Dot4(_ViewProjMatrix[0], p) / r.w * _State.GetWide() + 1.0f) * static_cast<float>(_Width >> 1)
            + KELVIN_BORDER;
    r.y = static_cast<float>(_Height >> 1) * (1.0f - Dot4(_ViewProjMatrix[1], p) / r.w * _State.GetTall()) + KELVIN_BORDER;
    r.z = Dot4(_ViewProjMatrix[2], p) / r.w;
    return r;
}

ZeroVector3 XBVideo::CalcViewToScreen(const ZeroVector3 &ViewPos) {
    const ZeroVector4 p = _mProjMatrix.FullTransformPos(ViewPos);
    return ZeroVector3((p.x / p.w * _State.GetWide() + 1.0f) * static_cast<float>(_Width >> 1) + KELVIN_BORDER,
            static_cast<float>(_Height >> 1) * (1.0f - p.y / p.w * _State.GetTall()) + KELVIN_BORDER, _MaxZ * p.z / p.w);
}

ZeroVector3 XBVideo::CalcWorldToProj(const ZeroVector3 &WorldPos) {
    const ZeroVector4 p(WorldPos, 1.0f);
    const float w = 1.0f / Dot4(_ViewProjMatrix[3], p);
    return ZeroVector3(Dot4(_ViewProjMatrix[0], p) * w, Dot4(_ViewProjMatrix[1], p) * w, Dot4(_ViewProjMatrix[2],
            p) * w);
}

ZeroVector3 XBVideo::CalcViewToProj(const ZeroVector3 &ViewPos) {
    const ZeroVector4 p = _mProjMatrix.FullTransformPos(ViewPos);
    return ZeroVector3(p.x / p.w, p.y / p.w, p.z / p.w);
}

uint32_t XBVideo::CalcDepthPrio(const ZeroVector3 &WorldPos) {
    const ZeroVector4 p(WorldPos, 1.0f);
    const float depth = 1.0f - Dot4(_ViewProjMatrix[2], p) / std::fabs(Dot4(_ViewProjMatrix[3], p));
    const float prio = depth >= 0.0f ? std::min(depth, 0.9999f) : 0.0f;
    return static_cast<uint32_t>(std::llrint(static_cast<double>(prio * 4.2949673e+09f)));
}

static void Set(float (&out)[4], float x, float y, float z, float w) {
    out[0] = x;
    out[1] = y;
    out[2] = z;
    out[3] = w;
}

static void Set(float (&out)[4], const ZeroColorValue &c) {
    Set(out, c.r, c.g, c.b, c.a);
}

void XBVideo::SetAmbient(const ZeroColorValue &Color) {
    ZeroVideo::SetAmbient(Color);
    Set(_State.Frame().ambient, Color);
}

void XBVideo::SetSun(const ZeroColorValue &Color, const ZeroVector3 &Dir) {
    ZeroVideo::SetSun(Color, Dir);
    _pKnown->NewSun(_SunColor);
    LightingConstants &lighting = _State.Lighting();
    Set(lighting.sunColour, Color);
    Set(lighting.sunBump, 0.5f - _SunDir.x * 0.5f, 0.5f - _SunDir.y * 0.5f, 0.5f - _SunDir.z * 0.5f, 1.0f);
}

void XBVideo::SetSun2(const ZeroColorValue &Color, const ZeroVector3 &Dir) {
    ZeroVideo::SetSun2(Color, Dir);
    _pKnown->NewLights();
    Set(_State.Lighting().sun2Direction, _SunDir2.x, _SunDir2.y, _SunDir2.z, 1.0f);
}

void XBVideo::SetLightMask(uint32_t Mask) {
    _pKnown->Leave(*this);
    LeaveLights();
    _State.SetTouched();
    _MaskLightsSun2 = Mask & 0x10;
    _MaskLightsSun = Mask & 8;
    _MaskLightsPSH = Mask & 4;
    _MaskLightsVSH = Mask & 2;
    _MaskLights = Mask & 0x1e;
}

void XBVideo::BeginScene() {
    _pCurrObj = nullptr;
    _pKnown->NewScene();
    ResetTempObjects();
    g_DebugBufferingAllowed = true;
    _CurrLighting = 0x201;
    _nLighting = 2;
    _nPictureLighting = 0;
    SubmitLighting(_pDefaultLights);
    FrameConstants &frame = _State.Frame();
    const ZeroVector4 &eye = _pCamera->_WorldMtx.posit___;
    Set(frame.camera, eye.x, eye.y, eye.z, 0.01f);
    Set(frame.ambient, _AmbientColor);
    Set(frame.sunDirection, _SunDir.x, _SunDir.y, _SunDir.z, 1.0f);
    _HWSunColor.Set(_SunColor.r, _SunColor.g, _SunColor.b, 32.0f);
    Set(_State.Lighting().sunColour, _HWSunColor);
}

void XBVideo::EndScene() {
    _pKnown->Leave(*this);
    for (ZeroBucket &bucket : _Buckets)
        bucket.Clear(true);
    ZeroBucket::ResetItems();
    _scrollingOverride = FLT_MAX;
    _TweakColor = ZeroColor::WHITE;
}

// GFXMODE_COVERED: the same triangles again. GFXMODE_SHADE: where a shadow volume left a count
static const struct {
    ZeroRenderStateType state;
    int value;
} s_InShadow[] = {{ZERO_RENDERSTATE_ZFUNC, 0x202}, {ZERO_RENDERSTATE_ZWRITEENABLE, 0}, {ZERO_RENDERSTATE_STENCILENABLE, 1},
        {ZERO_RENDERSTATE_STENCILFUNC, 0x201}, {ZERO_RENDERSTATE_STENCILREF, XBVideo::NO_SHADOW},
        {ZERO_RENDERSTATE_STENCILPASS, 0x1e00}, {ZERO_RENDERSTATE_STENCILFAIL, 0x1e00}, {ZERO_RENDERSTATE_STENCILZFAIL, 0x1e00}};

void XBVideo::SetGfxMode(TGfxMode Mode) {
    _pKnown->Leave(*this);
    if (_GfxMode == Mode)
        return;
    switch (_GfxMode) {
    case GFXMODE_NORMAL:
    case GFXMODE_COLOR_FB:
    case GFXMODE_WHOLE: SetLightMask(0); break;
    case GFXMODE_COVERED:
        SetLightMask(0);
        ClearOverride(ZERO_RENDERSTATE_ZWRITEENABLE);
        ClearOverride(ZERO_RENDERSTATE_ZFUNC);
        break;
    case GFXMODE_SHADE:
        SetLightMask(0);
        for (const auto &s : s_InShadow)
            ClearOverride(s.state);
        break;
    case GFXMODE_AMBIENT:
        SetLightMask(0);
        ClearOverride(ZERO_RENDERSTATE_SPECULARENABLE);
        break;
    case GFXMODE_LIGHT:
        SetLightMask(0);
        for (ZeroRenderStateType state : {ZERO_RENDERSTATE_ALPHABLENDENABLE, ZERO_RENDERSTATE_SRCBLEND,
                     ZERO_RENDERSTATE_DESTBLEND, ZERO_RENDERSTATE_BLENDOP, ZERO_RENDERSTATE_ZBIAS,
                     ZERO_RENDERSTATE_COLORWRITEENABLE, ZERO_RENDERSTATE_ZWRITEENABLE})
            ClearOverride(state);
        break;
    case GFXMODE_SHADOWVOLUME:
        ClearOverride(ZERO_RENDERSTATE_FOGENABLE);
        Set(_State.Frame().sunDirection, _SunDir.x, _SunDir.y, _SunDir.z, 1.0f);
        if (!AsOriginal())
            _CurrLighting = 0x201;  // the first light has the volumes' end in it
        SetStateGroup(g_UndoShadowStatesGroup);
        break;
    case GFXMODE_SPECULAR:
        SetLightMask(0);
        ClearOverride(ZERO_RENDERSTATE_ZBIAS);
        ClearOverride(ZERO_RENDERSTATE_ZWRITEENABLE);
        [[fallthrough]];
    case GFXMODE_COLOR:
        for (ZeroRenderStateType state :
                {ZERO_RENDERSTATE_ALPHABLENDENABLE, ZERO_RENDERSTATE_SRCBLEND, ZERO_RENDERSTATE_DESTBLEND})
            ClearOverride(state);
        break;
    default: break;
    }
    LeavePaint();
    _nSettings += Setting(SETTING_MODE, static_cast<uint32_t>(Mode)) - Setting(SETTING_MODE, static_cast<uint32_t>(_GfxMode));
    _GfxMode = Mode;
    const auto blend = [this](int source, int destination) {
        OverrideState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1);
        OverrideState(ZERO_RENDERSTATE_SRCBLEND, source);
        OverrideState(ZERO_RENDERSTATE_DESTBLEND, destination);
    };
    switch (Mode) {
    case GFXMODE_NORMAL:
    case GFXMODE_COLOR_FB:
    case GFXMODE_WHOLE: SetLightMask(10); break;
    case GFXMODE_COVERED:
        SetLightMask(10);
        OverrideState(ZERO_RENDERSTATE_ZFUNC, 0x202);
        OverrideState(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
        break;
    case GFXMODE_SHADE:
        SetLightMask(10);
        for (const auto &s : s_InShadow)
            OverrideState(s.state, s.value);
        break;
    case GFXMODE_AMBIENT:
        SetLightMask(0x18);
        SetFixedPipeline(false);
        OverrideState(ZERO_RENDERSTATE_SPECULARENABLE, 1);
        break;
    case GFXMODE_LIGHT:
        SetLightMask(6);
        blend(1, 1);
        OverrideState(ZERO_RENDERSTATE_BLENDOP, 0x8006);
        OverrideState(ZERO_RENDERSTATE_ZBIAS, 1);
        OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0x10101);
        OverrideState(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
        break;
    case GFXMODE_COLOR:
        blend(0x306, 0x300);
        SetLightMask(0);
        break;
    case GFXMODE_SPECULAR:
        OverrideState(ZERO_RENDERSTATE_ZBIAS, 2);
        OverrideState(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
        blend(1, 1);
        SetLightMask(8);
        break;
    case GFXMODE_SHADOWVOLUME:
        SaveRenderTarget();
        SetFixedPipeline(false);
        if (!g_DebugShadows) {
            _pSkinShadow = _pSkinShadowRetail;
            _pRigidShadow = _pRigidShadowRetail;
            SetStateGroup(g_ShadowStates);
            SetTexGroup(g_pDefaultTexGroup);
        } else {
            _pSkinShadow = _pSkinShadowDebug;
            _pRigidShadow = _pRigidShadowDebug;
            OverrideState(ZERO_RENDERSTATE_FOGENABLE, 0);
            SetStateGroup(g_pDefaultStates);
            SetTexGroup(g_pDefaultTexGroup);
            Set(_State.Frame().sunDirection, _SunDir.x, _SunDir.y, _SunDir.z, g_DebugShadows & 4 ? 0.0f : 1.0f);
        }
        break;
    default: break;
    }
}

void XBVideo::SetShader(XBShader *pShader) {
    _pCurrShader = pShader;
    if (!pShader) {
        SetFixedPipeline(true);
        return;
    }
    SetFixedPipeline(false);
    if (_pCurrPixelShader != pShader->_pPSH) {
        _pCurrPixelShader = pShader->_pPSH;
        Count(s_nPixelShaderChanges);
        for (int i = 0; _pCurrPixelShader && i < 4; i++) {
            const uint32_t c = _pCurrPixelShader->start[i];
            const float value[4] = {
                static_cast<float>(c >> 16 & 255) / 255.0f, static_cast<float>(c >> 8 & 255) / 255.0f,
                    static_cast<float>(c & 255) / 255.0f, static_cast<float>(c >> 24) / 255.0f};
            _State.SetParam(i, value);
        }
        _DirtyFlags |= 4;
    }
    _DirtyFlags |= 0x18;
}

void XBVideo::CommitCodec(uint32_t DirtyCodec, uint32_t Codec) {
    _State.SetCodec(Codec, g_PosCodecLookup[Codec >> 16 & 15]);
    _CurrCodec = Codec;
}

void XBVideo::CommitRegisters() {
    if (_nUsedRegs <= 0)
        return;
    _State.SetObjects(_MatrixRegs, _nUsedRegs);  // inlined
    _nUsedRegs = -_nUsedRegs;
}

void XBVideo::LeaveLights() {
    if (_nLightsLeft < 0)
        return;
    const unsigned short lighting = _CurrLighting;
    const uint32_t dirty = _DirtyFlags;
    _CurrLighting = static_cast<unsigned short>(_nLightsLeft);
    _DirtyFlags |= 0x3e;
    CommitLights();
    _CurrLighting = lighting;
    _DirtyFlags = dirty;
}

// The passes that write the light take the paint as it is, and the limit of the alpha test with it
void XBVideo::LeavePaint() {
    if (_bPaintLeft && (_CurrMtlColor != _PaintLeft[0] || _CurrTweakColor != _PaintLeft[1]))
        SetPaint(_PaintLeft[0], _PaintLeft[1]);
    _bPaintLeft = false;
}

void XBVideo::SetPaint(const ZeroColor &Material, const ZeroColor &Color) {
    const bool alpha = _CurrTweakColor.a != Color.a;
    _CurrMtlColor = Material;
    _CurrTweakColor = Color;
    const auto channel = [](int material, int tweak, float mask, float override) {
        return static_cast<float>(material * tweak) * 1.53787e-05f * mask + override;
    };
    _CurrPaint.r = channel(_CurrMtlColor.r, _CurrTweakColor.r, _PaintMask.r, _PaintOverride.r);
    _CurrPaint.g = channel(_CurrMtlColor.g, _CurrTweakColor.g, _PaintMask.g, _PaintOverride.g);
    _CurrPaint.b = channel(_CurrMtlColor.b, _CurrTweakColor.b, _PaintMask.b, _PaintOverride.b);
    _CurrPaint.a = channel(_CurrMtlColor.a, _CurrTweakColor.a, _PaintMask.a, _PaintOverride.a);
    Set(_State.Surface().paint, _CurrPaint);
    if (alpha) {
        Commit(ZERO_RENDERSTATE_ALPHAREF, _RStates[ZERO_RENDERSTATE_ALPHAREF]._Curr);
        SetRenderState(ZERO_RENDERSTATE_ALPHAREF, _RStates[ZERO_RENDERSTATE_ALPHAREF]._Default);
    }
}

void XBVideo::CommitLights() {
    _nLightsLeft = -1;
    if (_CurrLighting > 0x1ff)
        _CurrLighting = 1;  // inlined
    const ZeroLighting &lighting = _Lighting[_CurrLighting];
    if (_MaskLightsSun & _DirtyFlags) {
        Set(_State.Lighting().sunColour, lighting._SunColor);
        _DirtyFlags &= ~8u;
    }
    if (_MaskLightsSun2 & _DirtyFlags) {
        const float inverse[4] = {1.0f / _SunColor.r, 1.0f / _SunColor.g, 1.0f / _SunColor.b, 1.0f};
        _State.SetParam(0, inverse);
        _DirtyFlags &= ~0x10u;
    }
    // What stands far away (SkyDome.cpp) counts three lights whatever it has. In the original the others are those of the last
    // thing that had some
    if (_MaskLightsVSH & _DirtyFlags && !AsOriginal())
        _State.EndLights(lighting._nLights);
    if (!lighting._nLights) {
        _DirtyFlags &= ~6u;
        return;
    }
    if (_MaskLightsVSH & _DirtyFlags) {
        LightingConstants &constants = _State.Lighting();
        for (int i = 0; i < lighting._nLights; i++) {
            const ZeroPointLight &light = *lighting._pLights[i];
            Set(constants.light[i].position, light._Pos.x, light._Pos.y, light._Pos.z, light._Pos.w);
            Set(constants.light[i].colour, light._Color);
        }
        _DirtyFlags &= ~2u;
    }
    if (_MaskLightsPSH & _DirtyFlags) {
        for (int i = 0; i < lighting._nLights; i++) {
            const ZeroColorValue &c = lighting._pLights[i]->_Color;
            const float colour[4] = {c.r, c.g, c.b, c.a};
            _State.SetParam(i, colour);
        }
        _DirtyFlags &= ~4u;
    }
}

// Paint: in place of the material's own colour
void XBVideo::InternalUpdate(XBMaterial *pMtl, uint32_t Codec, uint32_t nLights, const ZeroColor &Paint) {
    const uint32_t version = static_cast<uint32_t>(ZeroMaterial::s_StateVersionLookup[_GfxMode][1]) * nLights +
                             static_cast<uint32_t>(ZeroMaterial::s_StateVersionLookup[_GfxMode][0]);
    ZeroTexGroup *textures = pMtl->_pTexGroups[version];
    ZeroStateGroup *states = pMtl->_pStateGroups[version];
    if (_OverrideTex && _pCurrTex != textures)
        SetTexGroup(textures);
    if (_pCurrStates != states)
        SetStateGroup(states);
    else if (_CurrTweakAlpha != (_TweakColor.a != 0xff))
        UpdateTweakAlpha(_TweakColor.a != 0xff);
    CommitRegisters();
    if (_CurrCodec != Codec)
        CommitCodec(_CurrCodec ^ Codec, Codec);
    if (_GfxMode != GFXMODE_AMBIENT && _GfxMode != GFXMODE_LIGHT) {
        _bPaintLeft = false;
        if (_CurrMtlColor != Paint || _CurrTweakColor != _TweakColor)
            SetPaint(Paint, _TweakColor);
    }
    if (_MaskLights & _DirtyFlags)
        CommitLights();
    if ((_GfxMode == GFXMODE_NORMAL || _GfxMode == GFXMODE_COLOR_FB || _GfxMode >= GFXMODE_WHOLE) && _DmgBlendHW != _DmgBlend[3]) {
        const float damage = _DmgBlend[3];
        const float step = damage <= 9.0f ? std::floor(damage) : 9.0f;
        const float low = std::clamp(step * 0.1f - 0.003921569f, 0.0f, 1.0f);
        Set(_State.Surface().damage, 0.99215686f, damage * 0.1f - 0.001f, std::clamp(low + 0.11f, 0.0f, 1.0f), low);
        _DmgBlendHW = damage;
    }
}

void XBVideo::Update(XBMaterial *pMtl, uint32_t Codec) {
    XBShader *shader = pMtl->GetShader(0);
    if (_pCurrShader != shader)
        SetShader(shader);
    InternalUpdate(pMtl, Codec, 0, pMtl->_Diffuse);
}

void XBVideo::Update(const ZeroRenderDescriptor &Desc, XBMaterial *pMtl, uint32_t nLights) {
    XBShader *shader = _OverrideShader ? _pShaderOverride : pMtl->GetShader(nLights);
    _pCurrObj = nullptr;
    _State.SetOwner(nullptr);
    if (_pCurrShader != shader || !shader)
        SetShader(shader);
    CommitMatrices();
    InternalUpdate(pMtl, Desc._Codec, nLights, pMtl->_Diffuse);
}

void XBVideo::SetupItem(ZeroRenderItem &Item) {
    if (_pCurrObj == Item._pObject)
        return;
    _pCurrObj = Item._pObject;
    _State.SetOwner(Item._pObject);
    Item._pObject->RenderSetup(Item);
}

void XBVideo::Update(ZeroRenderItem &Item, uint32_t nLights) {
    ZeroMesh *mesh = Item._pObject->_pMesh;
    const ZeroRenderDescriptor *desc = mesh->GetPrimitive(Item._nPrim);
    auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[Item._nPrim]);
    XBShader *shader = _OverrideShader ? _pShaderOverride : mtl->GetShader(nLights);
    if (_pCurrShader != shader)
        SetShader(shader);
    if (_CurrLighting != Item._nLighting) {
        _CurrLighting = static_cast<unsigned short>(Item._nLighting);
        _DirtyFlags |= 0x3e;
    }
    SetupItem(Item);
    _TweakColor = Item._Color;
    _DmgBlend[3] = Item._DmgValue;
    _scrollingOverride = Item._ScrollingOverride;
    InternalUpdate(mtl, desc->_Codec, nLights, Item._MtlPaint);
}

// The fixed functions of the graphics chip, for what has no shader: the vertex colour, times the texture when stage 0
// asks for it
XBShader *XBVideo::GetFixedShader(bool bScreen, bool bTextured, bool bFog) {
    static const VertexProgram programs[4] = {
        {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_DIFFUSE, COLOUR_NONE}, {SLOT_NONE, SLOT_NONE, SLOT_NONE, SLOT_NONE},
                0},
        {GPU_SHADER_ZERO, POSITION_SCREEN, {COLOUR_DIFFUSE, COLOUR_NONE}, {SLOT_NONE, SLOT_NONE, SLOT_NONE, SLOT_NONE},
                0},
        {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_DIFFUSE, COLOUR_NONE}, {SLOT_UV, SLOT_NONE, SLOT_NONE, SLOT_NONE},
                0},
        {GPU_SHADER_ZERO, POSITION_SCREEN, {COLOUR_DIFFUSE, COLOUR_NONE}, {SLOT_UV, SLOT_NONE, SLOT_NONE, SLOT_NONE},
                0},
    };
    static const PixelProgram clear = {GPU_SHADER_ZERO, PIXEL_TEXTURE, WITH_CLEAR};
    static XBShader shaders[8];
    const size_t i = (bScreen ? 1u : 0u) + (bTextured ? 2u : 0u);
    XBShader &shader = shaders[i + (bFog ? 4 : 0)];
    if (!shader._pVSH) {
        shader._pVSH = new XBVertexShader(&programs[i], 0);
        shader._pPSH = bFog ? &g_PixelPrograms[bTextured ? PSH_T1 : PSH_T0] : &clear;
    }
    return &shader;
}

XBShader *XBVideo::GetFixedShader(uint32_t ZeroFmt) {
    const auto &stage = _TStates[0];
    const int op = stage[ZERO_TEXTURESTAGE_COLOROP]._Curr;
    const bool bTextured = _pCurrTex->_pTextures[0]
            && (op == 4 || (op == 2 && stage[ZERO_TEXTURESTAGE_COLORARG1]._Curr == 2));
    return GetFixedShader((ZeroFmt & ZERO_FORMAT_POSITION4) != 0, bTextured, _State.HasFog());
}

void XBVideo::Draw(const ZeroRenderDescriptor &Desc) {
    _State.Draw(Desc, _pCurrShader ? _pCurrShader : GetFixedShader(Desc.format));
    Count(s_nPrimitiveRenders);
}

void XBVideo::Render(ZeroRenderDescriptor &Desc, ZeroMaterial *pMtl) {
    Update(Desc, static_cast<XBMaterial *>(pMtl), 0);
    static_cast<XBMaterial *>(pMtl)->Render(Desc);
}

void XBVideo::RenderItem(ZeroRenderItem &Item, int nLights) {
    DrawItem(Item, nLights);
    if (Item._nStanding != ZeroRenderItem::NOT_STANDING)
        StandingScene::Get().CheckDraw(*this, Item);
}

void XBVideo::DrawItem(ZeroRenderItem &Item, int nLights) {
    Count(s_nRenderItems);
    XBKnownDraws &known = *_pKnown;
    if (known.Draw(*this, Item, static_cast<uint32_t>(nLights)))
        return;
    if (Item._nPrim == -1) {
        if (_CurrLighting != Item._nLighting) {
            _CurrLighting = static_cast<unsigned short>(Item._nLighting);
            _DirtyFlags |= 0x3e;
        }
        // The original leaves the tint of the item before it here: a thing that fades as a whole has only its own alpha
        if (!AsOriginal()) {
            _TweakColor = Item._Color;
            _DmgBlend[3] = Item._DmgValue;
            _scrollingOverride = Item._ScrollingOverride;
        }
        Item._pObject->RenderSetup(Item);
        // A tree too far away to have leaves (CBillboardTree) sets its matrix and draws nothing. In the original the rest of
        // the object that was drawn right before it stands at the tree's place then
        if (!AsOriginal())
            _pCurrObj = nullptr;
        return;
    }
    ZeroMesh *mesh = Item._pObject->_pMesh;
    auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[Item._nPrim]);
    if (!mtl->GetShader(static_cast<uint32_t>(nLights))) {
        known.KeepNothing(*this, Item, static_cast<uint32_t>(nLights));
        return;
    }
    Update(Item, static_cast<uint32_t>(nLights));
    const ZeroRenderDescriptor &desc = *mesh->GetPrimitive(Item._nPrim);
    if (mtl->_dwFlags & 4)
        mtl->Render(desc);
    else
        Draw(desc);
    known.Keep(*this, Item, static_cast<uint32_t>(nLights));
}

void XBVideo::RenderLitItem(ZeroRenderItem &Item) {
    const auto nLights = static_cast<uint32_t>(_Lighting[Item._nLighting]._nLights);
    if (!nLights)
        return;
    XBKnownDraws &known = *_pKnown;
    if (known.Draw(*this, Item, nLights)) {
        Item._nLighting = 1;
        return;
    }
    ZeroMesh *mesh = Item._pObject->_pMesh;
    auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[Item._nPrim]);
    if (!mtl->GetShader(nLights))
        return;
    Update(Item, nLights);
    mtl->Render(*mesh->GetPrimitive(Item._nPrim));
    known.Keep(*this, Item, nLights);
    Item._nLighting = 1;
}

bool XBVideo::IsMirrored(const ZeroRenderItem &Item) {
    return Item._nPrim >= 0 && (Item._pObject->_Flags & ZeroObject::FLAG_REFLECT ||
                                       Item._pObject->_pMesh->_paMaterials[Item._nPrim]->_AttribFlags & 0x2000000);
}

void XBVideo::RenderReflectItem(ZeroRenderItem &Item) {
    XBKnownDraws &known = *_pKnown;
    if (known.Draw(*this, Item, 0))
        return;
    ZeroMesh *mesh = Item._pObject->_pMesh;
    const ZeroRenderDescriptor &desc = *mesh->GetPrimitive(Item._nPrim);
    auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[Item._nPrim]);
    XBShader *shader = mtl->_AttribFlags & 0x2000000 ? _pSkinReflectShader : _pReflectShader;
    if (_pCurrShader != shader)
        SetShader(shader);
    SetupItem(Item);
    _TweakColor = Item._Color;
    _DmgBlend[0] = 2.0f;
    _DmgBlend[1] = XBWaterManager::Get().getClipHeight();
    _DmgBlend[2] = max_skin;
    _DmgBlend[3] = max_static;
    InternalUpdate(mtl, desc._Codec, 0, mtl->_Diffuse);
    Set(_State.Surface().damage, _DmgBlend[0], _DmgBlend[1], _DmgBlend[2], _DmgBlend[3]);
    _DmgBlendHW = -1.0f;
    const float mask = XBWaterManager::Get().getSpecularMask();
    const float grey[4] = {mask, mask, mask, mask};
    SetPixelConstant(7, grey, 1);
    Draw(desc);
    known.Keep(*this, Item, 0);
}

void XBVideo::RenderVoxelItem(ZeroRenderItem &Item) {
    ZeroMesh *mesh = Item._pObject->_pMesh;
    auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[Item._nPrim]);
    if (!mtl->GetShader(0))
        return;
    Update(Item, 0);
    CommitMatrices();
    const ZeroRenderDescriptor &desc = *mesh->GetPrimitive(Item._nPrim);
    if (mtl->_dwFlags & 4)
        mtl->Render(desc);
    else
        Draw(desc);
}

void XBVideo::RenderVoxelShadowItem(ZeroRenderItem &Item) {
    ZeroMesh *mesh = Item._pObject->_pMesh;
    const ZeroRenderDescriptor &desc = *mesh->GetPrimitive(Item._nPrim);
    auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[Item._nPrim]);
    if (!(mtl->_AttribFlags & 0x2000000))
        return;
    if (_pCurrShader != _pVoxelSkinShadow)
        SetShader(_pVoxelSkinShadow);
    CommitMatrices();
    SetupItem(Item);
    _TweakColor = Item._Color;
    InternalUpdate(mtl, desc._Codec, 0, mtl->_Diffuse);
    Draw(desc);
}

// How high the plane lies on which the volume ends
float XBVideo::GetShadowEnd(const ZeroObject &Object, const ZeroVector3 &sun) const {
    const bool own = std::fabs(sun.x - _SunDir.x) > 0.01f || std::fabs(sun.y - _SunDir.y) > 0.01f ||
                     std::fabs(sun.z - _SunDir.z) > 0.01f;
    return Object._WorldMtx.posit___.y - (own ? 1.0f : s__projDiff);
}

// The volume's back faces count up where they are behind the scene, the front faces down
void XBVideo::RenderShadowItem(ZeroRenderItem &Item) {
    const ZeroRenderDescriptor &desc = *Item._pObject->_pMesh->GetPrimitive(Item._nPrim);
    XBShader *shader = desc.format & ZERO_FORMAT_SHADOW ? _pSkinShadow : _pRigidShadow;
    if (_pCurrShader != shader)
        SetShader(shader);
    SetupItem(Item);
    CommitRegisters();
    if (_CurrCodec != desc._Codec)
        CommitCodec(_CurrCodec ^ desc._Codec, desc._Codec);
    const ZeroVector3 &sun = Item._SunDir;
    Set(_State.Lighting().light[0].position, 0.0f, 0.0f, 0.0f, GetShadowEnd(*Item._pObject, sun));
    Set(_State.Frame().sunDirection, sun.x, sun.y, sun.z, 1.0f);
    // With a mark beside the count (CSceneManager::RenderWhole) it doesn't begin at 0
    const bool marks = _RStates[ZERO_RENDERSTATE_STENCILMASK]._Curr != -1;
    // The back faces first, for the counter stops at 0. Where a volume has no hole the order makes no difference
    if (marks && picture::g_Options.bothSides && static_cast<XBRenderCookie *>(desc.cookie)->IsClosed(desc)) {
        OverrideState(ZERO_RENDERSTATE_STENCILZFAIL, 0x8507);
        OverrideState(ZERO_RENDERSTATE_CULLMODE, XBDrawState::CULL_COUNT);
        Draw(desc);
    } else {
        OverrideState(ZERO_RENDERSTATE_STENCILZFAIL, 0x1e02);
        OverrideState(ZERO_RENDERSTATE_CULLMODE, 0x900);
        Draw(desc);
        OverrideState(ZERO_RENDERSTATE_STENCILZFAIL, 0x1e03);
        OverrideState(ZERO_RENDERSTATE_CULLMODE, 0x901);
        if (marks)
            OverrideState(ZERO_RENDERSTATE_STENCILFUNC, 0x201);
        Draw(desc);
        if (marks)
            OverrideState(ZERO_RENDERSTATE_STENCILFUNC, 0x207);
    }
    ClearOverride(ZERO_RENDERSTATE_CULLMODE);
    ClearOverride(ZERO_RENDERSTATE_STENCILZFAIL);
}

bool XBVideo::Blends(const ZeroRenderItem &Item) {
    return (Item._pObject->_pMesh->_paMaterials[Item._nPrim]->_Attrib.flags & MTL_FLAG_TRANSLUCENT) != 0;
}

// Its shine goes into the bloom: the object's wish or the material's
bool XBVideo::Glows(const ZeroRenderItem &Item) {
    return Item._pObject->_Flags >> 20 & 1 || Item._pObject->_pMesh->_paMaterials[Item._nPrim]->_AttribFlags & 0x80000000;
}

bool XBVideo::IsSolidDecal(const ZeroRenderItem &Item) {
    const auto &material = *static_cast<const XBMaterial *>(Item._pMaterial);
    const XBShader *shader = material._ShaderGroup.getShader(GFXMODE_WHOLE, 0);
    if (!picture::g_Options.solidDecals || !shader || shader->_pPSH->pixel != PIXEL_WHOLE || !(shader->_pPSH->with & WITH_ALPHA) ||
            Item._MtlPaint.a != 255 || Item._Color.a != 255)
        return false;
    for (const ZeroTextureStage *s = material._pStateGroups[8]->_pTStates[0]; s->op != ZERO_TEXTURESTAGE_END; s++)
        if ((s->op == ZERO_TEXTURESTAGE_ADDRESSU || s->op == ZERO_TEXTURESTAGE_ADDRESSV) && s->value == 4)
            return false;  // the border beside the texture is clear
    const auto *texture = static_cast<const XBSurface *>(material._pTexGroups[8]->_pTextures[0]);
    if (!texture || !texture->IsOpaque())
        return false;
    switch (shader->_pVSH->_pData->colour[0]) {
    case COLOUR_PAINT:
    case COLOUR_PAINT_DIFFUSE_SOLID: return true;
    case COLOUR_PAINT_DIFFUSE:
    case COLOUR_PAINT_RED:
    case COLOUR_PAINT_GREEN_ALPHA:
    case COLOUR_PAINT_ALPHA:
        return static_cast<XBRenderCookie *>(Item._pDesc->cookie)->HasSolidCorners(*Item._pDesc,
                shader->_pVSH->_pData->colour[0] == COLOUR_PAINT_GREEN_ALPHA);
    default: return false;
    }
}

// Before RenderItem in a loop of one's own
void XBVideo::PrepareItems() {
    SetFixedPipeline(false);
    CommitMatrices();
}

bool XBVideo::HasStanding() const {
    return _pKnown == &XBKnownDraws::Get();
}

// What the last draw into the water's mirror leaves, known or not
void XBVideo::LeaveMirror() {
    _DmgBlend[0] = 2.0f;
    _DmgBlend[1] = XBWaterManager::Get().getClipHeight();
    _DmgBlend[2] = max_skin;
    _DmgBlend[3] = max_static;
    _DmgBlendHW = -1.0f;
}

// Flags: 1 sorted, 2 and 4 this one or all are empty afterwards, 8 without lights, 0x10 in the water's mirror, 0x20 only
// what blends, 0x40 all but that
void XBVideo::RenderBucket(int nBucket, uint32_t Flags) {
    ZeroBucket &bucket = _Buckets[nBucket];
    StandingScene &standing = nBucket == 0xf ? StandingScene::GetMirrored() : StandingScene::Get();
    if (_bRenderingEnabled && (bucket.GetCount() > 0 || (HasStanding() && standing.Count(nBucket)))) {
        if (Flags & 1)
            bucket.Sort();
        const ZeroColor tweak = _TweakColor;
        PrepareItems();
        static const struct {
            ZeroRenderStateType state;
            int value;
        } shadow[] = {{ZERO_RENDERSTATE_MULTISAMPLEMODE, 2}, {ZERO_RENDERSTATE_ZENABLE, 1},
                {ZERO_RENDERSTATE_ZWRITEENABLE, 0}, {ZERO_RENDERSTATE_ZFUNC, 0x203},
                {ZERO_RENDERSTATE_ALPHABLENDENABLE, 0}, {ZERO_RENDERSTATE_COLORWRITEENABLE, 0},
                {ZERO_RENDERSTATE_STENCILENABLE, 1}, {ZERO_RENDERSTATE_STENCILFUNC, 0x207},
                {ZERO_RENDERSTATE_STENCILREF, NO_SHADOW}, {ZERO_RENDERSTATE_STENCILPASS, 0x1e00},
                {ZERO_RENDERSTATE_STENCILFAIL, 0x1e00}};
        const bool volumes = _GfxMode == GFXMODE_SHADOWVOLUME && !(Flags & 0x10);
        bool mirrored = false;
        if (Flags & 0x10) {
            _bMirror = true;
            _State.SetTouched();
        }
        if (volumes)
            for (const auto &s : shadow)
                OverrideState(s.state, s.value);
        const auto wanted = [&](bool bBlends) { return !(Flags & 0x60) || bBlends == ((Flags & 0x20) != 0); };
        standing.Draw(bucket, nBucket, Flags & 0x10 ? StandingScene::MIRROR : StandingScene::FIRST, [&](ZeroRenderItem &item) {
            if (Flags & 0x60 && !wanted(Blends(item)))
                return;
            if (Flags & 0x10) {
                const bool seen = IsMirrored(item) && (mirrored = true) && occlusion::IsInWater(*item._pObject);
                const uint16_t part = item._nStanding;
                if (part != ZeroRenderItem::NOT_STANDING)
                    standing.CheckChoice(item, seen == (standing.IsMirrored(part) && standing.IsInWater(part)));
                if (seen) {
                    RenderReflectItem(item);
                    if (part != ZeroRenderItem::NOT_STANDING)
                        standing.CheckDraw(*this, item);
                }
            } else if (volumes)
                RenderShadowItem(item);
            else if (_GfxMode == GFXMODE_LIGHT)
                RenderLitItem(item);
            else if ((_GfxMode == GFXMODE_NORMAL || _GfxMode == GFXMODE_COLOR_FB || _GfxMode >= GFXMODE_WHOLE) && !(Flags & 8))
                RenderItem(item, _Lighting[item._nLighting]._nLights);
            else
                RenderItem(item, 0);
        }, [&](uint16_t part) {
            return wanted(standing.Blends(part)) &&
                   (!(Flags & 0x10) || (standing.IsMirrored(part) && (mirrored = true) && standing.IsInWater(part)));
        });
        if (volumes)
            for (size_t i = std::size(shadow); i-- > 0;)
                ClearOverride(shadow[i].state);
        _pKnown->Leave(*this);
        if (Flags & 0x10) {
            _bMirror = false;
            _State.SetTouched();
        }
        if (mirrored)
            LeaveMirror();
        _TweakColor = tweak;
    }
    if (Flags & 4) {
        for (ZeroBucket &b : _Buckets)
            b.Clear(true);
        ZeroBucket::ResetItems();
    } else if (Flags & 2) {
        bucket.Clear(false);
    }
}

ZeroRenderItem &XBVideo::SubmitCallback(ZeroObject &Obj, uint32_t Flags) {
    if (_pTaken)
        _pTaken->whole = false;
    ZeroRenderItem &item = _Buckets[6].Add(CalcDepthPrio(Obj._WorldMtx.posit___));
    _Buckets[6]._bCallbacks = true;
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
    item._nLighting = static_cast<short>(_nLighting);
    item._DmgValue = _DmgBlend[3];
    item._ScrollingOverride = _scrollingOverride;
    item._bLitByPicture = false;
    return item;
}

// 0xffff leaves a channel as the material and the item have it
void XBVideo::OverridePaint(uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    _pKnown->Leave(*this);
    LeavePaint();
    const auto mask = [](uint32_t v) { return v == 0xffff ? 1.0f : 0.0f; };
    const auto value = [](uint32_t v) { return v == 0xffff ? 0.0f : static_cast<float>(v) * 0.003921569f; };
    _PaintMask.Set(mask(r), mask(g), mask(b), mask(a));
    _PaintOverride.Set(value(r), value(g), value(b), value(a));
    const uint32_t now[4] = {r, g, b, a};
    for (uint32_t i = 0; i < 4; i++) {
        const auto setting = [i](uint32_t v) { return v == 0xffff ? 0 : Setting(SETTING_PAINT + i, v); };
        _nSettings += setting(now[i]) - setting(_PaintSettings[i]);
        _PaintSettings[i] = now[i];
    }
    _CurrMtlColor.Set(1, 2, 3, 4);  // none has this one: the next draw makes the paint anew
}

void XBVideo::OverrideTexGroup(ZeroTexGroup *pTex) {
    KnownMark::Forget();
    if (pTex)
        SetTexGroup(pTex);
    _OverrideTex = pTex ? 0 : 0xffffffff;
}

void XBVideo::DrawRect(XBCustomMaterial *pMtl, ZeroSurface *pSource, ZeroSurface *pTarget, const float (&Uv)[4],
        const float (&Rect)[4], const ZeroColor &color, float Alpha, bool AlphaKill) {
    ZeroTexGroup textures;
    textures.Init(pSource, pMtl == _pRampMtl ? _pRamp : nullptr, nullptr, nullptr);
    pMtl->SetTexGroup(&textures);
    pMtl->SetStateGroup(AlphaKill ? _pCopyStatesAlphaKill : _pCopyStates);
    const float width = static_cast<float>(pTarget == _pBackbuffer ? static_cast<int>(_pBackbuffer->GetWidth())
            : pTarget->GetWidth());
    const float height = static_cast<float>(pTarget->GetHeight());
    const float x0 = Rect[0] * width, y0 = Rect[1] * height, x1 = x0 + Rect[2] * width, y1 = y0 + Rect[3] * height;
    ZeroRenderDescriptor desc;
    desc.format = pSource ? 0x111 : 0x11;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(9, rec);
    rec.AddVertexPos(x0, y0, 1.0f, 1.0f);
    rec.AddVertexPos(x0, y1, 1.0f, 1.0f);
    rec.AddVertexPos(x1, y1, 1.0f, 1.0f);
    rec.AddVertexPos(x1, y0, 1.0f, 1.0f);
    const auto alpha = static_cast<unsigned char>(Alpha * 255.0f);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(ZeroColor(color.r, color.g, color.b, alpha));
    if (pSource) {
        rec.AddVertexUV(0, Uv[0], Uv[1]);
        rec.AddVertexUV(0, Uv[0], Uv[3]);
        rec.AddVertexUV(0, Uv[2], Uv[3]);
        rec.AddVertexUV(0, Uv[2], Uv[1]);
    }
    desc.Unlock();
    SaveRenderTarget();
    SetRenderTarget(pTarget, nullptr);
    _TweakColor.a = alpha;
    Render(desc, pMtl);
    RestoreRenderTarget();
    pMtl->SetTexGroup(g_pDefaultTexGroup);
    _pCurrTex = g_pDefaultTexGroup;
    Commit(0, static_cast<ZeroSurface *>(nullptr));
    // The ramp, which the original's display has and not its pictures, must not stay as the light of a mountain without a lightmap
    if (textures._pTextures[1])
        Commit(1, static_cast<ZeroSurface *>(nullptr));
}

void XBVideo::CopyTextureUVPosRect(ZeroSurface *pSource, ZeroSurface *pTarget, float u1, float v1, float u2, float v2,
        float xl, float yt, float rw, float rh, float Alpha, bool AlphaKill) {
    const auto w = static_cast<float>(pSource->GetWidth()), h = static_cast<float>(pSource->GetHeight());
    DrawRect(_pCopyMtl, pSource, pTarget, {w * u1, h * v1, w * u2, h * v2}, {xl, yt, rw, rh}, ZeroColor::WHITE, Alpha,
            AlphaKill);
}

void XBVideo::CopyTexturePosRect(ZeroSurface *pSource, ZeroSurface *pTarget, float xl, float yt, float rw, float rh,
        float Alpha, bool AlphaKill) {
    CopyTextureUVPosRect(pSource, pTarget, 0.0f, 0.0f, 1.0f, 1.0f, xl, yt, rw, rh, Alpha, AlphaKill);
}

void XBVideo::ClearPosRect(ZeroSurface *pTarget, const ZeroColor &color, float xl, float yt, float rw, float rh,
        float Alpha, bool AlphaKill) {
    DrawRect(_pCopyMtlT0, nullptr, pTarget, {0.0f, 0.0f, 0.0f, 0.0f}, {xl, yt, rw, rh}, color, Alpha, AlphaKill);
}

void XBVideo::CopyTexture(ZeroSurface *pSource, ZeroSurface *pTarget, float Alpha, bool AlphaKill) {
    CopyTexturePosRect(pSource, pTarget, 0.0f, 0.0f, 1.0f, 1.0f, Alpha, AlphaKill);
}

// Constants by the original's numbers, for the parts that set their own
void XBVideo::SetPixelConstant(int nRegister, const void *pData, uint32_t nCount) {
    const auto *values = static_cast<const float *>(pData);
    for (int n = nRegister; n < nRegister + static_cast<int>(nCount); n++, values += 4) {
        if (n == 0)
            std::memcpy(_State.Frame().ambient, values, sizeof(float[4]));
        else if (n == 2)
            std::memcpy(_State.Lighting().sunColour, values, sizeof(float[4]));
        else if (n == 3)
            _pKnown->NewLights(), std::memcpy(_State.Lighting().sunBump, values, sizeof(float[4]));
        else if (n >= 4 && n < 8)
            _State.SetParam(n - 4, values);
    }
}

void XBVideo::SetScroll(int nPair, const ZeroVector4 &way) {
    const float first[4] = {way.x, way.y, 0.0f, 0.0f}, second[4] = {way.z, way.w, 0.0f, 0.0f};
    _State.SetScroll(nPair, first);
    _State.SetScroll(nPair + 1, second);
}

void XBVideo::SetCustom(int n, const ZeroVector4 &value) {
    _State.SetCustom(n, &value.x, 1);
}

// The original takes the memory from a texture of this name in the level's file
XBSurface *XBVideo::UseReflection() {
    if (!_pReflection)
        _pReflection = XBSurface::CreateTarget(CRC("mrinc"), 256, 256, D3DFMT_LIN_A8R8G8B8, 256, 256);
    return _pReflection;
}

void XBVideo::Flush() {}

void XBVideo::SetDirtyTransforms() {
    _Dirty |= 3;  // inlined
}

bool XBVideo::IsDebuggingShadows() {
    return g_DebugShadows != 0;  // inlined
}

void XBVideo::DebugRender(ZeroCamera *) {}

void XBVideo::SetFlagsXB(uint32_t set, uint32_t mask) {
    _XBFlags = (_XBFlags & ~mask) | set;  // inlined
}

uint32_t XBVideo::CheckFlagsXB(uint32_t flags) {
    return _XBFlags & flags;  // inlined
}

void XBVideo::ClearFlagsXB(uint32_t flags) {
    _XBFlags &= ~flags;  // inlined
}

uint32_t XBVideo::GetTextureMemUsed() {
    return XBSurface::GetMemoryUsed();  // inlined
}

uint32_t XBVideo::GetVertexMemUsed() {
    return XBGpuBuffer::GetMemoryUsed(false);  // inlined
}

uint32_t XBVideo::GetIndexMemUsed() {
    return XBGpuBuffer::GetMemoryUsed(true);  // inlined
}

ZeroSurface *XBVideo::GetRenderTarget() {
    return _pRenderTarget;  // inlined
}

ZeroSurface *XBVideo::GetFrontbuffer() {
    return _pFrontbuffer;  // inlined
}

ZeroSurface *XBVideo::GetBackbuffer() const {
    return _pBackbuffer;
}

ZeroSurface *XBVideo::GetTempbuffer() const {
    return _pBlurTexture;
}

ZeroSurface *XBVideo::GetTempbuffer2() const {
    return _pTempBuffer;
}

ZeroTexGroup *XBVideo::GetTexGroup(TVideoTexGroup group) {
    return _pTexGroups[group];  // inlined
}

ZeroSurface *XBVideo::GetDepthBuffer() {
    return _pDepthbuffer;  // inlined
}

XBSurface *XBVideo::GetMinnaertMap() {
    return _pMinnaert;  // inlined
}

ZeroSurface *XBVideo::GetBlurTexture() {
    return _pBlurTexture;  // inlined
}

bool XBVideo::IsFixedPipeline() {
    return _IsFixedPipeline;  // inlined
}

void XBVideo::OverrideShader(XBShader *pShader) {
    KnownMark::Forget();
    _pShaderOverride = pShader;  // inlined
    _OverrideShader = 0xffffffff;
}

void XBVideo::ClearShaderOverride() {
    KnownMark::Forget();
    _OverrideShader = 0;  // inlined
}

const ZeroColorValue &XBVideo::GetCurrPaint() {
    return _CurrPaint;  // inlined
}

ZeroVideoDesc::ZeroVideoDesc(HWND__ *hWnd) : _hWnd(hWnd) {}  // inlined

}  // namespace fswth
