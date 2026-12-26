#include "fswth/gameobject/GameObject.h"

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const ZeroRttiInfo CGameObject::rtti("CGameObject");
static const CRC s_crcHavokNode("p_havok_inactive");
static const CRC s_crcExplodedNode("p_exploded");

// Bits of _Flags: the children are states of damage; a child that stays when its parent explodes
static constexpr uint32_t FLAG_DAMAGE_NODES = 0x800, FLAG_SURVIVES = 0x1000;

// The health in percent up to which a damage node is shown; -1: always
static int DamageLimit(const ZeroObject *pObject) {
    return (pObject->_Padding2 & 0x7f) - 1;
}

void CGameObject::Reset() {
    _lCurrentHealth = -1;
    _lOriginalHealth = -1;
    _lMaxHealth = 100;
    _eDamage = -1;
    _bWeakCell = 0;
    _bKilled = 0;
    _crcMesh = CRC();
    _pRigidBody = nullptr;
}

CGameObject::CGameObject(const ZeroObjectData &data) : CGameObject() {
    id = data.nameCRC;
}

// The copy belongs to the same mesh, but is a new, unhurt object
CGameObject::CGameObject(CGameObject &Original)
    : ZeroObject(Original), CLoadSave(), _lCurrentHealth(-1), _lMaxHealth(100), _lOriginalHealth(-1), _eDamage(-1),
      _bKilled(0), _bWeakCell(0), _crcMesh(Original._crcMesh), _pRigidBody(nullptr) {}

CGameObject::CGameObject()
    : _lCurrentHealth(-1), _lMaxHealth(100), _lOriginalHealth(-1), _eDamage(-1), _bKilled(0), _bWeakCell(0),
      _pRigidBody(nullptr) {}

// Over an object that came whole from a file: the original leaves its members alone, but for the health
CGameObject::CGameObject(CLoadData *data)
    : ZeroObject(data), _lCurrentHealth(-1), _lMaxHealth(100), _lOriginalHealth(-1), _eDamage(DAMAGE_NORMAL), _bKilled(0),
      _bWeakCell(0), _pRigidBody(nullptr) {}

CGameObject::~CGameObject() {
    if (_pRigidBody) {
        _pRigidBody->_pReference = nullptr;
        _pRigidBody->removeReference();
        _pRigidBody = nullptr;
    }
}

bool CGameObject::IsPinned() const {
    return _pRigidBody && CHavokUtils::IsPinned(_pRigidBody);
}

void CGameObject::SetRigidBody(CHavokBody *pBody) {
    if (_pRigidBody)
        _pRigidBody->removeReference();
    _pRigidBody = pBody;
    if (pBody) {
        pBody->addReference();
        HasBody();
    }
}

void CGameObject::RemoveRigidBodies(ZeroObject *pObject, bool bRecursive) {
    if (pObject->IsTypeID(rtti.GetTypeID())) {
        CGameObject *pGameObject = static_cast<CGameObject *>(pObject);
        if (pGameObject->_pRigidBody) {
            pGameObject->_pRigidBody->_pReference = nullptr;
            pGameObject->_pRigidBody->removeReference();
            pGameObject->_pRigidBody = nullptr;
        }
    }
    if (bRecursive)
        for (ZeroObject *obj = pObject->GetChild(); obj; obj = obj->GetSibling())
            RemoveRigidBodies(obj, true);
}

void CGameObject::RenderSetup(ZeroRenderItem &item) {
    ZeroVideo::GetVideo()->_DmgBlend[3] = static_cast<float>(GetRelativeHealth()) * 0.01f;
    ZeroObject::RenderSetup(item);
}

