#include "fswth/camera/CameraDeath.h"

#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static const float CRACKTIME = 0.0f;
[[maybe_unused]] static bool bInDoors = true;
[[maybe_unused]] static ZeroColor CRACKCOLOUR1 = ZeroColor(0x88808080);
[[maybe_unused]] static ZeroColor CRACKCOLOUR2 = ZeroColor(0x88606060);
[[maybe_unused]] static ZeroColor CRACKCOLOUR3 = ZeroColor(0x88404040);
[[maybe_unused]] static unsigned char Noise[60][80];
[[maybe_unused]] static ZeroMaterial *s_pMaterial;
[[maybe_unused]] static ZeroMaterial *s_pDroppletMaterial;
[[maybe_unused]] static int DropCount;
[[maybe_unused]] static float fTime;
[[maybe_unused]] static ZeroVector3 OldCamPos = ZeroVector3(0.0f, 0.0f, 0.0f);
[[maybe_unused]] static DropStruct Drop[8];

[[maybe_unused]] static void CreateMaterials() {
    UNPORTED("CreateMaterials");  // the drops on the lens: nothing switches them on
}

static void ReleaseMaterials() {
    for (ZeroMaterial **ppMaterial : {&s_pMaterial, &s_pDroppletMaterial}) {
        if (*ppMaterial)
            (*ppMaterial)->Release();
        *ppMaterial = nullptr;
    }
}

static void ReleaseBox(CHavokBody *&pBox, CameraDeathCollisionListener *&pListener) {
    if (!pBox)
        return;
    CHavokManager::Get().DetachBody(pBox);
    pBox->removeReference();
    pBox = nullptr;
    delete pListener;
    pListener = nullptr;
}

float GetNoise(int x, int y) {
    return static_cast<float>(Noise[y % 60][x % 80]) * 0.004048583f;
}

void CameraDeathCollisionListener::contactPointAddedCallback(hkContactPointAddedEvent &kEvent) {}

ScreenCrackSeg::ScreenCrackSeg(const ZeroPoint<float> &vOrigin, const ZeroPoint<float> &vDir, bool bNegative,
        bool bFirst) {
    ZeroRandom &random = CRandomManager::Get()._cameraRand;
    const float angle = random.GetRandFloat() * (bNegative ? -1.0f : 1.0f) * (bFirst ? PI2 : 0.7853982f);
    const float c = Zero_cos(angle), s = Zero_sin(angle);
    const float length = (random.GetRandFloat() + 1.0f) * 40.0f;
    _v1 = vOrigin;
    _v2.x = vOrigin.x + (vDir.x * c - vDir.y * s) * length;
    _v2.y = vOrigin.y + (vDir.x * s + vDir.y * c) * length;
}

// True once it has left the picture
bool ScreenCrack::Extend() {
    if (!_Segs.GetLast())
        return false;
    const ScreenCrackSeg last = _Segs.GetLast()->info;
    ZeroPoint<float> dir;
    dir.x = last._v2.x - last._v1.x;
    dir.y = last._v2.y - last._v1.y;
    const float scale = 1.0f / Zero_sqrt(dir.x * dir.x + dir.y * dir.y);
    dir.x *= scale;
    dir.y *= scale;
    const ScreenCrackSeg next(last._v2, dir, _bWentNeg, false);
    _Segs.Append(next);
    _bWentNeg = !_bWentNeg;
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    return next._v2.x < 0.0f || next._v2.y < 0.0f || next._v2.x > static_cast<float>(video._Width) ||
            next._v2.y > static_cast<float>(video._Height);
}

void ScreenCrack::Render(ZeroCamera *pCam) {
    for (auto *pNode = _Segs.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const auto Line = [&](const ZeroColor color, const float offset) {
            ZeroPoint<float> p0 = pNode->info._v1, p1 = pNode->info._v2;
            p0.x += offset;
            p0.y += offset;
            p1.x += offset;
            p1.y += offset;
            GraphicLine(pCam, color, p0, p1, 0.0f);
        };
        Line(CRACKCOLOUR3, -1.0f);
        Line(CRACKCOLOUR2, 0.0f);
        Line(CRACKCOLOUR1, 1.0f);
    }
}

// The camera falls to the ground, as a box of its own
void CameraDeath::Begin(CCore *pDeadGuy, const ZeroMatrix &kInitialMat) {
    if (_pBox)
        End();
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_DEATH, CAMERA_ID_DEATH);
    CHavokManager &physics = CHavokManager::Get();
    if (const CHavokMeshDescriptor *pMesh = physics.FindMeshDescriptor(CRC("GB_prp_InGameCamera_hvk"))) {
        ZeroHavokRBDescriptor *pRBDesc = pMesh->_kBodies.GetRoot()->info;
        pRBDesc->_mass = 500.0f;
        pRBDesc->_friction = 1.0f;
        _pBox = physics.CreateRigidBody(pRBDesc, 0);
        _pBox->SetWorldMatrix(kInitialMat);
    } else {
        _pBox = CHavokUtils::CreateDynamicBox(kInitialMat, ZeroVector3(0.5f, 0.5f, 0.5f), HK_MATERIAL_METAL);
        _pBox->setMass(100.0f);
    }
    CHavokUtils::SetEntityFilterLayerAndGroup(_pBox, HK_LAYER_DEATHCAMERA, 0);
    physics.AttachBody(_pBox, false);
    _pBox->activate();
    _bProcessUpdates = true;
    _CrackTime = 0.0f;
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    ZeroRandom &random = CRandomManager::Get()._cameraRand;
    _CrackOrigin.y = static_cast<float>(video._Height) * (random.GetRandFloat() + 1.0f) * 0.333f;
    _CrackOrigin.x = static_cast<float>(video._Width) * (random.GetRandFloat() + 1.0f) * 0.333f;
    _pListener = new CameraDeathCollisionListener(this);
    _pBox->addCollisionListener(_pListener);
}

