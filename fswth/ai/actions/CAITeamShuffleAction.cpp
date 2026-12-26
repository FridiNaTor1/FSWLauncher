#include "fswth/ai/actions/CAITeamShuffleAction.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierMoveAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

static const float NOSHUFFLENEEDED = 0.2f;
// No code of the original ever starts this action, only the factory of the save files knows it.
// It is here for own maps and scripts, there is no mission to compare it with.
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamShuffleAction::CreateNewInstance, "CAITeamShuffleAction");
CRC CAITeamShuffleAction::_TypeName;

bool CAITeamShuffleAction::Init(CAITeamShuffleActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    _bMoveInStarted = 1;
    _bEnder = 1;
    _State = WAITINGFORPULLER;
    const ZeroVector3 feetPos = GetSoldier()->GetFeetPos();
    _MoveDir = _Data._FinalTarget - feetPos;
    _MoveDir.y = 0.0f;
    if (NOSHUFFLENEEDED > _MoveDir.GetLength()) {
        _MoveDir = ZeroVector3(0.0f, 0.0f, 0.0f);
        _Data._PullerShuffleAction._ID = 0;
    } else {
        _MoveDir.Normalize();
    }
    if (!_Data._pStartEdge)
        return false;
    // Along the wall he stands at, to the side he has to go
    _InitialTravelDir = Normalize(_Data._pStartEdge->_v2 - _Data._pStartEdge->_v1);
    if (0.0f > _MoveDir.z * _InitialTravelDir.z + _MoveDir.y * _InitialTravelDir.y + _MoveDir.x * _InitialTravelDir.x)
        _InitialTravelDir = ZeroVector3(0.0f, 0.0f, 0.0f) - _InitialTravelDir;
    _bForwardMove = NeedForward();
    if (!_bForwardMove) {
        _Data._PullerShuffleAction._ID = 0;
        _State = WAITINGFOROUTMOVERS;
    }
    _bSlow = 0;
    if (!_bForwardMove && 2.0f > Distance(feetPos, _Data._FinalTarget))
        _bSlow = 1;
    return true;
}

bool CAITeamShuffleAction::NeedForward() {
    CAISoldier *const pSoldier = GetSoldier();
    if (_MoveDir.z * _Data._TeamTravelDir.z + _MoveDir.y * _Data._TeamTravelDir.y + _MoveDir.x * _Data._TeamTravelDir.x >= 0.0f)
        return true;
    // Against the team's way only on the straight line, round a corner he goes along the wall too
    const ZeroVector3 feetPos = pSoldier->GetFeetPos();
    CAICell *const pCell = CAICellmap::Get().GetCell(feetPos, nullptr, 2.0f);
    return CAICellmap::Get().LineCellCollides(pCell, &feetPos, &_Data._FinalTarget, nullptr, nullptr, nullptr, false, nullptr, nullptr,
            nullptr, false);
}

bool CAITeamShuffleAction::NeedForceSlow() {
    if (_bForwardMove || !_pInsideTrackList)
        return false;
    for (auto *n = _pInsideTrackList->first; n; n = n->next) {
        auto *const pAction = static_cast<CAITeamShuffleAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(n->info));
        if (pAction && pAction != this && pAction->IsSlow())
            return true;
    }
    return false;
}

