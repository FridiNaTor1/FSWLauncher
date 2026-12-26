#include "fswth/ai/actions/CAISoldierMoveAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/props/CGateManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierMoveAction::CreateNewInstance, "CAISoldierMoveAction");
CRC CAISoldierMoveAction::_TypeName;

bool CAISoldierMoveAction::Init(CAISoldierMoveActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAISoldier *pSoldier = GetSoldier();
    if (pSoldier->IsCarrying() && !pSoldier->IsDropping()) {
        if (_Data._FinalPosture != IDLE_KNL_CARRY && _Data._FinalPosture != IDLE_STD_CARRY)
            _Data._FinalPosture = _Data._FinalPosture == IDLE_STD ? IDLE_STD_CARRY : IDLE_KNL_CARRY;
        _Data._Posture = MOVE_RSH_CARRY;
    }
    return true;
}

bool CAISoldierMoveAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    CAIAction *pTeamAction = _Data._TeamAction.GetPtr();
    if (pTeamAction && !pTeamAction->ClearToMove(pSoldier))
        return false;
    pSoldier->_pSoldier->StopMoving();
    if (!pSoldier->SetPath(_Data._TargetList, _Data._Posture, _Data._FinalPosture, _Data._FinalDir,
                _Data._ForceAdjust)) {
        End(AER_COMPLETED);
        return true;
    }
    pSoldier->_bMoving = 1;
    CAISoldierSelfPreservationAction *pPreservation = pSoldier->GetSelfPreservationPtr();
    if (pPreservation && !pPreservation->_bFinished && !pPreservation->_Data._bPartOfTeamFire)
        pPreservation->End(AER_ABORTED);
    return true;
}

bool CAISoldierMoveAction::Process(float dt) {
    CAISoldier *pSoldier = GetSoldier();
    if (!CAIAction::Process(dt))
        return false;
    CHuman *pHuman = pSoldier->_pSoldier;
    if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE && !pHuman->_CurWaypoint.ptr) {
        End(AER_COMPLETED);
        return true;
    }
    if (pHuman->IsMoving())
        _bAtomic = CGateManager::Get().TrackGates(_pCore);
    return true;
}

bool CAISoldierMoveAction::End(TActionEndReason reason) {
    CAISoldier *pSoldier = GetSoldier();
    CHuman *pHuman = pSoldier->_pSoldier;
    if (reason == AER_COMPLETED && pHuman->_pAnim->_Mode != CHuman::MODE_IDLE)
        return false;
    CAIAction::End(reason);
    if (reason > AER_COMPLETED) {
        const TIdlePosture kPosture = pSoldier->IsCarrying() ? IDLE_KNL_CARRY : IDLE_STD;
        pSoldier->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(kPosture);
        ZeroVector3 facing;
        pSoldier->GetCurrFacing(&facing);
        pSoldier->SetStopFacing(facing);
    }
    pHuman->StopMoving();
    pSoldier->_bMoving = 0;
    pSoldier->_bAllowSelfPreservation = 1;
    return true;
}

void CAISoldierMoveActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_VectorList(_TargetList, pStream, pass);
    LoadSave_Values(pStream, pass, _TeamAction, _ID, _bVirtual, _FinalDir, _Posture, _FinalPosture, _ForceAdjust);
}

void CAISoldierMoveAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

bool CAISoldierMoveAction::LeadOffRunnersClear() {
    UNPORTED_RETURN("CAISoldierMoveAction::LeadOffRunnersClear", bool);  // inlined
}

CAISoldierMoveActionSetup::CAISoldierMoveActionSetup() {}

CAISoldierMoveActionSetup::CAISoldierMoveActionSetup(CAISoldier &SoldierAI, ZeroList<ZeroVector3> &TargetList,
        const ZeroVector3 &FinalDir, TMovePosture Posture, TIdlePosture FinalPosture, CAIActionHandle *pTeamAction,
        bool ForceAdjust)
    : CAIActionSetup(&SoldierAI) {
    _FinalDir = FinalDir;
    _Posture = Posture;
    _FinalPosture = FinalPosture;
    _ForceAdjust = ForceAdjust;
    for (auto *n = TargetList.GetFirst(); n; n = n->next)
        _TargetList.Append(n->info);
    if (pTeamAction)
        _TeamAction = *pTeamAction;
}

CRC CAISoldierMoveAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierMoveAction::GetDebugName() const {
    return "CAISoldierMoveAction";
}

CAIAction *CAISoldierMoveAction::CreateNewInstance() {
    return new CAISoldierMoveAction;
}

}  // namespace fswth
