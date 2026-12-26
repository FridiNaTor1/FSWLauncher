#include "fswth/ai/actions/CAISoldierPeekAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierAnimAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierPeekAction::CreateNewInstance, "CAISoldierPeekAction");
CRC CAISoldierPeekAction::_TypeName;

bool CAISoldierPeekAction::Init(CAISoldierPeekActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    return true;
}

bool CAISoldierPeekAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    CAICellEdge *pEdge = nullptr;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(_Data._PeekFromPos, nullptr, nullptr, nullptr, nullptr, nullptr,
                nullptr, &pEdge, nullptr, nullptr, nullptr) ||
            !pEdge) {
        End(AER_COMPLETED);
        return true;
    }
    _bFlipped = Distance(_Data._PeekFromPos, pEdge->_v1) < Distance(_Data._PeekFromPos, pEdge->_v2);
    CAITeam *pTeam = pSoldier->GetTeam();
    if (!pTeam || pTeam->_bAllowPeeking) {
        CAISoldierAnimActionSetup setup(pSoldier, _bFlipped ? TRIGGER_LOOK_RIGHT : TRIGGER_LOOK_LEFT, nullptr, 0.5f,
                false, IDLE_STD, IDLE_STD, false, false, nullptr, nullptr);
        _PeekAnimAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierAnimAction *>(nullptr), &setup);
        pSoldier->QueueAction(_PeekAnimAction, AQT_ANYMISC, nullptr, false);
    }
    return true;
}

bool CAISoldierPeekAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAIAction *pAnim = _PeekAnimAction.GetPtr();
    if (!pAnim || pAnim->_bFinished) {
        GlanceAroundCorner();
        End(AER_COMPLETED);
    }
    return true;
}

void CAISoldierPeekAction::GlanceAroundCorner() {
    CAISoldier *pSoldier = GetSoldier();
    CAICellEdge *pEdge = pSoldier->_pCellEdge;
    if (!pEdge)
        return;
    // What the man would see a step past the corner, with his face to the wall
    ZeroVector3 pos = pSoldier->GetEyePos(false, false);
    ZeroVector3 shiftVector = pEdge->GetEdgeVector().GetNormalize();
    if (_bFlipped)
        shiftVector = -shiftVector;
    pos += shiftVector;
    ZeroVector3 facing = -pEdge->GetNormal();
    CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
    kTracker._pOwner->SetVirtual(true, &pos, &facing);
    kTracker.Update(0.0f, true, true);
    kTracker._pOwner->SetVirtual(false, nullptr, nullptr);
    if (!kTracker.ChooseThreat())
        CAIManager::Get().SendVO(VOMACROEVENT_CORNERCLEAR, ZeroVector3(), pSoldier->GetTeamHandle(), _pCore);
}

void CAISoldierPeekActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _PeekFromPos);
}

void CAISoldierPeekAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _PeekAnimAction, _Flags);
}

TAIActionQueueType CAISoldierPeekAction::GetDefaultQueue() {
    return AQT_MISC0;
}

CAISoldierPeekActionSetup::CAISoldierPeekActionSetup() {}

CAISoldierPeekActionSetup::CAISoldierPeekActionSetup(CAISoldier *pSoldier, ZeroVector3 &PeekFromPos)
    : CAIActionSetup(pSoldier) {
    _PeekFromPos = PeekFromPos;
}

CRC CAISoldierPeekAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierPeekAction::GetDebugName() const {
    return "CAISoldierPeekAction";
}

CAIAction *CAISoldierPeekAction::CreateNewInstance() {
    return new CAISoldierPeekAction;
}

}  // namespace fswth
