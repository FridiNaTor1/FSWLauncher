#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamPickupAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroOBB.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Messages.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIBuddyTeamDragAction::CreateNewInstance, "CAIBuddyTeamDragAction");
CRC CAIBuddyTeamDragAction::_TypeName;

bool CAIBuddyTeamDragAction::Init(CAIBuddyTeamDragActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAITeam *const pTeam = GetTeam();
    _State = STATE_INIT;
    _DirectionIndex = 0;
    const bool bLive = _Data._ActionData.bLiveForm;
    CCore *const pBody = _Data._ActionData.pSoldierCore;
    CAISoldier *const pBodyAI = pBody->GetAISoldier();
    if (!pBodyAI || (!bLive && !pBodyAI->_bDraggable))
        return false;
    if (!_Data._ActionData.bWasSplit && pTeam->_bSplit)
        _Data._ActionData.kBuddyTeam = 1;
    _pDragger = CAITeamPickupAction::ChooseCarrier(pTeam, _Data._ActionData.kBuddyTeam, false);
    if (!_pDragger || !_pDragger->GetAISoldier() || !pBody->GetSoldier()->IsInPickUpPosition())
        return false;
    if (HaveRoomForFastDrag())
        _bFastDrag = true;
    if (bLive) {
        const bool bFound = SetupFormation();
        End(AER_COMPLETED);
        return bFound;
    }
    _pDragger->GetAISoldier()->_bSelfPreservationLockout = true;
    pTeam->_MoveActionDepth++;
    pBodyAI->_bDraggable = false;
    return true;
}

bool CAIBuddyTeamDragAction::HaveRoomForFastDrag() {
    const ZeroVector3 vBodyPos = _Data._ActionData.pSoldierCore->GetAISoldier()->GetWorldPos();
    const ZeroVector3 vDraggerPos = _pDragger->GetAISoldier()->GetWorldPos();
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *const pCell = cellmap.GetCell(vDraggerPos, nullptr, 2.0f);
    if (cellmap.LineCellCollides(pCell, &vDraggerPos, &vBodyPos, nullptr, nullptr, nullptr, false, nullptr, nullptr,
                nullptr, false) || CAISoldier::CloseToPoint(vBodyPos, vDraggerPos, 4.0f))
        return false;
    // The metre behind the body must be free.
    const ZeroVector3 d = (vDraggerPos - vBodyPos).GetNormalizeXZ();
    ZeroOBB kOBB;
    static_cast<ZeroMatrix &>(kOBB) = GetIdentityMatrix();
    kOBB.front___ = ZeroVector4(d, 1.0f);
    kOBB.right___ = ZeroVector4(0.0f - d.z, 0.0f, d.x, 1.0f);
    kOBB.posit___ = ZeroVector4(vBodyPos + d, 1.0f);
    kOBB.size = ZeroVector3(1.0f, 0.1f, 0.1f);
    ZeroList<CAICellEdge *> kEdges;
    return !cellmap.IntersectOBB(kOBB, kEdges, nullptr);
}

bool CAIBuddyTeamDragAction::Begin() {
    CAIAction::Begin();
    CAITeam *const pRoot = GetTeam()->GetRoot();
    CAITeam *const pMembers = pRoot->_bSplit ? pRoot->_pBuddyTeams[_Data._ActionData.kBuddyTeam] : pRoot;
    if (!_Data._ActionData.bWasFullySplit)
        pRoot->_bBuddiesMoved = false;
    _StartFormation.SetupFromTeam(pMembers->FindHandle());
    const auto Say = [&](TVOMacroEventType kType) {
        MVOMacroEvent vo;
        vo._Type = kType;
        vo._TeamHandle = _TeamHandle;
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    };
    const bool bLive = _Data._ActionData.bLiveForm;
    if (!SetupFormation()) {
        if (!bLive)
            Say(VOMACROEVENT_NEGATIVE);
        if (!_bFinished)
            End(AER_ABORTED);
        return true;
    }
    if (!bLive) {
        _pDragger->GetAISoldier()->_bCanFaceWall = true;
        _pDragger->GetAISoldier()->_bNoSighted = true;
    }
    if (!_bFinished && !bLive)
        Say(VOMACROEVENT_AFFIRMATIVE);
    return true;
}

bool CAIBuddyTeamDragAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pDragger = _pDragger ? _pDragger->GetAISoldier() : nullptr;
    if (!pDragger || pDragger->IsOut()) {
        End(AER_ABORTED);
        return true;
    }
    const unsigned short iPos = pDragger->_FormationPos;
    const auto Walk = [&](const CAIFormation &formation, TMovePosture eMove, TIdlePosture eIdle, bool bAvoidTeammates,
                              CAIAction *pDependency) {
        const ZeroVector3 dest = formation._Offsets[iPos] + formation._Origin;
        const ZeroVector3 vFacing = formation._Facings[iPos];
        CAISoldierPathActionSetup setup(*pDragger, dest, vFacing, eMove, eIdle, false, nullptr, nullptr, false, false,
                false, false, false, false, nullptr, 0.0f);
        if (bAvoidTeammates)
            setup._bAvoidTeammates = true;
        CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pDragger->QueueAction(h, AQT_DEFAULT, pDependency, false);
    };
    const auto AtBody = [&](float d) {
        return CAISoldier::CloseToPoint(pDragger->GetFeetPos(), _TargetFormation._Offsets[iPos] + _TargetFormation._Origin, d);
    };
    switch (_State) {
    case STATE_INIT:
        _State = STATE_MOVETOBODY;
        break;
    case STATE_MOVETOBODY:
        Walk(_TargetFormation, MOVE_RUN, _bFastDrag ? IDLE_DRAG : IDLE_STD, true, nullptr);
        _State = STATE_GRABBODY;
        break;
    case STATE_GRABBODY: {
        const bool bClose = AtBody(1.0f);
        _bAtomic = _bFastDrag && bClose;
        if (pDragger->IsFinished(nullptr, AQT_DEFAULT) && bClose) {
            pDragger->_bCantEngage = true;
            _State = STATE_GRABBINGBODY;
        }
        break;
    }
    case STATE_GRABBINGBODY:
        if (pDragger->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        _StartFormation.IncludeAll();
        Walk(_StartFormation, MOVE_DRAG, IDLE_STD, false, this);
        _State = STATE_RETURNING;
        break;
    case STATE_RETURNING:
        _bAtomic = _bFastDrag && AtBody(0.75f);
        break;
    }
    if (pDragger->IsAboutToDrag())
        _bAtomic = true;
    return true;
}

