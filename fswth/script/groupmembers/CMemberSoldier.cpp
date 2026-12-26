#include "fswth/script/groupmembers/CMemberSoldier.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierEquipStationaryAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierPeekAction.h"
#include "fswth/ai/actions/CAISoldierPickupAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierUseCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupBlackboard.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CNPCBehavior.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/groupai/membergoals/CMG_Root.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CDeathImminentTrigger.h"
#include "fswth/script/triggers/CDownTrigger.h"
#include "fswth/script/triggers/CFlankedTrigger.h"
#include "fswth/script/triggers/CGrenadeDetectTrigger.h"
#include "fswth/script/triggers/CLDRTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

// Enemies this near and this far get a grenade.
constexpr float kMinGrenadeRange = 10.0f, kMaxGrenadeRange = 30.0f;

static float Length(const ZeroVector3 &d) {
    return Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

static CTrigger Timer(float fTime) {
    return CTimerTrigger::CreateTrigger(fTime, false, true, false);
}

template <class Action, class Setup>
static CAIActionHandle Alloc(Setup &setup) {
    return CAIResourceManager::Get().AllocAction(static_cast<Action *>(nullptr), &setup);
}

static void KillActorActions(CAIActor *pActor) {
    if (pActor)
        pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
}

// A frag grenade of the man's own, taken from his belt.
static void ThrowFragGrenade(CMemberSoldier *pMember, const ZeroVector3 &vTarget) {
    CHuman *pHuman = static_cast<CAISoldier *>(pMember->_pActor)->_pSoldier;
    if (pHuman->GetInventory()->GetAmmo(AMMO_FRAGGRENADE, 1) && pMember->_bUseGrenades)
        pMember->AimAndThrowGrenade(vTarget, GRENADE_FRAG);
}

// Whether the cover may be looked for in the area of the order: the man stands in it, nobody has seen anyone, or he sprints there.
static bool CanUseOrderArea(CMemberSoldier *pMember) {
    const bool bThreat = pMember->_pActor->_ThreatTracker.ForceChooseThreat() || pMember->QG_GetGroupThreat();
    CGroupOrder order = pMember->GetCurrentOrder();
    return !order._bUseSearchArea || order._searchArea.PointInBox(pMember->GetPosition()) ||
            order._eMovementSpeed == CGroupOrder::MOVEMENT_SPRINT || !bThreat;
}

// Goes to the cover the action finds, unless it lies too close to an enemy.
static bool TakeCover(CMemberSoldier *pMember, CAISoldierTakeCoverActionSetup &setup) {
    CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
    auto *pCover =
            static_cast<CAISoldierTakeCoverAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH));
    if (!pCover)
        return false;
    if (pMember->PositionIsInLDR(pCover->_CoverPos)) {
        KillActorActions(pMember->_pActor);
        return false;
    }
    pMember->_vDestination = pCover->_CoverPos;
    pMember->_pActor->QueueAction(coverActionH, AQT_ANYMISC, nullptr, false);
    return pCover->_bFoundCover;
}

static bool FindCover(CAISoldierTakeCoverActionSetup &setup, ZeroVector3 &vCoverPosOut) {
    CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
    auto *pCover =
            static_cast<CAISoldierTakeCoverAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH));
    if (!pCover)
        return false;
    vCoverPosOut = pCover->_CoverPos;
    pCover->End(AER_ABORTED_CANCEL);
    return true;
}

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberSoldier> g_CMemberSoldier("CMemberSoldier");
CRC CMemberSoldier::crcOnIdle = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnIdle,
        CRC("CMemberSoldier::OnIdle"));
CRC CMemberSoldier::crcOnFlanked = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnFlanked,
        CRC("CMemberSoldier::OnFlanked"));
CRC CMemberSoldier::crcOnGrenadeDetected = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnGrenadeDetected,
        CRC("CMemberSoldier::OnGrenadeDetected"));
CRC CMemberSoldier::crcOnEnemyClose = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnEnemyClose,
        CRC("CMemberSoldier::OnEnemyClose"));
CRC CMemberSoldier::crcOnKeepMoving = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnKeepMoving,
        CRC("CMemberSoldier::OnKeepMoving"));
CRC CMemberSoldier::crcOnMoveToSearchArea = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnMoveToSearchArea, CRC("CMemberSoldier::OnMoveToSearchArea"));
CRC CMemberSoldier::crcOnDown = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnDown,
        CRC("CMemberSoldier::OnDown"));
CRC CMemberSoldier::crcOnFallback = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnFallback,
        CRC("CMemberSoldier::OnFallback"));
CRC CMemberSoldier::crcOnDeathImminent = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnDeathImminent,
        CRC("CMemberSoldier::OnDeathImminent"));
CRC CMemberSoldier::crcOnHACK = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnHACK,
        CRC("CMemberSoldier::OnHACK"));
CRC CMemberSoldier::crcOnStealDespawn = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnStealDespawn,
        CRC("CMemberSoldier::OnStealDespawn"));
CRC CMemberSoldier::crcOnPauseAIUntilIdle = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::OnPauseAIUntilIdle, CRC("CMemberSoldier::OnPauseAIUntilIdle"));
CRC CMemberSoldier::crcUpdateGoal = RegisterScriptAction<CMemberSoldier>(&CMemberSoldier::UpdateGoal,
        CRC("CMemberSoldier::UpdateGoal"));
[[maybe_unused]] static CRC NORMAL_ORDER("Normal");
[[maybe_unused]] static CRC FOLLOW_ORDER("Follow");
[[maybe_unused]] static CRC AIMATLAST_ORDER("AimAtLast");
[[maybe_unused]] static CRC POSSE("Posse");
const int CMemberSoldier::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberSoldier::LoadSaveCreateInstance, "CMemberSoldier");

// What a man of a posse is told: advance, engage and look after yourself as usual.
static CGroupOrder PosseOrder() {
    CGroupOrder order;
    order._bCustomOrder = true;
    order._cAdvance = NORMAL_ORDER;
    order._cEngage = NORMAL_ORDER;
    order._cSelfPres = NORMAL_ORDER;
    order._cSearch = AIMATLAST_ORDER;
    order._cOrderName = POSSE;
    return order;
}

CMemberSoldier::CMemberSoldier() {
    _prePosseOrder.ClearData();
    _fMaxGroupRadius = 20.0f;
    _fCoverSearchRadius = 20.0f;
    _iCurrentPathPoint = -1;
    _vDestination = ZeroVector3(0.0f, -1000.0f, 0.0f);
    _fDeathDetectionTime = 1.0f;
    _fGrenadeThrowRange = 30.0f;
    _bFlankWithoutOfficer = false;
    _pLastTarget = nullptr;
    _bNewOrder = false;
    _pPrimaryGoal = nullptr;
    _iUpdateGoalCount = 0;
    _bUseGrenades = true;
    _fEnemyReactionDistance = 9.0f;
    _fGrenadeReactionDistance = 20.0f;
    _fFlankedReactionDelay = 0.0f;
    _fDeathImminentReactionDelay = 0.0f;
    _fLDRReactionDelay = 0.0f;
    _fGrenadeReactionDelay = 0.0f;
    _prePosseGroup = CRC();
    _bInitialized = false;
    _fInitialGoalUpdateTime = 0.0f;
}

