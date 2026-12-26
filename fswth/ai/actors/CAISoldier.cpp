#include "fswth/ai/actors/CAISoldier.h"

#include <algorithm>

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAICivilianSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierClearAreaAction.h"
#include "fswth/ai/actions/CAISoldierEndFireAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierGrenadeAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierMapAction.h"
#include "fswth/ai/actions/CAISoldierMoveAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamClearAreaAction.h"
#include "fswth/ai/actions/CAITeamCoverPortalAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatPool.h"
#include "fswth/ai/vo/CAIVOBucket.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/trace.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

// The path actions number a team's places from the other side: what the avoider answers against the formation's place.
const unsigned short kAvoiderPlace[5] = {3, 2, 1, 0, 4};

// What the angle between looking and running asks for, clockwise.
TMovePosture RushByAngle(float fAngle, TMovePosture eForward) {
    if (fAngle >= 0.52f) {
        if (fAngle < 1.31f)
            return MOVE_RSH_SIGHT_60;
        if (fAngle < 1.83f)
            return MOVE_RSH_SIGHT_90;
        if (fAngle < 2.61f)
            return MOVE_RSH_SIGHT_120;
        if (fAngle < 3.67f)
            return MOVE_RSH_SIGHT_180;
        if (fAngle < 4.45f)
            return MOVE_RSH_SIGHT_240;
        if (fAngle < 5.75f)
            return MOVE_RSH_SIGHT_300;
    }
    return eForward;
}

bool CarriesSomebody(CHuman *pHuman) {
    const CSoldier *const pSoldier = pHuman->GetSoldier();
    return pSoldier && pSoldier->_pCarriedBody;
}

void SendVO(CAIActor *pFrom, TVOMacroEventType eType, CAITeamHandle Team, CCore *pSoldier, CCore *pOther = nullptr) {
    MVOMacroEvent vo;
    vo._Type = eType;
    vo._TeamHandle = Team;
    vo._pSoldier = pSoldier;
    vo._pOther = pOther;
    SendMsg(vo, CAIVOManager::Get().GetID(), pFrom->GetID());
}

// The killer's side of a man going down or dying: messages between players and reserves for the kill
void CreditKill(CCore *pShooterCore, CCore *pCore, DAMAGE_SCORE_TYPE causeOfDeath) {
    if (!pShooterCore || !pCore)
        return;
    if (CMultiplayerGameManager *const pGame = CScriptManager::Get()._pMPGameManager) {
        if (pShooterCore->_eType == CCore::CT_VEHICLE)
            pGame->DisplayKillMsg(pShooterCore, pCore, CMultiplayerGameManager::TANKED);
        else if (pCore->_eType == CCore::CT_VEHICLE)
            pGame->DisplayTankDestroyedMsg(pShooterCore, pCore);
        else
            pGame->DisplayKillMsg(pShooterCore, pCore,
                    causeOfDeath == DAMAGE_ST_GRENADE ? CMultiplayerGameManager::EXPLODE : CMultiplayerGameManager::KILL);
    }
    if (pShooterCore->_cFaction != pCore->_cFaction) {
        CFaction *const pFaction = CFactionManager::Get().GetFaction(pShooterCore->_cFaction);
        if (pFaction && pFaction->_bReserveOnKill)
            pFaction->ChangeReserveCount(1);
    }
}

// Who goes with the first buddy team, by role
const int kRolesRemap[6] = {-1, 3, 2, 1, 0, 4};

int FirstBuddies(CAITeam &kTeam) {
    if (kTeam._bSplit)
        return kTeam._pBuddyTeams[0]->_Soldiers.GetCount();
    const int iCount = kTeam._Soldiers.GetCount();
    return iCount < 3 ? 0 : iCount > 3 ? 2 : 1;
}

void StopScript(CCore *pCore) {
    if (!pCore || !pCore->GetGroupMemberScript() || pCore->_eType == CCore::CT_CIVILIAN)
        return;
    KillAllScriptActions(pCore->GetGroupMemberScript());
    pCore->GetGroupMemberScript()->ChangeBehavior(nullptr);
}

namespace {

// The first action in the queues that answers and is not finished; the bodies of all the Get...Ptr functions.
template <typename Action, typename Test>
Action *FirstAction(ZeroList<CAIActionHandle> (&queues)[6], Test test) {
    for (ZeroList<CAIActionHandle> &queue : queues)
        for (auto it = queue.GetHead(); it.ptr; it.ptr = it.ptr->next)
            if (CAIAction *pAction = it.ptr->info.GetPtr())
                if (test(pAction) && !pAction->_bFinished)
                    return static_cast<Action *>(pAction);
    return nullptr;
}

}  // namespace

bool IsShiftedPosture(TIdlePosture idle) {
    switch (idle) {
    case IDLE_KNL_SIGHT_SHIFT_L:
    case IDLE_KNL_SIGHT_SHIFT_R:
    case IDLE_STD_SIGHT_SHIFT_L:
    case IDLE_STD_SIGHT_SHIFT_R:
    case IDLE_STD_SIGHT_OC_L:
    case IDLE_STD_SIGHT_OC_R:
        return true;
    default:
        return false;
    }
}

namespace {

bool IsPinnedPosture(TIdlePosture idle) {
    return idle == IDLE_KNL_SIGHT_PIN || idle == IDLE_STD_SIGHT_PIN || idle == IDLE_STD_SIGHT_PIN_L ||
           idle == IDLE_STD_SIGHT_PIN_R;
}

bool IsWalking(const CHuman::CAnim *pAnim) {
    return pAnim && (pAnim->_Mode == CHuman::MODE_MOVE || pAnim->_Mode == CHuman::MODE_START ||
                            pAnim->_Mode == CHuman::MODE_STOP || pAnim->_Mode == CHuman::MODE_ADJUST);
}

const char *const RoleKey[] = {"None", "rifleman", "grenadier", "autorifleman", "team_leader", "squad_leader"};

}  // namespace

[[maybe_unused]] static const float FIREPOWER_NORMAL = 0.01f;
[[maybe_unused]] static const float DYNAMICAVOIDEDGEDIST = 3.0f;
const float FRATRICIDEARC = 0.9f;
const float FRATRICIDEDIST = 4.5f;
[[maybe_unused]] static const float MAXVOSTRESS = 100.0f;
const float CAISOLDIERFEETEYEDIFF = 1.9f;
[[maybe_unused]] static const float DYNAMICAVOID_EVENTHORIZON = 1.0f;
[[maybe_unused]] static const float DYNAMICAVOID_REPELFORCE = 1.0f;
unsigned int CAISoldier::_bGlobalScanPermission;
const int CAISoldier::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CAISoldier::LoadSaveCreateInstance,
        "CAISoldier");

// For the soldiers of a save
CAISoldier::CAISoldier() : CAIActor(CRC()) {
    _Flags = 0;
    _pSoldier = nullptr;
    _bGlobalScanPermission = 1;
    _MFiredUpon.Init(*this);
    _MAILowAmmo.Init(*this);
    _MAINoAmmo.Init(*this);
    _MCharacterBulletHit.Init(*this);
    _pFireZone = nullptr;
}

CAISoldier::CAISoldier(CRC Label, CHuman &Soldier) : CAIActor(Label) {
    _Flags = 0;
    _pSoldier = &Soldier;
    _bGlobalScanPermission = 1;
    _MFiredUpon.Init(*this);
    _MAILowAmmo.Init(*this);
    _MAINoAmmo.Init(*this);
    _MCharacterBulletHit.Init(*this);
    _pFireZone = nullptr;
}

CAISoldier::~CAISoldier() {
    CRulesCache::ForgetSoldier(this);
    delete _pFireZone;
    if (_pSoldier)
        _pSoldier->SetAISoldier(nullptr);
}

void CAISoldier::Setup(CAISoldier::TRole Role, unsigned short TeamNum) {
    const CAITuning &tuning = CAITuning::Get();
    CAIActor::Setup(TeamNum);
    _bUserFlag = false;
    _Role = Role;
    _pAvoidanceEdge = nullptr;
    _pNeighbour = nullptr;
    _pCell = nullptr;
    _pCellEdge = nullptr;
    _IdleCoverTime = 0.0f;
    _DeathTime = 0.0f;
    _DeathQueue = DMG_NONE;
    _PreSecure = DMG_NONE;
    _pShooterQueue = nullptr;
    _TeamTime = 0.0f;
    // Kept: scan permission, sloppy shooter, invisible to recon, playable, fire zone, bipod, cinematic space
    _bDominant = false;
    _bAvoiding = false;
    _bDecliningMove = false;
    _bNoCollision = false;
    _bTakingFire = false;
    _bMyTurn = false;
    _bSecure = false;
    _bAutoDoors = false;
    _bMoving = false;
    _bFriendlyFire = false;
    _bMute = false;
    _bLateMover = false;
    _bNoSighted = false;
    _bCanFaceWall = false;
    _bAllowSelfPreservation = true;
    _bSelfPreservationLockout = false;
    _bAllowAtEaseChange = true;
    _bVirtualCover = false;
    _bSafeShooter = false;
    _bPowerShooter = false;
    _bCoward = false;
    _bJuicyTarget = false;
    _bTempInvincible = false;
    _bTired = false;
    _bCantEngage = false;
    _bRejoinTeam = false;
    _bAllowBoredom = true;
    _bAllowBaseVO = true;
    _bCanCarryComment = true;
    _bInFireSector = false;
    _bInViewCone = false;
    _bDraggable = true;
    _bStunned = false;
    _bWeaponsFree = false;
    _bAllowLDR = true;
    _bStompable = false;
    _bForcePosition = false;
    _GrenadeDetected = 0;
    _CauseOfDeath = DAMAGE_ST_UNKNOWN;
    _pVehicle = nullptr;
    _ReloadTime = tuning.TACTICALRELOADTIME;
    _BoredTime = CalcDesyncTime() + tuning.BORED_TIME;
    _CorpseTime = 0.0f;
    _LazyTime = 0.0f;
    _NeighbourDistance = 0.0f;
    _CornerDistance = 0.0f;
    _EdgeDistance = 0.0f;
    _CellCheckOffset = ZeroVector3(0.0f, 0.0f, 0.0f);
    _LastVehicleClearTimer = 1000.0f;
    _Pos = ZeroVector3(3.4028235e+38f, 3.4028235e+38f, 3.4028235e+38f);
    _Facing = ZeroVector3(0.0f, 0.0f, 0.0f);
    _LastRequestedFacing = ZeroVector3(0.0f, 0.0f, 0.0f);
    _AvoidanceV = ZeroVector3(0.0f, 0.0f, 0.0f);
    _VirtualFacing = ZeroVector3(0.0f, 0.0f, 0.0f);
    _VirtualEyePos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FormationPos = 0;
    _VOStress = 0.0f;
    _SelfPreservationIdleFrames = 5;
    _IdleTime = 0.0f;
    _RequestedPosture = IDLE_NONE;
    _PositionCode = CAICellmap::POS_OPEN;
    _PrePosture = IDLE_KNL;
    _PanicLevel = tuning.VO_STRESS_PANICLEVEL;
    _ForcedCoverage = 0;
    _CoverBonus = 0.0f;
    _CornerCoverDot = 0.0f;
    _TargetShift = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FireSectorCone._pCore = _pCore;
    _DefensiveSuppressionDelay = 0.0f;
    _bActingInCinematic = 0;
    _pSoldier->SetAISoldier(this);
    _Scanner.Setup(this);
    _Gesticulator.Setup(this);
    _Orator.Setup(this);
    _CurTarget = GetWorldPos();
    _CurTarget.y = 0.0f;
    ZeroVector3 feetPos = GetFeetPos();
    ZeroVector3 deathDir;
    if (_bVirtual)
        deathDir = _VirtualFacing;
    else
        deathDir = ZeroVector3(Zero_sin(_pSoldier->_RequestedDir), 0.0f, Zero_cos(_pSoldier->_RequestedDir));
    deathDir = ZeroVector3(deathDir.x * tuning.POINTFIRE_FIREZONELEN, deathDir.y * tuning.POINTFIRE_FIREZONELEN,
            deathDir.z * tuning.POINTFIRE_FIREZONELEN);
    if (!_pFireZone)
        _pFireZone = new CAIObstacle(CAIObstacle::DEATHZONE, feetPos, 0.7f, deathDir, nullptr);
    CBulletManager::Get().CreateAIBulletSphere(this, 0.0f);
    CAIResourceManager &resources = CAIResourceManager::Get();
    _GetTotalCoverageID = resources.RegisterForResource(CAIResourceManager::GETTOTALCOVERAGE);
    _SelfPreservationID = resources.RegisterForResource(CAIResourceManager::SELFPRESERVATION);
    _UnderFireID = resources.RegisterForResource(CAIResourceManager::UNDERFIRE);
    _FireSectorID = resources.RegisterForResource(CAIResourceManager::FIRESECTOROCCUPATION);
    const CSoldier *const pSoldier = _pSoldier->GetSoldier();
    _PrePosture = _pSoldier->_IdleReq;
    _pSoldier->SetIdlePosture(pSoldier && pSoldier->_pCarriedBody ? IDLE_KNL_CARRY : IDLE_STD);
    _LazyTime = tuning.XP_LAZYTIME;
}

void CAISoldier::SetFireZone(ZeroVector3 &dir) {
    _bFireZoneActive = true;
    const ZeroVector3 v = dir.GetNormalizeXZ();
    const float fLength = CAITuning::Get().POINTFIRE_FIREZONELEN;
    _pFireZone->_Dir = ZeroVector3(v.x * fLength, v.y * fLength, v.z * fLength);
    _pFireZone->_Pos = GetFeetPos();
}

void CAISoldier::SetFireSectorCone(float dotArc, ZeroVector3 v, bool bHardSector) {
    if (dotArc < -1.0f) {
        dotArc = _CurFOVDot;
        if (dotArc <= 0.001f)
            dotArc = 0.001f;
    }
    if (GetWeapon() && GetWeapon()->IsMounted()) {
        GetCurrFacing(&v);
        dotArc = 0.96f;
    }
    _FireSectorCone._pCore = _pCore;
    _FireSectorCone._CenterV = v;
    _FireSectorCone._bHardSector = bHardSector;
    _FireSectorCone._bActive = true;
    _FireSectorCone._fDotArc = dotArc;
    _FireSectorCone._FogV = _bVirtual ? _VirtualFacing
                                      : ZeroVector3(Zero_sin(_pSoldier->_RequestedDir), 0.0f,
                                                Zero_cos(_pSoldier->_RequestedDir));
    _FireSectorCone._FogArc = _CurFOVDot;
    _FireSectorCone._Origin = GetWorldPos();
}

void CAISoldier::CancelFireSectorCone() {
    _FireSectorCone._bActive = 0;
}

void CAISoldier::ClearTeamHandle() {
    _TeamHandle.Clear();
}

