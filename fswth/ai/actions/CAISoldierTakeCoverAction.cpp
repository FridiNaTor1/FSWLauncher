#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"

#include <cmath>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierTakeCoverAction::CreateNewInstance, "CAISoldierTakeCoverAction");
CRC CAISoldierTakeCoverAction::_TypeName;

bool CAISoldierTakeCoverAction::Init(CAISoldierTakeCoverActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAISoldier *const pSoldier = GetSoldier();
    _pCoverEdge = nullptr;
    _bNeedProne = false;
    _bGoneProne = false;
    _bNeedToMove = true;
    _bFoundCover = true;
    _bMoveStarted = false;
    _bHighCover = false;
    if (pSoldier->GetWeapon() && pSoldier->GetWeapon()->IsMounted())
        _Data._bProneAllowed = false;
    const ZeroVector3 center = _Data._bUseNearPos ? _Data._NearPos : pSoldier->GetWorldPos();
    _StartDelay = 0.0f;
    if (!_Data._bUseImaginaryThreat && !pSoldier->_ThreatTracker.ChooseThreat())
        _Data._bProneOnly = true;
    CCoverZone *pZone = nullptr;
    const TCoverage kCoverage = _Data._bUseImaginaryThreat
            ? CRulesManager::Get().GetCoverageByPos(pSoldier->GetWorldPos(), _Data._ImaginaryThreat, pSoldier, &pZone,
                      false, false)
            : CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, &pZone, false);
    bool bHaveCover = kCoverage >= COVERAGE_PARTIAL;
    if (bHaveCover && pZone)
        _pCoverEdge = pZone->GetEdge(pSoldier->GetWorldPos());
    ZeroVector3 worldPos = pSoldier->GetWorldPos();
    const bool bGoodPosition = !_Data._bFiringPosition ||
            (_Data._bUseImaginaryThreat && _pCoverEdge &&
                    IsFiringPosition(worldPos, _Data._ImaginaryThreat, _pCoverEdge));
    if (_Data._iCustomSearchFlags && _Data._pCore && _Data._pCore->GetGroupMemberScript())
        bHaveCover = _Data._pCore->GetGroupMemberScript()->CheckCoverPosition(pSoldier->GetWorldPos(),
                _Data._iCustomSearchFlags);
    if (bHaveCover && bGoodPosition && _Data._SearchType == SEARCH_NEUTRAL &&
            _Data._SearchShape.PointIn(center, worldPos) && _Data._MinRadius == 0.0f) {
        _CoverPos = pSoldier->GetFeetPos();
        _bNeedToMove = false;
        if (pSoldier->IsPlayable())
            pSoldier->_bAllowSelfPreservation = true;
    } else {
        const bool bFound = !_Data._bProneOnly &&
                FindCover(_Data._bUseNearPos ? &_Data._NearPos : nullptr,
                        _Data._TakenList.GetCount() ? &_Data._TakenList : nullptr, _Data._bFindCoverOnly,
                        _Data._bFiringPosition, _Data._bUseImaginaryThreat ? &_Data._ImaginaryThreat : nullptr);
        if (!bFound) {
            _CoverPos = _Data._bUseFailurePos ? _Data._FailurePos
                    : _Data._bUseNearPos      ? _Data._NearPos
                                              : pSoldier->GetFeetPos();
            _bFoundCover = false;
            if (_Data._bProneAllowed) {
                pSoldier->_ThreatTracker.ChooseThreat();
                _bFoundCover = true;
            }
            _bNeedToMove = _Data._bUseNearPos || _Data._bUseFailurePos;
            if (_Data._bFiringPosition && _Data._bUseImaginaryThreat &&
                    !pSoldier->HaveSafeShotAt(_Data._ImaginaryThreat, nullptr, false, nullptr)) {
                _bFoundCover = false;
                return _bFoundCover;
            }
        }
        if (_Data._bFindCoverOnly) {
            End(AER_COMPLETED);
            return _bFoundCover;
        }
    }
    _vFinalDir = _Data._bUseFailureDir ? _Data._FailureDir : pSoldier->GetStopFacing();
    CAIThreat *const pThreat = pSoldier->_ThreatTracker.ChooseThreat();
    if (_Data._bUseImaginaryThreat)
        _vFinalDir = (_Data._ImaginaryThreat - _CoverPos).GetNormalizeXZ();
    else if (pThreat)
        _vFinalDir = (pThreat->_Pos - _CoverPos).GetNormalizeXZ();
    if (_pCoverEdge && !_pCoverEdge->IsLowerCoverOrWindow())
        _bHighCover = true;
    return _bFoundCover;
}

bool CAISoldierTakeCoverAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    if (!_bFoundCover) {
        End(AER_COMPLETED);
        return true;
    }
    CAISoldier *const pSoldier = GetSoldier();
    if (_StartDelay > 0.0f) {
        _StartDelay -= dt;
        if (_StartDelay >= 0.0f)
            return true;
        _StartDelay = 0.0f;
    }
    if (!_bNeedToMove) {
        pSoldier->SetStopFacing(_vFinalDir);
    } else if (!_bMoveStarted) {
        TIdlePosture FinalPosture = IDLE_KNL_SIGHT;
        if (pSoldier->_pSoldier->GetCivilian())
            FinalPosture = IDLE_KNL;
        else if (_bHighCover && _Data._bStandIfPossible)
            FinalPosture = IDLE_STD_SIGHT;
        CAISoldierPathActionSetup setup(*pSoldier, _CoverPos, _vFinalDir, MOVE_RUN, FinalPosture, false, nullptr,
                nullptr, false, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr),
                &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
        _bMoveStarted = true;
    } else if (pSoldier->_pCore->GetGroupMemberScript() &&
            pSoldier->_pCore->GetGroupMemberScript()->_eController == CEntityScript::CONTROLLER_HUMAN &&
            CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, false) != COVERAGE_NONE) {
        const ZeroVector3 vCur = pSoldier->GetFeetPos();
        CAICell *const pCell = CAICellmap::Get().GetCell(vCur, nullptr, 2.0f);
        if (pCell &&
                CAICellmap::Get().LineCellCollides(pCell, &vCur, &_CoverPos, nullptr, nullptr, nullptr, false, nullptr,
                        nullptr, nullptr, false) &&
                !CAISoldier::CloseToPoint(vCur, _CoverPos, 5.0f)) {
            pSoldier->KillActions(false, nullptr, false, true, AER_ABORTED);
            End(AER_COMPLETED);
        }
    }
    if (!_Dependencies.GetCount())
        End(AER_COMPLETED);
    return true;
}

float CAISoldierTakeCoverAction::EvaluateCover(ZeroVector3 &soldierPos, CAICellEdge *pEdge, ZeroVector3 &threatP,
        TCoverType RequiredType, TSearchType SearchType, ZeroVector3 *pNearPos) {
    if (!pEdge->IsCover() || (pEdge->GetParentCell(nullptr)->_Flags & AICell::CUBBYSPAWN))
        return 0.0f;
    if (pEdge->GetParentCell(nullptr)->IsDynamic()) {
        ZeroObject *const pObject = static_cast<CAIDynamicCell *>(pEdge->GetParentCell(nullptr))->_pObject;
        if (pObject && pObject->GetTypeID() == CRC("CAnimGate"))
            return 0.0f;
    }
    if (SearchType != SEARCH_NEUTRAL &&
            CRulesManager::Get().GetCoverageByPos(soldierPos, threatP, nullptr, nullptr, false, false) >=
                    COVERAGE_FULL) {
        CAICellEdge *pCurEdge = nullptr;
        if (CAICellmap::Get().GetEdgeDataNearPoint(soldierPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                    &pCurEdge, nullptr, nullptr, nullptr) &&
                pCurEdge && pEdge->GetParentCell(nullptr) == pCurEdge->GetParentCell(nullptr))
            return 0.0f;
    }
    if (RequiredType == COVER_HIGH && pEdge->IsLowerCoverOrWindow())
        return 0.0f;
    if (RequiredType == COVER_LOW && !pEdge->IsLowerCoverOrWindow())
        return 0.0f;
    const ZeroVector3 threatV = (threatP - pEdge->_v1).GetNormalize();
    const ZeroVector3 normal = pEdge->GetNormal();
    if (normal.y * threatV.y + normal.z * threatV.z + normal.x * threatV.x > 0.0f)
        return 0.0f;
    const ZeroVector3 &from = pNearPos ? *pNearPos : soldierPos;
    const float d1 = (pEdge->_v1 - from).GetLengthSq(), d2 = (pEdge->_v2 - from).GetLengthSq();
    return d2 > d1 ? d1 : d2;
}

