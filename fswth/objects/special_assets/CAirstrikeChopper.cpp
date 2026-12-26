#include "fswth/objects/special_assets/CAirstrikeChopper.h"

#include <cmath>
#include <limits>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/GameWorld.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static constexpr float KILL_RADIUS = 20.0f;
static constexpr float SAFE_RADIUS = 5.0f;  // around the man who asked for it
static constexpr float MIN_PROPS = 5.0f;
static constexpr float MAX_PROPS = 20.0f;
static constexpr float BULLET_DISTORTION = 15.0f;
static constexpr float EXPLOSION_INTERVAL = 0.5f;
static constexpr float BLADE_ROTATION_SPEED = 60.0f;
static constexpr float WIND_DEPTH = 5.0f;
static constexpr float WIND_RADIUS = 10.0f;

// When the gun fires, in seconds of the loop's animation
static constexpr float fireStart[5] = {2.3333333f, 8.366667f, 14.2f, 19.4f, 25.533333f};
static constexpr float fireStop[5] = {4.4333334f, 10.3f, 16.066668f, 20.5f, 27.066668f};

static ZeroVector3 ToVector3(const ZeroVector4 &v) {
    return ZeroVector3(v.x, v.y, v.z);
}

static void ReleaseController(CSoundController *&pController, bool bStop) {
    if (!pController)
        return;
    if (bStop)
        pController->Stop(true);
    pController->Release();
    pController = nullptr;
}

template <class T>
static void ReleaseObject(T *&pObject) {
    if (pObject)
        pObject->Release();
    pObject = nullptr;
}

static void StartRadioCinematic(CCore *pCore, CRC crcCinematic, float fWaitForIdle = -1.0f) {
    CCinematicManager::Get().StartIncidentalCinematic(new CIncidentalCinematicSetup(pCore, crcCinematic, false, false, false,
            false, false, false, false, false, false, false, false, fWaitForIdle, false, 0, false));
}

CAirstrikeChopper::CAirstrikeChopper()
    : _State(STATE_OFF), _vStrikeTarget(0.0f, 0.0f, 0.0f), _pStrikeLeader(nullptr), _pWind(nullptr),
      _pChopperController(nullptr), _pGunController(nullptr), _pTargetController(nullptr), _pFire(nullptr),
      _numTranslates(0), _reqTranslates(0), _numLoops(0), _reqLoops(0), _fTimeTillExplosion(0.0f), _fBulletTime(0.0f),
      _fBladeRot(0.0f), _fCurFireTime(0.0f), _bWasFiring(false), _vCurrTarget(0.0f, 0.0f, 0.0f), _totalKillProps(0),
      _totalKillTargets(0), _bCinematicAbort(false), _pAnimProp(nullptr), _pHelicopter(nullptr), _pDragon(nullptr),
      _pGun(nullptr), _pBlade1(nullptr), _pBlade2(nullptr), _vBlade1Pos(0.0f, 0.0f, 0.0f), _vBlade2Pos(0.0f, 0.0f, 0.0f),
      _vOrigin(0.0f, 0.0f, 0.0f), _pTargetSource(nullptr), _pChopperSource(nullptr), _bSetup(false), _bUseDragon(false),
      _cLoops{CRC("Heli_loop1")}, _cTranslateAnim("Heli_trans"), _cExitAnim("Heli_turn"),
      _cMuzzleEffect("muzzle_flash_crewserve"), _cTargetSound("Weapons::bullet_hit_loop"),
      _cChopperSound("Vehicles::heli_loop_attack"), _cGunSound("Weapons::wpn_heli_machine_gun"), _fTotalFireTime(0.0f),
      _fBulletRate(0.02f) {
    for (int i = 0; i < 5; i++)
        _fTotalFireTime = (fireStop[i] - fireStart[i]) + _fTotalFireTime;
}

void CAirstrikeChopper::EnableCloodge(bool bEnable) {
    Cleanup();
    _bUseDragon = bEnable;
    Setup();
}

