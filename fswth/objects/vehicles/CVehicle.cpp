#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamPlayer.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicleEffects.h"
#include "fswth/objects/vehicles/CVehicleForecast.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace fswth {

[[maybe_unused]] static const float TREAD_SCROLL_MULTIPLIER = 1.0f;
float CVehicle::CANNON_SHOT_TIME = -100.0f;
float CVehicle::SMOKE_SHOT_TIME = -100.0f;
float CVehicle::AIM_DELTA = 0.1f;
static float fDistort = 15.0f;
[[maybe_unused]] static CObjectFactoryT<CVehicle,WLDVehicle,CVehicle> g_CVehicle("vehicle");
const ZeroRttiInfo CVehicle::rtti("CVehicle");

// An angle within one turn
static float WrapAngle(float fAngle) {
    return fAngle - std::floor(fAngle * 0.15915494f) * 6.2831855f;
}

static CAISoldier *SoldierOf(CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

// inlined
CVehicleWheel::CVehicleWheel() : _pZeroObject(nullptr), _pParticles(nullptr), _iExtraWheel(-1) {
}

CVehicleWheel::~CVehicleWheel() {
    if (_pParticles)
        _pParticles->Release();
    if (_pZeroObject)
        _pZeroObject->Release();
}

// The members that Init sets are given their values here too
CVehicle::CVehicle()
        : _pSwappedMesh(nullptr), _eVehicleState(VEHICLE_STATE_IDLE), _bDetected(0), _bForceCellUpdate(0),
          _bForceWheelUpdate(1), _bFireReq(0), _bInvincible(0), _bControllable(0), _bAimingFront(1), _bLockedFront(1),
          _bAttached(0), _pAIVehicle(nullptr), _pPhysicalVehicle(nullptr), _pTurret(nullptr), _pCannon(nullptr),
          _pMachineGun(nullptr), _pSmokeLauncher(nullptr), _CurTurretHorizAngle(0.0f), _ReqTurretHorizAngle(0.0f),
          _CurTurretVertAngle(0.0f), _ReqTurretVertAngle(0.0f), _FireTarget(0.0f, 0.0f, 0.0f), _ROFDelay(0.0f),
          _fTurretHorizSpeed(0.0f), _fTurretVertSpeed(0.0f), _pTurretSound(nullptr), _fTimeAiming(0.0f), _pWeapons{},
          _pInventory(nullptr), _BulletTime(0.0f), _numGrenadeExplosions(0), _numArtilleryExplosions(0),
          _ArtilleryToKill(1), _ArtilleryToDisable(1), _numBulletHits(0), _lastVolleyHit(-1),
          _fCannonShotTime(-1000.0f), _fSmokeShotTime(-1000.0f), _maxPassengers(6), _fHorizAngleVel(0.0f),
          _fVertAngleVel(0.0f) {
    _pEffects = new CVehicleEffects(this);
    _pForecast = new CVehicleForecast(this);
}

CVehicle::~CVehicle() {
    if (_pTurretSound) {
        _pTurretSound->Stop(false);
        _pTurretSound->Release();
        _pTurretSound = nullptr;
    }
    _wheelList.DeleteAll();
    delete _pForecast;
    delete _pEffects;
    _pEffects = nullptr;  // (a path that the car is still on ends below and would write to it, as the original does)
    delete _pAIVehicle;
    delete _pPhysicalVehicle;
    delete _pInventory;  // (the weapons are parts of the model)
    _passengerList.RemoveAll();
}

void CVehicle::Init() {
    _eVehicleState = VEHICLE_STATE_IDLE;
    _CurTurretVertAngle = _ReqTurretVertAngle = _CurTurretHorizAngle = _ReqTurretHorizAngle = 0.0f;
    _ROFDelay = 0.0f;
    _fTurretHorizSpeed = _fTurretVertSpeed = 0.0f;
    _pTurretSound = nullptr;
    _fTimeAiming = 0.0f;
    _BulletTime = 0.0f;
    _bDetected = 0;
    _bLockedFront = 1;
    _bAimingFront = 1;
    _bControllable = 0;
    _bInvincible = 0;
    _bFireReq = 0;
    _numGrenadeExplosions = _numArtilleryExplosions = _numBulletHits = 0;
    _lastVolleyHit = -1;
    _maxPassengers = 6;
    _passengerList.RemoveAll();
    _fHorizAngleVel = _fVertAngleVel = 0.0f;
    _fCannonShotTime = _fSmokeShotTime = -1000.0f;
    _bForceCellUpdate = 0;
    _bForceWheelUpdate = 1;
}

void CVehicle::LoadWeaponTimes() {
    ZeroFile file("tanks.ini", "rb");
    if (!file)
        return;
    if (!file.ReadSectionToken("[SmokeLauncher]", "CANNON_SHOT_TIME", " = %f", &CANNON_SHOT_TIME))
        CANNON_SHOT_TIME = 2.0f;
    if (!file.ReadSectionToken("[SmokeLauncher]", "SMOKE_SHOT_TIME", " = %f", &SMOKE_SHOT_TIME))
        SMOKE_SHOT_TIME = 5.0f;
    if (!file.ReadSectionToken("[SmokeLauncher]", "AIM_DELTA", " = %f", &AIM_DELTA))
        AIM_DELTA = 0.1f;
}

ZeroVector3 CVehicle::GetCurrPosition() const {
    const ZeroVector4 kPos = _pPhysicalVehicle ? _pPhysicalVehicle->GetBodyMatrix().posit___ : _WorldMtx.posit___;
    return ZeroVector3(kPos.x, kPos.y, kPos.z);
}

void CVehicle::SetCurrPosition(const ZeroVector3 &pos) {
    ZeroMatrix m = _pPhysicalVehicle->GetBodyMatrix();
    m.posit___ = ZeroVector4(pos.x, pos.y, pos.z, 1.0f);
    _pPhysicalVehicle->SetBodyMatrix(m);
}

// A turret at rest is asked to turn with a car that drives
void CVehicle::SyncTurret() {
    if (_pTurret && !_bLockedFront &&
            (_CurTurretHorizAngle != _ReqTurretHorizAngle || _CurTurretVertAngle != _ReqTurretVertAngle))
        return;
    if (_pPhysicalVehicle->GetLinearVelocityKMH().GetLength() <= 0.03f)
        return;
    const ZeroVector3 kFront = ZeroVector3(_WorldMtx.front___.x, _WorldMtx.front___.y, _WorldMtx.front___.z).GetNormalizeXZ();
    _ReqTurretHorizAngle = WrapAngle(-Zero_atan2(kFront.z, kFront.x));
}

ZeroID CVehicle::GetAIEntityID() {
    return _pAIVehicle->GetID();
}

void CVehicle::SetAIVehicle(CAIVehicle *pAIVehicle) {
    _pAIVehicle = pAIVehicle;
    if (_pTurret)
        pAIVehicle->_CurFOVDot = -1.5f;
}

bool CVehicle::ApplyDamage(const DAMAGE eDamage, const int lDamage, const DAMAGE_SCORE_TYPE eDamageScoreType,
        CCore *pSourceCore) {
    return ApplyDamage(eDamage, lDamage, ZeroVector3(_WorldMtx.posit___.x, _WorldMtx.posit___.y, _WorldMtx.posit___.z),
            eDamageScoreType, pSourceCore);
}

bool CVehicle::ApplyDamage(const DAMAGE eDamage, const int lDamage, const ZeroVector3 &kPosition,
        const DAMAGE_SCORE_TYPE eDamageScoreType, CCore *pSourceCore) {
    if (!g_AIAllowDeath || _bInvincible)
        return false;
    CFactionManager &kFactions = CFactionManager::Get();
    CFaction *pPlayers = kFactions.GetFaction(kFactions._crcSinglePlayerFaction);
    if (!pPlayers)
        pPlayers = kFactions.GetFaction(CRC("FirstFaction"));
    CFaction *pMine = kFactions.GetFaction(_pAIVehicle ? _pAIVehicle->_pCore->_cFaction : CRC());
    if (pMine == pPlayers && _bControllable && g_bNoUSDamage)
        return false;
    return CGameObject::ApplyDamage(eDamage, lDamage, kPosition, eDamageScoreType, pSourceCore);
}

void CVehicle::TankInit() {
    _pCannon = static_cast<ZeroObject *>(_pTurret->Find(CRC("Cannon")));
    const char *pszCannon = "BRADLEY_CANNON";
    if (!_pCannon) {
        _pCannon = static_cast<ZeroObject *>(_pTurret->Find(CRC("BMP_Cannon")));
        pszCannon = "BMP_CANNON";
    }
    if (_pCannon)
        _pWeapons[WEAPON_CANNON] = CWeapon::CreateVehicleWeapon(CRC(pszCannon), this);
    _pWeapons[WEAPON_MACHINEGUN] = CWeapon::CreateVehicleWeapon(CRC("BRADLEY_MACHINEGUN"), this);
    _pWeapons[WEAPON_SMOKE] = CWeapon::CreateVehicleWeapon(CRC("SMOKE_LAUNCHER"), this);
    _pMachineGun = static_cast<ZeroObject *>(_pTurret->Find(CRC("MachineGun")));
    _pSmokeLauncher = static_cast<ZeroObject *>(_pTurret->Find(CRC("smoke_dischargers")));
    _pInventory = new CInventory;
    for (const AMMO_TYPE eType : {AMMO_BRADLEY_SHELLS, AMMO_BMP_SHELLS, AMMO_MOUNTED_BULLETS})
        _pInventory->_Count[eType] = std::min(_pInventory->_Count[eType] + 1000, 99);
    for (int i = 0; i < 3; i++)
        if (_pWeapons[i])
            _pWeapons[i]->_pInventory = _pInventory;
    _ArtilleryToKill = 3;
    _ArtilleryToDisable = 2;
    if (_pDynamicCell)
        _pDynamicCell->MakeWeak();
}

void CVehicle::InitInstance(const WLDVehicle *pDesc) {
    CProp::InitInstance(pDesc, true);
    Init();
    AddRef();
    CSceneManager::Get().RemoveObject(this);
    _bControllable = pDesc->controllable;
    auto *pData = new CPhysicalVehicleData(pDesc->physicalVehicle);
    SetupWheels(pData);
    pData->_halfExtents = GetChild()->_LocalMtx.size;
    _pPhysicalVehicle = new CPhysicalVehicle(this);
    _pPhysicalVehicle->Create(pData, _pRigidBody);
    CPropManager::Get().AddVehicle(this);
    CSceneManager::Get().AddSceneObject(this, 6);
    Release();

    _fTurretHorizSpeed = pDesc->turretSpeed;
    _fTurretVertSpeed = pDesc->turretSpeed * 0.33333334f;
    _pTurret = CSceneManager::Get().FindByCRC(CRC("Turret"), this);
    _ArtilleryToKill = 1;
    _ArtilleryToDisable = 1;
    _pCannon = nullptr;
    _pMachineGun = nullptr;
    if (_pTurret) {
        TankInit();
    } else {
        _pTurret = static_cast<ZeroObject *>(Find(CRC("Humvee_Hatch")));
        _fTurretHorizSpeed *= 4.0f;
        _fTurretVertSpeed *= 4.0f;
    }
    // The original's own mix-up: the way the turret looks becomes its height
    float fX = 0.0f, fZ = 0.0f;
    if (_pTurret) {
        const ZeroMatrix &m = _pTurret->GetWorldMatrixSlow();
        fX = m.front___.x;
        fZ = m.front___.z;
    }
    _ReqTurretVertAngle = 0.0f;
    _CurTurretHorizAngle = 0.0f;
    _CurTurretVertAngle = WrapAngle(-Zero_atan2(fZ, fX));

    if (pDesc->weapon.crc)
        _pMountedWeapon = CMountedWeapon::CreateMountedWeapon(pDesc->weapon);
    if (_pMountedWeapon)
        if (ZeroBaseNode *pNode = Find(CRC("gun_position")))
            _pMountedWeapon->Attach(pNode);
    _pPhysicalVehicle->Pin();
    _bAttached = Find(CRC("Gun_body")) && Find(CRC("truck_gunner_locator"));
    _pEffects->Init();
    _pForecast->Init();
    UpdateWorldMatrix(true);
    _fHorizAngleVel = 0.0f;
    _fVertAngleVel = 0.0f;
}

bool CVehicle::IsFiring() {
    return _pAIVehicle->GetVehicleFireActionPtr() != nullptr;
}

bool CVehicle::IsNearDoneAiming() {
    return !_pTurret || _bLockedFront ||
            (std::fabs(_CurTurretHorizAngle - _ReqTurretHorizAngle) < AIM_DELTA &&
                    std::fabs(_CurTurretVertAngle - _ReqTurretVertAngle) < AIM_DELTA);
}

bool CVehicle::IsAiming() {
    return _pTurret && !_bLockedFront &&
            (_CurTurretHorizAngle != _ReqTurretHorizAngle || _CurTurretVertAngle != _ReqTurretVertAngle);
}

void CVehicle::Aim(ZeroVector3 &reqAimVec) {
    _ReqTurretHorizAngle = Zero_atan2(-reqAimVec.z, reqAimVec.x);
    const float fAngle = Zero_acos(std::clamp(reqAimVec.Dot(reqAimVec.GetNormalizeXZ()), -1.0f, 1.0f));
    _ReqTurretVertAngle = reqAimVec.y < 0.0f ? 0.0f - fAngle : fAngle;
    _bAimingFront = 0;
    if (_bLockedFront) {
        _bLockedFront = 0;
        const ZeroVector3 kAngles = GetFrontAnglesForTurret();
        _CurTurretHorizAngle = kAngles.x;
        _CurTurretVertAngle = kAngles.z;
    }
}

ZeroVector3 CVehicle::GetFrontAnglesForTurret() {
    return GetWorldMatrixSlow().CalcYawPitchRollAngles();
}

void CVehicle::AimFront() {
    const ZeroVector3 kAngles = GetFrontAnglesForTurret();
    _ReqTurretHorizAngle = kAngles.x;
    _ReqTurretVertAngle = kAngles.z;
    _bAimingFront = 1;
}

void CVehicle::CancelFire() {
    _bFireReq = 0;
    for (CWeapon *pWeapon : _pWeapons)
        if (pWeapon)
            pWeapon->EndBurst();
}

void CVehicle::Fire(EVehicleWeapons WEAPON_TYPE, ZeroVector3 &target, CAIActor *pTarget) {
    _bFireReq = 1;
    _FireTarget = target;
    CWeapon *pWeapon = _pWeapons[WEAPON_TYPE];
    if (pWeapon && !pWeapon->IsProjectileWeapon()) {
        pWeapon->_FiringMode = FIRING_SUPPRESSION;
        pWeapon->FireGun(target, pTarget ? pTarget->_pCore : nullptr, _pEffects->GetSoundSource());
    } else if (pWeapon) {
        CCore *pCore = _pAIVehicle->_pCore;
        pWeapon->_FiringMode = FIRING_PROJECTILE;
        if (pWeapon->_Ammo[AMMO_PROJECTILES] == 0) {
            CProjectile *projectile = pWeapon->CreateProjectile(pCore, 0);
            pWeapon->LoadProjectile(projectile);
            projectile->Release();
            // The car is pushed back
            const ZeroVector3 kMuzzle = pWeapon->GetMuzzlePos();
            const ZeroVector3 kBack = (kMuzzle - _FireTarget).GetNormalize().GetScale(2500.0f);
            _pPhysicalVehicle->_pBody->applyPointImpulse(hkVector4(kBack), hkVector4(kMuzzle));
        }
        if (pWeapon->_Type == WEAPON_BRADLEY_CANNON)
            CBulletManager::Get().DistortBullet(pWeapon->GetMuzzlePos(), target, fDistort);
        if (pWeapon->_CurShot == 0) {
            if (WEAPON_TYPE == WEAPON_CANNON)
                _fCannonShotTime = ZeroTime::GetSimTime().GetTime();
            else if (WEAPON_TYPE == WEAPON_SMOKE)
                _fSmokeShotTime = ZeroTime::GetSimTime().GetTime();
        }
        pWeapon->FireProjectile(pCore, target);
    }
    CAISoldier *pSoldier = pTarget ? pTarget->GetSoldierPtr() : nullptr;
    if (pSoldier && (pTarget->_RulesHelper._Flags >> 4 & 1)) {
        pSoldier->SetDamageState(CRulesManager::Get().ChooseWound(pSoldier, nullptr), _pAIVehicle->_pCore, false,
                DAMAGE_ST_TANKSHELL);
        pSoldier->_pSoldier->BulletHit(_pWeapons[WEAPON_TYPE]->GetMuzzlePos(), target);
    }
}

void CVehicle::UpdateAiming(float dt) {
    if (!_pTurret || _bLockedFront)
        return;
    ZeroMatrix kParent = static_cast<ZeroObject *>(_pTurret->GetParent())->GetWorldMatrixSlow();
    kParent.posit___ = ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f);
    const ZeroMatrix kInverse = kParent.GetInverse();
    // The turret keeps its direction in the world
    auto Place = [](ZeroObject *pObject, ZeroMatrix m) {
        m.posit___ = ZeroVector4(pObject->_LocalMtx.posit___.x, pObject->_LocalMtx.posit___.y,
                pObject->_LocalMtx.posit___.z, 1.0f);
        pObject->SetLocalMatrix(m);
    };
    Place(_pTurret, kInverse * YawMatrix(_CurTurretHorizAngle));
    UpdateWorldMatrix(true);
    if (_bAimingFront)
        AimFront();
    if (IsAiming()) {
        const float fHoriz = SubtractAngles(_CurTurretHorizAngle, _ReqTurretHorizAngle);
        const float fVert = SubtractAngles(_CurTurretVertAngle, _ReqTurretVertAngle);
        const float fStepHoriz = dt * _fTurretHorizSpeed, fStepVert = _fTurretVertSpeed * dt;
        if (fStepHoriz > std::fabs(fHoriz)) {
            _CurTurretHorizAngle = _ReqTurretHorizAngle;
            if (_bAimingFront) {
                _bAimingFront = 0;
                _bLockedFront = 1;
            }
        } else if (_CurTurretVertAngle != 0.0f && std::fabs(fHoriz) > AIM_DELTA) {
            // Down to the level first
            if (fStepVert > std::fabs(_CurTurretVertAngle))
                _CurTurretVertAngle = 0.0f;
            else
                _CurTurretVertAngle += (_CurTurretVertAngle > 0.0f ? 0.0f - _fTurretVertSpeed : _fTurretVertSpeed) * dt;
        } else {
            _CurTurretHorizAngle += (fHoriz < 0.0f ? _fTurretHorizSpeed : 0.0f - _fTurretHorizSpeed) * dt;
        }
        if (std::fabs(fHoriz) < AIM_DELTA) {
            if (fStepVert > std::fabs(fVert))
                _CurTurretVertAngle = _ReqTurretVertAngle;
            else
                _CurTurretVertAngle += (fVert < 0.0f ? _fTurretVertSpeed : 0.0f - _fTurretVertSpeed) * dt;
        }
        Place(_pTurret, kInverse * YawMatrix(_CurTurretHorizAngle));
        if (_pCannon)
            Place(_pCannon, PitchMatrix(_CurTurretVertAngle));
        if (_pMachineGun)
            Place(_pMachineGun, PitchMatrix(_CurTurretVertAngle));
        UpdateWorldMatrix(true);
        const bool bStopSound = _bLockedFront || (std::fabs(fHoriz) <= 0.02f && std::fabs(fVert) <= 0.02f);
        if (!bStopSound && !_pTurretSound)
            if (CSoundSource *pSource = _pEffects->GetSoundSource())
                _pTurretSound = pSource->PlayControlled(CRC("vehicles::tank_turretstart"));
        _fTimeAiming += dt;
        if (!bStopSound)
            return;
    } else {
        if (!_pAIVehicle->GetVehicleFireActionPtr())
            _ReqTurretVertAngle = 0.0f;
        if (IsMoving() && !_pAIVehicle->GetVehicleFireActionPtr())
            AimFront();
    }
    if (_pTurretSound) {
        _pTurretSound->Stop(false);
        _pTurretSound->Release();
        _pTurretSound = nullptr;
        if (_fTimeAiming > 0.35f)
            if (CSoundSource *pSource = _pEffects->GetSoundSource())
                pSource->Play(CRC("vehicles::tank_turretstop"));
    }
    _fTimeAiming = 0.0f;
}