bool CAISoldierTakeCoverAction::CoverPosAvailable(ZeroVector3 &pos, ZeroList<ZeroVector3> *pTakenList) {
    CAISoldier *const pSoldier = GetSoldier();
    const float fSpacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING - 0.1f;
    if (pTakenList) {
        for (auto *n = pTakenList->GetFirst(); n; n = n->next)
            if (CAISoldier::CloseToPoint(pos, n->info, fSpacing))
                return false;
        return true;
    }
    if (!pSoldier->GetSquad())
        return true;
    ZeroList<ZeroVector3> kTakenList;
    pSoldier->GetSquad()->GetDestinationList(kTakenList);
    for (auto *n = kTakenList.GetFirst(); n; n = n->next)
        if (CAISoldier::CloseToPoint(pos, n->info, fSpacing))
            return false;
    return true;
}

bool CAISoldierTakeCoverAction::AnyoneCloseTo(const ZeroVector3 &point, CAISoldier *pSkip, float distance) {
    for (auto *n = CSpawnManager::Get()._aiActorList.GetFirst(); n; n = n->next) {
        CAISoldier *const pOther = n->info->GetSoldierPtr();
        if (pOther && !pOther->IsOut() && pOther != pSkip && pOther->IsHostileTo(*GetSoldier()) &&
                CAISoldier::CloseToPoint(pOther->GetFeetPos(), point, distance))
            return true;
    }
    return false;
}

bool CAISoldierTakeCoverAction::IsFiringPosition(ZeroVector3 &pos, ZeroVector3 &target, CAICellEdge *pEdge) {
    CAISoldier *const pSoldier = GetSoldier();
    ZeroVector3 checkPos = pos;
    if (!pEdge->IsLowerCoverOrWindow()) {
        const float dx = pos.x - pEdge->_v2.x, dz = pos.z - pEdge->_v2.z;
        const bool bHiV = (dx > 0.0f ? dx : 0.0f - dx) <= 0.8f && (dz > 0.0f ? dz : 0.0f - dz) <= 0.8f;
        if (!bHiV && Distance(pos, pEdge->_v1) > 0.8f)
            return false;
        const ZeroVector3 toTarget = (target - pos).GetNormalize(), normal = pEdge->GetNormal();
        if (normal.y * toTarget.y + normal.z * toTarget.z + normal.x * toTarget.x >
                CAITuning::Get().CORNERFIRE_THRESHDOT)
            return false;
        CAICellmap::TPosCode posCode = CAICellmap::POS_NOORDER;
        CAICellmap::Get().GetEdgeDataNearPoint(pos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                &posCode, nullptr, nullptr);
        if (posCode != CAICellmap::POS_CORNER)
            return false;
        checkPos = CAISoldierFireAction::ComputeHighVisibilityCornerPos(bHiV ? pEdge->_v2 : pEdge->_v1, pEdge);
    }
    return pSoldier->HaveSafeShotAt(target, &checkPos, false, nullptr);
}

