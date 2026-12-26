#include "fswth/script/CCivilianScript.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAICivilianFollowAction.h"
#include "fswth/ai/actions/CAICivilianSelfPreservationAction.h"
#include "fswth/ai/actions/CAICivilianSorrowAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CCivBehavior.h"
#include "fswth/script/behaviors/civilianbehaviors/CCivIdle.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CBulletSoundTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CCinematicLoadedTrigger.h"
#include "fswth/script/triggers/CDownTrigger.h"
#include "fswth/script/triggers/CGrenadeDetectTrigger.h"
#include "fswth/script/triggers/CIdleTrigger.h"
#include "fswth/script/triggers/CProximityTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static const float SOLDIER_NEAR = 20.0f;  // soldiers this close keep a bystander hidden

static CHuman *GetHuman(CAIActor *pActor) {
    return static_cast<CAISoldier *>(pActor)->_pSoldier;
}

static AnimationSet *GetAnims(CHuman *pHuman, const CEventAnimSetPtr &animSet) {
    CEventAnimSet *pCinematic = animSet.Get();
    return pHuman->GetSoldier() ? pCinematic->GetCustomSoldierAnimSet() : pCinematic->GetCustomCivAnimSet();
}

static void QueuePath(CCivilianScript *pScript, const ZeroVector3 &vTarget, const ZeroVector3 &vFinalDir,
        TMovePosture posture, TIdlePosture finalPosture, CAIActionHandle &actionH) {
    CAISoldierPathActionSetup setup(static_cast<CAISoldier &>(*pScript->_pActor), vTarget, vFinalDir, posture,
            finalPosture, false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    setup._bCrossThresholds = true;
    actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pScript->_pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

static void StartCell(CCivilianScript *pScript, const char *sToCell, CRC crcIdle) {
    CHuman *pHuman = static_cast<CAISoldier *>(pScript->_pActor)->_pSoldier;
    AnimationSet *pAnims = GetAnims(pHuman, pScript->_pEventAnimSet);
    pHuman->QueueCinAnimation(CRC("civ_retrieve_cell"), pAnims, nullptr, 1.0f, false);
    if (CRandomManager::Get()._missionRand.GetRand(2) != 0)
        pHuman->QueueCinAnimation(CRC("Civ_dial_cell"), pAnims, nullptr, 1.0f, false);
    pHuman->QueueCinAnimation(CRC(sToCell), pAnims, nullptr, 1.0f, false);
    CreateScriptAction(pScript, crcIdle, CTimerTrigger::CreateTrigger(2.0f, false, true, false), 0.0f);
    const float wait = (CRandomManager::Get()._missionRand.GetRandFloat() + 1.0f) * 15.0f;
    CreateScriptAction(pScript, CCivilianScript::crcOnIdleBehavior,
            CTimerTrigger::CreateTrigger(wait, false, true, false), 0.0f);
}

[[maybe_unused]] static const char *s_AngryAnim[4] = {"civ_angry_01", "civ_angry_02", "civ_angry_03", "civ_angry_04"};
[[maybe_unused]] static const char *s_DisgustAnim[8] = {"civ_disgust_01_Generic", "civ_disgust_02_Generic",
        "civ_disgust_03_HandsonHips", "civ_disgust_08_HandtoHead", "civ_disgust_05_PointStraight",
        "civ_disgust_06_PointLft", "civ_disgust_06_PointRT", "civ_disgust_04_PointUp"};
[[maybe_unused]] static const char *s_DialogAnim[1] = {"civ_genDialog019"};
[[maybe_unused]] static const char *s_NodAnim[4] = {"civ_nod_E", "civ_nod_N", "civ_nod_NFear", "civ_nod_W"};
[[maybe_unused]] static const char *s_sSpeechs[7] = {"civ_HCon_gen1", "civ_HCon_nervous1", "civ_HCon_strong1",
        "civ_HCon_generalAgreement1", "civ_HCon_Disagreement1", "civ_HCon_strongDisagreement1", "civ_HCon_distain1"};
[[maybe_unused]] static const char *s_sResponses[4] = {"civ_HCon_generalAgreement1", "civ_HCon_Disagreement1",
        "civ_HCon_strongDisagreement1", "civ_HCon_distain1"};
[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CCivilianScript> g_CCivilianScript("CCivilianScript");
const int CCivilianScript::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CCivilianScript::LoadSaveCreateInstance, "CCivilianScript");
CRC CCivilianScript::crcOnIdle = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnIdle,
        CRC("CCivilianScript::OnIdle"));
CRC CCivilianScript::crcOnDown = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnDown,
        CRC("CCivilianScript::OnDown"));
CRC CCivilianScript::crcOnMove = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnMove,
        CRC("CCivilianScript::OnMove"));
CRC CCivilianScript::crcOnMoveDone = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnMoveDone,
        CRC("CCivilianScript::OnMoveDone"));
CRC CCivilianScript::crcOnFace = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnFace,
        CRC("CCivilianScript::OnFace"));
CRC CCivilianScript::crcOnAnim = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnAnim,
        CRC("CCivilianScript::OnAnim"));
CRC CCivilianScript::crcOnNextState = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnNextState,
        CRC("CCivilianScript::OnNextState"));
CRC CCivilianScript::crcOnIdleBehavior = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnIdleBehavior,
        CRC("CCivilianScript::OnIdleBehavior"));
CRC CCivilianScript::crcOnDespawn = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnDespawn,
        CRC("CCivilianScript::OnDespawn"));
CRC CCivilianScript::crcOnHiding = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnHiding,
        CRC("CCivilianScript::OnHiding"));
CRC CCivilianScript::crcOnCalmDown = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnCalmDown,
        CRC("CCivilianScript::OnCalmDown"));
CRC CCivilianScript::crcOnConverse = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnConverse,
        CRC("CCivilianScript::OnConverse"));
CRC CCivilianScript::crcOnSpeak = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnSpeak,
        CRC("CCivilianScript::OnSpeak"));
CRC CCivilianScript::crcOnStartCell = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnStartCell,
        CRC("CCivilianScript::OnStartCell"));
CRC CCivilianScript::crcOnStartCell2 = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnStartCell2,
        CRC("CCivilianScript::OnStartCell2"));
CRC CCivilianScript::crcOnIdleCell = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnIdleCell,
        CRC("CCivilianScript::OnIdleCell"));
CRC CCivilianScript::crcOnIdleCell2 = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnIdleCell2,
        CRC("CCivilianScript::OnIdleCell2"));
CRC CCivilianScript::crcOnShootingStarted = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnShootingStarted, CRC("CCivilianScript::OnShootingStarted"));
CRC CCivilianScript::crcOnGrenade = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnGrenade,
        CRC("CCivilianScript::OnGrenade"));
CRC CCivilianScript::crcOnSeeSoldiers = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnSeeSoldiers,
        CRC("CCivilianScript::OnSeeSoldiers"));
CRC CCivilianScript::crcOnNearDowned = RegisterScriptAction<CCivilianScript>(&CCivilianScript::OnNearDowned,
        CRC("CCivilianScript::OnNearDowned"));
[[maybe_unused]] static CRC crcEVENT_Angry("EVENT_Angry");
[[maybe_unused]] static CRC crcEVENT_Disgust("EVENT_Disgust");
[[maybe_unused]] static CRC crcEVENT_Cell("EVENT_Cell");
[[maybe_unused]] static CRC crcEVENT_Cell2("EVENT_Cell2");