void CAISoldier::SetDamageState(TDamageState state, CCore *pShooterCore, bool bRespectDeathQueue,
        DAMAGE_SCORE_TYPE causeOfDeath) {
    if (bRespectDeathQueue && _DeathTime > 0.0f)
        return;
    const TDamageState oldstate = _pSoldier->_DmgState;
    if (state == oldstate || !g_AIAllowDeath || _pSoldier->_bIsInvincible || _pSoldier->IsEnteringVehicle() ||
            _pSoldier->IsExitingVehicle())
        return;
    if (!CCampaignManager::_pCampaignManager->IsVSMultiplayer() && IsVehicleGunner() && _pVehicle->_pTurret)
        return;
    const bool bUSPlayer = CFactionManager::Get().GetFaction(this) == CFactionManager::Get().GetSinglePlayerFaction() &&
                           IsPlayable() && _TeamHandle;
    if (state != DMG_NONE && state != DMG_AIDED && g_bNoUSDamage && bUSPlayer)
        return;
    if (causeOfDeath != DAMAGE_ST_UNKNOWN)
        _CauseOfDeath = causeOfDeath;
    if (!bRespectDeathQueue) {
        _DeathTime = 0.0f;
    } else if (state >= DMG_IMMOBILE) {
        // With the next update
        if (DeathQueued())
            return;
        _DeathTime = 1e-05f;
        _DeathQueue = state;
        _pShooterQueue = pShooterCore;
        return;
    }
    if (state == DMG_NONE)
        _pShooterQueue = nullptr;
    CAITeam *const pTeam = GetTeam();
    _pSoldier->SetDamageState(state);
    switch (_pSoldier->_DmgState) {
    case DMG_IMMOBILE: {
        StopScript(_pCore);
        const CRC kFaction = _pCore->_cFaction;
        local_players::ForEach([&] { CHUDCmd::Get().SoldierEndGPS(_pSoldier); });
        if (bUSPlayer && (!CCinematicManager::Get()._bCineractiveMode ||
                                 CCinematicManager::Get().IsKillCamPlayingOrAboutToPlay()))
            CCinematicManager::Get()._KillCam->AddPair(_pCore, pShooterCore);
        if (pShooterCore && pShooterCore->_pActor)
            CScoreManager::s_pMe->Increment(pShooterCore->_cFaction == kFaction          ? 4
                                            : IsHostileTo(*pShooterCore->_pActor) ? 1
                                                                                         : 7,
                    pShooterCore->_cFaction, 1);
        CScoreManager::s_pMe->RecordIncapacitation(pShooterCore, _pCore, causeOfDeath);
        CScoreManager::s_pMe->Increment(24, kFaction, 1);
        CreditKill(pShooterCore, _pCore, causeOfDeath);
        SendVO(this, VOMACROEVENT_INCAPACITATION, _TeamHandle, _pCore);
        break;
    }
    case DMG_AIDED:
        break;
    case DMG_DEAD: {
        StopScript(_pCore);
        const CRC kFaction = _pCore->_cFaction;
        if (CCinematicManager::Get()._KillCam->_bOpforKillcam &&
                (!CCinematicManager::Get()._bCineractiveMode ||
                        CCinematicManager::Get().IsKillCamPlayingOrAboutToPlay()))
            CCinematicManager::Get()._KillCam->AddPair(_pCore, pShooterCore);
        if (pShooterCore && pShooterCore->_pActor)
            CScoreManager::s_pMe->Increment(pShooterCore->_cFaction == kFaction          ? 5
                                            : IsHostileTo(*pShooterCore->_pActor) ? 2
                                                                                         : 8,
                    pShooterCore->_cFaction, 1);
        SendVO(this, VOMACROEVENT_DEATH, _TeamHandle, _pCore);
        CScoreManager::s_pMe->RecordKill(pShooterCore, _pCore, causeOfDeath);
        CScoreManager::s_pMe->Increment(25, kFaction, 1);
        CreditKill(pShooterCore, _pCore, causeOfDeath);
        _pSoldier->SetDamageState(state);
        break;
    }
    default:
        if (_pSoldier->_DmgState == DMG_NONE && oldstate >= DMG_IMMOBILE) {
            MAISoldierRevived r;
            r._pCore = _pCore;
            r.Side = _Side;
            SendMsg(r, CAIManager::Get()._MsgGroup.GetID(), GetID());
            _bSecure = false;
        }
        if (state != DMG_NONE) {
            if (IsOut())
                HUDFacade::CoreIncapacitated(_pCore, false);
            MAISoldierInjured i;
            i._pCore = _pCore;
            i.Side = _Side;
            SendMsg(i, CAIManager::Get()._MsgGroup.GetID(), GetID());
        }
        return;
    }
    KillActions(false, nullptr, false, false, AER_ABORTED);
    HUDFacade::CoreIncapacitated(_pCore, false);
    if (pTeam) {
        pTeam->AddVOStressDeep(CAITuning::Get().VO_STRESS_TEAMDEATH);
        pTeam->RemoveSoldier(this, true, false, false);
        _TeamHandle = CAITeamHandle();
        _ThreatTracker._pPool = nullptr;
        ZeroList<ZeroVector3> kPositions;
        kPositions.Append(GetFeetPos());
        pTeam->CuddleCheck(kPositions);
        for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next) {
            CAISoldier *const pMate = pNode->info->GetAISoldier();
            if (pMate && !pMate->IsOut() && pMate != this)
                pMate->_RulesHelper.AddShield(100.0f, nullptr, true);
        }
    }
    _Orator.Die();
    MAISoldierDied d;
    d._pSoldier = _pCore;
    d.Side = _Side;
    SendMsg(d, CAIManager::Get()._MsgGroup.GetID(), GetID());
    CAISoldier *const pShooter = pShooterCore ? pShooterCore->GetAISoldier() : nullptr;
    if (pShooterCore != _pCore && _CauseOfDeath != DAMAGE_ST_PRECISION) {
        TVOMacroEventType eType;
        if (pShooterCore && pShooterCore->_cFaction == _pCore->_cFaction)
            eType = VOMACROEVENT_FRIENDLYKILL;
        else if (pShooter && IsCuriousTo(*pShooter))
            eType = VOMACROEVENT_KILLEDCIV;
        else
            eType = CRulesManager::Get().GetRuleType(_Side) == RT_US ? VOMACROEVENT_USDOWN : VOMACROEVENT_ENEMYDOWN;
        SendVO(this, eType, _TeamHandle, pShooterCore);
    }
    _CorpseTime = 0.0f;
}

bool CAISoldier::CloseToPoint(const ZeroVector3 &a, const ZeroVector3 &b, float d) {
    if (Zero_abs(a.y - b.y) > 1.5f)
        return false;
    const float x = a.x - b.x, z = a.z - b.z;
    return Zero_sqrt(z * z + x * x) <= d;
}

float CAISoldier::GetFratricideDot(ZeroVector3 &ourPos, ZeroVector3 &otherPos) {
    const float z = ourPos.z - otherPos.z, x = ourPos.x - otherPos.x;
    const float distance = Zero_sqrt(z * z + x * x);
    if (distance < 0.1f)
        return -1.5f;
    // cos(atan(t)) without the two functions.
    const double t = 0.4f / distance;
    return static_cast<float>(1.0 / std::sqrt(1.0 + t * t));
}

bool CAISoldier::FratricideRisk(bool bPostureCheck) {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam || (_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE && !_pSoldier->IsFiring()) || !_pCell || !_pCellEdge ||
            g_AIEvilBravo)
        return false;
    const ZeroVector3 kFacing = _Scanner._CurScanVector;
    if (_pCellEdge->IsWindow()) {
        const ZeroVector3 n = _pCellEdge->GetNormal();
        if (n.y * kFacing.y + n.z * kFacing.z + n.x * kFacing.x < 0.0f)
            return false;
    }
    if (IsOhCrap() || IsInSpecialPosture())
        return false;
    if (bPostureCheck && (IsAtEasePosture(_pSoldier->_IdleReq) ||
                                 (pTeam->_LastFormationType == CAIFormationManager::BODY && _Role == ROLE_AUTORIFLEMAN)))
        return false;
    CCore *lplpCores[128];
    const int iCount = CSpawnManager::Get().GetCoreListByFaction(lplpCores, 128, _pCore->_cFaction);
    for (int i = 0; i < iCount; i++) {
        CAISoldier *const pOther = lplpCores[i]->GetAISoldier();
        if (!pOther || pOther == this)
            continue;
        ZeroVector3 opos = GetWorldPos(), pos = pOther->GetWorldPos();
        const float fDistance = Distance(pos, opos);
        if (PointIsForward(pos, GetFratricideDot(opos, pos), true, true, nullptr) && fDistance < FRATRICIDEDIST &&
                GetPostureHeight() <= pOther->GetPostureHeight())
            return true;
    }
    return false;
}

bool CAISoldier::IsFiring() {
    const CWeapon *pWeapon = _pSoldier->_pCurrentWeapon;
    return pWeapon && pWeapon->_BurstTime > pWeapon->_BurstDelay;
}

bool CAISoldier::IsPrecisionFiring() {
    CAISoldierFireAction *pFire = GetFirePtr(false);
    return pFire && pFire->_Data._bPrecision;
}

TMovePosture CAISoldier::ChooseSpecialRush(ZeroVector3 facingDir, ZeroVector3 travelDir, bool *pbLeft, bool bSpeedy) {
    const TMovePosture eForward = bSpeedy ? MOVE_RSH_SIGHT : MOVE_RSH_SLOW;
    if (!pbLeft)
        return RushByAngle(CWVectorAngleDiff(facingDir, travelDir), eForward);
    const bool bLeft = *pbLeft;
    float fDot = travelDir.z * facingDir.z + travelDir.y * facingDir.y + travelDir.x * facingDir.x;
    if (fDot < -1.0f)
        fDot = -1.0f;
    else if (fDot > 1.0f)
        fDot = 1.0f;
    float theta = Zero_acos(fDot);
    if (theta < 0.0f)
        theta = -theta;
    if (theta < 0.79f)
        return eForward;
    if (theta < 1.31f)
        return bLeft ? MOVE_RSH_SIGHT_300 : MOVE_RSH_SIGHT_60;
    if (theta < 1.83f)
        return bLeft ? MOVE_RSH_SIGHT_270 : MOVE_RSH_SIGHT_90;
    if (theta < 2.35f)
        return bLeft ? MOVE_RSH_SIGHT_240 : MOVE_RSH_SIGHT_120;
    return MOVE_RSH_SIGHT_180;
}

TMovePosture CAISoldier::ChooseSpecialRush(ZeroVector3 &source, ZeroVector3 &dest, ZeroVector3 &target) {
    ZeroVector3 fakeFacingDir = ZeroVector3(target.x - dest.x, 0.0f, target.z - dest.z).GetNormalizeXZ();
    // Nearer to the end than to the start: he looks away from the target
    if (Zero_sqrt((dest.x - target.x) * (dest.x - target.x) + (dest.y - target.y) * (dest.y - target.y) +
                (dest.z - target.z) * (dest.z - target.z)) <
            Zero_sqrt((source.x - target.x) * (source.x - target.x) + (source.y - target.y) * (source.y - target.y) +
                      (source.z - target.z) * (source.z - target.z)))
        fakeFacingDir = ZeroVector3(0.0f - fakeFacingDir.x, 0.0f, 0.0f - fakeFacingDir.z);
    ZeroVector3 travelDir = ZeroVector3(dest.x - source.x, 0.0f, dest.z - source.z).GetNormalizeXZ();
    return RushByAngle(CWVectorAngleDiff(fakeFacingDir, travelDir), MOVE_RSH_SIGHT);
}

bool CAISoldier::IsSpecialRushing() {
    if (!IsWalking(_pSoldier->_pAnim))
        return false;
    switch (_pSoldier->_MoveReq) {
    case MOVE_RSH_SIGHT_60:
    case MOVE_RSH_SIGHT_90:
    case MOVE_RSH_SIGHT_120:
    case MOVE_RSH_SIGHT_180:
    case MOVE_RSH_SIGHT_240:
    case MOVE_RSH_SIGHT_300:
        return true;
    default:
        return false;
    }
}

void CAISoldier::SetActingInCinematic(bool b) {
    _bActingInCinematic += b ? 1 : -1;
    if (_bActingInCinematic < 0)
        _bActingInCinematic = 0;
}

bool CAISoldier::FacingIntoWall() {
    if (_bCanFaceWall || IsWalking(_pSoldier->_pAnim) || !_pCellEdge)
        return false;
    ZeroVector3 startpoint = GetEyePos(false, false);
    if (IsKneeling())
        startpoint.y = GetFeetPos().y + 1.05f;
    const ZeroVector3 v = _Scanner._bDoingGunScan ? _Scanner._CurScanVector : _Scanner._pParent->GetStopFacing();
    const ZeroVector3 endpoint(v.x * 1.2f + startpoint.x, v.y * 1.2f + startpoint.y, startpoint.z + v.z * 1.2f);
    return !IsShiftedPosture(_pSoldier->_IdleReq) && !IsOhCrap() && !IsInSpecialPosture() &&
           !HaveLOS(endpoint, &startpoint, false, false, false, false);
}

bool CAISoldier::SetPath(ZeroList<ZeroVector3> &path, TMovePosture move, TIdlePosture idle, const ZeroVector3 &dir,
        bool adjust) {
    _LastRequestedFacing = dir;
    _PrePosture = _pSoldier->_IdleReq;
    return _pSoldier->SetPath(path, move, idle, dir, adjust);
}

void CAISoldier::SetStopPosture(TIdlePosture Posture, bool bRecord, bool bCarryConversion) {
    if (bCarryConversion && IsCarrying())
        Posture = IDLE_KNL_CARRY;
    _PrePosture = _pSoldier->_IdleReq;
    _pSoldier->SetIdlePosture(Posture);
}

void CAISoldier::SetStopFacing(const ZeroVector3 &Dir) {
    if (GetWeapon() && GetWeapon()->IsMounted())
        return;
    if (IsShifting(true))
        return;
    _pSoldier->SetOrientation(Dir);
    _LastRequestedFacing = Dir;
}

bool CAISoldier::IsAtEasePosture(TIdlePosture posture) {
    switch (posture) {
    case IDLE_STD:
    case IDLE_KNL:
    case IDLE_KNL_PASS_L:
    case IDLE_KNL_PASS_R:
    case IDLE_STD_PASS_L:
    case IDLE_STD_PASS_R:
        return true;
    default:
        return false;
    }
}

void CAISoldier::AtEase(bool bAtEase) {
    if (bAtEase) {
        const TIdlePosture eWanted = IsStanding() ? IDLE_STD : IDLE_KNL;
        if (_pSoldier->_IdleReq == eWanted)
            return;
        const TIdlePosture ePosture = CarriesSomebody(_pSoldier) ? IDLE_KNL_CARRY : eWanted;
        _PrePosture = _pSoldier->_IdleReq;
        _pSoldier->SetIdlePosture(ePosture);
        return;
    }
    if (!ShouldEngage() || IsShiftedPosture(_pSoldier->_IdleReq))
        return;
    _bTired = false;
    if (IsStanding()) {
        if (_pSoldier->_IdleReq != IDLE_STD_SIGHT)
            SetStopPosture(IDLE_STD_SIGHT, true, true);
    } else if (IsKneeling() && _pSoldier->_IdleReq != IDLE_KNL_SIGHT) {
        SetStopPosture(IDLE_KNL_SIGHT, true, true);
    }
}

bool CAISoldier::IsSyncing() {
    CAITeam *pTeam = GetTeam();
    return pTeam && pTeam->_bSyncing;
}

CAISoldierSelfPreservationAction *CAISoldier::GetSelfPreservationPtr() {
    return FirstAction<CAISoldierSelfPreservationAction>(
            _ActionQueues, [](CAIAction *p) { return p->GetSelfPreservationPtr(); });
}

CAISoldierGrenadeAction *CAISoldier::GetGrenadePtr() {
    return FirstAction<CAISoldierGrenadeAction>(_ActionQueues, [](CAIAction *p) { return p->GetSoldierGrenadePtr(); });
}

CAISoldierFireAction *CAISoldier::GetFirePtr(bool bAllowFinished) {
    for (ZeroList<CAIActionHandle> &queue : _ActionQueues)
        for (auto it = queue.GetHead(); it.ptr; it.ptr = it.ptr->next)
            if (CAIAction *pAction = it.ptr->info.GetPtr())
                if (pAction->GetSoldierFirePtr() && (bAllowFinished || !pAction->_bFinished))
                    return static_cast<CAISoldierFireAction *>(pAction);
    return nullptr;
}

CAISoldierEndFireAction *CAISoldier::GetEndFirePtr() {
    return FirstAction<CAISoldierEndFireAction>(_ActionQueues, [](CAIAction *p) { return p->GetSoldierEndFirePtr(); });
}

CAISoldierTakeCoverAction *CAISoldier::GetTakeCoverPtr() {
    return FirstAction<CAISoldierTakeCoverAction>(_ActionQueues, [](CAIAction *p) { return p->GetTakeCoverPtr(); });
}

CAICivilianSelfPreservationAction *CAISoldier::GetCivilianSelfPreservationPtr() {
    return FirstAction<CAICivilianSelfPreservationAction>(
            _ActionQueues, [](CAIAction *p) { return p->GetCivilianSelfPreservationPtr(); });
}

CAISoldierMapAction *CAISoldier::GetMapActionPtr() {
    return FirstAction<CAISoldierMapAction>(_ActionQueues, [](CAIAction *p) { return p->GetSoldierMapPtr(); });
}

CAISoldierPathAction *CAISoldier::GetPathActionPtr() {
    return FirstAction<CAISoldierPathAction>(_ActionQueues, [](CAIAction *p) { return p->GetSoldierPathPtr(); });
}

bool CAISoldier::IsAtEase() {
    return !IsWalking(_pSoldier->_pAnim) && IsAtEasePosture(_pSoldier->_IdleReq);
}

void CAISoldier::WakeUp() {
    _LazyTime = CAITuning::Get().XP_LAZYTIME;
}

