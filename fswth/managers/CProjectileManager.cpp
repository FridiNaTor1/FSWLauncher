#include "fswth/managers/CProjectileManager.h"

#include <algorithm>
#include <bit>

#include "engine/once.h"
#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/player_view.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static const float GRENADECUBBYHEIGHTTHRESH = 3.0f;
unsigned int s_lID;
int CProjectile::_nSmokeEffects;
const int CProjectile::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CProjectile::LoadSaveCreateInstance,
        "CProjectile");
ZeroVector3 lastCasted_kPos = ZeroVector3(0.0f, 0.0f, 0.0f);

void CGrenadeCollector::addCdPoint(const hkCdPoint &kPointInfo) {
    // The shape of a mesh knows the material of each triangle
    const hkCdBody *pBody = &kPointInfo.m_cdBodyB, *pRoot = pBody;
    while (pRoot->m_parent)
        pRoot = pRoot->m_parent;
    const hkShape *pShape = pRoot->m_shape->getType() == HK_SHAPE_MOPP ? pRoot->m_shape : pBody->m_shape;
    if (!pShape)
        return;
    const HK_MATERIAL eMaterial = CHavokUtils::GetShapeMaterial(pShape, pBody->m_shapeKey);
    if (eMaterial != HK_MATERIAL_GHOST && eMaterial != HK_MATERIAL_CAMERA_ONLY)
        hkClosestCdPointCollector::addCdPoint(kPointInfo);
}

bool CGrenadeShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &results) const {
    return false;
}

CProjectileManager::CProjectileManager() {
    _kProjectiles.count = 0;
    _kProjectiles.last = nullptr;
    _kProjectiles.first = nullptr;
    _crcSmokeParticles = 0;
    _crcSmokeTrailParticles = 0;
    _crcMortarBlast = 0;
}

CProjectileManager::~CProjectileManager() {}

CProjectileManager &CProjectileManager::Get() {
    return fsw::Once([]() -> auto & {
        static CProjectileManager Manager;
        return Manager;
    });
}

bool CProjectileManager::Setup() {
    _crcSmokeParticles = CRC("smoke_grenade");
    _crcSmokeTrailParticles = CRC("RPGSmoke_Trail");
    _crcMortarBlast = CRC("muzzle_flash_mortar");
    s_lID = 0x58454c41;
    return true;
}

void CProjectileManager::Update(float dt) {
    for (auto it = _kProjectiles.GetHead(); it;) {
        CProjectile *pProjectile = *it;
        it++;
        if (!pProjectile->Update(dt)) {
            _kProjectiles.Remove(pProjectile);
            pProjectile->Release();
        }
    }
}

void CProjectileManager::CreateSmoke(const ZeroVector3 &kPos) {
    CProjectile kProjectile(nullptr, kPos, CRC(0), CProjectile::PR_UNDEFINED, false, 0);
    kProjectile.CreateSmoke();
}

CProjectile *CProjectileManager::GrabGrenade(CCore *pShooter, ZeroObject *pHand, GRENADE_TYPE eType) {
    CProjectile *pGrenade = new CProjectile(pShooter, pHand->GetWorldPositionFast(), CRC(0), DetermineType(eType), false, 0);
    pGrenade->Attach(pHand);
    pGrenade->_bBounce = 1;
    pGrenade->_fGravity = -9.82f;
    if (eType == GRENADE_SMOKE)
        pGrenade->_bSurviveDetonation = 1;
    _kProjectiles.Append(pGrenade);
    pGrenade->AddRef();
    return pGrenade;
}

bool CProjectileManager::ReleaseGrenade(CProjectile *pGrenade, const ZeroVector3 &kDirection,
        const ZeroVector3 *pOrigin, const ZeroVector3 *pTarget) {
    pGrenade->Attach(nullptr);
    pGrenade->_kDir = kDirection;
    if (pTarget) {
        pGrenade->_kWantedTarget = *pTarget;
        pGrenade->_bHasWantedTarget = 1;
    }
    pGrenade->NewRotations(0.1f);
    pGrenade->_fDetonation = 5.0f;
    if (pGrenade->_eType == CProjectile::PR_MORTAR || pGrenade->_eType == CProjectile::PR_RPGGRENADE) {
        pGrenade->_bBounce = 0;
        pGrenade->NewRotations(15.0f);
        pGrenade->_fDetonation = 20.0f;
        pGrenade->_bSmokeTrail = 1;
    } else if (pOrigin) {
        pGrenade->_kPos = *pOrigin;
    } else {
        pGrenade->CalcPosition();
    }
    MAIGrenadeThrown msg;
    CAISoldier *pSoldier = pGrenade->_pOwner->GetAISoldier();
    msg._pCore = pSoldier ? pSoldier->_pCore : nullptr;
    msg.InitialV = kDirection;
    msg.grenadeType = pGrenade->_eType;
    DispatchMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
    return true;
}

CProjectile *CProjectileManager::GrabRock(CCore *pShooter, ZeroObject *pHand, const ZeroVector3 &kDirection) {
    CProjectile *pRock = new CProjectile(pShooter, pHand->GetWorldPositionFast(), CRC("GB_prp_rock_01"), CProjectile::PR_ROCK, false, 0);
    pRock->Attach(pHand);
    pRock->_bBounce = 1;
    pRock->_fGravity = -9.82f;
    pRock->_kDir = kDirection;
    _kProjectiles.Append(pRock);
    pRock->AddRef();
    return pRock;
}

bool CProjectileManager::ReleaseRock(CProjectile *pGrenade) {
    pGrenade->Attach(nullptr);
    pGrenade->NewRotations(0.1f);
    pGrenade->_fDetonation = 5.0f;
    return true;
}

CProjectile *CProjectileManager::FindByID(unsigned int lID) {
    for (auto it = _kProjectiles.GetHead(); it; it++) {
        if ((*it)->_lID == lID)
            return *it;
    }
    return nullptr;
}