CCivilianScript::CCivilianScript()
    : _bPaused(true), _StateData(), _NextStateData(), _bUseAnimSet(false), _PrevState(STATE_NONE), _EState(ESTATE_NEUTRAL),
      _pFocus(nullptr), _bEmotive(true), _bEmotiveTriggers(false), _bSelfPreservation(true),
      _bSelfPreservationTriggers(false) {
    _eController = CONTROLLER_SCRIPT;
    _StateData._State = STATE_DEACTIVATED;
    _NextStateData._State = STATE_IDLE;
}

void CCivilianScript::SetEmotionState(CCivilianScript::TEmotionState estate) {
    _EState = estate;
    ClearEmotiveTriggers();
    if (_StateData._State == STATE_IDLE)
        EnterStateIdle(StateData());
    UpdateThreatTracker();
}

void CCivilianScript::EnterStateNone(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    ClearEmotiveTriggers();
    ClearSelfPreservationTriggers();
    _StateData._State = STATE_NONE;
}

void CCivilianScript::EnterStateDeactivated(const CCivilianScript::StateData &Data) {
    if (_pActor)
        _pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    KillAllScriptActions(this);
    _StateData._State = STATE_DEACTIVATED;
}

void CCivilianScript::EnterStateBehavior(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    CCivBehavior *pBehavior = Data.u._pCivBehavior;
    _StateData.u._pCivBehavior = pBehavior;
    pBehavior->AttachCivilian(GetCore());
    SetEmotive(pBehavior->_bEmotions && pBehavior->_bReactions);
    SetSelfPreservation(pBehavior->_bReactions);
    if (pBehavior->_bReactions) {
        SetSelfPreservationTriggers();
        SetEmotiveTriggers();
    } else {
        ClearEmotiveTriggers();
        ClearSelfPreservationTriggers();
    }
    _StateData._State = STATE_BEHAVIOR;
}

void CCivilianScript::EnterStateIdle(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    SetSelfPreservationTriggers();
    SetEmotiveTriggers();
    _StateData._State = STATE_IDLE;
}

void CCivilianScript::EnterStateIdleBehavior(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    CCivBehavior *pBehavior = Data.u._pCivBehavior;
    _StateData.u._pCivBehavior = pBehavior;
    pBehavior->AttachCivilian(GetCore());
    SetEmotive(pBehavior->_bEmotions && pBehavior->_bReactions);
    SetSelfPreservation(pBehavior->_bReactions);
    ClearEmotiveTriggers();
    SetSelfPreservationTriggers();
    SetEmotiveTriggers();
    static_cast<CAISoldier *>(_pActor)->SetStopPosture(IDLE_STD, true, true);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnIdleBehavior, !tBusy, 0.0f);
    _StateData._State = STATE_IDLE_BEHAVIOR;
}

void CCivilianScript::EnterStateIdleHide(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    SetSelfPreservationTriggers();
    ClearEmotiveTriggers();
    _StateData.u._pCivBehavior = Data.u._pCivBehavior;
    _StateData._vDestination = Data._vDestination;
    _StateData._vDirection = Data._vDirection;
    static const TIdlePosture idle[3] = {CIV_IDLE_KNL, CIV_IDLE_KNL_SORROW, CIV_IDLE_CWR};
    CAIActionHandle actionH;
    QueuePath(this, _StateData._vDestination, _StateData._vDirection, MOVE_RUN,
            idle[CRandomManager::Get()._missionRand.GetRand(3)], actionH);
    CreateScriptAction(this, crcOnHiding, CActionTrigger::CreateTrigger(actionH), 0.0f);
    _StateData._State = STATE_IDLE_HIDE;
}

void CCivilianScript::EnterStateIdleDespawn(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    ClearSelfPreservationTriggers();
    ClearEmotiveTriggers();
    _StateData.u._pCivBehavior = Data.u._pCivBehavior;
    CCivIdle *pIdle = Data.u._pCivBehavior->GetCivIdle();
    _StateData._vDestination = Data._vDestination;
    ZeroVector3 dir;
    pIdle->GetDespawn(_StateData._vDestination, dir);
    CAIActionHandle actionH;
    QueuePath(this, _StateData._vDestination, dir, MOVE_RUN, IDLE_STD, actionH);
    CreateScriptAction(this, crcOnDespawn, CActionTrigger::CreateTrigger(actionH), 0.0f);
    _StateData._State = STATE_IDLE_DESPAWN;
}

void CCivilianScript::EnterStateIdleConversation(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    SetSelfPreservationTriggers();
    SetEmotiveTriggers();
    CCore *pOther = Data.u._pFocus;
    _StateData.u._pCivBehavior = Data.u._pCivBehavior;
    CCivIdle *pIdle = Data.u._pCivBehavior->GetCivIdle();
    CCivIdle::Conversation *pConversation = pIdle->GetConversation(pOther);
    CAIActionHandle actionH;
    if (!pConversation) {
        pIdle->AddConversation(GetCore());
        pOther->GetHumanScript()->GetCivilianScript()->SetIdleConversation(GetCore());
        pConversation = pIdle->GetConversation(GetCore());
        const ZeroVector3 vFeetPos = _pActor->GetFeetPos();
        const ZeroVector3 vMiddle = (pOther->_pActor->GetFeetPos() + vFeetPos) * 0.5f;
        QueuePath(this, vFeetPos, (vMiddle - vFeetPos).GetNormalizeXZ(), MOVE_WLK, IDLE_STD, actionH);
    } else if (pConversation->_CoreList.GetCount() <= 1) {
        const ZeroVector3 vFocusFeetPos = pOther->_pActor->GetFeetPos();
        ZeroVector3 vFeetPos = _pActor->GetFeetPos();
        const float x = vFocusFeetPos.x - vFeetPos.x, z = vFocusFeetPos.z - vFeetPos.z;
        const float dist = Zero_sqrt(x * x + z * z);
        const ZeroVector3 dir = dist > 0.0f ? ZeroVector3(x * (1.0f / dist), 0.0f, z * (1.0f / dist))
                                            : ZeroVector3(0.0f, 0.0f, 1.0f);
        const float way = dist - 2.0f;
        vFeetPos.x = dir.x * way + vFeetPos.x;
        vFeetPos.y = way * dir.y + vFeetPos.y;
        vFeetPos.z = vFeetPos.z + dir.z * way;
        QueuePath(this, vFeetPos, dir, MOVE_WLK, IDLE_STD, actionH);
        pConversation->_CoreList.Append(GetCore());
    }
    static_cast<CAISoldier *>(_pActor)->SetStopPosture(IDLE_STD, true, true);
    CTrigger tLoaded = CCinematicLoadedTrigger::CreateTrigger(pConversation->_EventAnimSet->_uniqueID);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnSpeak, !tBusy && tLoaded, 0.0f);
    CreateScriptAction(this, crcOnIdleBehavior, CTimerTrigger::CreateTrigger(30.0f, false, true, false), 0.0f);
    _StateData._State = STATE_IDLE_CONVERSATION;
}

void CCivilianScript::EnterStateIdleCell(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    SetSelfPreservationTriggers();
    SetEmotiveTriggers();
    const bool bSecond = CRandomManager::Get()._missionRand.GetRand(2) == 0;
    const CRC crcEvent = bSecond ? crcEVENT_Cell2 : crcEVENT_Cell;
    if (_pEventAnimSet && _pEventAnimSet->_Name == crcEvent) {
        if (bSecond)
            OnStartCell2();
        else
            OnStartCell();
    } else {
        _pEventAnimSet = CEventAnimSet::Create(crcEvent);
        const CTrigger tLoaded = CCinematicLoadedTrigger::CreateTrigger(_pEventAnimSet->_uniqueID);
        CreateScriptAction(this, bSecond ? crcOnStartCell2 : crcOnStartCell, tLoaded, 0.0f);
    }
    _StateData._State = STATE_IDLE_CELL;
}