void CVehicle::UpdateFiring(float dt) {
    _ROFDelay = std::max(_ROFDelay - dt, 0.0f);
    if (!_bFireReq)
        return;
    if (!IsNearDoneAiming()) {
        for (CWeapon *pWeapon : _pWeapons)
            if (pWeapon)
                pWeapon->EndBurst();
    } else if (_ROFDelay <= 0.0f) {
        for (CWeapon *pWeapon : _pWeapons)
            if (pWeapon)
                pWeapon->Update(dt);
    }
}

void CVehicle::SetHidden(bool bHidden) {
    const bool bWasHidden = IsHidden();
    auto Script = [this]() -> CVehicleScript * {
        CCore *pCore = CSpawnManager::Get().GetCore(id);
        // (for a core of another kind the original would have no script)
        return pCore && pCore->_eType == CCore::CT_VEHICLE ? static_cast<CVehicleScript *>(pCore->_pScript) : nullptr;
    };
    if (bWasHidden && !bHidden) {
        CProp::SetHidden(bHidden);
        _pAIVehicle->_bActive = 1;
        if (CVehicleScript *pScript = Script())
            pScript->UnpauseAI();
    } else if (!bWasHidden && bHidden) {
        _pAIVehicle->KillActions(true, nullptr, true, false, AER_ABORTED);
        _pAIVehicle->CAIActor::Update(0.0f);
        _pAIVehicle->_bActive = 0;
        delete _pPhysicalVehicle->_pController;
        _pPhysicalVehicle->UnPin();
        CProp::SetHidden(bHidden);
        if (CVehicleScript *pScript = Script())
            pScript->PauseAI();
    }
    _pAIVehicle->SetHidden(bHidden);
}