CProjectile *CProjectileManager::GrabProjectile(CCore *pShooter, const ZeroVector3 kPos, CProjectile::TYPE eType,
        CRC crcMesh, int filterGroup) {
    CProjectile *pProjectile = new CProjectile(pShooter, kPos, crcMesh, eType, false, filterGroup);
    pProjectile->_bBounce = 0;
    pProjectile->_fGravity = 0.0f;
    _kProjectiles.Append(pProjectile);
    pProjectile->AddRef();
    return pProjectile;
}

bool CProjectileManager::FireProjectile(CProjectile *pShell, const ZeroVector3 &kFrom, const ZeroVector3 &kDirection,
        const ZeroVector3 &wantedTarget, const ZeroVector3 &vAccel) {
    pShell->Attach(nullptr);
    pShell->_crcSound = CRC("weapons::wpn_missile_flies_loop");
    pShell->_kDir = kDirection;
    if (pShell->_eType == CProjectile::PR_M4GRENADE) {
        pShell->_kWantedTarget = wantedTarget;
        pShell->_bHasWantedTarget = 1;
    }
    pShell->_bBounce = 0;
    pShell->_fGravity = 0.0f;
    pShell->NewRotations(0.0f);
    pShell->_kAcceleration = vAccel;
    if (pShell->_eType == CProjectile::PR_SMOKEGRENADE) {
        // Smoke of a vehicle: it bursts at a set time and height, in front of the direction
        float fTime = CWeapon::SMOKE_DETONATION;
        const CVehicle *pVehicle = pShell->_pOwner ? pShell->_pOwner->GetVehicle() : nullptr;
        if (pVehicle && pVehicle->_pWeapons[0] && pVehicle->_pWeapons[0]->_Type == WEAPON_BMP_CANNON)
            fTime *= 1.5f;
        pShell->_fDetonation = fTime * 3.0f;
        ZeroVector3 vNewDirection = kDirection * fTime;
        if (vNewDirection.y > 0.0f) {
            const float fLength = vNewDirection.GetLength();
            vNewDirection.y = 0.0f;
            vNewDirection.Normalize();
            vNewDirection *= fLength;
        }
        vNewDirection.y += -2.5f;
        pShell->_kDir = vNewDirection * (1.0f / fTime);
    } else {
        pShell->_fDetonation = 5.0f;
    }
    pShell->_bAlign = 1;
    const CRC crcSound = CProjectileManager::Get().DetermineFiringSound(pShell->_eType);
    CSoundSource *pSource = CSoundEngine::Get().GetTemp3DSource(kFrom, SOUNDSOURCEPRIORITY_MEDIUM);
    if (pSource && crcSound.crc)
        pSource->Play(crcSound);
    if (pShell->_pMesh && pShell->_eType == CProjectile::PR_RPGGRENADE) {
        pShell->CreateSmokeTrail(pShell->_pMesh);
        pShell->_bSmokeTrail = 1;
    }
    if (pShell->_pOwner) {
        CScoreTarget::TAmmoType eAmmo = CScoreTarget::UNKNOWN_AMMO_TYPE;
        if (pShell->_eType == CProjectile::PR_M4GRENADE)
            eAmmo = CScoreTarget::FRAG_GRENADE;
        else if (pShell->_eType == CProjectile::PR_RPGGRENADE)
            eAmmo = CScoreTarget::RPG;
        else if (pShell->_eType == CProjectile::PR_BRADLEYSHELL)
            eAmmo = CScoreTarget::TANK_SHELL;
        if (CScoreTarget *pScore = CScoreManager::s_pMe ? CScoreManager::s_pMe->FindScoreTarget(pShell->_pOwner) : nullptr)
            pScore->IncrementAmmoUsage(eAmmo, 1);
    }
    return true;
}

bool CProjectileManager::FireProjectile(CCore *pShooter, const ZeroVector3 &kFrom, const ZeroVector3 &kDirection,
        CProjectile::TYPE eType, CRC crcMesh, const ZeroVector3 &wantedTarget) {
    CProjectile *pShell = new CProjectile(pShooter, kFrom, crcMesh, eType, false, 0);
    FireProjectile(pShell, kFrom, kDirection, wantedTarget, ZeroVector3(0.0f, 0.0f, 0.0f));
    _kProjectiles.Append(pShell);
    return true;
}

CProjectile::TYPE CProjectileManager::DetermineType(WEAPON_TYPE eGun) {
    switch (eGun) {
        case WEAPON_M4GR:
        case WEAPON_M4GR_1:
        case WEAPON_M4GR_2:
        case WEAPON_HKG3GR:
        case WEAPON_M4GR_MILES: return CProjectile::PR_M4GRENADE;
        case WEAPON_RPG7: return CProjectile::PR_RPGGRENADE;
        case WEAPON_BRADLEY_CANNON: return CProjectile::PR_BRADLEYSHELL;
        case WEAPON_BMP_CANNON: return CProjectile::PR_BMPSHELL;
        default: return CProjectile::PR_UNDEFINED;
    }
}

CProjectile::TYPE CProjectileManager::DetermineType(GRENADE_TYPE eGrenade) {
    if (eGrenade == GRENADE_SMOKE)
        return CProjectile::PR_SMOKEGRENADE;
    return eGrenade == GRENADE_FRAG ? CProjectile::PR_HANDGRENADE : CProjectile::PR_UNDEFINED;
}

uint32_t CProjectileManager::HashState() const {
    uint32_t hash = 0;
    for (auto *pNode = _kProjectiles.GetFirst(); pNode; pNode = pNode->next)
        hash ^= pNode->info->HashState();
    return hash;
}

CRC CProjectileManager::DetermineFiringSound(CProjectile::TYPE eType) {
    if (eType == CProjectile::PR_T72SHELL)
        return CRC("weapons::tank_gun");
    return eType == CProjectile::PR_RPGGRENADE ? CRC(0x39c2675b) : CRC(0);
}