CMemberSoldier::~CMemberSoldier() {
    delete _pPrimaryGoal;
    _pPrimaryGoal = nullptr;
}

void CMemberSoldier::PauseAI() {
    if (_bIsSpawning) {
        HUDFacade::SoldierSpawned(GetCore(), false);
        _bIsSpawning = false;
    }
    ClearSpawningFlags();
    if (_eController != CONTROLLER_HUMAN)
        KillActorActions(_pActor);
    KillAllScriptActions(this);
    static_cast<CAISoldier *>(_pActor)->_bSelfPreservationLockout = false;
}

bool CMemberSoldier::Setup() {
    return true;
}

void CMemberSoldier::UnpauseAI() {
    if (_bIsDespawning || _bIsSpawning || _bIsPreDespawning)
        return;
    KillAllScriptActions(this);
    if (_pActor->IsBusy() || (_pActor->GetTeam() && _pActor->GetTeam()->IsBusy()))
        ResetIdleTrigger(0.0f);
    else
        OnIdle();
    CGroup *pGroup = GetGroup();
    static_cast<CAISoldier *>(_pActor)->_bSelfPreservationLockout = !(pGroup && pGroup->_bFireteam);
}

void CMemberSoldier::PauseAIUntilIdle() {
    if (_eController != CONTROLLER_COMPUTER)
        return;
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnPauseAIUntilIdle, Timer(1.0f), 0.0f);
}

void CMemberSoldier::StartCoverFire(CAIActor *pActor) {
    if (!pActor || static_cast<CAISoldier *>(_pActor)->_bMoving || !_pActor->_ThreatTracker.FindThreatByActor(pActor))
        return;
    KillAllScriptActions(this);
    KillActorActions(_pActor);
    CreateScriptAction(this, crcOnIdle, Timer(4.0f), 0.0f);
}

void CMemberSoldier::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CGroupMemberScript::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        _hEngaging.LoadSave(pStream, LSP_SAVE);
        _hAvoidingVehicle.LoadSave(pStream, LSP_SAVE);
        _bInitialized = false;
    } else if (pass == LSP_LOAD) {
        Setup();
        _hEngaging.LoadSave(pStream, LSP_LOAD);
        _hAvoidingVehicle.LoadSave(pStream, LSP_LOAD);
        _bInitialized = false;
    }
}

void CMemberSoldier::ParseLine(const char *sToken, char *buf) {}

bool CMemberSoldier::OnIdle() {
    return !_pActor->IsOut() && Idle();
}

bool CMemberSoldier::OnFlanked() {
    return !_pActor->IsOut() && Flanked();
}

bool CMemberSoldier::OnGrenadeDetected() {
    return !_pActor->IsOut() && GrenadeDetected();
}

bool CMemberSoldier::OnEnemyClose() {
    return !_pActor->IsOut() && EnemyClose();
}

bool CMemberSoldier::OnKeepMoving() {
    return !_pActor->IsOut() && KeepMoving(true);
}

bool CMemberSoldier::OnMoveToSearchArea() {
    return !_pActor->IsOut() && MoveToSearchArea();
}

bool CMemberSoldier::OnDown() {
    return !_pActor->IsOut() && Down();
}

bool CMemberSoldier::OnFallback() {
    return !_pActor->IsOut() && Fallback();
}

bool CMemberSoldier::OnStealDespawn() {
    return !_pActor->IsOut() && StealDespawn();
}

bool CMemberSoldier::OnDeathImminent() {
    return !_pActor->IsOut() && KeepMoving(false);
}

bool CMemberSoldier::Idle() {
    UpdateGoal();
    return false;
}

void CMemberSoldier::SetupGoalTree() {
    delete _pPrimaryGoal;
    _pPrimaryGoal = nullptr;
    if (!GetCurrentOrder()._bCustomOrder)
        return;
    _pPrimaryGoal = new CMG_Root;
    _pPrimaryGoal->Initialize(this, nullptr, GetCurrentOrder());
    _iUpdateGoalCount = 0;
    _fInitialGoalUpdateTime = ZeroTime::GetSimTime().GetTime();
}

void CMemberSoldier::SetupFireSector() {
    CAISoldier *pSoldier = GetSoldierPtr();
    if (CAIResourceManager::Get().GetActionPtrFromHandle(_hFireSector) || pSoldier->HasProjectileWeapon())
        return;
    CAIThreatTracker &tracker = pSoldier->_ThreatTracker;
    const bool bHostileDetected = tracker.ForceChooseThreat() != nullptr;
    CLocator *pLocator = CScriptManager::Get().GetLocator(GetCurrentOrder()._hostileLocator);
    const CGroupOrder order = GetCurrentOrder();
    const bool bInSearchArea = order._bUseSearchArea && ZeroOBB(order._searchArea).PointInBox(GetPosition());

    CAISoldierUseCoverActionSetup setup(pSoldier, COVER_EITHER, false, false, true, nullptr, false, false, false, -1);
    if (bHostileDetected) {
        if (!tracker.ChooseThreat()) {
            setup._ImaginaryThreatPos = tracker.ForceChooseThreat()->_Pos;
            setup._bUseImaginaryThreat = 1;
        }
    } else {
        if (pLocator && (!order._bUseSearchArea || bInSearchArea)) {
            SeekCoverFromPosition(pLocator->_position, SEARCH_NEUTRAL, true, order._bUseSearchArea, false, false);
            return;
        }
        if (!_pLastTarget)
            return;
        if (!_pLastTarget->_pActor) {
            _pLastTarget = nullptr;
            return;
        }
        setup._ImaginaryThreatPos = _pLastTarget->_pActor->GetEyePos(false, false);
        setup._bUseImaginaryThreat = 1;
    }
    _hFireSector = Alloc<CAISoldierUseCoverAction>(setup);
    _pActor->QueueAction(_hFireSector, AQT_DEFAULT, nullptr, false);
}

bool CMemberSoldier::AtMissionArea() {
    return GetCurrentOrder()._searchArea.PointInBox(GetPosition());
}

bool CMemberSoldier::OnHACK() {
    return false;
}

bool CMemberSoldier::OnPauseAIUntilIdle() {
    if (_pActor && _pActor->GetTeam() && _pActor->GetTeam()->IsBusy())
        return true;
    KillAllScriptActions(this);
    ResetIdleTrigger(0.0f);
    return false;
}