bool CAirstrikeChopper::Setup() {
    CPropManager &kProps = CPropManager::Get();
    _pAnimProp = kProps.FindAnimProp(CRC("AirstrikeNode"));
    _pHelicopter = kProps.FindProp(CRC("Airstrike"));
    _pDragon = kProps.FindAnimProp(CRC("Dragon"));
    if (_pDragon && _bUseDragon) {
        _pGun = static_cast<ZeroObject *>(_pDragon->Find(CRC("fire_locator")));
        _pTargetSource = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM);
        _pChopperSource = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM);
        _pChopperSource->Attach(_pDragon);
        _pChopperSource->_bPhysical = false;
        _bSetup = true;
        _vOrigin = ToVector3(_pDragon->GetWorldMatrixSlow().posit___);
        _pDragon->SetSphereSize(ZeroVector4(500.0f, 100.0f, 500.0f, 500.0f));
    } else if (_pAnimProp && _pHelicopter) {
        AttachHelicopter();
        _pGun = static_cast<ZeroObject *>(_pHelicopter->Find(CRC("gun_position")));
        _pBlade1 = static_cast<ZeroObject *>(_pHelicopter->Find(CRC("TopBlades")));
        _pBlade2 = static_cast<ZeroObject *>(_pHelicopter->Find(CRC("group1")));
        _vBlade1Pos = ToVector3(_pBlade1->_LocalMtx.posit___);
        _vBlade2Pos = ToVector3(_pBlade2->_LocalMtx.posit___);
        _pTargetSource = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM);
        _pChopperSource = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM);
        _pChopperSource->_bPhysical = false;
        _pChopperSource->Attach(_pHelicopter);
        _bSetup = true;
        _vOrigin = ToVector3(_pAnimProp->GetWorldMatrixSlow().posit___);
    }
    if (_bSetup) {
        _State = STATE_OFF;
        _vStrikeTarget = ZeroVector3(0.0f, 0.0f, 0.0f);
        _pStrikeLeader = nullptr;
        _pWind = nullptr;
        _pFire = nullptr;
        _pChopperController = nullptr;
        _pGunController = nullptr;
        _pTargetController = nullptr;
    }
    return true;
}

void CAirstrikeChopper::Cleanup() {
    AirstrikeInventories.RemoveAll();
    _KillTargets.RemoveAll();
    _KillProps.RemoveAll();
    _totalKillProps = 0;
    _totalKillTargets = 0;
    _State = STATE_OFF;
    ReleaseController(_pTargetController, true);
    ReleaseController(_pGunController, true);
    ReleaseObject(_pTargetSource);
    ReleaseObject(_pChopperSource);
    ReleaseController(_pChopperController, false);
    ReleaseObject(_pWind);
    ReleaseObject(_pFire);
    if (_pHelicopter)
        _pHelicopter->Detach();
    _fCurFireTime = 0.0f;
    // The original keeps pointers to the old level's objects until the next Setup
    _pHelicopter = nullptr;
    _pAnimProp = _pDragon = nullptr;
    _pGun = _pBlade1 = _pBlade2 = nullptr;
    _bSetup = false;
}

void CAirstrikeChopper::RotateBlades(float dt) {
    static constexpr float circle = 6.2831855f;
    _fBladeRot = dt * BLADE_ROTATION_SPEED + _fBladeRot;
    if (_fBladeRot > circle)
        _fBladeRot -= circle;
    _pBlade1->SetLocalMatrix(YawMatrix(_fBladeRot));
    _pBlade1->ChangeLocal().posit___ = ZeroVector4(_vBlade1Pos.x, _vBlade1Pos.y, _vBlade1Pos.z, 1.0f);
    _pBlade2->SetLocalMatrix(RollMatrix(_fBladeRot));
    _pBlade2->ChangeLocal().posit___ = ZeroVector4(_vBlade2Pos.x, _vBlade2Pos.y, _vBlade2Pos.z, 1.0f);
}

int CAirstrikeChopper::GetNumAirstrikes(CRC cFaction) {
    if (CGameWorld::_bUnlimitedAmmo || CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlimitedAmmo))
        return 999;
    for (auto *pNode = AirstrikeInventories.first; pNode; pNode = pNode->next)
        if (pNode->info.cFaction == cFaction)
            return pNode->info.numAirstrikes;
    return 0;
}

void CAirstrikeChopper::AttachSound(CSoundSource *pSource, ZeroObject *pObj) {
    if (!pSource->GetParent()) {
        pSource->Attach(pObj);
        return;
    }
    pSource->AddRef();
    pSource->Detach();
    pSource->Attach(pObj);
    pSource->Release();
}

