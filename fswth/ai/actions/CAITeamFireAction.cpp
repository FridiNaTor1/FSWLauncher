#include "fswth/ai/actions/CAITeamFireAction.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAITeamGetLOSAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamFireAction::CreateNewInstance, "CAITeamFireAction");
CRC CAITeamFireAction::_TypeName;

bool CAITeamFireAction::Init(CAITeamFireActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAITeam *pTeam = GetTeam();
    _pFrontShooter = nullptr;
    _pCornerReturnEdge = nullptr;
    _SuppressTime = 0.0f;
    _Flags = 0;
    _bTeamVulnerable = 1;
    for (ZeroVector3 &point : _TargetPoints)
        point = {0.0f, 0.0f, 0.0f};
    pTeam->SetSelfPreservationLockoutDeep(true);
    return true;
}

bool CAITeamFireAction::Begin() {
    CAIAction::Begin();
    CAITeam *pTeam = GetTeam();
    if (!pTeam || !pTeam->GetLeader()) {
        End(AER_COMPLETED);
        return true;
    }
    CastTargetRays(_TargetPoints);
    if (_Data._bUseFromPoint)
        pTeam->GetRoot()->_bBuddiesMoved = 1;
    CAIAction *const pParent = _Data._bTerminateQuietly ? nullptr : this;
    bool bLocalAvoider = false;
    ZeroList<CCore *> kSkipGetLOS;
    ZeroList<CAIActionHandle> kGetLOSLinks;
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier)
            continue;
        const int pos = pSoldier->_FormationPos;
        CFireSectorCone &kSector = _Data._FireSectors[pos];
        if (pSoldier->_pSoldier->_pCurrentWeapon->IsMounted()) {
            kSkipGetLOS.Append(n->info);
        } else {
            if (!pSoldier->ShouldEngage() || pSoldier->_bCantEngage)
                continue;
            if (!kSector._bActive) {
                // No sector of his own: he looks after himself, or stays where he is.
                if (_Data._bAutoDefenders) {
                    ZeroVector3 fromPoint = _Data._bUseFromPoint ? _Data._FromPoint : pSoldier->GetFeetPos();
                    CAISoldierSelfPreservationActionSetup setup(
                            pSoldier, true, false, !_Data._bUseFromPoint, &fromPoint, false);
                    setup._bAllowDefensiveSuppression = _Data._bUseFromPoint;
                    setup._bPartOfTeamFire = 1;
                    CAIActionHandle selfH = CAIResourceManager::Get().AllocAction(
                            static_cast<CAISoldierSelfPreservationAction *>(nullptr), &setup);
                    pSoldier->QueueAction(selfH, AQT_DEFAULT, pParent, false);
                } else if (!_Data._bAllowClearOuts) {
                    kSkipGetLOS.Append(n->info);
                }
                continue;
            }
        }
        bool bPriorityTarget = false;
        if (_Data._pPriorityTarget && pSoldier->GetWeapon() && pSoldier->GetWeapon()->_pParams->bCanSuppress) {
            bPriorityTarget = true;
            pTeam->_pPriorityTarget = _Data._pPriorityTarget;
        }
        const bool bInVehicle = pSoldier->IsVehicleGunner();
        CAIFormation kCancelFormation;
        // From a point, the second man shares the third one's sector.
        kSector = _Data._FireSectors[_Data._bUseFromPoint && pos == 2 ? 3 : pos];
        const ZeroVector3 ahead(0.0f, 0.0f, 1.0f);
        _CornerFireFormation.Setup(_TeamHandle, CAIFormationManager::CORNERFIRE, ahead, ahead, false, false);
        CAICellEdge *pEdge = nullptr;
        bool bFlipped = false, bStanding = false;
        ZeroVector3 kCorner, vToCorner, vAroundCornerTarget;
        if (!bInVehicle && _Data._bAllowCorners &&
                IsCornerFire(pSoldier, kSector, false, &pEdge, &bFlipped, &kCorner, &vToCorner, &vAroundCornerTarget,
                        &bStanding, true, nullptr, false, 100.0f, _Data._bUseFromPoint)) {
            ZeroVector3 vDestFeet(kSector._Origin.x, kCorner.y, kSector._Origin.z);
            ZeroVector3 vDestTarget = _TargetPoints[3];
            if (_Data._bUseFromPoint) {
                vDestTarget = vAroundCornerTarget;
                if (bStanding) {
                    const CAITuning &kTuning = CAITuning::Get();
                    const float spacing = kTuning.FORMATION_LINEFORMATIONSPACING;
                    const float snap = kTuning.FORMATION_EDGESELECTIONSNAPDISTANCE;
                    const ZeroVector3 normal = pEdge->GetNormal();
                    vDestFeet = {kCorner.x + normal.x * snap + vToCorner.x * spacing * 1.5f,
                            kCorner.y + normal.y * snap + vToCorner.y * spacing * 1.5f,
                            kCorner.z + normal.z * snap + vToCorner.z * spacing * 1.5f};
                }
            }
            _bUseTeamAvoider = 1;
            if (!pTeam->GetLeader()->_pVehicle)
                kCancelFormation.SetupAndFitToPoint(pTeam->FindHandle(), nullptr,
                        _Data._bUseFromPoint ? _Data._FromPoint : pTeam->GetLeader()->GetFeetPos(), nullptr, nullptr,
                        false);
            ZeroVector3 vFiringPos = vDestFeet;
            if (!_Data._bUseFromPoint) {
                if (Distance(_TargetPoints[3], pSoldier->GetWorldPos()) < 2.0f)
                    vDestTarget = vAroundCornerTarget;
                vFiringPos = pSoldier->GetFeetPos();
            }
            _CornerFireFormation._Offsets[pos] = vFiringPos - kCorner;
            _CornerFireFormation._Origin = kCorner;
            CAISoldierFireActionSetup setup(pSoldier, vDestTarget, MODE_CORNER, vFiringPos, bStanding, &bFlipped, 0.0f,
                    &kCorner, _Data._bUseFromPoint, bStanding, false, _Data._bSuppression || bPriorityTarget, pEdge,
                    kSector._fDotArc, nullptr, _Data._BulletType, false, false, false, false, false, false, WEAPON_NONE,
                    false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f,
                    nullptr, true, nullptr, nullptr, nullptr);
            setup._bLoseCover = bPriorityTarget;
            setup._bReturnWhenFinished = 1;
            setup._pThreatLock = bPriorityTarget ? _Data._pPriorityTarget : nullptr;
            setup._bAllowSidestepping = _Data._ActionData.bHotMove;
            setup._bUseReturnData = 1;
            setup._bHaveActionData = 1;
            setup._ReturnPos = kCancelFormation._Offsets[pos] + kCancelFormation._Origin;
            setup._ReturnDir = kCancelFormation._Facings[pos];
            setup._ReturnPosture = pSoldier->_pSoldier->_IdleReq;
            setup._AvoiderAction = CAIResourceManager::Get().BuildHandleForAction(this);
            setup._ActionData = _Data._ActionData;
            CAIActionHandle fireH =
                    CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
            pSoldier->QueueAction(fireH, AQT_DEFAULT, pParent, false);
            kSector._bCorner = 1;
            kSkipGetLOS.Append(n->info);
            kGetLOSLinks.Append(fireH);
            bLocalAvoider = true;
            if (_Data._ActionData.bHotMove && _Data._bUseFromPoint) {
                // Shooting on the way there as well.
                CAISoldierFireActionSetup kSetup(pSoldier, vDestTarget, MODE_POINT, vDestFeet, false, nullptr, 0.0f,
                        nullptr, true, true, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false,
                        false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false,
                        false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
                kSetup._FocusDot = kSector._fDotArc;
                kSetup._bCheckInitialPos = 0;
                kSetup._bWhileMoving = 1;
                kSetup._bStopWhenDoneMoving = 1;
                kSetup._bHaveActionData = 1;
                kSetup._ActionData = _Data._ActionData;
                CAIActionHandle movingH =
                        CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kSetup);
                pSoldier->QueueAction(movingH, AQT_DEFAULT, this, false);
            }
            continue;
        }
        if (!kSector._bRayOkay)
            continue;
        const ZeroVector3 vFiringPos = _Data._bUseFromPoint ? _Data._FromPoint : pSoldier->GetFeetPos();
        const ZeroVector3 &vTarget = _TargetPoints[pos];
        const bool bCover = _Data._bAllowCovers && !bInVehicle &&
                CRulesManager::Get().GetCoverageByPos(vFiringPos, vTarget, pSoldier, nullptr, false, false) >
                        COVERAGE_PRONE;
        TBulletType bulletType = _Data._BulletType;
        if (!bCover && !bulletType)
            bulletType = static_cast<TBulletType>(_Data._bSuppression ? 2 : 1);
        const bool bSuppression = _Data._bSuppression || (bCover ? bPriorityTarget : bPriorityTarget != bInVehicle);
        CAISoldierFireActionSetup setup(pSoldier, vTarget, bCover ? MODE_COVER : MODE_POINT, vFiringPos, false, nullptr,
                0.0f, nullptr, bCover || _Data._bUseFromPoint, bCover, false, bSuppression, nullptr, kSector._fDotArc,
                nullptr, bulletType, false, _Data._bIndividualLOS, false, false, !bCover && _Data._bStopIfShotLost,
                false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, bCover && _Data._bHoldFire, true, false, false, false,
                false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
        setup._bLoseCover = bPriorityTarget;
        setup._pThreatLock = bPriorityTarget ? _Data._pPriorityTarget : nullptr;
        CAIActionHandle fireH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
        pSoldier->QueueAction(fireH, AQT_DEFAULT, pParent, false);
    }
    if (!_Data._bIndividualLOS) {
        CAITeamGetLOSActionSetup losSetup(*pTeam, &_Data._ActionData, _TargetPoints, _Data._FireSectors, kSkipGetLOS,
                true, _Data._bUseFromPoint ? &_Data._FromPoint : nullptr, true,
                _Data._bUseFailureFormation ? &_Data._FailureFormation : nullptr, true, _Data._bUseFromPoint,
                _Data._bAllowGetLOSMovement, _Data._bStayLow, _Data._bLockThreatAssignments, _Data._bForceFailureDir,
                _Data._bAutoDefenders);
        _TeamGetLOSAction =
                CAIResourceManager::Get().AllocAction(static_cast<CAITeamGetLOSAction *>(nullptr), &losSetup);
        pTeam->QueueAction(_TeamGetLOSAction, AQT_DEFAULT, this, false);
        _bUsingTeamGetLOS = 1;
        if (!bLocalAvoider) {
            for (auto *n = kGetLOSLinks.GetFirst(); n; n = n->next) {
                if (CAIAction *pFire = n->info.GetPtr())
                    static_cast<CAISoldierFireAction *>(pFire)->_Data._AvoiderAction = _TeamGetLOSAction;
            }
        }
    }
    if (_Dependencies.GetCount() == 0)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamFireAction::End(TActionEndReason kReason) {
    CAITeam *pTeam = GetTeam();
    if (!pTeam)
        return true;
    if (!CCinematicManager::Get()._bCineractiveMode)
        pTeam->SetSelfPreservationLockoutDeep(false);
    if (!_bTeamVulnerable) {
        for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
            if (CAISoldier *pSoldier = n->info->GetAISoldier())
                pSoldier->_bTempInvincible = 0;
        }
        _bTeamVulnerable = 1;
    }
    if (pTeam->IsInCoverDeep(false))
        pTeam->SetSelfPreservationLockoutDeep(false);
    pTeam->_pPriorityTarget = nullptr;
    CAIAction::End(kReason);
    return true;
}

