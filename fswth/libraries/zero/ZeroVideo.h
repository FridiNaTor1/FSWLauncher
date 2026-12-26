#pragma once
#include <array>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroBucket.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

// The camera of the picture; with split screen the current player's (the others' are copies of the first one)
class PlayerCamera {
public:
    PlayerCamera &operator=(ZeroCamera *pCamera) {
        _pCameras[local_players::Current()] = pCamera;
        return *this;
    }
    operator ZeroCamera *() const { return Get(); }
    ZeroCamera *operator->() const { return Get(); }

private:
    ZeroCamera *Get() const {
        const int player = local_players::Current();
        return _pCameras[player] || !_pCameras[0] ? _pCameras[player] : Copy(player);
    }
    ZeroCamera *Copy(int player) const;

    mutable ZeroCamera *_pCameras[local_players::kMax] = {};
};

enum ZeroRenderStateType : int {
    ZERO_RENDERSTATE_END, ZERO_RENDERSTATE_FILLMODE, ZERO_RENDERSTATE_CULLMODE, ZERO_RENDERSTATE_SHADEMODE,
    ZERO_RENDERSTATE_ANTIALIAS, ZERO_RENDERSTATE_EDGEANTIALIAS, ZERO_RENDERSTATE_ZENABLE,
    ZERO_RENDERSTATE_ZWRITEENABLE, ZERO_RENDERSTATE_ZFUNC, ZERO_RENDERSTATE_ZBIAS, ZERO_RENDERSTATE_LINEWIDTH,
    ZERO_RENDERSTATE_DITHERENABLE, ZERO_RENDERSTATE_ALPHATESTENABLE, ZERO_RENDERSTATE_ALPHABLENDENABLE,
    ZERO_RENDERSTATE_SRCBLEND, ZERO_RENDERSTATE_DESTBLEND, ZERO_RENDERSTATE_BLENDOP, ZERO_RENDERSTATE_BLENDCOLOR,
    ZERO_RENDERSTATE_ALPHAFUNC, ZERO_RENDERSTATE_ALPHAREF, ZERO_RENDERSTATE_FOGENABLE, ZERO_RENDERSTATE_FOGCOLOR,
    ZERO_RENDERSTATE_FOGTABLEMODE, ZERO_RENDERSTATE_FOGSTART, ZERO_RENDERSTATE_FOGEND, ZERO_RENDERSTATE_FOGDENSITY,
    ZERO_RENDERSTATE_RANGEFOGENABLE, ZERO_RENDERSTATE_STENCILENABLE, ZERO_RENDERSTATE_STENCILFAIL,
    ZERO_RENDERSTATE_STENCILZFAIL, ZERO_RENDERSTATE_STENCILPASS, ZERO_RENDERSTATE_STENCILFUNC,
    ZERO_RENDERSTATE_STENCILREF, ZERO_RENDERSTATE_STENCILMASK, ZERO_RENDERSTATE_STENCILWRITEMASK,
    ZERO_RENDERSTATE_TEXTUREFACTOR, ZERO_RENDERSTATE_LIGHTING, ZERO_RENDERSTATE_AMBIENT, ZERO_RENDERSTATE_COLORVERTEX,
    ZERO_RENDERSTATE_SPECULARENABLE, ZERO_RENDERSTATE_LOCALVIEWER, ZERO_RENDERSTATE_NORMALIZENORMALS,
    ZERO_RENDERSTATE_DIFFUSEMATERIALSOURCE, ZERO_RENDERSTATE_SPECULARMATERIALSOURCE,
    ZERO_RENDERSTATE_AMBIENTMATERIALSOURCE, ZERO_RENDERSTATE_EMISSIVEMATERIALSOURCE, ZERO_RENDERSTATE_VERTEXBLEND,
    ZERO_RENDERSTATE_POINTSPRITEENABLE, ZERO_RENDERSTATE_POINTSCALEENABLE, ZERO_RENDERSTATE_POINTSIZE,
    ZERO_RENDERSTATE_POINTSIZE_MIN, ZERO_RENDERSTATE_POINTSCALE_A, ZERO_RENDERSTATE_POINTSCALE_B,
    ZERO_RENDERSTATE_POINTSCALE_C, ZERO_RENDERSTATE_COLORWRITEENABLE, ZERO_RENDERSTATE_SHADOWFUNC,
    ZERO_RENDERSTATE_SOLIDOFFSETENABLE, ZERO_RENDERSTATE_POLYGONOFFSETZOFFSET,
    ZERO_RENDERSTATE_POLYGONOFFSETZSLOPESCALE, ZERO_RENDERSTATE_TWOSIDEDLIGHTING, ZERO_RENDERSTATE_FRONTFACE,
    ZERO_RENDERSTATE_DEPTHCLIPCONTROL, ZERO_RENDERSTATE_YUVENABLE, ZERO_RENDERSTATE_MULTISAMPLEMODE,
    ZERO_RENDERSTATE_MULTISAMPLERENDERTARGETMODE, ZERO_RENDERSTATE_COUNT,
};
enum ZeroTextureStageType : int {
    ZERO_TEXTURESTAGE_END, ZERO_TEXTURESTAGE_COLOROP, ZERO_TEXTURESTAGE_COLORARG1, ZERO_TEXTURESTAGE_COLORARG2,
    ZERO_TEXTURESTAGE_ALPHAOP, ZERO_TEXTURESTAGE_ALPHAARG1, ZERO_TEXTURESTAGE_ALPHAARG2, ZERO_TEXTURESTAGE_RESULTARG,
    ZERO_TEXTURESTAGE_BUMPENVMAT00, ZERO_TEXTURESTAGE_BUMPENVMAT01, ZERO_TEXTURESTAGE_BUMPENVMAT10,
    ZERO_TEXTURESTAGE_BUMPENVMAT11, ZERO_TEXTURESTAGE_TEXCOORDINDEX, ZERO_TEXTURESTAGE_ADDRESSU,
    ZERO_TEXTURESTAGE_ADDRESSV, ZERO_TEXTURESTAGE_ADDRESSW, ZERO_TEXTURESTAGE_BORDERCOLOR,
    ZERO_TEXTURESTAGE_MAGFILTER, ZERO_TEXTURESTAGE_MINFILTER, ZERO_TEXTURESTAGE_MIPFILTER,
    ZERO_TEXTURESTAGE_MIPMAPLODBIAS, ZERO_TEXTURESTAGE_MAXMIPLEVEL, ZERO_TEXTURESTAGE_MAXANISOTROPY,
    ZERO_TEXTURESTAGE_BUMPENVLSCALE, ZERO_TEXTURESTAGE_BUMPENVLOFFSET, ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS,
    ZERO_TEXTURESTAGE_ALPHAKILL, ZERO_TEXTURESTAGE_COUNT,
};
enum TGfxEnable : int {
    GFX_ENABLE_BLUR, GFX_ENABLE_SHADOWS, GFX_ENABLE_DYNLIGHTS, GFX_ENABLE_CPUSKINNING, GFX_ENABLE_CPUMESHPALETTE,
    GFX_ENABLE_SUN2, GFX_ENABLE_COUNT,
};
enum TScreenEffect : int {
    GFX_SCREEN_NONE, GFX_SCREEN_DEPTHBLUR, GFX_SCREEN_FOCUSBLUR,
};