bool CVehicle::EnableHavok(bool bForce) {
    if (!_pRigidBody)
        return false;
    CHavokUtils::AttachBodyAndConstraints(_pRigidBody, bForce);
    if (_pPhysicalVehicle)
        _pPhysicalVehicle->Enable();
    return true;
}

bool CVehicle::DisableHavok() {
    if (_pPhysicalVehicle)
        _pPhysicalVehicle->Disable();
    if (!_pRigidBody || !_pRigidBody->getWorld())
        return false;
    CHavokUtils::UnPin(_pRigidBody);
    CHavokUtils::DetachBodyAndConstraints(_pRigidBody);
    return true;
}

uint32_t CVehicle::HashState() const {
    uint32_t hash = _bFireReq ^ _numBulletHits ^ _numArtilleryExplosions ^ _numGrenadeExplosions ^
            ((_bInvincible ^ _bDetected) & 1) ^ (_pTurret != nullptr) ^ (_pMountedWeapon != nullptr) ^ _eVehicleState;
    for (float f : {_BulletTime, _fTurretVertSpeed, _fTurretHorizSpeed, _ROFDelay, _ReqTurretVertAngle, _CurTurretVertAngle,
                 _ReqTurretHorizAngle, _CurTurretHorizAngle})
        hash ^= FloatBits(f);
    for (const CWeapon *pWeapon : _pWeapons)
        hash ^= pWeapon != nullptr;
    return hash;
}