void CAirstrikeChopper::AddAirstrikes(CRC cFaction, int numAirstrikes, bool bSet) {
    for (auto *pNode = AirstrikeInventories.first; pNode; pNode = pNode->next) {
        CAirstrikeInventory &kInventory = pNode->info;
        if (kInventory.cFaction != cFaction)
            continue;
        const int lOld = kInventory.numAirstrikes;
        kInventory.numAirstrikes = bSet ? numAirstrikes : lOld + numAirstrikes;
        if (kInventory.numAirstrikes > 0 && !lOld)
            StartRadioCinematic(_pStrikeLeader, CRC("AIRSTRIKE_StrikeReady"));
        return;
    }
    AirstrikeInventories.Append(CAirstrikeInventory{cFaction, numAirstrikes});
}

// Warns when own men stand in the target's circle
bool CAirstrikeChopper::CheckFriendlyFire() {
    ZeroList<CCore *> firstPass;
    CAIManager::Get().GetHumanTargetsInRadius(firstPass, _vStrikeTarget, KILL_RADIUS);
    if (!_pStrikeLeader->_pActor)
        return false;
    for (auto *pNode = firstPass.first; pNode; pNode = pNode->next)
        if (CAIActor *pActor = pNode->info->_pActor; pActor && !_pStrikeLeader->_pActor->IsHostileTo(*pActor)) {
            StartRadioCinematic(_pStrikeLeader, CRC("AIRSTRIKE_TeamInDanger"));
            return true;
        }
    return false;
}

bool CAirstrikeChopper::StartAirstrike(ZeroVector3 vTarget, CCore *pStrikeLeader) {
    if (_State != STATE_OFF) {
        StartRadioCinematic(pStrikeLeader, CRC("AIRSTRIKE_Unavailable"));
        return false;
    }
    bool bAvailable = false;
    for (auto *pNode = AirstrikeInventories.first; pNode; pNode = pNode->next)
        if (pNode->info.cFaction == pStrikeLeader->_cFaction && pNode->info.numAirstrikes > 0) {
            pNode->info.numAirstrikes--;
            bAvailable = true;
        }
    if (!CGameWorld::_bUnlimitedAmmo && !CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlimitedAmmo) && !bAvailable) {
        StartRadioCinematic(pStrikeLeader, CRC("AIRSTRIKE_Unavailable"));
        return false;
    }
    _vStrikeTarget = vTarget;
    _pStrikeLeader = pStrikeLeader;
    if (!CheckFriendlyFire())
        StartRadioCinematic(pStrikeLeader, CRC("AIRSTRIKE_TargetRegistered"));
    const bool bDragon = _pDragon && _bUseDragon;
    if (bDragon)
        _pDragon->SetHidden(false);
    else
        _pHelicopter->SetHidden(false);
    CAnimProp *pMover = bDragon ? _pDragon : _pAnimProp;
    pMover->Activate(true);
    _fTimeTillExplosion = EXPLOSION_INTERVAL;
    _fBulletTime = 0.0f;
    _reqLoops = 1;
    _reqTranslates = 1;
    _numLoops = 0;
    _bWasFiring = false;
    _bCinematicAbort = false;
    // From its place in the level straight to the target, at its own height
    const ZeroVector3 kDir = ZeroVector3(vTarget.x - _vOrigin.x, 0.0f, vTarget.z - _vOrigin.z).GetNormalize();
    const ZeroVector3 kPos(vTarget.x, _vOrigin.y, vTarget.z);
    pMover->SetLocalMatrix(NormalMatrix(ZeroVector4(kDir.y * 0.0f - kDir.z, kDir.z * 0.0f - kDir.x * 0.0f, kDir.x - kDir.y * 0.0f, 1.0f),
            ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f), ZeroVector4(kPos.x, kPos.y, kPos.z, 1.0f)));
    pMover->StartAnimation(_cTranslateAnim, false, 0.0f, 1.0f);
    if (!bDragon) {
        _pWind = CParticleManager::Get().CreateHelicopterWind(kPos, ZeroVector3(kPos.x, kPos.y - WIND_DEPTH, kPos.z), WIND_RADIUS);
        if (_pWind)
            _pWind->AddRef();
    }
    _numTranslates = 1;
    _State = STATE_ENTER;
    _pChopperController = _pChopperSource->PlayControlled(_cChopperSound);
    return true;
}