void CCivilianScript::EnterStateImpeding(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    CreateScriptAction(this, crcOnGrenade, _tGrenadeTrigger, 0.0f);
    _StateData._State = STATE_IMPEDING;
}

void CCivilianScript::EnterStateDown(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    KillAllScriptActions(this);
    _tDown.Enable(false);
    _tBusy.Enable(false);
    _tGrenadeTrigger.Enable(false);
    _tBulletSound.Enable(false);
    if (_NextStateData._State == STATE_IMPEDING && _pFocus->_pScript)
        static_cast<CHumanScript *>(_pFocus->_pScript)->_bBlocked = false;
    _StateData._State = STATE_DOWN;
}

void CCivilianScript::EnterStateMove(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    _StateData._vDestination = Data._vDestination;
    _StateData._vDirection = Data._vDirection;
    _StateData.u.Move = Data.u.Move;
    OnMove();
    _StateData._State = STATE_MOVE;
}

void CCivilianScript::EnterStateAnim(const CCivilianScript::StateData &Data) {}

void CCivilianScript::EnterStateFollow(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    SetSelfPreservationTriggers();
    _pFocus = Data.u.Follow._pTarget;
    _StateData.u.Follow = Data.u.Follow;
    _StateData._crcAnim = Data._crcAnim;
    _ActionH._ID = 0;
    CAISoldier *pTarget = _pFocus->_pActor ? _pFocus->_pActor->GetSoldierPtr() : nullptr;
    if (pTarget) {
        CAICivilianFollowActionSetup setup(GetSoldierPtr(), pTarget, 5.0f, _StateData.u.Follow._bHumanShield,
                _StateData._crcAnim);
        _ActionH = CAIResourceManager::Get().AllocAction(static_cast<CAICivilianFollowAction *>(nullptr), &setup);
        _pActor->QueueAction(_ActionH, AQT_DEFAULT, nullptr, false);
    }
    CreateScriptAction(this, crcOnIdle, CActionTrigger::CreateTrigger(_ActionH), 0.0f);
    _StateData._State = STATE_FOLLOW;
}

void CCivilianScript::EnterStateSorrow(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    SetSelfPreservationTriggers();
    _StateData._vDestination = Data._vDestination;
    _StateData.u.Sorrow = Data.u.Sorrow;
    CAICivilianSorrowActionSetup setup(GetSoldierPtr(), _StateData._vDestination, _StateData.u.Sorrow._fEndTime);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAICivilianSorrowAction *>(nullptr),
            &setup);
    _pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CreateScriptAction(this, crcOnIdle, CActionTrigger::CreateTrigger(actionH), 0.0f);
    _StateData._State = STATE_SORROW;
}

void CCivilianScript::EnterStateSelfPreservation(const CCivilianScript::StateData &Data) {
    PushCurrentState();
    ClearEmotiveTriggers();
    ClearSelfPreservationTriggers();
    const bool bThreat = Data.u.SelfPreservation._bThreat;
    CAICivilianSelfPreservationActionSetup setup(GetSoldierPtr(), bThreat ? &Data._vDestination : nullptr,
            bThreat ? &Data._vDirection : nullptr);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(
            static_cast<CAICivilianSelfPreservationAction *>(nullptr), &setup);
    _pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CreateScriptAction(this, crcOnNextState, CActionTrigger::CreateTrigger(actionH), 0.0f);
    _StateData._State = STATE_SELF_PRESERVATION;
}

void CCivilianScript::EnterStateVehicleAvoidance(const CCivilianScript::StateData &Data) {
    PushCurrentState();
    ClearEmotiveTriggers();
    ClearSelfPreservationTriggers();
    _pActor->VehicleForecast(Data.u.VehicleAvoidance._pVehicle, Data._vDirection, *Data.u.VehicleAvoidance._areaMatrix);
    CAIActionHandle actionH = _pActor->GetClearAction();
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(actionH) && _pActor->GetTeam())
        actionH = _pActor->GetTeam()->GetClearAction();
    CreateScriptAction(this, crcOnNextState, CActionTrigger::CreateTrigger(actionH), 8.0f);
    _StateData._State = STATE_VEHICLE_AVOIDANCE;
}

void CCivilianScript::EnterState(const CCivilianScript::StateData &Data) {
    switch (Data._State) {
    case STATE_NONE: EnterStateNone(Data); break;
    case STATE_DEACTIVATED: EnterStateDeactivated(Data); break;
    case STATE_BEHAVIOR: EnterStateBehavior(Data); break;
    case STATE_IDLE: EnterStateIdle(Data); break;
    case STATE_IDLE_BEHAVIOR:
    case STATE_IDLE_HIDE:
    case STATE_IDLE_DESPAWN:
    case STATE_IDLE_CONVERSATION:
    case STATE_IDLE_CELL: EnterStateIdleBehavior(Data); break;
    case STATE_DOWN: EnterStateDown(Data); break;
    case STATE_SELF_PRESERVATION: EnterStateSelfPreservation(Data); break;
    case STATE_IMPEDING: EnterStateImpeding(Data); break;
    case STATE_SORROW: EnterStateSorrow(Data); break;
    case STATE_FOLLOW: EnterStateFollow(Data); break;
    default: break;
    }
}

void CCivilianScript::ExitCurrentState() {
    if (_pActor)
        _pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    switch (_StateData._State) {
    case STATE_NONE:
    case STATE_DEACTIVATED:
    case STATE_IDLE: break;
    case STATE_BEHAVIOR:
        if (_StateData.u._pCivBehavior)
            _StateData.u._pCivBehavior->DetachCivilian(GetCore());
        break;
    case STATE_IDLE_BEHAVIOR:
        KillScriptAction(this, crcOnIdleBehavior, true);
        KillScriptAction(this, crcOnConverse, true);
        break;
    case STATE_IDLE_HIDE:
        KillScriptAction(this, crcOnIdleBehavior, true);
        KillScriptAction(this, crcOnHiding, true);
        KillScriptAction(this, crcOnCalmDown, true);
        static_cast<CAISoldier *>(_pActor)->SetStopPosture(IDLE_STD, true, true);
        break;
    case STATE_IDLE_DESPAWN:
        KillScriptAction(this, crcOnDespawn, true);
        KillScriptAction(this, crcOnCalmDown, true);
        KillScriptAction(this, crcOnHiding, true);
        KillScriptAction(this, crcOnIdleBehavior, true);
        break;
    case STATE_IDLE_CONVERSATION: {
        KillScriptAction(this, crcOnSpeak, true);
        KillScriptAction(this, crcOnIdleBehavior, true);
        CCivBehavior *pBehavior = _StateData.u._pCivBehavior;
        if (CCivIdle *pIdle = pBehavior ? pBehavior->GetCivIdle() : nullptr) {
            const CCivIdle::Conversation *pConversation = pIdle->GetConversation(GetCore());
            GetHuman(_pActor)->QueueCinAnimation(CRC("IDLE_STD"), pConversation->_EventAnimSet->GetCustomCivAnimSet(),
                    nullptr, 1.0f, false);
            pIdle->RemoveFromConversation(GetCore());
        }
        break;
    }
    case STATE_IDLE_CELL:
        KillScriptAction(this, crcOnStartCell, true);
        KillScriptAction(this, crcOnStartCell2, true);
        KillScriptAction(this, crcOnIdleCell, true);
        KillScriptAction(this, crcOnIdleCell2, true);
        KillScriptAction(this, crcOnIdleBehavior, true);
        GetHuman(_pActor)->QueueCinAnimation(CRC("IDLE_STD"), _pEventAnimSet->GetCustomCivAnimSet(), nullptr, 1.0f,
                false);
        _pEventAnimSet = nullptr;
        break;
    case STATE_DOWN: KillScriptAction(this, crcOnDown, true); break;
    case STATE_MOVE:
        KillScriptAction(this, crcOnMove, true);
        KillScriptAction(this, crcOnMoveDone, true);
        break;
    case STATE_ANIM:
        KillScriptAction(this, crcOnFace, true);
        KillScriptAction(this, crcOnAnim, true);
        KillScriptAction(this, crcOnNextState, true);
        break;
    case STATE_SELF_PRESERVATION:
    case STATE_VEHICLE_AVOIDANCE: KillScriptAction(this, crcOnNextState, true); break;
    case STATE_IMPEDING:
        KillScriptAction(this, crcOnGrenade, true);
        static_cast<CHumanScript *>(_pFocus->_pScript)->_bBlocked = false;
        break;
    case STATE_SORROW:
    case STATE_FOLLOW: KillScriptAction(this, crcOnIdle, true); break;
    default: return;
    }
    _PrevState = _StateData._State;
    _StateData._State = STATE_NONE;
}