bool CMemberSoldier::Flanked() {
    if (!_tFlanked._pExp->GetCore()) {
        KillActorActions(_pActor);
    } else if (_tFlanked._pExp->GetCore()->_coreState == CCore::CSTATE_ACTIVE) {
        UpdateLastTarget();
        ZeroVector3 vThreatPosition = _tFlanked._pExp->GetCore()->_pActor->GetWorldPos();
        vThreatPosition.y = _pActor->GetEyePos(false, false).y;
        if (!SeekCoverFromPosition(vThreatPosition, SEARCH_NEUTRAL, true, false, false, false) &&
                !SeekCoverFromPosition(vThreatPosition, SEARCH_NEUTRAL, false, false, false, false)) {
            const float fDistanceToTarget = Length(vThreatPosition - GetPosition());
            if (fDistanceToTarget > kMinGrenadeRange && fDistanceToTarget < kMaxGrenadeRange)
                ThrowFragGrenade(this, vThreatPosition);
        }
    }
    KillAllScriptActions(this);
    ResetIdleTrigger(0.5f);
    ResetDownTrigger();
    ResetLDRTrigger();
    return false;
}

bool CMemberSoldier::GrenadeDetected() {
    ZeroVector3 vGrenadePos = _tGrenadeDetected._pExp->GetPosition();
    vGrenadePos = _tGrenadeDetected._pExp->GetVector() + vGrenadePos;
    vGrenadePos.y = GetPosition().y;
    SeekCoverFromPosition(vGrenadePos, SEARCH_RETREAT, false, true, false, false);
    const float fRandom = CRandomManager::Get()._aiRand.GetRandCentered();
    KillAllScriptActions(this);
    ResetIdleTrigger(fRandom + fRandom + 3.0f);
    ResetDownTrigger();
    ResetLDRTrigger();
    return false;
}

bool CMemberSoldier::EnemyClose() {
    CCore *pEnemy = _tEnemyProximity._pExp->GetCore();
    if (!pEnemy) {
        KillAllScriptActions(this);
        KillActorActions(_pActor);
        SeekCoverFromPosition(ZeroVector3(0.0f, 0.0f, 1.0f), SEARCH_RETREAT, false, false, false, false);
        ResetIdleTrigger(0.5f);
        ResetDownTrigger();
        return false;
    }
    // A man with a rocket launcher blows himself up.
    if (GetSoldierPtr()->HasProjectileWeapon()) {
        CExplosion::CreateExplosion(_pActor->GetEyePos(false, false), CExplosion::TYPE_RPGGRENADE_GROUND,
                CExplosion::FLAG_ALL, GetCore(), ZeroVector3(0.0f, 0.0f, 0.0f), CRC(), CRC());
        ResetIdleTrigger(0.5f);
        return false;
    }
    ZeroVector3 vEnemyPosition = pEnemy->_pActor->GetWorldPos();
    if (CRulesManager::Get().GetCoverageByPos(GetPosition(), vEnemyPosition, GetSoldierPtr(), nullptr, false, false) ==
                    COVERAGE_FULL &&
            GetSoldierPtr()->_bMoving) {
        KillAllScriptActions(this);
        KillActorActions(_pActor);
        SeekCoverFromPosition(vEnemyPosition, SEARCH_RETREAT, false, false, false, false);
        ResetIdleTrigger(0.5f);
        ResetDownTrigger();
        return false;
    }
    KillAllScriptActions(this);
    KillActorActions(_pActor);
    PointFire(vEnemyPosition, false, false, 0.0f, nullptr, -1, false, false);
    CreateScriptAction(this, crcOnIdle, Timer(5.0f), 0.0f);
    ResetDownTrigger();
    return false;
}

bool CMemberSoldier::KeepMoving(bool bCheckGuts) {
    UpdateLastTarget();
    if (GetCurrentOrder()._eOrderType == CGroupOrder::ORDER_HOLD_STEAL && StealSoldier())
        return false;
    if (GetCurrentOrder()._bUseEmplacedWeapon) {
        if (IsUsingEmplacedWeapon()) {
            CreateScriptAction(this, crcOnIdle, Timer(2.0f), 0.0f);
            return false;
        }
        const CRC cWeaponName = GetCurrentOrder()._cWeaponName;
        CProp *pWeapon = CPropManager::Get().FindProp(cWeaponName);
        bool bCanEquip = true;
        if (GetCurrentOrder()._cManWeaponTriggerName != CRC("<None>")) {
            CTrigger tManWeapon = CScriptManager::Get().CreateTrigger(GetCurrentOrder()._cManWeaponTriggerName);
            bCanEquip = tManWeapon._pExp->Update(0.0f);
        }
        const ZeroVector3 vWeaponPos = pWeapon->GetMountedWeapon()->GetFeetPos().posit___;
        if (QG_UnitsCloserToPosition(vWeaponPos) == 0 && bCanEquip && PositionSafeFromThreats(vWeaponPos)) {
            KillAllScriptActions(this);
            KillAIActions();
            CAISoldierEquipStationaryActionSetup setup(*static_cast<CAISoldier *>(_pActor), cWeaponName, true);
            CAIActionHandle actionH = Alloc<CAISoldierEquipStationaryAction>(setup);
            _pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
            ResetIdleTrigger(0.0f);
            return false;
        }
    }

    bool bLongDistanceMove = false, bNoThreats = false;
    CAISoldier *pTarget = nullptr;
    if (CAIThreat *pThreat = _pActor->_ThreatTracker.ForceChooseThreat(); pThreat && pThreat->_pActor->_pActor)
        pTarget = pThreat->_pActor->_pActor->GetSoldierPtr();
    if (!pTarget && _pLastTarget && _pLastTarget->_pActor && _pLastTarget->_pActor->GetSoldierPtr() &&
            !_pLastTarget->_pActor->IsKOd())
        pTarget = _pLastTarget->GetAISoldier();

    if (pTarget) {
        const ZeroVector3 vTargetPosition = pTarget->GetEyePos(false, false);
        const bool bTargetMoving = pTarget->_pSoldier && pTarget->_pSoldier->IsMoving();
        const float fDistanceToTarget = Length(vTargetPosition - GetPosition());
        if ((_bFlankWithoutOfficer || QG_OfficerPresent()) && !bTargetMoving) {
            if (!SeekCoverFromPosition(vTargetPosition, SEARCH_ADVANCE, true, GetCurrentOrder()._bUseSearchArea,
                        bCheckGuts, false) &&
                    fDistanceToTarget > kMinGrenadeRange && fDistanceToTarget < kMaxGrenadeRange)
                ThrowFragGrenade(this, vTargetPosition);
            if (!PositionInOrderArea(_vDestination))
                KillAIActions();
        } else {
            const bool bMoving = SeekCoverFromPosition(vTargetPosition, SEARCH_ADVANCE, true, true, bCheckGuts, false);
            const bool bInOrderArea = PositionInOrderArea(_vDestination);
            if (!bInOrderArea)
                KillActorActions(_pActor);
            if (!(bInOrderArea && bMoving) && fDistanceToTarget > kMinGrenadeRange &&
                    fDistanceToTarget < kMaxGrenadeRange)
                ThrowFragGrenade(this, vTargetPosition);
        }
    } else {
        bNoThreats = true;
        KillActorActions(_pActor);
        if (CAIActor *pGroupThreat = QG_GetGroupThreat()) {
            if (PositionInOrderArea(pGroupThreat->GetFeetPos())) {
                bLongDistanceMove = LongDistanceMove(pGroupThreat->GetFeetPos());
                if (!bLongDistanceMove)
                    SeekCoverFromPosition(pGroupThreat->GetEyePos(false, false), SEARCH_NEUTRAL, true,
                            GetCurrentOrder()._bUseSearchArea, false, true);
            }
        } else if (CPath *pPath = CScriptManager::Get().GetPath(GetCurrentOrder()._crcPath)) {
            const int iCount = pPath->_kLocatorList.GetCount();
            if (_iCurrentPathPoint >= iCount || _iCurrentPathPoint < 0)
                _iCurrentPathPoint = CRandomManager::Get()._aiRand.GetRand(iCount);
            CLocator *pLocator = pPath->GetLocator(_iCurrentPathPoint);
            if (!pLocator || (_pActor->GetFeetPos() - pLocator->_position).GetLength() <= 5.0f)
                _iCurrentPathPoint = -1;
            pLocator = pPath->GetLocator(_iCurrentPathPoint);
            if (!pLocator) {
                _iCurrentPathPoint = -1;
                KillAIActions();
            } else {
                bLongDistanceMove = LongDistanceMove(pLocator->_position);
                if (!bLongDistanceMove) {
                    const ZeroVector3 vPos = GetPosition();
                    ZeroVector3 vThreat(pLocator->_position.x - vPos.x, pLocator->_position.y + 2.0f,
                            pLocator->_position.z - vPos.z);
                    vThreat.Normalize();
                    vThreat = vThreat * 10.0f + pLocator->_position;
                    if (!SeekCoverAtLocation(pLocator->_position, vThreat, 5.0f))
                        MoveAndPath(pLocator, -1.0f, MOVE_RUN, IDLE_STD, false);
                }
            }
        } else {
            KillActorActions(_pActor);
        }
    }
    KillAllScriptActions(this);
    ResetIdleTrigger(0.5f);
    ResetDownTrigger();
    ResetLDRTrigger();
    if (bLongDistanceMove || bNoThreats)
        ResetFlankedTrigger();
    return false;
}