// The enemies in the circle and up to MAX_PROPS props; destroyed ones only to fill up to MIN_PROPS
void CAirstrikeChopper::GetTargetList() {
    CAIActor *pLeader = _pStrikeLeader->_pActor;
    if (!pLeader)
        return;
    _KillTargets.RemoveAll();
    _KillProps.RemoveAll();
    ZeroList<CCore *> firstPass;
    CAIManager::Get().GetHumanTargetsInRadius(firstPass, _vStrikeTarget, KILL_RADIUS);
    ZeroList<CProp *> otherProps;
    const ZeroVector3 kFeet = pLeader->GetFeetPos();
    const auto DistanceSq = [](const ZeroVector4 &a, const ZeroVector3 &b) {
        const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
        return x * x + y * y + z * z;
    };
    for (auto *pNode = CPropManager::Get()._kProps.Minimum(); pNode; pNode = pNode->Next()) {
        CProp *pProp = pNode->info;
        const ZeroVector4 &kPos = pProp->_WorldMtx.posit___;
        if (pProp == _pHelicopter || !(DistanceSq(kPos, _vStrikeTarget) <= KILL_RADIUS * KILL_RADIUS) ||
                !(DistanceSq(kPos, kFeet) >= SAFE_RADIUS * SAFE_RADIUS))
            continue;
        const bool bOther = pProp->_lCurrentHealth < 0 || static_cast<float>(_KillProps.GetCount()) >= MAX_PROPS;
        (bOther ? otherProps : _KillProps).Append(pProp);
    }
    while (static_cast<float>(_KillProps.GetCount()) < MIN_PROPS && otherProps.first) {
        _KillProps.Append(otherProps.first->info);
        otherProps.Remove(otherProps.first);
    }
    for (auto *pNode = firstPass.first; pNode; pNode = pNode->next)
        if (pLeader->IsHostileTo(*pNode->info->_pActor))
            _KillTargets.Append(pNode->info);
    _totalKillTargets = _KillTargets.GetCount();
    _totalKillProps = _KillProps.GetCount();
}

// The kills are spread over the time the gun fires
void CAirstrikeChopper::Fire(float dt) {
    const int lTotal = _totalKillTargets + _totalKillProps;
    const int lDone = lTotal - _KillTargets.GetCount() - _KillProps.GetCount();
    float fNextKill = std::numeric_limits<float>::max();
    if (lTotal > 0)
        fNextKill = static_cast<float>(_reqLoops * lDone) / static_cast<float>(lTotal);
    else
        _vCurrTarget = _vStrikeTarget;
    if (fNextKill - 1.0f < static_cast<float>(_numLoops) && lDone < lTotal &&
            (static_cast<double>(fNextKill) - std::floor(static_cast<double>(fNextKill))) * _fTotalFireTime < _fCurFireTime) {
        const int lPick = static_cast<int>(CRandomManager::Get().GetPropRand().GetRand(static_cast<uint32_t>(lTotal - lDone)));
        if (lPick < _KillTargets.GetCount()) {
            CCore *pCore = _KillTargets.first->info;
            if (pCore->_pActor && pCore->_pActor->GetSoldierPtr()) {
                CAISoldier *pSoldier = pCore->GetAISoldier();
                pSoldier->SetDamageState(
                        CRulesManager::Get().ChooseWound(pSoldier, nullptr), nullptr, false, DAMAGE_ST_AIRSTRIKE);
                _vCurrTarget = pCore->GetAISoldier()->GetTargetPos(nullptr);
            }
            _KillTargets.Remove(_KillTargets.first);
            if (CHuman *pHuman = pCore->GetHuman()) {
                pHuman->BulletHit(ToVector3(_pGun->_WorldMtx.posit___), _vCurrTarget);
                AttachSound(_pTargetSource, pHuman);
            }
        } else {
            CProp *pProp = _KillProps.first->info;
            _vCurrTarget = ToVector3(pProp->_WorldMtx.posit___);
            _KillProps.Remove(_KillProps.first);
            AttachSound(_pTargetSource, pProp);
            if (pProp->IsTypeID(CVehicle::GetRttiTypeID()))
                pProp->ApplyDamage(DAMAGE_ARMORED, 15000, DAMAGE_ST_AIRSTRIKE, nullptr);
        }
    }
    _fTimeTillExplosion -= dt;
    FireFakeBullet(dt, _vCurrTarget);
}