void CCivilianScript::PushCurrentState() {
    switch (_StateData._State) {
    case STATE_BEHAVIOR:
    case STATE_IDLE_BEHAVIOR:
    case STATE_IDLE_HIDE:
    case STATE_IDLE_DESPAWN:
    case STATE_IDLE_CONVERSATION:
    case STATE_IDLE_CELL:
        if (_StateData.u._pCivBehavior->_bDisrupt) {
            _NextStateData._State = STATE_IDLE;
        } else {
            _NextStateData._State = _StateData._State;
            _NextStateData.u._pCivBehavior = _StateData.u._pCivBehavior;
        }
        break;
    case STATE_SORROW:
        _NextStateData._State = STATE_SORROW;
        _NextStateData._vDestination = _StateData._vDestination;
        _NextStateData.u.Sorrow = _StateData.u.Sorrow;
        break;
    case STATE_FOLLOW:
        _NextStateData._State = STATE_FOLLOW;
        _NextStateData.u.Follow = _StateData.u.Follow;
        _NextStateData._crcAnim = _StateData._crcAnim;
        break;
    default: break;
    }
    ExitCurrentState();
    _StateData.u._pCivBehavior = nullptr;
}

void CCivilianScript::SetNextState(const CCivilianScript::StateData &state) {
    _NextStateData._State = state._State;
    _NextStateData._vDestination.x = state._vDestination.x;
    _NextStateData._vDestination.y = state._vDestination.y;
    _NextStateData._vDestination.z = state._vDestination.z;
    _NextStateData._vDirection.x = state._vDirection.x;
    _NextStateData._vDirection.y = state._vDirection.y;
    _NextStateData._vDirection.z = state._vDirection.z;
    _NextStateData._crcAnim = state._crcAnim;
    _NextStateData.u.Move._MovePosture = state.u.Move._MovePosture;
    _NextStateData.u.Move._IdlePosture = state.u.Move._IdlePosture;
}

void CCivilianScript::EnterNextState() {
    EnterState(_NextStateData);
    _NextStateData._State = STATE_IDLE;
}

bool CCivilianScript::Setup() {
    return true;
}

void CCivilianScript::OnActivate(bool Activated) {
    if (!Activated) {
        EnterStateDeactivated(StateData());
        return;
    }
    if (!_pActor->GetTeam()) {
        CAISoldier *pSoldier = static_cast<CAISoldier *>(_pActor);
        pSoldier->_bSelfPreservationLockout = true;
        pSoldier->_bAllowAtEaseChange = false;
    }
    Setup();
    _tGrenadeTrigger = CGrenadeDetectTrigger::CreateTrigger(GetCore(), 3, 9.0f, true);
    _tDown = CDownTrigger::CreateTrigger(GetCore());
    _tBulletSound = CBulletSoundTrigger::CreateTrigger(GetCore(), 25.0f, static_cast<CCore *>(nullptr));
    _tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    GetSoldierPtr()->_bFriendlyFire = true;
    if (_eController == CONTROLLER_COMPUTER)
        EnterStateIdle(StateData());
    UpdateThreatTracker();
}

void CCivilianScript::LoadSaveState(CBitStream *pStream, TLoadSavePass pass, CCivilianScript::StateData &Data) {
    if (pass == LSP_LINK_SAVE || pass == LSP_LINK_LOAD) {
        if (pass == LSP_LINK_SAVE)
            pStream->WriteI8(static_cast<unsigned char>(Data._State));
        else
            Data._State = static_cast<TState>(pStream->ReadI8());
        if (Data._State != STATE_BEHAVIOR && (Data._State < STATE_IDLE_BEHAVIOR || Data._State > STATE_IDLE_CELL))
            return;
        if (pass == LSP_LINK_SAVE)
            CLoadSave::SavePtr(pStream, Data.u._pCivBehavior);
        else
            Data.u._pCivBehavior = static_cast<CCivBehavior *>(static_cast<CScript *>(CLoadSave::LoadPtr(pStream)));
        return;
    }
    const uint32_t nMoveBits = CBitStream::CalcBitSize(16), nIdleBits = CBitStream::CalcBitSize(SLD_IDLE_POSTURES);
    if (pass == LSP_SAVE) {
        switch (Data._State) {
        case STATE_MOVE:
            pStream->WriteVector3(Data._vDestination);
            pStream->WriteVector3(Data._vDirection);
            pStream->WriteBits(Data.u.Move._MovePosture, nMoveBits);
            pStream->WriteBits(Data.u.Move._IdlePosture, nIdleBits);
            break;
        case STATE_ANIM:
            pStream->WriteVector3(Data._vDirection);
            pStream->WriteCRC(Data._crcAnim);
            pStream->WriteBits(Data.u.Anim._IdlePosture, nIdleBits);
            break;
        case STATE_SORROW:
            pStream->WriteVector3(Data._vDestination);
            pStream->WriteF32(Data.u.Sorrow._fEndTime);
            break;
        case STATE_FOLLOW:
            CLoadSave::SavePtr(pStream, Data.u.Follow._pTarget);
            pStream->WriteBit(Data.u.Follow._bHumanShield);
            pStream->WriteBit(Data.u.Follow._bHold);
            pStream->WriteCRC(Data._crcAnim);
            break;
        default: break;
        }
    } else if (pass == LSP_LOAD) {
        switch (Data._State) {
        case STATE_MOVE:
            Data._vDestination = pStream->ReadVector3();
            Data._vDirection = pStream->ReadVector3();
            Data.u.Move._MovePosture = static_cast<TMovePosture>(pStream->ReadBits(nMoveBits));
            Data.u.Move._IdlePosture = static_cast<TIdlePosture>(pStream->ReadBits(nIdleBits));
            break;
        case STATE_ANIM:
            Data._vDirection = pStream->ReadVector3();
            Data._crcAnim = pStream->ReadCRC();
            Data.u.Anim._IdlePosture = static_cast<TIdlePosture>(pStream->ReadBits(nIdleBits));
            break;
        case STATE_SORROW:
            Data._vDestination = pStream->ReadVector3();
            Data.u.Sorrow._fEndTime = pStream->ReadF32();
            break;
        case STATE_FOLLOW:
            Data.u.Follow._pTarget = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
            Data.u.Follow._bHumanShield = pStream->ReadBit();
            Data.u.Follow._bHold = pStream->ReadBit();
            Data._crcAnim = pStream->ReadCRC();
            break;
        default: break;
        }
    }
}

void CCivilianScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CGroupMemberScript::LoadSave(pStream, pass);
    LoadSaveState(pStream, pass, _StateData);
    LoadSaveState(pStream, pass, _NextStateData);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pFocus);
        CEventAnimSet::Save(pStream, _pEventAnimSet);
    } else if (pass == LSP_LINK_LOAD) {
        _pFocus = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        CEventAnimSet::Load(pStream, _pEventAnimSet);
    } else if (pass == LSP_SAVE) {
        pStream->WriteI8(static_cast<unsigned char>(_PrevState));
        pStream->WriteI8(static_cast<unsigned char>(_EState));
        pStream->WriteBit(_bSelfPreservation);
        pStream->WriteBit(_bSelfPreservationTriggers);
        pStream->WriteBit(_bPaused);
    } else if (pass == LSP_LOAD) {
        _PrevState = static_cast<TState>(pStream->ReadI8());
        _EState = static_cast<TEmotionState>(pStream->ReadI8());
        _bSelfPreservation = pStream->ReadBit();
        _bSelfPreservationTriggers = pStream->ReadBit();
        _bPaused = pStream->ReadBit();
    }
}

bool CCivilianScript::OnIdle() {
    if (_NextStateData._State == STATE_NONE)
        EnterStateIdle(StateData());
    else
        EnterNextState();
    return false;
}

bool CCivilianScript::OnDown() {
    EnterStateDown(StateData());
    return false;
}

bool CCivilianScript::OnMove() {
    CAIActionHandle actionH;
    QueuePath(this, _StateData._vDestination, _StateData._vDirection, _StateData.u.Move._MovePosture,
            _StateData.u.Move._IdlePosture, actionH);
    // The original makes a trigger of its own here and then waits for the member
    CTrigger tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnMoveDone, !_tBusy, 0.0f);
    return false;
}

bool CCivilianScript::OnMoveDone() {
    EnterNextState();
    return false;
}

bool CCivilianScript::OnFace() {
    GetHuman(_pActor)->SetOrientation(_StateData._vDirection);
    CreateScriptAction(this, crcOnAnim, CIdleTrigger::CreateTrigger(GetCore(), true), 0.0f);
    return false;
}

bool CCivilianScript::OnAnim() {
    CHuman *pHuman = GetHuman(_pActor);
    if (_bUseAnimSet && _pEventAnimSet.Get()) {
        pHuman->QueueCinAnimation(_StateData._crcAnim, GetAnims(pHuman, _pEventAnimSet), nullptr, 1.0f, false);
    } else {
        // The postures are those of a move state.
        const TIdlePosture from = static_cast<TIdlePosture>(_StateData.u.Move._MovePosture);
        const TIdlePosture to = _StateData.u.Move._IdlePosture;
        pHuman->QueueCustomAnim(_StateData._crcAnim, nullptr, from == IDLE_NONE ? pHuman->_IdleReq : from,
                to == IDLE_NONE ? pHuman->_IdleReq : to, false, false, nullptr);
    }
    CreateScriptAction(this, crcOnNextState, CIdleTrigger::CreateTrigger(GetCore(), true), 0.0f);
    return false;
}

bool CCivilianScript::OnNextState() {
    EnterNextState();
    return false;
}

bool CCivilianScript::OnIdleBehavior() {
    if (_StateData._State != STATE_IDLE_BEHAVIOR) {
        EnterStateIdleBehavior(_StateData);
        return false;
    }
    SetEmotiveTriggers();
    KillScriptAction(this, crcOnConverse, true);
    CCivBehavior *pBehavior = _StateData.u._pCivBehavior;
    CCivIdle *pIdle = pBehavior ? pBehavior->GetCivIdle() : nullptr;
    if (!pIdle)
        return false;
    const CCivIdle::IDLE_TYPE eIdle = pIdle->GetRandomIdle();
    if (eIdle == CCivIdle::IDLE_CELL) {
        EnterStateIdleCell(_StateData);
        return false;
    }
    if (eIdle != CCivIdle::IDLE_MOVE) {
        const CGroupDefinition *pGroup = pIdle->_bHaveConversations && _PrevState != STATE_IDLE_CONVERSATION
                ? pIdle->GetGroup() : nullptr;
        if (pGroup)
            CreateScriptAction(this, crcOnConverse,
                    CProximityTrigger::CreateTrigger(GetCore()->_cCoreName, 4.0f, pGroup->_crcGroupName), 0.0f);
        CreateScriptAction(this, crcOnIdleBehavior, CTimerTrigger::CreateTrigger(3.0f, false, true, false), 0.0f);
        return false;
    }
    ZeroVector3 &dest = _StateData._vDestination;
    ZeroVector3 dir;
    bool bRun = false;
    pIdle->GetRandomDestination(dest, dir, bRun);
    CAISoldier *pSoldier = GetSoldierPtr();
    for (int i = 0; i < 5; i++) {
        ZeroList<ZeroVector3> DestinationList;
        if (CAISquad *pSquad = GetSoldierPtr()->GetSquad())
            pSquad->GetDestinationList(DestinationList);
        if (pSoldier->PointReachable(dest, pSoldier->GetFeetPos(), false, pSoldier, &DestinationList,
                    CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE, true, false, false,
                    CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true)) {
            CAIActionHandle actionH;
            QueuePath(this, dest, dir, bRun ? MOVE_RUN : MOVE_WLK, IDLE_STD, actionH);
            break;
        }
        // The next tries are around the middle of the map, not around the man.
        ZeroRandom &rand = CRandomManager::Get()._missionRand;
        const float dist = rand.GetRandFloat() * 3.0f + 1.0f;
        const float angle = rand.GetRandFloat() * PI2;
        dest = ZeroVector3(Zero_cos(angle) * dist, 0.0f, Zero_sin(angle) * dist);
    }
    CTrigger tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    CreateScriptAction(this, crcOnIdleBehavior, !tBusy, 0.0f);
    return false;
}

bool CCivilianScript::OnDespawn() {
    KillScriptAction(this, crcOnIdleBehavior, true);
    CTrigger tProx = CProximityTrigger::CreateTrigger(GetCore(), SOLDIER_NEAR, 1);
    CreateScriptAction(this, crcOnCalmDown, !tProx, 0.0f);
    return false;
}

bool CCivilianScript::OnHiding() {
    KillScriptAction(this, crcOnIdleBehavior, true);
    CTrigger tProx = CProximityTrigger::CreateTrigger(GetCore(), SOLDIER_NEAR, 1);
    CreateScriptAction(this, crcOnCalmDown, !tProx, 0.0f);
    return false;
}

bool CCivilianScript::OnCalmDown() {
    CreateScriptAction(this, crcOnHiding, CProximityTrigger::CreateTrigger(GetCore(), SOLDIER_NEAR, 1), 0.0f);
    CreateScriptAction(this, crcOnIdleBehavior, CTimerTrigger::CreateTrigger(15.0f, false, true, false), 0.0f);
    return false;
}

