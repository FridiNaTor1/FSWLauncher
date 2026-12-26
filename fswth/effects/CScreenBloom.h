#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/effects/CFogOfWar.h"

#include <array>

namespace fswth {

class CScreenBloom : public CEffect {
public:
    virtual ~CScreenBloom();
    static CScreenBloom &Get();
    virtual bool Update(float t) override;
    void Render();
    void enable(bool bEnable);
    bool isEnabled();
    bool includeFlat();
    void includeFlat(bool);
    bool initAll();
    void Cleanup();
    CScreenBloom(const CScreenBloom &) = default;
    CScreenBloom();
    bool initSurfaces();
    bool initMaterials();
    bool initDescriptors();
    bool updateDescriptors();
    ZeroVector4 FindPlaces() const;
    bool initShaders();
    void blur(uint32_t dwNumPasses);
    void blurAxes();
    // The picture made small stands beside the big one for what shows it (heat). It is made of the scene and its shine, before these are
    // joined: the big one isn't interrupted for it. False: there is none of this picture, or something else has come into it since
    bool TakeSmall();
    static bool IsSmallWanted();
    // The first step reads four texels of the picture for each of its own, an eighth of them all. These are the lines and the columns
    // between them, as pieces of the screen: what is worked out for the bloom alone isn't worked out there
    ZeroRenderDescriptor &GetUnread();
    CScreenBloom &operator=(const CScreenBloom &) = default;

    bool _bEnable;
    bool _bIncludeFlat;
    ZeroRenderDescriptor *_lpDownSampleDesc;
    ZeroStateGroup *_lpDownSampleStates;
    ZeroTexGroup *_lpDownSampleTex;
    ZeroRenderDescriptor *_lpBlurDesc;
    ZeroStateGroup *_lpBlurStates;
    ZeroTexGroup *_lpBlurTex;
    ZeroRenderDescriptor *_lpFinalDesc;
    ZeroStateGroup *_lpFinalStates;
    ZeroTexGroup *_lpFinalTex;
    ZeroTexGroup *_lpNullTex;
    XBShader *_lpDownSampleShader;
    XBShader *_lpBlurShader;
    XBShader *_lpAxisShader;
    XBShader *_lpFinalShader;
    XBShader *_lpJoinShader;  // the sum with the scene, where nothing is yet
    ZeroStateGroup *_lpJoinStates;
    ZeroTexGroup *_lpJoinTex;
    XBMaterial *_lpMtl;
    ZeroSurface *_lpRTColor;
    ZeroSurface *_lpRTDepth;
    ZeroSurface *_lpPingPong[2];
    ZeroViewport _oldViewport;
    ZeroRenderDescriptor *_lpSmallDesc = nullptr, *_lpUnreadDesc = nullptr;
    std::array<float, 5> _unread{};  // the picture's size and the places that it was made for
    size_t _nSmall = 0;  // the draws of the picture with it, 0: none
    uint64_t _nSmallPicture = 0;
};

void ProcessBloomInfo(FScope *fScope);
void SaveBloomInfo(ZeroFile &file);

extern ZeroRenderState g_lpBloomRSDownSample[5];
extern ZeroRenderState g_lpBloomRSBlur[5];
extern ZeroRenderState g_lpBloomRSFinal[8];
extern ZeroTextureStage g_lpBloomTSBlur[6];
extern ZeroTextureStage g_lpBloomTSClampAlphaKill[8];

}  // namespace fswth