void CGameObject::ActivateHavok(ZeroObject *pObject) {
    for (ZeroObject *obj = pObject->GetChild(); obj; obj = obj->GetSibling())
        ActivateHavok(obj);
    if (GetRelativeHealth() > DamageLimit(pObject) || !pObject->IsTypeID(rtti.GetTypeID()))
        return;
    CHavokBody *pHavokBody = static_cast<CGameObject *>(pObject)->_pRigidBody;
    if (!pHavokBody || pHavokBody->getWorld())
        return;
    CHavokUtils::AttachBodyAndConstraints(pHavokBody, true);
    if (pHavokBody->isFixedOrKeyframed()) {
        pHavokBody->SetWorldMatrix(pObject->_WorldMtx);
        return;
    }
    // Away from the object, with a spin of its own (the same for every mass)
    CHavokUtils::SetEntityFilterLayer(pHavokBody, HK_LAYER_DEBRIS);
    ZeroRandom &kRand = CRandomManager::Get().GetPropRand();
    const float fSpeed = kRand.GetRandFloat() + 2.0f;
    ZeroVector3 kDirection = pObject->GetSpherePosition() - GetWorldPositionFast();
    kDirection.Normalize();
    const float fImpulse = pHavokBody->getMass() * fSpeed;
    ZeroVector3 kSpin = kRand.GetRandVec();
    kSpin.Normalize();
    pHavokBody->applyLinearImpulse(hkVector4(kDirection * fImpulse));
    pHavokBody->applyAngularImpulse(hkVector4(kSpin));
}

void CGameObject::ReparentHavok(ZeroObject *pOldParent, ZeroObject *pNewParent) {
    const ZeroMatrix kInverse = pNewParent->GetWorldMatrixSlow().GetInverse();
    for (ZeroObject *obj = pOldParent->GetChild(), *next; obj; obj = next) {
        next = obj->GetSibling();
        if (obj->IsTypeID(rtti.GetTypeID()) && static_cast<CGameObject *>(obj)->_pRigidBody) {
            const ZeroMatrix kWorld = obj->GetWorldMatrixSlow();
            obj->AddRef();
            obj->Detach();
            obj->Attach(pNewParent);
            obj->Release();
            obj->SetLocalMatrix(kWorld * kInverse);
        }
        ReparentHavok(obj, pNewParent);
    }
}

void CGameObject::Load(CBitStream *pStream) {
    SetHidden(pStream->ReadBit());
    if (!pStream->ReadBit())
        return;
    SetCurrentHealth(static_cast<short>(pStream->ReadBits(16)), true);
    if (_lCurrentHealth != _lOriginalHealth)
        SetupBreakable(-1, -1, DAMAGE_DEFAULT);
}

void CGameObject::Save(CBitStream *pStream, bool bForce) {
    pStream->WriteBit(IsHidden());
    if (!bForce && !NeedsToSave()) {
        pStream->WriteBit(false);
        return;
    }
    pStream->WriteBit(true);
    pStream->WriteBits(static_cast<uint16_t>(_lCurrentHealth), 16);
}

bool CGameObject::NeedsToSave() const {
    return _lCurrentHealth != _lOriginalHealth;
}

void CGameObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE)
        Save(pStream, false);
    else if (pass == LSP_LOAD)
        Load(pStream);
}

CLoadSave::TSaveLoadError CGameObject::IsReadyToSave() {
    return eSuccess;
}

bool CGameObject::ApplyDamage(const DAMAGE eDamage, const int lDamage, const DAMAGE_SCORE_TYPE eDamageScoreType,
        CCore *pSourceCore) {
    return ApplyDamage(eDamage, lDamage, GetWorldPositionFast(), eDamageScoreType, pSourceCore);
}

static void ApplyDamage(ZeroObject *pObject, const DAMAGE eDamage, const int lDamage, const ZeroVector3 &kPosition,
        const DAMAGE_SCORE_TYPE eDamageScoreType, CCore *pSourceCore) {
    if (pObject->IsTypeID(CGameObject::rtti.GetTypeID())) {
        static_cast<CGameObject *>(pObject)->ApplyDamage(eDamage, lDamage, kPosition, eDamageScoreType, pSourceCore);
        return;
    }
    for (ZeroObject *obj = pObject->GetChild(); obj; obj = obj->GetSibling())
        ApplyDamage(obj, eDamage, lDamage, kPosition, eDamageScoreType, pSourceCore);
}

