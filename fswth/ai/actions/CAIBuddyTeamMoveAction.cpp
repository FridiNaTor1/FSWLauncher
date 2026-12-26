#include "fswth/ai/actions/CAIBuddyTeamMoveAction.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/CAITeamPickupAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/unported.h"

namespace fswth {

// The move that a buddy team makes when it goes to its own formation.
static CAITeamMoveFormationActionSetup BuddyMoveSetup(CAITeam *pTeam, CAIManager::ActionData &kActionData,
        CAIFormation &formation) {
    return CAITeamMoveFormationActionSetup(*pTeam, &kActionData, CAIFormationManager::VEE, false, false, false, nullptr,
            true, false, false, false, &formation, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE,
            false, false);
}

[[maybe_unused]] static const float HUD_TARGET_CURSOR_COSINE_OF_ARC = 0.96f;
[[maybe_unused]] static const float SCOUTINGSHIELDBONUS = 0.25f;
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIBuddyTeamMoveAction::CreateNewInstance, "CAIBuddyTeamMoveAction");
CRC CAIBuddyTeamMoveAction::_TypeName;

bool CAIBuddyTeamMoveAction::Init(CAIBuddyTeamMoveActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    CAITeam *pTeam = GetTeam()->GetRoot();
    CAITeam *pMovers = pTeam->_bSplit ? pTeam->_pBuddyTeams[_Data._ActionData.kBuddyTeam] : pTeam;
    CAITeamMoveFormationActionSetup setup(*pMovers, &_Data._ActionData, _Data._Formation, false, false, false, nullptr,
            true, false, false, true, nullptr, true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false,
            false);
    setup._ExtraFitment = _Data._ExtraFitment;
    setup._bAllowLocalFitment = _Data._bAllowLocalFitment;
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    CAIAction *pMove = actionH.GetPtr();
    if (!pMove)
        return false;
    _TargetFormation = *pMove->GetTargetFormation();
    if (_Data._ActionData.kBuddyTeam >= 0)
        _TargetFormation.ExcludeForTeamSize(pTeam->ComputeBuddyTeamSize(_Data._ActionData.kBuddyTeam));
    if (_Data._ActionData.bLiveForm)
        End(AER_COMPLETED);
    _bScoutingReturn = 0;
    _bBeginScouting = 0;
    _bToCorner = 0;
    _OriginalFOV = 0.0f;
    _pScout = nullptr;
    return true;
}

