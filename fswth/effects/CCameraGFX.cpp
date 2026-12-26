#include "fswth/effects/CCameraGFX.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

float g_CameraBloodFadeout = 0.12f;
float g_CameraBloodDuration = 2.0f;
float g_CameraBloodAlpha = 220.0f;
float g_CameraGFXDist = 4.0f;
static ZeroRenderState g_RenderStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage g_TexStates[12] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 0),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};

// Nothing in the shipped game puts blood or dirt on the camera's glass (AddBlood has no caller), so there is never
// anything to draw.
CCameraGFX &CCameraGFX::Get() {
    static CCameraGFX me;
    return me;
}

void CCameraGFX::Setup() {
    ZeroVideo *video = ZeroVideo::GetVideo();
    _pMaterial = video->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC("CameraGFX"), AttribData(0xf0), 0, nullptr, 0));
    _pMaterial->SetStateGroup(ZeroStateGroup::Create(0xf0, g_RenderStates, g_TexStates, nullptr, nullptr, nullptr));
    _nBlood = 0;
    _nBloodTex = 0;
}

void CCameraGFX::Cleanup() {
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
    _nBlood = 0;
}

ZeroMatrix ScaleMatrix(float xScale, float yScale, float zScale) {
    return ZeroMatrix(ZeroVector4(xScale, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, yScale, 0.0f, 0.0f),
            ZeroVector4(0.0f, 0.0f, zScale, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
}

void CCameraGFX::AddBlood(const ZeroMatrix &Camera, const ZeroVector3 &HitPoint, STAIN eStain) {
    UNPORTED("CCameraGFX::AddBlood");  // no caller in the original
}

void CCameraGFX::Render(ZeroCamera *pCamera) {
    int nKept = 0;
    for (int i = 0; i < _nBlood; i++)
        if (RenderBlood(pCamera, _pBloods[i]))
            _pBloods[nKept++] = _pBloods[i];
    _nBlood = nKept;
}

bool CCameraGFX::RenderBlood(ZeroCamera *pCamera, CBloodDesc &Blood) {
    UNPORTED_RETURN("CCameraGFX::RenderBlood", bool);  // nothing calls AddBlood
}

CCameraGFX::CCameraGFX() : _pMaterial(nullptr), _apTextures(), _pBloods(nullptr), _nBlood(0), _nBloodTex(0) {}

CCameraGFX::~CCameraGFX() = default;

}  // namespace fswth