bool CAISoldier::Cuddle(const ZeroVector3 &vCuddlePos) {
    if (IsOut() || !_pCellEdge || !(_pCellEdge->IsLowCover() || _pCellEdge->IsMedCover()))
        return false;
    GetSquad();
    const float fCurDistance = _pCellEdge->Distance(GetFeetPos(), nullptr);
    if (fCurDistance > 2.5f)
        return false;
    const float fNewDistance = _pCellEdge->Distance(vCuddlePos, nullptr);
    const CAITuning &tuning = CAITuning::Get();
    if (fNewDistance > 1.0f || tuning.FORMATION_EDGESELECTIONSNAPDISTANCE > fCurDistance - fNewDistance)
        return false;
    if (!PointReachable(vCuddlePos, GetFeetPos(), false, this, nullptr,
                tuning.FORMATION_EDGESELECTIONSNAPDISTANCE - 0.1f, true, true, false,
                tuning.FORMATION_LINEFORMATIONSPACING - 0.15f, true))
        return false;
    if (_pSoldier->IsMoving() || _bMoving || GetPathActionPtr())
        return false;
    if (CAISoldierFireAction *const pFire = GetFirePtr(false))
        if (pFire->_Data._Mode == MODE_CORNER)
            return false;
    ZeroList<ZeroVector3> vCuddleList;
    vCuddleList.Append(vCuddlePos);
    const TMovePosture eMove = _pSoldier->IsSighted() ? MOVE_RSH_SIGHT : MOVE_RSH;
    CAISoldierMoveActionSetup kSetup(*this, vCuddleList, GetStopFacing(), eMove, _pSoldier->_IdleReq, nullptr, false);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierMoveAction *>(nullptr), &kSetup);
    QueueAction(actionH, AQT_ANYMOVE, nullptr, false);
    return true;
}

void CAISoldier::UpdateCaches(bool bForce) {
    const ZeroVector3 worldPos = GetWorldPos();
    const auto Near = [](float d) { return (d > 0.0f ? d : 0.0f - d) <= 0.0001f; };
    if (bForce || !Near(_Pos.x - worldPos.x) || !Near(_Pos.y) || !Near(_Pos.z - worldPos.z) || !_pCell) {
        _Pos = ZeroVector3(worldPos.x, 0.0f, worldPos.z);
        const ZeroVector3 feetPos = GetFeetPos();
        ZeroVector3 cellPos(feetPos.x + _CellCheckOffset.x, feetPos.y + _CellCheckOffset.y,
                feetPos.z + _CellCheckOffset.z);
        CAICell *const pCell = CAICellmap::Get().GetCell(cellPos, nullptr, 2.0f);
        _pCell = pCell;
        if (!_pCell) {
            const CHuman::CAnim *const pAnim = _pSoldier->_pAnim;
            if (pAnim && (pAnim->_Mode == CHuman::MODE_MOVE || pAnim->_Mode == CHuman::MODE_START ||
                                 pAnim->_Mode == CHuman::MODE_STOP || pAnim->_Mode == CHuman::MODE_ADJUST)) {
                ZeroVector3 vFacing;
                GetCurrFacing(&vFacing);
                cellPos = ZeroVector3(vFacing.x * 0.1f + cellPos.x, vFacing.y * 0.1f + cellPos.y,
                        vFacing.z * 0.1f + cellPos.z);
                _pCell = CAICellmap::Get().GetCell(cellPos, nullptr, 2.0f);
            }
        }
        if (!_pCell) {
            if (_pVehicle)
                _pCell = CAICellmap::Get().GetCell(cellPos, _pVehicle->_pDynamicCell, 2.0f);
            // The original asks the human whether it rides, enters or leaves a vehicle and does nothing with the answer
        }
        // With the cell of the first look, which may be none
        CAICellEdge *pEdge = nullptr;
        _pCellEdge = CAICellmap::Get().GetEdgeDataNearPoint(cellPos, nullptr, pCell, &_CornerDistance, nullptr, nullptr,
                             &_EdgeDistance, &pEdge, &_PositionCode, nullptr, nullptr)
                ? pEdge
                : nullptr;
    }
    DetectProjectiles();
    IsInFireSector(true, nullptr, false, false);
}

void CAISoldier::DetectProjectiles() {
    const ZeroVector3 kPos = GetWorldPos();
    for (auto it = CProjectileManager::Get()._kProjectiles.GetHead(); it.ptr;) {
        CProjectile *const pProjectile = it.ptr->info;
        it.ptr = it.ptr->next;
        // Not yet thrown
        if (pProjectile->_pParent)
            continue;
        float distanceCheck = 10.0f;
        CAISoldier *const pOwner = pProjectile->_pOwner ? pProjectile->_pOwner->GetAISoldier() : nullptr;
        if (pOwner && !TakesFireFrom(*pOwner, BT_NORMAL)) {
            if (2.0f < pProjectile->_fDetonation)
                continue;
            distanceCheck = 7.0f;
        }
        if (g_bAIPanic)
            _VOStress = std::clamp(CAITuning::Get().VO_STRESS_EXPLOSION + _VOStress, 0.0f, 100.0f);
        const float x = kPos.x - pProjectile->_kPos.x, y = kPos.y - pProjectile->_kPos.y,
                    z = kPos.z - pProjectile->_kPos.z;
        if (!(Zero_sqrt(x * x + y * y + z * z) < distanceCheck))
            continue;
        switch (pProjectile->_eType) {
        case CProjectile::PR_RPGGRENADE: {
            MVOMacroEvent vo;
            vo._Type = VOMACROEVENT_SPOTRPGFIRE;
            vo._pSoldier = _pCore;
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
            continue;
        }
        case CProjectile::PR_SMOKEGRENADE:
        case CProjectile::PR_MORTAR:
        case CProjectile::PR_BRADLEYSHELL:
        case CProjectile::PR_BMPSHELL:
        case CProjectile::PR_ROCK:
            continue;
        default:
            break;
        }
        if (!pProjectile->_pOwner || !pProjectile->_pOwner->_pActor ||
                pProjectile->_pOwner->_pActor->IsHostileTo(*this)) {
            MVOMacroEvent vo;
            vo._Type = VOMACROEVENT_INCOMINGGRENADE;
            if (_TeamHandle.GetAITeam())
                vo._TeamHandle = _TeamHandle;
            else
                vo._pSoldier = _pCore;
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        }
        if (!CCinematicManager::Get()._bCineractiveMode &&
                (!_pSoldier->_pAnim || _pSoldier->_pAnim->_Mode != CHuman::MODE_CIN_IDLE)) {
            const CProjectile *const pKnown = CProjectileManager::Get().FindByID(_GrenadeDetected);
            if (!pKnown || pKnown->_fDetonation < pProjectile->_fDetonation)
                _GrenadeDetected = pProjectile->_lID;
        }
        if (g_AIAllowSelfPreservation && !_bMoving && _pCore->_pScript &&
                _pCore->GetGroupMemberScript()->_eController == CEntityScript::CONTROLLER_HUMAN &&
                !CNetState::Get().IsSession()) {
            const bool bBusy = IsBusyAtomic(true);
            CAITeam *const pTeam = GetTeam();
            if (pTeam && !pTeam->IsBusyAtomic(true)) {
                pTeam->KillActions(true, nullptr, false, true, AER_ABORTED);
                pTeam->FreeFire();
            }
            if (!bBusy) {
                KillActions(true, nullptr, false, false, AER_ABORTED);
                if (pTeam)
                    pTeam->FreeFire();
            }
        }
    }
}

bool CAISoldier::IsInFireSector(bool bCalcCache, ZeroList<CCore *> **ppOutInFireSectorList, bool bVisionConeOnly,
        const bool bDontChangeAnything) {
    if (bCalcCache) {
        if (bVisionConeOnly) {
            _bInViewCone = false;
            _InViewConeList.RemoveAll();
        } else {
            _bInFireSector = false;
            _InFireSectorList.RemoveAll();
        }
        const ZeroVector3 feet = GetFeetPos();
        CAITeamHandle hTeams[64];
        const int count = CAIManager::Get().GetTeamList(hTeams, 64);
        for (int i = 0; i < count; i++) {
            CAITeam *const pTeam = hTeams[i].GetAITeam();
            CAISoldier *const pLeader = pTeam && pTeam->_pLeaderAI ? pTeam->_pLeaderAI->GetAISoldier() : nullptr;
            if (!pLeader || !pLeader->IsHostileTo(*this))
                continue;
            for (auto it = pTeam->_Soldiers.GetHead(); it.ptr; it.ptr = it.ptr->next) {
                CAISoldier *const pSoldier = it.ptr->info->GetAISoldier();
                if (!pSoldier || pSoldier == this)
                    continue;
                if (!bVisionConeOnly) {
                    const CAISoldierFireAction *const pAction = pSoldier->GetSoldierFireActionPtr();
                    if (!pAction || pAction->_Data._bHoldFire)
                        continue;
                    const CAISoldierFireAction *const pFire = pSoldier->GetFirePtr(false);
                    if (pFire && (pFire->_State == CAISoldierFireAction::STATE_FRIENDLYFIRE ||
                                         pFire->_State == CAISoldierFireAction::STATE_BEGINFRIENDLYFIRE))
                        continue;
                    if (pSoldier->GetRulesHelperRoot()._State == CAIRulesHelper::STATE_SUPPRESSED)
                        continue;
                }
                const CFireSectorCone &cone = pSoldier->_FireSectorCone;
                if (!cone._bActive)
                    continue;
                const ZeroVector3 toUs = Normalize(
                        ZeroVector3(feet.x - cone._Origin.x, feet.y - cone._Origin.y, feet.z - cone._Origin.z));
                const float dot = cone._CenterV.z * toUs.z + cone._CenterV.y * toUs.y + cone._CenterV.x * toUs.x;
                if (!((bVisionConeOnly ? cone._FogArc : cone._fDotArc) <= dot))
                    continue;
                ZeroVector3 eyePos = GetEyePos(true, bDontChangeAnything);
                if (!pSoldier->HaveLOS(eyePos, nullptr, false, true, true, bDontChangeAnything))
                    continue;
                if (bVisionConeOnly) {
                    _bInViewCone = true;
                    _InViewConeList.Append(it.ptr->info);
                } else {
                    _bInFireSector = true;
                    _InFireSectorList.Append(it.ptr->info);
                }
            }
        }
        if (ppOutInFireSectorList)
            *ppOutInFireSectorList = &_InFireSectorList;
    } else if (ppOutInFireSectorList) {
        *ppOutInFireSectorList = bVisionConeOnly ? &_InViewConeList : &_InFireSectorList;
    }
    return bVisionConeOnly ? _bInViewCone : _bInFireSector;
}

bool CAISoldier::HasProjectileWeapon() {
    const CWeapon *pWeapon = _pSoldier->_pCurrentWeapon;
    return pWeapon && pWeapon->_pParams->projectileType != AMMO_NONE && pWeapon->_Type != WEAPON_M4GR &&
           pWeapon->_Type != WEAPON_M4GR_1 && pWeapon->_Type != WEAPON_M4GR_2 && pWeapon->_Type != WEAPON_HKG3GR;
}

void CAISoldier::BeginDefensiveSuppression() {
    _DefensiveSuppressionDelay = CRulesManager::Get().FIRING_DEFENSIVESUPPRESSIONTIME;
}

void CAISoldier::Update(float dt) {
    const CAITuning &tuning = CAITuning::Get();
    trace::Man("CAISoldier::Update", *this);
    if (!_bActive)
        return;
    const CFaction *const pFaction = CFactionManager::Get().GetFaction(_pCore->_cFaction);
    if (pFaction && pFaction->_bUseSquadInterface && IsOut() && _pCore->_pCurrentGroup)
        if (CAITeam *const pGroupTeam = _pCore->_pCurrentGroup->GetTeam())
            CAIVOManager::Get().MicroEvent(VOMICROEVENT_STILLINCAPACITATED, pGroupTeam->GetLeader()->_pCore);
    if (_DefensiveSuppressionDelay > 0.0f)
        _DefensiveSuppressionDelay -= dt;
    if (IsOut() && !IsSurrendered()) {
        _CorpseTime += dt;
        _Orator.Update(dt);
        if (IsBusy())
            CAIActor::Update(dt);
        return;
    }
    if (IsSurrendered())
        return;
    SetFireSectorCone(_CurFOVDot, _Scanner._CurScanVector, false);
    CAIActor::Update(dt);
    UpdateCaches(false);
    _LastVehicleClearTimer += dt;
    _Scanner.Update(dt);
    _Gesticulator.Update(dt);
    _Orator.Update(dt);
    if (_DeathTime > 0.0f) {
        _DeathTime -= dt;
        if (_DeathTime <= 0.0f) {
            SetDamageState(_DeathQueue, _pShooterQueue, false, _CauseOfDeath);
            return;
        }
    }
    if (g_bAIPanic) {
        _VOStress = 0.0f - tuning.VO_STRESS_DECAY * dt + _VOStress;
        _VOStress = std::clamp(_VOStress, 0.0f, 100.0f);
    }
    if (_PanicLevel <= _VOStress)
        Panic();
    Bored(dt);
    CAITeam *const pTeam = GetTeam();
    if (pTeam) {
        _TeamTime += dt;
        if (_bRejoinTeam) {
            bool bInRoot = false;
            for (auto *pNode = pTeam->GetRoot()->_Soldiers.first; pNode && !bInRoot; pNode = pNode->next)
                bInRoot = pNode->info->GetAISoldier() == this;
            CAISoldier *const pLeader = pTeam->GetLeader();
            if (!bInRoot && pLeader) {
                const ZeroVector3 leaderfeetpos = pLeader->GetFeetPos(), feetpos = GetFeetPos();
                const float dx = feetpos.x - leaderfeetpos.x, dz = feetpos.z - leaderfeetpos.z;
                if (!pTeam->GetRoot()->_bSplit && Zero_sqrt(dz * dz + dx * dx) <= 15.0f) {
                    CAIManager::Get().AddSoldier(this, pTeam->GetRoot()->_Label, false, false, true, false);
                    _bRejoinTeam = false;
                }
            }
        }
    }
    CAIResourceManager &resources = CAIResourceManager::Get();
    const auto &kUser = resources._Semaphores[CAIResourceManager::GETTOTALCOVERAGE]._CurrentUser;
    if (!g_AIResourceTime || (kUser.ptr && kUser.ptr->info == _GetTotalCoverageID))
        if (CRulesManager::Get().GetTotalCoverage(this, nullptr, nullptr, false) == COVERAGE_NONE &&
                _ForcedCoverage != 1 && !_pSoldier->IsMoving()) {
            MVOMacroEvent vo;
            vo._Type = VOMACROEVENT_NEEDCOVER;
            vo._pSoldier = _pCore;
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        }
    const CGroupMemberScript *const pMember = _pCore ? _pCore->GetGroupMemberScript() : nullptr;
    const bool bSpawning = pMember && _pCore->GetGroupMemberScript()->IsSpawning();
    CWeapon *const pWeapon = GetWeapon();
    if (pTeam && pWeapon && !pWeapon->_pParams->bInfiniteAmmo && !bSpawning) {
        const AMMO_TYPE eAmmo = HasProjectileWeapon() ? pWeapon->_pParams->projectileType : pWeapon->_pParams->bulletType;
        const int iCount = _pSoldier->GetInventory()->GetCount(eAmmo);
        const int iMax = eAmmo == AMMO_NONE ? 0 : _pSoldier->GetInventory()->_MaxCount[eAmmo];
        const int iPercent = iMax ? std::clamp((iCount * 100 + iMax / 2) / iMax, 0, 100) : 0;
        if (iPercent == 0)
            SendVO(this, VOMACROEVENT_AMMOOUT, _TeamHandle, _pCore, _pCore);
        else if (!HasProjectileWeapon() && iPercent < 20)
            SendVO(this, VOMACROEVENT_AMMOLOW, _TeamHandle, _pCore);
    }
    const TIdlePosture eIdle = _pSoldier->_IdleReq;
    if (!_pSoldier->GetCivilian() && !(GetTeam() && GetTeam()->_bSyncing) &&
            _pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE && !_bMoving && !IsShiftedPosture(eIdle) && !IsOhCrap() &&
            !IsPassing() && eIdle != IDLE_AID && !IsInSpecialPosture() && _bAllowAtEaseChange &&
            _pSoldier->_pCurrentWeapon && !_pSoldier->_pCurrentWeapon->IsMounted() && !_pSoldier->IsPlayingTrigger() &&
            !_bBipodDeployed && !IsPrecisionFiring()) {
        if ((_pSoldier->IsSighted() && _bNoSighted) || FratricideRisk(true) || FacingIntoWall() ||
                (IsFinished(nullptr, AQT_DEFAULT) && _bTired && !_bWeaponsFree) || _pSoldier->IsOutOfAmmo() ||
                !_bWeaponsFree)
            AtEase(true);
    }
    if (_IdleCoverTime > 0.0f) {
        _IdleCoverTime -= dt;
        if (_IdleCoverTime < 0.0f)
            _IdleCoverTime = 0.0f;
    }
    TacticalReload(dt, true, false);
    SelfPreservation();
    if (CarriesSomebody(_pSoldier) && _bCanCarryComment) {
        CAIActor *const pCarried = _pSoldier->GetSoldier()->_pCarriedBody->_pActor;
        if (!pCarried->IsHostileTo(*this))
            CAIVOManager::Get().MicroEvent(VOMICROEVENT_CARRYING, _pCore);
    }
}