void CVehicle::Update(float dt, bool bForceUpdateCell) {
    if (_bForceCellUpdate) {
        _bForceCellUpdate = 0;
        if (_eVehicleState == VEHICLE_STATE_DEAD && _pPhysicalVehicle) {
            SetWorldMatrix(_pPhysicalVehicle->GetBodyMatrix());
            _pDynamicCell->SetMatrix(_WorldMtx, this);
            _pDynamicCell->Dirty();
        }
    }
    if (IsHidden()) {
        if (_eVehicleState == VEHICLE_STATE_DEAD)
            return;
        if (_pPhysicalVehicle)
            _pPhysicalVehicle->Update(dt);
        if (_pEffects)
            _pEffects->Update(dt);
        return;
    }
    if (_pPhysicalVehicle)
        _pPhysicalVehicle->Update(dt);
    if (_pMountedWeapon)
        _pMountedWeapon->Update(dt);
    if (_pAIVehicle && !_pAIVehicle->_bActive)
        UpdateSmoke(dt);
    else
        CProp::Update(dt, bForceUpdateCell);
    if (_eVehicleState != VEHICLE_STATE_DISABLED && _eVehicleState != VEHICLE_STATE_DEAD) {
        const int lHealth = _lCurrentHealth < 0 ? _lMaxHealth : _lCurrentHealth;
        if ((lHealth * 100 - _lMaxHealth + 1) / _lMaxHealth < 50)
            Disable();
        if (_eVehicleState != VEHICLE_STATE_DISABLED && _eVehicleState != VEHICLE_STATE_DEAD)
            _pForecast->Update(dt);
    }
    if (_eVehicleState != VEHICLE_STATE_DEAD) {
        _pEffects->Update(dt);
        UpdateAiming(dt);
        UpdateFiring(dt);
    }
}