int CProjectileManager::CalcPath(CCore *pShooter, CProjectile::TYPE eType, TUISideOffset eOffset,
        const ZeroVector3 &kDirection, float fFrequency, int nEntries, ZeroVector3 *pEntries, const ZeroMatrix &Basis,
        bool bCollide, bool bForceHigh, bool *pbHighToss) {
    if (!nEntries || !pEntries || eType == CProjectile::PR_UNDEFINED)
        return 0;
    // A projectile that only the calculation sees
    const ZeroVector3 kOffset = GetRelativeOffset(pShooter, eOffset, eType, kDirection, bForceHigh, pbHighToss);
    const ZeroVector3 kPos = kOffset * Basis + kDirection * -0.05f;
    CLoadSave::_bEnabled = false;
    CProjectile kGrenade(pShooter, kPos, CRC(0), eType, true, 0);
    CLoadSave::_bEnabled = true;
    kGrenade._kDir = kDirection;
    kGrenade._bThroughWindows = kGrenade._bBounce = kGrenade._bCharactersCollide = kGrenade._bExtendedEnvironmentCollide = 0;
    kGrenade._bEnvironmentCollide = bCollide;
    kGrenade._fGravity = -9.82f;
    kGrenade._fDetonation = 5.0f;
    pEntries[0] = kGrenade._kPos;
    int lCount = 1;
    const int lLast = nEntries - 1;  // the direction at the end comes behind the points
    while (lCount < lLast && kGrenade.Update(fFrequency)) {
        if (lCount == 1)
            kGrenade._bExtendedEnvironmentCollide = 1;
        pEntries[lCount++] = kGrenade._kPos;
    }
    if (lCount > 1 && (pEntries[lCount - 1] - kGrenade._kPos).GetLength() < 0.1f)
        pEntries[lCount - 1] = kGrenade._kPos;
    else if (lCount < lLast)
        pEntries[lCount++] = kGrenade._kPos;
    pEntries[lCount] = kGrenade._kDir;
    return lCount;
}

ZeroVector3 CProjectileManager::GetRelativeOffset(CCore *pShooter, TUISideOffset eOffset, CProjectile::TYPE eType,
        const ZeroVector3 &kDirection, bool bForceHigh, bool *pbHighToss) {
    if (pbHighToss)
        *pbHighToss = true;
    ZeroVector3 kOffset(0.0f, 0.0f, 0.0f);
    if (eType == CProjectile::PR_HANDGRENADE || eType == CProjectile::PR_SMOKEGRENADE) {
        TTriggerAnim eToss = TRIGGER_TOSS;
        if (eOffset == LEFT_SIDE_OFFSET) {
            eToss = TRIGGER_TOSS_LEFT;
        } else if (eOffset == RIGHT_SIDE_OFFSET) {
            eToss = TRIGGER_TOSS_RIGHT;
        } else if (kDirection.GetLengthSq() < 25.0f && !bForceHigh) {
            eToss = TRIGGER_TOSS_LOW;
            if (pbHighToss)
                *pbHighToss = false;
        }
        kOffset = pShooter->GetSoldier()->GetGrenadePos(eToss, true);
    } else if (eType == CProjectile::PR_M4GRENADE) {
        kOffset = pShooter->GetSoldier()->GetGrenadePos(TRIGGER_SHOOT_M203, pShooter->GetAISoldier()->IsKneeling());
    }
    return ZeroVector3(kOffset.z, kOffset.y, 0.0f - kOffset.x);
}

// The grenades have one mesh that is copied, the other projectiles name theirs
static const ZeroObject *GetMaster(CProjectile::TYPE eType) {
    if (eType == CProjectile::PR_HANDGRENADE)
        return CPropManager::Get()._pGrenadeMasterFrag;
    return eType == CProjectile::PR_SMOKEGRENADE ? CPropManager::Get()._pGrenadeMasterSmoke : nullptr;
}

CProjectile::CProjectile()
    : _lID(0), _eType(PR_UNDEFINED), _pOwner(nullptr), _pParent(nullptr), _pMesh(nullptr), _lFilterGroup(0),
      _pGrenadeBody(nullptr), _pGrenadePhantom(nullptr), _pEffect(nullptr), _kPos(0.0f, 0.0f, 0.0f), _kDir(0.0f, 0.0f, 0.0f),
      _kWantedTarget(0.0f, 0.0f, 0.0f), _kImpulse(0.0f, 0.0f, 0.0f), _kHitNormal(0.0f, 0.0f, 0.0f),
      _kAcceleration(0.0f, 0.0f, 0.0f), _bVirtual(0), _bThroughWindows(1), _bBounce(1), _bAlign(0), _bSmokeTrail(1),
      _bCharactersCollide(1), _bEnvironmentCollide(1), _bExtendedEnvironmentCollide(1), _bUseBigExplosion(0),
      _bSurviveDetonation(0), _bHasWantedTarget(0), _bFrozen(0), _bHasDetonated(0), _bKill(0), _fDistance(0.0f),
      _fGravity(-9.82f), _fDetonation(0.0f), _afRotations{}, _fDTError(0.0f), _pSource(nullptr), _pController(nullptr) {}