bool CAISoldier::TacticalReload(float dt, bool bRespectTimer, bool bForce) {
    if (bRespectTimer && !bForce && (IsBusy() || _pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE || IsReloading()))
        return false;
    CWeapon *const pWeapon = GetWeapon();
    if (!pWeapon)
        return false;
    const float fReloadTime = CAITuning::Get().TACTICALRELOADTIME;
    const bool bProjectile = pWeapon->_FiringMode == FIRING_PROJECTILE;
    const int iAmmo = pWeapon->_Ammo[bProjectile];
    if (!bForce && iAmmo != 0) {
        _ReloadTime = fReloadTime;
        return false;
    }
    const AMMO_TYPE eAmmo = bProjectile ? pWeapon->_pParams->projectileType : pWeapon->_pParams->bulletType;
    CAITeam *const pTeam = GetTeam();
    if (pTeam && pTeam->_pInventory->GetCount(eAmmo) == 0)
        return false;
    if (bProjectile && iAmmo > 0)
        return false;
    if (bRespectTimer) {
        _ReloadTime -= dt;
        if (_ReloadTime > 0.0f)
            return false;
    }
    if (pWeapon->_BurstTime > 0.0f)
        return false;
    _ReloadTime = fReloadTime;
    return _pSoldier->ReloadGun();
}

void CAISoldier::SelfPreservation() {
    if (_pCore && _pCore->IsSpawningOrDespawning())
        return;
    const bool bTakingFire = _bTakingFire;
    _bTakingFire = false;
    // An enemy up close breaks into whatever goes on; a distant one is still looked at below.
    if (CAIRSPManager::Get().IsAnyEnemyWithinShortRange(_pCore)) {
        _ThreatTracker.Update(0.0f, true, false);
        CAITeam *const pTeam = GetTeam();
        if (pTeam && pTeam->GetCoverPortalActionPtr() && !pTeam->IsBusyAtomic(true))
            pTeam->KillActions(true, nullptr, true, true, AER_ABORTED);
        CCinematicManager::Get().CheckOrderForInterrupt(pTeam);
        CHumanScript *const pScript = (_pCore->_eType == CCore::CT_CIVILIAN || _pCore->_eType == CCore::CT_SOLDIER)
                                              ? static_cast<CHumanScript *>(_pCore->_pScript)
                                              : nullptr;
        if (pScript)
            pScript->ClearSpawningFlags();
    }
    if (!g_AIAllowSelfPreservation || !IsPlayable() || _bSelfPreservationLockout || _bMoving ||
            (_pVehicle && !IsVehicleGunner()) || !_bAllowSelfPreservation)
        return;
    CAIThreat *const pThreat = _ThreatTracker.ChooseThreatSymetricalNoPeeking();
    if (!pThreat && (!_GrenadeDetected || CNetState::Get().IsSession()))
        return;
    CAITeam *const pOwnTeam = GetTeam();
    if (!pOwnTeam)
        return;
    if (pOwnTeam->_bHoldFire && CRulesManager::Get().GetTotalCoverage(this, nullptr, nullptr, false) != COVERAGE_NONE)
        return;
    if (pThreat) {
        CCoverZone *pZone = nullptr;
        const TCoverage eCoverage =
                CRulesManager::Get().GetCoverage(this, pThreat->_pActor->_pActor, &pZone, false, false);
        if (eCoverage >= 3 && pZone && pZone->GetEdge(GetFeetPos())->IsHighCover())
            return;
        if (!pThreat->_bCalledOut && bTakingFire)
            pThreat->_bCalledOut = true;
    }
    if (!IsBusy()) {
        if (--_SelfPreservationIdleFrames > 0)
            return;
        CAISoldierSelfPreservationActionSetup selfP(this, false, true, true, nullptr, false);
        CAIActionHandle selfH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierSelfPreservationAction *>(nullptr), &selfP);
        QueueAction(selfH, AQT_DEFAULT, nullptr, false);
    }
    _SelfPreservationIdleFrames = 5;
}

void CAISoldier::VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents, const ZeroMatrix &areaMatrix) {
    if (_LastVehicleClearTimer < 0.2f || GetClearActionPtr())
        return;
    const ZeroVector3 extentsForClear(areaExtents.x + 5.0f, areaExtents.y, areaExtents.z + 0.25f);
    CAITeam *const pTeam = GetTeam();
    if (!pTeam) {
        _LastVehicleClearTimer = 0.0f;
        KillActions(true, nullptr, true, false, AER_ABORTED);
        CAISoldierClearAreaActionSetup setup(this, extentsForClear, areaMatrix, nullptr);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierClearAreaAction *>(nullptr), &setup);
        QueueAction(actionH, AQT_DEFAULT, nullptr, false);
        return;
    }
    if (pTeam->_bIgnoreVehicles)
        return;
    for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pMate = pNode->info->GetAISoldier())
            pMate->_LastVehicleClearTimer = 0.0f;
    pTeam->KillActions(false, nullptr, false, false, AER_ABORTED);
    CAITeamClearAreaActionSetup setup(*pTeam, extentsForClear, areaMatrix, nullptr);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAITeamClearAreaAction *>(nullptr), &setup);
    pTeam->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

TAIActionQueueType CAISoldier::QueueAction(CAIActionHandle &actionH, TAIActionQueueType queue,
        CAIAction *pDependency, bool bPreQueue) {
    Stun(false);
    if (_Orator._VOState == CAIOrator::TVO_IDLE) {
        _Orator._VOState = CAIOrator::TVO_ACTIVE;
        _Orator._TimeInVOState = 0.0f;
    }
    return CAIActor::QueueAction(actionH, queue, pDependency, bPreQueue);
}

bool CAISoldier::GetRepellerVector(ZeroVector3 &inAIPos, ZeroVector3 &inAINormal, ZeroVector3 &inAIGoalDir,
        ZeroVector3 &inRepellerPos, ZeroVector3 &outVector) {
    outVector.y = 0.0f;
    inRepellerPos.y = 0.0f;
    inAIGoalDir.y = 0.0f;
    inAINormal.y = 0.0f;
    inAIPos.y = 0.0f;
    ZeroVector3 toUs(inAIPos.x - inRepellerPos.x, 0.0f - inRepellerPos.y, inAIPos.z - inRepellerPos.z);
    const float d = Zero_sqrt(toUs.x * toUs.x + toUs.z * toUs.z + toUs.y * toUs.y);
    if (d > 1.0f)
        return false;
    const float fScale = 1.0f / d;
    toUs = ZeroVector3(toUs.x * fScale, toUs.y * fScale, toUs.z * fScale);
    if (inAINormal.z * toUs.z + inAINormal.y * toUs.y + inAINormal.x * toUs.x > 0.0f)
        return false;
    const ZeroVector3 tangent1(0.0f - toUs.z, 0.0f, toUs.x), tangent2(0.0f - tangent1.x, 0.0f, 0.0f - toUs.x);
    const ZeroVector3 goal = _pCellEdge && _EdgeDistance < 3.0f ? _pCellEdge->GetNormal() : inAIGoalDir;
    const ZeroVector3 &t = goal.z * tangent1.z + goal.y * tangent1.y + goal.x * tangent1.x >
                                           goal.z * tangent2.z + goal.y * tangent2.y + goal.x * tangent2.x
                                   ? tangent1
                                   : tangent2;
    outVector = ZeroVector3(t.x * fScale, t.y * fScale, t.z * fScale);
    return true;
}

bool CAISoldier::DynamicAvoid_Update(ZeroVector3 &ioVector, float deltaTime) {
    return false;
}

TIdlePosture CAISoldier::ChooseStopPosture(CAIFormationManager::TFormationType formationType, CAICellEdge *pEdge,
        ZeroVector3 &finalPos) {
    CAITeam *const pTeam = GetTeam();
    const TIdlePosture eStand = _bWeaponsFree ? IDLE_STD_SIGHT : IDLE_STD;
    const TIdlePosture eKneel = _bWeaponsFree ? IDLE_KNL_SIGHT : IDLE_KNL;
    TIdlePosture stopPosture = CRandomManager::Get()._aiRand.GetRandFloat() < 0.6f ? eKneel : eStand;
    if (CarriesSomebody(_pSoldier) || IsLeader() || _ThreatTracker.ChooseThreat())
        stopPosture = eKneel;
    if (_bStunned)
        return IDLE_KNL_SIGHT_PIN;
    CAICellmap::TPosCode posCode;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(finalPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                &posCode, nullptr, nullptr))
        return eKneel;
    switch (static_cast<int>(formationType)) {
    case 1:
    case 2:
    case 3:
        if (!pEdge)
            break;
        if (pEdge->IsLowCover() || pEdge->IsWindow() || (posCode == CAICellmap::POS_CORNER && IsLeader()))
            stopPosture = eKneel;
        else if (pEdge->IsMedCover())
            stopPosture = eStand;
        break;
    case 6:
        if (_Role == ROLE_AUTORIFLEMAN)
            stopPosture = IDLE_STD_SIGHT;
        break;
    case CAIFormationManager::BODY:
        if (_Role == ROLE_AUTORIFLEMAN)
            stopPosture = IDLE_STD_SIGHT;
        if (pTeam) {
            // The first who carries nobody stands upright
            CAISoldier *pFirst = nullptr;
            for (int iRole = ROLE_RIFLEMAN; iRole <= ROLE_TEAMLEADER && !pFirst; iRole++) {
                CAISoldier *const p = pTeam->FindSoldierByRole(static_cast<TRole>(iRole), pTeam->_bSplit);
                if (p && !CarriesSomebody(p->_pSoldier))
                    pFirst = p;
            }
            if (pFirst == this)
                stopPosture = IDLE_STD;
        }
        break;
    default:
        break;
    }
    if (_RequestedPosture != IDLE_NONE) {
        const TIdlePosture eRequested = _RequestedPosture;
        _RequestedPosture = IDLE_NONE;
        return eRequested;
    }
    if (!ShouldEngage() || _pSoldier->_DmgState != DMG_NONE)
        stopPosture = IDLE_KNL;
    return stopPosture;
}

ZeroVector3 CAISoldier::ChooseTravelDir(CAIManager::ActionData *pData) {
    const ZeroVector3 kFeet = GetFeetPos();
    const ZeroVector3 vTravelDir = Normalize(
            ZeroVector3(pData->Target.x - kFeet.x, pData->Target.y - kFeet.y, pData->Target.z - kFeet.z));
    CAITeam *const pTeam = GetTeam();
    if (!pTeam || !_pCellEdge)
        return vTravelDir;
    unsigned short uPlace = _FormationPos;
    bool bAvoiderReady;
    if (CAITeamAvoider *const pAvoider = pTeam->GetTeamAvoider(bAvoiderReady)) {
        int iIndex = 0;
        pAvoider->GetRoute(_pCore, &iIndex);
        uPlace = kAvoiderPlace[iIndex];
    }
    ZeroVector3 vAlongWall = Normalize(_pCellEdge->GetEdgeVector());
    if (vAlongWall.z * vTravelDir.z + vAlongWall.y * vTravelDir.y + vAlongWall.x * vTravelDir.x < 0.0f)
        vAlongWall = ZeroVector3(vAlongWall.x * -1.0f, vAlongWall.y * -1.0f, vAlongWall.z * -1.0f);
    if (pData->bSameWall && pData->bHotMove) {
        const int iCount = pTeam->_Soldiers.GetCount();
        if ((iCount == 3 && uPlace == 2) || (iCount == 4 && (uPlace == 2 || uPlace == 1)))
            return vAlongWall;
    }
    return vTravelDir;
}

ZeroVector3 CAISoldier::ChooseMoveFacing(CAIManager::ActionData *pData, const ZeroVector3 &vTravelDir) {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam)
        return vTravelDir;
    CAICellEdge *pEdge;
    CAICellmap::TPosCode kPosCode;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(pData->Target, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                &pEdge, &kPosCode, nullptr, nullptr))
        return vTravelDir;
    const ZeroVector3 vSide(0.0f - vTravelDir.z, 0.0f, vTravelDir.x);
    const ZeroVector3 vBack(0.0f - vTravelDir.x, 0.0f - vTravelDir.y, 0.0f - vTravelDir.z);
    const ZeroVector3 vWall = _pCellEdge ? _pCellEdge->GetNormal() : ZeroVector3(0.0f, 0.0f, 1.0f);
    const bool bHaveSector = pData->bUseMoveFacing && !pData->bSameWall;
    unsigned short uPlace = _FormationPos;
    bool bAvoiderReady;
    if (CAITeamAvoider *const pAvoider = pTeam->GetTeamAvoider(bAvoiderReady)) {
        int iIndex = 0;
        pAvoider->GetRoute(_pCore, &iIndex);
        uPlace = kAvoiderPlace[iIndex];
    }
    // Everybody has his own side: the first ahead, the last behind, the ones between left and right (or off the wall)
    ZeroVector3 vFacing;
    switch (pTeam->_Soldiers.GetCount()) {
    case 2:
        if (uPlace == 3)
            return vTravelDir;
        vFacing = vBack;
        break;
    case 3:
        if (uPlace == 2)
            vFacing = pData->bSameWall ? vWall : vSide;
        else if (uPlace == 1)
            vFacing = vBack;
        else
            return vTravelDir;
        break;
    case 4:
        if (uPlace == 2)
            vFacing = pData->bSameWall ? vWall : vSide;
        else if (uPlace == 1)
            vFacing = pData->bSameWall ? vWall : ZeroVector3(0.0f - vSide.x, 0.0f, 0.0f - vSide.z);
        else if (uPlace == 0)
            vFacing = vBack;
        else
            return vTravelDir;
        break;
    default:
        return vTravelDir;
    }
    return bHaveSector ? pData->MoveFacing : vFacing;
}

TMovePosture CAISoldier::ChooseMovePosture(CAIManager::ActionData *pData) {
    CAITeam *const pTeam = GetTeam();
    if (pTeam->IsCarryingDeep() && !pData->bHotMove)
        return MOVE_RSH;
    if (pData->PosCode == CAICellmap::POS_STAIRS && pData->bHotMove)
        return MOVE_RSH_SLOW;
    if (!pData->bHotMove)
        return (!_pCell || _pCell->IsIndoor()) && pData->bIndoor ? MOVE_RSH : MOVE_RUN;
    const ZeroVector3 travelDir = ChooseTravelDir(pData);
    const ZeroVector3 facingDir = ChooseMoveFacing(pData, travelDir);
    return ChooseSpecialRush(facingDir, travelDir, nullptr, pTeam->_Soldiers.GetCount() == 1);
}

TReloadType CAISoldier::ChooseReloadType(bool bDucking, bool bCorner, bool bFlipped) {
    if (bCorner)
        return static_cast<TReloadType>(RELOAD_OC_RT - bFlipped);
    if (bDucking)
        return static_cast<TReloadType>(RELOAD_OC + (_PositionCode == CAICellmap::POS_WINDOW));
    return RELOAD_NORMAL;
}

TIdlePosture CAISoldier::ChooseFiringPosture(bool bForceStand, bool bForceKneel, WEAPON_TYPE *pSearchWeapon,
        bool bGentle, TFiring firingType, bool bAllowProne, bool bPrecision) {
    const bool bStand = bForceStand || (!bForceKneel && IsStanding());
    if (_pSoldier->IsOutOfAmmo() && !bPrecision) {
        const CAIRulesHelper &kRules = GetRulesHelperRoot();
        if (kRules._State == CAIRulesHelper::STATE_SUPPRESSED || kRules._bPotShot)
            return IDLE_RECOVER;
        return bStand ? IDLE_STD : IDLE_KNL;
    }
    CWeapon *pWeapon = GetWeapon();
    if (pSearchWeapon)
        pWeapon = _pSoldier->_pPrimaryWeapon;
    if (pWeapon) {
        const TIdlePosture ePosture = pWeapon->_pParams->idlePostures[bStand ? 4 : 1];
        if (ePosture != IDLE_NONE)
            return ePosture;
    }
    const TIdlePosture eIdle = _pSoldier->_IdleReq;
    if (bPrecision && IsShiftedPosture(eIdle) && IsStanding()) {
        if (eIdle == IDLE_STD_SIGHT_OC_L)
            return IDLE_STD_SIGHT_SHIFT_L;
        if (eIdle == IDLE_STD_SIGHT_OC_R)
            return IDLE_STD_SIGHT_SHIFT_R;
        return eIdle;
    }
    if (bGentle && (IsInSpecialPosture() || IsOhCrap()))
        return eIdle;
    return bStand ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT;
}