bool CAISoldierTakeCoverAction::CoverPosIsSafe(const ZeroVector3 &kPos) {
    CAISoldier *const pSoldier = GetSoldier();
    ZeroList<CCore *> threats;
    CAIManager::Get().GetHumanTargetList(threats);
    CAIManager::Get().GetVehicleTargetList(threats);
    for (auto *n = threats.GetFirst(); n; n = n->next) {
        CAIActor *const pActor = n->info->_pActor;
        if (pActor && pActor->_bActive && !pActor->IsOut() && pActor->IsHostileTo(*pSoldier) &&
                CRulesManager::Get().GetCoverageByPos(kPos, pActor->GetFeetPos(), pSoldier, nullptr, true, false) <
                        COVERAGE_FULL)
            return false;
    }
    return true;
}

bool CAISoldierTakeCoverAction::FindCoverPos(CAICellEdge *pEdge, CAIThreat *pThreat,
        ZeroList<ZeroVector3> *pTakenList, ZeroVector3 *pCenter, bool bFiringPosition,
        ZeroVector3 *pImaginaryThreat, ZeroVector3 &outP) {
    CAISoldier *const pSoldier = GetSoldier();
    const ZeroVector3 pos = pSoldier->GetWorldPos();
    const float fSpacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    ZeroVector3 eV = (pEdge->_v2 - pEdge->_v1).GetNormalize() * fSpacing;
    ZeroVector3 hn = pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    ZeroVector3 target = pImaginaryThreat ? *pImaginaryThreat : pThreat->_LastKnownPos;
    const ZeroVector3 *pStart = &pEdge->_v1;
    const ZeroVector3 to1 = pEdge->_v1 - pos, to2 = pEdge->_v2 - pos;
    if ((to2.x * to2.x + to2.z * to2.z) + to2.y * to2.y <= (to1.x * to1.x + to1.z * to1.z) + to1.y * to1.y) {
        eV = -eV;
        pStart = &pEdge->_v2;
    }
    CAITeam *const pTeam = pSoldier->GetTeam();
    const int iMaxRows = pTeam && pTeam->GetSoldierCount(false) == 1 ? 1 : 2;
    for (int row = 0; row < iMaxRows; row++) {
        const float extraEndMargin = !pSoldier->GetTeam() && pEdge->IsLowerCover() ? 0.9f : 0.0f;
        ZeroVector3 start = *pStart + eV * 0.5f + hn + eV * extraEndMargin;
        float dLeft = pEdge->GetLength() - fSpacing * 0.5f - extraEndMargin;
        for (; dLeft > 0.0f; start += eV, dLeft -= fSpacing) {
            if (!_Data._SearchShape.PointIn(*pCenter, start))
                continue;
            if (_Data._MinRadius != 0.0f) {
                if ((start - pos).GetLength() < _Data._MinRadius)
                    continue;
                bool bTooClose = false;
                for (auto *n = pSoldier->_ThreatTracker._Threats.GetFirst(); n && !bTooClose; n = n->next)
                    bTooClose = !n->info._bLostAndGone && !n->info._bCuriosity &&
                            (start - n->info._LastKnownPos).GetLength() < _Data._MinRadius;
                if (bTooClose)
                    continue;
            }
            if (bFiringPosition) {
                if (!IsFiringPosition(start, target, pEdge))
                    continue;
                if (!pEdge->IsLowerCoverOrWindow() && AnyoneCloseTo(*pStart, pSoldier, 1.0f))
                    continue;
            }
            const ZeroVector3 toThreat = target - pos, fromThreat = start - target;
            const ZeroVector3 kToCover = (start - pos).GetNormalize(), kToThreat = toThreat.GetNormalize(),
                              kThreatToCover = fromThreat.GetNormalize();
            const ZeroVector3 dir = _Data._SearchShape.GetDir();
            const float kForwardDot = dir.x * kToCover.x + dir.z * kToCover.z + dir.y * kToCover.y;
            const float kThreatToCoverDot = (0.0f - kToThreat.x) * kThreatToCover.x +
                    (0.0f - kToThreat.z) * kThreatToCover.z + (0.0f - kToThreat.y) * kThreatToCover.y;
            const float fThreatSq = (toThreat.x * toThreat.x + toThreat.z * toThreat.z) + toThreat.y * toThreat.y;
            const float fCoverSq =
                    (fromThreat.x * fromThreat.x + fromThreat.z * fromThreat.z) + fromThreat.y * fromThreat.y;
            const bool bBox = _Data._SearchShape._ShapeType == CAITakeCoverSearchShape::SHAPE_OBB;
            bool bWrongWay = false;
            switch (_Data._SearchType) {
            case SEARCH_RETREAT:
                bWrongWay = fThreatSq >= fCoverSq - 4.0f || kThreatToCoverDot < 0.0f;
                break;
            case SEARCH_ADVANCE:
            case SEARCH_FLANK:
                bWrongWay = fCoverSq + 4.0f >= fThreatSq || kThreatToCoverDot < 0.0f;
                break;
            case SEARCH_FORWARD:
                bWrongWay = bBox && kForwardDot < 0.0f;
                break;
            case SEARCH_BACKWARD:
                bWrongWay = bBox && kForwardDot > 0.0f;
                break;
            default:
                break;
            }
            if (bWrongWay)
                continue;
            if (_Data._iCustomSearchFlags && _Data._pCore && _Data._pCore->GetGroupMemberScript() &&
                    !_Data._pCore->GetGroupMemberScript()->CheckCoverPosition(start, _Data._iCustomSearchFlags))
                continue;
            if (_Data._bStaySafeFromAllThreats && !CoverPosIsSafe(start))
                continue;
            if (CAISoldier::CloseToPoint(start, target, CRulesManager::Get().RANGE_LDR * 1.1f) ||
                    !CoverPosAvailable(start, pTakenList) ||
                    CRulesManager::Get().GetCoverageByPos(start, target, pSoldier, nullptr, false, false) <
                            COVERAGE_PARTIAL)
                continue;
            bool bExposed = false;
            for (auto *n = pSoldier->_ThreatTracker._Threats.GetFirst(); n && !bExposed; n = n->next)
                bExposed = !n->info._bCuriosity && n->info._Rating > 0.0f && !n->info._bLostAndGone &&
                        CRulesManager::Get().GetCoverageByPos(start, n->info._LastKnownPos, pSoldier, nullptr, false,
                                false) < COVERAGE_PARTIAL;
            if (bExposed)
                continue;
            outP = start;
            return true;
        }
        hn = pEdge->GetNormal() * fSpacing + hn;
    }
    return false;
}