void CVehicle::PreRender() {
    if (_pMountedWeapon)
        _pMountedWeapon->PreRender();
    if (_eVehicleState != VEHICLE_STATE_DEAD)
        UpdateWheels();
}

void CVehicle::MoveToPoint(ZeroVector3 vPoint, CAIPath &Path) {
    _pPhysicalVehicle->MoveToPoint(vPoint, Path);
}

float CVehicle::GetRadius() {
    return _pPhysicalVehicle ? 2.0f : 0.0f;
}

CSoundSource *CVehicle::GetSoundSource() {
    return _pEffects->GetSoundSource();
}

// Tracks roll with the speed of the car
void CVehicle::Render(uint32_t nFlags) {
    float fScroll = std::max(_pPhysicalVehicle->GetLinearVelocity().GetLengthSq(),
            _pPhysicalVehicle->_pBody->getAngularVelocity().zero3().GetLengthSq());
    if (fScroll < 0.1f || _eVehicleState == VEHICLE_STATE_DISABLED || _eVehicleState == VEHICLE_STATE_DEAD)
        fScroll = 0.0001f;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->_scrollingOverride = fScroll;
    const ZeroColor kPaint = pVideo->_MtlPaintOverride;
    pVideo->_MtlPaintOverride = _kMaterialPaint;
    CLODObject::Render(nFlags);
    pVideo->_MtlPaintOverride = kPaint;
    pVideo->_scrollingOverride = 3.4028235e+38f;
}

void CVehicle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CProp::LoadSave(pStream, pass);
    if (_pPhysicalVehicle)
        _pPhysicalVehicle->LoadSave(pStream, pass);
    if (pass == LSP_SAVE || pass == LSP_LOAD) {
        const bool bSave = pass == LSP_SAVE;
        for (const char *pszName : {"Dummy1", "Dummy2", "Dummy3", "Dummy4"})
            if (auto *pDummy = static_cast<ZeroObject *>(Find(CRC(pszName)))) {
                if (bSave)
                    pStream->WriteBit(pDummy->IsHidden());
                else
                    pDummy->SetHidden(pStream->ReadBit());
            }
        for (float *pValue : {&_CurTurretVertAngle, &_ReqTurretVertAngle, &_CurTurretHorizAngle, &_ReqTurretHorizAngle,
                     &_ROFDelay, &_fTurretVertSpeed, &_fTurretHorizSpeed}) {
            if (bSave)
                pStream->WriteF32(*pValue);
            else
                *pValue = pStream->ReadF32();
        }
        if (bSave) {
            pStream->WriteCRC(_crcGroup);
            pStream->WriteBit(_bDetected);
            pStream->WriteBits(static_cast<uint32_t>(_eVehicleState), 8);
            pStream->WriteBit(_bInvincible);
            pStream->WriteBit(_pEffects->_bEnableEngineSound);
        } else {
            _crcGroup = pStream->ReadCRC();
            _bDetected = pStream->ReadBit();
            _eVehicleState = static_cast<EVehicleState>(pStream->ReadBits(8));
            _bInvincible = pStream->ReadBit();
            _pEffects->_bEnableEngineSound = pStream->ReadBit();
            _bForceCellUpdate = 1;
        }
    } else if (pass < LSP_LINK_SAVE) {
        return;
    }
    for (CWeapon *pWeapon : _pWeapons)
        if (pWeapon)
            pWeapon->LoadSave(pStream, pass);
}

