#include "fswth/effects/CSimpleShadow.h"

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static ZeroMaterial *s_pMaterial;
static ZeroRenderDescriptor *s_pDesc;
static int s_nShadows;
static ShadowInfo s_aShadow[128];

CSimpleShadow::CSimpleShadow() {
    s_pDesc = nullptr;
    s_pMaterial = nullptr;
}

void CSimpleShadow::Setup() {
    ZeroVideo *video = ZeroVideo::GetVideo();
    ZeroSurface *surface = video->UseSurface(CalcLowerCRC("simpleshadow"));
    s_pMaterial = video->CreateMaterial(
            ZeroMaterialDesc(CalcLowerCRC("SimpleShadowMat"), AttribData(0x10a34), 0, &surface, 1));
    if (surface)
        surface->Release();
    s_pDesc = new ZeroRenderDescriptor();
    s_pDesc->primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    s_pDesc->vertexCount = 4;
    s_pDesc->format = 0x1000110;
    s_pDesc->_Codec = 0x50001;
    ZeroVertexRecord record;
    s_pDesc->Lock(0, record);
    for (int i = 0; i < 4; ++i) {
        const int u = i & 1, v = i >> 1;
        record.AddVertexPos(u ? 1.0f : -1.0f, 0.0f, v ? -1.0f : 1.0f);
        record.AddVertexColor(ZeroColor(0xff000000u));
        record.AddVertexUVPreCompressed(static_cast<short>(u ? 0x7ff : 0), static_cast<short>(v ? 0x7ff : 0));
    }
    s_pDesc->Unlock();
}

void CSimpleShadow::Cleanup() {
    delete s_pDesc;
    s_pDesc = nullptr;
    if (s_pMaterial)
        s_pMaterial->Release();
    s_pMaterial = nullptr;
}

CSimpleShadow &CSimpleShadow::Get() {
    static CSimpleShadow instance;
    return instance;
}

void CSimpleShadow::Reset() {
    s_nShadows = 0;
}

void CSimpleShadow::Render(ZeroCamera *pCam) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroColor tweak = video->_TweakColor;
    // A little nearer to the camera than the ground they lie on
    const ZeroVector3 back = ZeroVector3(pCam->_WorldMtx.front___) * -0.05f;
    ZeroMatrix matrix = GetIdentityMatrix();
    for (int i = 0; i < s_nShadows; ++i) {
        const ShadowInfo &shadow = s_aShadow[i];
        video->_TweakColor.a = static_cast<unsigned char>(static_cast<int>(shadow.fAlpha * 255.0f));
        matrix.posit___ = ZeroVector4(shadow.pos + back, 1.0f);
        matrix.front___.x = matrix.right___.z = shadow.fRadius;
        video->SetMatrices(&matrix, 1);
        video->Render(*s_pDesc, s_pMaterial);
    }
    video->_TweakColor = tweak;
}

void CSimpleShadow::AddShadow(const ZeroVector3 &pos, float fRadius, float fAlpha) {
    if (s_nShadows < 128)
        s_aShadow[s_nShadows++] = {pos, fRadius, fAlpha};
}

CSimpleShadow::~CSimpleShadow() {}

}  // namespace fswth
