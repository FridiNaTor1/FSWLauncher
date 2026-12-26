#include "fswth/ai/actions/CAITeamAutoFireAction.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include <cmath>

namespace fswth {

static CAISoldier *SoldierOf(const CCore *pCore) {
    CAIActor *const pActor = pCore ? pCore->_pActor : nullptr;
    return pActor ? pActor->GetSoldierPtr() : nullptr;
}

static void SetSector(CFireSectorCone (&kCones)[5], const CAISoldier *pSoldier, const ZeroVector3 &vOrigin, const ZeroVector3 &vDir,
        float fDotArc) {
    CFireSectorCone &kCone = kCones[pSoldier->_FormationPos];
    kCone._bActive = 1;
    kCone._Origin = vOrigin;
    kCone._CenterV = vDir;
    kCone._fDotArc = fDotArc;
    kCone._pCore = pSoldier->_pCore;
}

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamAutoFireAction::CreateNewInstance, "CAITeamAutoFireAction");
CRC CAITeamAutoFireAction::_TypeName;

bool CAITeamAutoFireAction::Init(CAITeamAutoFireActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    GetTeam()->SetSelfPreservationLockoutDeep(true);
    return true;
}

bool CAITeamAutoFireAction::Begin() {
    CAIAction::Begin();
    CAITeam *const pTeam = GetTeam();
    if (pTeam->IsOut()) {
        End(AER_COMPLETED);
        return true;
    }
    CAIFormation kTargetFormation;
    if (_Data._bFromPoint && !CAIFormationManager::Get().ComputeFormation(&_Data._ActionData, pTeam, kTargetFormation)) {
        End(AER_COMPLETED);
        return true;
    }
    CFireSectorCone kCones[5];
    if (!SoldierOf(pTeam->_pLeaderAI)) {
        End(AER_COMPLETED);
        return true;
    }
    const bool bInVehicle = pTeam->GetLeader()->_pVehicle != nullptr;
    bool bCorner = false, bDownrange = false, bPickup = false;
    int iNumDownRange = 4;
    MFireOrderSoldierInfo &kInfo = _Data._SoldierInfo[0];
    switch (_Data._eSectors) {
    case MFireOrder::SECTORS_USAGE_DOWNRANGE:
    case MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO:
    case MFireOrder::SECTORS_USAGE_DOWNRANGE_ONE: {
        if (_Data._eSectors == MFireOrder::SECTORS_USAGE_DOWNRANGE_ONE)
            iNumDownRange = 1;
        else if (_Data._eSectors == MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO)
            iNumDownRange = 2;
        bDownrange = true;
        ZeroList<CCore *> kDownRange, kDefensive;
        ZeroVector3 vCornerTarget, vCornerOrigin;
        bool bReady = pTeam->ChooseDownrange(kInfo._Direction, kInfo._Origin, _Data._bFromPoint ? &kTargetFormation : nullptr,
                iNumDownRange, kDownRange, kDefensive, &bCorner, &vCornerTarget, &vCornerOrigin);
        if (!bReady && bInVehicle) {
            kDownRange.Append(pTeam->GetLeader()->_pCore);
            bReady = true;
        }
        if (bReady && !bCorner) {
            bReady = pTeam->KillActions(true, nullptr, _Data._bFromPoint, false, AER_ABORTED);
        } else if (bReady) {
            bReady = _Data._bWasSplit || pTeam != pTeam->GetRoot()->_pBuddyTeams[1];
            for (auto *n = bReady ? kDownRange.GetFirst() : nullptr; n; n = n->next) {
                CAISoldier *const pSoldier = n->info->GetAISoldier();
                if (pSoldier && !pSoldier->IsOut())
                    pSoldier->KillActions(true, nullptr, _Data._bFromPoint, false, AER_ABORTED);
            }
        }
        if (!bReady) {
            kDefensive.RemoveAll();
            kDownRange.RemoveAll();
            End(AER_COMPLETED);
            return true;
        }
        for (auto *n = kDownRange.GetFirst(); n; n = n->next) {
            CAISoldier *const pSoldier = SoldierOf(n->info);
            const ZeroVector3 &vOffset = kTargetFormation._Offsets[pSoldier->_FormationPos];
            // Outside nobody fires at the ground
            ZeroVector3 vDir = kInfo._Direction;
            if ((!pSoldier->_pCell || !pSoldier->_pCell->IsIndoor()) && !(vDir.y > 0.0f))
                vDir.y = 0.0f;
            ZeroVector3 vPos = pSoldier->GetEyePos(false, false);
            if (_Data._bFromPoint) {
                vPos.x = kTargetFormation._Origin.x + vOffset.x;
                vPos.z = vOffset.z + kTargetFormation._Origin.z;
            }
            if (iNumDownRange > 2 && bCorner)
                vPos = vCornerOrigin;
            SetSector(kCones, pSoldier, vPos, vDir, _Data._bHotMove ? CRulesManager::Get().FIRING_SECTORDOT : kInfo._CosineOfArc);
        }
        for (auto *n = kDefensive.GetFirst(); n; n = n->next) {
            CFireSectorCone &kCone = kCones[SoldierOf(n->info)->_FormationPos];
            kCone._bActive = 0;
            kCone._pCore = nullptr;
        }
        pTeam->SetWeaponsFreeDeep(true);
        pTeam->SetSelfPreservationDeep(true);
        kDefensive.RemoveAll();
        kDownRange.RemoveAll();
        break;
    }
    case MFireOrder::SECTORS_USAGE_FIRE_SECTOR_ALL:
    case MFireOrder::SECTORS_USAGE_FIRE_SECTOR_TWO:
    case MFireOrder::SECTORS_USAGE_FIRE_SECTOR_ONE: {
        CAISoldier *const pShooter = kInfo._pCore->GetAISoldier();
        ZeroList<CCore *> kShooters;
        const auto AddTeam = [&] {
            for (auto *n = pShooter->GetTeam()->_Soldiers.GetFirst(); n; n = n->next)
                if (n->info->GetAISoldier())
                    kShooters.Append(n->info);
        };
        if (_Data._eSectors == MFireOrder::SECTORS_USAGE_FIRE_SECTOR_ONE) {
            kShooters.Append(pShooter->_pCore);
        } else if (_Data._eSectors == MFireOrder::SECTORS_USAGE_FIRE_SECTOR_ALL) {
            AddTeam();
        } else if (pTeam->_bSplit || pTeam->Split(false)) {
            // Split up only to know who belongs to the shooter's half
            AddTeam();
            pTeam->Regroup();
        }
        for (auto *n = kShooters.GetFirst(); n; n = n->next) {
            bPickup = true;
            CAISoldier *const pSoldier = SoldierOf(n->info);
            pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
            SetSector(kCones, pSoldier, pSoldier->GetWorldPos(), kInfo._Direction, kInfo._CosineOfArc);
        }
        kShooters.RemoveAll();
        break;
    }
    case MFireOrder::SECTORS_USAGE_PICK_UP: {
        CAISoldier *const pSoldier = ChoosePickupShooter(kInfo._Origin, kInfo._Direction);
        if (!pSoldier) {
            End(AER_COMPLETED);
            return true;
        }
        bPickup = true;
        pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
        SetSector(kCones, pSoldier, pSoldier->GetWorldPos(), kInfo._Direction, kInfo._CosineOfArc);
        break;
    }
    case MFireOrder::SECTORS_USAGE_ALL:
        for (const MFireOrderSoldierInfo &kEach : _Data._SoldierInfo)
            if (CAISoldier *const pSoldier = kEach._pCore ? kEach._pCore->GetAISoldier() : nullptr)
                SetSector(kCones, pSoldier, pSoldier->GetWorldPos(), kEach._Direction, kEach._CosineOfArc);
        break;
    default:
        break;
    }

    const bool bSuppress = _Data._eFireType == MFireOrder::SUPPRESS_FIRE_MFTYP;
    CAITeamFireActionSetup setup(*pTeam, &_Data._ActionData, bSuppress, kCones, true, _Data._bFromPoint ? &_Data._FromPoint : nullptr,
            nullptr, _Data._bFromPoint ? &kTargetFormation : nullptr, true, false, false, false, false, nullptr, BT_ANY, true,
            false, false, false, true, false, false, nullptr, false, true);
    setup._bAllowCorners = setup._bAllowCovers = !bDownrange || iNumDownRange < 3;
    setup._bAutoDefenders = !bInVehicle && !bCorner && _Data._bAutoDefenders && bDownrange && iNumDownRange > 1;
    setup._bAllowClearOuts = (bPickup && !bInVehicle) || (_Data._bFromPoint && bCorner);
    setup._bTerminateQuietly = bPickup;
    setup._bIndividualLOS = bPickup;
    setup._bSetupOnly = 0;
    setup._bForceFailureDir = _Data._bFromPoint;
    setup._bAllowGetLOSMovement = 0;
    setup._bHoldFire = !_Data._bHotMove;
    CAICell *const pCell = SoldierOf(pTeam->_pLeaderAI)->_pCell;
    setup._bSuppression = bSuppress && pCell && !pCell->IsIndoor();
    setup._pPriorityTarget = _Data._pPriorityTarget;
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAITeamFireAction *>(nullptr), &setup);
    pTeam->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    End(AER_COMPLETED);
    return true;
}