bool CAITeamFireAction::Process(float dt) {
    CAITeam *pTeam = GetTeam();
    if (!CAIAction::Process(dt))
        return false;
    if (_Data._bWhileThreatsOnly && pTeam->_ThreatPool._Threats.GetCount() == 0 &&
            (!pTeam->_bSplit || pTeam->GetRoot() != pTeam)) {
        End(AER_COMPLETED);
        if (!pTeam->_bNoFreeFire)
            pTeam->_bHoldFire = 0;
    }
    if (_Data._bSetupOnly && InPosition())
        End(AER_COMPLETED);
    if (_bUseTeamAvoider && !_TeamAvoider._bReady) {
        // The ways round each other are planned once every shooter knows where he stands.
        bool bDecided = true;
        for (auto *n = _Dependencies.GetFirst(); n; n = n->next) {
            CAIAction *pAction = n->info.GetPtr();
            CAISoldierFireAction *pFire = pAction ? pAction->GetSoldierFirePtr() : nullptr;
            if (pFire && !pFire->_bMadePositionDecision) {
                bDecided = false;
                break;
            }
        }
        if (bDecided)
            _TeamAvoider.Setup(_TeamHandle, _CornerFireFormation._Origin, _CornerFireFormation, this, true, false);
    }
    _TeamAvoider.Update(dt);
    return true;
}

