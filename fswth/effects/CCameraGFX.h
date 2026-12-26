#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum STAIN : int {
    STAIN_BLOOD, STAIN_DIRT,
};

struct CBloodDesc {
    float _StartTime;
    float _Duration;
    ZeroVector3 _Pos[4];
    STAIN _eStain;
};

class CCameraGFX {
public:
    CCameraGFX();
    ~CCameraGFX();
    static CCameraGFX &Get();
    void Setup();
    void Cleanup();
    void AddBlood(const ZeroMatrix &Camera, const ZeroVector3 &HitPoint, STAIN eStain);
    void Render(ZeroCamera *pCamera);
    bool RenderBlood(ZeroCamera *pCamera, CBloodDesc &Blood);

    ZeroMaterial *_pMaterial;
    ZeroTexGroup *_apTextures[2];
    CBloodDesc *_pBloods;
    int _nBlood;
    int _nBloodTex;
};

ZeroMatrix ScaleMatrix(float xScale, float yScale, float zScale);

extern float g_CameraBloodFadeout;
extern float g_CameraBloodDuration;
extern float g_CameraBloodAlpha;
extern float g_CameraGFXDist;

}  // namespace fswth
