#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class ZeroViewport {
public:
    ZeroRect pane;
    float width2;
    float height2;
    float origx;
    float origy;
    float fov;
    float homScalex;
    float homScaley;
    float homScalez0;
    float homScalez1;
    float nearPlane;
    float farPlane;
    float zoomFactor;
};

class CFogOfWar : public CEffect {
public:
    virtual ~CFogOfWar();
    static CFogOfWar &Get();
    virtual bool Update(float t) override;
    virtual void Render(ZeroCamera *lpCamera) override;
    void enable(bool bEnable);
    void setCore(CCore *pCore);
    void renderLine(bool);
    ZeroSurface *getScratchColor();
    float getFOWScale();
    void resetInputIdle();
    bool scaleLight(const ZeroVector3 &PosIn, const ZeroColorValue &ColorIn, ZeroColorValue &ColorOut);
    void setOverride(unsigned int);
    void clearOverride(unsigned int);
    bool checkOverride(unsigned int);
    void setEffectColor(const ZeroColorValue &color);
    void setBlurAmount(unsigned int dwBlurAmount);
    void setAlphaTweak(float alpha);
    unsigned int getBlurAmount();
    ZeroColorValue *getEffectColor();
    float getAlphaTweak();
    bool initAll();
    void Cleanup();
    CFogOfWar(const CFogOfWar &) = default;
    CFogOfWar();
    bool updateVolumes();
    bool renderVolumes();
    void renderOverlay();
    void blur(uint32_t dwNumPasses);
    void updateDescriptors();
    bool initShaders();
    bool initSurfaces();
    bool initDescriptors();
    bool initMaterials();
    void buildPlayerView();
    void buildPlayerBounds();
    bool canRun();
    unsigned int calcBlurAmount(float cer);
    CFogOfWar &operator=(const CFogOfWar &) = default;

    bool _bEnable;
    bool _bOkToRun;
    bool _bRenderLine;
    float _fInputIdle;
    unsigned int _dwMode;
    float _scale;
    ZeroRenderDescriptor *_lpFinalDesc;
    ZeroRenderDescriptor *_lpOverlayColorDesc;
    ZeroRenderDescriptor *_lpBlurDesc;
    ZeroRenderDescriptor *_lpVolumeDesc;
    ZeroRenderDescriptor *_lpBoundDesc;
    ZeroMaterial *_lpOverlayColorMtl;
    ZeroMaterial *_lpVolumeMtl;
    ZeroCamera *_lpCamera;
    ZeroSurface *_lpScratchColor;
    ZeroSurface *_lpRTColor;
    ZeroSurface *_lpRTDepth;
    XBShader *_lpOverlayShader;
    XBShader *_lpEnemyShader;
    XBShader *_lpFinalShader;
    XBShader *_lpBlurShader;
    ZeroStateGroup *_lpVolumeBFStates;
    ZeroStateGroup *_lpVolumeFFStates;
    ZeroStateGroup *_lpColorStates;
    ZeroStateGroup *_lpFinalStates;
    ZeroStateGroup *_lpBlurStates;
    ZeroStateGroup *_lpEnemyBoundBFStates;
    ZeroStateGroup *_lpEnemyBoundFFStates;
    ZeroTexGroup *_lpColorTex;
    ZeroTexGroup *_lpFinalTex;
    ZeroTexGroup *_lpBlurTex;
    ZeroViewport _oldViewport;
    ZeroViewport _newViewport;
    ZeroColorValue _onFogColor;
    ZeroColorValue _currFogColor;
    ZeroColorValue _offFogColor;
    float _tick;
    XBRenderCookie *_lpOverlayCooky;
    ZeroVector3 _playerViewVerts[1];
    unsigned short _playerViewIndices[1];
    ZeroVector3 _playerBoundsVerts[1];
    unsigned short _playerBoundsIndices[1];
    uint32_t _dwPlayerViewNumVerts;
    uint32_t _dwPlayerViewNumIndices;
    uint32_t _dwPlayerBoundsNumVerts;
    uint32_t _dwPlayerBoundsNumIndices;
    CCore *_pCurrCore;
    float _muzzleFadeStartThresh;
    float _muzzleFadeEndThresh;
    ZeroColorValue _effectColor;
    unsigned int _dwBlurAmount;
    unsigned int _dwOverrides;
};

extern ZeroRenderState g_lpFOWRSEnemyBoundsBF[4];
extern ZeroRenderState g_lpFOWRSEnemyBoundsFF[4];
extern ZeroRenderState g_lpFOWRSOverlayColorPass[5];
extern ZeroRenderState g_lpFOWRSOverlayFillPass[5];
extern ZeroRenderState g_lpFOWRSOverlayBlurPass[9];
extern ZeroRenderState g_lpFOWRSOverlayFinalPass[13];
extern ZeroTextureStage g_lpFOWTSBlur[5];

}  // namespace fswth