CRC CAISoldier::ChooseWaveOffAnimation(TIdlePosture &outQueuePosture) {
    switch (_pSoldier->_IdleReq) {
    case IDLE_STD:
    case IDLE_STD_SIGHT:
        outQueuePosture = IDLE_STD_SIGHT;
        return CRC("sld1_sghtStd_LineofFire");
    case IDLE_KNL:
    case IDLE_KNL_SIGHT:
        outQueuePosture = IDLE_KNL_SIGHT;
        return CRC("sld1_sghtKnl_LineofFire");
    case IDLE_GNR_HUMVEE:
        outQueuePosture = IDLE_GNR_HUMVEE;
        return CRC("sld1_gunner_look_around");
    default:
        outQueuePosture = IDLE_NONE;
        return CRC();
    }
}

TIdlePosture CAISoldier::ChooseDuckingPosture(bool bMedCover) {
    if (const CWeapon *const pWeapon = _pSoldier->_pCurrentWeapon) {
        const TIdlePosture ePosture = pWeapon->_pParams->idlePostures[bMedCover ? 5 : 2];
        if (ePosture != IDLE_NONE)
            return ePosture;
    }
    const CAIRulesHelper &kRoot = GetRulesHelperRoot();
    const bool bUnderFire = _RulesHelper._bUnderFire || kRoot._bUnderFire;
    if (kRoot._State == CAIRulesHelper::STATE_SUPPRESSED)
        return IDLE_RECOVER;
    if (bMedCover)
        return IDLE_STD_SIGHT_OC;
    return bUnderFire ? IDLE_KNL_SIGHT_OC : IDLE_KNL;
}

bool CAISoldier::LineIntersect(ZeroVector3 *pPointA, ZeroVector3 *pPointB) {
    ZeroVector3 feetPos = GetFeetPos(), ip;
    feetPos.y = 0.0f;
    ZeroPointRayDistance(feetPos, *pPointA, *pPointB, ip);
    const float x = feetPos.x - ip.x, z = feetPos.z - ip.z;
    return Zero_sqrt(z * z + x * x) < CAITuning::Get().FORMATION_LINEFORMATIONSPACING * 0.5f - 0.1f;
}

bool CAISoldier::RayIntersect(ZeroVector3 *pPoint, ZeroVector3 *pRay) {
    const float d = pRay->GetLength();
    const float fScale = d == 0.0f ? 0.0f : 1.0f / d;
    const float tx = _Pos.x - pPoint->x, tz = _Pos.z - pPoint->z;
    if (Zero_sqrt(tx * tx + tz * tz) > d)
        return false;
    const float fSide = tx * (0.0f - fScale * pRay->z) + tz * pRay->x * fScale;
    return fSide < 0.8f && -fSide < 0.8f;
}

bool CAISoldier::SphereIntersect(ZeroVector3 *pSphereCenter, float radius, ZeroVector3 *pSphereVector) {
    if (pSphereVector) {
        const ZeroVector3 kPos = GetWorldPos();
        const ZeroVector3 toUs = Normalize(
                ZeroVector3(kPos.x - pSphereCenter->x, kPos.y - pSphereCenter->y, kPos.z - pSphereCenter->z));
        const ZeroVector3 sphereVec = Normalize(*pSphereVector);
        if (toUs.z * sphereVec.z + toUs.y * sphereVec.y + toUs.x * sphereVec.x < 0.0f)
            return false;
    }
    const ZeroVector3 kPos = GetWorldPos();
    const float dx = pSphereCenter->x - kPos.x, dy = pSphereCenter->y - kPos.y, dz = pSphereCenter->z - kPos.z;
    return dz * dz + dy * dy + dx * dx < radius * radius;
}

bool CAISoldier::HotdogIntersect(ZeroVector3 *pStart, ZeroVector3 *pEnd, float radius) {
    ZeroVector3 myP(GetFeetPos().x, 0.0f, GetFeetPos().z);
    ZeroVector3 s(pStart->x, 0.0f, pStart->z), e(pEnd->x, 0.0f, pEnd->z), closestP;
    ZeroPointRayDistance(myP, s, e, closestP);
    const auto Near = [&closestP, radius](const ZeroVector3 &p) {
        const float dx = closestP.x - p.x, dy = closestP.y - p.y, dz = closestP.z - p.z;
        return Zero_sqrt(dy * dy + dz * dz + dx * dx) < radius;
    };
    if (Near(myP))
        return true;
    CAITeam *const pTeam = GetTeam();
    ZeroVector3 dest;
    if (!pTeam || !pTeam->GetSquad()->GetDestination(this, dest))
        return false;
    ZeroPointRayDistance(dest, s, e, closestP);
    return Near(dest);
}

bool CAISoldier::Threat(CAIThreat &ioThreat) {
    return true;
}

bool CAISoldier::TakesFireFrom(CAIActor &Actor, TBulletType bulletType) {
    if (_bTempInvincible && !CRulesManager::Get().WithinShortRange(Actor.GetWorldPos(), GetWorldPos()))
        return false;
    return IsHostileTo(Actor) || _bFriendlyFire;
}

ZeroVector3 CAISoldier::GetTargetPos(ZeroVector3 *pFrom) {
    if (pFrom) {
        const ZeroVector3 ourPos = GetWorldPos();
        if (CRulesManager::Get().WithinShortRange(*pFrom, ourPos) &&
                HaveLOS(*pFrom, &ourPos, false, false, true, false))
            return GetWorldPos();
    }
    const ZeroVector3 pos = GetEyePos(false, false);
    return ZeroVector3(pos.x + _TargetShift.x, _TargetShift.y + pos.y, _TargetShift.z + pos.z);
}

// The rules remember the cells of both places, and his head stays where it was asked for first
void CAISoldier::SkipTargetPos(ZeroVector3 *pFrom) {
    if (_bVirtual || _pSoldier->IsHeadPosKept()) {
        if (pFrom)
            CRulesManager::Get().WithinShortRange(*pFrom, GetWorldPos());
    } else {
        GetTargetPos(pFrom);
    }
}

bool CAISoldier::PointIsForward(const ZeroVector3 &point, float dotArc, bool bIncludeScanning, bool bGunOnly,
        ZeroVector3 *pRefVec) {
    ZeroVector3 vSource = GetEyePos(true, false);
    vSource.y = GetWorldPos().y;
    const ZeroVector3 toTarget = Normalize(ZeroVector3(point.x - vSource.x, point.y - vSource.y, point.z - vSource.z));
    ZeroVector3 facing;
    if (pRefVec)
        facing = *pRefVec;
    else if (bIncludeScanning && !_bVirtual)
        facing = _Scanner.GetScanVector(bGunOnly);
    else
        GetCurrFacing(&facing);
    return facing.z * toTarget.z + facing.y * toTarget.y + facing.x * toTarget.x >= dotArc;
}

bool CAISoldier::IsSquadLeader() {
    return GetTeam() && GetTeam()->GetSquad()->_pLeader == this;
}

bool CAISoldier::IsLeader() {
    CAITeam *pTeam = GetTeam();
    return !pTeam || pTeam->GetLeader() == this;
}

bool CAISoldier::InCover(bool bLowerCoverOnly) {
    CAIThreat *pThreat = _ThreatTracker.ChooseThreat();
    if (!pThreat || pThreat->CanSeeUs() || !(_EdgeDistance < 1.0f))
        return false;
    return !bLowerCoverOnly || (_pCellEdge && _pCellEdge->IsLowerCoverOrWindow());
}

void CAISoldier::SetPrePosture(TIdlePosture posture) {
    _PrePosture = posture;
}

bool CAISoldier::HaveLOS(const ZeroVector3 &point, const ZeroVector3 *pSourcePos, bool bFat, bool bApplyShifting,
        bool bCheckSmoke, const bool bDontChangeAnything) {
    const ZeroVector3 sourcePos = pSourcePos ? *pSourcePos : GetEyePos(bApplyShifting, bDontChangeAnything);
    const auto Free = [&point, bCheckSmoke](const ZeroVector3 &from) {
        return !CPhysicsManager::IsBlocked(from, point, bCheckSmoke);
    };
    if (!Free(sourcePos))
        return false;
    if (!bFat)
        return true;
    const ZeroVector3 forward =
            ZeroVector3(point.x - sourcePos.x, point.y - sourcePos.y, point.z - sourcePos.z).GetNormalizeXZ();
    const ZeroVector3 side(0.0f - forward.z * 0.3f, 0.0f, forward.x * 0.3f);
    return Free(ZeroVector3(sourcePos.x + side.x, sourcePos.y, sourcePos.z + side.z)) &&
           Free(ZeroVector3(sourcePos.x - side.x, sourcePos.y, sourcePos.z - side.z));
}

bool CAISoldier::IsStanding() {
    switch (_pSoldier->_IdleReq) {
    case IDLE_STD:
    case IDLE_STD_SIGHT:
    case IDLE_STD_SIGHT_SHIFT_L:
    case IDLE_STD_SIGHT_SHIFT_R:
    case IDLE_STD_SIGHT_OC:
    case IDLE_STD_SIGHT_OC_L:
    case IDLE_STD_SIGHT_OC_R:
    case IDLE_STD_SIGHT_PIN:
    case IDLE_STD_SIGHT_PIN_L:
    case IDLE_STD_SIGHT_PIN_R:
    case IDLE_STD_PASS_L:
    case IDLE_STD_PASS_R:
    case IDLE_STD_CARRY:
    case IDLE_STD_TAGGED:
    case IDLE_GNR:
    case IDLE_GNR_HUMVEE:
    case IDLE_GNR_HUMVEE_ROT_L:
    case IDLE_GNR_HUMVEE_ROT_R:
    case IDLE_STD_RADIO:
    case IDLE_STD_RADIO_LISTEN:
    case IDLE_STD_ATTN:
    case IDLE_WND:
        return true;
    default:
        return false;
    }
}

bool CAISoldier::IsKneeling() {
    switch (_pSoldier->_IdleReq) {
    case IDLE_KNL:
    case IDLE_KNL_SIGHT:
    case IDLE_KNL_SIGHT_SHIFT_L:
    case IDLE_KNL_SIGHT_SHIFT_R:
    case IDLE_KNL_SIGHT_OC:
    case IDLE_KNL_SIGHT_OC_L:
    case IDLE_KNL_SIGHT_OC_R:
    case IDLE_KNL_SIGHT_PIN:
    case IDLE_KNL_PASS_L:
    case IDLE_KNL_PASS_R:
    case IDLE_KNL_CARRY:
    case IDLE_KNL_RADIO:
    case IDLE_KNL_RADIO_LISTEN:
    case IDLE_KNL_MAP:
    case IDLE_KNL_MORTAR:
        return true;
    default:
        return false;
    }
}

bool CAISoldier::IsShifting(bool bPreCheck) {
    if (IsShiftedPosture(_pSoldier->_IdleReq))
        return true;
    return bPreCheck && !_pSoldier->IsIdle(_pSoldier->_IdleReq) && IsShiftedPosture(_PrePosture);
}

bool CAISoldier::IsLeaning() {
    return false;
}

bool CAISoldier::IsOhCrap() {
    switch (_pSoldier->_IdleReq) {
    case IDLE_KNL_SIGHT_OC:
    case IDLE_KNL_SIGHT_OC_L:
    case IDLE_KNL_SIGHT_OC_R:
    case IDLE_STD_SIGHT_OC:
    case IDLE_STD_SIGHT_OC_L:
    case IDLE_STD_SIGHT_OC_R:
    case IDLE_KNL_SIGHT_PIN:
    case IDLE_STD_SIGHT_PIN:
    case IDLE_STD_SIGHT_PIN_L:
    case IDLE_STD_SIGHT_PIN_R:
    case IDLE_RECOVER:
    case IDLE_GNR_HUMVEE_OC:
        return true;
    default:
        return false;
    }
}

bool CAISoldier::IsPinned() {
    return IsPinnedPosture(_pSoldier->_IdleReq);
}

bool CAISoldier::IsRecovering() {
    return IsPinnedPosture(_pSoldier->_IdleReq);
}

bool CAISoldier::IsPassing() {
    const TIdlePosture idle = _pSoldier->_IdleReq;
    return idle == IDLE_STD_PASS_L || idle == IDLE_STD_PASS_R || idle == IDLE_KNL_PASS_L || idle == IDLE_KNL_PASS_R;
}

bool CAISoldier::IsStretchering() {
    return false;
}

bool CAISoldier::IsDucking() {
    return IsOhCrap();
}

bool CAISoldier::IsReloading() {
    return _pSoldier->IsQueuedTrigger(TRIGGER_RELOAD) || _pSoldier->IsQueuedTrigger(TRIGGER_RELOAD_OF) ||
           _pSoldier->IsQueuedTrigger(TRIGGER_RELOAD_SAW);
}

bool CAISoldier::IsInSpecialPosture() {
    switch (_pSoldier->_IdleReq) {
    case IDLE_KNL_CARRY:
    case IDLE_STD_CARRY:
    case IDLE_STD_TAGGED:
    case IDLE_GNR:
    case IDLE_GNR_HUMVEE:
    case IDLE_GNR_HUMVEE_ROT_L:
    case IDLE_GNR_HUMVEE_ROT_R:
    case IDLE_KNL_RADIO:
    case IDLE_KNL_RADIO_LISTEN:
    case IDLE_STD_RADIO:
    case IDLE_STD_RADIO_LISTEN:
    case IDLE_KNL_MAP:
    case IDLE_FIX_MID:
    case IDLE_STD_ATTN:
    case IDLE_KNL_MORTAR:
    case IDLE_DRAG:
    case IDLE_WND:
        return true;
    default:
        return false;
    }
}

// The original asks whether he is dead or knocked out first and answers the same either way
bool CAISoldier::IsSurrendered() {
    return false;
}

bool CAISoldier::IsAiding() {
    return _pSoldier->_IdleReq == IDLE_AID;
}

bool CAISoldier::IsHoldingFire() {
    CAISoldierFireAction *pFire = GetSoldierFireActionPtr();
    return !pFire || pFire->_Data._bHoldFire;
}

CAISoldierFireAction *CAISoldier::GetSoldierFireActionPtr() {
    return GetFirePtr(false);
}

int CAISoldier::GetPostureHeight() {
    if (IsKneeling())
        return 1;
    return IsStanding() && IsOhCrap() && !IsShiftedPosture(_pSoldier->_IdleReq) ? 1 : 2;
}

int CAISoldier::CalcPostureHeight(TIdlePosture kPosture) {
    return kPosture == IDLE_STD || kPosture == IDLE_STD_SIGHT ? 2 : 1;
}

CAISquad *CAISoldier::GetSquad() {
    CAITeam *pTeam = GetTeam();
    return pTeam ? pTeam->GetSquad() : nullptr;
}

void CAISoldier::SetVirtual(bool bVirtual, ZeroVector3 *pPos, ZeroVector3 *pV) {
    _bVirtual = bVirtual;
    if (!_bVirtual)
        return;
    if (pPos)
        _VirtualEyePos = *pPos;
    if (pV)
        _VirtualFacing = *pV;
}

float CAISoldier::CalculateFirepower() {
    return GetWeapon() && GetSoldierFireActionPtr() ? FIREPOWER_NORMAL : 0.0f;
}

ZeroVector3 CAISoldier::GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) {
    if (_bVirtual)
        return _VirtualEyePos;
    ZeroVector3 eye;
    if (bDontChangeAnything) {
        const ZeroVector4 &kHead = _pSoldier->_pCtHead->_WorldMtx.posit___;
        eye = ZeroVector3(kHead.x, kHead.y, kHead.z);
    } else {
        eye = _pSoldier->GetHeadPos();
    }
    eye.y = _pVehicle ? eye.y + 0.5f : GetFeetPos().y + CAISOLDIERFEETEYEDIFF;
    if (bApplyShifting)
        eye = ZeroVector3(_TargetShift.x + eye.x, _TargetShift.y + eye.y, _TargetShift.z + eye.z);
    return eye;
}

void CAISoldier::GetCurrFacing(ZeroVector3 *pOutFacing) {
    if (_bVirtual) {
        *pOutFacing = _VirtualFacing;
        return;
    }
    const float angle = _pSoldier->_CurAngle;
    *pOutFacing = {Zero_sin(angle), 0.0f, Zero_cos(angle)};
}

ZeroVector3 CAISoldier::GetStopFacing() {
    if (_bVirtual)
        return _VirtualFacing;
    const float angle = _pSoldier->_RequestedDir;
    return {Zero_sin(angle), 0.0f, Zero_cos(angle)};
}