bool CMemberSoldier::IsUsingEmplacedWeapon() {
    return GetSoldierPtr()->_pSoldier->_IdleReq == IDLE_GNR;
}

bool CMemberSoldier::MoveToSearchArea() {
    CAIThreat *pThreat = _pActor->_ThreatTracker.ForceChooseThreat();
    CAIActor *pGroupThreat = QG_GetGroupThreat();
    if ((pThreat || pGroupThreat) && GetCurrentOrder()._eMovementSpeed == CGroupOrder::MOVEMENT_SLOWENGAGE)
        return false;
    KillActorActions(_pActor);
    KillAllScriptActions(this);
    ZeroVector3 vCoverFrom = _pActor->GetEyePos(false, false);
    if (CLocator *pLocator = CScriptManager::Get().GetLocator(GetCurrentOrder()._hostileLocator))
        vCoverFrom = pLocator->_position;
    if (GetCurrentOrder()._eMovementSpeed == CGroupOrder::MOVEMENT_SPRINT) {
        SeekCoverFromPosition(vCoverFrom, SEARCH_NEUTRAL, false, true, false, false);
    } else {
        const ZeroOBB area = GetCurrentOrder()._searchArea;
        ZeroVector3 vAreaCenter = area.posit___;
        CAISoldierTakeCoverActionSetup setup(static_cast<CAISoldier *>(_pActor), CAITakeCoverSearchShape(area), false,
                &vAreaCenter, nullptr, COVER_EITHER, false, true, false, nullptr, nullptr, false, false, &vCoverFrom,
                SEARCH_NEUTRAL, false, 0.0f, 0);
        CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
        if (auto *pCover = static_cast<CAISoldierTakeCoverAction *>(
                    CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH))) {
            KillActorActions(_pActor);
            const ZeroVector3 vCoverPos = pCover->_CoverPos;
            if (!LongDistanceMove(vCoverPos)) {
                if (CLocator *pLocator = CScriptManager::Get().GetLocator(GetCurrentOrder()._hostileLocator))
                    vCoverFrom = pLocator->_position;
                if (!SeekCoverFromPosition(vCoverFrom, SEARCH_NEUTRAL, true, GetCurrentOrder()._bUseSearchArea, false,
                            false))
                    SeekCoverFromPosition(vCoverFrom, SEARCH_NEUTRAL, false, GetCurrentOrder()._bUseSearchArea, false,
                            false);
            }
        }
    }
    ResetIdleTrigger(0.5f);
    ResetDownTrigger();
    ResetLDRTrigger();
    return false;
}

bool CMemberSoldier::Down() {
    KillActorActions(_pActor);
    KillAllScriptActions(this);
    _bDead = true;
    return false;
}

bool CMemberSoldier::Fallback() {
    KillActorActions(_pActor);
    KillAllScriptActions(this);
    CAIThreat *pThreat = _pActor->_ThreatTracker.ForceChooseThreat();
    if (pThreat && pThreat->_Radius == 0.0f && !pThreat->_bTargetLost) {
        SuppressiveFire(pThreat->_pActor->_pActor->GetFeetPos(), true, 0.0f, -1, false, 0.0f, false);
        CreateScriptAction(this, crcOnIdle, Timer(5.0f), 0.0f);
        ResetDownTrigger();
        ResetLDRTrigger();
        return false;
    }
    MoveToSearchArea();
    return false;
}

void CMemberSoldier::FleeFromPoint(ZeroVector3 vFleeFromPosition) {
    SeekCoverFromPosition(vFleeFromPosition, SEARCH_RETREAT, false, true, false, false);
}

bool CMemberSoldier::SeekCoverFromPosition(ZeroVector3 vPosition, TSearchType kSearchType, bool bFiringPosition,
        bool bUseOrderSearchArea, bool bCheckHostilityLevel, bool) {
    float fMinRadius = 0.0f;
    if (kSearchType == SEARCH_ADVANCE)
        fMinRadius = 6.0f;
    else if (kSearchType == SEARCH_RETREAT)
        fMinRadius = 8.0f;
    KillActorActions(_pActor);
    ZeroVector3 vCenter = GetCoverSearchCenter(bUseOrderSearchArea);
    CAISoldierTakeCoverActionSetup setup(static_cast<CAISoldier *>(_pActor),
            GetCoverSearchShape(bUseOrderSearchArea, true), false, &vCenter, nullptr, COVER_EITHER, false, true, false,
            nullptr, nullptr, false, bFiringPosition, &vPosition, kSearchType, true, fMinRadius, 0);
    setup._iCustomSearchFlags = 2;  // not where another one is going already
    CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
    auto *pCover =
            static_cast<CAISoldierTakeCoverAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH));
    if (!pCover)
        return false;
    const ZeroVector3 vCoverPos = pCover->_CoverPos;
    if (bCheckHostilityLevel && !PositionNaked(vCoverPos)) {
        KillActorActions(_pActor);
        return false;
    }
    _pActor->QueueAction(coverActionH, AQT_ANYMISC, nullptr, false);
    if (CGroup *pGroup = GetGroup())
        pGroup->_Blackboard.ReportMovement(GetCore(), vCoverPos);
    return pCover->_bFoundCover;
}

