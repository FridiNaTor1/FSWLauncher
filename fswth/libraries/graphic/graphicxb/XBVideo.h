#pragma once
#include <atomic>
#include <cfloat>

#include "fswth/fwd.h"
#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCache.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

enum TVideoTexGroup : int {
    XBVIDEO_TEX_BACKBUFFER, XBVIDEO_TEX_BLURTEX, XBVIDEO_TEX_LOGO, XBVIDEO_TEX_NORMALIZER, XBVIDEO_TEX_COUNT,
};

struct ZeroVideoDesc {
    ZeroVideoDesc(HWND__ *);

    HWND__ *_hWnd;
};

// 256 steps for each colour
struct GammaRamp {
    unsigned char red[256];
    unsigned char green[256];
    unsigned char blue[256];
};

struct PixelProgram;

class XBVideo : public ZeroVideo {
    friend class XBFlatDraws;
    friend class XBKnownDraws;

public:
    XBVideo();
    virtual bool Create(const ZeroVideoDesc &Desc, bool bClear, bool bImmediate);
    static XBVideo *GetVideo();
    // The one of the second thread that draws (XBTwoLists): it takes over all that the game's one has, but for the items, the groups
    // of lights and the constants, and makes no pictures of its own
    static XBVideo *MakeSecond();
    XBDrawState::Targets GetTargets() const;
    virtual void CreateDefaultSurface(CRC) override;
    virtual ZeroCamera *CreateCamera(float nearPlane, float farPlane, float fov, float zoom) override;
    virtual ZeroRenderCookie *CreateCookie() override;
    virtual ZeroSurface *UseSurface(CRC) override;
    virtual ZeroSurface *UseSurface(CRC, const ZeroTextureDesc &) override;
    virtual ZeroSurface *MakeSurface(CRC, int, int, const ZeroTextureDesc &) override;
    virtual ZeroMaterial *CreateMaterial(const ZeroMaterialDesc &Desc) override;
    // A material of a pak; pScroll: the three words a SCROLLING_MATERIAL has besides
    ZeroMaterial *ConstructMaterial(const ZeroMaterialDesc &Desc, const ZeroColor &Diffuse, const uint32_t *pScroll);
    virtual ZeroMaterial *CreateCustomMaterial(ZeroRenderState *pStates, ZeroTextureStage *pTex0,
            ZeroTextureStage *pTex1, ZeroTextureStage *pTex2, ZeroTextureStage *pTex3) override;
    virtual void AddSurface(CRC, ZeroSurface *) override;
    virtual ZeroSurface *GetSurface(CRC) override;
    virtual void SetAmbient(const ZeroColorValue &Color) override;
    virtual void SetSun(const ZeroColorValue &Color, const ZeroVector3 &Dir) override;
    virtual void SetSun2(const ZeroColorValue &Color, const ZeroVector3 &Dir) override;
    virtual void VerifyMesh(ZeroObject &Obj) override;
    virtual void Flush() override;
    static unsigned int GetVertexSize(unsigned int ZeroFmt);
    virtual void Blit() override;
    virtual void BlitFill(ZeroColor) override;
    // The first and the last so many lines of the picture that is drawn will lie under something: nothing is drawn there, until
    // it is 0 again
    void CoverLines(int nLines);
    int CountCovered() const { return _State.CountCovered(); }
    int GetPictureWidth() const;
    int GetPictureHeight() const;
    // The first and the last so many lines are black now: the display's curve leaves them out, unless something else is drawn after this
    void LeaveBlack(int nLines);
    virtual void ClearZBuffer() override;
    void ClearStencilBuffer(uint32_t dwValue);
    // CSceneManager::RenderWhole: from here on the volumes count. Where one lies edge on, only one of its sides may meet a
    // pixel: that takes one away, and is no shadow
    static constexpr int NO_SHADOW = 16;
    void ClearAll(ZeroColor, uint32_t);
    virtual void CopyTexture(ZeroSurface *pSource, ZeroSurface *pTarget, float Alpha, bool AlphaKill) override;
    virtual void CopyTexturePosRect(ZeroSurface *pSource, ZeroSurface *pTarget, float xl, float yt, float rw,
            float rh, float Alpha, bool AlphaKill) override;
    virtual void CopyTextureUVPosRect(ZeroSurface *pSource, ZeroSurface *pTarget, float u1, float v1, float u2,
            float v2, float xl, float yt, float rw, float rh, float Alpha, bool AlphaKill) override;
    virtual void ClearPosRect(ZeroSurface *pTarget, const ZeroColor &color, float xl, float yt, float rw, float rh,
            float Alpha, bool AlphaKill) override;
    virtual ZeroVector4 CalcWorldToScreen(const ZeroVector3 &WorldPos) override;
    virtual ZeroVector3 CalcViewToScreen(const ZeroVector3 &ViewPos) override;
    virtual ZeroVector3 CalcWorldToProj(const ZeroVector3 &WorldPos) override;
    virtual ZeroVector3 CalcViewToProj(const ZeroVector3 &ViewPos) override;
    virtual uint32_t CalcDepthPrio(const ZeroVector3 &WorldPos) override;
    void CommitLights();
    // An item that was known would have left these for the draws after it: the lights of its group, and its colour
    void LeaveLights();
    void LeavePaint();
    // Of the speed of coordinates that move
    float GetScrollScale(float fOverride) const { return fOverride != FLT_MAX && !_bIgnoreScrollingOverride ? fOverride : 1.0f; }
    // By which they move, and from where the picture is seen: the game's clock and its camera. With KeepMoment: as they were then. The
    // camera is that of the next step's scripts as soon as the interface is drawn (CSceneManager::SetPrevCamera)
    float GetPictureTime() const;
    const ZeroMatrix &GetEye() const;
    void KeepMoment();
    void SetPaint(const ZeroColor &Material, const ZeroColor &Color);
    virtual void SetProjMatrix(const ZeroMatrix &projMatrix) override;
    virtual void SetViewMatrix(const ZeroMatrix &viewMatrix) override;
    void SetDirtyTransforms();
    bool IsDebuggingShadows();
    void DebugRender(ZeroCamera *);
    void SetFlagsXB(uint32_t, uint32_t);
    uint32_t CheckFlagsXB(uint32_t);
    void ClearFlagsXB(uint32_t);
    virtual void ClearSurfaces() override;
    virtual void FlushDynamicBuffers() override;
    uint32_t GetTextureMemUsed();
    uint32_t GetVertexMemUsed();
    uint32_t GetIndexMemUsed();
    virtual void SetGfxMode(TGfxMode Mode) override;
    ZeroSurface *GetRenderTarget();
    ZeroSurface *GetFrontbuffer();
    virtual ZeroSurface *GetBackbuffer() const override;
    ZeroTexGroup *GetTexGroup(TVideoTexGroup);
    virtual void SaveRenderTarget() override;
    virtual void RestoreRenderTarget() override;
    virtual void SetRenderTarget(ZeroSurface *pColor, ZeroSurface *pDepth) override;
    ZeroSurface *GetDepthBuffer();
    XBSurface *GetReflectionBuffer();
    XBSurface *GetReflectionDepthBuffer();
    XBSurface *GetMinnaertMap();
    XBSurface *GetVoxelBuffer();
    XBSurface *GetVoxelDepthBuffer();
    void RecalcMinnaertMap(float exp);
    ZeroSurface *GetBlurTexture();
    virtual ZeroSurface *GetTempbuffer() const override;
    virtual ZeroSurface *GetTempbuffer2() const override;
    void SetFixedPipeline(bool IsFixedPipeline);
    bool IsFixedPipeline();
    void GetGammaRamp(GammaRamp *pRamp);
    void SetGammaRamp(const GammaRamp *pRamp);
    virtual void SetLightMask(uint32_t Mask) override;
    void DebugShadows(uint32_t DebugFlags);
    virtual void Render(ZeroRenderDescriptor &Desc, ZeroMaterial *pMtl) override;
    virtual ZeroRenderItem &SubmitCallback(ZeroObject &Obj, uint32_t Flags) override;
    using ZeroVideo::SubmitCallback;
    void Update(XBMaterial *pMtl, uint32_t Codec);
    void Update(const ZeroRenderDescriptor &Desc, XBMaterial *pMtl, uint32_t nLights);
    void Update(ZeroRenderItem &Item, uint32_t nLights);
    virtual void BeginScene() override;
    virtual void EndScene() override;
    void RenderBucket(int nBucket, uint32_t Flags);
    // The lights that each pass has (SetGfxMode, SetLightMask)
    static constexpr uint32_t LIGHTS[] = {10, 0x18, 6, 0, 10, 0, 8, 10, 10, 10};
    void LeaveMirror();
    // What stands (StandingScene) belongs to the video that has what is known: while two threads draw, to the second one's
    bool HasStanding() const;
    float GetShadowEnd(const ZeroObject &Object, const ZeroVector3 &sun) const;
    static bool Blends(const ZeroRenderItem &Item);
    static bool Glows(const ZeroRenderItem &Item);
    // A decal in one pass that hides all it lies on: nothing about it is clear (picture::Options::solidDecals)
    static bool IsSolidDecal(const ZeroRenderItem &Item);
    void PrepareItems();
    void RenderItem(ZeroRenderItem &Item, int nLights);
    void DrawItem(ZeroRenderItem &Item, int nLights);
    void RenderLitItem(ZeroRenderItem &Item);
    void RenderReflectItem(ZeroRenderItem &Item);
    // Whether the water mirrors it (its object says so, or it is a figure). What draws itself never is: the original reads in
    // front of its materials for that
    static bool IsMirrored(const ZeroRenderItem &Item);
    void RenderVoxelItem(ZeroRenderItem &Item);
    void RenderVoxelShadowItem(ZeroRenderItem &Item);
    void RenderShadowItem(ZeroRenderItem &Item);
    void SetShader(XBShader *pShader);
    void OverridePaint(uint32_t r, uint32_t g, uint32_t b, uint32_t a);
    void OverrideTexGroup(ZeroTexGroup *pTex);
    void OverrideShader(XBShader *);
    void ClearShaderOverride();
    void CommitCodec(uint32_t DirtyCodec, uint32_t Codec);
    void CommitRegisters();
    const ZeroColorValue &GetCurrPaint();
    static void ClearStatistics();
    virtual void Cleanup() override;
    virtual ~XBVideo();
    void UpdateScreenSpace();
    XBSurface *CreateReflectionBuffer(uint32_t nSize);
    XBSurface *CreateReflectionDepthBuffer(uint32_t nSize);
    XBSurface *CreateMinnaertMap(uint32_t nSize);
    XBSurface *CreateVoxelBuffer(uint32_t nSize);
    XBSurface *CreateVoxelDepthBuffer(uint32_t nSize);
    XBSurface *CreateTempBuffer(uint32_t nSize);
    virtual void SetupDefaultStates() override;
    virtual void RefreshCurrStates() override;
    void InternalUpdate(XBMaterial *pMtl, uint32_t Codec, uint32_t nLights, const ZeroColor &Paint);
    virtual void Commit(int nStage, ZeroSurface *pTexture) override;
    virtual void Commit(int nStage, ZeroTextureStageType State) override;
    virtual void Commit(ZeroRenderStateType State, int Value) override;
    // Draws what a descriptor holds with the current shader, states and constants
    void Draw(const ZeroRenderDescriptor &Desc);
    XBDrawState &GetDrawState() { return _State; }
    float GetAspectRatio() const { return _AspectRatio; }
    // How much wider than 4:3 the target is
    float GetWide() const { return _State.GetWide(); }
    float GetTall() const { return _State.GetTall(); }
    // Without a new frame: the loading picture
    void ShowFrontbuffer();
    // What is drawn so far, for the materials that read it: the original samples the target while it draws into it
    // With `bSamples` anti-aliasing keeps each sample for them
    void CopyScreen(bool bSamples = true);
    ZeroSurface *GetScreenCopy() const { return _pScreenCopy; }
    // picture.h, `shortEnd`: a picture of the world begins that fills the screen, nothing of the last one stays
    void BeginAnew();
    // Its scene is finished. It is the screen's copy from now on, without having been copied, and what follows is drawn into
    // the other picture, up to the end of the frame. False: not in this case, nothing has changed
    bool TurnPicture();
    // Split screen (runtime/split_screen.h): a player's own back buffer, depth and copy take the place of the screen's
    void UseWindow(int nPlayer, int nWidth, int nHeight);
    void UseWholeScreen();
    void CutWindow(int nPlayer) { _Windows[nPlayer].nCuts++; }
    void FreeWindows();
    // The player's picture onto the screen
    void ShowWindow(int nPlayer, int x, int y, int nWidth, int nHeight);
    // The world in a share of the screen's (or the window's) resolution, then made as large as that again
    void UseScene();
    void ShowScene();
    void SetPixelConstant(int nRegister, const void *pData, uint32_t nCount);
    // The ways of the texture coordinates: two for the constants 0xb3 (nPair 0) or 0xb8 (nPair 2)
    void SetScroll(int nPair, const ZeroVector4 &way);
    void SetCustom(int n, const ZeroVector4 &value);
    // The target of the water's mirror, made with the first level that has one
    XBSurface *UseReflection();
    static XBShader *GetFixedShader(bool bScreen, bool bTextured, bool bFog);

private:
    // Two threads may do so (XBTwoLists)
    static void Count(std::atomic<int> &n) { n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed); }
    struct Screen {
        XBSurface *pBackbuffer = nullptr, *pDepthbuffer = nullptr, *pCopy = nullptr;
        float fAspectRatio = 4.0f / 3.0f;
        uint64_t nCuts = 0;
    };
    static void SizeScreen(Screen &screen, int nWidth, int nHeight);
    static void FreeScreen(Screen &screen);
    void SwapScreen(Screen &screen);
    void BeginScreen();
    // The materials hold the screen's surfaces: those stay, and their pictures change places with the window's
    Screen _Windows[4];
    int _nWindow = -1;  // whose has the screen's place
    float _fPictureTime = FLT_MAX;
    ZeroMatrix _Eye;  // with _fPictureTime
    Screen _Scenes[5];  // of the screen, then of the windows
    bool _bScene = false;  // the scene has the place
    bool _bAnew = false, _bTurned = false;  // BeginAnew, TurnPicture
    int _nBlackLines = 0;                   // LeaveBlack, and how many draws there were by then
    size_t _nBlackSince = 0;
    void TurnBack();

    void CreateTargets();
    void CommitMatrices();
    void SetupItem(ZeroRenderItem &Item);
    XBShader *GetFixedShader(uint32_t ZeroFmt);
    // A picture (or none: a colour) into a part of a target, all in parts of its size
    void DrawRect(XBCustomMaterial *pMtl, ZeroSurface *pSource, ZeroSurface *pTarget, const float (&Uv)[4],
            const float (&Rect)[4], const ZeroColor &color, float Alpha, bool AlphaKill);