CProjectile::CProjectile(CCore *pOwner, const ZeroVector3 &kPos, CRC crcMesh, CProjectile::TYPE eType, bool bVirtual,
        int filterGroup)
    : _lID(0), _eType(eType), _pOwner(pOwner), _pParent(nullptr), _pMesh(nullptr), _lFilterGroup(filterGroup),
      _pGrenadeBody(nullptr), _pGrenadePhantom(nullptr), _pEffect(nullptr), _kPos(kPos), _kDir(0.0f, 0.0f, 0.0f),
      _kWantedTarget(0.0f, 0.0f, 0.0f), _kImpulse(0.0f, 0.0f, 0.0f), _kHitNormal(0.0f, 0.0f, 0.0f),
      _kAcceleration(0.0f, 0.0f, 0.0f), _bVirtual(bVirtual), _bThroughWindows(1), _bBounce(1), _bAlign(0), _bSmokeTrail(1),
      _bCharactersCollide(1), _bEnvironmentCollide(1), _bExtendedEnvironmentCollide(1), _bUseBigExplosion(0),
      _bSurviveDetonation(0), _bHasWantedTarget(0), _bFrozen(0), _bHasDetonated(0), _bKill(0), _fDistance(0.0f),
      _fGravity(-9.82f), _fDetonation(0.0f), _afRotations{}, _fDTError(0.0f), _pSource(nullptr), _pController(nullptr) {
    _crcMesh = crcMesh;
    if (!bVirtual)
        _lID = s_lID++;
    if (const ZeroObject *pMaster = GetMaster(eType)) {
        _pMesh = static_cast<ZeroObject *>(const_cast<ZeroObject *>(pMaster)->CreateClone());
        _pMesh->PostProcess(const_cast<ZeroObject *>(pMaster));
    } else {
        _pMesh = LoadMesh(nullptr, crcMesh, false);
    }
    // It does not hit the one who throws it
    if (pOwner && pOwner->_pActor) {
        const CSoldier *pSoldier = pOwner->GetSoldier();
        if (pSoldier && pSoldier->_pRagdoll)
            _lFilterGroup = pSoldier->_pRagdoll->_lFilterGroup;
        if (const CVehicle *pVehicle = pOwner->GetVehicle())
            _lFilterGroup = static_cast<int>(CHavokUtils::GetEntityFilterGroup(pVehicle->_pPhysicalVehicle->_pBody));
    }
    if (eType == PR_HANDGRENADE || eType == PR_SMOKEGRENADE)
        CreatePhantom();
    if (_pMesh) {
        _pMesh->SetHidden(false);
        CSceneManager::Get().AddSceneObject(_pMesh, 4);
    }
}

CProjectile::~CProjectile() {
    StopSound();
    Attach(nullptr);
    if (_pMesh) {
        CSceneManager::Get().RemoveObject(_pMesh);
        _pMesh->Release();
    }
    if (_pEffect)
        _pEffect->Release();
    if (_pGrenadeBody) {
        CHavokManager::Get().DetachBody(_pGrenadeBody);
        _pGrenadeBody->removeReference();
    }
    if (_pGrenadePhantom) {
        CHavokManager::Get().DetachPhantom(_pGrenadePhantom);
        _pGrenadePhantom->removeReference();
    }
}

void CProjectile::Attach(ZeroObject *pParent) {
    if (_pParent)
        _pParent->Release();
    _pParent = pParent;
    if (pParent)
        pParent->AddRef();
}

uint32_t CProjectile::HashState() const {
    uint32_t hash = _lID ^ static_cast<uint32_t>(_eType);
    for (const ZeroVector3 *p : {&_kPos, &_kDir, &_kImpulse})
        hash ^= std::bit_cast<uint32_t>(p->x) ^ std::bit_cast<uint32_t>(p->y) ^ std::bit_cast<uint32_t>(p->z);
    return hash;
}

void CProjectile::Detonate() {
    if (_bVirtual) {
        _fDetonation = 0.0f;
        _bHasDetonated = 1;
        return;
    }
    bool bExploded = true;
    CExplosion::FLAGS eFlags = CExplosion::FLAG_ALL;
    switch (_eType) {
        case PR_HANDGRENADE:
            if (const ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera) {
                // Away from who watches: with several players from the one whose man threw it, else from the thrower
                ZeroVector3 kFrom = pCamera->GetWorldPositionFast();
                if (player_view::Several()) {
                    const player_view::View *pView = player_view::Of(_pOwner);
                    kFrom = pView ? pView->cameraPos : _pOwner && _pOwner->_pActor ? _pOwner->_pActor->GetFeetPos() : _kPos;
                }
                ZeroVector3 kDirection = (_kPos - kFrom).GetNormalize();
                kDirection.y -= 1.0f;
                CExplosion::CreateExplosion(_kPos, CExplosion::TYPE_M67GRENADE, eFlags, _pOwner, kDirection.GetNormalize(), CRC(0), CRC(0));
            } else {
                bExploded = false;
            }
            break;
        case PR_SMOKEGRENADE:
            CreateSmoke();
            bExploded = false;
            break;
        case PR_M4GRENADE:
            CExplosion::CreateExplosion(_kPos, _kHitNormal.y > 0.8f ? CExplosion::TYPE_M203GRENADE : CExplosion::TYPE_M203GRENADE_AIR,
                    eFlags, _pOwner, -_kHitNormal, CRC(0), CRC(0));
            break;
        case PR_RPGGRENADE:
            CExplosion::CreateExplosion(_kPos, _kHitNormal.y > 0.8f ? CExplosion::TYPE_RPGGRENADE_GROUND : CExplosion::TYPE_RPGGRENADE,
                    eFlags, _pOwner, -_kHitNormal, CRC(0), CRC(0));
            break;
        case PR_T72SHELL:
        case PR_BMPSHELL:
            CExplosion::CreateExplosion(_kPos, CExplosion::TYPE_T72SHELL, eFlags, _pOwner, _kDir, CRC(0), CRC(0));
            break;
        case PR_BRADLEYSHELL:
            // Of a volley only the first shell is heard
            if (_pOwner && _pOwner->GetVehicle() && _pOwner->GetVehicle()->_pWeapons[0]->_CurShot)
                eFlags = static_cast<CExplosion::FLAGS>(~CExplosion::FLAG_PLAYSOUND);
            CExplosion::CreateExplosion(_kPos, CExplosion::TYPE_BRADLEYSHELL, eFlags, _pOwner, _kDir, CRC(0), CRC(0));
            break;
        case PR_MORTAR:
            CExplosion::CreateExplosion(_kPos, CExplosion::TYPE_MORTAR, eFlags, _pOwner, ZeroVector3(0.0f, 0.0f, 0.0f), CRC(0), CRC(0));
            break;
        default: bExploded = false;
    }
    _fDetonation = 0.0f;
    _bHasDetonated = 1;
    if (bExploded && _KillCubby.crc) {
        if (CAICell *pCell = CAICellmap::Get().FindCellByName(_KillCubby))
            CSpawnManager::Get().ExplosionNotify(pCell, _pOwner);
    }
}

