#include "fswth/ai/actions/CAITeamTakeCoverAction.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamTakeCoverAction::CreateNewInstance, "CAITeamTakeCoverAction");
CRC CAITeamTakeCoverAction::_TypeName;

bool CAITeamTakeCoverAction::Init(CAITeamTakeCoverActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAITeam *pTeam = GetTeam();
    if (!pTeam || !pTeam->GetLeader() || pTeam->GetLeader()->IsOut()) {
        End(AER_COMPLETED);
        return true;
    }
    CAISquad *pSquad = pTeam->GetSquad();
    pTeam->_bTookCover = 1;
    _bAtomic = true;  // no other order until they are there
    // Where everybody stands counts as taken; whoever sees nobody gets the last shooter as an imagined threat.
    CAIActor *pShooter = nullptr;
    ZeroList<CCore *> threatless;
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        pSquad->_CoverList.Prepend(pSoldier->GetFeetPos());
        CAIThreatTracker &kTracker = pSoldier->_ThreatTracker;
        if (kTracker.ChooseThreat())
            continue;
        if (kTracker._pLastShooter && kTracker._LastShooterTime > 0.0f && kTracker._pLastShooter->_pActor)
            pShooter = kTracker.GetLastShooter();
        threatless.Append(n->info);
    }
    for (auto *t = pSquad->_Teams.GetFirst(); t; t = t->next) {
        CAITeam *pOther = t->info.GetAITeam();
        if (!pOther || pOther == pTeam)
            continue;
        for (auto *n = pOther->_Soldiers.GetFirst(); n; n = n->next) {
            if (CAISoldier *pSoldier = n->info->GetAISoldier())
                pSquad->_CoverList.Prepend(pSoldier->GetFeetPos());
        }
    }
    bool bFound = false;
    ZeroList<CCore *> soldiers;
    soldiers.Prepend(pTeam->GetLeader()->_pCore);
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (pSoldier && pSoldier != pTeam->GetLeader())
            soldiers.Append(n->info);
    }
    CAICellmap::TPosCode posCode = CAICellmap::POS_OPEN;
    ZeroVector3 searchArea = _Data._bUseSearchArea ? _Data._SearchArea : pTeam->GetLeader()->GetFeetPos();
    bool bUseFailureDir = true;
    ZeroVector3 failureDir = (pTeam->GetLeader()->GetFeetPos() - searchArea).GetNormalize();
    if (failureDir.GetLength() < 0.1f) {
        bUseFailureDir = false;
        failureDir = pTeam->GetLeader()->GetStopFacing();
    }
    _FailureFormation.SetupAndFitToPoint(_TeamHandle, &failureDir, searchArea, &posCode, nullptr, false);
    ZeroVector3 coverPos;
    for (auto *n = soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        // The others look close to where the first one found his cover.
        ZeroVector3 &center = bFound ? coverPos : searchArea;
        float fRadius = CAITuning::Get().TAKECOVER_SEARCHDISTANCE;
        if (bFound)
            fRadius *= 0.5f;
        ZeroVector3 failurePos = pSoldier->GetFeetPos();
        if (_Data._bUseSearchArea)
            failurePos = _FailureFormation._Offsets[pSoldier->_FormationPos] + center;
        bool bThreatless = false;
        for (auto *t = threatless.GetFirst(); t; t = t->next) {
            if (t->info == n->info) {
                bThreatless = true;
                break;
            }
        }
        CAITakeCoverSearchShape kShape(fRadius);
        CAISoldierTakeCoverActionSetup setup(pSoldier, kShape, false, &center, &pSquad->_CoverList, COVER_EITHER,
                _Data._bProneOnly, false, true, &failurePos, bUseFailureDir ? &failureDir : nullptr, _Data._bFallback,
                false, nullptr, SEARCH_NEUTRAL, false, 0.0f, 0);
        setup._ImaginaryThreat = pShooter ? pShooter->GetEyePos(false, false) : ZeroVector3(0.0f, 0.0f, 0.0f);
        setup._bUseImaginaryThreat = bThreatless && pShooter;
        CAIActionHandle handle =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
        CAISoldierTakeCoverAction *pTakeCover = static_cast<CAISoldierTakeCoverAction *>(handle.GetPtr());
        if (!pTakeCover || !pTakeCover->_bFoundCover)
            continue;
        pSquad->_CoverList.Prepend(pTakeCover->_CoverPos);
        pSoldier->QueueAction(handle, AQT_DEFAULT, this, false);
        if (bFound)
            continue;
        bFound = true;
        coverPos = pTakeCover->_CoverPos;
        ZeroVector3 coverDir = (pTeam->GetLeader()->GetFeetPos() - coverPos).GetNormalizeXZ();
        if (coverDir.GetLength() < 0.1f)
            coverDir = pTeam->GetLeader()->GetStopFacing();
        _FailureFormation.SetupAndFitToPoint(_TeamHandle, &coverDir, coverPos, &posCode, nullptr, false);
    }
    if (!bFound)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamTakeCoverAction::End(TActionEndReason reason) {
    if (CAITeam *pTeam = GetTeam()) {
        pTeam->GetSquad()->_CoverList.RemoveAll();
        CAIAction::End(reason);
    }
    return true;
}

void CAITeamTakeCoverActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _SearchArea, _Flags);
}

void CAITeamTakeCoverAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _FailureFormation.LoadSave(pStream, pass);
}

CAITeamTakeCoverActionSetup::CAITeamTakeCoverActionSetup() {}

CAITeamTakeCoverActionSetup::CAITeamTakeCoverActionSetup(CAITeam *pTeam, bool bProneOnly, ZeroVector3 *pSearchArea,
        bool bFallback)
    : CAIActionSetup(pTeam) {
    if (pSearchArea) {
        _SearchArea = *pSearchArea;
        _bUseSearchArea = 1;
    }
    _bProneOnly = bProneOnly;
    _bFallback = bFallback;
}

CRC CAITeamTakeCoverAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamTakeCoverAction::GetDebugName() const {
    return "CAITeamTakeCoverAction";
}

CAIAction *CAITeamTakeCoverAction::CreateNewInstance() {
    return new CAITeamTakeCoverAction;
}

}  // namespace fswth