ZeroMsgHandlerResult CAISoldier::HandleMsg(MFiredUpon &Msg, const ZeroMsgInfo &Info) {
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAISoldier::HandleMsg(MAILowAmmo &Msg, const ZeroMsgInfo &Info) {
    AddVOStress(CAITuning::Get().VO_STRESS_LOWAMMO);
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAISoldier::HandleMsg(MAINoAmmo &Msg, const ZeroMsgInfo &Info) {
    AddVOStress(CAITuning::Get().VO_STRESS_OUTOFAMMO);
    return CAPTURED_MSGRES;
}

ZeroMsgHandlerResult CAISoldier::HandleMsg(MCharacterBulletHit &Msg, const ZeroMsgInfo &Info) {
    SetDamageState(Msg._DmgState, Msg._pShooterCore, true, Msg._CauseOfDeath);
    return CAPTURED_MSGRES;
}

void CAISoldier::LogBullet(MBulletDetected &Msg) {
    if (!Msg._pShooter)
        return;
    if (TakesFireFrom(*Msg._pShooter, Msg._bulletType)) {
        _ThreatTracker._pLastShooter = Msg._pShooter->_pCore;
        _ThreatTracker._LastShooterTime = 1.0f;
        AddVOStress(Msg._vfrWeight * CAITuning::Get().VO_STRESS_BULLETDETECTED);
    }
    if (g_AIAllowSelfPreservation && IsHostileTo(*Msg._pShooter))
        _bTakingFire = 1;
}

CCore *CAISoldier::GetFlankedBy() {
    for (auto it = _ThreatTracker._Threats.GetHead(); it.ptr; it.ptr = it.ptr->next) {
        CAIActor *pActor = it.ptr->info._pActor->_pActor;
        if ((it.ptr->info._Flags & 2) || !pActor || !pActor->_bActive || pActor->IsOut() || !pActor->IsHostileTo(*this))
            continue;
        const TCoverage coverage = CRulesManager::Get().GetCoverage(this, pActor, nullptr, true, false);
        if ((coverage == COVERAGE_NONE || coverage == COVERAGE_PRONE) &&
                pActor->_ThreatTracker.FindThreatByActor(this))
            return pActor->_pCore;
    }
    return nullptr;
}

void CAISoldier::Secure() {
    _bSecure = 1;
    _PreSecure = _pSoldier->_DmgState;
    _pSoldier->SetDamageState(DMG_AIDED);
    CScoreManager::s_pMe->Increment(18, _pCore->_cFaction, 1);
}

void CAISoldier::Unsecure() {
    _bSecure = 0;
    _pSoldier->SetDamageState(_PreSecure);
    CScoreManager::s_pMe->Increment(18, _pCore->_cFaction, -1);
}

void CAISoldier::AidedUnsecure() {
    _bSecure = 0;
}

bool CAISoldier::PointReachable(const ZeroVector3 &Point, const ZeroVector3 &From, bool bCrossThresholds,
        CAISoldier *pSkip, ZeroList<ZeroVector3> *pTakenList, float allowedEdgeDistance, bool bDoSoldierProxCheck,
        bool bDoLOSCheck, bool bIgnoreSameTeamSoldiers, float allowedSoldierDistance, bool bAllowStairs) {
    CAICell *const pCell = CAICellmap::Get().GetCell(Point, nullptr, 2.0f);
    if (!pCell || pCell->IsBlocked() || (!bAllowStairs && pCell->IsStairs()))
        return false;
    const auto Same = [](float d) { return (d > 0.0f ? d : 0.0f - d) <= 0.001f; };
    if (Same(Point.x - From.x) && Same(Point.y - From.y) && Same(Point.z - From.z))
        return true;
    float fEdgeDistance;
    if (CAICellmap::Get().GetEdgeDataNearPoint(Point, nullptr, pCell, nullptr, nullptr, nullptr, &fEdgeDistance, nullptr,
                nullptr, nullptr, nullptr) &&
            fEdgeDistance < allowedEdgeDistance)
        return false;
    if (!bCrossThresholds)
        if (CAICell *const pFromCell = CAICellmap::Get().GetCell(From, nullptr, 2.0f))
            if (pFromCell->IsIndoor() != pCell->IsIndoor())
                return false;
    if (bDoLOSCheck && CAICellmap::Get().LineCellCollides(pCell, &Point, &From, nullptr, nullptr, nullptr, false, nullptr, nullptr,
                               _pCore, false))
        return false;
    if (!bDoSoldierProxCheck)
        return true;
    if (pTakenList)
        for (auto *pNode = pTakenList->first; pNode; pNode = pNode->next)
            if (CloseToPoint(Point, pNode->info, CAITuning::Get().FORMATION_LINEFORMATIONSPACING))
                return false;
    CAITeam *const pTeam = GetTeam();
    CAITeam *const pRoot = pTeam ? pTeam->GetRoot() : nullptr;
    ZeroList<CCore *> people;
    CAIManager::Get().GetHumanTargetList(people);
    for (auto *pNode = people.first; pNode; pNode = pNode->next) {
        CAISoldier *const pOther = pNode->info->GetAISoldier();
        if (!pOther || pOther == pSkip || pOther == this || pOther->IsOut())
            continue;
        if (bIgnoreSameTeamSoldiers && pOther->GetTeam() && pOther->GetTeam()->GetRoot() == pRoot)
            continue;
        if (CloseToPoint(Point, pOther->GetWorldPos(), allowedSoldierDistance))
            return false;
    }
    return true;
}

ZeroVector3 CAISoldier::FindTarget(ZeroVector3 &Target, float Distance, bool bCrossThresholds,
        ZeroList<ZeroVector3> *pTakenList) {
    CAIManager &manager = CAIManager::Get();
    const CAITuning &tuning = CAITuning::Get();
    if (Distance < 0.5f)
        Distance = 0.5f;
    CAICell *const pTargetCell = CAICellmap::Get().GetCell(Target, nullptr, 2.0f);
    if (this == manager._pTrackSoldier)
        manager._ExtraPoints.RemoveAll();
    // Towards him first, then all around, a little further out each time
    const auto Try = [&](float fAngle, const ZeroVector3 &v, ZeroVector3 &dest) {
        const float fSin = Zero_sin(fAngle), fCos = Zero_cos(fAngle);
        dest = ZeroVector3(Target.x + (fSin * v.z + fCos * v.x), Target.y + v.y, (fCos * v.z - fSin * v.x) + Target.z);
        if (this == manager._pTrackSoldier)
            manager._ExtraPoints.Prepend(dest);
        if (!CAICellmap::Get().GetCell(dest, nullptr, 2.0f))
            return false;
        return !pTargetCell || PointReachable(dest, Target, bCrossThresholds, nullptr, pTakenList,
                                       tuning.FORMATION_EDGESELECTIONSNAPDISTANCE, true, true, false,
                                       tuning.FORMATION_LINEFORMATIONSPACING, true);
    };
    ZeroVector3 dest;
    for (float extraD = 0.0f; extraD < 3.0f; extraD += 0.25f) {
        const ZeroVector3 kFeet = GetFeetPos();
        ZeroVector3 v(kFeet.x - Target.x, kFeet.y - Target.y, kFeet.z - Target.z);
        const double dx = v.x, dy = v.y, dz = v.z;
        const float d = static_cast<float>(std::sqrt(dz * dz + dx * dx + dy * dy));
        const float fScale = d == 0.0f ? 0.0f : 1.0f / d, fLength = extraD + Distance;
        v = ZeroVector3(fScale * v.x * fLength, fScale * v.y * fLength, v.z * fScale * fLength);
        for (float fAngle = -0.7853982f; fAngle < 0.7853982f; fAngle += 0.05f)
            if (Try(fAngle, v, dest))
                return dest;
        for (float fAngle = 0.0f; fAngle < 6.2831855f; fAngle += 0.05f)
            if (Try(fAngle, v, dest))
                return dest;
    }
    return Target;
}

bool CAISoldier::FindReachablePoint(ZeroVector3 &Point, float MaxDistance, float SearchIncrement,
        bool bCrossThresholds, ZeroList<ZeroVector3> *pTakenList) {
    CAIManager &manager = CAIManager::Get();
    const bool bTrack = this == manager._pTrackSoldier;
    if (bTrack)
        manager._ExtraPoints.RemoveAll();
    const ZeroVector3 feetpos = GetFeetPos();
    if (bTrack)
        manager._ExtraPoints.Prepend(Point);
    const auto Reachable = [&](const ZeroVector3 &p) {
        return PointReachable(p, feetpos, bCrossThresholds, nullptr, pTakenList, 0.8f, true, false, false,
                CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true);
    };
    if (Reachable(Point))
        return true;
    for (float r = SearchIncrement; r <= MaxDistance; r += SearchIncrement) {
        const float fStep = SearchIncrement / r;
        for (float fAngle = -3.1415927f; fAngle < 3.1415927f; fAngle += fStep) {
            const ZeroVector3 dest(Zero_sin(fAngle) * r + Point.x, Point.y, Zero_cos(fAngle) * r + Point.z);
            if (bTrack)
                manager._ExtraPoints.Prepend(dest);
            if (Reachable(dest)) {
                Point = dest;
                return true;
            }
        }
    }
    return false;
}

bool CAISoldier::FindReachablePoints(ZeroList<ZeroVector3> &Points, float MaxDistance, float SearchIncrement,
        bool bCrossThresholds, ZeroList<ZeroVector3> *pTakenList) {
    CAIManager &manager = CAIManager::Get();
    const bool bTrack = this == manager._pTrackSoldier;
    if (bTrack)
        manager._ExtraPoints.RemoveAll();
    const ZeroVector3 feetpos = GetFeetPos();
    const auto AllReachable = [&](float dx, float dz, bool bShow) {
        for (auto *pNode = Points.first; pNode; pNode = pNode->next) {
            const ZeroVector3 p(dx + pNode->info.x, pNode->info.y, pNode->info.z + dz);
            if (bShow)
                manager._ExtraPoints.Prepend(p);
            if (!PointReachable(p, feetpos, bCrossThresholds, nullptr, pTakenList, 0.8f, true, false, false,
                        CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true))
                return false;
        }
        return true;
    };
    if (AllReachable(0.0f, 0.0f, false))
        return true;
    for (float r = SearchIncrement; r <= MaxDistance; r += SearchIncrement) {
        const float fStep = SearchIncrement / r;
        for (float fAngle = -3.1415927f; fAngle < 3.1415927f; fAngle += fStep) {
            const float dx = Zero_sin(fAngle) * r, dz = Zero_cos(fAngle) * r;
            if (!AllReachable(dx, dz, bTrack))
                continue;
            for (auto *pNode = Points.first; pNode; pNode = pNode->next) {
                pNode->info.x += dx;
                pNode->info.z += dz;
            }
            return true;
        }
    }
    return false;
}

bool CAISoldier::KillActions(bool bRespectAtomic, CAIAction *pSkipAction, bool bRespectLateKill, bool bAllowSP,
        TActionEndReason eAER) {
    if (!CAIActor::KillActions(bRespectAtomic, pSkipAction, bRespectLateKill, bAllowSP, eAER))
        return false;
    FlushSpeech();
    return true;
}

bool CAISoldier::ShouldEngage() {
    if (_Role == ROLE_SQUADLEADER) {
        // The squad leader fights only when hardly anybody is left.
        CAITeam *pTeam = GetTeam();
        if (!pTeam)
            return false;
        int count = pTeam->_Soldiers.GetCount();
        for (CAIBuddyTeam *pBuddyTeam : pTeam->_pBuddyTeams)
            if (pBuddyTeam)
                count += pBuddyTeam->GetSoldierCount(false);
        return count < 3;
    }
    return _pSoldier->_DmgState < 2 && !IsCarrying();
}

void CAISoldier::Render(ZeroCamera *pCamera) {
    CAIActor::Render(pCamera);
}

void CAISoldier::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActor::LoadSave(pStream, pass);
    _FireSectorCone.LoadSave(pStream, pass);
    _Scanner.LoadSave(pStream, pass);
    _Gesticulator.LoadSave(pStream, pass);
    _Orator.LoadSave(pStream, pass);
    LoadSave_CoreList(_InFireSectorList, pStream, pass);
    LoadSave_CoreList(_InViewConeList, pStream, pass);
    const uint32_t kPosCodeBits = CBitStream::CalcBitSize(8), kRoleBits = CBitStream::CalcBitSize(ROLE_COUNT),
                   kDamageBits = CBitStream::CalcBitSize(DMG_COUNT);
    switch (pass) {
    case LSP_LINK_SAVE:
        _TeamHandle.Save(pStream);
        CLoadSave::SavePtr(pStream, _pSoldier);
        CLoadSave::SavePtr(pStream, _pVehicle);
        CLoadSave::SavePtr(pStream, _pShooterQueue);
        break;
    case LSP_LINK_LOAD:
        _TeamHandle.Load(pStream);
        _pSoldier = static_cast<CHuman *>(CLoadSave::LoadPtr(pStream));
        _pVehicle = static_cast<CVehicle *>(CLoadSave::LoadPtr(pStream));
        _pShooterQueue = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBits(static_cast<uint32_t>(_Flags), 32);
        pStream->WriteBits(static_cast<uint32_t>(_Flags >> 32), 32);
        pStream->WriteVector3(_Pos);
        pStream->WriteBit(_pCell != nullptr);
        if (_pCell)
            pStream->WriteCRC(_pCell->GetName());
        pStream->WriteBit(_pCellEdge != nullptr);
        if (_pCellEdge)
            pStream->WriteCRC(_pCellEdge->_Name);
        pStream->WriteF32(_EdgeDistance);
        pStream->WriteF32(_CornerDistance);
        pStream->WriteVector3(_CellCheckOffset);
        pStream->WriteVector3(_Facing);
        pStream->WriteBits(static_cast<uint32_t>(_PositionCode), kPosCodeBits);
        pStream->WriteBits(_FormationPos, 16);
        pStream->WriteVector3(_CurTarget);
        pStream->WriteVector3(_LastRequestedFacing);
        pStream->WriteBits(static_cast<uint32_t>(_ForcedCoverage), 32);
        pStream->WriteF32(_CoverBonus);
        pStream->WriteF32(_CornerCoverDot);
        pStream->WriteF32(_LastVehicleClearTimer);
        pStream->WriteVector3(_TargetShift);
        pStream->WriteBits(static_cast<uint32_t>(_RequestedPosture), 32);
        pStream->WriteBits(static_cast<uint32_t>(_PrePosture), 32);
        pStream->WriteVector3(_VirtualFacing);
        pStream->WriteVector3(_VirtualEyePos);
        pStream->WriteBits(static_cast<uint32_t>(_Role), kRoleBits);
        for (const float f : {_IdleCoverTime, _LazyTime, _VOStress, _ReloadTime, _PanicLevel, _TeamTime, _BoredTime,
                     _IdleTime, _DeathTime})
            pStream->WriteF32(f);
        pStream->WriteBits(static_cast<uint32_t>(_DeathQueue), kDamageBits);
        pStream->WriteBits(static_cast<uint32_t>(_PreSecure), kDamageBits);
        pStream->WriteF32(_CorpseTime);
        pStream->WriteBits(_GrenadeDetected, 32);
        pStream->WriteBits(_GetTotalCoverageID, 32);
        pStream->WriteBits(_SelfPreservationID, 32);
        pStream->WriteBits(_UnderFireID, 32);
        pStream->WriteBits(_FireSectorID, 32);
        pStream->WriteBits(static_cast<uint32_t>(_CauseOfDeath), 4);
        pStream->WriteBits(static_cast<uint32_t>(_SelfPreservationIdleFrames), 32);
        pStream->WriteF32(_DefensiveSuppressionDelay);
        pStream->WriteBits(static_cast<uint8_t>(_bActingInCinematic), 8);
        break;
    case LSP_LOAD: {
        const uint32_t uLow = pStream->ReadBits(32);
        _Flags = static_cast<uint64_t>(pStream->ReadBits(32)) << 32 | uLow;
        _Pos = pStream->ReadVector3();
        _pCell = pStream->ReadBit() ? CAICellmap::Get().FindCellByName(pStream->ReadCRC()) : nullptr;
        _pCellEdge = pStream->ReadBit() ? CAICellmap::Get().FindEdgeByName(pStream->ReadCRC()) : nullptr;
        _EdgeDistance = pStream->ReadF32();
        _CornerDistance = pStream->ReadF32();
        _CellCheckOffset = pStream->ReadVector3();
        _Facing = pStream->ReadVector3();
        _PositionCode = static_cast<CAICellmap::TPosCode>(pStream->ReadBits(kPosCodeBits));
        _FormationPos = static_cast<unsigned short>(pStream->ReadBits(16));
        _CurTarget = pStream->ReadVector3();
        _LastRequestedFacing = pStream->ReadVector3();
        _ForcedCoverage = static_cast<int>(pStream->ReadBits(32));
        _CoverBonus = pStream->ReadF32();
        _CornerCoverDot = pStream->ReadF32();
        _LastVehicleClearTimer = pStream->ReadF32();
        _TargetShift = pStream->ReadVector3();
        _RequestedPosture = static_cast<TIdlePosture>(pStream->ReadBits(32));
        _PrePosture = static_cast<TIdlePosture>(pStream->ReadBits(32));
        _VirtualFacing = pStream->ReadVector3();
        _VirtualEyePos = pStream->ReadVector3();
        _Role = static_cast<TRole>(pStream->ReadBits(kRoleBits));
        for (float *const p : {&_IdleCoverTime, &_LazyTime, &_VOStress, &_ReloadTime, &_PanicLevel, &_TeamTime,
                     &_BoredTime, &_IdleTime, &_DeathTime})
            *p = pStream->ReadF32();
        _DeathQueue = static_cast<TDamageState>(pStream->ReadBits(kDamageBits));
        _PreSecure = static_cast<TDamageState>(pStream->ReadBits(kDamageBits));
        _CorpseTime = pStream->ReadF32();
        _GrenadeDetected = pStream->ReadBits(32);
        _GetTotalCoverageID = pStream->ReadBits(32);
        _SelfPreservationID = pStream->ReadBits(32);
        _UnderFireID = pStream->ReadBits(32);
        _FireSectorID = pStream->ReadBits(32);
        _CauseOfDeath = static_cast<DAMAGE_SCORE_TYPE>(pStream->ReadBits(4));
        _SelfPreservationIdleFrames = static_cast<int>(pStream->ReadBits(32));
        _DefensiveSuppressionDelay = pStream->ReadF32();
        _bActingInCinematic = static_cast<char>(pStream->ReadBits(8));
        break;
    }
    default:
        break;
    }
}

CLoadSave::TSaveLoadError CAISoldier::IsReadyToSave() {
    return eSuccess;
}

void CAISoldier::AddVOStress(float deltaStress) {
    if (!g_bAIPanic)
        return;
    _VOStress += deltaStress;
    if (_VOStress < 0.0f)
        _VOStress = 0.0f;
    else if (_VOStress > MAXVOSTRESS)
        _VOStress = MAXVOSTRESS;
}

bool CAISoldier::IsPanicked() {
    return _VOStress >= _PanicLevel;
}

bool CAISoldier::IsPlayable() {
    return _pCore->_pScript &&
           static_cast<CHumanScript *>(_pCore->_pScript)->GetGroupMemberScript()->_eController ==
                   CEntityScript::CONTROLLER_HUMAN;
}

void CAISoldier::Bored(float dt) {
    _bTired = false;
    CAITeam *const pTeam = GetTeam();
    if (!IsPlayable() || !_bAllowBoredom)
        return;
    if (!IsWalking(_pSoldier->_pAnim) && !_pSoldier->IsFiring() && !_ThreatTracker.ChooseThreat()) {
        _IdleTime += dt;
        if (!IsBusy() && _BoredTime > 0.0f) {
            _BoredTime -= dt;
            if (IsStanding())
                _BoredTime -= dt * 2.0f;
            if (_BoredTime > 0.0f)
                return;
        }
    } else {
        _IdleTime = 0.0f;
    }
    // One of a team at a time
    if (pTeam && pTeam->_SlowDesyncTimeLeft > 0.0f)
        return;
    const float fBoredTime = CAITuning::Get().BORED_TIME;
    _BoredTime = CalcDesyncTime() + fBoredTime;
    if (IsWalking(_pSoldier->_pAnim) || _ThreatTracker.ChooseThreat() ||
            _pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE || _Orator.Busy(3.4028235e+38f) || IsPanicked() || IsBusy())
        return;
    if (pTeam && pTeam->IsBusy())
        return;
    _bTired = true;
    const TIdlePosture eIdle = _pSoldier->_IdleReq;
    if (eIdle != IDLE_KNL && eIdle != IDLE_KNL_SIGHT && eIdle != IDLE_STD && eIdle != IDLE_STD_SIGHT &&
            eIdle != IDLE_STD_CARRY)
        return;
    ZeroRandom &kRand = CRandomManager::Get()._aiRand;
    if (IsStanding() && !_bWeaponsFree) {
        SetStopPosture(IDLE_KNL, true, true);
    } else {
        if (kRand.GetRandFloat() < 0.25f)
            return;
        static const char *const knlBoredAnims[3] = {"sld1_knl_rubNeck", "sld1_knl_rubNose", "sld1_knl_wipeShoulder"};
        static const char *const stdBoredAnims[4] = {"sld1_std_fixHelmet", "sld1_std_rubCheek", "sld1_std_lookUp", "sld1_std_adjust"};
        const char *const szAnim = IsStanding() ? stdBoredAnims[kRand.GetRand() & 3] : knlBoredAnims[kRand.GetRand() % 3];
        _pSoldier->QueueCustomAnim(CRC(szAnim), nullptr, eIdle, eIdle, true, true, nullptr);
    }
    if (pTeam)
        pTeam->_SlowDesyncTimeLeft = (kRand.GetRandCentered() * 0.25f + 0.5f) * fBoredTime;
}

void CAISoldier::Panic() {
    // Nothing comes of it in the original either: it only draws its numbers
    if (!g_bAIPanic || IsBusy() || _pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
        return;
    ZeroRandom &kRand = CRandomManager::Get()._aiRand;
    if (kRand.GetRandFloat() * 100.0f <= CAITuning::Get().VO_STRESS_PANICACTIONCHANCE && _ThreatTracker.ChooseThreat())
        kRand.GetRandFloat();
}

CAISoldier::TRole operator+(const CAISoldier::TRole &l, const int &r) {
    return static_cast<CAISoldier::TRole>(static_cast<int>(l) + r);
}

void CAISoldier::SetTeam(CAITeamHandle kTeamHandle) {
    _TeamHandle = kTeamHandle;
    _TeamTime = 0.0f;
    if (CAITeam *pTeam = _TeamHandle.GetAITeam())
        _ThreatTracker._pPool = &pTeam->_ThreatPool;
}

bool CAISoldier::IsCarrying() {
    CSoldier *pSoldier = _pSoldier->GetSoldier();
    return pSoldier && pSoldier->_pCarriedBody;
}

bool CAISoldier::IsDropping() {
    // The original does not ask whether the human is a soldier; civilians have other fields there.
    CSoldier *pSoldier = _pSoldier->GetSoldier();
    return pSoldier && pSoldier->_bDropping;
}

bool CAISoldier::IsCarried() {
    CSoldier *pSoldier = _pSoldier->GetSoldier();
    return pSoldier && pSoldier->_bBody;
}

bool CAISoldier::HasShootPermission() {
    return true;
}

float CAISoldier::ChooseShotDecayTime() {
    return (CRandomManager::Get()._aiRand.GetRandCentered() * 0.5f + 1.0f) * CAITuning::Get().POINTFIRE_SHOTDECAYTIME;
}

bool CAISoldier::HaveSafeShotAt(const ZeroVector3 &targetPos, ZeroVector3 *pSourcePos, bool bSkipLOS,
        TIdlePosture *pFuturePosture) {
    if (!bSkipLOS) {
        ZeroVector3 checkPos;
        if (pSourcePos)
            checkPos = ZeroVector3(pSourcePos->x, GetEyePos(false, false).y, pSourcePos->z);
        if (!HaveLOS(targetPos, pSourcePos ? &checkPos : nullptr, false, true, true, false))
            return false;
    }
    if (g_AIEvilBravo)
        return true;
    CCore *lplpCores[128];
    CAISquad *const pSquad = CAIManager::Get().GetSquad(_pCore->_cFaction);
    const int iCount = pSquad ? pSquad->GetCoreList(lplpCores, 128) : 0;
    ZeroVector3 pos = pSourcePos ? *pSourcePos : GetFeetPos();
    for (int i = 0; i < iCount; i++) {
        CAISoldier *const pOther = lplpCores[i]->GetAISoldier();
        if (!pOther || pOther == this || !pOther->ShouldEngage())
            continue;
        ZeroVector3 opos = pOther->GetWorldPos();
        const int iOtherHeight = pOther->GetPostureHeight();
        const ZeroVector3 toOther = ZeroVector3(opos.x - pos.x, 0.0f, opos.z - pos.z).GetNormalize();
        const ZeroVector3 facing =
                ZeroVector3(targetPos.x - pos.x, targetPos.y - pos.y, targetPos.z - pos.z).GetNormalizeXZ();
        const float fDot = toOther.z * facing.z + toOther.y * facing.y + toOther.x * facing.x;
        if (fDot <= GetFratricideDot(pos, opos) - 0.1f)
            continue;
        const float dx = pos.x - opos.x, dy = pos.y - opos.y, dz = pos.z - opos.z;
        if (Zero_sqrt(dz * dz + dy * dy + dx * dx) < FRATRICIDEDIST &&
                (pFuturePosture ? CalcPostureHeight(*pFuturePosture) : GetPostureHeight()) <= iOtherHeight)
            return false;
    }
    return true;
}

float CAISoldier::CalcDesyncTime() {
    if (!g_bSyncDelay || GetRulesHelperRoot()._bPotShot)
        return 0.0f;
    constexpr float order[ROLE_COUNT] = {0.0f, 3.0f, 2.0f, 1.0f, 0.0f, 0.0f};
    return order[_Role] * 0.25f;
}

void CAISoldier::TweakShootPos(ZeroVector3 &ioTarget, CAIActor *pShooter) {
    if (!pShooter || !pShooter->GetSoldierPtr())
        return;
    if (pShooter->GetWeapon()->_Type == WEAPON_RPG7) {
        ioTarget.y = GetWorldPos().y;
        return;
    }
    const float eye = GetEyePos(false, false).y;
    ioTarget.y = (eye + GetWorldPos().y) * 0.5f;
}

CAIBuddyTeam *CAISoldier::GetBuddyTeam() {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam || IsOut())
        return nullptr;
    if (pTeam->GetRoot() != pTeam)
        return static_cast<CAIBuddyTeam *>(pTeam);
    const int iRank = kRolesRemap[_Role];
    if (iRank < 0)
        return nullptr;
    return pTeam->_pBuddyTeams[iRank < FirstBuddies(*pTeam) ? 0 : 1];
}

int CAISoldier::GetBuddyTeamIndex() {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam || IsOut())
        return -1;
    if (pTeam->GetRoot() == pTeam) {
        const int iRank = kRolesRemap[_Role];
        return iRank < 0 ? -1 : iRank >= FirstBuddies(*pTeam);
    }
    CAITeam *const pParent = pTeam->GetParent();
    return pParent ? pParent->_pBuddyTeams[0] != pTeam : -1;
}