struct ZeroRenderState {
    ZeroRenderState(ZeroRenderStateType, int);
    ZeroRenderState();
    void Set(ZeroRenderStateType, int);

    ZeroRenderStateType state;
    int value;
};

struct ZeroLighting {
    ZeroLighting(const ZeroLighting &) = default;
    ZeroLighting();
    ZeroLighting &operator=(const ZeroLighting &) = default;

    int _nLights;
    ZeroPointLight *_pLights[4];
    ZeroColorValue _SunColor;
    uint32_t _nScene = 0, _nPlace = 0;  // where it is among the constants of the scene that is drawn (XBKnownDraws)
};

struct ZeroTextureStage {
    ZeroTextureStage(ZeroTextureStageType, int);
    ZeroTextureStage();

    ZeroTextureStageType op;
    int value;
};

struct TakenParts;
class XBKnownDraws;

// A member that stays as it is when the whole is taken over from another one: the second video (XBTwoLists) has items, groups of
// lights and constants of its own
template <typename T> struct Staying : T {
    using T::T;
    Staying() = default;
    Staying(const Staying &) = default;
    Staying &operator=(const Staying &) { return *this; }
};

class ZeroVideo : public ZeroUnknown {
public:
    struct CState {
        unsigned char _Dirty;
        unsigned char _Flags;
        int _Default;
        int _Curr;
        int _Pending;
        int _Platform;
    };
    typedef uint32_t TDirtyFlags;
    typedef ZeroList<ZeroObject> ZeroTempObjectList;

