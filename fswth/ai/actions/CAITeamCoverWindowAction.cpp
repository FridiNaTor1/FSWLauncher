#include "fswth/ai/actions/CAITeamCoverWindowAction.h"

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamCoverWindowAction::CreateNewInstance, "CAITeamCoverWindowAction");
CRC CAITeamCoverWindowAction::_TypeName;

bool CAITeamCoverWindowAction::Init(CAITeamCoverWindowActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Flags = 0;
    _Data = *pSetup;
    CAITeam *const pRoot = GetTeam();
    const int kBuddyTeam = _Data._ActionData.kBuddyTeam;
    CAITeam *const pTeam = kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kBuddyTeam] : pRoot;
    _bCovering = 0;
    CAITeamMoveFormationActionSetup setup(*pTeam, &_Data._ActionData, CAIFormationManager::FILE_WINDOW, false, false, false, nullptr,
            true, false, false, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false, false);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(actionH);
    if (!pAction)
        return false;
    _TargetFormation = *pAction->GetTargetFormation();
    if (kBuddyTeam >= 0)
        _TargetFormation.ExcludeForTeamSize(pRoot->ComputeBuddyTeamSize(kBuddyTeam));
    if (_Data._ActionData.bLiveForm)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamCoverWindowAction::Begin() {
    CAIAction::Begin();
    CAITeam *pTeam = GetTeam();
    if (_Data._ActionData.kBuddyTeam >= 0) {
        if (!pTeam->_bSplit && !pTeam->Split(false)) {
            End(AER_COMPLETED);
            return true;
        }
        for (bool &bIncluded : _TargetFormation._Included)
            bIncluded = true;
        pTeam = pTeam->_pBuddyTeams[_Data._ActionData.kBuddyTeam];
    }
    // The man at the window stands at the fourth place
    if (const CCore *const pIndividual = _Data._ActionData.pIndividual) {
        CAISoldier *const pSoldier = pIndividual->_pActor ? pIndividual->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier) {
            End(AER_COMPLETED);
            return true;
        }
        if (pSoldier->GetTeam() == pTeam) {
            const unsigned short uOtherPos = pSoldier->_FormationPos;
            pTeam->FindSoldierByFormationPos(3)->_FormationPos = uOtherPos;
            pSoldier->_FormationPos = 3;
        }
    }
    CAITeamMoveFormationActionSetup setup(*pTeam, &_Data._ActionData, CAIFormationManager::FILE_WINDOW, true, false, false, nullptr,
            true, false, false, false, &_TargetFormation, false, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
            false);
    setup._bCustomFormationPositions = 1;
    _MoveActionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    pTeam->QueueAction(_MoveActionH, AQT_DEFAULT, nullptr, false);
    return true;
}

bool CAITeamCoverWindowAction::Process(float dt) {
    CAITeam *pTeam = GetTeam();
    if (_Data._ActionData.kBuddyTeam >= 0)
        pTeam = pTeam->_pBuddyTeams[_Data._ActionData.kBuddyTeam];
    if (!CAIAction::Process(dt))
        return false;
    if (_bCovering)
        return true;
    const CAIAction *const pMove = CAIResourceManager::Get().GetActionPtrFromHandle(_MoveActionH);
    if (pMove && !pMove->_bFinished)
        return true;
    if (CAISoldier *const pSoldier = pTeam->FindSoldierByFormationPos(3)) {
        ZeroVector3 pseudoTarget;
        if (_Data._bAutoAim) {
            CAICellEdge *const pEdge = _Data._ActionData.pEdge;
            const ZeroVector3 vNormal = pEdge->GetNormal();
            pseudoTarget = ZeroVector3((pEdge->_v1.x + pEdge->_v2.x) * 0.5f - vNormal.x * 20.0f,
                    (pEdge->_v1.y + pEdge->_v2.y) * 0.5f - vNormal.y * 20.0f, (pEdge->_v1.z + pEdge->_v2.z) * 0.5f - vNormal.z * 20.0f);
        } else {
            bool bSuccess;
            pseudoTarget = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetEyePos(false, false), _Data._Cone._CenterV,
                    &bSuccess, true, false, 100.0f);
        }
        if (CAIAction *const pSelfPreservation = pSoldier->GetSelfPreservationPtr())
            pSelfPreservation->End(AER_ABORTED);
        if (CAIAction *const pFire = pSoldier->GetFirePtr(false))
            pFire->End(AER_ABORTED);
        CAISoldierFireActionSetup fireS(pSoldier, pseudoTarget, MODE_COVER, pSoldier->GetFeetPos(), false, nullptr, 0.0f, nullptr,
                true, true, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false, false, WEAPON_NONE,
                false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true,
                nullptr, nullptr, nullptr);
        fireS._FocusDot = _Data._bAutoAim ? CRulesManager::Get().FIRING_SECTORDOT : _Data._Cone._fDotArc;
        fireS._bHoldFire = !_Data._bAutoFire;
        CAIActionHandle actionFH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &fireS);
        pSoldier->QueueAction(actionFH, AQT_DEFAULT, nullptr, false);
        _bCovering = 1;
    }
    End(AER_COMPLETED);
    return true;
}

bool CAITeamCoverWindowAction::End(TActionEndReason kReason) {
    if (CAITeam *const pTeam = GetTeam()) {
        if (!_Data._ActionData.bLiveForm)
            pTeam->ResetFormationPositions();
        CAIAction::End(kReason);
    }
    return true;
}

CAITeam *CAITeamCoverWindowAction::GetRootTeam() {
    return GetTeam()->GetRoot();
}

CAITeam *CAITeamCoverWindowAction::GetWorkingTeam() {
    const int kBuddyTeam = _Data._ActionData.kBuddyTeam;
    CAITeam *const pRoot = GetTeam()->GetRoot();
    return kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kBuddyTeam] : pRoot;
}

void CAITeamCoverWindowActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    _Cone.LoadSave(pStream, pass);
}

void CAITeamCoverWindowAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _MoveActionH, _Flags);
}

CAITeamCoverWindowAction *CAITeamCoverWindowAction::GetCoverWindowPtr() {
    return this;
}

CAITeamCoverWindowActionSetup::CAITeamCoverWindowActionSetup() {}

CAITeamCoverWindowActionSetup::CAITeamCoverWindowActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData,
        const CFireSectorCone &kCone, bool bAutoAim, bool bAutoFire)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    _Cone = kCone;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
    _bAutoAim = bAutoAim;
    _bAutoFire = bAutoFire;
}

CRC CAITeamCoverWindowAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamCoverWindowAction::GetDebugName() const {
    return "CAITeamCoverWindowAction";
}

CAIAction *CAITeamCoverWindowAction::CreateNewInstance() {
    return new CAITeamCoverWindowAction;
}

CAIFormation *CAITeamCoverWindowAction::GetTargetFormation() {
    return &_TargetFormation;
}

}  // namespace fswth