// Bullets start where the way from the target up to the gun is free
void CAirstrikeChopper::FireFakeBullet(float dt, ZeroVector3 kTarget) {
    const ZeroVector3 kGun = ToVector3(_pGun->_WorldMtx.posit___);
    const ZeroVector3 kDirection = (kTarget - kGun).GetNormalize();
    const ZeroVector3 kBack(0.0f - kDirection.x, 0.0f - kDirection.y, 0.0f - kDirection.z);
    ZeroVector3 kSource = CAITeamFireAction::GenerateTargetPointFromRay(kTarget - kDirection, kBack, nullptr, true, false, 100.0f);
    if (!_pDragon || !_bUseDragon) {
        bool bFirst = true;
        for (_fBulletTime += dt; _fBulletTime > _fBulletRate; _fBulletTime -= _fBulletRate) {
            if (bFirst)
                kSource = kGun;
            CWeapon::DistortBullet(kSource, kTarget, BULLET_DISTORTION, false);
            if (CWeapon::FirePhysicalBullet(kSource, kTarget, static_cast<short>(static_cast<int>(_fBulletRate * 1000.0f)), 0.3f,
                        &kTarget, nullptr, false))
                bFirst = false;
            CEffectsManager::Get().FireGun(kSource, kTarget, bFirst, bFirst ? _cMuzzleEffect : CRC(0), false, bFirst);
        }
    }
    if (_fTimeTillExplosion < 0.0f) {
        const ZeroVector3 kHit = CAITeamFireAction::GenerateTargetPointFromRay(
                kSource, (kTarget - kSource).GetNormalize(), nullptr, true, false, 100.0f);
        CExplosion::CreateExplosion(kHit, CExplosion::TYPE_AIRSTRIKE,
                static_cast<CExplosion::FLAGS>(~(CExplosion::FLAG_PLAYSOUND | CExplosion::FLAG_CREATEWIND)), _pStrikeLeader, kBack,
                CRC(0), CRC(0));
        _fTimeTillExplosion = EXPLOSION_INTERVAL;
    }
}

void CAirstrikeChopper::UpdateFireLoop(float dt) {
    const bool bDragon = _pDragon && _bUseDragon;
    const float fTime = (bDragon ? _pDragon : _pAnimProp)->_fTime;
    int i = 0;
    while (i < 5 && fTime >= fireStop[i])
        i++;
    if (!_bCinematicAbort && i < 5 && fTime > fireStart[i]) {
        _fCurFireTime += fTime - dt >= fireStart[i] ? dt : fTime - fireStart[i];
        Fire(dt);
        if (_bWasFiring)
            return;
        ReleaseController(_pTargetController, false);
        ReleaseController(_pGunController, false);
        _pGunController = _pChopperSource->PlayControlled(_cGunSound);
        if (bDragon) {
            ReleaseObject(_pFire);
            _pFire = CParticleManager::Get().CreateEffect(CRC("Dragon_fire"), _pGun, ZeroVector3(0.0f, 0.0f, 0.0f));
            if (_pFire)
                _pFire->AddRef();
        }
        _bWasFiring = true;
        return;
    }
    if (!_bWasFiring)
        return;
    if (_pTargetController)
        _pTargetController->Stop(true);
    if (_pGunController)
        _pGunController->Stop(true);
    if (!_bCinematicAbort && i < 5 && bDragon)
        ReleaseObject(_pFire);
    _bWasFiring = false;
}