    static ZeroVideo *GetVideo();
    static void ClearStatistics();
    void EasyScreenPoly(ZeroCamera *pCamera, float x, float y, float w, float h, const ZeroColor &color);
    virtual void ClearSurfaces();
    virtual void BeginScene();
    virtual void EndScene();
    virtual void Render(ZeroRenderDescriptor &, ZeroMaterial *) = 0;
    virtual void Submit(ZeroObject &Obj, short nPrim);
    // The group of the lamps on a part in its order among those with the same key: 0 without any
    static constexpr int ORDER_LAMP_SHIFT = 54;
    static constexpr uint64_t ORDER_LAMP = uint64_t{0x1ff} << ORDER_LAMP_SHIFT;
    // And what is lit at its corners: the program changes once then, and not from one piece of a wall to the next
    static constexpr uint64_t ORDER_EVEN = uint64_t{1} << (ORDER_LAMP_SHIFT - 1);
    virtual ZeroRenderItem &SubmitCallback(ZeroObject &Obj, uint32_t Flags) = 0;
    ZeroRenderItem &SubmitCallback(ZeroObject &Obj, uint32_t Bucket, uint32_t Prio);
    virtual ZeroCamera *CreateCamera(float, float, float, float) = 0;
    virtual ZeroSurface *UseSurface(CRC) = 0;
    virtual ZeroSurface *UseSurface(CRC, const ZeroTextureDesc &) = 0;
    virtual ZeroSurface *MakeSurface(CRC, int, int, const ZeroTextureDesc &) = 0;
    virtual ZeroRenderCookie *CreateCookie() = 0;
    virtual ZeroMaterial *CreateMaterial(const ZeroMaterialDesc &) = 0;
    virtual ZeroMaterial *CreateCustomMaterial(ZeroRenderState *, ZeroTextureStage *, ZeroTextureStage *,
            ZeroTextureStage *, ZeroTextureStage *) = 0;
    virtual void CreateDefaultSurface(CRC) = 0;
    virtual ZeroVector4 CalcWorldToScreen(const ZeroVector3 &WorldPos);
    virtual ZeroVector3 CalcViewToScreen(const ZeroVector3 &ViewPos);
    virtual ZeroVector3 CalcWorldToProj(const ZeroVector3 &WorldPos);
    virtual ZeroVector3 CalcViewToProj(const ZeroVector3 &ViewPos);
    virtual void AddSurface(CRC, ZeroSurface *);
    virtual ZeroSurface *GetSurface(CRC);
    const ZeroMatrix &GetViewMatrix() const;
    const ZeroMatrix &GetProjMatrix() const;
    const ZeroMatrix &GetViewProjTranspose() const;
    virtual void SetProjMatrix(const ZeroMatrix &) = 0;
    virtual void SetViewMatrix(const ZeroMatrix &) = 0;
    virtual void CopyTexture(ZeroSurface *, ZeroSurface *, float, bool) = 0;
    virtual void CopyTexturePosRect(ZeroSurface *, ZeroSurface *, float, float, float, float, float, bool) = 0;
    virtual void CopyTextureUVPosRect(ZeroSurface *, ZeroSurface *, float, float, float, float, float, float, float,
            float, float, bool) = 0;
    virtual void ClearPosRect(ZeroSurface *, const ZeroColor &, float, float, float, float, float, bool) = 0;
    virtual ZeroSurface *GetBackbuffer() const = 0;
    virtual ZeroSurface *GetTempbuffer() const = 0;
    virtual ZeroSurface *GetTempbuffer2() const = 0;
    ZeroCamera *GetCamera() const;
    ZeroCamera *SetCamera(ZeroCamera *);
    virtual void SetLightMask(uint32_t Mask);
    unsigned short GetCurrLighting() const;
    unsigned short GetDarkSunLighting();
    unsigned short GetBrightSunLighting();
    void SetCurrLighting(unsigned short);
    ZeroLighting *GetCurrLightGroup();
    void FlushLighting();
    void SetDefaultLighting(ZeroPointLight **pLights);
    void SetSunLighting(ZeroPointLight **);
    void SubmitDefaultLighting();
    void SubmitLighting(ZeroPointLight **pLights);
    void SetLighting(unsigned short nLighting);
    ZeroLighting &GetLighting(unsigned short);
    virtual void SetAmbient(const ZeroColorValue &Color);
    const ZeroColorValue &GetAmbient();
    void SetInShadowScale(float);
    float GetInShadowScale();
    virtual void SetSun(const ZeroColorValue &Color, const ZeroVector3 &Dir);
    virtual void SetSun2(const ZeroColorValue &Color, const ZeroVector3 &Dir);
    virtual const ZeroVector3 &SetTweakSunDir();
    virtual void SetTweakSunDir(const ZeroVector3 &dir);
    const ZeroColorValue &GetSunColor();
    const ZeroVector3 &GetSunDir();
    const ZeroColorValue &GetSunColor2();
    const ZeroVector3 &GetSunDir2();
    void SetTweakColor_(ZeroColor);
    void SetTweakAlpha(float);
    void SetMtlPaintOverride(ZeroColor);
    const ZeroColor &GetTweakColor_();
    const ZeroColor &GetMtlPaintOverride();
    bool HaveTweakAlpha();
    uint32_t GetDirtyFlags();
    uint32_t IsDirty(uint32_t);
    void SetDirty(uint32_t);
    void ClearDirty(uint32_t);
    uint32_t GetWidth() const;
    uint32_t GetHeight() const;
    float GetMaxZ() const;
    virtual void VerifyMesh(ZeroObject &Obj);
    virtual void SetShellEnvironment();
    virtual void UploadAllTextures();
    virtual void ExitShellEnvironment();
    HWND__ *GetWindowHandle();
    TScreenEffect GetScreenEffect();
    void SetScreenEffect(TScreenEffect);
    void EnableGFX(TGfxEnable, bool);
    bool &GetGFXEnable(TGfxEnable);
    bool IsGFXEnabled(TGfxEnable);
    TGfxMode GetGfxMode();
    virtual void SetGfxMode(TGfxMode Mode);
    void EnableRendering(bool);
    bool IsRenderingEnabled();
    uint32_t GetFrameNumber() const;
    int GetOpaqueIndex();
    int GetTranslucentIndex();
    virtual void RefreshAllSurfaces();
    virtual void Flush();
    virtual void FlushDynamicBuffers();
    virtual void SetRenderTarget(ZeroSurface *, ZeroSurface *) = 0;
    virtual void SaveRenderTarget() = 0;
    virtual void RestoreRenderTarget() = 0;
    virtual void Blit() = 0;
    virtual void ClearZBuffer() = 0;
    virtual void BlitFill(ZeroColor) = 0;
    virtual void ClearStencilBuffer(unsigned int dwValue);
    virtual void ClearAll(ZeroColor, unsigned int);
    virtual void BeginFrame();
    virtual void EndFrame();
    virtual int GetPixelsFormats(ZeroPixelFormat *pixelsFormats, int maxCount);
    static ZeroObject *GetTempObject();
    static void PurgeTempObjects();
    static void ResetTempObjects();
    float CalcScreenDepth(const ZeroVector3 &);
    virtual uint32_t CalcDepthPrio(const ZeroVector3 &) = 0;
    int GetDefaultRenderState(ZeroRenderStateType);
    int GetDefaultTextureState(int, ZeroTextureStageType);
    void SetTexGroup(ZeroTexGroup *pTexGroup);
    void SetStateGroup(ZeroStateGroup *pStates);
    void SetMatrices(const ZeroMatrix *pMatrices, int nCount, const ZeroVector3 &Offset);
    void SetMatrices(const ZeroMatrix *pMatrices, int nCount);
    void SetMatrix(int n, const ZeroMatrix &Matrix, const ZeroVector3 &Offset);
    // The same of one matrix
    static void ToRows(const ZeroMatrix &Matrix, ZeroVector4 (&Rows)[3]) {
        for (int i = 0; i < 3; i++)
            Rows[i].Set(Matrix.front___[i], Matrix.up___[i], Matrix.right___[i], Matrix.posit___[i] + 0.0f);
    }
    // What is set around the draws as a number: the pass and the states laid over those of the materials. The same settings
    // have the same number (XBKnownDraws). By the state, then:
    enum TSetting : uint32_t { SETTING_MODE = ZERO_RENDERSTATE_COUNT, SETTING_PAINT, SETTING_SUN = SETTING_PAINT + 4,
        SETTING_PAINT_LEFT = SETTING_SUN + 3, SETTING_FADED = SETTING_PAINT_LEFT + 4, SETTING_ALPHA_ZERO, SETTING_HOLES_DONE,
        SETTING_NO_LIGHTS, SETTING_MIRROR };
    static constexpr uint64_t Setting(uint32_t nSetting, uint32_t nValue) {
        uint64_t h = (static_cast<uint64_t>(nSetting) << 32 | nValue) + 0x9e3779b97f4a7c15;
        h = (h ^ h >> 30) * 0xbf58476d1ce4e5b9;
        h = (h ^ h >> 27) * 0x94d049bb133111eb;
        return h ^ h >> 31;
    }
    void OverrideState(ZeroRenderStateType State, int Value);
    void ClearOverride(ZeroRenderStateType State);
    void SetTweakAlphaState_ZWrite(uint32_t);
    void SetTweakAlphaState_CullMode(uint32_t);
    void SetDmgBlend(float);
    float GetDmgBlend();
    float GetDmgThreshold();
    ZeroRenderItem &GetRenderItem(uint32_t, unsigned int);
    ZeroBucket *GetBuckets();
    void OverrideBucket(unsigned int);
    void ClearOverrideBucket();
    ZeroVector4 *GetMatrixRegs(int &);
    virtual bool RequestWindowedMode(bool bWindowed);
    virtual bool RequestResolutionChange(unsigned int width, unsigned int height);
    virtual void Cleanup();
    void OverrideScrolling(float speed);
    void ClearScrollingOverride();
    float GetScrollingOverride();
    bool HasScrollingOverride();
    bool IgnoreScrollingOverride();
    void IgnoreScrollingOverride(bool b);
    ZeroVideo(const ZeroVideo &) = default;
    ZeroVideo();
    virtual ~ZeroVideo();
    virtual bool Create(const ZeroVideoDesc &Desc);
    void InitStates();
    virtual void SetupDefaultStates() = 0;
    virtual void RefreshCurrStates() = 0;
    void SetRenderState(ZeroRenderStateType State, int Value);
    void SetTextureState(int, ZeroTextureStageType, int);
    void UpdateTweakAlpha(bool TweakAlpha);
    void CommitRStates();
    void CommitTStates(int nStage);
    virtual void Commit(int, ZeroSurface *) = 0;
    virtual void Commit(int, ZeroTextureStageType) = 0;
    virtual void Commit(ZeroRenderStateType, int) = 0;
    ZeroVideo &operator=(const ZeroVideo &) = default;

