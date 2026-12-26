#include "fswth/ai/actions/CAISoldierCoverWindowAction.h"

#include "fswth/ai/CAIBreachManager.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierUseCoverAction.h"
#include "fswth/ai/actions/CAITeamCoverPortalAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

namespace {

// The breach of the room behind a window
CAIBreach *FindBreachAt(CAICellEdge *pEdge) {
    CAICell *const pCell = pEdge->GetParentCell(nullptr);
    for (auto *pRoom = CAIRoomManager::Get()._Rooms.first; pRoom; pRoom = pRoom->next)
        for (auto *n = pRoom->info._Cells.first; n; n = n->next)
            if (n->info == pCell) {
                for (auto *pBreach = CAIBreachManager::Get()._Breaches.first; pBreach; pBreach = pBreach->next)
                    if (pBreach->info._pRoom == &pRoom->info)
                        return &pBreach->info;
                return nullptr;
            }
    return nullptr;
}

}  // namespace

// No code of the original ever starts this action, only the factory of the save files knows it.
// It is here for own maps and scripts, there is no mission to compare it with.
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierCoverWindowAction::CreateNewInstance, "CAISoldierCoverWindowAction");
CRC CAISoldierCoverWindowAction::_TypeName;

bool CAISoldierCoverWindowAction::Init(CAISoldierCoverWindowActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAISoldier *const pSoldier = GetSoldier();
    _pSwapper = nullptr;
    _StartPos = ZeroVector3(0.0f, 0.0f, 0.0f);
    _pStartEdge = nullptr;
    _bKillProof = 1;
    if (_Data._ActionData.bPreferAtomic)
        _bAtomic = 1;
    CAITeamMoveFormationActionSetup setup(*pSoldier->GetTeam(), &_Data._ActionData, CAIFormationManager::FILE_WINDOW, false, false,
            false, nullptr, true, false, false, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
            false);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(actionH);
    if (!pAction)
        return false;
    // The team's places at the window, with this man alone
    _TargetFormation = *pAction->GetTargetFormation();
    for (bool &bIncluded : _TargetFormation._Included)
        bIncluded = false;
    _TargetFormation._Included[pSoldier->_FormationPos] = true;
    if (_Data._ActionData.bLiveForm)
        End(AER_COMPLETED);
    return true;
}

ZeroVector3 CAISoldierCoverWindowAction::FindRunBackPos(CAISoldier *pSoldier, CAICellEdge **ppOutEdge) {
    const ZeroVector3 vStartPos = pSoldier->GetFeetPos();
    CAICellEdge *const pEdge = pSoldier->_pCellEdge;
    const ZeroVector3 vZero(0.0f, 0.0f, 0.0f);
    ZeroVector3 vOffset;
    ZeroVector3 vCornerPos;
    if (pEdge->IsWindow()) {
        *ppOutEdge = pEdge;
        return vStartPos;
    }
    if (pEdge->IsStairs() || pEdge->IsDoor()) {
        // Beside the way through, at the end he is nearer to
        const ZeroVector3 toMiddle = (pEdge->_v1 + pEdge->_v2) * 0.5f - vStartPos;
        const ZeroVector3 vAlong = Normalize(pEdge->_v2 - pEdge->_v1);
        if (0.0f > vAlong.z * toMiddle.z + vAlong.y * toMiddle.y + vAlong.x * toMiddle.x) {
            vOffset = Normalize(pEdge->_v2 - pEdge->_v1);
            vCornerPos = pEdge->_v2;
        } else {
            vOffset = vZero - Normalize(pEdge->_v2 - pEdge->_v1);
            vCornerPos = pEdge->_v1;
        }
        *ppOutEdge = pEdge;
    } else {
        // Round the nearer end, to the wall that follows
        const bool hiV = Distance(vStartPos, pEdge->_v1) >= Distance(vStartPos, pEdge->_v2);
        const ZeroVector3 vAlong = Normalize(pEdge->_v2 - pEdge->_v1);
        vOffset = hiV ? vZero - vAlong : vAlong;
        vCornerPos = hiV ? pEdge->_v2 : pEdge->_v1;
        *ppOutEdge = CAICellmap::Get().FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, hiV, nullptr, nullptr);
    }
    const CAITuning &kTuning = CAITuning::Get();
    return vCornerPos + vOffset * kTuning.FORMATION_LINEFORMATIONSPACING * 0.5f +
           (*ppOutEdge)->GetNormal() * kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE;
}