bool CAirstrikeChopper::Update(float dt) {
    if (CReplayManager::Get()._nFrames == 2) {
        if (_pHelicopter)
            _pHelicopter->SetHidden(true);
        if (_pDragon)
            _pDragon->SetHidden(true);
    }
    if (_State == STATE_OFF)
        return false;
    const bool bDragon = _pDragon && _bUseDragon;
    if (_pWind) {
        const ZeroVector4 &kPos = (bDragon ? static_cast<ZeroObject *>(_pDragon) : _pHelicopter)->_WorldMtx.posit___;
        _pWind->SetStart(ToVector3(kPos));
        const ZeroVector3 kEnd(kPos.x, kPos.y - WIND_DEPTH, kPos.z);
        _pWind->_bDirectionDirty |= _pWind->_kEnd != kEnd;
        _pWind->_kEnd = kEnd;
    }
    CCinematicManager &kCinematics = CCinematicManager::Get();
    if (kCinematics._bCineractiveMode && kCinematics._KillCam->_DeadGuys.GetCount() < 1)
        _bCinematicAbort = true;
    if (_State == STATE_LOOP)
        UpdateFireLoop(dt);
    if (!bDragon)
        RotateBlades(dt);
    CAnimProp *pMover = bDragon ? _pDragon : _pAnimProp;
    if (!(pMover->_fTime + dt > pMover->_pCurAnim->_Duration))
        return true;
    switch (_State) {
    case STATE_ENTER:
        if (_numTranslates >= _reqTranslates) {
            _State = STATE_STOP;
            break;
        }
        _numTranslates++;
        pMover->StartAnimation(_cTranslateAnim, false, 0.0f, 1.0f);
        break;
    case STATE_STOP:
        _numLoops = 0;
        _State = STATE_LOOP;
        GetTargetList();
        break;
    case STATE_LOOP:
        if (_numLoops < _reqLoops && !_bCinematicAbort) {
            pMover->StartAnimation(_cLoops[CRandomManager::Get().GetPropRand().GetRand(1)], false, 0.0f, 1.0f);
            _numLoops++;
        } else {
            _State = STATE_TURN_TO_EXIT;
        }
        break;
    case STATE_TURN_TO_EXIT:
        _numTranslates = 0;
        _State = STATE_EXIT;
        ReleaseController(_pTargetController, true);
        ReleaseController(_pGunController, true);
        if (!_bCinematicAbort)
            StartRadioCinematic(_pStrikeLeader, CRC("AIRSTRIKE_StrikeDone"));
        break;
    case STATE_EXIT:
        if (_numTranslates < _reqTranslates) {
            _numTranslates++;
            pMover->StartAnimation(_cExitAnim, false, 0.0f, 1.0f);
            break;
        }
        pMover->Activate(false);
        _State = STATE_OFF;
        ReleaseObject(_pWind);
        ReleaseController(_pChopperController, true);
        if (bDragon)
            _pDragon->SetHidden(true);
        else
            _pHelicopter->SetHidden(true);
        break;
    default:
        break;
    }
    return true;
}

void CAirstrikeChopper::AttachHelicopter() {
    ZeroBaseNode *pJoint = _pAnimProp->Find(CRC("Helicopter_animated_joint"));
    if (!pJoint)
        pJoint = _pAnimProp->Find(CRC("Joint4"));
    _pHelicopter->Attach(static_cast<ZeroObject *>(pJoint));
    _pHelicopter->SetLocalMatrix(GetIdentityMatrix());
    _pHelicopter->UpdateWorldMatrix(true);
}