    ZeroMatrix _mProjMatrix;
    ZeroMatrix _mViewMatrix;
    ZeroMatrix _ViewProjMatrix;
    PlayerCamera _pCamera;
    uint32_t _nFrameNr;
    uint32_t _Width;
    uint32_t _Height;
    float _MaxZ;
    bool _bRenderingEnabled;
    HWND__ *win;
    int opaqueIndex;
    int translucentIndex;
    int showShadows;
    float _shadowScale;
    ZeroColorValue _AmbientColor;
    ZeroColorValue _SunColor;
    ZeroVector3 _SunDir;
    ZeroVector3 _TweakSunDir;
    ZeroColorValue _SunColor2;
    ZeroVector3 _SunDir2;
    ZeroVector3 _SunDir2_packed;
    ZeroColor _TweakColor;
    ZeroColor _MtlPaintOverride;
    float _scrollingOverride;
    bool _bIgnoreScrollingOverride;
    unsigned int _bucketOverride;
    bool _bOverrideBucket;
    ZeroColorValue _HWSunColor;
    uint32_t _DirtyFlags;
    TScreenEffect _ScreenGfx;
    bool _EnableGfx[6];
    ZeroPointLight _DefaultLights[4];
    ZeroPointLight *_pDefaultLights[4];
    Staying<std::array<ZeroLighting, 512>> _Lighting;
    unsigned short _nLighting;
    unsigned short _nMostLighting = 0;     // the highest one there ever was
    unsigned short _nPictureLighting = 0;  // and since BeginScene: those above it are of a picture before, their lights may be gone
    unsigned short _CurrLighting;
    TGfxMode _GfxMode;
    uint64_t _nSettings;
    uint32_t _DebugFlags;
    Staying<std::array<ZeroBucket, 16>> _Buckets;
    TakenParts *_pTaken = nullptr;  // who wants to know what is submitted (StandingScene)
    XBKnownDraws *_pKnown;  // what is known of earlier pictures; while two threads draw it is for one of them (XBTwoLists)
    ZeroVideo::CState _RStates[65];
    ZeroVideo::CState _TStates[4][27];
    int _nDirtyRStates;
    int _nDirtyTStates[4];
    ZeroRenderStateType _DirtyRStates[65];
    ZeroTextureStageType _DirtyTStates[4][27];
    int _MtlAlphaBlend;
    int _MtlZWriteEnable;
    int _MtlCullMode;
    uint32_t _CommitFlags;
    uint32_t _TweakAlpha_ZWrite;
    uint32_t _TweakAlpha_CullMode;
    ZeroVector4 _MatrixRegs[192];
    int _nUsedRegs;
    bool _CurrTweakAlpha;
    float _DmgBlend[4];
    float _DmgBlendHW;
    ZeroTexGroup *_pCurrTex;
    ZeroStateGroup *_pCurrStates;
    ZeroRenderState *_pCurrRStates;
    ZeroTextureStage *_pCurrTStates[4];
    ZeroMaterial *_pEasyPolyMaterial;
    static uint32_t s_nRenderedObjects;
    static uint32_t s_nRenderedGeometries;
    static uint32_t s_nBoundingTests;
    static uint32_t s_lRenderTime;
    static ZeroVideo *s_pVideo;
    static ZeroVideo *s_pSecond;  // the one of the second thread that draws
    static bool s_bMakesSecond;
    static int LastSlot;
    static ZeroList<ZeroObject> s_TempObjects;
    static ZeroList<ZeroObject>::Iterator s_CurrTempObject;
};