bool CAISoldier::IsDefensiveSuppressing() {
    CAISoldierSelfPreservationAction *pAction = GetSelfPreservationPtr();
    return pAction && (pAction->_Data._Flags & 1) && pAction->_State == CAISoldierSelfPreservationAction::STATE_FIRING &&
           (pAction->_Data._Flags & 0x20);
}

void CAISoldier::Stun(bool bStunned) {
    _bStunned = bStunned;
    if (bStunned) {
        KillActions(true, nullptr, false, false, AER_ABORTED);
        SetStopPosture(IDLE_KNL_SIGHT_PIN, false, true);
    } else if (_pSoldier->_IdleReq == IDLE_KNL_SIGHT_PIN) {
        SetStopPosture(IDLE_KNL, false, true);
    }
}

bool CAISoldier::CanStartPrecisionFireZoom() {
    return !_bMoving && !IsWalking(_pSoldier->_pAnim) && !IsReloading() &&
           (IsIdle(IDLE_STD_SIGHT) || IsIdle(IDLE_KNL_SIGHT) || IsIdle(IDLE_KNL_SIGHT_SHIFT_L) ||
                   IsIdle(IDLE_KNL_SIGHT_SHIFT_R) || IsIdle(IDLE_STD_SIGHT_SHIFT_L) || IsIdle(IDLE_STD_SIGHT_SHIFT_R));
}

bool CAISoldier::IsAboutToDrag() {
    const CRC name = _pSoldier->_pAnim->_pAnim->_NameCRC;
    if (name == CRC("sld1_runRT_toOMD_pickup") || name == CRC("sld1_runLT_toOMD_pickup"))
        return true;
    return _pSoldier->IsIdle(IDLE_DRAG);
}

const char *CAISoldier::GetRoleKey(CAISoldier::TRole role) {
    return RoleKey[role];
}

CAISoldier::TRole CAISoldier::GetStartingRole() {
    if (_pCore->_eType == CCore::CT_SOLDIER)
        if (const int role = static_cast<CSoldierCore *>(_pCore)->_iRole)
            return static_cast<TRole>(role);
    return _Role;
}

int CAISoldier::GetStairDepth() {
    CAISoldierPathAction *pPath = GetPathActionPtr();
    return pPath ? pPath->_StairDepth : 0;
}

void CFireSectorCone::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCore);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteVector3(_Origin);
        pStream->WriteVector3(_CenterV);
        pStream->WriteF32(_fDotArc);
        pStream->WriteVector3(_FogV);
        pStream->WriteF32(_FogArc);
        pStream->WriteBits(_Flags, 32);
        break;
    case LSP_LOAD:
        _Origin = pStream->ReadVector3();
        _CenterV = pStream->ReadVector3();
        _fDotArc = pStream->ReadF32();
        _FogV = pStream->ReadVector3();
        _FogArc = pStream->ReadF32();
        _Flags = pStream->ReadBits(32);
        break;
    default:
        break;
    }
}

uint32_t CFireSectorCone::HashState() {
    return _Origin.HashState() ^ _CenterV.HashState() ^ FloatBits(_fDotArc) ^ _FogV.HashState() ^ FloatBits(_FogArc) ^
           _Flags ^ (_pCore ? _pCore->_cCoreName.crc : 0);
}

void CFireSectorCone::SetDotArc(const float fDotArc) {
    _fDotArc = fDotArc;
}

uint32_t CAISoldier::HashState() {
    // Without the two flags that UpdateCaches fills when it is this man's turn
    uint64_t uFlags = _Flags;
    uFlags &= ~(uint64_t(3) << 34);
    uint32_t hash = CAIActor::HashState() ^ static_cast<uint32_t>(uFlags >> 32) ^ static_cast<uint32_t>(uFlags);
    hash ^= _Pos.HashState() ^ (_pCell ? _pCell->GetName().crc : 0) ^ (_pCellEdge ? _pCellEdge->_Name.crc : 0);
    hash ^= FloatBits(_EdgeDistance) ^ FloatBits(_CornerDistance) ^ _CellCheckOffset.HashState();
    hash ^= static_cast<uint32_t>(_PositionCode) ^ _FormationPos ^ _Facing.HashState();
    hash ^= GetTeam() ? GetTeam()->_Label.crc : 0;
    hash ^= _CurTarget.HashState() ^ _LastRequestedFacing.HashState() ^ FloatBits(_CoverBonus);
    hash ^= static_cast<uint32_t>(_ForcedCoverage) ^ FloatBits(_CornerCoverDot) ^ FloatBits(_LastVehicleClearTimer);
    hash ^= _bAfraidOfVehicles ^ _pFireZone->HashState() ^ _TargetShift.HashState() ^ _FireSectorCone.HashState();
    hash ^= static_cast<uint32_t>(_PrePosture) ^ _VirtualFacing.HashState() ^ _VirtualEyePos.HashState();
    hash ^= static_cast<uint32_t>(_Role) ^ static_cast<uint32_t>(_DeathQueue) ^ static_cast<uint32_t>(_PreSecure);
    for (const float f : {_IdleCoverTime, _LazyTime, _VOStress, _PanicLevel, _TeamTime, _BoredTime, _DeathTime,
                 _CorpseTime})
        hash ^= FloatBits(f);
    if (_pShooterQueue && _pShooterQueue->_pActor)
        hash ^= _pShooterQueue->_pActor->_Label.crc;
    hash ^= static_cast<uint32_t>(_CauseOfDeath) ^ _FireSectorID ^ _UnderFireID ^ _SelfPreservationID ^
            _GetTotalCoverageID ^ _GrenadeDetected;
    return hash ^ _Scanner.HashState() ^ _Gesticulator.HashState() ^ _Orator.HashState();
}

CAISoldier *CAISoldier::GetSoldierPtr() {
    return this;
}

CRC CAISoldier::GetLabel() {
    return _Label;  // inlined
}

TIdlePosture CAISoldier::GetStopPosture() {
    return _pSoldier->_IdleReq;
}

void CAISoldier::StopImmediately() {
    _pSoldier->StopMoving();
}

void CAISoldier::GetStopMarker(ZeroVector3 &) {
    UNPORTED("CAISoldier::GetStopMarker");  // inlined
}

bool CAISoldier::IsIdle() {
    return _pSoldier->IsIdle();
}

ZeroVector3 CAISoldier::GetTweakDirection(TTweakPoint) {
    return _pSoldier->GetTweakDirection();
}

void CAISoldier::ClearTweakDirection(TTweakPoint) {
    _pSoldier->ClearTweakDirection();
}

TDamageState CAISoldier::GetDamageState() {
    return _pSoldier->_DmgState;
}

CCore *CAISoldier::GetQueuedShooter() {
    return _pShooterQueue;
}