bool CMemberSoldier::SeekCoverInDirection(ZeroVector3 vDirection, ZeroVector3 vEnemyPosition) {
    KillActorActions(_pActor);
    CAISoldierTakeCoverActionSetup setup(static_cast<CAISoldier *>(_pActor), CAITakeCoverSearchShape(vDirection, 8.0f),
            false, nullptr, nullptr, COVER_EITHER, false, true, false, nullptr, nullptr, false, true, &vEnemyPosition,
            SEARCH_FORWARD, false, 2.0f, 0);
    return TakeCover(this, setup);
}

bool CMemberSoldier::SeekCoverAtLocation(ZeroVector3 vTargetPosition, ZeroVector3 vEnemyPosition,
        float fDistanceFromPosition) {
    KillActorActions(_pActor);
    CAISoldierTakeCoverActionSetup setup(static_cast<CAISoldier *>(_pActor),
            CAITakeCoverSearchShape(fDistanceFromPosition), false, &vTargetPosition, nullptr, COVER_EITHER, false, true,
            false, nullptr, nullptr, false, true, &vEnemyPosition, SEARCH_CLOSEST, false, 0.0f, 0);
    return TakeCover(this, setup);
}

bool CMemberSoldier::LongDistanceMove(const ZeroVector3 &vDestination) {
    KillActorActions(_pActor);
    ZeroVector3 vCoverFrom = _pActor->GetEyePos(false, false);
    if (CLocator *pLocator = CScriptManager::Get().GetLocator(GetCurrentOrder()._hostileLocator)) {
        vCoverFrom = pLocator->_position;
        vCoverFrom.y += 3.0f;
    }
    ZeroVector3 vStart = GetPosition(), vEnd = vDestination;
    CAIPath path;
    const auto searchResult = CAIPathfinder::Get().Pathfind(&vStart, &vEnd, &path, GetCore(), true, false, nullptr,
            nullptr, nullptr, 0.0f, GRAPH_PEOPLE, false, nullptr);
    ZeroList<ZeroVector3> pointList;
    path.GetPointPath(pointList);

    // Goes on along the path to the first corner more than 5 m away, and looks round it.
    bool bMoving = false;
    ZeroVector3 vMoveTo = vDestination, vFinalDir(1.0f, 0.0f, 0.0f), vPrev = vStart;
    float fLength = 0.0f;
    CAICellmap::TPosCode posCode = CAICellmap::POS_COUNT;
    for (auto it = pointList.GetHead(); it; it++) {
        vMoveTo = *it;
        const ZeroVector3 d = vMoveTo - vPrev;
        fLength = Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z) + fLength;
        CAICellEdge *pEdge = nullptr;
        bool bHighVertex = false;
        CAICellmap::Get().GetEdgeDataNearPoint(vMoveTo, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge,
                &posCode, &bHighVertex, nullptr);
        if (fLength > 30.0f)
            break;
        if (posCode != CAICellmap::POS_CORNER || fLength <= 5.0f) {
            vPrev = vMoveTo;
            continue;
        }
        if (pEdge) {
            vFinalDir = Normalize(pEdge->_v2 - pEdge->_v1);
            if (!bHighVertex)
                vFinalDir = vFinalDir * -1.0f;
        }
        _vDestination = vMoveTo;
        CAIManager::Get().SnapPoint(vMoveTo, pEdge ? pEdge->_v2 - pEdge->_v1 : ZeroVector3(0.0f, 0.0f, 0.0f));
        KillActorActions(_pActor);
        CAISoldierPathActionSetup setup(*static_cast<CAISoldier *>(_pActor), vMoveTo, vFinalDir, MOVE_RUN, IDLE_KNL,
                false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle moveActionH = Alloc<CAISoldierPathAction>(setup);
        const TAIActionQueueType queue = _pActor->QueueAction(moveActionH, AQT_DEFAULT, nullptr, false);
        CAISoldierPeekActionSetup peek(static_cast<CAISoldier *>(_pActor), vMoveTo);
        CAIActionHandle peekActionH = Alloc<CAISoldierPeekAction>(peek);
        _pActor->QueueAction(peekActionH, queue, nullptr, false);
        bMoving = true;
        break;
    }
    if (searchResult == CAIAStar<unsigned short>::SEARCH_TRIVIAL || Length(vMoveTo - vDestination) < 10.0f)
        return false;
    return bMoving || SeekCoverAtLocation(vMoveTo, vCoverFrom, 15.0f);
}

void CMemberSoldier::ResetIdleTrigger(float fDelay) {
    _tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnIdle, !_tBusy, fDelay);
}

void CMemberSoldier::ResetDownTrigger() {
    _tDown = CDownTrigger::CreateTrigger(GetCore());
    CreateScriptAction(this, crcOnDown, _tDown, 0.0f);
}

void CMemberSoldier::ResetLDRTrigger() {
    _tEnemyProximity = CLDRTrigger::CreateTrigger(GetCore(), 1u);
    CreateScriptAction(this, crcOnEnemyClose, _tEnemyProximity, 0.0f);
}

void CMemberSoldier::ResetKeepMovingTrigger() {
    float fIdleWait = 8.0f;
    if (GetCurrentOrder()._bUseEmplacedWeapon)
        fIdleWait = 2.0f;
    else if (GetSoldierPtr()->_ThreatTracker.ForceChooseThreat())
        fIdleWait = CRandomManager::Get()._aiRand.GetRandFloat() * 5.0f + 5.0f;
    if (_bNewOrder)
        fIdleWait = 0.0f;
    CreateScriptAction(this, crcOnKeepMoving, Timer(fIdleWait), 0.0f);
    _bNewOrder = false;
}

void CMemberSoldier::ResetGrenadeDetectedTrigger() {
    _tGrenadeDetected = CGrenadeDetectTrigger::CreateTrigger(GetCore(), 1u, _fGrenadeReactionDistance, false);
    CreateScriptAction(this, crcOnGrenadeDetected, _tGrenadeDetected, _fGrenadeReactionDelay);
}

void CMemberSoldier::ResetDeathImminentTrigger() {
    CreateScriptAction(this, crcOnDeathImminent,
            CDeathImminentTrigger::CreateTrigger(GetCore(), _fDeathDetectionTime), _fDeathImminentReactionDelay);
}