bool CAIBuddyTeamMoveAction::Begin() {
    CAIAction::Begin();
    CAITeam *pTeam = GetTeam()->GetRoot();
    CAIManager::ActionData &kAD = _Data._ActionData;
    if (!kAD.bWasFullySplit)
        pTeam->_bBuddiesMoved = !_Data._bScout || kAD.kBuddyTeam != -1;
    bool bChoseBuddyTeam = false;
    const bool bMaySplit = !kAD.bWasFullySplit || pTeam->GetBuddyTeamMovePtr();
    if (_Data._bScout && bMaySplit && kAD.kBuddyTeam == -1) {
        kAD.kBuddyTeam = 1;
        bChoseBuddyTeam = true;
    }
    CAITeam *pWorkingTeam = kAD.kBuddyTeam >= 0 ? pTeam->_pBuddyTeams[kAD.kBuddyTeam] : nullptr;
    if (!pTeam->_bSplit) {
        if (pTeam->Split(false)) {
            pWorkingTeam = pTeam->_pBuddyTeams[kAD.kBuddyTeam];
        } else {
            if (!_Data._bScout) {
                End(AER_ABORTED);
                return true;
            }
            pWorkingTeam = pTeam;
            kAD.kBuddyTeam = -1;
        }
    }
    pWorkingTeam->KillActions(true, this, true, false, AER_ABORTED);
    CAISoldier *pScout = nullptr;
    if (_Data._bScout) {
        _pScout = CAITeamPickupAction::ChooseCarrier(pTeam, bChoseBuddyTeam ? -1 : kAD.kBuddyTeam, false);
        if (!_pScout)
            _pScout = pTeam->GetLeader()->_pCore;
        pScout = _pScout->GetAISoldier();
        if (pWorkingTeam != pScout->GetTeam()) {
            kAD.kBuddyTeam = 1 - kAD.kBuddyTeam;
            pWorkingTeam = static_cast<CAIBuddyTeam *>(pWorkingTeam)->_pSiblingTeam;
        }
        // He sees all round him and counts as better covered.
        _OriginalFOV = pScout->_CurFOVDot;
        pScout->_CurFOVDot = -1.5f;
        pScout->_RulesHelper._ShieldBonus = SCOUTINGSHIELDBONUS;
        pScout->_ThreatTracker.Update(0.0f, true, false);
        if (pScout->_ThreatTracker.ChooseThreat()) {
            End(AER_ABORTED);
            return true;
        }
    }
    _TargetFormation.IncludeAll();
    unsigned short kFormationAssignments[5] = {};
    _TargetFormation.Assign(_TargetFormation._Origin, pWorkingTeam->GetLeader()->GetFeetPos(), pWorkingTeam->_Soldiers,
            nullptr, kFormationAssignments, CAIFormation::REFORM_ROLE);
    int i = 0;
    for (auto *n = pWorkingTeam->_Soldiers.GetFirst(); n; n = n->next, i++) {
        if (CAISoldier *pSoldier = n->info->GetAISoldier())
            pSoldier->_FormationPos = kFormationAssignments[i];
    }
    if (_Data._bScout) {
        _TargetFormation.ExcludeAll();
        _TargetFormation._Included[pScout->_FormationPos] = true;
    }
    _StartFormation.SetupFromTeam(pWorkingTeam->FindHandle());
    const ZeroVector3 target = _TargetFormation._Origin;
    ZeroVector3 vDir;
    if (kAD.pEdge)
        vDir = -kAD.pEdge->GetNormal();
    else
        vDir = (target - pWorkingTeam->GetLeader()->GetFeetPos()).GetNormalizeXZ();
    if (_Data._bShootEnRoute) {
        CFireSectorCone kFakeCone;
        kFakeCone._Origin = target;
        kFakeCone._CenterV = vDir;
        kFakeCone._FogV = {0.0f, 0.0f, 0.0f};
        kFakeCone._FogArc = 0.0f;
        kFakeCone._pCore = nullptr;
        kFakeCone._Flags = 0;
        kFakeCone._bActive = 1;
        kFakeCone._bRayOkay = 1;
        kFakeCone._fDotArc = HUD_TARGET_CURSOR_COSINE_OF_ARC;
        CAICellEdge *pCornerEdge = nullptr;
        bool bFlipped = false;
        ZeroVector3 kCorner, kAroundCornerTarget;
        if (CAITeamFireAction::IsCornerFire(nullptr, kFakeCone, false, &pCornerEdge, &bFlipped, &kCorner, nullptr,
                    &kAroundCornerTarget, nullptr, false, nullptr, true, 100.0f, false)) {
            // The place is a corner, so they go straight into firing around it.
            for (auto *n = pWorkingTeam->_Soldiers.GetFirst(); n; n = n->next) {
                CAISoldier *pSoldier = n->info->GetAISoldier();
                if (!pSoldier || (_Data._bScout && pSoldier != pScout))
                    continue;
                const ZeroVector3 firingPos =
                        _TargetFormation._Offsets[pSoldier->_FormationPos] + _TargetFormation._Origin;
                CAISoldierFireActionSetup setup(pSoldier, kAroundCornerTarget, MODE_CORNER,
                        firingPos, !pSoldier->IsLeader(), &bFlipped, 0.0f, &kCorner, true, !pSoldier->IsLeader(), false,
                        false, pCornerEdge, HUD_TARGET_CURSOR_COSINE_OF_ARC, &kAD.MoveFacing, BT_ANY, false, false,
                        false, false, false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false,
                        false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
                setup._bAllowSidestepping = kAD.bHotMove;
                CAIActionHandle fireH =
                        CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
                pSoldier->QueueAction(fireH, AQT_DEFAULT, this, false);
            }
            _bToCorner = 1;
            pWorkingTeam->_MoveActionDepth++;
            pWorkingTeam->SetWeaponsFreeDeep(true);
            return true;
        }
    }
    CAITeamMoveFormationActionSetup setup(*pWorkingTeam, &kAD, CAIFormationManager::VEE, true, false, false, nullptr,
            true, false, false, false, &_TargetFormation, false, nullptr, false, true, false, 0.0f, true, false,
            IDLE_NONE, false, false);
    setup._bStayPseudoSplit = !kAD.bWasFullySplit;
    CAIActionHandle moveH =
            CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    pWorkingTeam->QueueAction(moveH, AQT_DEFAULT, this, false);
    pWorkingTeam->SetWeaponsFreeDeep(true);
    if (!_Data._bShootEnRoute)
        return true;
    for (auto *n = pWorkingTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier || (_Data._bScout && pSoldier != pScout))
            continue;
        // A point as far behind the place as he is before it.
        const ZeroVector3 feet = pSoldier->GetFeetPos();
        const ZeroVector3 kFakeTarget(target.x - feet.x + target.x, target.y + pSoldier->GetWorldPos().y,
                target.z - feet.z + target.z);
        const bool bCover = kAD.pEdge && kAD.pEdge->IsLowerCoverOrWindow() &&
                _TargetFormation._StandardType != CAIFormationManager::VEE;
        const ZeroVector3 firingPos = _TargetFormation._Offsets[pSoldier->_FormationPos] + _TargetFormation._Origin;
        CAISoldierFireActionSetup fireSetup(pSoldier, kFakeTarget,
                bCover ? MODE_COVER : MODE_POINT, firingPos, true,
                nullptr, 0.0f, nullptr, true, false, false, false, kAD.pEdge, pSoldier->_CurFOVDot, &kAD.MoveFacing,
                BT_ANY, false, false, true, false, false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true,
                false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
        fireSetup._bStopWhenDoneMoving = 1;
        CAIActionHandle fireH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &fireSetup);
        pSoldier->QueueAction(fireH, AQT_DEFAULT, nullptr, false);
    }
    return true;
}

bool CAIBuddyTeamMoveAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAITeam *pRoot = GetTeam()->GetRoot();
    const int kBuddyTeam = _Data._ActionData.kBuddyTeam;
    CAITeam *pTeam = kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kBuddyTeam] : pRoot;
    if (_Data._bScout) {
        if (!_bScoutingReturn) {
            if (!_bBeginScouting) {
                // The scout leaves once nobody of his team sees an enemy.
                _bBeginScouting = 1;
                for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
                    CAISoldier *pSoldier = n->info->GetAISoldier();
                    if (pSoldier && pSoldier->_ThreatTracker.ChooseThreat()) {
                        _bBeginScouting = 0;
                        break;
                    }
                }
                if (!_bBeginScouting)
                    return true;
            }
            CAISoldier *pScout = _pScout->GetAISoldier();
            if (!pScout || pScout->IsOut())
                _bScoutingReturn = 1;
            for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
                CAISoldier *pSoldier = n->info->GetAISoldier();
                if (!pSoldier || pSoldier != _pScout->GetAISoldier())
                    continue;
                CAIThreat *pThreat = pSoldier->_ThreatTracker.ChooseThreat();
                if (!pThreat)
                    continue;
                const TCoverage coverage = CRulesManager::Get().GetCoverage(
                        pSoldier, pThreat->_pActor->_pActor, nullptr, false, false);
                if (!pSoldier->_pSoldier->IsMoving() && coverage == COVERAGE_FULL) {
                    End(AER_COMPLETED);
                    return true;
                }
                // Seen from there: he comes back.
                _pScout->GetAISoldier()->SetStopPosture(IDLE_STD, true, true);
                pTeam->KillActions(false, nullptr, false, false, AER_ABORTED);
                CAIManager::ActionData kActionData = _Data._ActionData;
                kActionData.Target = _StartFormation._Origin;
                kActionData.pEdge = nullptr;
                CAITeamMoveFormationActionSetup setup = BuddyMoveSetup(pTeam, kActionData, _StartFormation);
                setup._bStayPseudoSplit = !_Data._ActionData.bWasFullySplit;
                CAIActionHandle kMoveActionH = CAIResourceManager::Get().AllocAction(
                        static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
                pTeam->QueueAction(kMoveActionH, AQT_DEFAULT, this, false);
                _bScoutingReturn = 1;
            }
        }
        if (_bBeginScouting && !_bScoutingReturn) {
            const bool bTimeToRegroup = pRoot->_bSplit || pRoot->_Soldiers.GetCount() < 3;
            bool bMoving = false;
            for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
                CAISoldier *pSoldier = n->info->GetAISoldier();
                if (pSoldier && (pSoldier->_bMoving || pSoldier->PlanningToMove() || pTeam->PlanningToMove())) {
                    bMoving = true;
                    break;
                }
            }
            if (!bMoving && bTimeToRegroup) {
                End(AER_COMPLETED);
                return true;
            }
        }
    }
    if (_Dependencies.GetCount() == 0 && !_Data._bScout) {
        End(AER_COMPLETED);
        return true;
    }
    if (_bToCorner && pTeam->IsFinishedDeep(nullptr, AQT_ANYMOVE) && pTeam->IsFireZoneActiveDeep()) {
        _Dependencies.RemoveAll();
        End(AER_COMPLETED);
    }
    return true;
}