class ZeroStateGroup {
public:
    static ZeroStateGroup *Create(unsigned char Flags, ZeroStateGroup *pStates);
    static ZeroStateGroup *Create(unsigned char Flags, ZeroRenderState *pRStates, ZeroTextureStage *pTex0,
            ZeroTextureStage *pTex1, ZeroTextureStage *pTex2, ZeroTextureStage *pTex3);
    static ZeroStateGroup *Modify(ZeroStateGroup *pStates, ZeroRenderState *pAddRStates);
    static void UseGroup2();
    static void Cleanup();
    static ZeroRenderState *AddRStates(ZeroRenderState *pStates, unsigned char Flags, bool *pExisted);
    static ZeroRenderState *AddRStates(ZeroRenderState *pSortedStates, ZeroRenderState *rExtraRStates,
            bool *pExisted);
    static ZeroTextureStage *AddTStates(int nStage, ZeroTextureStage *pStates, bool *pExisted);
    static ZeroStateGroup *FindStates(ZeroRenderState *pRStates, ZeroTextureStage **pStages);
    static ZeroStateGroup *FindAddStates(ZeroRenderState *pRStates, ZeroTextureStage **pStages);
    static ZeroStateGroup *AddStates(ZeroRenderState *pRStates, ZeroTextureStage **pStages);