bool CAISoldierCoverWindowAction::Begin() {
    CAIAction::Begin();
    CAISoldier *const pSoldier = GetSoldier();
    CAICellEdge *const pWindow = _Data._ActionData.pEdge;
    const unsigned short fPos = pSoldier->_FormationPos;
    const ZeroVector3 vFacing = _TargetFormation._Facings[fPos];
    _StartPos = FindRunBackPos(pSoldier, &_pStartEdge);
    const ZeroVector3 vOurPos = _TargetFormation._Origin + _TargetFormation._Offsets[fPos];
    CAISoldierPathActionSetup setup(*pSoldier, vOurPos, vFacing, pSoldier->ChooseMovePosture(&_Data._ActionData), IDLE_KNL_SIGHT,
            false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    _MoveToWindow = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    const TAIActionQueueType eQueue = pSoldier->QueueAction(_MoveToWindow, AQT_ANYMISC, nullptr, false);
    // Then he watches a point far out of the window
    ZeroVector3 pseudoTarget = (pWindow->_v1 + pWindow->_v2) * 0.5f - pWindow->GetNormal() * 20.0f;
    CAISoldierUseCoverActionSetup fireS(pSoldier, COVER_LOW, false, false, true, &pseudoTarget, false, false, false, -1);
    CAIActionHandle actionFH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierUseCoverAction *>(nullptr), &fireS);
    pSoldier->QueueAction(actionFH, eQueue, this, false);
    if (CAIBreach *const pBreach = FindBreachAt(pWindow)) {
        CAIBreachPosition *const pBreachPos = pBreach->FindDefender(vOurPos);
        if (pBreachPos && pBreachPos->_pSoldierCore && pBreachPos->_pSoldierCore != _pCore &&
                pBreachPos->_pSoldierCore->GetAISoldier()) {
            // The man there takes this man's place
            CAIBreachPosition *const pOurs = pBreach->FindDefender(_pCore);
            const ZeroVector3 vPlace = pBreach->_pRoom->FindPosition(pOurs->_pPosition)->_Pos.GetNth(pOurs->_Index)->info;
            CAIManager::Get().MoveToIndoorPosition(pBreachPos->_pSoldierCore, vPlace, false);
            _pSwapper = pBreachPos->_pSoldierCore;
        }
        pBreach->SetDefender(_pCore, pWindow, 0, false, false);
    }
    _bKillProof = 0;
    return true;
}

bool CAISoldierCoverWindowAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    if (_bAtomic && !CAIResourceManager::Get().GetActionPtrFromHandle(_MoveToWindow))
        _bAtomic = 0;
    return true;
}

void CAISoldierCoverWindowAction::KillIndoorMove(CAISoldier *pSoldier, bool bAllowSP) {
    pSoldier->KillActions(true, nullptr, false, bAllowSP, AER_ABORTED_CANCEL);
    CAITeam *const pTeam = pSoldier->GetTeam();
    if (!pTeam)
        return;
    CAITeamCoverPortalAction *const pAction = pTeam->GetCoverPortalActionPtr();
    if (pAction && pAction->_bSingle)
        pAction->End(AER_ABORTED_CANCEL);
}

bool CAISoldierCoverWindowAction::End(TActionEndReason kReason) {
    if (_bKillProof)
        return true;
    if (kReason == AER_ABORTED_CANCEL) {
        // Back to where he was, and the man he changed places with too
        CAIRoom *const pRoom = CAIRoomManager::Get().FindRoom(_pStartEdge->GetParentCell(nullptr));
        CAIBreach *const pBreach = pRoom ? CAIBreachManager::Get().FindBreach(pRoom) : nullptr;
        if (pBreach) {
            pBreach->SetDefender(_pCore, _pStartEdge, 0, false, false);
            CAIManager::Get().MoveToIndoorPosition(_pCore, _StartPos, true);
            if (_pSwapper && _pSwapper->GetAISoldier())
                KillIndoorMove(_pSwapper->GetAISoldier(), false);
        }
    }
    CAIAction::End(kReason);
    return true;
}

void CAISoldierCoverWindowActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
}

void CAISoldierCoverWindowAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _MoveToWindow);
    LoadSave_Pointers(pStream, pass, _pSwapper);
    LoadSave_Values(pStream, pass, _StartPos, _pStartEdge, _Flags);
}

bool CAISoldierCoverWindowAction::InPosition() {
    CAISoldier *const pSoldier = GetSoldier();
    return !pSoldier->GetPathActionPtr() && !pSoldier->_bMoving;
}

CAIFormation *CAISoldierCoverWindowAction::GetTargetFormation() {
    return &_TargetFormation;
}

CAISoldierCoverWindowAction *CAISoldierCoverWindowAction::GetSoldierCoverWindowPtr() {
    return this;
}

// The program holds no copy of this constructor, it follows from the types of its arguments and members
CAISoldierCoverWindowActionSetup::CAISoldierCoverWindowActionSetup(CAISoldier *pSoldier, CAIManager::ActionData *pData)
    : CAIActionSetup(pSoldier) {
    _ActionData = *pData;
}

CAISoldierCoverWindowActionSetup::CAISoldierCoverWindowActionSetup() {}

CRC CAISoldierCoverWindowAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierCoverWindowAction::GetDebugName() const {
    return "CAISoldierCoverWindowAction";
}

CAIAction *CAISoldierCoverWindowAction::CreateNewInstance() {
    return new CAISoldierCoverWindowAction;
}

}  // namespace fswth