bool CAIBuddyTeamMoveAction::End(TActionEndReason reason) {
    CAITeam *pRoot = GetTeam()->GetRoot();
    if (!pRoot)
        return true;
    CAIManager::ActionData &kAD = _Data._ActionData;
    CAITeam *pTeam = kAD.kBuddyTeam >= 0 ? pRoot->_pBuddyTeams[kAD.kBuddyTeam] : pRoot;
    if (!kAD.bLiveForm) {
        if (_bToCorner)
            pTeam->_MoveActionDepth--;
        if (_Data._bScout && _pScout) {
            if (CAISoldier *pScout = _pScout->GetAISoldier()) {
                pScout->_CurFOVDot = _OriginalFOV;
                pScout->_RulesHelper._ShieldBonus = 1.0f;
            }
            if (!kAD.bWasFullySplit && !pRoot->IsFullySplit()) {
                if (pRoot->_bSplit)
                    pRoot->Regroup();
                pTeam = pRoot;
            }
            if (reason == AER_COMPLETED) {
                pTeam->KillActions(true, this, true, false, AER_ABORTED);
                if (!_bScoutingReturn) {
                    // Everybody follows to where the scout went.
                    _TargetFormation.IncludeAll();
                    CAIManager::ActionData kActionData = kAD;
                    kActionData.Target = _TargetFormation._Origin;
                    kActionData.pEdge = nullptr;
                    CAITeamMoveFormationActionSetup setup = BuddyMoveSetup(pTeam, kActionData, _TargetFormation);
                    CAIActionHandle kMoveActionH = CAIResourceManager::Get().AllocAction(
                            static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
                    pTeam->QueueAction(kMoveActionH, AQT_DEFAULT, nullptr, false);
                }
            }
        }
    }
    CAIAction::End(reason);
    return true;
}

void CAIBuddyTeamMoveActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Formation, _ExtraFitment, _Flags);
}

void CAIBuddyTeamMoveAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    _StartFormation.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pScout);
    LoadSave_Values(pStream, pass, _OriginalFOV, _Flags);
}

CAIFormation *CAIBuddyTeamMoveAction::GetTargetFormation() {
    return &_TargetFormation;
}

CAIBuddyTeamMoveAction *CAIBuddyTeamMoveAction::GetBuddyTeamMovePtr() {
    return this;
}

bool CAIBuddyTeamMoveAction::IsScouting() {
    UNPORTED_RETURN("CAIBuddyTeamMoveAction::IsScouting", bool);  // inlined
}

CAIBuddyTeamMoveActionSetup::CAIBuddyTeamMoveActionSetup() {}

CAIBuddyTeamMoveActionSetup::CAIBuddyTeamMoveActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData,
        CAIFormationManager::TFormationType kFormation, bool bScout, bool bShootEnRoute, float fExtraFitment,
        bool bAllowLocalFitment)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    _Formation = kFormation;
    _ExtraFitment = fExtraFitment;
    _bScout = bScout;
    _bShootEnRoute = bShootEnRoute;
    _bAllowLocalFitment = bAllowLocalFitment;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAIBuddyTeamMoveAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIBuddyTeamMoveAction::GetDebugName() const {
    return "CAIBuddyTeamMoveAction";
}

CAIAction *CAIBuddyTeamMoveAction::CreateNewInstance() {
    return new CAIBuddyTeamMoveAction;
}

CAISoldier *CAIBuddyTeamMoveAction::GetScout() {
    return _pScout ? _pScout->GetAISoldier() : nullptr;
}

}  // namespace fswth