bool CCivilianScript::OnConverse() {
    CCore *pCore = CScriptManager::Get()._pLastExpression->GetCore();
    const CCivilianScript *pOther = pCore ? pCore->GetHumanScript()->GetCivilianScript() : nullptr;
    if (pOther && pOther->_StateData._State == STATE_IDLE_BEHAVIOR) {
        StateData data = StateData();
        data.u._pFocus = pCore;
        data.u._pCivBehavior = _StateData.u._pCivBehavior;
        EnterStateIdleConversation(data);
    }
    return false;
}

bool CCivilianScript::OnSpeak() {
    const CCivIdle::Conversation *pConversation = _StateData.u._pCivBehavior->GetCivIdle()->GetConversation(GetCore());
    CHuman *pHuman = GetHuman(_pActor);
    const CHuman::CAnim *pAnim = pHuman->_pAnim;
    if (pAnim && (pAnim->_Mode == CHuman::MODE_CUSTOM_IDLE || pAnim->_Mode == CHuman::MODE_CIN_IDLE)) {
        if (pConversation->_CoreList.GetCount() < 2) {
            EnterStateIdleBehavior(_StateData);
            return false;
        }
        AnimationSet *pAnims = GetAnims(pHuman, pConversation->_EventAnimSet);
        const char *sSpeech = s_sSpeechs[CRandomManager::Get()._missionRand.GetRand(7)];
        pHuman->QueueCinAnimation(CRC(sSpeech), pAnims, nullptr, 1.0f, false);
    } else if (pAnim->_Mode == CHuman::MODE_IDLE) {
        pHuman->QueueCinAnimation(CRC("civ_HCon_idle"), GetAnims(pHuman, pConversation->_EventAnimSet), nullptr, 1.0f,
                false);
    }
    CreateScriptAction(this, crcOnSpeak, CTimerTrigger::CreateTrigger(1.8f, false, true, false), 0.0f);
    return false;
}

bool CCivilianScript::OnStartCell() {
    StartCell(this, "Civ_retrieve_to_cell1", crcOnIdleCell);
    return false;
}

bool CCivilianScript::OnStartCell2() {
    StartCell(this, "Civ_retrieve_to_cell2", crcOnIdleCell2);
    return false;
}

bool CCivilianScript::OnIdleCell() {
    CHuman *pHuman = GetHuman(_pActor);
    float dur = 0.0f;
    pHuman->QueueCinAnimation(CRC("Civ_cell1_trigger"), GetAnims(pHuman, _pEventAnimSet), &dur, 1.0f, false);
    const float wait = CRandomManager::Get()._missionRand.GetRandFloat() + dur;
    CreateScriptAction(this, crcOnIdleCell, CTimerTrigger::CreateTrigger(wait, false, true, false), 0.0f);
    return false;
}

bool CCivilianScript::OnIdleCell2() {
    CHuman *pHuman = GetHuman(_pActor);
    AnimationSet *pAnims = GetAnims(pHuman, _pEventAnimSet);
    ZeroRandom &rand = CRandomManager::Get()._missionRand;
    float dur = 0.0f;
    pHuman->QueueCinAnimation(CRC(rand.GetRand(2) ? "Civ_cell2_trigger1" : "Civ_cell2_trigger2"), pAnims, &dur, 1.0f,
            false);
    const float wait = rand.GetRandFloat() + dur;
    CreateScriptAction(this, crcOnIdleCell2, CTimerTrigger::CreateTrigger(wait, false, true, false), 0.0f);
    return false;
}

bool CCivilianScript::OnGrenade() {
    if (IsCivIdle())
        EnterStateIdleDespawn(_StateData);
    else
        EnterStateSelfPreservation(StateData());
    return false;
}

bool CCivilianScript::OnShootingStarted() {
    if (IsCivIdle()) {
        EnterStateIdleDespawn(_StateData);
        return false;
    }
    const ZeroVector3 vFacing = GetFacing(), vPos = GetPosition();
    _pFocus = nullptr;
    StateData data = StateData();
    for (const auto *i = _tBulletSound.GetCoreList().GetFirst(); i; i = i->next) {
        CAIActor *pShooter = i->info->_pActor;
        if (!pShooter)
            continue;
        const ZeroVector3 vShooterPos = pShooter->GetFeetPos();
        if (!(vFacing.z * (vShooterPos.z - vPos.z) + vFacing.x * (vShooterPos.x - vPos.x) > 0.0f))
            continue;
        _pFocus = i->info;
        const ZeroVector3 &aim = pShooter->GetSoldierPtr()->_FireSectorCone._CenterV;
        const float l = Zero_sqrt(aim.z * aim.z + aim.x * aim.x), s = l == 0.0f ? 0.0f : 1.0f / l;
        data._vDestination = vShooterPos;
        data._vDirection = ZeroVector3(aim.x * s, aim.y * s, aim.z * s);
        data.u.SelfPreservation._bThreat = true;
        break;
    }
    EnterStateSelfPreservation(data);
    return false;
}

bool CCivilianScript::OnSeeSoldiers() {
    const CAIThreat *pThreat = _pActor->_ThreatTracker.ChooseThreat();
    if (!pThreat || pThreat->_Radius != 0.0f || pThreat->_bTargetLost)
        return true;
    if (IsCivIdle()) {
        CCivIdle *pIdle = _StateData.u._pCivBehavior->GetCivIdle();
        ZeroList<ZeroVector3> DestinationList;
        if (CAISquad *pSquad = GetSoldierPtr()->GetSquad())
            pSquad->GetDestinationList(DestinationList);
        ZeroVector3 pos, dir;
        if (pIdle->GetHidingPlace(pos, dir, GetSoldierPtr(), &DestinationList)) {
            _StateData._vDestination = pos;
            _StateData._vDirection = dir;
            EnterStateIdleHide(_StateData);
        } else {
            EnterStateIdleDespawn(_StateData);
        }
        return false;
    }
    // The original no longer plays the angry and the disgusted animations it draws here.
    if (_EState == ESTATE_HOSTILE) {
        ClearEmotiveTriggers();
        CRandomManager::Get()._missionRand.GetRand(4);
    } else if (_EState == ESTATE_UNFRIENDLY) {
        ClearEmotiveTriggers();
        CRandomManager::Get()._missionRand.GetRand(8);
    } else if (_EState == ESTATE_ENAMORED) {
        ClearEmotiveTriggers();
        _pFocus = pThreat->_pActor->_pActor->_pCore;
        StateData data = StateData();
        data.u.Follow._pTarget = _pFocus;
        EnterStateFollow(data);
    }
    return false;
}

bool CCivilianScript::OnNearDowned() {
    ClearEmotiveTriggers();
    const ZeroVector3 vPos = GetPosition();
    CCore *pNearest = nullptr;
    float fNearestDist = 15.0f;
    StateData data = StateData();
    for (const auto *i = CScriptManager::Get()._pLastExpression->GetCoreList().GetFirst(); i; i = i->next) {
        CAISoldier *pSoldier = i->info && i->info->_pActor ? i->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        const ZeroVector4 &posit = pSoldier->_pSoldier->_WorldMtx.posit___;
        const ZeroVector3 vDowned(posit.x, posit.y, posit.z);
        const float fDist = Zero_sqrt((vPos - vDowned).GetLengthSq());
        if (fDist < fNearestDist) {
            fNearestDist = fDist;
            data._vDestination = vDowned;
            pNearest = i->info;
        }
    }
    if (pNearest) {
        _pFocus = pNearest;
        data.u.Sorrow._fEndTime = -1.0f;
        EnterStateSorrow(data);
    } else {
        EnterStateIdle(StateData());
    }
    return false;
}

