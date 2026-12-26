#include "fswth/ai/CAITeamAvoider.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

[[maybe_unused]] static const float LEADOFFHEADSTART = 0.5f;

float CalculateETA(CAISoldier *pSoldier, ZeroVector3 &Target) {
    return pSoldier->_pSoldier->CalcETA(Target, MOVE_RUN);
}

CAIRoute::CAIRoute(CCore *pS, ZeroVector3 &sv, ZeroVector3 &v, ZeroVector3 &tv, bool bP, ZeroVector3 &f) {
    _pCore = pS;
    _Target = v;
    _Facing = f;
    _TeamTarget = tv;
    _Start = sv;
    _Priority = 0.0f;  // left as it was in the original
    _StallTime = 0.0f;
    _Flags = 0;
    _bSingleFileNeeded = bP;
}

CAIRoute::CAIRoute(const CAIRoute &copyFrom) {
    _pCore = copyFrom._pCore;
    _Target = copyFrom._Target;
    _Facing = copyFrom._Facing;
    _TeamTarget = copyFrom._TeamTarget;
    _Start = copyFrom._Start;
    _Priority = copyFrom._Priority;
    _StallTime = copyFrom._StallTime;
    _Flags = copyFrom._Flags;
    for (auto *n = copyFrom._LeadOffList.GetFirst(); n; n = n->next)
        _LeadOffList.Append(n->info);
}

bool CAIRoute::Intersects(CAIRoute &route, ZeroVector3 &outIP) {
    if (_bSingleFileNeeded || route._bSingleFileNeeded)
        return false;
    CAISoldier *pMine = _pCore->GetAISoldier();
    CAISoldier *pTheirs = route._pCore->GetAISoldier();
    if (!pMine || !pTheirs)
        return false;
    ZeroVector3 myStart = pMine->GetFeetPos(), urStart = pTheirs->GetFeetPos();
    return Test_LineSegments2D(myStart, _Target, urStart, route._Target, outIP);
}

void CAIRoute::CalculatePriority() {
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    if (!pSoldier) {
        _Priority = 0.0f;
        return;
    }
    const ZeroVector3 vFeetPos = pSoldier->GetFeetPos();
    CAICellEdge *pEdge = pSoldier->_pCellEdge;
    CCoverZone *pZone = pEdge && pSoldier->_EdgeDistance < 1.5f ? pEdge->_pCoverZone : nullptr;
    if (pZone && !vFeetPos.NearlyEqualsXZ(_TeamTarget, 0.01f)) {
        const ZeroVector3 vEdge = Normalize(pEdge->_v2 - pEdge->_v1);
        const ZeroVector3 v1 = pZone->_v1 - vEdge * 100.0f, v2 = pZone->_v2 + vEdge * 100.0f;
        ZeroVector3 ip1, ip2;
        ZeroRayRayDistance(v1, v2, vFeetPos, _TeamTarget, ip1, ip2);
        if (ip1.DistanceXZ(ip2) < 0.1f) {
            // The way crosses the line of the cover: who is nearest to the end around which they go comes first.
            const ZeroVector3 vToGoal = Normalize(_TeamTarget - vFeetPos);
            const bool bAlong = vToGoal.Dot(vEdge) > 0.0f;
            ZeroVector3 vEnd = bAlong ? v2 : v1, vOtherEnd = bAlong ? v1 : v2;
            ZeroVector3 vZoneEnd = bAlong ? pZone->_v2 : pZone->_v1;
            const ZeroVector3 vOtherZoneEnd = bAlong ? pZone->_v1 : pZone->_v2;
            const ZeroVector3 vRunDir = bAlong ? vEdge : -vEdge;
            if (pZone->PointBehind(_TeamTarget) && Distance(vFeetPos, vOtherEnd) < Distance(vFeetPos, vEnd)) {
                std::swap(vEnd, vOtherEnd);
                vZoneEnd = vOtherZoneEnd;  // (the direction stays, as in the original)
            }
            const ZeroVector3 vCheckPos = vZoneEnd + vRunDir + pZone->GetNormal();
            CAICellmap &cellmap = CAICellmap::Get();
            CAICell *pCell = cellmap.GetCell(vFeetPos, nullptr, 2.0f);
            if (pCell && cellmap.LineCellCollides(pCell, &vFeetPos, &vCheckPos, nullptr, nullptr, nullptr, false,
                                 nullptr, nullptr, nullptr, false))
                vEnd = vOtherEnd;
            _Priority = 10000.0f - Distance(vFeetPos, vEnd);
            return;
        }
    }
    _Priority = 1000.0f - (vFeetPos - _TeamTarget).GetLength();
    if (pSoldier->_bLateMover)
        _Priority = 0.0f;
}

void CAIRoute::CalculateStallTime(CAIRoute *pPrevRoute, bool bExtraStall) {
    _StallTime = 0.0f;
}