bool CGameObject::ApplyDamage(const DAMAGE eDamage, const int lOriginalDamage, const ZeroVector3 &kPosition,
        const DAMAGE_SCORE_TYPE eDamageScoreType, CCore *pSourceCore) {
    int lDamage = lOriginalDamage;
    if (lDamage != 0 && CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eGoBoom))
        lDamage = 0x7fff;
    if (_lCurrentHealth <= 0 || IsHidden() || (_eDamage & eDamage) != eDamage)
        return false;
    _lCurrentHealth = lDamage < _lCurrentHealth ? static_cast<short>(_lCurrentHealth - lDamage) : short(0);
    if (id == s_crcExplodedNode || id == s_crcHavokNode)
        return true;
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        fswth::ApplyDamage(obj, eDamage, lDamage, kPosition, eDamageScoreType, pSourceCore);
    UpdateDamageNodes();
    UpdateExplodedNode();
    UpdateHavokNode();
    if (_lCurrentHealth == 0) {
        RecordKillByDamage(pSourceCore, eDamageScoreType);
        Kill();
    }
    return true;
}

static void SetCurrentHealth(ZeroObject *pObject, const int lCurrentHealth) {
    if (pObject->IsTypeID(CGameObject::rtti.GetTypeID()))
        static_cast<CGameObject *>(pObject)->_lCurrentHealth = static_cast<short>(lCurrentHealth);
    for (ZeroObject *obj = pObject->GetChild(); obj; obj = obj->GetSibling())
        SetCurrentHealth(obj, lCurrentHealth);
}

void CGameObject::SetCurrentHealth(const int lCurrentHealth, bool bRecursive) {
    _lCurrentHealth = static_cast<short>(lCurrentHealth);
    if (bRecursive)
        for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
            fswth::SetCurrentHealth(obj, lCurrentHealth);
}

void CGameObject::SetupExplodedNode() {
    ZeroObject *pExploded = GetChild();
    while (pExploded && pExploded->id != s_crcExplodedNode)
        pExploded = pExploded->GetSibling();
    if (!pExploded)
        return;
    if (GetAbsoluteHealth() > 0) {
        pExploded->SetHidden(true);
        return;
    }
    ShowExplodedNode(pExploded);
}

// The wreck takes the place of the whole object; what lies loose around it stays, below the wreck
void CGameObject::ShowExplodedNode(ZeroObject *pExploded) {
    static const CRC crcWindows("p_windows");
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        if (obj == pExploded || (obj->_Flags & FLAG_SURVIVES) || id == crcWindows || obj->IsHidden())
            continue;
        obj->SetHidden(true);
        if (_lOriginalHealth != 0)
            ReparentHavok(obj, pExploded);
    }
    const bool bHidden = pExploded->IsHidden();
    pExploded->SetHidden(false);
    if (bHidden)
        pExploded->UpdateWorldMatrix(true);
    UpdateDamageNodes();
}

void CGameObject::UpdateExplodedNode() {
    ZeroObject *pExploded = GetChild();
    while (pExploded && pExploded->id != s_crcExplodedNode)
        pExploded = pExploded->GetSibling();
    if (!pExploded)
        return;
    if (GetAbsoluteHealth() > 0) {
        pExploded->SetHidden(true);
        return;
    }
    if (ZeroObject *pExplosions = FindChild(CRC("p_explosions")))
        for (ZeroObject *obj = pExplosions->GetChild(); obj; obj = obj->GetSibling())
            CParticleManager::Get().CreateEffect(CRC("vehicle_explosion_sm"), obj->GetWorldMatrixSlow())->EnableWinds(0.0f);
    ShowExplodedNode(pExploded);
    for (ZeroObject *obj = pExploded->GetChild(); obj; obj = obj->GetSibling())
        if (obj->id == s_crcHavokNode) {
            ActivateHavok(obj);
            break;
        }
}

void CGameObject::UpdateHavokNode() {
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        if (obj->id == s_crcHavokNode) {
            ActivateHavok(obj);
            break;
        }
}