void CAirstrikeChopper::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (_pAnimProp)
        _pAnimProp->AnimLoadSave(pStream, pass);
    if (_pDragon)
        _pDragon->AnimLoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBits(static_cast<uint32_t>(AirstrikeInventories.GetCount()) & 0xff, 8);
        for (auto *pNode = AirstrikeInventories.first; pNode; pNode = pNode->next) {
            pStream->WriteCRC(pNode->info.cFaction);
            pStream->WriteBits(static_cast<uint32_t>(pNode->info.numAirstrikes) & 0xff, 8);
        }
        pStream->WriteBits(_State, 8);
        pStream->WriteVector3(_vStrikeTarget);
        CLoadSave::SavePtr(pStream, _pStrikeLeader);
        pStream->WriteBit(_pWind != nullptr);
        pStream->WriteBit(_pFire != nullptr);
        pStream->WriteBit(_bCinematicAbort);
        if (_pAnimProp)
            pStream->WriteMatrix(_pAnimProp->_LocalMtx);
        if (_pDragon)
            pStream->WriteMatrix(_pDragon->_LocalMtx);
        for (int i : {_numTranslates, _reqTranslates, _numLoops, _reqLoops})
            pStream->WriteBits(static_cast<uint32_t>(i) & 0xff, 8);
        for (float f : {_fTimeTillExplosion, _fBulletTime, _fBladeRot, _fCurFireTime})
            pStream->WriteF32(f);
        pStream->WriteBit(_bWasFiring);
        pStream->WriteVector3(_vCurrTarget);
        pStream->WriteBits(static_cast<uint32_t>(_totalKillProps) & 0xff, 8);
        pStream->WriteBits(static_cast<uint32_t>(_KillProps.GetCount()) & 0xff, 8);
        for (auto *pNode = _KillProps.first; pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info->id);
        pStream->WriteBits(static_cast<uint32_t>(_totalKillTargets) & 0xff, 8);
        pStream->WriteBits(static_cast<uint32_t>(_KillTargets.GetCount()) & 0xff, 8);
        for (auto *pNode = _KillTargets.first; pNode; pNode = pNode->next)
            CLoadSave::SavePtr(pStream, pNode->info);
        pStream->WriteBit(_pTargetController != nullptr);
        pStream->WriteBit(_pGunController != nullptr);
        pStream->WriteBit(_pChopperController != nullptr);
    } else if (pass == LSP_LOAD) {
        for (uint32_t n = pStream->ReadBits(8); n; n--) {
            const CRC cFaction = pStream->ReadCRC();
            AirstrikeInventories.Append(CAirstrikeInventory{cFaction, static_cast<int>(pStream->ReadBits(8))});
        }
        _State = static_cast<TAirstrikeState>(pStream->ReadBits(8));
        _vStrikeTarget = pStream->ReadVector3();
        _pStrikeLeader = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        if (pStream->ReadBit()) {
            _pWind = CParticleManager::Get().CreateHelicopterWind(
                    ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), WIND_RADIUS);
            if (_pWind)
                _pWind->AddRef();
        }
        if (pStream->ReadBit()) {
            ReleaseObject(_pFire);
            _pFire = CParticleManager::Get().CreateEffect(CRC("Dragon_fire"), _pGun, ZeroVector3(0.0f, 0.0f, 0.0f));
            if (_pFire)
                _pFire->AddRef();
        }
        _bCinematicAbort = pStream->ReadBit();
        if (_pAnimProp)
            _pAnimProp->SetLocalMatrix(pStream->ReadMatrix());
        if (_pDragon)
            _pDragon->SetLocalMatrix(pStream->ReadMatrix());
        for (int *p : {&_numTranslates, &_reqTranslates, &_numLoops, &_reqLoops})
            *p = static_cast<int>(pStream->ReadBits(8));
        for (float *p : {&_fTimeTillExplosion, &_fBulletTime, &_fBladeRot, &_fCurFireTime})
            *p = pStream->ReadF32();
        _bWasFiring = pStream->ReadBit();
        _vCurrTarget = pStream->ReadVector3();
        _totalKillProps = static_cast<int>(pStream->ReadBits(8));
        for (uint32_t n = pStream->ReadBits(8); n; n--)
            _KillProps.Append(CPropManager::Get().FindProp(pStream->ReadCRC()));
        _totalKillTargets = static_cast<int>(pStream->ReadBits(8));
        for (uint32_t n = pStream->ReadBits(8); n; n--)
            _KillTargets.Append(static_cast<CCore *>(CLoadSave::LoadPtr(pStream)));
        if (pStream->ReadBit())
            _pTargetController = nullptr;
        if (pStream->ReadBit()) {
            _pGunController = _pChopperSource->PlayControlled(_cGunSound);
            // (the original stops the target's sound here, which it has just cleared)
            if (!_bWasFiring && _pGunController)
                _pGunController->Stop(true);
        }
        if (pStream->ReadBit())
            _pChopperController = _pChopperSource->PlayControlled(_cChopperSound);
    }
}

bool CAirstrikeChopper::IsCloodged() {
    return _bUseDragon;  // inlined
}

bool CAirstrikeChopper::InLevel() {
    return _bSetup;  // inlined
}

bool CAirstrikeChopper::IsAirstriking() {
    return _State != STATE_OFF;  // inlined
}

CAirstrikeChopper &CAirstrikeChopper::Get() {
    static CAirstrikeChopper s_get;
    return s_get;
}

}  // namespace fswth