bool CAISoldierTakeCoverAction::FindCover(ZeroVector3 *pNearPos, ZeroList<ZeroVector3> *pTakenList,
        bool bForceThreatCheck, bool bFiringPosition, ZeroVector3 *pImaginaryThreat) {
    CAISoldier *const pSoldier = GetSoldier();
    if (bForceThreatCheck)
        pSoldier->_ThreatTracker.Update(0.0f, true, false);
    const auto Usable = [](const CAIThreat *p) { return p && p->_Radius == 0.0f && !p->_bTargetLost; };
    CAIThreat *pThreat = nullptr;
    ZeroVector3 threatP;
    if (pImaginaryThreat) {
        threatP = *pImaginaryThreat;
    } else {
        pThreat = pSoldier->_ThreatTracker.ChooseThreat();
        if (!Usable(pThreat)) {
            pThreat = nullptr;
            CAITeam *const pTeam = pSoldier->GetTeam();
            for (auto *n = pTeam ? pTeam->_Soldiers.GetFirst() : nullptr; n && !pThreat; n = n->next) {
                CAISoldier *const pOther = n->info->GetAISoldier();
                if (!pOther || pOther->IsOut() || pOther == pSoldier)
                    continue;
                CAIThreat *const pTheirs = pOther->_ThreatTracker.ChooseThreat();
                if (Usable(pTheirs))
                    pThreat = pTheirs;
            }
            if (!pThreat)
                return false;
        }
        threatP = pThreat->_LastKnownPos;
    }
    ZeroVector3 centerPos = pNearPos ? *pNearPos : pSoldier->GetWorldPos();
    ZeroList<CAICellEdge *> edgeList, sortedList;
    if (!_Data._SearchShape.CellmapIntersect(centerPos, edgeList))
        return false;
    for (auto *n = edgeList.GetFirst(); n; n = n->next) {
        CAICellEdge *const pEdge = n->info;
        if (pSoldier->_pCell && pEdge->IsIndoor() != pSoldier->_pCell->IsIndoor())
            continue;
        ZeroVector3 pos = pSoldier->GetWorldPos();
        const float fRating = EvaluateCover(pos, pEdge, threatP, _Data._DesiredType, _Data._SearchType,
                _Data._SearchType == SEARCH_CLOSEST && _Data._bUseNearPos ? &_Data._NearPos : nullptr);
        if (fRating != 0.0f) {
            pEdge->_Rating = fRating;
            sortedList.InsertSortedPtr(pEdge);
        }
    }
    for (auto *n = sortedList.GetFirst(); n; n = n->next) {
        ZeroVector3 coverPos;
        if (!FindCoverPos(n->info, pThreat, pTakenList, &centerPos, bFiringPosition, pImaginaryThreat, coverPos))
            continue;
        _CoverPos = coverPos;
        _pCoverEdge = n->info;
        return true;
    }
    return false;
}