void CAISoldier::Talk(const char *szName, bool bBuildCue, const ZeroVector3 &point, bool bEyesOn, CAITeamHandle hold, float fPriority, bool bSynchronous, bool bThroughRadio) {
    _Orator.AddOration(szName, bBuildCue, point, bEyesOn, hold, fPriority, bSynchronous, bThroughRadio);
}

void CAISoldier::Talk(const char *szName, bool bBuildCue, TTriggerAnim eAnim, CAITeamHandle hold, float fPriority, bool bSynchronous, bool bThroughRadio, ZeroVector3 *pLookAt) {
    _Orator.AddOration(szName, bBuildCue, eAnim, hold, fPriority, bSynchronous, bThroughRadio, pLookAt);
}

bool CAISoldier::IsTalking(float comparePriority) {
    return _Orator.Busy(comparePriority);
}

bool CAISoldier::IsGesticulating(bool bCheckQueue) {
    return _Gesticulator.Busy(bCheckQueue);
}

bool CAISoldier::TriggerAnim(TTriggerAnim eAnim, float &fTime) {
    return _pSoldier->TriggerAnimation(eAnim, fTime);
}

void CAISoldier::ForceCoverage(int iCoverage) {
    _ForcedCoverage = iCoverage;
}

int CAISoldier::GetForcedCoverage() {
    return _ForcedCoverage;  // inlined
}

float CAISoldier::GetCoverBonus() {
    return _CoverBonus;  // inlined
}

void CAISoldier::SetCoverBonus(float value) {
    _CoverBonus = value;  // inlined
}

float CAISoldier::GetCornerCoverDot() {
    return _CornerCoverDot;  // inlined
}

void CAISoldier::SetCornerCoverDot(float value) {
    _CornerCoverDot = value;  // inlined
}

const CFireSectorCone &CAISoldier::GetFireSectorCone() {
    return _FireSectorCone;  // inlined
}

bool CAISoldier::IsProne() {
    UNPORTED_RETURN("CAISoldier::IsProne", bool);  // inlined
}

bool CAISoldier::HaveRoomForProne(ZeroVector3 *, ZeroVector3 *) {
    UNPORTED_RETURN("CAISoldier::HaveRoomForProne", bool);  // inlined
}

bool CAISoldier::IsSecure() {
    return _bSecure != 0;  // inlined
}

bool CAISoldier::IsDraggable() {
    return _bDraggable != 0;  // inlined
}

void CAISoldier::SetDraggable(bool value) {
    _bDraggable = value;  // inlined
}

void CAISoldier::SetTargetShift(const ZeroVector3 &value) {
    _TargetShift = value;  // inlined
}

const ZeroVector3 &CAISoldier::GetTargetShift() {
    return _TargetShift;  // inlined
}

bool CAISoldier::IsStunned() {
    return _bStunned != 0;  // inlined
}

void CAISoldier::RequestPosture(TIdlePosture ePosture) {
    _RequestedPosture = ePosture;
}

bool CAISoldier::IsFireZoneActive() const {
    return _bFireZoneActive != 0;  // inlined
}

void CAISoldier::ClearFireZone() {
    _bFireZoneActive = false;
}

CAIObstacle *CAISoldier::GetFireZone() {
    return _pFireZone;  // inlined
}

uint32_t CAISoldier::GetGrenadeDetected() {
    return _GrenadeDetected;  // inlined
}

void CAISoldier::SetGrenadeDetected(uint32_t value) {
    _GrenadeDetected = value;  // inlined
}

const ZeroVector3 &CAISoldier::GetPos() {
    return _Pos;  // inlined
}

CAICell *CAISoldier::GetCell() {
    return _pCell;  // inlined
}

CAICellEdge *CAISoldier::GetEdge() {
    return _pCellEdge;
}

float CAISoldier::GetEdgeDistance() {
    return _EdgeDistance;  // inlined
}

CAICellmap::TPosCode CAISoldier::GetPositionCode() {
    return _PositionCode;  // inlined
}

float CAISoldier::GetCornerDistance() {
    return _CornerDistance;  // inlined
}

unsigned short CAISoldier::GetFormationPos() {
    return _FormationPos;  // inlined
}

void CAISoldier::SetFormationPos(unsigned short value) {
    _FormationPos = value;  // inlined
}

void CAISoldier::SetCurTarget(ZeroVector3 &value) {
    _CurTarget = value;  // inlined
}

CHuman *CAISoldier::GetSoldier() {
    return _pSoldier;  // inlined
}

void CAISoldier::SetSubmissive() {
    _bDominant = false;
}

void CAISoldier::SetDominant() {
    _bDominant = true;
}

void CAISoldier::SetDeclining() {
    _bDecliningMove = true;
}

void CAISoldier::ClearDeclining() {
    _bDecliningMove = false;
}

bool CAISoldier::IsDominant() {
    return _bDominant != 0;  // inlined
}

bool CAISoldier::IsAvoiding() {
    return _bAvoiding != 0;  // inlined
}

bool CAISoldier::IsDeclining() {
    return _bDecliningMove;
}

bool CAISoldier::IsCollidable() {
    return !_bNoCollision;
}

void CAISoldier::NotCollidable() {
    _bNoCollision = true;
}

void CAISoldier::Collidable() {
    _bNoCollision = false;
}

CAISoldier *CAISoldier::GetNeighbour() {
    return _pNeighbour;  // inlined
}

CAIScanner &CAISoldier::GetScanner() {
    return _Scanner;  // inlined
}

CAIOrator &CAISoldier::GetOrator() {
    return _Orator;  // inlined
}

CAIGesticulator &CAISoldier::GetGesticulator() {
    return _Gesticulator;  // inlined
}

CAISoldier::TRole CAISoldier::GetRole() {
    return _Role;  // inlined
}

void CAISoldier::SetRole(CAISoldier::TRole value) {
    _Role = value;  // inlined
}

bool CAISoldier::IsMyTurn() {
    return _bMyTurn != 0;  // inlined
}

void CAISoldier::MyTurn() {
    _bMyTurn = true;
}

void CAISoldier::NotMyTurn() {
    _bMyTurn = false;
}

void CAISoldier::SetAutoDoors(bool value) {
    _bAutoDoors = value;  // inlined
}

bool CAISoldier::IsAutoDoors() {
    return _bAutoDoors != 0;  // inlined
}

void CAISoldier::SetMoving(bool value) {
    _bMoving = value;  // inlined
}

bool CAISoldier::IsMovingAI() {
    return _bMoving;
}

bool CAISoldier::HitByFriendlyFire() {
    return _bFriendlyFire;
}

void CAISoldier::SetFriendlyFire(bool value) {
    _bFriendlyFire = value;  // inlined
}

void CAISoldier::SetScanPermission(bool value) {
    _bScanPermission = value;  // inlined
}

void CAISoldier::SetGlobalScanPermission(bool b) {
    _bGlobalScanPermission = b;
}

bool CAISoldier::HasGlobalScanPermission() {
    return _bGlobalScanPermission != 0;
}

bool CAISoldier::HaveScanPermission() {
    return _bGlobalScanPermission && _bScanPermission;
}

bool CAISoldier::IsMute() {
    return _bMute != 0;  // inlined
}

void CAISoldier::Mute(bool b) {
    _bMute = b;
}

float CAISoldier::GetVOStress() {
    return _VOStress;  // inlined
}

void CAISoldier::SetPanicLevel(float value) {
    _PanicLevel = value;  // inlined
}

float CAISoldier::GetTeamTime() {
    return _TeamTime;  // inlined
}

float CAISoldier::GetIdleTime() {
    return _IdleTime;  // inlined
}

void CAISoldier::ResetTeamTime() {
    _TeamTime = 0.0f;
}

bool CAISoldier::IsLateMover() {
    return _bLateMover != 0;  // inlined
}

void CAISoldier::SetLateMover(bool value) {
    _bLateMover = value;  // inlined
}

bool CAISoldier::CanFaceWall() {
    return _bCanFaceWall != 0;  // inlined
}

void CAISoldier::SetCanFaceWall(bool value) {
    _bCanFaceWall = value;  // inlined
}

void CAISoldier::SetAllowAtEaseChange(bool value) {
    _bAllowAtEaseChange = value;  // inlined
}

bool CAISoldier::AllowAtEaseChange() {
    return _bAllowAtEaseChange;
}

bool CAISoldier::SightingDisallowed() {
    return _bNoSighted;
}

void CAISoldier::SetSightingAllowed(bool b) {
    _bNoSighted = !b;
}

void CAISoldier::SetSelfPreservation(bool b) {
    _bAllowSelfPreservation = b;
}

void CAISoldier::SetSelfPreservationLockout(bool value) {
    _bSelfPreservationLockout = value;  // inlined
}

bool CAISoldier::GetSelfPreservationLockout() {
    return _bSelfPreservationLockout != 0;  // inlined
}

void CAISoldier::SetVirtualCover(bool value) {
    _bVirtualCover = value;  // inlined
}

void CAISoldier::SetSafeShooter(bool value) {
    _bSafeShooter = value;  // inlined
}

bool CAISoldier::IsSafeShooter() const {
    return _bSafeShooter != 0;  // inlined
}

bool CAISoldier::IsPowerShooter() {
    return _bPowerShooter != 0;  // inlined
}

void CAISoldier::SetPowerShooter(bool value) {
    _bPowerShooter = value;  // inlined
}

bool CAISoldier::IsCoward() {
    return _bCoward != 0;  // inlined
}

void CAISoldier::SetCoward(bool value) {
    _bCoward = value;  // inlined
}

bool CAISoldier::IsJuicyTarget() {
    return _bJuicyTarget != 0;  // inlined
}

void CAISoldier::SetJuicyTarget(bool value) {
    _bJuicyTarget = value;  // inlined
}

void CAISoldier::SetSloppyShooter(bool value) {
    _bSloppyShooter = value;  // inlined
}

bool CAISoldier::IsSloppyShooter() {
    return _bSloppyShooter != 0;  // inlined
}

void CAISoldier::SetInvisibleToRecon(bool value) {
    _bInvisibleToRecon = value;  // inlined
}

bool CAISoldier::IsInvisibleToRecon() {
    return _bInvisibleToRecon != 0;  // inlined
}

void CAISoldier::SetPlayable(bool value) {
    _bPlayable = value;  // inlined
}

void CAISoldier::SetTempInvincible(bool value) {
    _bTempInvincible = value;  // inlined
}

bool CAISoldier::IsTempInvincible() {
    return _bTempInvincible != 0;  // inlined
}

void CAISoldier::SetInCinematicSpace(bool value) {
    _bInCinematicSpace = value;  // inlined
}

bool CAISoldier::IsInCinematicSpace() {
    return _bInCinematicSpace != 0;  // inlined
}

bool CAISoldier::IsActingInCinematic() {
    return _bActingInCinematic != 0;
}

float CAISoldier::GetCorpseTime() {
    return _CorpseTime;  // inlined
}

ZeroVector3 CAISoldier::GetCellCheckOffset() {
    return _CellCheckOffset;  // inlined
}

void CAISoldier::SetCellCheckOffset(const ZeroVector3 &value) {
    _CellCheckOffset = value;  // inlined
}

ZeroVector3 CAISoldier::GetCellCheckPos() {
    const ZeroVector3 kFeet = GetFeetPos();
    return ZeroVector3(kFeet.x + _CellCheckOffset.x, kFeet.y + _CellCheckOffset.y, kFeet.z + _CellCheckOffset.z);
}

bool CAISoldier::IsSelfPreserving() {
    return GetSelfPreservationPtr() != nullptr;
}

DAMAGE_SCORE_TYPE CAISoldier::GetCauseOfDeath() {
    return _CauseOfDeath;  // inlined
}

void CAISoldier::SetCantEngage(bool value) {
    _bCantEngage = value;  // inlined
}

bool CAISoldier::CantEngage() {
    return _bCantEngage;
}

void CAISoldier::RejoinTeam() {
    _bRejoinTeam = true;
}

bool CAISoldier::IsWaitingForTeam() {
    return _bRejoinTeam;
}

bool CAISoldier::BoredomAllowed() {
    return _bAllowBoredom;
}

void CAISoldier::SetAllowBoredom(bool value) {
    _bAllowBoredom = value;  // inlined
}

bool CAISoldier::IsBaseVOAllowed() {
    return _bAllowBaseVO;
}

void CAISoldier::SetAllowBaseVO(bool value) {
    _bAllowBaseVO = value;  // inlined
}

void CAISoldier::SetCanCarryComment(bool value) {
    _bCanCarryComment = value;  // inlined
}

bool CAISoldier::IsInVehicle() {
    return _pVehicle != nullptr;
}

void CAISoldier::SetVehicle(CVehicle *value) {
    _pVehicle = value;  // inlined
}

CVehicle *CAISoldier::GetVehicle() {
    return _pVehicle;  // inlined
}

void CAISoldier::DeployBipod(bool b) {
    _bBipodDeployed = b;
}

bool CAISoldier::IsBipodDeployed() {
    return _bBipodDeployed != 0;  // inlined
}

void CAISoldier::SetWeaponsFree(bool value) {
    _bWeaponsFree = value;  // inlined
}

bool CAISoldier::IsWeaponsFree() {
    return _bWeaponsFree != 0;  // inlined
}

void CAISoldier::ShutUp() {
    UNPORTED("CAISoldier::ShutUp");  // inlined
}

void CAISoldier::SetAllowLDR(bool value) {
    _bAllowLDR = value;  // inlined
}

bool CAISoldier::IsAllowedLDR() {
    return _bAllowLDR;
}

void CAISoldier::SetStompable(bool value) {
    _bStompable = value;  // inlined
}

bool CAISoldier::IsStompable() {
    return _bStompable != 0;  // inlined
}

void CAISoldier::SetForcePosition(bool value) {
    _bForcePosition = value;  // inlined
}

bool CAISoldier::NeedForcePosition() {
    return _bForcePosition;
}

void CAISoldier::PredictCollision(ZeroVector3 *pOutV, const ZeroVector3 &reqV) {}

void CAISoldier::Mourn(float dt) {}

float CFireSectorCone::GetDotArc() const {
    return _fDotArc;  // inlined
}

CFireSectorCone::CFireSectorCone() {
    _Origin = ZeroVector3(0.0f, 0.0f, 0.0f);
    _CenterV = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FogV = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FogArc = 0.0f;
    _pCore = nullptr;
    _Flags = 0;
    _bRayOkay = true;
    _fDotArc = 0.0f;
}

void CAISoldier::SetHidden(bool h) {
    if (h || !_bInvisible)
        _pSoldier->SetHidden(h);
}

bool CAISoldier::IsHidden() {
    return _pSoldier->IsHidden();
}

CAITeam *CAISoldier::GetTeam() {
    return _TeamHandle.GetAITeam();
}

CAITeamHandle CAISoldier::GetTeamHandle() {
    return _TeamHandle;
}

CWeapon *CAISoldier::GetWeapon() {
    return _pSoldier->_pCurrentWeapon;
}

CLoadSave *CAISoldier::LoadSaveCreateInstance() {
    return new CAISoldier;
}

int CAISoldier::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CAISoldier::GetDebugName() const {
    return "CAISoldier";
}

ZeroVector3 CAISoldier::GetFeetPos() {
    return _pSoldier->_CurPos;
}

ZeroVector3 CAISoldier::GetWorldPos() {
    return _pSoldier->_GroinPos;
}

float CAISoldier::GetFOVDistance() {
    return _Scanner._FOVDistance;
}

bool CAISoldier::IsIdle(TIdlePosture p) {
    return _pSoldier->IsIdle(p);
}

void CAISoldier::SetTweakDirection(TTweakPoint tp, ZeroVector3 v, float speed) {
    _pSoldier->SetTweakDirection(tp, v, speed);
}

bool CAISoldier::IsKOd() {
    return _pSoldier->_DmgState == DMG_IMMOBILE || _pSoldier->_DmgState == DMG_AIDED;
}

bool CAISoldier::IsDead() {
    return _pSoldier->_DmgState == DMG_DEAD;
}

bool CAISoldier::DeathQueued() {
    return _DeathTime > 0.0f;
}

void CAISoldier::FlushSpeech() {
    _Gesticulator._GestList.RemoveAll();
    _Gesticulator._State = CAIGesticulator::STATE_IDLE;
    if (_Orator._CurPriority >= 0.0f) {
        _Orator._OratList.RemoveAll();
        _Orator._CurPriority = 10.0f;
        _Orator._Flags &= ~1u;
    }
}

bool CAISoldier::CanDefensiveSuppress() {
    return _DefensiveSuppressionDelay <= 0.0f;
}

bool CAISoldier::HasVirtualCover() {
    return _bVirtualCover;
}

bool CAISoldier::IsVehicleGunner() {
    return _pVehicle && _pSoldier->_pCurrentWeapon && _pSoldier->_pCurrentWeapon->IsMounted();
}

}  // namespace fswth
