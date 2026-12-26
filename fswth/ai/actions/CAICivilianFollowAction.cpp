#include "fswth/ai/actions/CAICivilianFollowAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAICivilianFollowAction::CreateNewInstance, "CAICivilianFollowAction");
CRC CAICivilianFollowAction::_TypeName;

bool CAICivilianFollowAction::Init(CAICivilianFollowActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _State = STATE_INIT;
    _bHold = false;
    _pThreat = nullptr;
    _fDelayTime = CRandomManager::Get()._aiRand.GetRandFloat() * 1.25f;
    _fKneelTime = -1.0f;
    return true;
}

bool CAICivilianFollowAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pCivilian = _pCore ? _pCore->GetAISoldier() : nullptr;
    CAISoldier *const pTarget = _Data._pTarget->GetAISoldier();
    if (!pCivilian || !pTarget || pTarget->IsOut()) {
        End(AER_COMPLETED);
        return true;
    }
    bool bThreatChanged = false, bNeedCover = false;
    const CAIThreat *pThreat = pTarget->_ThreatTracker.ChooseThreat();
    if (pThreat && !pThreat->_pActor->_pActor)
        pThreat = nullptr;
    if (!pThreat) {
        _pThreat = nullptr;
    } else {
        if (pThreat->_pActor != _pThreat) {
            _pThreat = pThreat->_pActor;
            bThreatChanged = true;
            _fThreatTime = 4.0f;
        }
        _fThreatTime -= dt;
    }
    ZeroVector3 vPos, vFocusPos, vDir;
    switch (_State) {
    case STATE_INIT:
        _fDelayTime -= dt;
        if (_fDelayTime < 0.0f) {
            vPos = pCivilian->GetWorldPos();
            GetDestDir(pTarget, vFocusPos, vDir);
            MoveNear(pCivilian, vPos, pTarget, vFocusPos, vDir);
        }
        break;
    case STATE_WAIT:
        _State = STATE_DELAYING;
        _fDelayTime = CRandomManager::Get()._aiRand.GetRandFloat() * 1.25f + 1.0f;
        break;
    case STATE_DELAYING: {
        _fDelayTime -= dt;
        if (!(_fDelayTime < 0.0f))
            break;
        vPos = pCivilian->GetWorldPos();
        GetDestDir(pTarget, vFocusPos, vDir);
        const float dx = vFocusPos.x - _vDest.x, dz = vFocusPos.z - _vDest.z;
        if (std::sqrt(dz * dz + dx * dx) > _Data._fFollowDistance + 0.1f) {
            pCivilian->KillActions(true, this, true, false, AER_ABORTED);
            MoveNear(pCivilian, vPos, pTarget, vFocusPos, vDir);
            break;
        }
        if (pCivilian->IsFinished(this, AQT_DEFAULT) && _pThreat) {
            if (_fThreatTime <= 0.0f) {
                const TCoverage coverage =
                        CRulesManager::Get().GetCoverage(pCivilian, pThreat->_pActor->_pActor, nullptr, true, false);
                bNeedCover = coverage == COVERAGE_NONE || coverage == COVERAGE_PRONE;
                _fThreatTime = 4.0f;
            }
            if (bThreatChanged || bNeedCover) {
                const ZeroVector3 vThreatDir = (pThreat->_Pos - vPos).GetNormalizeXZ();
                pCivilian->KillActions(true, this, true, false, AER_ABORTED);
                MoveNear(pCivilian, vPos, pTarget, vFocusPos, vThreatDir);
                _fThreatTime = 4.0f;
                break;
            }
        }
        _State = STATE_WAIT;
        break;
    }
    case STATE_CATCHINGUP:
        _State = STATE_WAIT;
        break;
    }

    // He kneels when he has stood still for a while, at once under a threat
    const bool bStill = pCivilian->IsFinished(this, AQT_DEFAULT);
    if (_fKneelTime > 0.0f) {
        if (!bStill) {
            _fKneelTime = 0.0f;
        } else if (pThreat) {
            pCivilian->SetStopPosture(IDLE_KNL_SIGHT, true, true);
            _fKneelTime = 0.0f;
        } else {
            _fKneelTime -= dt;
            if (_fKneelTime <= 0.0f)
                pCivilian->SetStopPosture(IDLE_KNL_SIGHT, true, true);
        }
    } else if (bStill && pCivilian->_pSoldier->_IdleReq != IDLE_KNL_SIGHT) {
        if (pThreat)
            pCivilian->SetStopPosture(IDLE_KNL_SIGHT, true, true);
        else
            _fKneelTime = CRandomManager::Get()._aiRand.GetRandFloat() * 8.0f;
    }
    return true;
}