CAITakeCoverSearchShape::CAITakeCoverSearchShape() {}

CAITakeCoverSearchShape::CAITakeCoverSearchShape(float kRadius) {
    _ShapeType = SHAPE_CIRCLE;
    _kRadius = kRadius;
}

CAITakeCoverSearchShape::CAITakeCoverSearchShape(const ZeroOBB &kOBB) {
    _ShapeType = SHAPE_OBB;
    _kRadius = 0.0f;
    _kOBB = kOBB;
}

CAITakeCoverSearchShape::CAITakeCoverSearchShape(const ZeroVector3 &kDir, float kWidth) {
    _ShapeType = SHAPE_OBB;
    _kRadius = 0.0f;
    const float fAngle = 0.0f - Zero_atan2(kDir.z, kDir.x);
    const float fTurns = static_cast<float>(std::floor(fAngle * 0.15915494f));
    _kOBB = ZeroOBB(ZeroQuaternion(ZeroVector3(0.0f, 1.0f, 0.0f), fAngle - fTurns * 6.2831855f), ZeroVector3(),
            ZeroVector3(400.0f, 3.0f, kWidth));
}

bool CAITakeCoverSearchShape::CellmapIntersect(const ZeroVector3 &kCenter, ZeroList<CAICellEdge *> &outList) {
    if (_ShapeType == SHAPE_CIRCLE)
        return CAICellmap::Get().IntersectCircle(kCenter, _kRadius, outList, nullptr);
    if (_ShapeType != SHAPE_OBB)
        return false;
    _kOBB.posit___ = ZeroVector4(kCenter, 1.0f);
    return CAICellmap::Get().IntersectOBBAccurate(_kOBB, outList);
}

bool CAITakeCoverSearchShape::PointIn(const ZeroVector3 &kCenter, const ZeroVector3 &kPoint) {
    if (_ShapeType == SHAPE_CIRCLE)
        return CAISoldier::CloseToPoint(kCenter, kPoint, _kRadius);
    if (_ShapeType != SHAPE_OBB)
        return false;
    _kOBB.posit___ = ZeroVector4(kCenter, 1.0f);
    return _kOBB.PointInBox(kPoint);
}