// Those who lie where a wreck comes to rest are gone
void CVehicle::DespawnAnyoneUnderUs() {
    if (!_pDynamicCell)
        return;
    ZeroList<CCore *> kPeople;
    CAIManager::Get().GetHumanTargetList(kPeople);
    for (auto it = kPeople.GetHead(); it; ++it) {
        CAISoldier *pSoldier = SoldierOf(*it);
        if (!pSoldier || pSoldier->_pSoldier->_DmgState != DMG_IMMOBILE)
            continue;
        const ZeroVector3 kFeet = pSoldier->GetFeetPos();
        if (!_pDynamicCell->ContainsPoint(&kFeet, true, nullptr, true))
            continue;
        pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
        pSoldier->SetDamageState(DMG_DEAD, _pAIVehicle->_pCore, true, DAMAGE_ST_TANKCRUSH);
        CSpawnManager::Get()._replacementTracker._failedReplacements.Append(*it);
    }
    kPeople.RemoveAll();
}

void CVehicle::Disable() {
    if (!_pCannon)
        return;
    _eVehicleState = VEHICLE_STATE_DISABLED;
    MVOMacroEvent vo;
    vo._Type = VOMACROEVENT_MYTANKDISABLED;
    SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    DespawnAnyoneUnderUs();
}

bool CVehicle::Kill() {
    if (!CProp::Kill())
        return false;
    if (_pAIVehicle) {
        _pAIVehicle->Kill();
        local_players::ForEach([&] { CHUDDPad::Get().RemoveIndividual(_pAIVehicle->_pCore); });
    }
    CancelFire();
    HideWheels();
    _pEffects->KillSounds();
    _eVehicleState = VEHICLE_STATE_DEAD;
    if (CParticleEffect *pEffect = CParticleManager::Get().CreateEffect(CRC("vehicle_explosion"), GetCurrPosition()))
        pEffect->EnableWinds(0.0f);
    if (_pTurretSound) {
        _pTurretSound->Stop(false);
        _pTurretSound->Release();
        _pTurretSound = nullptr;
    }
    DespawnAnyoneUnderUs();
    BlastGunnerOutRoof();
    _passengerList.RemoveAll();
    if (_pDynamicCell) {
        _pDynamicCell->MakeUnWeak();
        _pDynamicCell->SetActive(true);
    }
    return true;
}

CWeapon *CVehicle::GetWeapon(int i) {
    return _pWeapons[i];
}

float CVehicle::Get2DLinearVelocity() const {
    const ZeroVector3 kVelocity = _pPhysicalVehicle->GetLinearVelocityKMH();
    return std::sqrt(kVelocity.x * kVelocity.x + kVelocity.z * kVelocity.z);
}

bool CVehicle::IsMoving() const {
    CPhysicalVehicleController *pController = _pPhysicalVehicle->_pController;
    if (!pController)
        return false;
    CPhysicalVehicleMoveToPoint *pMove = pController->GetMoveToPointController();
    return !pMove || pMove->_State != CPhysicalVehicleMoveToPoint::MTP_OFF;
}

bool CVehicle::StreamPlayback(CRC cVehicle, const char *pszStream, bool, bool bEngineSound) {
    ZeroList<CCore *> kActors;
    CAIManager::Get().GetVehicleTargetList(kActors);
    CVehicle *pFound = nullptr;
    for (auto it = kActors.GetHead(); it && !pFound; ++it) {
        CAIVehicle *pActor = (*it)->_pActor ? (*it)->_pActor->GetVehiclePtr() : nullptr;
        CVehicle *pVehicle = pActor ? pActor->GetVehicle() : nullptr;
        if (pVehicle && pVehicle->id == cVehicle)
            pFound = pVehicle;
    }
    kActors.RemoveAll();
    if (!pFound)
        return false;
    new CPhysicalVehicleStreamPlayer(pFound->_pPhysicalVehicle, pszStream, nullptr, bEngineSound);  // the car holds it
    return true;
}

CVehicle *CVehicle::CreateVehicle(const WLDVehicle *pDesc) {
    return CBaseFactoryT<CVehicle, WLDVehicle>::CreateObject(pDesc->factory, pDesc);
}

bool CVehicle::AddPassenger(CCore *pPassenger) {
    CAISoldier *pSoldier = SoldierOf(pPassenger);
    if (!pSoldier || pSoldier->IsOut())
        return false;
    pSoldier->_bAfraidOfVehicles = 0;
    _passengerList.Append(pPassenger);
    pSoldier->_pVehicle = this;
    return true;
}

void CVehicle::RemovePassenger(CCore *pPassenger) {
    CAISoldier *pSoldier = SoldierOf(pPassenger);
    if (!pPassenger)
        return;
    if (pSoldier)
        pSoldier->_bAfraidOfVehicles = 1;
    _passengerList.Remove(pPassenger);
    if (pSoldier)
        pSoldier->_pVehicle = nullptr;
}

void CVehicle::RemoveAllPassengers() {
    _passengerList.RemoveAll();
}