bool CAITeamAvoider::ClearToMove(CAISoldier *pSoldier) {
    if (!g_bFormationAvoid)
        return true;
    CAIRoute *pRoute = GetRoute(pSoldier->_pCore, nullptr);
    if (!pRoute)
        return true;
    if (pRoute->_StallTime > _ElapsedTime)
        return false;
    const ZeroVector3 vFeet = pSoldier->GetFeetPos();
    const ZeroVector3 vToTarget = _Target - vFeet;
    if (vToTarget.GetLength() < 5.0f)
        return true;
    const ZeroVector3 dir = vToTarget.GetNormalizeXZ();
    for (auto *n = pRoute->_LeadOffList.GetFirst(); n; n = n->next) {
        CAILeadOff &leadOff = n->info;
        CAISoldier *pOther = leadOff._pCore->GetAISoldier();
        if (!pOther || pOther->IsOut())
            continue;
        if (pOther->_pSoldier->IsMoving())
            leadOff._bStarted = true;
        const ZeroVector3 vThem = pOther->GetFeetPos();
        ZeroVector3 vThemOnOurPath;
        ZeroPointRayDistance(vThem, vFeet, _Target, vThemOnOurPath);
        const ZeroVector3 vToThem = (vThem - vFeet).GetNormalizeXZ();
        if (CAISoldier::CloseToPoint(vThem, leadOff._pRoute->_Target, 2.0f))
            continue;
        if (_bStayTight && Distance(vThem, vFeet) > 0.5f)
            continue;
        if (!leadOff._bStarted || vToThem.Dot(dir) <= 0.0f)
            return false;
        if (CAISoldier::CloseToPoint(vFeet, vThemOnOurPath, 0.5f))
            return false;
    }
    return true;
}

bool CAITeamAvoider::SingleFileNeeded(CAISoldier *pSoldier, ZeroVector3 &Target) {
    return true;
}

CAIRoute *CAITeamAvoider::GetRoute(CCore *pCore, int *pOutIndex) {
    int index = 0;
    for (auto *n = _RouteList.GetFirst(); n; n = n->next, ++index) {
        if (n->info._pCore == pCore) {
            if (pOutIndex)
                *pOutIndex = index;
            return &n->info;
        }
    }
    return nullptr;
}

void CAITeamAvoider::Update(float dt) {
    _ElapsedTime += dt;
}

void CAITeamAvoider::Setup(CAITeamHandle kTeamHandle, ZeroVector3 &Target, CAIFormation &Formation,
        CAIAction *pTeamAction, bool bUseAvoidance, bool bStayTight) {
    _TeamHandle = kTeamHandle;
    _Target = Target;
    _Formation = Formation;
    _ElapsedTime = 0.0f;
    _bStayTight = bStayTight;
    if (!g_bFormationAvoid)
        return;
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier || pSoldier->IsOut() || !Formation._Included[pSoldier->_FormationPos])
            continue;
        ZeroVector3 dest = _Formation._Offsets[pSoldier->_FormationPos] + _Formation._Origin;
        ZeroVector3 feet = pSoldier->GetFeetPos();
        ZeroVector3 finalFacing = _Formation._Facings[pSoldier->_FormationPos];
        CAIRoute route(pSoldier->_pCore, feet, dest, _Target, true, finalFacing);
        route.CalculatePriority();
        _RouteList.InsertSorted(route);
    }
    // Everybody waits for those before him.
    for (auto *n = _RouteList.GetFirst(); n; n = n->next) {
        CAIRoute &route = n->info;
        for (auto *o = _RouteList.GetFirst(); o && o->info._pCore != route._pCore; o = o->next) {
            CAIRoute &other = o->info;
            CAILeadOff leadOff;
            leadOff._pCore = other._pCore;
            leadOff._ETA = 0.0f;
            leadOff._pRoute = &other;
            leadOff._bStarted = false;
            if (route._bSingleFileNeeded) {
                leadOff._Intersection = route._Start;
            } else {
                ZeroVector3 ip;
                if (!route.Intersects(other, ip))
                    continue;
                leadOff._Intersection = ip;
                if (CAISoldier *pSoldier = other._pCore->GetAISoldier())
                    leadOff._ETA = CalculateETA(pSoldier, ip);
            }
            route._LeadOffList.InsertSorted(leadOff);
        }
    }
    for (auto *n = _RouteList.GetFirst(); n; n = n->next)
        n->info._StallTime = 0.0f;
    if (pTeamAction && bUseAvoidance) {
        for (auto *n = _RouteList.GetFirst(); n; n = n->next) {
            CAISoldier *pSoldier = n->info._pCore->GetAISoldier();
            if (!pSoldier || pSoldier->IsOut())
                continue;
            CAISoldierPathAction *pPath = pTeamAction->GetPathAction(pSoldier);
            if (!pPath)
                continue;
            for (auto *l = n->info._LeadOffList.GetFirst(); l; l = l->next) {
                CAIRoute *pOther = l->info._pRoute;
                pPath->_PotentialObstacles.Prepend(
                        CAIObstacle(CAIObstacle::CIRCLE, pOther->_Target, 0.7f, -pOther->_Facing, nullptr));
            }
        }
    }
    _bReady = true;
    // Out of the poses under fire before they go.
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pSoldier = n->info->GetAISoldier();
        if (!pSoldier || pSoldier->IsOut() || pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE ||
                !pSoldier->IsOhCrap() || IsShiftedPosture(pSoldier->_pSoldier->_IdleReq))
            continue;
        pSoldier->SetStopPosture(pSoldier->IsStanding() ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT, true, true);
    }
}

