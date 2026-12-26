#include "fswth/ai/actions/CAITeamReformAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAITeamShuffleAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

// No code of the original ever starts this action, only the factory of the save files knows it.
// It is here for own maps and scripts, there is no mission to compare it with.
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamReformAction::CreateNewInstance, "CAITeamReformAction");
CRC CAITeamReformAction::_TypeName;

void CAITeamReformAction::SortSoldiers() {
    // The men by their place along the way, the foremost first
    CAITeam *const pTeam = GetTeam();
    for (CAISoldier *&pSoldier : _Order)
        pSoldier = nullptr;
    float noHigherD = 1e36f;
    for (CAISoldier *&pSoldier : _Order) {
        float highestD = -1e36f;
        unsigned short highest = 0xffff;
        for (unsigned short i = 0; i < 5; ++i) {
            const ZeroVector3 &vOffset = _Data._Formation._Offsets[i];
            const float d = vOffset.z * _TravelDir.z + vOffset.y * _TravelDir.y + vOffset.x * _TravelDir.x;
            if (d > highestD && noHigherD > d) {
                highestD = d;
                highest = i;
            }
        }
        pSoldier = pTeam->FindSoldierByFormationPos(highest);
        noHigherD = highestD;
    }
}

bool CAITeamReformAction::IsEnder(CAITeamShuffleAction *pOurAction) {
    // A man may stop for good when none of those before him still has to pass his place
    for (auto *n = _Dependencies.first; n; n = n->next) {
        auto *const pAction = static_cast<CAITeamShuffleAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(n->info));
        if (!pAction)
            continue;
        if (pAction == pOurAction)
            return true;
        const ZeroVector3 theirStart = pAction->GetSoldier()->GetFeetPos();
        const ZeroVector3 theirEnd = pAction->_Data._FinalTarget;
        const ZeroVector3 ourEnd = pOurAction->_Data._FinalTarget;
        ZeroVector3 ip;
        ZeroPointRayDistance(ourEnd, theirStart, theirEnd, ip);
        if (CAITuning::Get().FORMATION_LINEFORMATIONSPACING - 0.1f > Distance(ip, ourEnd))
            return false;
    }
    return true;
}

bool CAITeamReformAction::Init(CAITeamReformActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAITeam *const pTeam = GetTeam();
    // Along the wall, to the side the target lies
    _TravelDir = Normalize(_Data._pDestEdge->_v2 - _Data._pDestEdge->_v1);
    const ZeroVector3 testDir = Normalize(_Data._FinalTarget - pTeam->_pLeaderAI->GetAISoldier()->GetFeetPos());
    if (0.0f > _TravelDir.z * testDir.z + _TravelDir.y * testDir.y + _TravelDir.x * testDir.x)
        _TravelDir = ZeroVector3(0.0f, 0.0f, 0.0f) - _TravelDir;
    SortSoldiers();
    CAIActionHandle prev;
    for (unsigned short i = 0; i < 5; ++i) {
        CAISoldier *const pSoldier = _Order[i];
        if (!pSoldier || !_Data._FinalFormation._Included[pSoldier->_FormationPos])
            continue;
        const unsigned short iPos = pSoldier->_FormationPos;
        const bool bAnchor = i == 4 || !_Order[i + 1];
        ZeroVector3 finalPos = _Data._FinalFormation._Origin + _Data._FinalFormation._Offsets[iPos];
        ZeroVector3 finalDir = _Data._FinalFormation._Facings[iPos];
        const TIdlePosture StopPosture =
                pSoldier->ChooseStopPosture(_Data._FinalFormation._StandardType, _Data._pDestEdge, finalPos);
        CAITeamShuffleActionSetup shuffle(pSoldier, finalPos, finalDir, _TravelDir, _Data._Posture, StopPosture, bAnchor, prev,
                pTeam->_pLeaderAI->GetAISoldier()->_pCellEdge, _Data._pDestEdge, _Data._bAttemptPorcupine);
        // The original makes each man's action and does not queue it: the men stay where they are and the lists below stay empty
        prev = CAIResourceManager::Get().AllocAction(static_cast<CAITeamShuffleAction *>(nullptr), &shuffle);
    }
    for (auto *n = _Dependencies.first; n; n = n->next)
        if (auto *const pAction = static_cast<CAITeamShuffleAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(n->info)))
            (pAction->IsInsideTrack() ? _InsideTrack : _OutsideTrack).Prepend(n->info);
    for (auto *n = _Dependencies.first; n; n = n->next)
        if (auto *const pAction = static_cast<CAITeamShuffleAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(n->info)))
            pAction->RegisterTracks(&_InsideTrack, &_OutsideTrack);
    for (auto *n = _Dependencies.first; n; n = n->next) {
        auto *const pAction = static_cast<CAITeamShuffleAction *>(CAIResourceManager::Get().GetActionPtrFromHandle(n->info));
        if (pAction && IsEnder(pAction))
            pAction->Ender();
    }
    return true;
}

void CAITeamReformActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _Formation.LoadSave(pStream, pass);
    _FinalFormation.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Target, _FinalTarget, _pDestEdge, _TeamDir, _Posture, _Flags);
}

void CAITeamReformAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    const bool bData = pass != LSP_LINK_LOAD && pass != LSP_LINK_SAVE;
    LoadSave_List(_InsideTrack, pStream, pass, bData);
    LoadSave_List(_OutsideTrack, pStream, pass, bData);
    LoadSave_Pointers(pStream, pass, _Order[0], _Order[1], _Order[2], _Order[3], _Order[4]);
    LoadSave_Values(pStream, pass, _TravelDir);
}

// The program holds no copy of this constructor, it follows from the types of its arguments and members
CAITeamReformActionSetup::CAITeamReformActionSetup(CAITeam *pTeam, CAIFormation &Formation, ZeroVector3 &Target,
        ZeroVector3 &FinalTarget, CAIFormation &FinalFormation, CAICellEdge *pDestEdge, ZeroVector3 &TeamDir,
        TMovePosture Posture, bool bAttemptPorcupine)
    : CAIActionSetup(pTeam) {
    _Formation = Formation;
    _Target = Target;
    _FinalTarget = FinalTarget;
    _FinalFormation = FinalFormation;
    _pDestEdge = pDestEdge;
    _TeamDir = TeamDir;
    _Posture = Posture;
    _bAttemptPorcupine = bAttemptPorcupine;
}

CAITeamReformActionSetup::CAITeamReformActionSetup() {}

CRC CAITeamReformAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamReformAction::GetDebugName() const {
    return "CAITeamReformAction";
}

CAIAction *CAITeamReformAction::CreateNewInstance() {
    return new CAITeamReformAction;
}

}  // namespace fswth