void CVehicle::KillAllPassengers() {
    _passengerList.RemoveAll();
}

CCore *CVehicle::GetGunner() {
    return _pMountedWeapon ? _pMountedWeapon->_pUser : nullptr;
}

// The gun that belongs to the car's model is shown again in place of the one in the gunner's hands
void CVehicle::DetachCharacter() {
    if (_bAttached && GetGunner()) {
        if (auto *pGun = static_cast<ZeroObject *>(Find(CRC("Gun_body"))))
            pGun->SetHidden(false);
        if (CAISoldier *pSoldier = SoldierOf(GetGunner()); pSoldier && pSoldier->_pSoldier)
            if (auto *pGun = static_cast<ZeroObject *>(pSoldier->_pSoldier->Find(CRC("crewserve"))))
                pGun->SetHidden(true);
    }
    _bAttached = 0;
}

void CVehicle::BlastGunnerOutRoof() {
    CCore *pGunner = GetGunner();
    CAISoldier *pSoldier = SoldierOf(pGunner);
    CHuman *pHuman = pSoldier ? pSoldier->_pSoldier : nullptr;
    if (!pHuman)
        return;
    RemovePassenger(pGunner);
    const ZeroVector3 kPosition(pHuman->_CurPos.x, pHuman->_CurPos.y + 2.0f, pHuman->_CurPos.z);
    pHuman->SetInitialPosition(kPosition);
    const bool bSlow = CRulesManager::Get()._bSlowDeath[pSoldier->_Side] && pHuman->GetSoldier();
    pSoldier->SetDamageState(bSlow ? DMG_IMMOBILE : DMG_DEAD, nullptr, true, DAMAGE_ST_UNKNOWN);
    if (CSoldier *pMan = pHuman->GetSoldier(); pMan && pMan->_bUseRagdoll && pMan->_pRagdoll)
        pMan->_pRagdoll->SetActivationImpulse(kPosition, ZeroVector3(0.0f, 20.0f, 0.0f));
}

ZeroMatrix DetachWheel(ZeroObject *pWheelZeroObject) {
    pWheelZeroObject->UpdateWorldMatrix(true);
    return pWheelZeroObject->_LocalMtx;
}

// The wheels are parts of the model, found by their names: two pairs that carry the car, then those that only turn
void CVehicle::SetupWheels(CPhysicalVehicleData *pData) {
    static const char *const FALLBACK[2][2] = {{"wheel_fl", "wheel_fr"}, {"wheel_rl", "wheel_rr"}};
    auto Add = [this](ZeroObject *pObject, int iExtra) {
        auto *pWheel = new CVehicleWheel;
        _wheelList.Append(pWheel);
        pWheel->_pZeroObject = pObject;
        pObject->AddRef();
        pWheel->_originalLocalMatrix = DetachWheel(pObject);
        pWheel->_iExtraWheel = iExtra;
    };
    for (int pair = 0; pair < 2; pair++) {
        CPhysicalVehicleData::WheelPair &kPair = pData->_wheelPairArray[pair];
        for (int side = 0; side < 2; side++) {
            ZeroStrT<256> kName;
            kName.Printf(side ? "rtwheel%d" : "ltwheel%d", pair);
            auto *pObject = static_cast<ZeroObject *>(Find(CRC(kName.GetString())));
            if (!pObject)
                pObject = static_cast<ZeroObject *>(Find(CRC(FALLBACK[pair][side])));
            if (!pObject)
                continue;
            Add(pObject, -1);
            const ZeroVector4 &kPos = pObject->_LocalMtx.posit___;
            const ZeroVector3 &kSize = pObject->_LocalMtx.size;
            const float fSpring = pData->_bIsTank ? 0.0f : kPair._fSpringLength;
            kPair._hardPointPos[side] = ZeroVector3(kPos.x, kPos.y + fSpring, kPos.z);
            kPair._fWheelRadius = kSize.y + (pData->_bIsTank ? 0.1f : 0.0f);
            kPair._fWheelWidth = kSize.z * 2.0f;
            if (side == 1)
                kPair._hardPointPos[1].y = kPair._hardPointPos[0].y;
        }
    }
    for (const bool bStatic : {true, false})
        for (int pair = 0; pair < 10; pair++)
            for (int side = 0; side < 2; side++) {
                ZeroStrT<256> kName;
                kName.Printf(bStatic ? side ? "rtstaticwheel%d" : "ltstaticwheel%d"
                                     : side ? "rtfakewheel%d" : "ltfakewheel%d", pair);
                auto *pObject = static_cast<ZeroObject *>(Find(CRC(kName.GetString())));
                if (!pObject)
                    continue;
                Add(pObject, pData->GetNumExtraWheels());
                const ZeroVector4 &kPos = pObject->_LocalMtx.posit___;
                pData->AddExtraWheel(pair, side, ZeroVector3(kPos.x, kPos.y, kPos.z),
                        pObject->_LocalMtx.size.y + (pData->_bIsTank ? 0.1f : 0.0f), bStatic);
            }
}

void CVehicle::UpdateWheels() {
    if (_bForceWheelUpdate)
        _bForceWheelUpdate = 0;
    else if (!_pPhysicalVehicle->_pBody->isActive())
        return;
    int i = 0;
    for (auto *node = _wheelList.first; node; node = node->next, i++) {
        CVehicleWheel &kWheel = *node->info;
        ZeroMatrix m = kWheel._iExtraWheel < 0 ? _pPhysicalVehicle->GetWheelMatrix(i / 2, i & 1)
                                               : _pPhysicalVehicle->GetExtraWheelMatrix(kWheel._iExtraWheel);
        if (auto *pParent = static_cast<ZeroObject *>(kWheel._pZeroObject->GetParent()))
            m = m * pParent->_WorldMtx.GetInverse();
        kWheel._pZeroObject->SetLocalMatrix(m);
        kWheel._pZeroObject->UpdateWorldMatrix(true);
    }
}