public:
    XBDrawState _State;
    float _AspectRatio;
    float _ScreenScaleX;
    float _ScreenScaleY;
    uint32_t _XBFlags;
    bool _IsFixedPipeline;
    uint32_t _Dirty;
    uint32_t _MaskLights;
    uint32_t _MaskLightsVSH;
    uint32_t _MaskLightsPSH;
    uint32_t _MaskLightsSun;
    uint32_t _MaskLightsSun2;
    XBSurface *_pFrontbuffer;
    XBSurface *_pBackbuffer;
    XBSurface *_pPrimaryDepthbuffer;
    XBSurface *_pScreenCopy;
    XBSurface *ShowThroughRamp(XBSurface *pPicture);
    XBSurface *_pRenderTarget;
    XBSurface *_pDepthbuffer;
    XBSurface *_pOldRenderTarget;
    XBSurface *_pOldDepthbuffer;
    XBSurface *_pReflection;
    XBSurface *_pReflectionDepth;
    XBSurface *_pMinnaert;
    XBSurface *_pVoxelBuffer;
    XBSurface *_pVoxelDepth;
    XBShader *_pSkinShadow;
    XBShader *_pRigidShadow;
    XBShader *_pSkinShadowDebug;
    XBShader *_pRigidShadowDebug;
    XBShader *_pSkinShadowRetail;
    XBShader *_pRigidShadowRetail;
    Staying<ZeroCache<XBSurface, const ZeroTextureDesc>> surfaceCache;
    CRC defaultSurfaceCRC;
    const PixelProgram *_pCurrPixelShader;
    ZeroColorValue _PaintMask;
    ZeroColorValue _PaintOverride;
    uint32_t _PaintSettings[4];  // as OverridePaint was given them
    ZeroColorValue _CurrPaint;
    XBSurface *_pBlurTexture;
    XBSurface *_pTempBuffer;
    XBCustomMaterial *_pCopyMtl;
    XBCustomMaterial *_pCopyMtlT0;
    XBCustomMaterial *_pRampMtl;
    XBSurface *_pRamp;  // the gamma ramp, none before it is set
    ZeroStateGroup *_pCopyStates;
    ZeroStateGroup *_pCopyStatesAlphaKill;
    ZeroTexGroup *_pTexGroups[4];
    ZeroObject *_pCurrObj;
    XBShader *_pCurrShader;
    XBShader *_pShaderOverride;
    uint32_t _OverrideShader;
    uint32_t _CurrCodec;
    ZeroColor _CurrTweakColor;
    ZeroColor _CurrMtlColor;
    // Of the last known item (XBKnownDraws), while it didn't go into the state: its group of lights, and the material's
    // colour with its own one
    int _nLightsLeft = -1;
    bool _bPaintLeft = false;
    ZeroColor _PaintLeft[2];
    bool _bMirror = false;  // a bucket is drawn as the water mirrors it (RenderBucket)
    uint32_t _OverrideTex;
    XBShader *_pReflectShader;
    XBShader *_pSkinReflectShader;
    XBShader *_pVoxelSkinShadow;
    GammaRamp _Gamma;
    static std::atomic<int> s_nPixelShaderChanges;
    static std::atomic<int> s_nPrimitiveRenders;
    static int s_nPolyCount;
    static std::atomic<int> s_nRenderItems;
    static float s_InvNumLights[16];
};

extern float g_PosCodecLookup[16];
extern ZeroRenderState g_UndoShadowStates[4];
extern ZeroRenderState g_ShadowStatesRetailStates[15];
extern ZeroRenderState g_ShadowStatesDebugStates[9];
extern uint32_t g_DebugShadows;
extern HWND__ *g_hWnd;
extern ZeroStateGroup *g_ShadowStates;
extern bool g_RenderBuffer;
extern bool g_RenderFrustum;

}  // namespace fswth
