#include "fswth/ai/CAIRoomManager.h"

#include "fswth/ai/CAITuning.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"

namespace fswth {


void CAIRoomManager::Setup() {
    ZeroList<CAICell *> *const pCells = CAICellmap::Get()._CellList;
    auto *const pFirst = pCells ? pCells->GetFirst() : nullptr;
    if (!pFirst)
        return;
    const unsigned int kDirtyCount = pFirst->info->GetDirtyCounter() + 1;
    for (auto *n = pFirst; n; n = n->next) {
        if (n->info->GetDirtyCounter() < kDirtyCount && n->info->IsIndoor()) {
            CAIRoom kRoom;
            kRoom.AddCell(n->info, kDirtyCount);
            _Rooms.Append(kRoom);
        }
    }
    for (auto *n = _Rooms.GetFirst(); n; n = n->next)
        n->info.Setup();
}

void CAIRoomManager::Update(float dt) {
    for (auto *n = _Rooms.GetFirst(); n; n = n->next)
        n->info.Update(dt);
}

void CAIRoomManager::Cleanup() {
    _Rooms.RemoveAll();
}

CAIRoom *CAIRoomManager::FindRoom(CAICell *pCell) {
    for (auto *n = _Rooms.GetFirst(); n; n = n->next)
        if (n->info._Cells.Find(pCell))
            return &n->info;
    return nullptr;
}

CAIRoom *CAIRoomManager::FindRoom(CAICellEdge *pEdge) {
    return FindRoom(pEdge->GetParentCell(nullptr));
}

CAIRoom *CAIRoomManager::FindRoom(const ZeroVector3 &kPoint) {
    CAICell *const pCell = CAICellmap::Get().GetCell(kPoint, nullptr, 2.0f);
    return pCell ? FindRoom(pCell) : nullptr;
}

CAIRoom *CAIRoomManager::FindOtherRoom(CAICellEdge *pEdge) {
    CAICell *const pOther = pEdge->_pOtherCell;
    return pOther ? FindRoom(pOther->GetEdge(pEdge->_OtherEdgeIndex)) : nullptr;
}

CAICellEdge *CAIRoomManager::FindPortal(CAIRoom *pSource, CAIRoom *pDest) {
    for (auto *n = pDest->_Portals.GetFirst(); n; n = n->next)
        if (FindOtherRoom(n->info) == pSource)
            return n->info;
    return nullptr;
}

CAIRoomManager &CAIRoomManager::Get() {
    static CAIRoomManager s_gAIRoomManager;
    return s_gAIRoomManager;
}

CAIRoom::CAIRoom(const CAIRoom &kCopyFrom) = default;

CAIRoomPosition::CAIRoomPosition(const CAIRoomPosition &kCopyFrom) = default;

void CAIRoom::Setup() {
    CAICellEdge *pCheckEdge = nullptr;
    const float snap = CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    const float spacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    // Two men on either side of every door, the second one behind the first
    for (auto *n = _Portals.GetFirst(); n; n = n->next) {
        CAICellEdge *const pEdge = n->info;
        CAIRoomPosition kPosition;
        kPosition._pEdge = pEdge;
        const ZeroVector3 vNormal = pEdge->GetNormal() * snap;
        const ZeroVector3 vNormal2 = pEdge->GetNormal() * spacing;
        const ZeroVector3 vEdge = pEdge->GetEdgeVector() * spacing * 0.5f;
        const auto AddPosition = [&](const ZeroVector3 &vPos) {
            if (!ContainsPoint(vPos))
                return;
            // A point without a cell keeps the edge of the one before, as the original does.
            CAICellmap::Get().GetEdgeDataNearPoint(vPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                    &pCheckEdge, nullptr, nullptr, nullptr);
            if (pCheckEdge && !pCheckEdge->IsNoOrder())
                kPosition._Pos.Append(vPos);
        };
        AddPosition(pEdge->_v1 + vNormal - vEdge);
        AddPosition(pEdge->_v2 + vNormal + vEdge);
        AddPosition(pEdge->_v1 + vNormal - vEdge + vNormal2);
        AddPosition(pEdge->_v2 + vNormal + vEdge + vNormal2);
        _Positions.Append(kPosition);
    }
    for (auto *n = _Windows.GetFirst(); n; n = n->next) {
        CAIRoomPosition kPosition;
        kPosition._pEdge = n->info;
        kPosition._Pos.Append((n->info->_v1 + n->info->_v2) * 0.5f + n->info->GetNormal() * snap);
        _Positions.Append(kPosition);
    }
}

void CAIRoom::AddCell(CAICell *pCell, unsigned int kDirtyCount) {
    _Cells.Append(pCell);
    pCell->SetDirtyCounter(kDirtyCount);
    for (unsigned char e = 0; e < pCell->GetEdgeCount(); e++) {
        CAICellEdge *const pEdge = pCell->GetEdge(e);
        if (pEdge->IsClosed())
            _Walls.Append(pEdge);
        if (pEdge->IsWindow())
            _Windows.Append(pEdge);
        if (pEdge->IsPortal())
            _Portals.Append(pEdge);
        CAICell *const pOther = pEdge->_pOtherCell;
        if (pOther && !pEdge->IsClosed() && !pEdge->IsPortal() && pOther->IsIndoor() &&
                pOther->GetDirtyCounter() < kDirtyCount && !pOther->GetEdge(pEdge->_OtherEdgeIndex)->IsPortal())
            AddCell(pOther, kDirtyCount);
    }
}

bool CAIRoom::ContainsPoint(const ZeroVector3 &kPoint) {
    for (auto *n = _Cells.GetFirst(); n; n = n->next)
        if (n->info->ContainsPoint(&kPoint, true, nullptr, false, 2.0f))
            return true;
    return false;
}

void CAIRoom::GetWindowsAndPortals(ZeroList<CAICellEdge *> &outList) {
    outList.RemoveAll();
    for (auto *n = _Windows.GetFirst(); n; n = n->next)
        outList.Append(n->info);
    for (auto *n = _Portals.GetFirst(); n; n = n->next)
        outList.Append(n->info);
}

CAIRoomPosition *CAIRoom::FindPosition(CAICellEdge *pEdge) {
    for (auto *n = _Positions.GetFirst(); n; n = n->next)
        if (n->info._pEdge == pEdge)
            return &n->info;
    return nullptr;
}

CAIRoomPosition *CAIRoom::FindPosition(const ZeroVector3 &vPos, int *pOutIndex) {
    ZeroList<CAICellEdge *> kEdges;
    GetWindowsAndPortals(kEdges);
    float fClosest = 1.0e20f;
    CAICellEdge *pClosest = nullptr;
    for (auto *n = kEdges.GetFirst(); n; n = n->next) {
        ZeroVector3 ip;
        ZeroPointRayDistance({vPos.x, n->info->GetPlane(), vPos.z}, n->info->_v1, n->info->_v2, ip);
        const float dx = ip.x - vPos.x, dz = ip.z - vPos.z;
        const float d = Zero_sqrt(dx * dx + dz * dz);
        if (d < fClosest) {
            fClosest = d;
            pClosest = n->info;
        }
    }
    if (!pClosest)
        return nullptr;
    for (auto *n = _Positions.GetFirst(); n; n = n->next) {
        if (n->info._pEdge != pClosest)
            continue;
        int i = 0;
        for (auto *p = n->info._Pos.GetFirst(); p; p = p->next, i++) {
            if (Zero_abs(p->info.x - vPos.x) <= 0.5f && Zero_abs(p->info.z - vPos.z) <= 0.5f) {
                if (pOutIndex)
                    *pOutIndex = i;
                return &n->info;
            }
        }
    }
    return nullptr;
}

CAIRoomManager::CAIRoomManager() = default;

CAIRoom::CAIRoom() = default;  // inlined

void CAIRoom::Update(float dt) {}

ZeroList<CAICell *> &CAIRoom::GetCells() {
    return _Cells;  // inlined
}

ZeroList<CAICellEdge *> &CAIRoom::GetWalls() {
    return _Walls;  // inlined
}

ZeroList<CAICellEdge *> &CAIRoom::GetWindows() {
    return _Windows;  // inlined
}

ZeroList<CAICellEdge *> &CAIRoom::GetPortals() {
    return _Portals;  // inlined
}

CAIRoomPosition::CAIRoomPosition() : _pEdge(nullptr) {}  // inlined

CAIRoomPosition::~CAIRoomPosition() = default;

CAIRoom::~CAIRoom() = default;

CAIRoomManager::~CAIRoomManager() = default;

}  // namespace fswth
