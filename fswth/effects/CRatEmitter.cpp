#include "fswth/effects/CRatEmitter.h"

#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/unported.h"

namespace fswth {

int CRatEmitter::s_nEmitters;
ZeroMaterial *CRatEmitter::s_pMaterial;
float CRatEmitter::s_AmbientWindAngle;

void CRatEmitter::AddEmitter(CRatEmitter *pEmitter) {
    UNPORTED("CRatEmitter::AddEmitter");  // no caller in the original
}

void CRatEmitter::RemoveEmitter(CRatEmitter *pEmitter) {
    UNPORTED("CRatEmitter::RemoveEmitter");  // no caller in the original
}

CRatEmitter::CRatEmitter() {
    UNPORTED("CRatEmitter::CRatEmitter");  // no caller in the original
}

CRatEmitter::CRatEmitter(WLDEmitter &Desc) {
    UNPORTED("CRatEmitter::CRatEmitter");  // no caller in the original
}

CRatEmitter::~CRatEmitter() {
    UNPORTED("CRatEmitter::~CRatEmitter");  // nothing makes an emitter of rats
}

bool CRatEmitter::Update(float dt) {
    UNPORTED_RETURN("CRatEmitter::Update", bool);  // nothing makes an emitter of rats
}

[[maybe_unused]] static ZeroColor GetShadowColor(float fShadow, float intensity, float alpha) {
    UNPORTED_RETURN("GetShadowColor", ZeroColor);  // nothing makes an emitter of rats
}

void CRatEmitter::Render(ZeroCamera *pCam) {
    UNPORTED("CRatEmitter::Render");  // nothing makes an emitter of rats
}

void CRatEmitter::UpdateWind(float dt) {
    UNPORTED("CRatEmitter::UpdateWind");  // nothing makes an emitter of rats
}

ZeroVector3 CRatEmitter::GetWind(ZeroVector3) {
    UNPORTED_RETURN("CRatEmitter::GetWind", ZeroVector3);  // nothing makes an emitter of rats
}

void CRatEmitter::SetAmbientWindDir(float) {
    UNPORTED("CRatEmitter::SetAmbientWindDir");  // inlined
}

}  // namespace fswth