void CAILeadOff::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCore);
        CLoadSave::SavePtr(pStream, _pRoute->_pCore);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        // The core for now: CAITeamAvoider::LoadSave looks its route up.
        _pRoute = reinterpret_cast<CAIRoute *>(static_cast<CCore *>(CLoadSave::LoadPtr(pStream)));
        break;
    case LSP_SAVE:
        pStream->WriteVector3(_Intersection);
        pStream->WriteF32(_ETA);
        pStream->WriteBit(_bStarted);
        break;
    case LSP_LOAD:
        _Intersection = pStream->ReadVector3();
        _ETA = pStream->ReadF32();
        _bStarted = pStream->ReadBit();
        break;
    default:
        break;
    }
}

void CAIRoute::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_List(_LeadOffList, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCore);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteVector3(_Target);
        pStream->WriteVector3(_Facing);
        pStream->WriteVector3(_TeamTarget);
        pStream->WriteVector3(_Start);
        pStream->WriteF32(_Priority);
        pStream->WriteF32(_StallTime);
        pStream->WriteBits(_Flags, 32);
        break;
    case LSP_LOAD:
        _Target = pStream->ReadVector3();
        _Facing = pStream->ReadVector3();
        _TeamTarget = pStream->ReadVector3();
        _Start = pStream->ReadVector3();
        _Priority = pStream->ReadF32();
        _StallTime = pStream->ReadF32();
        _Flags = pStream->ReadBits(32);
        break;
    default:
        break;
    }
}

void CAITeamAvoider::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _Formation.LoadSave(pStream, pass);
    LoadSave_List(_RouteList, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    switch (pass) {
    case LSP_LINK_SAVE:
        _TeamHandle.Save(pStream);
        break;
    case LSP_LINK_LOAD:
        _TeamHandle.Load(pStream);
        break;
    case LSP_SAVE:
        pStream->WriteVector3(_Target);
        pStream->WriteBit(_bReady);
        pStream->WriteBit(_bStayTight);
        pStream->WriteF32(_ElapsedTime);
        break;
    case LSP_LOAD:
        _Target = pStream->ReadVector3();
        _bReady = pStream->ReadBit();
        _bStayTight = pStream->ReadBit();
        _ElapsedTime = pStream->ReadF32();
        for (auto *n = _RouteList.GetFirst(); n; n = n->next) {
            for (auto *l = n->info._LeadOffList.GetFirst(); l; l = l->next)
                l->info._pRoute = GetRoute(reinterpret_cast<CCore *>(l->info._pRoute), nullptr);
        }
        break;
    default:
        break;
    }
}

bool CAITeamAvoider::IsReady() {
    return _bReady;  // inlined
}

CAIRoute::CAIRoute() {
    _pCore = nullptr;  // inlined
    _Target = _Facing = _TeamTarget = _Start = ZeroVector3(0.0f, 0.0f, 0.0f);
    _Priority = _StallTime = 0.0f;
    _Flags = 0;
}

CAIRoute::~CAIRoute() {
    _LeadOffList.RemoveAll();
}

ZeroList<CAILeadOff> *CAIRoute::GetLeadOffList() {
    return &_LeadOffList;  // inlined
}

float CAIRoute::GetStallTime() {
    return _StallTime;  // inlined
}

CCore *CAIRoute::GetCore() {
    return _pCore;  // inlined
}

bool CAIRoute::operator>(const CAIRoute &other) const {
    return other._Priority > _Priority;  // inlined: the highest first
}

bool CAILeadOff::operator>(const CAILeadOff &other) const {
    return other._ETA > _ETA;  // inlined: the latest first
}

CAITeamAvoider::CAITeamAvoider() {
    _Target = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bReady = false;
    _bStayTight = false;
    _ElapsedTime = 0.0f;
}

CAITeamAvoider::~CAITeamAvoider() {
    _RouteList.RemoveAll();
}

}  // namespace fswth