void CMemberSoldier::ResetFlankedTrigger() {
    _tFlanked = CFlankedTrigger::CreateTrigger(GetCore());
    CreateScriptAction(this, crcOnFlanked, _tFlanked, _fFlankedReactionDelay);
}

void CMemberSoldier::ChangeBehavior(CNPCBehavior *pNew) {
    KillBehavior();
    if (pNew) {
        pNew->_pCore = GetCore();
        SetController(CONTROLLER_SCRIPT);
    }
    KillActorActions(_pActor);
    KillAllScriptActions(this);
}

void CMemberSoldier::SetBehavior(CNPCBehavior *pNewBehavior) {
    KillBehavior();
    _pBehavior = pNewBehavior;
    if (pNewBehavior)
        SetController(CONTROLLER_SCRIPT);
    KillActorActions(_pActor);
    KillAllScriptActions(this);
}

void CMemberSoldier::KillBehavior() {
    if (_pBehavior) {
        _pBehavior->Kill();
        _pBehavior = nullptr;
    }
}

bool CMemberSoldier::Spawn() {
    CGroupMemberScript::Spawn();
    _pLastTarget = nullptr;
    ResetIdleTrigger(0.0f);
    ResetLDRTrigger();
    _bNewOrder = true;
    return false;
}

float CMemberSoldier::GetGutsFactor() {
    return CAITuning::Get().GRP_ELITE_GUTS;
}

bool CMemberSoldier::StealSoldier() {
    KillAllScriptActions(this);
    KillActorActions(_pActor);
    CGroupMemberScript *pDowned = CSpawnManager::Get().GetNearestDownAndScreaming(GetPosition());
    if (!pDowned)
        return false;
    CCore *pBody = pDowned->GetCore();
    CAISoldierPickupActionSetup setup(GetSoldierPtr(), pBody, false);
    if (!pBody || !GetSoldierPtr())
        return false;
    CAIActionHandle actionH = Alloc<CAISoldierPickupAction>(setup);
    if (CAIResourceManager::Get().GetActionPtrFromHandle(actionH)) {
        GetSoldierPtr()->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
        CreateScriptAction(this, crcOnStealDespawn, CActionTrigger::CreateTrigger(actionH), 0.0f);
        ResetDownTrigger();
        ResetLDRTrigger();
        return true;
    }
    KillActorActions(_pActor);
    ResetDownTrigger();
    ResetIdleTrigger(0.5f);
    ResetLDRTrigger();
    return false;
}

bool CMemberSoldier::StealDespawn() {
    if (!_pActor || !IsActive())
        return false;
    CLocator *pLocator = CSpawnManager::Get().FindNearestSpawnLocator(GetPosition());
    if (!pLocator)
        return false;
    KillActorActions(_pActor);
    KillAllScriptActions(this);
    const ZeroVector3 vDespawnPoint = pLocator->_position;
    CAISoldierPathActionSetup setup(*static_cast<CAISoldier *>(_pActor), vDespawnPoint, ZeroVector3(0.0f, 0.0f, 1.0f),
            MOVE_RSH_CARRY, IDLE_KNL_CARRY, false, nullptr, nullptr, false, false, false, false, false, false, nullptr,
            0.0f);
    CAIActionHandle moveActionH = Alloc<CAISoldierPathAction>(setup);
    _pActor->QueueAction(moveActionH, AQT_DEFAULT, nullptr, false);
    CTrigger busy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnDespawn, !busy, 0.0f);
    ClearSpawningFlags();
    _bIsDespawning = true;
    return false;
}

void CMemberSoldier::UpdateLastTarget() {
    if (!_pActor) {
        _pLastTarget = nullptr;
        return;
    }
    CAIThreat *pThreat = _pActor->_ThreatTracker.ChooseThreat();
    if (!pThreat) {
        pThreat = _pActor->_ThreatTracker.ForceChooseThreat();
        if (!pThreat) {
            if (!_pLastTarget || !_pLastTarget->_pActor || !_pLastTarget->_pActor->GetSoldierPtr())
                return;
            if (!_pLastTarget->_pActor->GetSoldierPtr()->_bActive || _pLastTarget->GetAISoldier()->IsKOd())
                _pLastTarget = nullptr;
            return;
        }
        if (!pThreat->_pActor->_pActor)
            return;
    }
    if (pThreat->_pActor->_pActor->GetSoldierPtr())
        _pLastTarget = pThreat->_pActor->_pActor->_pCore;
}

bool CMemberSoldier::PositionSafeFromThreats(ZeroVector3 vPosition) {
    for (auto it = _pActor->_ThreatTracker._Threats.GetHead(); it; it++) {
        const ZeroVector3 vAttackPos = (*it)._pActor->_pActor->GetFeetPos();
        const TCoverage coverage =
                CRulesManager::Get().GetCoverageByPos(vPosition, vAttackPos, GetSoldierPtr(), nullptr, false, false);
        if (coverage == COVERAGE_NONE || coverage == COVERAGE_PRONE)
            return false;
    }
    return true;
}

void CMemberSoldier::FollowOrder() {
    if (_eController == CONTROLLER_COMPUTER && _pActor && !_pActor->IsDead() && !IsSpawning())
        Idle();
    _bNewOrder = true;
}

void CMemberSoldier::InitializeGroupAI() {
    _tFlanked = CFlankedTrigger::CreateTrigger(GetCore());
    _tGrenadeDetected = CGrenadeDetectTrigger::CreateTrigger(GetCore(), 1u, _fGrenadeReactionDistance, false);
    _tEnemyProximity = CLDRTrigger::CreateTrigger(GetCore(), 1u);
    _tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    _tThreat = CThreatTrigger::CreateTrigger(GetCore());
    _tDeathImminent = CDeathImminentTrigger::CreateTrigger(GetCore(), _fDeathDetectionTime);
    _pActor->_ThreatTracker._Flags |= 0x40;
    _pActor->_ThreatTracker._Flags |= 0x80;
    if (GetCurrentOrder()._bCustomOrder)
        SetupGoalTree();
    _bInitialized = true;
}

bool CMemberSoldier::UpdateGoal() {
    if (!_bInitialized)
        InitializeGroupAI();
    if (!GetCurrentOrder()._bCustomOrder || !_pPrimaryGoal || _pActor->IsOut())
        return false;
    _memberStatus = CMemberStatus();
    _memberStatus._bIsInHoldArea = PositionInOrderArea(GetPosition());
    KillAllScriptActions(this);
    _pPrimaryGoal->Relevance(_memberStatus);
    _pPrimaryGoal->Execute();
    _iUpdateGoalCount++;
    return false;
}