    uint32_t _Key;
    ZeroRenderState *_pRStates;
    ZeroTextureStage *_pTStates[4];
    static bool _bUseGroup2;
    static ZeroDynArray<ZeroStateGroup *,16> _StateGroups1;
    static ZeroDynArray<ZeroRenderState *,16> _RStates1;
    static ZeroDynArray<ZeroTextureStage *,16> _TStates1;
    static ZeroDynArray<ZeroStateGroup *,128> _StateGroups2;
    static ZeroDynArray<ZeroRenderState *,64> _RStates2;
    static ZeroDynArray<ZeroTextureStage *,64> _TStates2;
    static bool _bOwn;  // as ZeroTexGroup
    static ZeroDynArray<ZeroStateGroup *,128> _OwnGroups[2];
};

// As long as one of these lives, new groups of textures and states go into lists beside the original's. The place in its
// list is a group's number, and by some bits of that the things of a bucket are sorted, so also which of two layers at the
// same height lies on top: what the port adds must not count there.
struct OwnGroups {
    OwnGroups();
    ~OwnGroups();
    OwnGroups(const OwnGroups &) = delete;
};

extern ZeroTextureStage *g_DefaultTStates;
extern ZeroTextureStage g_TexStatesWrap[7];
extern ZeroTextureStage g_TexStatesMirror[7];
extern ZeroTextureStage g_TexStatesBorder[8];
extern ZeroTextureStage g_TexStatesBorderBlack[8];
extern ZeroTextureStage g_TexStatesPointClamp[7];
extern ZeroTextureStage g_TexStatesClamp[7];
extern ZeroTextureStage g_TexStatesClampAlphaKill[8];
extern ZeroTextureStage g_TexStatesDisable[3];
extern ZeroTextureStage g_TexStatesVColorTexture[7];
extern ZeroTextureStage g_TexStatesVColor[7];
extern ZeroStateGroup *g_pDefaultStates;
extern ZeroTexGroup *g_pDefaultTexGroup;
extern ZeroTextureStage g_TexStatesNop[1];
extern ZeroRenderState g_DefaultRStates[1];

}  // namespace fswth