void CCivilianScript::UpdateThreatTracker() {
    if (IsCivBehavior() && _StateData.u._pCivBehavior->HasCustomThreatMask()) {
        const int mask = _StateData.u._pCivBehavior->GetCustomThreatMask();
        if (CAISoldier *pSoldier = _pActor ? _pActor->GetSoldierPtr() : nullptr)
            pSoldier->_ThreatTracker._ThreatMask = mask;
        return;
    }
    CAISoldier *pSoldier = _pActor ? _pActor->GetSoldierPtr() : nullptr;
    int mask = pSoldier ? CRulesManager::Get().GetThreatMask(pSoldier->_Side) & ~0x21 : 0;
    if (_EState == ESTATE_HOSTILE || _EState == ESTATE_UNFRIENDLY || _EState == ESTATE_ENAMORED)
        mask |= 0x41;
    if (pSoldier)
        pSoldier->_ThreatTracker._ThreatMask = mask;
    if (_EState != ESTATE_HOSTILE && _EState != ESTATE_UNFRIENDLY)
        return;
    const CRC crcEvent = _EState == ESTATE_HOSTILE ? crcEVENT_Angry : crcEVENT_Disgust;
    if (!_pEventAnimSet || _pEventAnimSet->_Name != crcEvent)
        _pEventAnimSet = CEventAnimSet::Create(crcEvent);
}

void CCivilianScript::SetEmotiveTriggers() {
    if (!_bEmotive || _bEmotiveTriggers)
        return;
    if (IsCivIdle())
        CreateScriptAction(this, crcOnSeeSoldiers, CThreatTrigger::CreateTrigger(GetCore()), 0.0f);
    _bEmotiveTriggers = true;
}

void CCivilianScript::ClearEmotiveTriggers() {
    if (!_bEmotiveTriggers)
        return;
    KillScriptAction(this, crcOnSeeSoldiers, true);
    KillScriptAction(this, crcOnNearDowned, true);
    _bEmotiveTriggers = false;
}

void CCivilianScript::SetSelfPreservationTriggers() {
    if (!_bSelfPreservation || _bSelfPreservationTriggers)
        return;
    CreateScriptAction(this, crcOnShootingStarted, _tBulletSound, 0.0f);
    CreateScriptAction(this, crcOnGrenade, _tGrenadeTrigger, 0.0f);
    _bSelfPreservationTriggers = true;
}

void CCivilianScript::ClearSelfPreservationTriggers() {
    ClearEmotiveTriggers();
    if (!_bSelfPreservationTriggers)
        return;
    KillScriptAction(this, crcOnShootingStarted, true);
    KillScriptAction(this, crcOnGrenade, true);
    _bSelfPreservationTriggers = false;
}

bool CCivilianScript::FindMoveFromLOF(const ZeroVector3 &vThreatPos, const ZeroVector3 &vThreatDir,
        ZeroVector3 &vFinalPos, ZeroVector3 &vFinalDir) {
    CAISoldier *aiSoldier = static_cast<CAISoldier *>(_pActor);
    ZeroVector3 vPos = aiSoldier->_Pos;
    aiSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
    const ZeroVector3 vSide(0.0f - vThreatDir.z, vThreatDir.y, vThreatDir.x);
    const ZeroVector3 vFromThreat = GetPosition() - vThreatPos;
    const float fSide = vFromThreat.z * vSide.z + vFromThreat.y * vSide.y + vFromThreat.x * vSide.x;
    // The box points away from the line of fire, to the side the man stands on.
    ZeroVector3 vFront, vRight;
    if (fSide < -0.1f) {
        vFront = vSide;
        vRight = ZeroVector3() - vThreatDir;
    } else if (fSide > 0.1f) {
        vFront = ZeroVector3() - vSide;
        vRight = vThreatDir;
    } else {
        vFront = ZeroVector3() - vThreatDir;
        vRight = ZeroVector3() - vSide;
    }
    ZeroOBB area = GetIdentityOBB();
    area.front___ = ZeroVector4(vFront.x, vFront.y, vFront.z, 1.0f);
    area.right___ = ZeroVector4(vRight.x, vRight.y, vRight.z, 1.0f);
    area.posit___ = ZeroVector4(vPos.x, vPos.y, vPos.z, 1.0f);
    area.SetDimensions(20.0f, 20.0f, 20.0f);
    ZeroList<ZeroVector3> takenList;
    if (CAISquad *pSquad = GetSoldierPtr()->GetSquad())
        pSquad->GetDestinationList(takenList);
    ZeroVector3 vThreatPos2 = vThreatPos;
    CAISoldierTakeCoverActionSetup setup(aiSoldier, CAITakeCoverSearchShape(area), true, &vPos, &takenList, COVER_EITHER,
            false, true, false, nullptr, nullptr, false, false, &vThreatPos2, SEARCH_BACKWARD, false, 0.0f, 0);
    CAIActionHandle coverActionH = CAIResourceManager::Get().AllocAction(
            static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
    const CAIAction *pAction = CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH);
    const CAISoldierTakeCoverAction *pCover = static_cast<const CAISoldierTakeCoverAction *>(pAction);
    if (pCover && pCover->_bFoundCover) {
        vFinalPos = pCover->_CoverPos;
        vFinalDir = (vFinalPos - vPos).GetNormalizeXZ();
        return true;
    }
    ZeroList<CAICellEdge *> edges;
    if (!CAICellmap::Get().IntersectCircle(vPos, 20.0f, edges, nullptr))
        return false;
    for (auto i = edges.GetHead(); i; ++i) {
        CAICellEdge *pEdge = *i;
        const ZeroVector3 vOff = pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
        ZeroVector3 vNearest;
        ZeroPointRayDistance(ZeroVector3(vPos.x, pEdge->GetPlane(), vPos.z), pEdge->_v1, pEdge->_v2, vNearest);
        const ZeroVector3 vPoint = vNearest + vOff;
        const ZeroVector3 vToPoint = vPoint - vThreatPos;
        const float fPointSide = vToPoint.z * vSide.z + vToPoint.y * vSide.y + vToPoint.x * vSide.x;
        if ((fSide < 0.1f && fPointSide < -0.1f && fPointSide < fSide) ||
                (fSide > -0.1f && fPointSide > 0.1f && fPointSide > fSide)) {
            vFinalPos = vPoint;
            vFinalDir = (vPoint - vPos).GetNormalizeXZ();
            return true;
        }
    }
    return false;
}

void CCivilianScript::PauseAI() {
    if (_bPaused)
        return;
    _bPaused = true;
    PushCurrentState();
    EnterStateNone(StateData());
}

void CCivilianScript::UnpauseAI() {
    if (!_bPaused)
        return;
    _bPaused = false;
    ClearSelfPreservationTriggers();
    ClearEmotiveTriggers();
    EnterNextState();
}

