#include "fswth/ai/actions/CAICivilianSorrowAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

[[maybe_unused]] static const bool s_SorrowAnimKneels[9] = {true, true, true, false, false, false, true, false,
        false};
[[maybe_unused]] static const char *s_SorrowAnim[9] = {"civ_knlSorrow_idle01", "civ_knlSorrow_idle02",
        "civ_knlSorrow_idle03", "civ_stdSorrow_idle01", "civ_stdSorrow_idle02", "civ_stdSorrow_idle03",
        "civ_knlSorrow_point", "civ_stdSorrow_point", "civ_stdSorrow_point_Up"};
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAICivilianSorrowAction::CreateNewInstance, "CAICivilianSorrowAction");
CRC CAICivilianSorrowAction::_TypeName;

bool CAICivilianSorrowAction::Init(CAICivilianSorrowActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    return true;
}

bool CAICivilianSorrowAction::Begin() {
    CAIAction::Begin();
    _State = STATE_INIT;
    _bEnd = !(_Data._fEndTime < 0.0f);
    return true;
}

bool CAICivilianSorrowAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    CHuman *pHuman = pSoldier->_pSoldier;
    switch (_State) {
    case STATE_INIT: {
        ZeroVector3 vPos = _Data._vInterest;
        vPos = pSoldier->FindTarget(vPos, 5.0f, false, nullptr);
        const ZeroVector3 vDir = (_Data._vInterest - vPos).GetNormalizeXZ();
        const ZeroVector3 vCurPos = pSoldier->GetFeetPos();
        CAISoldierPathActionSetup setup(*pSoldier, vPos, vDir, Distance(vCurPos, vPos) > 2.5f ? MOVE_RUN : MOVE_WLK,
                IDLE_STD, false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
        _State = STATE_MOVINGTOINTEREST;
        break;
    }
    case STATE_MOVINGTOINTEREST:
        if (pSoldier->IsFinished(this, AQT_DEFAULT))
            ShowSorrow();
        break;
    case STATE_SHOWINGSORROW:
        if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE || pHuman->IsCustomIdle() || pHuman->IsCinematicIdle())
            Idle();
        break;
    case STATE_IDLING:
        _fIdleTime -= dt;
        if (_fIdleTime <= 0.0f)
            ShowSorrow();
        break;
    default:
        break;
    }
    if (_bEnd) {
        _Data._fEndTime -= dt;
        if (_Data._fEndTime <= 0.0f && _State == STATE_IDLING) {
            _State = STATE_END;
            End(AER_COMPLETED);
        }
    }
    return true;
}

bool CAICivilianSorrowAction::End(TActionEndReason reason) {
    if (_State == STATE_SHOWINGSORROW) {
        _bEnd = true;
        _Data._fEndTime = -1.0f;
        return false;
    }
    CAIAction::End(reason);
    GetSoldier()->_pSoldier->SetIdlePosture(IDLE_STD);
    return true;
}

void CAICivilianSorrowAction::ShowSorrow() {
    const int i = CRandomManager::Get()._aiRand.GetRand(9);
    const TIdlePosture kPosture = s_SorrowAnimKneels[i] ? CIV_IDLE_KNL_SORROW : CIV_IDLE_STD_SORROW;
    CHuman *pHuman = GetSoldier()->_pSoldier;
    pHuman->SetIdlePosture(kPosture);
    pHuman->QueueCustomAnim(CRC(s_SorrowAnim[i]), nullptr, kPosture, kPosture, false, false, nullptr);
    _State = STATE_SHOWINGSORROW;
}

void CAICivilianSorrowAction::Idle() {
    _State = STATE_IDLING;
    _fIdleTime = CRandomManager::Get()._missionRand.GetRandFloat() * 2.0f;
}

void CAICivilianSorrowActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _vInterest, _fEndTime);
}

void CAICivilianSorrowAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _pEventAnimSet, _bEnd, _fIdleTime);
}

TAIActionQueueType CAICivilianSorrowAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAICivilianSorrowActionSetup::CAICivilianSorrowActionSetup(CAISoldier *pSoldier, ZeroVector3 vInterest, float fEndTime)
    : CAIActionSetup(pSoldier) {
    // inlined
    _vInterest = vInterest;
    _fEndTime = fEndTime;
}

CAICivilianSorrowActionSetup::CAICivilianSorrowActionSetup() {}

CRC CAICivilianSorrowAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAICivilianSorrowAction::GetDebugName() const {
    return "CAICivilianSorrowAction";
}

CAIAction *CAICivilianSorrowAction::CreateNewInstance() {
    return new CAICivilianSorrowAction;
}

}  // namespace fswth