bool CMemberSoldier::FindCoverInArea(const ZeroOBB &searchArea, ZeroVector3 vCoverFrom, ZeroVector3 &vCoverPosOut) {
    ZeroVector3 vAreaCenter = searchArea.posit___;
    CAISoldierTakeCoverActionSetup setup(static_cast<CAISoldier *>(_pActor), CAITakeCoverSearchShape(searchArea), false,
            &vAreaCenter, nullptr, COVER_EITHER, false, true, false, nullptr, nullptr, false, false, &vCoverFrom,
            SEARCH_NEUTRAL, false, 0.0f, 0);
    return FindCover(setup, vCoverPosOut);
}

bool CMemberSoldier::FindCoverInArea(ZeroVector3 vCenter, float fRadius, ZeroVector3 vCoverFrom,
        ZeroVector3 &vCoverPosOut) {
    CAISoldierTakeCoverActionSetup setup(static_cast<CAISoldier *>(_pActor), CAITakeCoverSearchShape(fRadius), false,
            &vCenter, nullptr, COVER_EITHER, false, true, false, nullptr, nullptr, false, false, &vCoverFrom,
            SEARCH_NEUTRAL, false, 0.0f, 0);
    return FindCover(setup, vCoverPosOut);
}

bool CMemberSoldier::PositionInAirStrike(const ZeroVector3 &vPos) {
    CGroup *pGroup = GetGroup();
    if (!pGroup)
        return false;
    ZeroList<CGroupMessage> msgsOut;
    for (auto it = pGroup->_Blackboard._messageList.GetHead(); it; it++)
        if ((*it)._messageType == CGroupMessage::GM_AIRSTRIKE)
            msgsOut.Append(*it);
    for (auto it = msgsOut.GetHead(); it; it++) {
        const float dx = (*it)._vTargetPosition.x - vPos.x, dz = (*it)._vTargetPosition.z - vPos.z;
        const float fAge = ZeroTime::GetSimTime().GetTime() - (*it)._fMessageTime;
        if (Zero_sqrt(dx * dx + dz * dz) < 20.0f && fAge <= 40.0f && fAge > 5.0f)
            return true;
    }
    return false;
}

float CMemberSoldier::GetMyLDR() {
    return _fEnemyReactionDistance;
}

int CMemberSoldier::GetPathNodeByPosition(CPath *pPath, float fCloseDist) {
    const float fCloseDistSq = fCloseDist * fCloseDist;
    const ZeroVector3 vPosition = _pActor->GetFeetPos();
    if (!pPath)
        return -1;
    int iNode = -1;
    float fDistToCloseNode = 100.0f;
    for (int i = 0; i < pPath->_kLocatorList.GetCount(); i++) {
        const ZeroVector3 &vDest = pPath->GetLocator(i)->_position;
        const float dz = vDest.z - vPosition.z, dx = vDest.x - vPosition.x;
        const float fDistSq = dx * dx + dz * dz;
        if (fDistSq <= fCloseDistSq && (fDistSq < fDistToCloseNode || iNode == -1)) {
            iNode = i;
            fDistToCloseNode = fDistSq;
        }
    }
    return iNode;
}

int CMemberSoldier::GetClosestPathNode(CPath *pPath, const ZeroVector3 &vPos) {
    if (!pPath)
        return -1;
    int iNode = -1;
    float fCurrentLengthSq = 10000.0f;
    for (int i = 0; i < pPath->_kLocatorList.GetCount(); i++) {
        const ZeroVector3 &vNode = pPath->GetLocator(i)->_position;
        const float dz = vNode.z - vPos.z, dx = vNode.x - vPos.x;
        const float fLengthSq = dx * dx + dz * dz;
        if (fLengthSq < fCurrentLengthSq || iNode == -1) {
            iNode = i;
            fCurrentLengthSq = fLengthSq;
        }
    }
    return iNode;
}

CProjectile *CMemberSoldier::FindNearestHostileGrenade() {
    CProjectile *pClosest = nullptr;
    float fClosestDist = 20.0f;
    for (auto it = CProjectileManager::Get()._kProjectiles.GetHead(); it;) {
        CProjectile *pProjectile = *it++;
        CAISoldier *pOwner = pProjectile->_pOwner && pProjectile->_pOwner->_pActor
                ? pProjectile->_pOwner->_pActor->GetSoldierPtr()
                : nullptr;
        if (!pOwner ||
                (pProjectile->_eType != CProjectile::PR_HANDGRENADE && pProjectile->_eType != CProjectile::PR_M4GRENADE &&
                        pProjectile->_eType != CProjectile::PR_SMOKEGRENADE) ||
                !GetSoldierPtr()->TakesFireFrom(*pOwner, BT_NORMAL) || pProjectile->_kDir.y >= 0.0f || pProjectile->_bFrozen)
            continue;
        const ZeroVector3 d = pProjectile->_kPos - _pActor->GetFeetPos();
        const float fDiffLength = Zero_sqrt(d.z * d.z + d.y * d.y + d.x * d.x);
        if (fDiffLength < fClosestDist) {
            fClosestDist = fDiffLength;
            pClosest = pProjectile;
        }
    }
    return pClosest;
}

CMemberSoldier::TMemberCurrentCover CMemberSoldier::GetCurrentCover() {
    CAIThreat *pThreat = _pActor->_ThreatTracker.ForceChooseThreat();
    if (!pThreat)
        return MC_NONE;
    const ZeroVector3 vThreatPos = pThreat->_Pos;
    CCoverZone *pZone = nullptr;
    const bool bHaveCover = CRulesManager::Get().GetCoverageByPos(_pActor->GetFeetPos(), vThreatPos, GetSoldierPtr(),
                                    &pZone, false, false) > COVERAGE_NONE;
    const bool bLowCover = pZone && pZone->GetEdge(_pActor->GetFeetPos())->IsLowerCoverOrWindow();
    if (!bHaveCover)
        return MC_NONE;
    return bLowCover ? MC_LOW : MC_CORNER;
}

CLocator *CMemberSoldier::GetRandomFiringPosition(CPath *pPath, const ZeroVector3 &vTarget) {
    if (!pPath)
        return nullptr;
    ZeroList<CLocator *> validLocatorList;
    for (int i = 0; i < pPath->_kLocatorList.GetCount(); i++) {
        CLocator *pLoc = pPath->GetLocator(i);
        const ZeroVector3 vDest = pLoc->_position;
        ZeroVector3 vDestEyePos = vDest;
        vDestEyePos.y += 0.5f;
        if (PositionClean(vDest) && PositionClear(vDest) && PositionIsFiringPos(vDestEyePos, vTarget))
            validLocatorList.Append(pLoc);
    }
    if (validLocatorList.GetCount() < 1)
        return nullptr;
    auto it = validLocatorList.GetHead();
    for (int i = CRandomManager::Get()._aiRand.GetRand(validLocatorList.GetCount()); i > 0; i--)
        it++;
    return *it;
}

