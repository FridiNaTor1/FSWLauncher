#include "fswth/ai/actions/CAITeamHaltAction.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierEndFireAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/CAITeamTakeCoverAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamHaltAction::CreateNewInstance, "CAITeamHaltAction");
CRC CAITeamHaltAction::_TypeName;

bool CAITeamHaltAction::Init(CAITeamHaltActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAITeam *pTeam = GetTeam();
    if (pTeam->IsBusyAtomic(true))
        return false;
    _SyncTimeLeft = 0.0f;
    if (pTeam->IsFiringDeep(nullptr))
        CAIManager::Get().SendVO(VOMACROEVENT_CANCELFIRE, ZeroVector3(0.0f, 0.0f, 0.0f), _TeamHandle);
    return true;
}

bool CAITeamHaltAction::Process(float dt) {
    CAITeam *pTeam = GetTeam();
    if (!CAIAction::Process(dt))
        return false;
    _bHandSignalDone = 1;
    if (pTeam->GetLeader()->_Gesticulator.Busy(true))
        return true;
    if (pTeam->_bSplit)
        pTeam->Regroup();
    if (!_bHalted) {
        CAITeamFireAction *pTeamFire = pTeam->GetFireActionPtr();
        if (!pTeam->KillActions(true, this, false, true, AER_ABORTED_CANCEL)) {
            End(AER_COMPLETED);
            return true;
        }
        pTeam->SetMoveActionDepth(0);
        _bHalted = 1;
        CAIManager::Get().SendVO(VOMACROEVENT_AFFIRMATIVE, ZeroVector3(0.0f, 0.0f, 0.0f), _TeamHandle);
        if (pTeam->GetLeader()->_pVehicle) {
            End(AER_COMPLETED);
            return true;
        }
        if (pTeamFire && pTeamFire->_Data._bSuppression) {
            if (!pTeamFire->_bReturnToCorner) {
                CAITeamTakeCoverActionSetup setup(pTeam, false, nullptr, false);
                CAIActionHandle actionH =
                        CAIResourceManager::Get().AllocAction(static_cast<CAITeamTakeCoverAction *>(nullptr), &setup);
                pTeam->QueueAction(actionH, AQT_DEFAULT, this, false);
            } else {
                // Back around the corner from which they fired.
                CAIFormation &formation = pTeamFire->_CornerReturnFormation;
                formation.Refit(_TeamHandle);
                CAIManager::ActionData kActionData;
                kActionData.Target = formation._Origin;
                kActionData.pEdge = pTeamFire->_pCornerReturnEdge;
                CAITeamMoveFormationActionSetup setup(*pTeam, &kActionData, CAIFormationManager::VEE, false, false, false,
                        nullptr, true, false, false, false, &formation, true, nullptr, false, true, false, 0.0f, true,
                        false, IDLE_NONE, false, false);
                CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(
                        static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
                pTeam->QueueAction(actionH, AQT_DEFAULT, this, false);
            }
            _bRegrouped = 1;
        }
    }
    _SyncTimeLeft += dt;
    if (_SyncTimeLeft < 1.0f) {
        for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
            CAISoldier *pSoldier = n->info->GetAISoldier();
            if (pSoldier && !pSoldier->GetEndFirePtr() && pSoldier->CalcDesyncTime() < _SyncTimeLeft &&
                    (IsShiftedPosture(pSoldier->_pSoldier->_IdleReq) || pSoldier->IsOhCrap()))
                pSoldier->SetStopPosture(pSoldier->IsStanding() ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT, true, true);
        }
        return true;
    }
    if (_bRegrouped || pTeam->GetLeader()->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
        return true;
    // Whoever is far from the leader comes back to him.
    CAIFormation regroupFormation;
    const ZeroVector3 dir = pTeam->GetLeader()->GetStopFacing();
    regroupFormation.Setup(_TeamHandle, CAIFormationManager::VEE, dir, dir, false, false);
    const bool bMove = regroupFormation.MakeRegrouping(6.0f);
    _bRegrouped = 1;
    if (bMove) {
        CAIManager::ActionData kActionData;
        kActionData.Target = pTeam->GetLeader()->GetFeetPos();
        kActionData.pEdge = pTeam->GetLeader()->_pCellEdge;
        CAITeamMoveFormationActionSetup setup(*pTeam, &kActionData, CAIFormationManager::VEE, false, false, false,
                nullptr, true, false, true, false, &regroupFormation, false, nullptr, false, true, false, 0.0f, true,
                false, IDLE_NONE, false, false);
        CAIActionHandle assembleH =
                CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
        pTeam->QueueAction(assembleH, AQT_DEFAULT, this, false);
        return true;
    }
    if (_Dependencies.GetCount() == 0)
        End(AER_COMPLETED);
    return true;
}

void CAITeamHaltActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
}

void CAITeamHaltAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _SyncTimeLeft, _Flags);
}

CAITeamHaltAction *CAITeamHaltAction::GetHaltActionPtr() {
    return this;
}

CAITeamHaltActionSetup::CAITeamHaltActionSetup(CAITeam &Team)
    : CAIActionSetup(&Team) {
    // inlined
}

CAITeamHaltActionSetup::CAITeamHaltActionSetup() {}

CRC CAITeamHaltAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamHaltAction::GetDebugName() const {
    return "CAITeamHaltAction";
}

CAIAction *CAITeamHaltAction::CreateNewInstance() {
    return new CAITeamHaltAction;
}

}  // namespace fswth