bool CProjectile::IsDangerous() {
    switch (_eType) {
        case PR_HANDGRENADE:
        case PR_M4GRENADE:
        case PR_T72SHELL:
        case PR_MORTAR:
        case PR_BRADLEYSHELL:
        case PR_BMPSHELL: return true;
        case PR_RPGGRENADE: return !_pParent || _pParent->id != CRC("muzzle");  // not while it is in the launcher
        default: return false;
    }
}

void CProjectile::CalcPosition() {
    if (!_pOwner)
        return;
    const CHuman *pHuman = _pOwner->GetHuman();
    _kPos = pHuman->GetGrenadePos(TRIGGER_NONE, _pOwner->GetAISoldier()->IsKneeling()) * pHuman->_pCtGround->_WorldMtx;
}

void CProjectile::StopSound() {
    if (_bVirtual)
        return;
    if (_pController) {
        _pController->Stop(true);
        _pController->Release();
        _pController = nullptr;
    }
    if (_pSource)
        _pSource->Release();
    _pSource = nullptr;
    _crcSound = CRC(0);
}

void CProjectile::NewRotations(float speed) {
    for (float &fRotation : _afRotations) {
        const float f = (CRandomManager::Get().GetProjectileRand().GetRandFloat() - 0.5f) * speed;
        fRotation = f + f;
    }
}

void CProjectile::Fly(float dt) {
    _kPos += _kDir * dt;
    _kPos += _kImpulse;
    _kDir.y += _fGravity * 0.3f * dt;
    _kDir += _kAcceleration * dt;
    _kImpulse = ZeroVector3(0.0f, 0.0f, 0.0f);
}

void CProjectile::Splash(const ZeroVector3 &kPoint) {
    CParticleManager::Get().CreateEffect(CRC("bullet_hit_water_biggun"), kPoint);
    if (CSoundSource *pSource = CSoundEngine::Get().GetTemp3DSource(kPoint, SOUNDSOURCEPRIORITY_MEDIUM))
        pSource->Play(CRC(0x819a26ee));
}

// The way that leads into the wall goes back out in the next step; the speed along the wall stays
void CProjectile::Bounce(const ZeroVector3 &kPoint, const ZeroVector3 &kNormal, float fDepth) {
    const ZeroVector3 kOut = _kPos + kNormal * fDepth;
    _kPos = kPoint + kNormal * 0.001f;
    _kImpulse = kOut - _kPos;
    const ZeroVector3 kPush = kNormal * (0.0f - _kDir.Dot(kNormal));
    _kDir += kPush;
    _kDir.x *= 0.9f;
    _kDir.y *= kNormal.y > 0.5f ? 0.5f : 0.9f;
    _kDir.z *= 0.9f;
    NewRotations(5.0f);
    if (_kDir.GetLengthSq() < 0.010000001f) {
        _kDir = ZeroVector3(0.0f, 0.0f, 0.0f);
        _bFrozen = _bHasDetonated;
    }
    if (_bVirtual || kPush.GetLengthSq() <= 4.0f)
        return;
    CSoundSource *pSource = CSoundEngine::Get().GetTemp3DSource(kPoint, SOUNDSOURCEPRIORITY_LOW);
    if (!pSource)
        return;
    if (_eType != PR_ROCK) {
        pSource->Play(CRC(0xc41ad40));
    } else if (CSoundController *pController = pSource->PrepareControlled(CRC(0xcd6c3394))) {
        pController->SetParameter("force", 0.15f);
        pController->Play();
        pController->Release();
    }
}

void CProjectile::UpdateSound() {
    if (!_pSource)
        _pSource = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM);
    if (!_pSource)
        return;
    _pSource->SetLocalPosition(_kPos);
    _pSource->SetVelocity(_kDir);
    if (!_pController) {
        _pController = _pSource->PlayControlled(_crcSound);
        if (!_pController)
            StopSound();
    }
}

// The smoke of a rocket is laid in seven steps along its way
void CProjectile::UpdateManualEffect(float dt) {
    if (!_pEffect || !_pEffect->_bManualUpdate)
        return;
    ZeroVector3 kPlace = _pEffect->GetWorldPositionSlow();
    const ZeroVector3 kStep = (_kPos - kPlace) * 0.14285715f;
    for (int i = 0; i < 7; i++) {
        kPlace += kStep;
        _pEffect->SetLocalPosition(kPlace);
        _pEffect->Update(GetIdentityMatrix(), dt * 0.14285715f, i < 6);
    }
    _pEffect->UpdateWorldMatrix(true);
}