void CAITeamShuffleAction::Setup_Movement() {
    CAISoldier *const pSoldier = GetSoldier();
    CHuman *const pHuman = pSoldier->_pSoldier;
    const ZeroVector3 feetPos = pSoldier->GetFeetPos();
    if (CAISoldier::CloseToPoint(feetPos, _Data._FinalTarget, NOSHUFFLENEEDED)) {
        // He is there already
        TIdlePosture kPosture = _Data._StopPosture;
        if (!_bEnder) {
            kPosture = IDLE_STD_PASS_L;
            if (_Data._pDestEdge) {
                const ZeroVector3 vEdge = Normalize(_Data._pDestEdge->_v2 - _Data._pDestEdge->_v1);
                const ZeroVector3 &vTravel = _Data._TeamTravelDir;
                if (0.0f > vEdge.z * vTravel.z + vEdge.y * vTravel.y + vEdge.x * vTravel.x)
                    kPosture = IDLE_STD_PASS_R;
            }
        }
        if (pSoldier->IsCarrying())
            kPosture = IDLE_KNL_CARRY;
        pSoldier->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(kPosture);
        pSoldier->SetStopFacing(_Data._TeamTravelDir);
        End(AER_COMPLETED);
        return;
    }
    const CAITuning &kTuning = CAITuning::Get();
    ZeroList<ZeroVector3> track;
    if (_bForwardMove) {
        // Along the walls. The walk's own path and that path's move are two more moves and a man has two queues for them, so he
        // does not get away, here as in the original.
        const float wallDist = kTuning.FORMATION_LINEFORMATIONSPACING + kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE;
        ZeroVector3 pseudoFinalTarget = _Data._FinalTarget;
        CAICellEdge *pMyStartEdge = nullptr;
        if (!_Data._bAnchor) {
            const ZeroVector3 way = feetPos + _InitialTravelDir * kTuning.FORMATION_LINEFORMATIONSPACING;
            CAICellmap::Get().GetEdgeDataNearPoint(feetPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pMyStartEdge, nullptr,
                    nullptr, nullptr);
            track.Prepend(way);
        }
        if (!CAICellmap::Get().GetEdgeDataNearPoint(_Data._FinalTarget, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                    nullptr, nullptr, nullptr))
            return;
        CAISoldierWallHugActionSetup setup(*pSoldier, pseudoFinalTarget, _Data._FinalDir, _Data._pDestEdge,
                wallDist - kTuning.FORMATION_LINEFORMATIONSPACING, MOVE_RUN, _bMoveInStarted ? _Data._StopPosture : IDLE_STD, &track,
                nullptr, pMyStartEdge, false, true, nullptr, _bMoveInStarted && _Data._bAttemptPorcupine);
        _ForwardMoveWallHugAction =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierWallHugAction *>(nullptr), &setup);
        pSoldier->QueueAction(_ForwardMoveWallHugAction, AQT_DEFAULT, this, false);
        return;
    }
    // Straight there, a step away from the wall first
    track.Prepend(_Data._FinalTarget);
    CAICellEdge *pEdge = nullptr;
    if (CAICellmap::Get().GetEdgeDataNearPoint(feetPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge, nullptr, nullptr,
                nullptr) &&
            pEdge)
        track.Prepend(pEdge->ClosestPoint(feetPos) + pEdge->GetNormal() * kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE);
    CAISoldierMoveActionSetup moveSetup(*pSoldier, track, _bEnder ? _Data._FinalDir : _Data._TeamTravelDir, MOVE_RUN,
            _bEnder ? _Data._StopPosture : IDLE_STD_PASS_R, nullptr, false);
    CAIActionHandle moveActionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierMoveAction *>(nullptr), &moveSetup);
    pSoldier->QueueAction(moveActionH, AQT_FIRSTMOVE, this, false);
}

bool CAITeamShuffleAction::IsWaitingOutside() {
    if (!_bForwardMove || _bMoveInStarted)
        return true;
    CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(_ForwardMoveWallHugAction);
    return !pAction || pAction->_bFinished;
}

bool CAITeamShuffleAction::InsideTrackClear() {
    return true;
}

bool CAITeamShuffleAction::OutsidersClear() {
    if (!_pOutsideTrackList)
        return true;
    for (auto *n = _pOutsideTrackList->first; n; n = n->next) {
        auto *const pAction = static_cast<CAITeamShuffleAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(n->info));
        if (pAction && !pAction->IsWaitingOutside())
            return false;
    }
    return true;
}