void CameraDeath::Update(float dt) {
    // rain on the lens: nothing in the original's code switches it on
    if (_bDrops && dt > 0.0f)
        UNPORTED("CameraDeath::Update: drops");  // the drops on the lens: nothing switches them on
    if (!_bProcessUpdates)
        return;
    _WorldMat = _pBox->GetWorldMatrix();
    if (_bCracking && (_CrackTime -= dt) <= 0.0f) {
        _CrackTime = CRACKTIME;
        ZeroRandom &random = CRandomManager::Get()._cameraRand;
        for (int i = 0; i < 10 && _bCracking; i++) {
            const uint32_t count = _Cracks.GetCount();
            const bool bRoom = count + _FinishedCracks.GetCount() < 20;
            if (bRoom && (count == 0 || random.GetRandFloat() < 0.5f)) {
                _Cracks.Append(ScreenCrack(_CrackOrigin));
            } else if (count == 0) {
                _bCracking = false;
            } else {
                auto *pNode = _Cracks.GetNth(static_cast<int>(random.GetRand(count)));
                if (pNode->info.Extend()) {
                    _FinishedCracks.Append(pNode->info);
                    _Cracks.Remove(pNode);
                }
            }
        }
    }
    if (CHUDCmd::Get()._pViewedCore)
        End();
}

void CameraDeath::End() {
    ReleaseBox(_pBox, _pListener);
    _Cracks.RemoveAll();
    _FinishedCracks.RemoveAll();
    _bProcessUpdates = false;
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_DEATH, CAMERA_ID_NONE);
}

void CameraDeath::Render(ZeroCamera *pCam) {
    if (_bDrops && s_pMaterial)
        UNPORTED("CameraDeath::Render: drops");  // the drops on the lens: nothing switches them on
    if (!_bProcessUpdates)
        return;
    for (auto *pNode = _Cracks.GetFirst(); pNode; pNode = pNode->GetNext())
        pNode->info.Render(pCam);
    for (auto *pNode = _FinishedCracks.GetFirst(); pNode; pNode = pNode->GetNext())
        pNode->info.Render(pCam);
}

void CameraDeath::Cleanup() {
    ReleaseMaterials();
    ReleaseBox(_pBox, _pListener);
    Camera::Cleanup();
}

void CameraDeath::Clear() {
    ClearBaseClass();
    _pBox = nullptr;
    _pListener = nullptr;
    _Cracks.RemoveAll();
    _FinishedCracks.RemoveAll();
    _CrackOrigin.x = 0.0f;
    _CrackOrigin.y = 0.0f;
    _CrackTime = 0.0f;
    _bProcessUpdates = false;
    _bCracking = false;
    _bDrops = false;
}

void CameraDeath::BeginCracking() {}

void CameraDeath::EnableDrops(bool value) {
    _bDrops = value;
}

bool CameraDeath::DropsEnabled() {
    return _bDrops;
}

ScreenCrackSeg::ScreenCrackSeg() {}

CameraDeathCollisionListener::CameraDeathCollisionListener(CameraDeath *pCamera) : _pCamera(pCamera) {}

void CameraDeathCollisionListener::contactPointConfirmedCallback(hkContactPointConfirmedEvent &) {}

void CameraDeathCollisionListener::contactPointRemovedCallback(hkContactPointRemovedEvent &) {}

ScreenCrack::ScreenCrack() : _bWentNeg(false) {}

bool ScreenCrack::operator==(const ScreenCrack &) const {
    UNPORTED_RETURN("ScreenCrack::operator==", bool);  // inlined
}

ScreenCrack::ScreenCrack(const ScreenCrack &kCopyFrom) : _Segs(kCopyFrom._Segs), _bWentNeg(kCopyFrom._bWentNeg) {}

ScreenCrack::ScreenCrack(const ZeroPoint<float> &vOrigin) : _bWentNeg(false) {
    ZeroPoint<float> dir;
    dir.x = 1.0f;
    dir.y = 0.0f;
    _Segs.Append(ScreenCrackSeg(vOrigin, dir, false, true));
}

CameraDeath::CameraDeath() {
    Clear();
}

CameraDeath::~CameraDeath() {}

}  // namespace fswth