bool CAITeamFireAction::IsCornerFire(CAISoldier *pReferenceSoldier, CFireSectorCone &kCone, bool bSuppression,
        CAICellEdge **pOutCornerEdge, bool *pOutFlipped, ZeroVector3 *pOutCorner, ZeroVector3 *pOutToCorner,
        ZeroVector3 *pOutAroundCornerTarget, bool *pOutStand, bool bAllowFarFromCorner,
        ZeroVector3 *pOutAroundCornerOrigin, bool bAllowAnyFormationPos, float fMaxLookAhead, bool bFromPoint) {
    if (!kCone._bActive)
        return false;
    if (pReferenceSoldier) {
        const int pos = pReferenceSoldier->_FormationPos;
        if (pos == 2 ? !(bAllowFarFromCorner || bAllowAnyFormationPos) : pos != 3 && !bAllowAnyFormationPos)
            return false;
        if (pOutStand)
            *pOutStand = pos == 2;
    }
    ZeroVector3 checkPos = kCone._Origin;
    CAISoldier *pConeSoldier = kCone._pCore ? kCone._pCore->GetAISoldier() : nullptr;
    if (!pConeSoldier || bFromPoint) {
        checkPos.y += 0.5f;
        const ZeroVector3 kEnd(checkPos.x, checkPos.y - 20.0f, checkPos.z);
        CHavokUtils::CCastResult kResult(3);
        if (!CHavokUtils::CastRay(checkPos, kEnd, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
            return false;
        checkPos = kResult._kPoint;
    } else if (pConeSoldier->_Role == CAISoldier::ROLE_AUTORIFLEMAN) {
        checkPos = pConeSoldier->GetTeam()->GetLeader()->GetFeetPos();
    } else {
        checkPos = pConeSoldier->GetFeetPos();
    }
    CAICellmap &kMap = CAICellmap::Get();
    CAICellmap::TPosCode posCode = CAICellmap::POS_OPEN;
    bool hiV = false;
    ZeroVector3 *pVert = nullptr;
    CAICellEdge *pCornerEdge = nullptr;
    const auto EdgeData = [&](const ZeroVector3 &kPos, CAICell *pCell) {
        return kMap.GetEdgeDataNearPoint(
                kPos, nullptr, pCell, nullptr, &pVert, nullptr, nullptr, &pCornerEdge, &posCode, &hiV, nullptr);
    };
    if (!EdgeData(checkPos, kMap.GetCell(checkPos, nullptr, 2.0f)))
        return false;
    if (posCode != CAICellmap::POS_CORNER) {
        // 20 cm to either side and a metre ahead may still be at one.
        const ZeroVector3 vForward = kCone._CenterV.GetNormalizeXZ();
        const ZeroVector3 axis((0.0f - kCone._CenterV.z) * 0.2f, 0.0f, kCone._CenterV.x * 0.2f);
        const auto IsCorner = [&](const ZeroVector3 &kPos) {
            return EdgeData(kPos, nullptr) && posCode == CAICellmap::POS_CORNER;
        };
        if (!IsCorner({axis.x + checkPos.x, checkPos.y, axis.z + checkPos.z}) &&
                !IsCorner({checkPos.x - axis.x, checkPos.y, checkPos.z - axis.z}) &&
                !IsCorner({checkPos.x + vForward.x, checkPos.y + vForward.y, checkPos.z + vForward.z}))
            return false;
    }
    if (!pCornerEdge)
        return false;
    if (pOutCornerEdge)
        *pOutCornerEdge = pCornerEdge;
    const ZeroVector3 corner = *pVert;
    if (pOutCorner)
        *pOutCorner = corner;
    const ZeroVector3 far(kCone._Origin.x + kCone._CenterV.x * 10.0f, kCone._Origin.y + kCone._CenterV.y * 10.0f,
            kCone._Origin.z + kCone._CenterV.z * 10.0f);
    ZeroVector3 ip;
    ZeroPointRayDistance(corner, kCone._Origin, far, ip);
    if (Distance(ip, corner) > 5.0f)
        return false;
    const ZeroVector3 normal = pCornerEdge->GetNormal();
    if (pOutToCorner)
        *pOutToCorner = hiV ? pCornerEdge->GetEdgeVector() : -pCornerEdge->GetEdgeVector();
    if (pOutFlipped)
        *pOutFlipped = !hiV;
    ZeroVector3 vCheck(kCone._CenterV.x, 0.0f, kCone._CenterV.z);
    vCheck.Normalize();
    if (!(vCheck.z * normal.z + vCheck.y * normal.y + vCheck.x * normal.x < CAITuning::Get().CORNERFIRE_THRESHDOT))
        return false;
    ZeroVector3 vTarget = normal, vOrigin = corner;
    if (!CAISoldierFireAction::ComputeAroundCornerTarget(pCornerEdge, hiV, vTarget, vOrigin, fMaxLookAhead))
        return false;
    if (pOutAroundCornerTarget)
        *pOutAroundCornerTarget = vTarget;
    if (pOutAroundCornerOrigin)
        *pOutAroundCornerOrigin = vOrigin;
    return !bSuppression;
}

ZeroVector3 CAITeamFireAction::GenerateTargetPointFromRay(const ZeroVector3 &rayOrigin, const ZeroVector3 &rayDir,
        bool *pSuccess, bool bAllowGroundHits, bool bCheckCharacters, float maxRayLength) {
    float y = rayDir.y;
    if (!bAllowGroundHits) {
        if (y < 0.0f)
            y = 0.0f;
        else if (y > 1.0f)
            y = 1.0f;
    }
    const ZeroVector3 ray(rayDir.x * maxRayLength, y * maxRayLength, rayDir.z * maxRayLength);
    const ZeroVector3 fakeEnd(rayOrigin.x + ray.x, rayOrigin.y + ray.y, rayOrigin.z + ray.z);
    if (pSuccess)
        *pSuccess = true;
    CHavokUtils::CCastResult kResult(0x13);
    if (!CHavokUtils::CastRay(rayOrigin, fakeEnd, kResult,
                bCheckCharacters ? HK_LAYER_RAYCAST_BULLET : HK_LAYER_RAYCAST_DEFAULT, 0))
        return fakeEnd;
    const ZeroVector3 oip = kResult._kPoint;
    const ZeroVector3 onorm = kResult._kNormal;
    bool bTooClose = false;
    if (Zero_sqrt((oip.x - rayOrigin.x) * (oip.x - rayOrigin.x) + (oip.z - rayOrigin.z) * (oip.z - rayOrigin.z)) < 4.0f) {
        // Something right in front of the man: try over it.
        const ZeroVector3 fakeOrigin(rayOrigin.x, rayOrigin.y + 2.0f, rayOrigin.z);
        const ZeroVector3 end(ray.x + fakeOrigin.x, ray.y + fakeOrigin.y, ray.z + fakeOrigin.z);
        if (!CHavokUtils::CastRay(fakeOrigin, end, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
            return end;
        const float dx = kResult._kPoint.x - rayOrigin.x;
        const float dz = kResult._kPoint.z - rayOrigin.z;
        if (Zero_sqrt(dx * dx + dz * dz) < 2.0f) {
            kResult._kPoint = {oip.x, rayOrigin.y, oip.z};
            kResult._kNormal = {onorm.x * 2.0f, onorm.y * 2.0f, onorm.z * 2.0f};
            bTooClose = true;
            if (pSuccess)
                *pSuccess = false;
        }
    }
    ZeroVector3 outPoint(kResult._kNormal.x * 0.1f + kResult._kPoint.x, kResult._kNormal.y * 0.1f + kResult._kPoint.y,
            kResult._kNormal.z * 0.1f + kResult._kPoint.z);
    if (!bAllowGroundHits && !bTooClose &&
            CHavokUtils::CastRay(outPoint, ZeroVector3(outPoint.x, -100.0f, outPoint.z), kResult,
                    HK_LAYER_RAYCAST_DEFAULT, 0)) {
        const float height = outPoint.y - kResult._kPoint.y;
        if (height < 1.0f)
            outPoint.y = (1.0f - height) + outPoint.y;
    }
    return outPoint;
}

void CAITeamFireAction::CastTargetRays(ZeroVector3 *pOutPoints) {
    CAITeam *pTeam = GetTeam();
    for (int i = 0; i < 5; i++) {
        CFireSectorCone &kSector = _Data._FireSectors[i];
        CAISoldier *pSoldier = pTeam->FindSoldierByFormationPos(static_cast<unsigned short>(i));
        if (_Data._pPriorityTarget && pSoldier && pSoldier->GetWeapon() &&
                pSoldier->GetWeapon()->_pParams->bCanSuppress) {
            if (!kSector._bActive) {
                kSector._bActive = 1;
                kSector._Origin = pSoldier->GetWorldPos();
                kSector._fDotArc = pSoldier->_CurFOVDot;
            }
            const ZeroVector3 pos = pSoldier->GetWorldPos();
            const ZeroVector3 at = _Data._pPriorityTarget->GetTargetPos(nullptr);
            kSector._CenterV = Normalize(ZeroVector3(at.x - pos.x, at.y - pos.y, at.z - pos.z));
            kSector._pCore = pSoldier->_pCore;
        }
        if (kSector._bActive) {
            bool bSuccess;
            pOutPoints[i] = GenerateTargetPointFromRay(kSector._Origin, kSector._CenterV, &bSuccess, true, false, 100.0f);
            if (!bSuccess)
                kSector._bRayOkay = 0;
        }
    }
    float nearest = 9.9999996e+35f;
    for (int i = 0; i < 5; i++) {
        CAISoldier *pSoldier = pTeam->FindSoldierByFormationPos(static_cast<unsigned short>(i));
        if (!pSoldier)
            continue;
        const ZeroVector3 feet = pSoldier->GetFeetPos();
        const ZeroVector3 d(feet.x - pOutPoints[i].x, feet.y - pOutPoints[i].y, feet.z - pOutPoints[i].z);
        const float dist = Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (dist < nearest) {
            nearest = dist;
            _pFrontShooter = pSoldier->_pCore;
        }
    }
    CAISoldier *pFront = _pFrontShooter ? _pFrontShooter->GetAISoldier() : nullptr;
    if (!pFront)
        return;
    // Whatever is further than ten metres (or the given length) counts as that far along the ray.
    for (int i = 0; i < 5; i++) {
        const CFireSectorCone &kSector = _Data._FireSectors[i];
        if (!kSector._bActive)
            continue;
        const ZeroVector3 feet = _Data._bUseFromPoint ? _Data._FromPoint : pFront->GetFeetPos();
        ZeroVector3 &point = pOutPoints[i];
        const float y = point.y;
        const ZeroVector3 d(point.x - feet.x, y - pFront->GetEyePos(false, false).y, point.z - feet.z);
        if (!(Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z) > 10.0f))
            continue;
        const float length = _Data._bUseRayLength ? _Data._RayLength : 10.0f;
        point = {kSector._Origin.x + kSector._CenterV.x * length, kSector._Origin.y + kSector._CenterV.y * length,
                kSector._Origin.z + kSector._CenterV.z * length};
        if (y < 2.0f)
            point.y = y;
    }
}

bool CAITeamFireAction::InPosition() {
    CAIAction *pGetLOS = _TeamGetLOSAction.GetPtr();
    if (_bUsingTeamGetLOS)
        return !pGetLOS || pGetLOS->_bFinished;
    for (auto *n = _Dependencies.GetFirst(); n; n = n->next) {
        CAIAction *pAction = n->info.GetPtr();
        CAISoldierFireAction *pFire = pAction ? pAction->GetSoldierFirePtr() : nullptr;
        if (pFire && (pFire->_State == CAISoldierFireAction::STATE_INIT ||
                             pFire->_State == CAISoldierFireAction::STATE_MOVINGINTOPOS))
            return false;
    }
    return true;
}

CAISoldierPathAction *CAITeamFireAction::GetPathAction(CAISoldier *pSoldier) {
    for (auto *n = _Dependencies.GetFirst(); n; n = n->next) {
        CAIAction *pAction = n->info.GetPtr();
        if (!pAction || pAction->_bFinished)
            continue;
        CAISoldierFireAction *pFire = pAction->GetSoldierFirePtr();
        if (pFire && pFire->GetActor() == pSoldier)
            return static_cast<CAISoldierPathAction *>(pFire->_FirePositionAction.GetPtr());
    }
    return nullptr;
}

bool CAITeamFireAction::ClearToMove(CAISoldier *pS) {
    if (!_bUseTeamAvoider)
        return true;
    return _TeamAvoider._bReady && _TeamAvoider.ClearToMove(pS);
}

void CAITeamFireActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _pPriorityTarget = nullptr;
    _FailureFormation.LoadSave(pStream, pass);
    for (auto &kItem : _FireSectors)
        kItem.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _FromPoint, _RayLength, _RushFacing, _BulletType, _Flags);
}

void CAITeamFireAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _TeamGetLOSAction);
    _CornerReturnFormation.LoadSave(pStream, pass);
    _CornerFireFormation.LoadSave(pStream, pass);
    _TeamAvoider.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pFrontShooter);
    LoadSave_Values(pStream, pass, _TargetPoints, _SuppressTime, _pCornerReturnEdge, _Flags);
}