bool CAITeamShuffleAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    switch (_State) {
        case WAITINGFORPULLER:
            if (CAIAction *const pPullerAction = CAIResourceManager::Get().GetActionPtrFromHandle(_Data._PullerShuffleAction)) {
                if (pPullerAction->_bFinished)
                    _bPullerMoved = 1;
                if (!_bPullerMoved) {
                    // Not before the man in front has set off
                    CAISoldier *const pPuller = pPullerAction->GetSoldier();
                    const ZeroVector3 toPuller = Normalize(pPuller->GetFeetPos() - pSoldier->GetFeetPos());
                    if (0.0f > _InitialTravelDir.z * toPuller.z + _InitialTravelDir.y * toPuller.y + _InitialTravelDir.x * toPuller.x)
                        return true;
                    if (!pPuller->_pSoldier->IsMoving())
                        return true;
                    _bPullerMoved = 1;
                }
            }
            _State = RUNNING;
            Setup_Movement();
            break;
        case WAITINGFOROUTMOVERS:
            // The original goes over to RUNNING without an action of its own, so a man going against the team's way stays
            if (!_bForwardMove && !OutsidersClear())
                return true;
            _State = RUNNING;
            break;
        case MOVINGIN:
            if (!_bMoveInStarted) {
                _bMoveInStarted = 1;
                ZeroList<ZeroVector3> vlist;
                vlist.Prepend(_Data._FinalTarget);
                CAISoldierMoveActionSetup moveSetup(*pSoldier, vlist, _Data._FinalDir, MOVE_RUN, _Data._StopPosture, nullptr, false);
                CAIActionHandle moveActionH =
                        CAIResourceManager::Get().AllocAction(static_cast<CAISoldierMoveAction *>(nullptr), &moveSetup);
                pSoldier->QueueAction(moveActionH, AQT_FIRSTMOVE, this, false);
                _State = RUNNING;
            }
            break;
        default:
            break;
    }
    return true;
}

void CAITeamShuffleActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _PullerShuffleAction, _FinalTarget, _FinalDir, _MoveDir, _TeamTravelDir, _StopPosture,
            _pStartEdge, _pDestEdge, _Flags);
}

void CAITeamShuffleAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _ForwardMoveWallHugAction, _State, _MoveDir, _InitialTravelDir, _Flags);
}

bool CAITeamShuffleAction::IsInsideTrack() {
    return !_bForwardMove;  // inlined
}

bool CAITeamShuffleAction::IsSlow() {
    return _bSlow != 0;  // inlined
}

void CAITeamShuffleAction::Ender() {
    _bEnder = 1;  // inlined
}

void CAITeamShuffleAction::RegisterTracks(ZeroList<CAIActionHandle> *pInside, ZeroList<CAIActionHandle> *pOutside) {
    _pInsideTrackList = pInside;  // inlined
    _pOutsideTrackList = pOutside;
}

ZeroVector3 &CAITeamShuffleAction::GetTarget() {
    return _Data._FinalTarget;  // inlined
}

CAITeamShuffleActionSetup::CAITeamShuffleActionSetup() {}

CAITeamShuffleActionSetup::CAITeamShuffleActionSetup(CAISoldier *pSoldier, ZeroVector3 &FinalTarget,
        ZeroVector3 &FinalDir, ZeroVector3 &TeamTravelDir, TMovePosture Posture, TIdlePosture StopPosture,
        bool bAnchor, CAIActionHandle Puller, CAICellEdge *pStartEdge, CAICellEdge *pDestEdge, bool bAttemptPorcupine)
    : CAIActionSetup(pSoldier) {
    _PullerShuffleAction = Puller;
    _FinalTarget = FinalTarget;
    _FinalDir = FinalDir;
    _TeamTravelDir = TeamTravelDir;
    _StopPosture = StopPosture;
    _pStartEdge = pStartEdge;
    _pDestEdge = pDestEdge;
    _bAnchor = bAnchor;
    _bAttemptPorcupine = bAttemptPorcupine;
}

CRC CAITeamShuffleAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamShuffleAction::GetDebugName() const {
    return "CAITeamShuffleAction";
}

CAIAction *CAITeamShuffleAction::CreateNewInstance() {
    return new CAITeamShuffleAction;
}

}  // namespace fswth