CLocator *CMemberSoldier::GetClosestFiringPosition(CPath *pPath, const ZeroVector3 &vTarget) {
    if (!pPath)
        return nullptr;
    CLocator *pSelected = nullptr;
    float fSelectedLength = 1000.0f;
    const ZeroVector3 vCurrentPos = _pActor->GetFeetPos();
    const int iCount = pPath->_kLocatorList.GetCount();
    for (int i = 0; i < iCount; i++) {
        CLocator *pLoc = pPath->GetLocator(i);
        const ZeroVector3 vDest = pLoc->_position;
        if (!PositionClean(vDest) || !PositionClear(vDest) || !PositionIsFiringPos(vDest, vTarget))
            continue;
        const ZeroVector3 d = pLoc->_position - vCurrentPos;
        const float fLength = Zero_sqrt(d.z * d.z + d.y * d.y + d.x * d.x);
        if (fLength < fSelectedLength || !pSelected) {
            pSelected = pLoc;
            fSelectedLength = fLength;
        }
    }
    return pSelected;
}

void CMemberSoldier::AddGroupThreatsToTracker() {
    CGroup *pGroup = GetGroup();
    if (!pGroup)
        return;
    CAIThreatTracker &tracker = _pActor->_ThreatTracker;
    for (auto it = pGroup->_memberList.GetHead(); it; it++) {
        CAIActor *pMember = (*it)->_pActor;
        if (!pMember || !pMember->GetSoldierPtr())
            continue;
        CAIThreat *pThreat = pMember->_ThreatTracker.ChooseThreat();
        if (!pThreat || !pThreat->_pActor->_pActor || !_pActor->IsHostileTo(*pThreat->_pActor->_pActor) ||
                tracker.FindThreatByActor(pThreat->_pActor->_pActor))
            continue;
        CAIThreat newThreat(pThreat->_pActor, _pActor->_pCore);
        newThreat.Evaluate(false, false);
        tracker.AddThreat(newThreat, true);
    }
}

void CMemberSoldier::VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents,
        const ZeroMatrix &areaMatrix) {
    if (CAIResourceManager::Get().GetActionPtrFromHandle(_hAvoidingVehicle) || _pActor->IsOut())
        return;
    KillAllScriptActions(this);
    _pActor->VehicleForecast(pVehicle, areaExtents, areaMatrix);
    _hAvoidingVehicle = _pActor->GetClearAction();
    CreateScriptAction(this, crcUpdateGoal, CActionTrigger::CreateTrigger(_hAvoidingVehicle), 1.0f);
}

CAITakeCoverSearchShape CMemberSoldier::GetCoverSearchShape(bool bUseOrderArea, bool bLimitByGuts) {
    if (GetCurrentOrder()._bUseSearchArea && CanUseOrderArea(this) && bUseOrderArea)
        return CAITakeCoverSearchShape(GetCurrentOrder()._searchArea);
    return CAITakeCoverSearchShape(bLimitByGuts ? _pActor->CalcSafeDistance(GetGutsFactor()) : 25.0f);
}

ZeroVector3 CMemberSoldier::GetCoverSearchCenter(bool bUseOrderArea) {
    if (GetCurrentOrder()._bUseSearchArea && CanUseOrderArea(this) && bUseOrderArea)
        return GetCurrentOrder()._searchArea.posit___;
    return _pActor->GetFeetPos();
}

void CMemberSoldier::SetFollow(CCore *pTarget, bool bHumanShield, CRC) {
    if (!pTarget) {
        GetCore()->GiveOrder(_prePosseOrder);
        GetCore()->DetachFromGroup();
        if (CGroup *pGroup = CGroupManager::Get().GetGroup(_prePosseGroup))
            GetCore()->AttachToGroup(pGroup);
        GetCore()->GiveOrder(_prePosseOrder);
        return;
    }
    _prePosseOrder = GetCurrentOrder();
    CGroup *pOldGroup = GetGroup();
    _prePosseGroup = pOldGroup ? pOldGroup->_crcGroupName : CRC();
    GetCore()->DetachFromGroup();
    if (!pTarget->_pCurrentGroup)
        pTarget->AttachToGroup(
                CGroupManager::Get().CreateGroup(CRC(CalcLowerCRC("_Posse", pTarget->_cCoreName.crc))));
    GetCore()->AttachToGroup(pTarget->_pCurrentGroup);
    CGroupOrder followOrder = PosseOrder();
    followOrder._cIdle = FOLLOW_ORDER;
    followOrder._cTargetSoldier = pTarget->_cCoreName;
    GetCore()->GiveOrder(followOrder);
}

void CMemberSoldier::SetHold(ZeroVector3 *pTarget, CCore *pLeader) {
    if (pTarget) {
        CGroupOrder holdOrder = PosseOrder();
        holdOrder._cIdle = NO_VALUE;
        GetCore()->GiveOrder(holdOrder);
        KillAllScriptActions(this);
        KillActorActions(_pActor);
        const ZeroVector3 vPos = _pActor->GetWorldPos();
        ZeroVector3 vEnemyPosition(pTarget->x - vPos.x, 0.0f, pTarget->z - vPos.z);
        vEnemyPosition.Normalize();
        vEnemyPosition.x = pTarget->x + vEnemyPosition.x * 5.0f;
        vEnemyPosition.z = pTarget->z + vEnemyPosition.z * 5.0f;
        vEnemyPosition.y = pTarget->y + 1.0f;
        SeekCoverAtLocation(*pTarget, vEnemyPosition, 13.0f);
        CreateScriptAction(this, crcUpdateGoal, !_tBusy, 0.5f);
    } else if (pLeader) {
        CGroupOrder followOrder = PosseOrder();
        followOrder._cIdle = FOLLOW_ORDER;
        followOrder._cTargetSoldier = pLeader->_cCoreName;
        GetCore()->GiveOrder(followOrder);
    }
}

bool CMemberSoldier::IsInPosse() {
    return GetCurrentOrder()._cOrderName == CRC("Posse");
}

CScriptAction *CMemberSoldier::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CMemberSoldier::UpdateOrder() {
    UNPORTED("CMemberSoldier::UpdateOrder");  // inlined
}

float CMemberSoldier::GetGrenadeReactionDelay() {
    return _fGrenadeReactionDelay;  // inlined
}

float CMemberSoldier::GetFlankedReactionDelay() {
    return _fFlankedReactionDelay;  // inlined
}

CMemberStatus &CMemberSoldier::GetMemberStatus() {
    return _memberStatus;  // inlined
}

ZeroList<ZeroVector3> *CMemberSoldier::GetStrategicPath() {
    return &_strategicPath;
}

void CMemberSoldier::SetStrategicAttackDestination(const ZeroVector3 &vAttackDestination) {
    _vStrategicAttackDestination.x = vAttackDestination.x;
    _vStrategicAttackDestination.y = vAttackDestination.y;
    _vStrategicAttackDestination.z = vAttackDestination.z;
}

const char *CMemberSoldier::GetDebugName() const {
    return "CMemberSoldier";
}

CLoadSave *CMemberSoldier::LoadSaveCreateInstance() {
    return new CMemberSoldier;
}

int CMemberSoldier::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

}  // namespace fswth
