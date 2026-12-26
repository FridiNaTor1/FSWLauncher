#include "fswth/script/CMedicScript.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIMedicCASEVACAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

template <class TAction, class TSetup> static CTrigger QueueCASEVAC(CMedicScript *pScript) {
    TSetup setup(pScript->GetSoldierPtr(), pScript->_CASEVACID);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<TAction *>(nullptr), &setup);
    pScript->_pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    return CActionTrigger::CreateTrigger(actionH);
}

CRC CMedicScript::crcOnFeelBetterNow;
CRC CMedicScript::crcOnTreatingDone;
[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMedicScript> g_CMedicScript("CMedicScript");
const int CMedicScript::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMedicScript::LoadSaveCreateInstance,
        "CMedicScript");
CRC CMedicScript::crcOnNearDowned = RegisterScriptAction<CMedicScript>(&CMedicScript::OnNearDowned,
        CRC("CMedicScript::OnNearDowned"));
CRC CMedicScript::crcOnIdleVO = RegisterScriptAction<CMedicScript>(&CMedicScript::OnIdleVO,
        CRC("CMedicScript::OnIdleVO"));
[[maybe_unused]] static CRC crcEVENT_MedicAid("EVENT_MedicAid");

CMedicScript::CMedicScript() {
    _NextStateData._State = STATE_NONE;
    _pFocus = nullptr;
    _StateData._State = STATE_DEACTIVATED;
    _EState = ESTATE_NEUTRAL;
    _CASEVACID = -1;
}

void CMedicScript::CheckCASEVAC() {
    StateData data = StateData();
    data._State = STATE_MEDIC_TAKEAWAY;
    if (_StateData._State == STATE_IDLE || _StateData._State == STATE_NONE)
        EnterStateMedicTakeaway(data);
    else
        SetNextState(data);
}

void CMedicScript::EnterStateIdle(const CCivilianScript::StateData &Data) {
    if (_CASEVACID >= 0) {
        const ZeroVector3 pos = GetPosition();
        const float x = pos.x - _vCASEVACPosition.x;
        const float z = pos.z - _vCASEVACPosition.z;
        if (x * x + z * z > 0.01f) {
            ExitCurrentState();
            SetSelfPreservationTriggers();
            KillScriptAction(this, CCivilianScript::crcOnShootingStarted, true);
            StateData data = StateData();
            data._vDestination = _vCASEVACPosition;
            data._vDirection = _vCASEVACDirection;
            data.u.Move._MovePosture = MOVE_RUN;
            data.u.Move._IdlePosture = IDLE_STD;
            EnterStateMove(data);
            return;
        }
    }
    ExitCurrentState();
    SetSelfPreservationTriggers();
    SetEmotiveTriggers();
    _StateData._State = STATE_IDLE;
    KillScriptAction(this, CCivilianScript::crcOnShootingStarted, true);
    if (_CASEVACID < 0)
        return;
    CCASEVAC *pCasevac = CCASEVACManager::Get().GetCasevac(_CASEVACID);
    if (!pCasevac)
        return;
    if (pCasevac->IsCasualtyDestM923())
        KillScriptAction(this, CCivilianScript::crcOnGrenade, true);
    CreateScriptAction(this, crcOnIdleVO, CTimerTrigger::CreateTrigger(8.0f, false, true, false), 0.0f);
}

void CMedicScript::EnterStateDown(const CCivilianScript::StateData &Data) {
    CCivilianScript::EnterStateDown(Data);
}

void CMedicScript::EnterStateMedicTakeaway(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    CTrigger tActionDone = QueueCASEVAC<CAIMedicCASEVACAction, CAIMedicCASEVACActionSetup>(this);
    CreateScriptAction(this, CCivilianScript::crcOnIdle, tActionDone, 0.0f);
    _StateData._State = STATE_MEDIC_TAKEAWAY;
}

void CMedicScript::EnterStateMedicTakeawayM923(const CCivilianScript::StateData &Data) {
    ExitCurrentState();
    CTrigger tActionDone = QueueCASEVAC<CAIMedicCASEVACAction, CAIMedicCASEVACActionSetup>(this);
    CreateScriptAction(this, CCivilianScript::crcOnIdle, tActionDone, 0.0f);
    _StateData._State = STATE_MEDIC_TAKEAWAY_M923;
}

void CMedicScript::EnterState(const CCivilianScript::StateData &Data) {
    CCivilianScript::EnterState(Data);
    if (Data._State == STATE_MEDIC_TAKEAWAY)
        EnterStateMedicTakeaway(Data);
    else if (Data._State == STATE_MEDIC_TAKEAWAY_M923)
        EnterStateMedicTakeawayM923(Data);
}

void CMedicScript::ExitCurrentState() {
    CCivilianScript::ExitCurrentState();
    // The base has left the state already, so the idle case never runs and its timer goes on.
    switch (_StateData._State) {
    case STATE_IDLE:
        KillScriptAction(this, crcOnNearDowned, true);
        KillScriptAction(this, crcOnIdleVO, true);
        break;
    case STATE_MEDIC_TAKEAWAY:
    case STATE_MEDIC_TAKEAWAY_M923:
        KillScriptAction(this, crcOnNearDowned, true);
        KillScriptAction(this, CCivilianScript::crcOnIdle, true);
        if (_pEventAnimSet.Get())
            _pEventAnimSet = static_cast<CEventAnimSet *>(nullptr);
        break;
    default:
        break;
    }
}

bool CMedicScript::OnNearDowned() {
    return false;
}

bool CMedicScript::OnIdleVO() {
    CCore *pCore = GetCore();
    if (pCore && pCore->_pActor && !pCore->_pActor->IsBusy()) {
        MVOMacroEvent msg;
        msg._Type = VOMACROEVENT_MEDICIDLE;
        msg._pSoldier = pCore;
        SendMsg(msg, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    }
    CreateScriptAction(this, crcOnIdleVO, CTimerTrigger::CreateTrigger(0.5f, false, true, false), 0.0f);
    return false;
}

void CMedicScript::AssignCASEVAC(int ID, ZeroVector3 *vPosition, ZeroVector3 *vDirection) {
    _CASEVACID = ID;
    if (ID >= 0) {
        _vCASEVACPosition = vPosition ? *vPosition : GetPosition();
        _vCASEVACDirection = vDirection ? *vDirection : GetFacing();
    }
    if (_StateData._State == STATE_IDLE || _StateData._State == STATE_BEHAVIOR) {
        StateData data = StateData();
        data._State = STATE_IDLE;
        EnterStateIdle(data);
    } else {
        _NextStateData._State = STATE_IDLE;
    }
}

void CMedicScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCivilianScript::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteI32(_CASEVACID);
        if (_CASEVACID >= 0) {
            pStream->WriteVector3(_vCASEVACPosition);
            pStream->WriteVector3(_vCASEVACDirection);
        }
    } else if (pass == LSP_LOAD) {
        _CASEVACID = pStream->ReadI32();
        if (_CASEVACID >= 0) {
            _vCASEVACPosition = pStream->ReadVector3();
            _vCASEVACDirection = pStream->ReadVector3();
        }
    }
}

CScriptAction *CMedicScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CMedicScript *CMedicScript::GetMedicScript() {
    return this;
}

const char *CMedicScript::GetDebugName() const {
    return "CMedicScript";
}

CLoadSave *CMedicScript::LoadSaveCreateInstance() {
    return new CMedicScript;
}

int CMedicScript::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

}  // namespace fswth