void CAICivilianFollowAction::GetDestDir(CAISoldier *pTarget, ZeroVector3 &vDest, ZeroVector3 &vDir) {
    pTarget->GetCurrFacing(&vDir);
    if (_bHold) {
        vDest = _kHoldPos;
    } else {
        vDest = pTarget->GetWorldPos();
        const CAISoldierPathAction *const pPath = pTarget->GetPathActionPtr();
        if (pPath && !pPath->_bFinished && pPath->_State == CAISoldierPathAction::STATE_PATHFOLLOW) {
            vDest = pPath->_Path._Path.last->info._Point;
            vDir = pPath->_Data._FinalDir;
        }
    }
    if (const CAIThreat *const pThreat = pTarget->_ThreatTracker.ChooseThreat())
        vDir = (pThreat->_Pos - vDest).GetNormalizeXZ();
}

void CAICivilianFollowAction::MoveNear(CAISoldier *pCivilian, ZeroVector3 vPos, CAISoldier *pTarget, ZeroVector3 vFocusPos, ZeroVector3 vDir) {
    vDir.Normalize();
    ZeroList<ZeroVector3> TakenList;
    if (CAISquad *const pSquad = pCivilian->GetSquad())
        pSquad->GetDestinationList(TakenList);
    if (CAISquad *const pSquad = pTarget->GetSquad())
        pSquad->GetDestinationList(TakenList);
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        CAIActor *const pActor = pNode->info;
        if (pActor != pCivilian && !pActor->IsOut() && !pActor->IsHostileTo(*pCivilian))
            TakenList.Append(pActor->GetFeetPos());
    }
    // The place comes from the search for cover; that action itself is never queued
    ZeroVector3 vCoverFrom = vFocusPos + vDir * 15.0f;
    CAISoldierTakeCoverActionSetup setupCover(pCivilian, CAITakeCoverSearchShape(_Data._fFollowDistance), true, &vFocusPos, &TakenList,
            COVER_EITHER, false, true, false, nullptr, nullptr, true, false, &vCoverFrom,
            _Data._bHumanShield ? SEARCH_CLOSEST : SEARCH_RETREAT, false, 0.0f, 0);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setupCover);
    if (const CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(actionH)) {
        _vDest = static_cast<const CAISoldierTakeCoverAction *>(pAction)->_CoverPos;
    } else {
        const float ran = CRandomManager::Get()._aiRand.GetRandFloat() * 3.0f;
        ZeroVector3 vTarget = vFocusPos;
        if (!_Data._bHumanShield)
            vTarget = vTarget - vDir * ran;
        _vDest = pCivilian->FindTarget(vTarget, ran + 1.0f, false, &TakenList);
    }
    pTarget->GetCurrFacing(&_vDir);
    CAISoldierPathActionSetup setup(*pCivilian, _vDest, _vDir, MOVE_RUN, IDLE_STD, false, nullptr, nullptr, false, true, false, false,
            false, false, nullptr, 0.0f);
    actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pCivilian->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    _State = STATE_CATCHINGUP;
}

void CAICivilianFollowActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pTarget);
    LoadSave_Values(pStream, pass, _fFollowDistance, _bHumanShield, _HumanShieldCinematic);
}

void CAICivilianFollowAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _fDelayTime, _fKneelTime, _vDest, _vDir);
    // With the values, not with the other pointers
    if (pass == LSP_SAVE)
        CLoadSave::SavePtr(pStream, _pThreat);
    else if (pass == LSP_LOAD)
        _pThreat = static_cast<decltype(_pThreat)>(CLoadSave::LoadPtr(pStream));
    LoadSave_Values(pStream, pass, _fThreatTime, _bHold);
    if (_bHold)
        LoadSave_Values(pStream, pass, _kHoldPos);
}

void CAICivilianFollowAction::SetHold(ZeroVector3 *pTarget) {
    _bHold = pTarget != nullptr;
    if (pTarget)
        _kHoldPos = *pTarget;
}

TAIActionQueueType CAICivilianFollowAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAICivilianFollowActionSetup::CAICivilianFollowActionSetup(CAISoldier *pSoldier, CAISoldier *pTarget, float fFollowDistance, bool bHumanShield, CRC HumanShieldCinematic)
    : CAIActionSetup(pSoldier) {
    _pTarget = pTarget->_pCore;
    _fFollowDistance = fFollowDistance;
    _bHumanShield = bHumanShield;
    _HumanShieldCinematic = HumanShieldCinematic;
}

CAICivilianFollowActionSetup::CAICivilianFollowActionSetup() {}

CRC CAICivilianFollowAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAICivilianFollowAction::GetDebugName() const {
    return "CAICivilianFollowAction";
}

CAIAction *CAICivilianFollowAction::CreateNewInstance() {
    return new CAICivilianFollowAction;
}

}  // namespace fswth