void CVehicle::HideWheels() {
    for (auto *node = _wheelList.first; node; node = node->next)
        node->info->_pZeroObject->SetHidden(true);
}

void CVehicle::RecordKillByDamage(CCore *pSourceCore, DAMAGE_SCORE_TYPE eDamageScoreType) {
    CCore *pKilled = _pAIVehicle->_pCore;
    CScoreManager::Get().RecordKill(pSourceCore, pKilled, eDamageScoreType);
    if (pSourceCore && pKilled && _pWeapons[WEAPON_CANNON] && pKilled->_eType == CCore::CT_VEHICLE)
        if (CMultiplayerGameManager *pGame = CScriptManager::Get()._pMPGameManager)
            pGame->DisplayTankDestroyedMsg(pSourceCore, pKilled);
}

CRC CVehicle::GetRttiTypeID() {
    return rtti.typeId;
}

void CVehicle::SetDetected(bool value) {
    _bDetected = value;  // inlined
}

bool CVehicle::IsDetected() const {
    return _bDetected != 0;  // inlined
}

// inlined
int CVehicle::GetPassengerCount() {
    return _passengerList.GetCount();
}

// inlined
int CVehicle::GetMaxPassengers() {
    return _maxPassengers;
}

// inlined
int CVehicle::GetRemainingPassengerSpace() {
    return _maxPassengers - _passengerList.GetCount();
}

CAIVehicle *CVehicle::GetAIVehicle() {
    return _pAIVehicle;  // inlined
}

// inlined
CPhysicalVehicle *CVehicle::GetPhysicsVehicle() const {
    return _pPhysicalVehicle;
}

// inlined
ZeroVector3 CVehicle::GetFacing() {
    return ZeroVector3(_WorldMtx.front___.x, _WorldMtx.front___.y, _WorldMtx.front___.z);
}

// inlined
bool CVehicle::IsDead() {
    return _eVehicleState == VEHICLE_STATE_DEAD;
}

// inlined
bool CVehicle::IsDisabled() {
    return _eVehicleState == VEHICLE_STATE_DISABLED;
}

bool CVehicle::IsControllable() {
    return _bControllable != 0;  // inlined
}

bool CVehicle::IsLockedFront() {
    return _bLockedFront != 0;  // inlined
}

// inlined
// Empty in the original too: aiming goes by a direction
void CVehicle::Aim(float, float) {}

// inlined
bool CVehicle::CanShoot() {
    return _eVehicleState != VEHICLE_STATE_DEAD;
}

// inlined
bool CVehicle::HasTurret() {
    return _pTurret != nullptr;
}

float CVehicle::GetCannonShotTime() {
    return _fCannonShotTime;  // inlined
}

float CVehicle::GetSmokeShotTime() {
    return _fSmokeShotTime;  // inlined
}

// inlined
int CVehicle::ArtilleryDamageTaken() {
    return _numArtilleryExplosions;
}

// inlined
int CVehicle::GrenadeDamageTaken() {
    return _numGrenadeExplosions;
}

// inlined
int CVehicle::BulletDamageTaken() {
    return _numBulletHits;
}

// inlined
CWeapon *CVehicle::GetCannon() {
    return _pWeapons[WEAPON_CANNON];
}

// inlined
CWeapon *CVehicle::GetMachinegun() {
    return _pWeapons[WEAPON_MACHINEGUN];
}

// inlined
CWeapon *CVehicle::GetSmokeLauncher() {
    return _pWeapons[WEAPON_SMOKE];
}

// inlined
ZeroList<CCore *>::Iterator CVehicle::GetPassengerListHead() {
    return _passengerList.GetHead();
}

// inlined
CRC CVehicle::GetGroupCRC() {
    return _crcGroup;
}

// inlined
void CVehicle::SetGroupCRC(CRC crcGroup) {
    _crcGroup = crcGroup;
}

CVehicleEffects *CVehicle::GetEffects() {
    return _pEffects;  // inlined
}

// inlined
void CVehicle::SetInvincibility(bool bInvincible) {
    _bInvincible = bInvincible;
}

// inlined
void CVehicle::SetMass(float fMass) {
    _pPhysicalVehicle->_pBody->setMass(fMass);
}

bool CVehicle::IsTypeID(CRC idcrc) const {
    return rtti.typeId == idcrc || CProp::IsTypeID(idcrc);
}

CRC CVehicle::GetTypeID() const {
    return rtti.typeId;
}

bool CVehicle::IsIdle() {
    return !IsMoving() && _eVehicleState == VEHICLE_STATE_IDLE;
}

const char *CVehicle::GetDebugName() const {
    return "CVehicle";
}

ZeroVector3 CVehicle::GetScanVector() {
    const ZeroVector4 &kFront = _pTurret ? _pTurret->_WorldMtx.front___ : _WorldMtx.front___;
    return ZeroVector3(kFront.x, kFront.y, kFront.z);
}

// (without a turret the original gives what lies on its stack)
ZeroVector3 CVehicle::GetTurretPos() {
    const ZeroVector4 &kPos = _pTurret ? _pTurret->_WorldMtx.posit___ : _WorldMtx.posit___;
    return ZeroVector3(kPos.x, kPos.y, kPos.z);
}

bool CVehicle::IsBulletTimeLeft() {
    return _BulletTime > 0.0f;
}

void CVehicle::SetBulletTime(float fBulletTime) {
    _BulletTime = fBulletTime;
}

}  // namespace fswth