CAITeamFireAction *CAITeamFireAction::GetTeamFirePtr() {
    return this;
}

bool CAITeamFireAction::IsSuppression() {
    UNPORTED_RETURN("CAITeamFireAction::IsSuppression", bool);  // inlined
}

CAIFormation &CAITeamFireAction::GetCornerReturnFormation() {
    return _CornerReturnFormation;  // inlined
}

CAICellEdge *CAITeamFireAction::GetCornerReturnEdge() {
    return _pCornerReturnEdge;  // inlined
}

bool CAITeamFireAction::ReturnToCorner() {
    UNPORTED_RETURN("CAITeamFireAction::ReturnToCorner", bool);  // inlined
}

ZeroVector3 *CAITeamFireAction::GetFromPoint() {
    UNPORTED_RETURN("CAITeamFireAction::GetFromPoint", ZeroVector3 *);  // inlined
}

ZeroVector3 CAITeamFireAction::Setup_FindRearPosition(CAISoldier *) {
    UNPORTED_RETURN("CAITeamFireAction::Setup_FindRearPosition", ZeroVector3);  // inlined
}

CAITeamFireActionSetup::CAITeamFireActionSetup() {}

CAITeamFireActionSetup::CAITeamFireActionSetup(CAITeam &Team, CAIManager::ActionData *pActionData,
        bool bSuppression, CFireSectorCone *pFireSectors, bool bAllowCorners, ZeroVector3 *pFromPoint,
        float *pRayLength, CAIFormation *pFailureFormation, bool bAllowGetLOSMovement, bool bStayLow,
        bool bStopIfShotLost, bool bExternalPostureChoice, bool bHoldFire, ZeroVector3 *pRushFacing,
        TBulletType bulletType, bool bLockThreatAssignments, bool bWhileThreatsOnly, bool bForceFailureDir,
        bool bAutoDefenders, bool bAllowClearOuts, bool bTerminateQuietly, bool bIndividualLOS,
        CAIActor *pPriorityTarget, bool bSetupOnly, bool bAllowCovers)
    : CAIActionSetup(&Team) {
    _Flags = 0;
    _ActionData = *pActionData;
    _BulletType = bulletType;
    _pPriorityTarget = pPriorityTarget;
    _bSuppression = bSuppression;
    _bAllowCorners = bAllowCorners;
    _bAllowGetLOSMovement = bAllowGetLOSMovement;
    _bStayLow = bStayLow;
    _bStopIfShotLost = bStopIfShotLost;
    _bExternalPostureChoice = bExternalPostureChoice;
    _bHoldFire = bHoldFire;
    _bLockThreatAssignments = bLockThreatAssignments;
    _bWhileThreatsOnly = bWhileThreatsOnly;
    _bForceFailureDir = bForceFailureDir;
    _bAutoDefenders = bAutoDefenders;
    _bAllowClearOuts = bAllowClearOuts;
    _bTerminateQuietly = bTerminateQuietly;
    _bIndividualLOS = bIndividualLOS;
    _bSetupOnly = bSetupOnly;
    _bAllowCovers = bAllowCovers;
    if (pFromPoint) {
        _FromPoint = *pFromPoint;
        _bUseFromPoint = 1;
    }
    if (pRayLength) {
        _RayLength = *pRayLength;
        _bUseRayLength = 1;
    }
    if (pFailureFormation) {
        _FailureFormation = *pFailureFormation;
        _bUseFailureFormation = 1;
    }
    if (pRushFacing) {
        _RushFacing = *pRushFacing;
        _bUseRushFacing = 1;
    }
    for (int i = 0; i < 5; i++)
        _FireSectors[i] = pFireSectors[i];
}

CRC CAITeamFireAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamFireAction::GetDebugName() const {
    return "CAITeamFireAction";
}

CAIAction *CAITeamFireAction::CreateNewInstance() {
    return new CAITeamFireAction;
}

TAIActionQueueType CAITeamFireAction::GetDefaultQueue() {
    return AQT_ANYFIRE;
}

}  // namespace fswth