bool CAIBuddyTeamDragAction::End(TActionEndReason kReason) {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam)
        return true;
    if (!_Data._ActionData.bLiveForm) {
        CAISoldier *const pDragger = _pDragger ? _pDragger->GetAISoldier() : nullptr;
        if (pTeam->_bSplit && !_Data._ActionData.bWasSplit)
            pTeam->Regroup();
        if (_bBodyGrabbed)
            ReleaseBody();
        if (pDragger) {
            CHuman *const pHuman = pDragger->_pSoldier;
            if (kReason > AER_COMPLETED) {
                const CSoldier *const pMan = pHuman->GetSoldier();
                pDragger->_PrePosture = pHuman->_IdleReq;
                pHuman->SetIdlePosture(pMan && pMan->_pCarriedBody ? IDLE_KNL_CARRY : IDLE_STD);
            }
            pDragger->_bNoSighted = false;
            pDragger->_bCanFaceWall = false;
            pDragger->_bSelfPreservationLockout = false;
            pDragger->_bCantEngage = false;
        }
        pTeam->_MoveActionDepth--;
        if (CAISoldier *const pBody = _Data._ActionData.pSoldierCore->GetAISoldier())
            pBody->_bDraggable = true;
    }
    CAIAction::End(kReason);
    return true;
}

void CAIBuddyTeamDragAction::GrabBody() {
    _Data._ActionData.pSoldierCore->GetSoldier()->StartDrag(_pDragger);
    _bBodyGrabbed = true;
}

void CAIBuddyTeamDragAction::ReleaseBody() {
    if (CSoldier *const pBody = _Data._ActionData.pSoldierCore->GetSoldier())
        pBody->EndDrag();
    _bBodyGrabbed = false;
}

bool CAIBuddyTeamDragAction::SetupFormation() {
    CAITeam *const pTeam = GetTeam();
    CAISoldier *const pBody = _Data._ActionData.pSoldierCore->GetAISoldier();
    CAISoldier *const pDragger = _pDragger->GetAISoldier();
    const bool bLive = _Data._ActionData.bLiveForm;
    if (!CAITeamPickupAction::ComputeBodyFormation(pTeam, _Data._ActionData.kBuddyTeam, bLive, pDragger, pBody,
                _Data._ActionData.Target, _TargetFormation, _DirectionIndex)) {
        if (!bLive) {
            MVOMacroEvent vo;
            vo._Type = VOMACROEVENT_NEGATIVE;
            vo._TeamHandle = _TeamHandle;
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
            MActionSetupFailed msg;
            msg._Team = pTeam->_Label;
            msg._BuddyTeam = static_cast<BuddyTeam>(_Data._ActionData.kBuddyTeam);
            // The original leaves the rest unset: always what the voice line had in its place
            msg._bNoGoZone = true;
            msg._crcCinematic = CRC();
            msg._bCommonCinematic = false;
            msg._CID = 0;
            DispatchMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
        }
        End(AER_ABORTED);
        return false;
    }
    _TargetFormation.ExcludeAll();
    const unsigned short iPos = pDragger->_FormationPos;
    _TargetFormation._Included[iPos] = true;
    if (_bFastDrag) {
        const ZeroVector3 vToDragger = (pDragger->GetWorldPos() - pBody->GetWorldPos()).GetNormalizeXZ();
        _TargetFormation._Offsets[iPos] = vToDragger;
        _TargetFormation._Facings[iPos] = ZeroVector3(0.0f - vToDragger.x, 0.0f - vToDragger.y, 0.0f - vToDragger.z);
    }
    return true;
}

void CAIBuddyTeamDragAction::ChangeState(CAIBuddyTeamDragAction::TState state) {
    _State = state;
}

void CAIBuddyTeamDragActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
}

void CAIBuddyTeamDragAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    _StartFormation.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pDragger);
    LoadSave_Values(pStream, pass, _State, _DirectionIndex, _Flags);
}

CAIFormation *CAIBuddyTeamDragAction::GetTargetFormation() {
    return &_TargetFormation;
}

CAIBuddyTeamDragAction *CAIBuddyTeamDragAction::GetBuddyTeamDragPtr() {
    return this;
}

CCore *CAIBuddyTeamDragAction::GetDragger() {
    return _pDragger;  // inlined
}

CAIBuddyTeamDragActionSetup::CAIBuddyTeamDragActionSetup() {}

CAIBuddyTeamDragActionSetup::CAIBuddyTeamDragActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAIBuddyTeamDragAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIBuddyTeamDragAction::GetDebugName() const {
    return "CAIBuddyTeamDragAction";
}

CAIAction *CAIBuddyTeamDragAction::CreateNewInstance() {
    return new CAIBuddyTeamDragAction;
}

}  // namespace fswth