void CGameObject::UpdateDamageNodes() {
    if (!(_Flags & FLAG_DAMAGE_NODES) || !GetChild())
        return;
    ZeroObject *pBest = GetChild();
    bool bHidden = pBest->IsHidden();
    int lBest = 200;
    const int lHealth = GetRelativeHealth();
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        const int lLimit = DamageLimit(obj);
        if (lHealth <= lLimit && lLimit < lBest) {
            bHidden = obj->IsHidden();
            lBest = lLimit;
            pBest = obj;
        }
        obj->SetHidden(true);
    }
    pBest->SetHidden(false);
    if (bHidden)
        pBest->UpdateWorldMatrix(true);
}

bool CGameObject::Kill() {
    if (_bKilled)
        return false;
    if (_pRigidBody)
        _pRigidBody->activate();
    _bKilled = -1;
    return true;
}

void CGameObject::SetDegradable(bool bDegradable) {
    _lCurrentHealth = bDegradable ? _lMaxHealth : short(-1);
    _lOriginalHealth = _lCurrentHealth;
}

static void SetupBreakable(ZeroObject *pObject, int lCurrentHealth, int lMaxHealth, DAMAGE eDamage) {
    if (pObject->IsTypeID(CGameObject::rtti.GetTypeID())) {
        static_cast<CGameObject *>(pObject)->SetupBreakable(lCurrentHealth, lMaxHealth, eDamage);
        return;
    }
    for (ZeroObject *obj = pObject->GetChild(); obj; obj = obj->GetSibling())
        SetupBreakable(obj, lCurrentHealth, lMaxHealth, eDamage);
}

void CGameObject::SetupBreakable(int lCurrentHealth, int lMaxHealth, DAMAGE eDamage) {
    if (lCurrentHealth != -1) {
        _lCurrentHealth = static_cast<short>(lCurrentHealth);
        _lMaxHealth = static_cast<short>(lMaxHealth);
        _lOriginalHealth = static_cast<short>(lCurrentHealth);
        if (eDamage != DAMAGE_DEFAULT)
            SetDamageMask(eDamage);
    }
    if (id == s_crcExplodedNode || id == s_crcHavokNode)
        return;
    SetupExplodedNode();
    UpdateDamageNodes();
    if (lCurrentHealth == 0)
        Kill();
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        fswth::SetupBreakable(obj, lCurrentHealth, lMaxHealth, eDamage);
}

CRC CGameObject::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

void CGameObject::RecordKillByDamage(CCore *pSourceCore, DAMAGE_SCORE_TYPE eDamageScoreType) {}

CHavokBody *CGameObject::GetRigidBody() const {
    return _pRigidBody;  // inlined
}

CRC CGameObject::GetMshID() const {
    return _crcMesh;  // inlined
}

bool CGameObject::IsDegradable() const {
    return _lCurrentHealth >= 0;  // inlined
}

bool CGameObject::IsDamaged() const {
    return _lCurrentHealth >= 0 && _lCurrentHealth < _lMaxHealth;  // inlined
}

bool CGameObject::IsDestroyed() const {
    return _lCurrentHealth == 0;  // inlined
}

int CGameObject::GetAbsoluteHealth() const {
    return _lCurrentHealth < 0 ? _lMaxHealth : _lCurrentHealth;  // inlined
}

int CGameObject::GetRelativeHealth() const {
    return (GetAbsoluteHealth() * 100 - _lMaxHealth + 1) / _lMaxHealth;  // inlined
}

int CGameObject::GetMaxHealth() const {
    return _lMaxHealth;  // inlined
}

bool CGameObject::HasWeakCell() const {
    return _bWeakCell != 0;  // inlined
}

void CGameObject::SetWeakCell(bool bWeakCell) {
    _bWeakCell = bWeakCell ? -1 : 0;  // inlined
}

void CGameObject::SetMshID(CRC crcMesh) {
    _crcMesh = crcMesh;  // inlined
}

bool CGameObject::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroObject::IsTypeID(idcrc);
}

CRC CGameObject::GetTypeID() const {
    return rtti.GetTypeID();
}

const char *CGameObject::GetDebugName() const {
    return "CGameObject";
}

ZeroUnknown *CGameObject::CreateClone() {
    return new CGameObject(*this);
}

}  // namespace fswth