bool CAITeamAutoFireAction::Process(float dt) {
    return CAIAction::Process(dt);
}

bool CAITeamAutoFireAction::End(TActionEndReason kReason) {
    if (CAITeam *const pTeam = GetTeam()) {
        pTeam->SetSelfPreservationLockoutDeep(false);
        CAIAction::End(kReason);
    }
    return true;
}

CAISoldier *CAITeamAutoFireAction::ChoosePickupShooter(const ZeroVector3 &vOrigin, const ZeroVector3 &vDir) {
    bool bSuccess;
    const ZeroVector3 vTarget = CAITeamFireAction::GenerateTargetPointFromRay(vOrigin, vDir, &bSuccess, true, false, 100.0f);
    if (!bSuccess)
        return nullptr;
    CAISoldier *pBest = nullptr;
    float closestD = 1e36f;
    for (auto *n = GetTeam()->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (!pSoldier || (pSoldier->IsBusy() && !pSoldier->GetSelfPreservationPtr()))
            continue;
        const ZeroVector3 v = pSoldier->GetWorldPos() - vTarget;
        const float d = std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x);
        if (d < closestD) {
            pBest = pSoldier;
            closestD = d;
        }
    }
    return pBest;
}

void CAITeamAutoFireActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _pPriorityTarget = nullptr;
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        for (const MFireOrderSoldierInfo &kInfo : _SoldierInfo)
            CLoadSave::SavePtr(pStream, kInfo._pCore);
        break;
    case LSP_LINK_LOAD:
        for (MFireOrderSoldierInfo &kInfo : _SoldierInfo)
            kInfo._pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    default:
        LoadSave_Values(pStream, pass, _eFireType, _eSectors);
        for (MFireOrderSoldierInfo &kInfo : _SoldierInfo)
            LoadSave_Values(pStream, pass, kInfo._Origin, kInfo._Direction, kInfo._CosineOfArc);
        LoadSave_Values(pStream, pass, _FromPoint, _Flags);
        break;
    }
}

void CAITeamAutoFireAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

CAITeamAutoFireActionSetup::CAITeamAutoFireActionSetup() {}

CAITeamAutoFireActionSetup::CAITeamAutoFireActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData,
        MFireOrder::TFireType eFireType, MFireOrder::SectorsUsage eSectors, CAIActor *pPriorityTarget,
        MFireOrderSoldierInfo *pSoldierInfo, bool bAutoDefenders, ZeroVector3 *pFromPoint, bool bHotMove,
        bool bWasSplit)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    _eFireType = eFireType;
    _eSectors = eSectors;
    _pPriorityTarget = pPriorityTarget;
    for (int i = 0; i < 5; i++)
        _SoldierInfo[i] = pSoldierInfo[i];
    _Flags = 0;
    _bAutoDefenders = bAutoDefenders;
    _bHotMove = bHotMove;
    _bWasSplit = bWasSplit;
    if (pFromPoint) {
        _bFromPoint = 1;
        _FromPoint = *pFromPoint;
    }
}

CRC CAITeamAutoFireAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamAutoFireAction::GetDebugName() const {
    return "CAITeamAutoFireAction";
}

CAIAction *CAITeamAutoFireAction::CreateNewInstance() {
    return new CAITeamAutoFireAction;
}

}  // namespace fswth
