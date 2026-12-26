#include "fswth/ai/actions/CAITeamPreBoundAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAIBuddyTeamMoveAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamPreBoundAction::CreateNewInstance, "CAITeamPreBoundAction");
CRC CAITeamPreBoundAction::_TypeName;

bool CAITeamPreBoundAction::Init(CAITeamPreBoundActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    return true;
}

bool CAITeamPreBoundAction::Begin() {
    CAIAction::Begin();
    CAITeam *pTeam = GetTeam()->GetRoot();
    const ZeroVector3 vLeaderPos = pTeam->GetLeader()->GetFeetPos();
    ZeroVector3 *pCorner = nullptr;
    CAICellEdge *pEdge = nullptr;
    CAICellmap::TPosCode ePosCode = CAICellmap::POS_OPEN;
    bool bHiV = false;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(vLeaderPos, nullptr, nullptr, nullptr, &pCorner, nullptr, nullptr,
                &pEdge, &ePosCode, &bHiV, nullptr) ||
            ePosCode != CAICellmap::POS_CORNER) {
        End(AER_COMPLETED);
        return true;
    }
    const ZeroVector3 vToCorner = bHiV ? pEdge->GetEdgeVector() : -pEdge->GetEdgeVector();
    if (!pTeam->_bSplit && !pTeam->Split(false)) {
        End(AER_COMPLETED);
        return true;
    }
    const CAITuning &tuning = CAITuning::Get();
    const ZeroVector3 normal = pEdge->GetNormal();
    const auto Queue = [&](CAIBuddyTeamMoveActionSetup &setup) {
        CAIActionHandle handle =
                CAIResourceManager::Get().AllocAction(static_cast<CAIBuddyTeamMoveAction *>(nullptr), &setup);
        pTeam->QueueAction(handle, AQT_DEFAULT, this, false);
    };
    if (pCorner->DistanceXZ(pTeam->_pBuddyTeams[_Data._MovingBuddyTeam]->GetLeader()->GetFeetPos()) < 1.0f) {
        // Those who go first stand at the corner themselves: back, to let the others cover them.
        CAIManager::ActionData kCoverData = _Data._ActionData;
        kCoverData.Target = *pCorner + normal * tuning.FORMATION_EDGESELECTIONSNAPDISTANCE +
                normal * tuning.FORMATION_LINEFORMATIONSPACING +
                vToCorner * (tuning.FORMATION_LINEFORMATIONSPACING * -2.0f);
        kCoverData.pEdge = pEdge;
        kCoverData.kBuddyTeam = _Data._MovingBuddyTeam;
        CAIBuddyTeamMoveActionSetup kCoverS(pTeam, &kCoverData, CAIFormationManager::FILE_LEADERFRONT, false, false,
                0.0f, true);
        kCoverS._ExtraFitment = tuning.FORMATION_LINEFORMATIONSPACING;
        Queue(kCoverS);
    }
    CAIManager::ActionData kStepBackData = _Data._ActionData;
    kStepBackData.Target = *pCorner + normal * 0.5f - vToCorner * 0.5f;
    kStepBackData.pEdge = pEdge;
    kStepBackData.kBuddyTeam = 1 - _Data._MovingBuddyTeam;
    CAIBuddyTeamMoveActionSetup kStepBackS(pTeam, &kStepBackData, CAIFormationManager::FILE_LEADERFRONT, false, true,
            0.0f, true);
    kStepBackS._bAllowLocalFitment = 0;
    Queue(kStepBackS);
    if (_Dependencies.GetCount() == 0)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamPreBoundAction::Process(float dt) {
    return CAIAction::Process(dt);
}

bool CAITeamPreBoundAction::End(TActionEndReason kReason) {
    if (GetTeam())
        CAIAction::End(kReason);
    return true;
}

bool CAITeamPreBoundAction::PreBoundNeeded(CAITeam *pTeam, CAIManager::ActionData *pData) {
    CAICellEdge *pEdge = nullptr;
    CAICellmap::TPosCode ePosCode = CAICellmap::POS_OPEN;
    bool bHiV = false;
    const ZeroVector3 feet = pTeam->GetLeader()->GetFeetPos();
    if (!CAICellmap::Get().GetEdgeDataNearPoint(feet, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge,
                &ePosCode, &bHiV, nullptr) ||
            ePosCode != CAICellmap::POS_CORNER || pData->Mode == CAIManager::MODE_SPECIAL || pData->bWasSplit)
        return false;
    const ZeroVector3 vToCorner = bHiV ? pEdge->GetEdgeVector() : -pEdge->GetEdgeVector();
    const ZeroVector3 vToTarget = (pData->Target - feet).GetNormalizeXZ();
    return vToTarget.Dot(vToCorner) > 0.0f;
}

void CAITeamPreBoundActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _MovingBuddyTeam);
}

void CAITeamPreBoundAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

CAITeamPreBoundActionSetup::CAITeamPreBoundActionSetup() {}

CAITeamPreBoundActionSetup::CAITeamPreBoundActionSetup(CAITeam *pTeam, int kMovingBuddyTeam,
        CAIManager::ActionData *pActionData)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    _MovingBuddyTeam = kMovingBuddyTeam;
}

CRC CAITeamPreBoundAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamPreBoundAction::GetDebugName() const {
    return "CAITeamPreBoundAction";
}

CAIAction *CAITeamPreBoundAction::CreateNewInstance() {
    return new CAITeamPreBoundAction;
}

}  // namespace fswth