ZeroVector3 CAITakeCoverSearchShape::GetDir() {
    if (_ShapeType == SHAPE_OBB)
        return ZeroVector3(_kOBB.front___.x, _kOBB.front___.y, _kOBB.front___.z);
    return ZeroVector3();
}

void CAITakeCoverSearchShape::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_Values(pStream, pass, _ShapeType, _kRadius, _kOBB, _kOBB.size);
}

void CAISoldierTakeCoverActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_VectorList(_TakenList, pStream, pass);
    _SearchShape.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _DesiredType, _NearPos, _FailurePos, _FailureDir, _ImaginaryThreat, _SearchType,
            _MinRadius, _Flags, _iCustomSearchFlags);
}

void CAISoldierTakeCoverAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _vFinalDir, _CoverPos, _pCoverEdge, _StartDelay, _Flags);
}

CAITakeCoverSearchShape::CAITakeCoverSearchShape(const CAITakeCoverSearchShape &__that) {
    *this = __that;
}

CAITakeCoverSearchShape::TShape CAITakeCoverSearchShape::GetType() {
    return _ShapeType;  // inlined
}

ZeroVector3 &CAISoldierTakeCoverAction::GetCoverPos() {
    return _CoverPos;  // inlined
}

CAICellEdge *CAISoldierTakeCoverAction::GetCoverEdge() {
    return _pCoverEdge;  // inlined
}

bool CAISoldierTakeCoverAction::FoundCover() {
    return _bFoundCover;  // inlined
}

TAIActionQueueType CAISoldierTakeCoverAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierTakeCoverActionSetup::CAISoldierTakeCoverActionSetup() {}

CAISoldierTakeCoverActionSetup::CAISoldierTakeCoverActionSetup(CAISoldier *pSoldier,
        const CAITakeCoverSearchShape &kSearchShape, bool bFindCoverOnly, ZeroVector3 *pNearPos,
        ZeroList<ZeroVector3> *pTakenList, TCoverType DesiredType, bool bProneOnly, bool bStandIfPossible,
        bool bProneAllowed, ZeroVector3 *pFailurePos, ZeroVector3 *pFailureDir, bool bFallback,
        bool bFiringPosition, ZeroVector3 *pImaginaryThreat, TSearchType kSearchType, bool bStaySafeFromAllThreats,
        float kMinRadius, int iCustomSearchFlags)
    : CAIActionSetup(pSoldier) {
    _DesiredType = DesiredType;
    _SearchType = kSearchType;
    _SearchShape = kSearchShape;
    _MinRadius = kMinRadius;
    _iCustomSearchFlags = iCustomSearchFlags;
    _bFallback = bFallback;
    _bFiringPosition = bFiringPosition;
    _bFindCoverOnly = bFindCoverOnly;
    _bProneOnly = bProneOnly;
    _bStandIfPossible = bStandIfPossible;
    _bProneAllowed = bProneAllowed;
    _bStaySafeFromAllThreats = bStaySafeFromAllThreats;
    if (pNearPos) {
        _bUseNearPos = true;
        _NearPos = *pNearPos;
    }
    if (pTakenList)
        for (auto *n = pTakenList->GetFirst(); n; n = n->next)
            _TakenList.Append(n->info);
    if (pFailurePos) {
        _bUseFailurePos = true;
        _FailurePos = *pFailurePos;
    }
    if (pFailureDir) {
        _bUseFailureDir = true;
        _FailureDir = *pFailureDir;
    }
    if (pImaginaryThreat) {
        _bUseImaginaryThreat = true;
        _ImaginaryThreat = *pImaginaryThreat;
    }
}

CRC CAISoldierTakeCoverAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierTakeCoverAction::GetDebugName() const {
    return "CAISoldierTakeCoverAction";
}

CAIAction *CAISoldierTakeCoverAction::CreateNewInstance() {
    return new CAISoldierTakeCoverAction;
}

}  // namespace fswth