bool CProjectile::Update(float dt) {
    if (_bKill)
        return false;
    if (_pEffect && !_pEffect->_bManualUpdate) {  // a rocket's smoke moves along with UpdateManualEffect
        ZeroMatrix mEffect = GetIdentityMatrix();
        mEffect.posit___ = ZeroVector4(_kPos.x, _kPos.y, _kPos.z, 1.0f);
        _pEffect->SetLocalMatrix(mEffect);
        if (_eType == PR_SMOKEGRENADE)  // many clouds at once are thinner
            _pEffect->_fBirthRateFactor = std::clamp(3.0f / static_cast<float>(_nSmokeEffects), 0.25f, 1.0f);
        if (_pEffect->GetRefCount() == 1) {
            if (_eType == PR_SMOKEGRENADE)
                _nSmokeEffects--;
            _pEffect->Release();
            _pEffect = nullptr;
            StopSound();
        }
    }
    if (_bFrozen)
        return true;
    if (_fDetonation > 0.0f && (_fDetonation -= dt) <= 0.0f) {
        StopSound();
        Detonate();
        return _bSurviveDetonation;
    }
    const ZeroVector3 kFrom = _kPos;
    // In the room behind a window that a grenade clears
    bool bInCubby = false;
    if (!_pParent) {
        CAICell *pCell = CAICellmap::Get().GetCell(kFrom, nullptr, GRENADECUBBYHEIGHTTHRESH);
        if (pCell && pCell->_Flags & 0x100) {
            _KillCubby = pCell->GetName();
            bInCubby = true;
        }
    }
    if (!bInCubby) {
        if (_pGrenadeBody && _pMesh) {
            _pMesh->SetLocalMatrix(_pGrenadeBody->GetWorldMatrix());
            _pMesh->UpdateWorldMatrix(true);
            _kPos = _pGrenadeBody->getPosition().zero3();
            UpdateManualEffect(dt);
            return true;
        }
        if (_pParent) {
            _kPos = _pParent->GetWorldPositionFast();
            if (!_pMesh)
                return true;
            _pMesh->SetLocalMatrix(_pParent->_WorldMtx);
            _pMesh->UpdateWorldMatrix(true);
            _pMesh->SetHidden(_pParent->IsHiddenByAncestor());
            UpdateManualEffect(dt);
            return true;
        }
    }
    if (_pMesh)
        _pMesh->SetHidden(false);
    if (_kDir.GetLengthSq() == 0.0f)
        return true;
    if (_eType == PR_HANDGRENADE || _eType == PR_SMOKEGRENADE || _eType == PR_ROCK) {
        constexpr float fStep = 0.016666668f;
        _fDTError += std::min(dt, 1.0f);
        while (_fDTError > fStep) {
            Fly(fStep);
            _fDTError -= fStep;
        }
    } else {
        Fly(dt);
    }
    bool bHit = false;
    ZeroVector3 kPoint, kNormal;
    if (_pGrenadePhantom && _bExtendedEnvironmentCollide) {
        CGrenadeCollector kCollector;
        hkLinearCastInput kInput;
        kInput.m_to = hkVector4(_kPos.x, _kPos.y, _kPos.z);
        _pGrenadePhantom->setPositionAndLinearCast(hkVector4(kFrom.x, kFrom.y, kFrom.z), kInput, kCollector);
        if (kCollector.hasHit()) {
            kPoint = kFrom + (_kPos - kFrom) * kCollector.m_earlyOutDistance;
            if (CHavokUtils::GetShapeMaterial(kCollector.m_rootCollidableB->m_shape, kCollector.m_shapeKeyB) == HK_MATERIAL_EX_WATER
                    && !_bVirtual) {
                Splash(kPoint);
            } else {
                bHit = true;
                kNormal = kCollector.m_contact.m_separatingNormal.zero3();
                if (!_bVirtual && !bInCubby) {
                    // From here on a body rolls and bounces
                    _kPos = kFrom;
                    CreateGrenadeBody();
                }
            }
        }
        if (!bHit)
            _pGrenadePhantom->setTransform(hkTransform(hkRotation(), hkVector4(_kPos.x, _kPos.y, _kPos.z)));
    } else {
        CHavokUtils::CCastResult kResult(0xb);
        if (CHavokUtils::CastRay(kFrom, _kPos, kResult, HK_LAYER_RAYCAST_BULLET, _lFilterGroup)) {
            if (kResult._eMaterial == HK_MATERIAL_EX_WATER && !_bVirtual) {
                Splash(kResult._kPoint);
            } else {
                bHit = true;
                kPoint = kResult._kPoint;
                kNormal = kResult._kNormal;
            }
        }
    }
    if (bHit) {
        _kHitNormal = kNormal;
        if (_bVirtual)
            _kDir = kNormal;
        if (!_bBounce) {
            _kPos = kPoint - _kDir.GetNormalize() * 0.02f;
            if (!_bHasDetonated) {
                StopSound();
                Detonate();
                return _bSurviveDetonation;
            }
        } else if (const float fDepth = (_kPos - kFrom).Dot(kNormal); fDepth <= 0.0f) {
            Bounce(kPoint, kNormal, 0.0f - fDepth);
        }
    }
    if (!_bVirtual) {
        for (float &fRotation : _afRotations)
            fRotation *= 1.0f - dt * 0.1f;
    }
    _fDistance += (kFrom - _kPos).GetLength();
    if (!_pMesh)
        return true;
    const ZeroVector4 kPlace(_kPos.x, _kPos.y, _kPos.z, 1.0f);
    if (_bAlign) {
        _pMesh->SetLocalMatrix(DirectionMatrix(ZeroVector4(_kDir.x, _kDir.y, _kDir.z, 1.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f), kPlace));
    } else {
        ZeroMatrix mMesh = _pMesh->_LocalMtx;
        if (!_bVirtual)
            mMesh = mMesh * RollMatrix(_afRotations[0] * dt) * YawMatrix(_afRotations[1] * dt) * PitchMatrix(_afRotations[2] * dt);
        mMesh.posit___ = kPlace;
        _pMesh->SetLocalMatrix(mMesh);
    }
    _pMesh->UpdateWorldMatrix(true);
    if (!_bVirtual && _crcSound.crc)
        UpdateSound();
    UpdateManualEffect(dt);
    return true;
}

