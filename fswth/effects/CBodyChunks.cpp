#include "fswth/effects/CBodyChunks.h"

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"

namespace fswth {

static const char *const s_pszMesh = "GB_prp_bodychunks_hvk_01";

CBodyChunks::CBodyChunks(const ZeroVector3 &kPos) : _pBodyChunks(nullptr), _fTime(120.0f) {
    if (CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(CalcLowerCRC("bucket_of_bodyparts"), kPos))
        pEffect->EnableWinds(0.0f);
    CreateBodyChunks(kPos);
}

CBodyChunks::~CBodyChunks() {
    ReleaseBodyChunks();  // inlined
}

bool CBodyChunks::Update(float dt) {
    _fTime -= dt;
    return _fTime >= 0.0f && _pBodyChunks && _pBodyChunks->_LocalMtx.size.w != 0.0f;
}

// The pieces come and go: a saved game does not know them
static void UnregisterCGameObjects(ZeroObject *pObject) {
    for (; pObject; pObject = pObject->GetSibling()) {
        if (pObject->GetTypeID() == CGameObject::GetRttiTypeID()) {
            CGameObject *pGameObject = static_cast<CGameObject *>(pObject);
            if (!pGameObject->IsOwned())
                pGameObject->UnregisterSaveID();
        }
        for (ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling())
            UnregisterCGameObjects(pChild);
    }
}

void CBodyChunks::CreateBodyChunks(const ZeroVector3 &kPos) {
    ReleaseBodyChunks();
    const CRC crcMesh = CalcLowerCRC(s_pszMesh);
    _pBodyChunks = LoadMesh(nullptr, crcMesh, false);
    if (!_pBodyChunks)
        return;
    UnregisterCGameObjects(_pBodyChunks);
    _pBodyChunks->ChangeLocal().posit___ = ZeroVector4(kPos.x, kPos.y + 0.2f, kPos.z, 1.0f);
    ZeroRandom &kRand = CRandomManager::Get().GetProjectileRand();
    ZeroObject *pMesh = _pBodyChunks->GetChild();
    while (pMesh && pMesh->id != crcMesh)
        pMesh = pMesh->GetSibling();
    ZeroObject *const pFirst = pMesh ? pMesh->GetChild() : nullptr;
    for (ZeroObject *pChild = pFirst; pChild; pChild = pChild->GetSibling()) {
        if (pChild->GetTypeID() != CGameObject::GetRttiTypeID())
            continue;
        pChild->SetHidden(false);
        const float z = kRand.GetRandCentered(), x = kRand.GetRandCentered();
        pChild->ChangeLocal().posit___ = ZeroVector4(x, 0.0f, z, 1.0f);
    }
    _pBodyChunks->UpdateWorldMatrix(true);
    const int lGroup = CHavokManager::Get()._lNextSystemGroup++;
    CHavokManager::Get().InitInstance(_pBodyChunks, crcMesh, lGroup);
    for (ZeroObject *pChild = pFirst; pChild; pChild = pChild->GetSibling())
        if (pChild->GetTypeID() == CGameObject::GetRttiTypeID())
            if (CHavokBody *pBody = static_cast<CGameObject *>(pChild)->GetRigidBody())
                CHavokUtils::SetEntityFilterLayerAndGroup(pBody, HK_LAYER_DEBRIS, lGroup);
    _pBodyChunks->CalcSphere(true, true);
    CSceneManager::Get().AddSceneObject(_pBodyChunks, 6);
}

void CBodyChunks::ReleaseBodyChunks() {
    if (!_pBodyChunks)
        return;
    CSceneManager::Get().RemoveObject(_pBodyChunks);
    CGameObject::RemoveRigidBodies(_pBodyChunks, true);
    _pBodyChunks->Release();
    _pBodyChunks = nullptr;
}

}  // namespace fswth