bool CCivilianScript::SetCivBehavior(CCivBehavior *pBehavior) {
    if ((IsCivBehavior() && _StateData.u._pCivBehavior == pBehavior) || _StateData._State == STATE_DOWN)
        return false;
    if (IsSpawning() || !IsActive() || _bPaused) {
        if (pBehavior) {
            _NextStateData._State = pBehavior->GetCivIdle() ? STATE_IDLE_BEHAVIOR : STATE_BEHAVIOR;
            _NextStateData.u._pCivBehavior = pBehavior;
        } else {
            _NextStateData._State = STATE_IDLE;
        }
        return true;
    }
    ExitCurrentState();
    StateData data = StateData();
    data.u._pCivBehavior = pBehavior;
    if (!pBehavior) {
        SetEmotive(true);
        SetSelfPreservation(true);
        switch (_StateData._State) {
        case STATE_NONE:
        case STATE_BEHAVIOR:
        case STATE_IDLE_BEHAVIOR:
        case STATE_IDLE_CELL:
        case STATE_IDLE_CONVERSATION:
        case STATE_IDLE_HIDE: EnterStateIdle(data); break;
        default: break;
        }
    } else {
        SetEmotive(pBehavior->_bEmotions && pBehavior->_bReactions);
        SetSelfPreservation(pBehavior->_bReactions);
        if (pBehavior->GetCivIdle()) {
            ClearEmotiveTriggers();
            EnterStateIdleBehavior(data);
        } else if (!pBehavior->_bReactions || _StateData._State != STATE_SELF_PRESERVATION) {
            EnterStateBehavior(data);
        }
    }
    UpdateThreatTracker();
    return true;
}

void CCivilianScript::RemoveCivBehavior(CCivBehavior *pBehavior) {
    if (_StateData.u._pCivBehavior == pBehavior)
        SetCivBehavior(nullptr);
    if (_NextStateData.u._pCivBehavior == pBehavior) {
        _NextStateData._State = STATE_NONE;
        _NextStateData.u._pCivBehavior = nullptr;
    }
}

CCivBehavior *CCivilianScript::GetCivBehavior() {
    return _StateData.u._pCivBehavior;
}

bool CCivilianScript::IsControllable(CCivBehavior *pBehavior) {
    return (_StateData._State == STATE_NONE || _StateData._State == STATE_BEHAVIOR ||
            _StateData._State == STATE_IDLE_BEHAVIOR) && _StateData.u._pCivBehavior == pBehavior;
}

bool CCivilianScript::IsCivIdle() {
    const TState state = _StateData._State;
    return state >= STATE_IDLE_BEHAVIOR && state <= STATE_IDLE_CELL && _StateData.u._pCivBehavior &&
            _StateData.u._pCivBehavior->GetCivIdle();
}

bool CCivilianScript::IsCivBehavior() {
    const TState state = _StateData._State;
    return (state == STATE_BEHAVIOR || (state >= STATE_IDLE_BEHAVIOR && state <= STATE_IDLE_CELL)) &&
            _StateData.u._pCivBehavior;
}

void CCivilianScript::VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents,
        const ZeroMatrix &areaMatrix) {
    if (!_pActor || _pActor->IsOut() || _StateData._State == STATE_VEHICLE_AVOIDANCE || _bPaused)
        return;
    StateData data = StateData();
    data._vDirection = areaExtents;
    data.u.VehicleAvoidance._pVehicle = pVehicle;
    data.u.VehicleAvoidance._areaMatrix = &areaMatrix;
    EnterStateVehicleAvoidance(data);
}

void CCivilianScript::SetSorrow(const ZeroVector3 &vLocation, float fEndTime) {
    if (_StateData._State == STATE_SELF_PRESERVATION || _bPaused) {
        _NextStateData._State = STATE_SORROW;
        _NextStateData._vDestination = vLocation;
        _NextStateData.u.Sorrow._fEndTime = fEndTime;
        return;
    }
    SetEmotive(false);
    StateData data = StateData();
    data._vDestination = vLocation;
    data.u.Sorrow._fEndTime = fEndTime;
    EnterStateSorrow(data);
}

void CCivilianScript::SetFollow(CCore *pTarget, bool bHumanShield, CRC HumanShieldCinematic) {
    StateData data = StateData();
    data._State = STATE_FOLLOW;
    data._crcAnim = HumanShieldCinematic;
    data.u.Follow._pTarget = pTarget;
    data.u.Follow._bHumanShield = bHumanShield;
    if (_StateData._State == STATE_SELF_PRESERVATION || _bPaused) {
        if (pTarget) {
            _NextStateData._State = STATE_FOLLOW;
            _NextStateData._crcAnim = data._crcAnim;
            _NextStateData.u.Follow = data.u.Follow;
        }
    } else if (pTarget) {
        SetSelfPreservation(false);
        SetEmotive(false);
        PushCurrentState();
        EnterStateFollow(data);
    } else {
        if (_NextStateData._State == STATE_FOLLOW)
            _NextStateData._State = STATE_IDLE;
        if (_StateData._State == STATE_FOLLOW) {
            SetSelfPreservation(true);
            EnterNextState();
        }
    }
}

void CCivilianScript::SetHold(ZeroVector3 *pTarget, CCore *pLeader) {
    if (_StateData._State == STATE_FOLLOW) {
        _StateData.u.Follow._bHold = pTarget != nullptr;
        if (pTarget)
            _StateData._vDestination = *pTarget;
        if (CAIAction *pAction = CAIResourceManager::Get().GetActionPtrFromHandle(_ActionH))
            static_cast<CAICivilianFollowAction *>(pAction)->SetHold(pTarget);
    } else if (_NextStateData._State == STATE_FOLLOW) {
        _NextStateData.u.Follow._bHold = pTarget != nullptr;
        if (pTarget)
            _NextStateData._vDestination = *pTarget;
    }
}

bool CCivilianScript::IsInPosse() {
    return _StateData._State == STATE_FOLLOW || _NextStateData._State == STATE_FOLLOW;
}

void CCivilianScript::SetIdleConversation(CCore *pCore) {
    if (!IsCivIdle())
        return;
    _StateData.u._pFocus = pCore;
    EnterStateIdleConversation(_StateData);
}

void CCivilianScript::IdleDespawn() {
    if (_StateData._State != STATE_IDLE_DESPAWN && IsCivIdle())
        EnterStateIdleDespawn(_StateData);
}

CCivilianScript::TState CCivilianScript::GetState() {
    return _StateData._State;
}

void CCivilianScript::SetEmotive(bool bEmotive) {
    if (_bEmotive == bEmotive)
        return;
    _bEmotive = bEmotive;
    if (!bEmotive)
        ClearEmotiveTriggers();
}

void CCivilianScript::SetSelfPreservation(bool bSelfPreservation) {
    if (_bSelfPreservation == bSelfPreservation)
        return;
    _bSelfPreservation = bSelfPreservation;
    if (!bSelfPreservation)
        ClearSelfPreservationTriggers();
}

void CCivilianScript::BeginSpawn(CLocator *pSpawnLocator, CLocator *pDestLocator) {
    CGroupMemberScript::BeginSpawn(pSpawnLocator, pDestLocator, false, false);
}

bool CCivilianScript::Spawn() {
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDown, _tDown, 0.0f);
    CGroupMemberScript::Spawn();
    return false;
}

CScriptAction *CCivilianScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CCivilianScript *CCivilianScript::GetCivilianScript() {
    return this;
}

bool CCivilianScript::IsEmotive() {
    return _bEmotive;  // inlined
}

bool CCivilianScript::IsSelfPreserving() {
    return _bSelfPreservation;  // inlined
}

void CCivilianScript::OnPreActivate(bool bActivated) {
    OnActivate(bActivated);
}

CLoadSave *CCivilianScript::LoadSaveCreateInstance() {
    return new CCivilianScript();
}

int CCivilianScript::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CCivilianScript::GetDebugName() const {
    return "CCivilianScript";
}

}  // namespace fswth