void CProjectile::CreateGrenadeBody() {
    hkMassProperties kMass;
    hkInertiaTensorComputer::computeSphereVolumeMassProperties(0.07f, 1.0f, kMass);
    hkCapsuleShape *pShape = new hkCapsuleShape(hkVector4(0.0f, -0.035f, 0.0f), hkVector4(0.0f, 0.035f, 0.0f), 0.07f);
    CHavokUtils::SetShapeMaterial(pShape, _eType == PR_ROCK ? HK_MATERIAL_HARD_DARK : HK_MATERIAL_METAL);
    hkRigidBodyCinfo kInfo;
    kInfo.m_shape = pShape;
    kInfo.m_position = hkVector4(_kPos.x, _kPos.y, _kPos.z);
    kInfo.m_mass = 1.0f;
    kInfo.m_friction = 0.3f;
    kInfo.m_restitution = 0.92f;
    kInfo.m_linearDamping = 0.1f;
    kInfo.m_angularDamping = 0.99999f;
    kInfo.m_inertiaTensor = kMass.m_inertiaTensor;
    kInfo.m_motionType = static_cast<hkMotion::MotionType>(2);
    kInfo.m_collisionFilterInfo = CHavokUtils::CalcFilterInfo(static_cast<HK_LAYER>(9), _lFilterGroup);
    _pGrenadeBody = new CHavokBody(kInfo, true);
    pShape->removeReference();
    const ZeroVector3 kVelocity = _kDir * 0.6f;
    _pGrenadeBody->setLinearVelocity(hkVector4(kVelocity.x, kVelocity.y, kVelocity.z));
    CHavokManager::Get().AttachBody(_pGrenadeBody, true);
}

void CProjectile::CreatePhantom() {
    CGrenadeShape *pShape = new CGrenadeShape(0.06f);
    CHavokUtils::SetShapeMaterial(pShape, _eType == PR_ROCK ? HK_MATERIAL_HARD_DARK : HK_MATERIAL_METAL);
    _pGrenadePhantom = new hkSimpleShapePhantom(pShape, hkTransform(hkRotation(), hkVector4(_kPos.x, _kPos.y, _kPos.z)),
            CHavokUtils::CalcFilterInfo(static_cast<HK_LAYER>(9), _lFilterGroup));
    pShape->removeReference();
    CHavokManager::Get().AttachPhantom(_pGrenadePhantom);
}

void CProjectile::CreateSmoke() {
    const CRC crcEffect = CProjectileManager::Get()._crcSmokeParticles;
    if (!crcEffect.crc)
        return;
    if (_pEffect)
        _pEffect->Release();
    _pEffect = CParticleManager::Get().CreatePhysicalEffect(crcEffect, _kPos);
    if (_pEffect) {
        _pEffect->AddRef();
        _pEffect->EnableEnvironmentCollisions(EC_FULL);
        _pEffect->EnableParticleCollisions(0.0f);
        _pEffect->EnableWinds(0.75f);
    }
    _crcSound = CRC("Weapons::wpn_smoke_grenade");
    _nSmokeEffects++;
    UpdateSound();
}

void CProjectile::CreateSmokeTrail(ZeroObject *pMesh) {
    if (_pEffect || (_eType != PR_RPGGRENADE && _eType != PR_MORTAR))
        return;
    const CProjectileManager &kManager = CProjectileManager::Get();
    const bool bTrail = _eType == PR_RPGGRENADE;
    _pEffect = CParticleManager::Get().CreateEffect(bTrail ? kManager._crcSmokeTrailParticles : kManager._crcMortarBlast, _kPos);
    if (!_pEffect)
        return;
    _pEffect->AddRef();
    _pEffect->EnableWinds(0.25f);
    if (bTrail)
        _pEffect->_bManualUpdate = true;
    else
        _pEffect->SetLocalPosition(_kPos);
}

void CProjectile::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pOwner);
    } else if (pass == LSP_LINK_LOAD) {
        _pOwner = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
    } else if (pass == LSP_SAVE) {
        pStream->WriteI32(static_cast<int>(_lID));
        pStream->WriteI32(_eType);
        pStream->WriteCRC(_crcMesh);
        pStream->WriteCRC(_KillCubby);
        for (const ZeroVector3 *p : {&_kPos, &_kDir, &_kWantedTarget, &_kImpulse, &_kHitNormal, &_kAcceleration})
            pStream->WriteVector3(*p);
        pStream->WriteI32(_lFilterGroup);
        for (const bool b : {bool(_bVirtual), bool(_bThroughWindows), bool(_bBounce), bool(_bAlign), bool(_bSmokeTrail),
                     bool(_bCharactersCollide), bool(_bEnvironmentCollide), bool(_bExtendedEnvironmentCollide),
                     bool(_bUseBigExplosion), bool(_bSurviveDetonation), bool(_bHasWantedTarget), bool(_bFrozen),
                     bool(_bHasDetonated)})
            pStream->WriteBit(b);
        pStream->WriteCRC(_crcSound);
        for (const float f : {_fDistance, _fGravity, _fDetonation, _afRotations[0], _afRotations[1], _afRotations[2]})
            pStream->WriteF32(f);
        pStream->WriteBit(_pGrenadeBody != nullptr);
        if (_pGrenadeBody) {
            pStream->WriteVector3(_pGrenadeBody->getLinearVelocity().zero3());
            pStream->WriteMatrix(_pGrenadeBody->GetWorldMatrix());
        }
    } else if (pass == LSP_LOAD) {
        _lID = static_cast<unsigned int>(pStream->ReadI32());
        _eType = static_cast<TYPE>(pStream->ReadI32());
        _crcMesh = pStream->ReadCRC();
        _KillCubby = pStream->ReadCRC();
        const ZeroObject *pMaster = GetMaster(_eType);
        _pMesh = pMaster ? const_cast<ZeroObject *>(pMaster)->Duplicate() : LoadMesh(nullptr, _crcMesh, false);
        if (_pMesh) {
            _pMesh->SetHidden(false);
            CSceneManager::Get().AddSceneObject(_pMesh, 0);
        }
        for (ZeroVector3 *p : {&_kPos, &_kDir, &_kWantedTarget, &_kImpulse, &_kHitNormal, &_kAcceleration})
            *p = pStream->ReadVector3();
        _lFilterGroup = pStream->ReadI32();
        _bVirtual = pStream->ReadBit();
        _bThroughWindows = pStream->ReadBit();
        _bBounce = pStream->ReadBit();
        _bAlign = pStream->ReadBit();
        _bSmokeTrail = pStream->ReadBit();
        _bCharactersCollide = pStream->ReadBit();
        _bEnvironmentCollide = pStream->ReadBit();
        _bExtendedEnvironmentCollide = pStream->ReadBit();
        _bUseBigExplosion = pStream->ReadBit();
        _bSurviveDetonation = pStream->ReadBit();
        _bHasWantedTarget = pStream->ReadBit();
        _bFrozen = pStream->ReadBit();
        _bHasDetonated = pStream->ReadBit();
        _crcSound = pStream->ReadCRC();
        for (float *p : {&_fDistance, &_fGravity, &_fDetonation, &_afRotations[0], &_afRotations[1], &_afRotations[2]})
            *p = pStream->ReadF32();
        if (pStream->ReadBit()) {
            CreateGrenadeBody();
            const ZeroVector3 kVelocity = pStream->ReadVector3();
            _pGrenadeBody->setLinearVelocity(hkVector4(kVelocity.x, kVelocity.y, kVelocity.z));
            _pGrenadeBody->setTransform(convert(pStream->ReadMatrix()));
        }
        if (_eType == PR_HANDGRENADE || _eType == PR_SMOKEGRENADE)
            CreatePhantom();
    }
}

void CProjectileManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_PtrList(_kProjectiles, pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteI32(CProjectile::_nSmokeEffects);
    else if (pass == LSP_LOAD)
        CProjectile::_nSmokeEffects = pStream->ReadI32();
}

void CProjectileManager::Cleanup() {
    for (auto it = _kProjectiles.GetHead(); it; it++)
        (*it)->Release();
    _kProjectiles.RemoveAll();
    CProjectile::_nSmokeEffects = 0;
}

int CProjectile::GetSmokeEffectCount() {
    return _nSmokeEffects;  // inlined
}

const ZeroVector3 &CProjectile::GetPos() const {
    return _kPos;  // inlined
}

CCore *CProjectile::GetOwner() const {
    return _pOwner;  // inlined
}

void CProjectile::SetSound(CRC value) {
    _crcSound = value;  // inlined
}

void CProjectile::SetDirection(const ZeroVector3 &value) {
    _kDir = value;  // inlined
}

void CProjectile::SetWantedTarget(const ZeroVector3 &value) {
    _kWantedTarget = value;  // inlined
}

void CProjectile::SetRotation(float speed) {
    NewRotations(speed);  // inlined
}

void CProjectile::SetDetonation(float value) {
    _fDetonation = value;  // inlined
}

void CProjectile::SetGravity(float value) {
    _fGravity = value;  // inlined
}

void CProjectile::SetBounce(bool value) {
    _bBounce = value;  // inlined
}

void CProjectile::SetSurviveDetonation(bool value) {
    _bSurviveDetonation = value;  // inlined
}

void CProjectile::SetExtendedEnvironmentCollide(bool value) {
    _bExtendedEnvironmentCollide = value;  // inlined
}

void CProjectile::SetEnvironmentCollide(bool value) {
    _bEnvironmentCollide = value;  // inlined
}

void CProjectile::SetCharactersCollide(bool value) {
    _bCharactersCollide = value;  // inlined
}

void CProjectile::SetThroughWindows(bool value) {
    _bThroughWindows = value;  // inlined
}

void CProjectile::SetAlign(bool value) {
    _bAlign = value;  // inlined
}

void CProjectile::SetSmokeTrail(bool value) {
    _bSmokeTrail = value;  // inlined
}

void CProjectile::SetAcceleration(const ZeroVector3 &value) {
    _kAcceleration = value;  // inlined
}

bool CProjectile::IsAttached() {
    return _pParent != nullptr;  // inlined
}

ZeroObject *CProjectile::GetParent() {
    return _pParent;  // inlined
}

CProjectile::TYPE CProjectile::GetType() {
    return _eType;  // inlined
}

ZeroVector3 CProjectile::GetDirection() const {
    return _kDir;  // inlined
}

ZeroVector3 CProjectile::GetWantedTarget() {
    return _kWantedTarget;  // inlined
}

void CProjectile::SetHidden(bool bHidden) {
    // inlined
    if (_pMesh)
        _pMesh->SetHidden(bHidden);
}

bool CProjectile::HasDetonated() {
    return _bHasDetonated != 0;  // inlined
}

float CProjectile::GetDetonation() {
    return _fDetonation;  // inlined
}

unsigned int CProjectile::GetID() const {
    return _lID;  // inlined
}

ZeroObject *CProjectile::GetMesh() {
    return _pMesh;  // inlined
}

void CProjectile::SetKillCubby(const CRC &value) {
    _KillCubby = value;  // inlined
}

bool CProjectile::IsFrozen() const {
    return _bFrozen != 0;  // inlined
}

void CProjectile::Kill() {
    _bKill = 1;  // inlined
}

void CProjectileManager::Render(ZeroCamera *pCamera) {}

void CProjectileManager::DebugRender(ZeroCamera *pCamera) {}

ZeroList<CProjectile *> &CProjectileManager::GetProjectileList() {
    return _kProjectiles;  // inlined
}

CLoadSave *CProjectile::LoadSaveCreateInstance() {
    return new CProjectile;
}

int CProjectile::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CProjectile::GetDebugName() const {
    UNPORTED_RETURN("CProjectile::GetDebugName", const char *);  // a name for the log of savepoints
}

}  // namespace fswth
