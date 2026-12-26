#include "fswth/ai/cellmap/CAICellmap.h"

#include <climits>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "engine/once.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAIDynamicCellEdge.h"
#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/import/leveldata.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroOBB.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

bool g_bUseCellGrid = true;
int g_CellmapDebugDisplay = -1;
bool g_AIDynamicCellActive = true;
static ZeroList<CAICellEdge *> *gOutEdges;
static float gRadius;
static bool bOpen;
static float s;
static float len;
static float StoEd;
static CAICellEdge *pEdge;
static bool gbSkipDynamics;
static CAICellEdge **g_ppOutEdge;
static ZeroVector3 *g_pOutNormal;
static ZeroVector3 *g_pOutIp;
int g_CellEdges;
bool g_bAIGetCellProfile;
bool g_bCellmapOBBTest;
static CCore *gpPathfindingCore;
static bool gbHumanPlayerCheck;
static unsigned int gDCount;
bool g_bCellmapGraphDisplay;
bool g_bCellmapGridDisplay;
bool g_bFloodFillDisplay;
static ZeroOBB gOBB;
static ZeroVector3 pe = ZeroVector3(0.0f, 0.0f, 0.0f);
static ZeroVector3 v1 = ZeroVector3(0.0f, 0.0f, 0.0f);
static ZeroVector3 v2 = ZeroVector3(0.0f, 0.0f, 0.0f);
static ZeroVector3 eN = ZeroVector3(0.0f, 0.0f, 0.0f);
static ZeroVector3 lN = ZeroVector3(0.0f, 0.0f, 0.0f);
static ZeroVector3 lineSeg = ZeroVector3(0.0f, 0.0f, 0.0f);
static ZeroVector3 g3DPos = ZeroVector3(0.0f, 0.0f, 0.0f);

namespace {

constexpr int kGridSize = 32;
constexpr float kGridScale = 0.03125f;
constexpr float kHeightThreshold = 2.0f;
constexpr float kFarAway = 9.9999996e+35f;

// Truncation as the processor's: what does not fit is INT_MIN
int ToInt(float value) {
    return value >= -2147483648.0f && value < 2147483648.0f ? static_cast<int>(value) : INT_MIN;
}

bool BlockedForPathfinder(CAICellEdge *edge) {
    return CGroupManager::Get().GroupDefContainsCore(gpPathfindingCore, edge->_BlockedGroup);
}

// Neither an opening to another cell nor a door
bool IsClosedEdge(const CAICellEdge *edge) {
    return !edge->_pOtherCell || (!(edge->_typeBits & 0x15) && edge->_typeBits);
}

float DistanceXZ(CAICellEdge *edge, const ZeroVector3 &pos) {
    ZeroVector3 on;
    ZeroPointRayDistance(ZeroVector3(pos.x, edge->_pParentCell->GetPlane(), pos.z), edge->_v1, edge->_v2, on);
    return Zero_sqrt((on.x - pos.x) * (on.x - pos.x) + (on.z - pos.z) * (on.z - pos.z));
}

bool SidesDiffer(const ZeroVector3 &normal, const ZeroVector3 &origin, const ZeroVector3 &a, const ZeroVector3 &b) {
    const bool behindA = (a.z - origin.z) * normal.z + (a.x - origin.x) * normal.x < 0.0f;
    const bool behindB = (b.x - origin.x) * normal.x + (b.z - origin.z) * normal.z < 0.0f;
    return behindA != behindB;
}

// The part FreeCircleFromClosedEdges and FreeCircleFromDynamicCellList have in common: moves pos out of the edges,
// one after the other, each time by the last edge of the list. Collides sorts edges out, Touches sees those in reach.
template <typename Collides, typename Touches>
void FreeCircle(ZeroVector3 &pos, float radius, ZeroList<CAICellEdge *> &edges, ZeroList<ZeroVector3> *constraints,
        Collides collides, Touches touches) {
    constexpr float kNone = 3.4028235e+38f;
    while (edges.GetCount()) {
        float minDist = kNone;
        CAICellEdge *minDistEdge = nullptr;
        ZeroVector3 minNormal;
        for (auto it = edges.GetHead(); it;) {
            CAICellEdge *edge = *it;
            if (!collides(edge) || radius + 0.2f < DistanceXZ(edge, pos)) {
                it++;
                edges.Remove(edge);
                continue;
            }
            touches(edge);
            const ZeroVector3 p0 = edge->_v1, p1 = edge->_v2;
            const ZeroVector3 along = ZeroVector3(p1.x - p0.x, p1.y - p0.y, p1.z - p0.z).GetNormalize();
            const ZeroVector3 perpN(0.0f - along.z, 0.0f, along.x);
            const float dx0 = pos.x - p0.x, dz0 = pos.z - p0.z, dx1 = pos.x - p1.x, dz1 = pos.z - p1.z;
            minDistEdge = edge;
            if ((0.0f - along.x) * dx0 + dz0 * (0.0f - along.z) > 0.0f) {  // before the edge
                if (dz0 * perpN.z + dx0 * perpN.x > 0.0f) {
                    const ZeroVector3 away(dx0, pos.y, dz0);
                    minDist = radius - Zero_sqrt(dx0 * dx0 + pos.y * pos.y + dz0 * dz0);
                    minNormal = away.GetNormalize();
                } else {
                    minNormal = ZeroVector3(0.0f - along.x, 0.0f, 0.0f - along.z);
                    minDist = radius - Zero_abs(minNormal.x * dx0 + minNormal.z * dz0);
                }
            } else if (const float past = dx1 * along.x + dz1 * along.z; past > 0.0f) {  // behind its end
                if (dz1 * perpN.z + dx1 * perpN.x > 0.0f) {
                    const ZeroVector3 away(dx1, pos.y, dz1);
                    minDist = radius - Zero_sqrt(dx1 * dx1 + pos.y * pos.y + dz1 * dz1);
                    minNormal = away.GetNormalize();
                } else {
                    minDist = radius - Zero_abs(past);
                    minNormal = ZeroVector3(along.x, 0.0f, along.z);
                }
            } else {  // beside it
                const float front = dz0 * perpN.z + dx0 * perpN.x;
                if (front > 0.0f) {
                    minDist = radius - front;
                } else {
                    const float behind = (0.0f - dz0) * perpN.z + (0.0f - dx0) * perpN.x;
                    minDist = radius <= behind ? -1.0f : behind + radius;
                }
                minNormal = perpN;
            }
            it++;
        }
        if (minDist == kNone)
            break;
        if (minDist >= 0.0f) {
            ZeroVector3 moveNormal = minNormal;
            for (auto it = constraints->GetHead(); it; it++) {
                const float dot = moveNormal.Dot(*it);
                if (dot > 0.0f)
                    moveNormal = (moveNormal - (*it).GetScale(dot)).GetNormalize();
            }
            pos.x += moveNormal.x * minDist;
            pos.y += moveNormal.y * minDist;
            pos.z += moveNormal.z * minDist;
            constraints->Append(ZeroVector3(0.0f - moveNormal.x, 0.0f - moveNormal.y, 0.0f - moveNormal.z));
        }
        edges.Remove(minDistEdge);
    }
}

}  // namespace

CAICellmap::CAICellmap()
        : _CellList(nullptr), _pCells(nullptr), _pEdges(nullptr), _pPeopleNodeGraph(nullptr),
          _pVehicleNodeGraph(nullptr), _bDecommitted(false), _bHideWeakCells(false), _LevelHeight(0.0f),
          _LevelWidth(0.0f) {}

void CAICellmap::Setup() {
    ZeroVector3 cellmapTL, cellmapBR;
    GetBounds(cellmapTL, cellmapBR);
    _LevelHeight = cellmapBR.z - cellmapTL.z;
    _LevelWidth = cellmapBR.x - cellmapTL.x;
    _bDecommitted = false;
    FillGrid();
    if (!_CellList->GetCount())
        return;
    _pPeopleNodeGraph = new CAILocalNodeGraph;
    for (auto it = _CellList->GetHead(); it; it++) {
        CAICell *cell = *it;
        _pPeopleNodeGraph->Build(cell);
        cell->Clean();
    }
    _pPeopleNodeGraph->BuildNeighbours();
    for (auto it = _DynamicCellList.GetHead(); it; it++)
        (*it)->CalcFootprint(true);
    char roadData[] = "RoadData";
    _pVehicleNodeGraph = new CAILocalNodeGraph;
    _pVehicleNodeGraph->BuildFromFile(roadData);
    _pVehicleNodeGraph->_PathGraph.BuildSegmentList();
}

void CAICellmap::FillGrid() {
    const float gsX = _LevelWidth * kGridScale, gsZ = _LevelHeight * kGridScale;
    for (auto it = _CellList->GetHead(); it; it++) {
        CAICell *cell = *it;
        ZeroVector3 tl, br;
        cell->GetBounds(tl, br);
        const float halfWidth = _LevelWidth * 0.5f, halfHeight = _LevelHeight * 0.5f;
        tl.x += halfWidth;
        br.x += halfWidth;
        tl.z += halfHeight;
        br.z += halfHeight;
        for (int row = 0; row < kGridSize; row++) {
            const float top = static_cast<float>(row) * gsZ;
            for (int column = 0; column < kGridSize; column++) {
                const float left = static_cast<float>(column) * gsX;
                if (left <= br.x && tl.x <= left + gsX && top <= br.z && tl.z <= top + gsZ)
                    _CellGrid[row][column].Prepend(cell);
            }
        }
    }
}

void CAICellmap::Cleanup() {
    delete _CellList;
    _CellList = nullptr;
    delete _pPeopleNodeGraph;
    _pPeopleNodeGraph = nullptr;
    delete _pVehicleNodeGraph;
    _pVehicleNodeGraph = nullptr;
    delete[] _pCells;
    _pCells = nullptr;
    delete[] _pEdges;
    _pEdges = nullptr;
    _DynamicCellList.DeleteAll();
    _DynamicCellEdges.DeleteAll();
    _LevelWidth = 0.0f;
    _LevelHeight = 0.0f;
    for (auto &row : _CellGrid)
        for (auto &square : row)
            square.RemoveAll();
    _bDecommitted = false;
}

void CAICellmap::Update(float) {
    if (!g_AIDynamicCellActive)
        return;
    bool dirty = false;
    int done = 0;
    for (auto it = _DynamicCellList.GetHead(); it; it++) {
        if (g_bLoadingBar)
            UpdateLoadingBar(-1.0f,
                    static_cast<float>(done++) / (static_cast<float>(_DynamicCellList.GetCount()) * 2.0f));
        CAIDynamicCell *cell = *it;
        if (cell->IsGraphDirty())
            cell->CalcFootprint(true);
        if (cell->IsGraphDirty())
            dirty = true;
    }
    if (!dirty && std::exchange(CAICell::_bMarked, false))
        for (auto it = _CellList->GetHead(); it && !dirty; it++)
            dirty = (*it)->IsGraphDirty();
    if (dirty)
        UpdateDirtyCells();
}

void CAICellmap::GetFullCellList(ZeroList<CAICell *> &outList) {
    for (auto it = _DynamicCellList.GetHead(); it; it++)
        outList.Prepend(*it);
    for (auto it = _CellList->GetHead(); it; it++)
        outList.Prepend(*it);
}

void CAICellmap::UpdateDirtyCells() {
    ZeroList<CAICell *> masterList;
    GetFullCellList(masterList);
    ZeroList<CCoverZone *> deleteZones;
    CRulesManager &rules = CRulesManager::Get();
    for (auto it = masterList.GetHead(); it; it++) {
        CAICell *cell = *it;
        if (!cell->IsGraphDirty())
            continue;
        for (unsigned char i = 0; i < cell->GetEdgeCount(); i++) {
            CAICellEdge *edge = cell->GetEdge(i);
            CCoverZone *zone = edge->_pCoverZone;
            rules._CoverZones.Remove(zone);
            if (!zone)
                continue;
            if (!deleteZones.Find(zone))
                deleteZones.Prepend(zone);
            for (auto eit = zone->_Edges.GetHead(); eit; eit++)
                (*eit)->_pCoverZone = nullptr;
            edge->_pCoverZone = nullptr;
        }
    }
    deleteZones.DeleteAll();
    CRulesCache::FlushAll();
    int done = 0;
    for (auto it = masterList.GetHead(); it; it++) {
        if (g_bLoadingBar)
            UpdateLoadingBar(-1.0f,
                    static_cast<float>(done++) / (static_cast<float>(masterList.GetCount()) * 2.0f) + 0.5f);
        CAICell *cell = *it;
        if (!cell->IsGraphDirty())
            continue;
        CAILocalNodeGraph::UpdateNeighbourVisibility(cell);
        rules.BuildCoverZonesFromCell(cell);
        cell->Clean();
    }
    _bDecommitted = true;
}

CAICellmap &CAICellmap::Get() {
    return fsw::Once([]() -> auto & {
        static CAICellmap Cellmap;
        return Cellmap;
    });
}

CAICell *CAICellmap::FindCellByName(CRC kName) {
    ZeroList<CAICell *> cells;
    GetFullCellList(cells);
    for (auto it = cells.GetHead(); it; it++)
        if ((*it)->GetName() == kName)
            return *it;
    return nullptr;
}

CAICellEdge *CAICellmap::FindEdgeByName(CRC kName) {
    ZeroList<CAICell *> cells;
    GetFullCellList(cells);
    for (auto it = cells.GetHead(); it; it++)
        for (unsigned char i = 0; i < (*it)->GetEdgeCount(); i++)
            if (CAICellEdge *edge = (*it)->GetEdge(i); edge->_Name == kName)
                return edge;
    return nullptr;
}

// The original's table of texts is empty.
char *CAICellmap::ErrorStringFromCode(CAICellmap::TLoadError) {
    static char text[1] = "";
    return text;
}

CAICellmap::TLoadError CAICellmap::Load(char *pFilename) {
    import::CellMap map;
    {
        const ZeroFile kFile(pFilename, "br");
        const int size = kFile.Size();
        if (size <= 0)
            return ERR_FILENOTFOUND;
        std::vector<unsigned char> bytes(static_cast<size_t>(size));
        kFile.Read(bytes.data(), 1, size);
        if (!map.read(import::Bytes(bytes.data(), bytes.size())))
            return ERR_FILEFORMATSYNTAX;
    }
    Create(map);
    return ERR_NONE;
}

void CAICellmap::Create(const import::CellMap &map) {
    delete _CellList;
    _CellList = new ZeroList<CAICell *>;
    size_t edgeCount = 0;
    for (const auto &cell : map.cells)
        edgeCount += cell.edges.size();
    _pCells = new CAICell[map.cells.size()];
    _pEdges = new CAICellEdge[edgeCount];
    for (size_t i = 0; i < map.cells.size(); i++) {
        CAICell *cell = &_pCells[i];
        cell->_Flags = map.cells[i].flags;
        cell->Dirty();
        cell->_Plane = map.cells[i].plane;
        cell->SetName(CRC(map.cells[i].name.c_str()));
        if (cell->IsPortal() || cell->IsStairs())
            cell->_Flags |= AICell::INDOOR;
        _CellList->Prepend(cell);
    }
    CAICellEdge *edge = _pEdges;
    for (size_t i = 0; i < map.cells.size(); i++) {
        CAICell *cell = &_pCells[i];
        int index = 0;
        for (const auto &source : map.cells[i].edges) {
            char suffix[16];
            std::snprintf(suffix, sizeof(suffix), "_%d", index++);
            CRC name = cell->GetName();
            name.Append(suffix);
            edge->Init(source.flags, source.parameter, 0, cell);
            edge->_Name = name;
            cell->AddEdge(edge);
            edge->_pOtherCell = source.cell < 0 ? nullptr : &_pCells[source.cell];
            edge->_v1 = ZeroVector3(source.a.x, cell->GetPlane(), source.a.y);
            edge->_v2 = ZeroVector3(source.b.x, cell->GetPlane(), source.b.y);
            edge++;
        }
    }
    for (auto it = _CellList->GetHead(); it; it++) {
        CAICell *cell = *it;
        for (int i = 0; i < cell->_EdgeArray.GetCount(); i++)
            if (CAICellEdge *e = cell->_EdgeArray[i]; e->_pOtherCell && cell < e->_pOtherCell)
                cell->Link(e->_pOtherCell, e);
    }
}

CAIDynamicCell *CAICellmap::CreateDynamicCell(CAIDynamicCellPrototype *pPrototype, const ZeroMatrix &kMatrix,
        CRC kInstanceName, float fPlaneShift) {
    if (!pPrototype)
        return nullptr;
    ZeroList<CAIDynamicCellEdge *> edges;
    CAIDynamicCell *cell = new CAIDynamicCell;
    cell->SetName(kInstanceName);
    for (int i = 0; i < pPrototype->GetEdgeCount(); i++) {
        const CAIDynamicCellPrototype::CEdge *source = pPrototype->GetEdgeByIndex(i);
        // The edge runs the other way round here, so its corners change places.
        const int flags = source->_eFlags;
        int bits = flags & 0x33ff;
        if (flags & AICellEdge::CORNER_HI)
            bits |= AICellEdge::CORNER_LO;
        else if (flags & AICellEdge::CORNER_NOT_HI)
            bits |= AICellEdge::CORNER_NOT_LO;
        if (flags & AICellEdge::CORNER_LO)
            bits |= AICellEdge::CORNER_HI;
        else if (flags & AICellEdge::CORNER_NOT_LO)
            bits |= AICellEdge::CORNER_NOT_HI;
        auto *edge = new CAIDynamicCellEdge(static_cast<unsigned short>(bits), source->_fHeight, 0, cell);
        _DynamicCellEdges.Append(edge);
        edge->_v1 = source->_akNodes[1];
        edge->_v1.y += fPlaneShift;
        edge->_v2 = source->_akNodes[0];
        edge->_v2.y += fPlaneShift;
        edge->_Name = source->_kName;
        edges.Prepend(edge);
    }
    for (auto it = edges.GetHead(); it; it++)
        cell->AddEdge(*it);
    cell->SetMatrix(kMatrix, nullptr);
    _DynamicCellList.Prepend(cell);
    return cell;
}

bool CAICellmap::LoadDynamicCell(char *pMeshName, char *pCellName, ZeroMatrix &matrix, CAIDynamicCell **ppOutCell) {
    if (ppOutCell)
        *ppOutCell = nullptr;
    char filename[136];
    std::strncpy(filename, pMeshName, 0x80);
    filename[0x80] = 0;
    char *extension = std::strstr(filename, ".msh");
    if (!extension)
        return false;
    std::strcpy(extension, ".bpc");
    const ZeroFile file(filename, "b");
    if (file.Eof())
        return false;
    ZeroList<CAIDynamicCellEdge *> edges;
    CAIDynamicCell *cell = new CAIDynamicCell;
    cell->SetName(CRC(pCellName));
    int count = 0;
    file.Read32(&count, 4, 1);
    for (int i = 0; i < count; i++) {
        struct {
            float x2, z2, x1, z1;
            unsigned short flags, unused;
            float weight;
        } record;
        file.Read32(&record, sizeof(record), 1);
        auto *edge = new CAIDynamicCellEdge(record.flags, record.weight, static_cast<unsigned char>(i), cell);
        edge->_v1 = ZeroVector3(record.x1, 0.0f, record.z1);
        edge->_v2 = ZeroVector3(record.x2, 0.0f, record.z2);
        edges.Prepend(edge);
    }
    for (auto it = edges.GetHead(); it; it++)
        cell->AddEdge(*it);
    cell->SetMatrix(matrix, nullptr);
    _DynamicCellList.Prepend(cell);
    if (ppOutCell)
        *ppOutCell = cell;
    return true;
}

void CAICellmap::HideWeakCells() {
    _bHideWeakCells = true;
}

void CAICellmap::UnHideWeakCells() {
    _bHideWeakCells = false;
}

bool CAICellmap::IsHidingWeakCells() {
    return _bHideWeakCells;
}

bool CAICellmap::FatLineCellCollides(CAICell *, ZeroVector3 *lS, ZeroVector3 *lE, float width,
        CAICellEdge **ppOutEdge, CCore *pEdgePermission) {
    const ZeroVector3 axisV = ZeroVector3(lE->x - lS->x, lE->y - lS->y, lE->z - lS->z).GetNormalize();
    const float half = width * 0.5f;
    const ZeroVector3 normal(half * (0.0f - axisV.z), half * 0.0f, half * axisV.x);
    ZeroVector3 eS = *lS + normal, eE = *lE + normal;
    CAICell *cell = GetCell(eS, nullptr, kHeightThreshold);
    if (cell && LineCellCollides(cell, &eS, &eE, nullptr, nullptr, ppOutEdge, false, nullptr, nullptr,
                        pEdgePermission, false))
        return true;
    eS = *lS - normal;
    eE = *lE - normal;
    cell = GetCell(eS, nullptr, kHeightThreshold);
    return cell && LineCellCollides(cell, &eS, &eE, nullptr, nullptr, ppOutEdge, false, nullptr, nullptr,
                           pEdgePermission, false);
}

bool CAICellmap::LineCellCollides(CAICell *pCell, const ZeroVector3 *lS, const ZeroVector3 *lE, ZeroVector3 *pOutIp,
        ZeroVector3 *pOutNormal, CAICellEdge **ppOutEdge, bool bAllowPortals, ZeroList<CAICell *> *pOutCellList,
        CAICell *pCellToSkipInAssert, CCore *pEdgePermission, bool bSkipDynamics) {
    g_ppOutEdge = ppOutEdge;
    gpPathfindingCore = pEdgePermission;
    gbSkipDynamics = bSkipDynamics;
    g_pOutNormal = pOutNormal;
    g_pOutIp = pOutIp;
    if (!pCell || !pCell->ContainsPoint(lS, true, pCellToSkipInAssert, false, kHeightThreshold))
        return false;
    const ZeroVector3 nlS(lS->x, 0.0f, lS->z), nlE(lE->x, 0.0f, lE->z);
    return LineCellCollides_(pCell, &nlS, &nlE, nullptr, bAllowPortals, pOutCellList);
}

bool CAICellmap::LineCellCollides_(CAICell *pCell, const ZeroVector3 *lS, const ZeroVector3 *lE, CAICell *pLastCell,
        bool bAllowPortals, ZeroList<CAICell *> *pOutCellList) {
    eN = ZeroVector3(0.0f, 0.0f, 0.0f);
    lN = ZeroVector3(0.0f, 0.0f, 0.0f);
    if (pOutCellList)
        pOutCellList->Prepend(pCell);
    for (auto it = pCell->GetFullEdgeList().GetHead(); it; it++) {
        pEdge = *it;
        if (pEdge->IsDynamic()) {
            if ((pEdge->GetParentCell(nullptr)->IsWeak() && _bHideWeakCells) || gbSkipDynamics ||
                    !pEdge->GetParentCell(nullptr)->IsActive())
                continue;
        }
        if (!pEdge->IsParent(pCell))
            continue;
        v1 = pEdge->_v1;
        v2 = pEdge->_v2;
        pe = v2 - v1;
        eN.x = 0.0f - pe.z;
        eN.z = pe.x;
        if (pLastCell && pLastCell == pEdge->_pOtherCell)
            continue;
        bOpen = pEdge->_pOtherCell && !BlockedForPathfinder(pEdge) && !(pEdge->_typeBits & AICellEdge::STAIRS);
        if (bAllowPortals) {
            if (pEdge->_typeBits & AICellEdge::STAIRS)
                bOpen = true;
            else if (pEdge->_typeBits & 0x15)
                bOpen = !(pEdge->_typeBits & AICellEdge::DOOR_CLOSED);
        }
        if (!SidesDiffer(eN, v1, *lS, *lE))
            continue;
        lineSeg = *lE - *lS;
        lN.x = 0.0f - lineSeg.z;
        lN.z = lineSeg.x;
        if (!SidesDiffer(lN, *lS, v1, v2))
            continue;
        CAICellEdge *const edge = pEdge;
        const ZeroVector3 toS = *lS - v1, toE = *lE - v1;
        StoEd = Zero_abs(eN.x * toS.x + eN.y * toS.y + eN.z * toS.z);
        len = Zero_abs(eN.x * toE.x + eN.y * toE.y + eN.z * toE.z) + StoEd;
        s = len != 0.0f ? StoEd / len : 0.0f;
        const ZeroVector3 ip = lS->GetInterpolate(*lE, s);
        if (bOpen && len != 0.0f) {
            if (!ip.NearlyEquals(*lE, 0.001f) &&
                    LineCellCollides_(edge->_pOtherCell, &ip, lE, pCell, bAllowPortals, pOutCellList))
                return true;
            continue;
        }
        if (g_pOutIp)
            *g_pOutIp = ip;
        if (g_pOutNormal)
            *g_pOutNormal = ZeroVector3(eN.x, 0.0f, eN.z).GetNormalize();
        if (g_ppOutEdge)
            *g_ppOutEdge = edge;
        return true;
    }
    return false;
}

bool CAICellmap::IntersectCircle(const ZeroVector3 &Center, float Radius, ZeroList<CAICellEdge *> &outList,
        CAICell *pSourceCell) {
    gDCount++;
    g3DPos = Center;
    gRadius = Radius;
    gOutEdges = &outList;
    if (!pSourceCell)
        pSourceCell = GetCell(Center, nullptr, kHeightThreshold);
    if (!pSourceCell)
        return false;
    FindEdgesInCircle(pSourceCell);
    return outList.GetCount() != 0;
}

void CAICellmap::FindEdgesInCircle(CAICell *pCurrCell) {
    if (pCurrCell->GetDirtyCounter() == gDCount || (pCurrCell->IsWeak() && _bHideWeakCells))
        return;
    pCurrCell->SetDirtyCounter(gDCount);
    for (int i = 0; i < pCurrCell->_EdgeArray.GetCount(); i++) {
        CAICellEdge *edge = pCurrCell->_EdgeArray[i];
        if (DistanceXZ(edge, g3DPos) > gRadius + 0.2f || Zero_abs(g3DPos.y - pCurrCell->GetPlane()) > 2.0f)
            continue;
        if ((IsClosedEdge(edge) || BlockedForPathfinder(edge) || (gbHumanPlayerCheck && edge->IsHumanBlocked())) &&
                edge->GetParentCell(nullptr)->IsActive())
            gOutEdges->Prepend(edge);
        if (edge->_pOtherCell)
            FindEdgesInCircle(edge->_pOtherCell);
    }
    for (auto it = pCurrCell->GetDynamicCellList().GetHead(); it; it++)
        FindEdgesInCircle(*it);
}

bool CAICellmap::IntersectOBB(ZeroOBB &kOBB, ZeroList<CAICellEdge *> &outList, CAICell *pSourceCell) {
    gDCount++;
    gOBB = kOBB;
    g3DPos = ZeroVector3(kOBB.posit___);
    gOutEdges = &outList;
    if (!pSourceCell)
        pSourceCell = GetCell(g3DPos, nullptr, kHeightThreshold);
    if (!pSourceCell)
        return false;
    FindEdgesInOBB(pSourceCell, true);
    return outList.GetCount() != 0;
}

void CAICellmap::FindEdgesInOBB(CAICell *pCurrCell, bool bRecurse) {
    if (bRecurse) {
        if (pCurrCell->GetDirtyCounter() == gDCount)
            return;
        pCurrCell->SetDirtyCounter(gDCount);
    }
    for (int i = 0; i < pCurrCell->_EdgeArray.GetCount(); i++) {
        CAICellEdge *edge = pCurrCell->_EdgeArray[i];
        ZeroVector3 normal;
        if (!(gOBB.RayBoxHit(edge->_v1, edge->_v2, normal) <= 1.0f) &&
                !(gOBB.RayBoxHit(edge->_v2, edge->_v1, normal) <= 1.0f) && !gOBB.PointInBox(edge->_v1))
            continue;
        if ((IsClosedEdge(edge) || BlockedForPathfinder(edge) || (gbHumanPlayerCheck && edge->IsHumanBlocked())) &&
                edge->GetParentCell(nullptr)->IsActive())
            gOutEdges->Prepend(edge);
        if (edge->_pOtherCell && bRecurse)
            FindEdgesInOBB(edge->_pOtherCell, true);
    }
    for (auto it = pCurrCell->GetDynamicCellList().GetHead(); it; it++)
        FindEdgesInOBB(*it, bRecurse);
}

// Tests against the box of the last IntersectOBB, as the original does: this function doesn't set it.
bool CAICellmap::IntersectOBBAccurate(ZeroOBB &kOBB, ZeroList<CAICellEdge *> &outList) {
    ZeroList<ZeroPoint<int>> kGridList;
    FindGridSquaresInOBB(kOBB, kGridList);
    gOutEdges = &outList;
    for (auto it = kGridList.GetHead(); it; it++) {
        // The squares of a row go up to 32, which is the next row's first in memory.
        const int square = (*it).y * kGridSize + (*it).x;
        if (square < 0 || square >= kGridSize * kGridSize)
            continue;
        for (auto cit = _CellGrid[square / kGridSize][square % kGridSize].GetHead(); cit; cit++)
            FindEdgesInOBB(*cit, false);
    }
    return outList.GetCount() != 0;
}

// Scan conversion of the box's base: in each row of the grid from the edge that comes down on the left to the one on
// the right.
void CAICellmap::FindGridSquaresInOBB(const ZeroOBB &kOBB, ZeroList<ZeroPoint<int>> &outList) {
    const ZeroVector3 front(kOBB.front___), up = ZeroVector3(kOBB.up___).GetScale(0.0f), right(kOBB.right___);
    const ZeroVector3 posit = ZeroVector3(kOBB.posit___);
    const auto corner = [&](float f, float r) {
        return ZeroVector3(front.x * f + right.x * r + up.x + posit.x, front.y * f + r * right.y + up.y + posit.y,
                front.z * f + right.z * r + up.z + posit.z);
    };
    const float sx = kOBB.size.x, sz = kOBB.size.z;
    const ZeroVector3 quad[4] = {corner(0.0f - sx, 0.0f - sz), corner(sx, 0.0f - sz), corner(sx, sz),
            corner(0.0f - sx, sz)};
    const float gsx = _LevelWidth * kGridScale, gsz = _LevelHeight * kGridScale;
    int top = -1, bottomVert = -1, scan = 1000000, bottomScan = -1000000;
    for (int i = 0; i < 4; i++) {
        const int row = ToInt((quad[i].z + _LevelHeight * 0.5f) * (1.0f / gsz));
        if (row <= scan) {
            scan = row;
            if (top == -1 || quad[i].z < quad[top].z)
                top = i;
        }
        if (row >= bottomScan) {
            bottomScan = row;
            if (bottomVert == -1 || quad[bottomVert].z < quad[i].z)
                bottomVert = i;
        }
    }
    if (scan < 0)
        scan = 0;
    if (bottomScan > kGridSize - 2)
        bottomScan = kGridSize - 1;
    const float scanY = quad[top].y;
    const float half = _LevelWidth * 0.5f;
    const auto column = [&](const ZeroVector3 &p) { return ToInt((half + p.x) / gsx); };
    const auto meets = [](const ZeroVector3 &a, const ZeroVector3 &b) {
        return Zero_abs(a.x - b.x) <= 0.05f && Zero_abs(a.z - b.z) <= 0.05f;
    };
    int leftT = top, leftB = (top + 3) & 3, rightT = top, rightB = (top + 1) & 3;
    do {
        const float zT = static_cast<float>(scan) * gsz - _LevelHeight * 0.5f;
        const ZeroVector3 aT(_LevelWidth * -0.5f, scanY, zT), bT(half, scanY, zT);
        const ZeroVector3 aB(aT.x, scanY, zT + gsz), bB(half, scanY, zT + gsz);
        int scanLeft = kGridSize + 1, scanRight = -1;
        // Follows one side down to this row's lower line and widens the row's range.
        const auto side = [&](int &vertT, int &vertB, int step, auto widen, auto set) {
            ZeroVector3 ipScanT, ipQuadT, ipScanB, ipQuadB;
            ZeroRayRayDistance(aT, bT, quad[vertT], quad[vertB], ipScanT, ipQuadT);
            const bool hitTop = meets(ipScanT, ipQuadT);
            if (hitTop)
                set(column(ipQuadT));
            for (;;) {
                ZeroRayRayDistance(aB, bB, quad[vertT], quad[vertB], ipScanB, ipQuadB);
                if (meets(ipScanB, ipQuadB)) {
                    widen(column(ipQuadB));
                    return;
                }
                if (!hitTop && ipScanT.z <= ipQuadB.z) {
                    set(column(ipQuadB));
                    return;
                }
                if (vertB == bottomVert)
                    return;
                vertT = vertB;
                vertB = (vertB + step) & 3;
            }
        };
        side(leftT, leftB, 3, [&](int x) { scanLeft = x <= scanLeft ? x : scanLeft; }, [&](int x) { scanLeft = x; });
        side(rightT, rightB, 1, [&](int x) { scanRight = scanRight < x ? x : scanRight; },
                [&](int x) { scanRight = x; });
        if (scanLeft < 0)
            scanLeft = 0;
        if (scanRight > kGridSize - 1)
            scanRight = kGridSize;
        for (int x = scanLeft; x <= scanRight; x++)
            outList.Append(ZeroPoint<int>(x, scan));
    } while (++scan <= bottomScan);
}

void CAICellmap::FindEdgesInCircleSingleCell(CAICell *pCurrCell) {
    for (int i = 0; i < pCurrCell->_EdgeArray.GetCount(); i++)
        if (CAICellEdge *edge = pCurrCell->_EdgeArray[i]; DistanceXZ(edge, g3DPos) <= gRadius + 0.2f)
            gOutEdges->Prepend(edge);
}

bool CAICellmap::FreeCircleFromClosedEdges(ZeroVector3 pos, float radius, ZeroVector3 &newPos, CAICell *pCurrCell,
        ZeroList<ZeroVector3> *constraints, bool bOpaquePortalEdges, CCore *pCore, bool bHumanPlayerCheck) {
    gpPathfindingCore = pCore;
    gbHumanPlayerCheck = bHumanPlayerCheck;
    ZeroList<CAICellEdge *> edges;
    if (!IntersectCircle(pos, radius, edges, pCurrCell))
        return false;
    FreeCircle(
            pos, radius, edges, constraints,
            [&](CAICellEdge *edge) {
                return BlockedForPathfinder(edge) || (edge->IsCollidable(bOpaquePortalEdges) &&
                                                             (!edge->IsHumanBlocked() || bHumanPlayerCheck));
            },
            [](CAICellEdge *) {});
    newPos = pos;
    return true;
}

// The cells of vehicles also run over the enemies they reach.
bool CAICellmap::FreeCircleFromDynamicCellList(CPhysicalCharacter *pChar, ZeroVector3 pos, float radius,
        ZeroVector3 &newPos, ZeroList<CAIDynamicCell *> &dynList, ZeroList<ZeroVector3> *constraints) {
    ZeroList<CAICellEdge *> edges;
    gDCount++;
    gRadius = radius;
    g3DPos = pos;
    gOutEdges = &edges;
    for (auto it = dynList.GetHead(); it; it++)
        FindEdgesInCircleSingleCell(*it);
    gOutEdges = nullptr;
    if (!edges.GetCount())
        return false;
    FreeCircle(
            pos, radius, edges, constraints, [](CAICellEdge *) { return true; },
            [pChar](CAICellEdge *edge) {
                CAICell *cell = edge->GetParentCell(nullptr);
                if (!cell->IsDynamic())
                    return;
                ZeroObject *object = static_cast<CAIDynamicCell *>(cell)->_pObject;
                if (!(object->GetTypeID() == CVehicle::GetRttiTypeID()))
                    return;
                CAIVehicle *vehicle = static_cast<CVehicle *>(object)->_pAIVehicle;
                CHuman *owner = pChar->_pOwner;
                CAISoldier *soldier = owner->_pAISoldier;
                const bool inVehicle =
                        owner->IsEnteringVehicle() || owner->IsExitingVehicle() || owner->IsRidingInVehicle();
                if (!vehicle->IsHostileTo(*soldier) || inVehicle)
                    return;
                const bool slow = CRulesManager::Get()._bSlowDeath[soldier->_Side] && soldier->_pSoldier->GetSoldier();
                soldier->SetDamageState(slow ? DMG_IMMOBILE : DMG_DEAD, vehicle->_pCore, true, DAMAGE_ST_TANKCRUSH);
            });
    newPos = pos;
    return true;
}

// The bounds are the same on both sides of the origin.
void CAICellmap::GetBounds(ZeroVector3 &outTL, ZeroVector3 &outBR) {
    float top = kFarAway, left = kFarAway, bottom = 0.0f - kFarAway, right = 0.0f - kFarAway;
    for (auto it = _CellList->GetHead(); it; it++) {
        ZeroVector3 ctl, cbr;
        (*it)->GetBounds(ctl, cbr);
        if (ctl.x < left)
            left = ctl.x;
        if (right < cbr.x)
            right = cbr.x;
        if (ctl.z < top)
            top = ctl.z;
        if (bottom < cbr.z)
            bottom = cbr.z;
    }
    outTL = ZeroVector3(left < 0.0f - right ? left : 0.0f - right, 0.0f, 0.0f - bottom <= top ? 0.0f - bottom : top);
    outBR = ZeroVector3(0.0f - left < right ? right : 0.0f - left, 0.0f, 0.0f - top < bottom ? bottom : 0.0f - top);
}

CAICell *CAICellmap::GetCell(const ZeroVector3 &point, CAICell *pSkip, float fHeightThresh) {
    ZeroList<CAICell *> *cells = _CellList;
    if (g_bUseCellGrid) {
        const int x = ToInt((_LevelWidth * 0.5f + point.x) / (_LevelWidth * kGridScale));
        const int z = ToInt((_LevelHeight * 0.5f + point.z) / (_LevelHeight * kGridScale));
        if (x >= 0 && x < kGridSize && z >= 0 && z < kGridSize)
            cells = &_CellGrid[z][x];
    }
    for (auto it = cells->GetHead(); it; it++)
        if (*it != pSkip && (*it)->ContainsPoint(&point, true, pSkip, false, fHeightThresh))
            return *it;
    return nullptr;
}

float CAICellmap::MeasureAngle(CAICellEdge *pEdge1, CAICellEdge *pEdge2, bool hiV) {
    ZeroVector3 a(pEdge1->_v2.x - pEdge1->_v1.x, 0.0f, pEdge1->_v2.z - pEdge1->_v1.z);
    ZeroVector3 b(pEdge2->_v1.x - pEdge2->_v2.x, 0.0f, pEdge2->_v1.z - pEdge2->_v2.z);
    const float angle = CCWVectorAngleDiff(a, b);
    return hiV ? angle : 6.2831855f - angle;
}

CAICellEdge *CAICellmap::FindSharedClosedEdge(CAICell *pCell, CAICellEdge *pStart, bool hiV, CAICell **ppOutCell,
        ZeroVector3 *pDynamicSource) {
    const auto neighbour = [hiV](CAICell *cell, int index) {
        const int count = cell->_EdgeArray.GetCount();
        const int next = hiV ? (index < count - 1 ? index + 1 : 0) : (index ? index : count) - 1;
        return cell->_EdgeArray[static_cast<unsigned char>(next)];
    };
    CAICellEdge *edge = neighbour(pCell, pStart->_Index);
    CAICell *cell = pCell;
    do {
        if (IsClosedEdge(edge)) {
            if (ppOutCell)
                *ppOutCell = cell;
            if (pDynamicSource) {
                ZeroVector3 movePoint;
                pStart->ComputeMovePoint(edge, hiV, CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE, movePoint);
                CAICellEdge *hit = nullptr;
                if (FatLineCellCollides(pStart->GetParentCell(nullptr), pDynamicSource, &movePoint,
                            CAITuning::Get().FORMATION_LINEFORMATIONSPACING, &hit, nullptr))
                    return hit;
            }
            return edge;
        }
        CAICell *other = edge->_pOtherCell;
        if (other->_EdgeArray.GetCount() < edge->_OtherEdgeIndex)
            return nullptr;
        edge = neighbour(other, other->_EdgeArray[edge->_OtherEdgeIndex]->_Index);
        cell = other;
    } while (cell != pCell);
    return nullptr;
}

bool CAICellmap::IsPortalCorner(CAICellEdge *pEdgeA, CAICellEdge *pEdgeB, bool) {
    return !pEdgeA->IsStairs() && pEdgeB->IsStairs();
}

bool CAICellmap::IsCorner(CAICellEdge *pEdgeA, CAICellEdge *pEdgeB, bool hiV) {
    if (pEdgeA->IsForceCorner(hiV) && !pEdgeA->IsLowerCover())
        return true;
    if (pEdgeA->IsForceNotCorner(hiV) || pEdgeA->IsDynamic() || pEdgeA->IsStairs())
        return false;
    const float angle = MeasureAngle(pEdgeA, pEdgeB, hiV);
    if (angle > 3.0915928f && !pEdgeA->IsStairs() && pEdgeB->IsStairs())
        return true;
    if (angle > 3.1515927f && angle > CAITuning::Get().CELLMAP_COLLINEARWALLTHRESHOLD)
        return !pEdgeA->IsLowerCover();
    return angle > 3.1315928f && pEdgeA->IsLowerCover() != pEdgeB->IsLowerCover();
}

CAICellmap::TPosCode CAICellmap::CalculatePositionCode(const ZeroVector3 *, CAICell *pCell, CAICellEdge *edge,
        float dToEdge, bool hiV, float dToV, CAICellEdge **ppOutEdge) {
    if (ppOutEdge)
        *ppOutEdge = nullptr;
    if (!edge)
        return POS_OPEN;
    if (edge->IsNoOrder())
        return POS_NOORDER;
    if (!edge->_typeBits || edge->IsWorldEdge() || dToEdge >= CAITuning::Get().CELLMAP_WALLORDERTHRESHOLD)
        return POS_OPEN;
    if (edge->IsCornerLink() && !edge->IsDynamic()) {
        if (ppOutEdge)
            *ppOutEdge = FindSharedClosedEdge(pCell, edge, hiV, nullptr, nullptr);
        return POS_CORNER;
    }
    if (dToV < CAITuning::Get().CELLMAP_CORNERORDERTHRESHOLD) {
        CAICellEdge *shared = FindSharedClosedEdge(pCell, edge, hiV, nullptr, nullptr);
        if (ppOutEdge)
            *ppOutEdge = shared;
        if (shared && IsCorner(edge, shared, hiV))
            return POS_CORNER;
    }
    if (edge->IsWindow())
        return POS_WINDOW;
    if (edge->IsStairs())
        return POS_STAIRS;
    return edge->IsCubbyHole() ? POS_CUBBY : POS_WALL;
}

void CAICellmap::GetEdgeProximityData(ZeroVector3 &point, CAICellEdge *edge, bool *pbOutHighVertex,
        ZeroVector3 **ppOutClosestVertex, float &outDistanceToVertex) {
    const float vd1 = (point - edge->_v1).GetLength(), vd2 = (point - edge->_v2).GetLength();
    *pbOutHighVertex = !(vd1 < vd2);
    *ppOutClosestVertex = vd1 < vd2 ? &edge->_v1 : &edge->_v2;
    outDistanceToVertex = vd1 < vd2 ? vd1 : vd2;
}

bool CAICellmap::GetEdgeDataNearPoint(const ZeroVector3 &point, const ZeroVector3 *pSource, CAICell *pCell,
        float *pOutDistanceToVert, ZeroVector3 **ppOutVert, CAICellEdge **ppOutConnectedEdge,
        float *pOutDistanceToEdge, CAICellEdge **ppOutEdge, CAICellmap::TPosCode *pOutPositionCode,
        bool *pbOutHighVertex, ZeroVector3 *pOutPointOnEdge) {
    ZeroVector3 testP = point;
    if (!pCell)
        pCell = GetCell(testP, nullptr, kHeightThreshold);
    if (!pCell || !pCell->_EdgeArray.GetCount())
        return false;
    CAICellEdge *closest = nullptr;
    float closestD = kFarAway;
    ZeroVector3 finalClosestP;
    for (auto it = pCell->GetFullEdgeList().GetHead(); it; it++) {
        CAICellEdge *edge = *it;
        if (!IsClosedEdge(edge) || (edge->IsDynamic() && !edge->GetParentCell(nullptr)->IsActive()))
            continue;
        ZeroVector3 closestP;
        const float d = edge->Distance(testP, &closestP);
        if (d < closestD) {
            closest = edge;
            closestD = d;
            finalClosestP = closestP;
        }
    }
    ZeroVector3 *vert = nullptr;
    float dToV = kFarAway;
    bool hiV = false;
    if (closest) {
        GetEdgeProximityData(testP, closest, &hiV, &vert, dToV);
    } else {
        closestD = kFarAway;
        finalClosestP = ZeroVector3(kFarAway, kFarAway, kFarAway);
    }
    if (pOutDistanceToEdge)
        *pOutDistanceToEdge = closestD;
    if (ppOutEdge)
        *ppOutEdge = closest;
    if (pOutPointOnEdge)
        *pOutPointOnEdge = finalClosestP;
    if (pOutDistanceToVert)
        *pOutDistanceToVert = dToV;
    if (ppOutVert)
        *ppOutVert = vert;
    if (pbOutHighVertex)
        *pbOutHighVertex = hiV;
    CAICellEdge *connected = nullptr;
    const TPosCode code = CalculatePositionCode(pSource, closest ? closest->GetParentCell(nullptr) : nullptr, closest,
            closestD, hiV, dToV, &connected);
    if (pOutPositionCode)
        *pOutPositionCode = code;
    if (ppOutConnectedEdge)
        *ppOutConnectedEdge = connected;
    return true;
}

// Can the wall be followed from the source to the destination, and which way round is shorter
bool CAICellmap::TraceWall(CAICellEdge *pSourceEdge, ZeroVector3 *pSourcePoint, CAICellEdge *pDestEdge,
        ZeroVector3 *pDestPoint, float maxDistance, bool bAllowWindows, bool bAllowDoors, bool *pOutShortestDir,
        bool bStraightOnly) {
    if (!pSourceEdge)
        return false;
    if (pSourceEdge == pDestEdge) {
        if (pOutShortestDir) {
            const ZeroVector3 dir = (*pDestPoint - *pSourcePoint).GetNormalize();
            *pOutShortestDir = (pDestEdge->_v2 - pDestEdge->_v1).GetNormalize().Dot(dir) > 0.0f;
        }
        return true;
    }
    if (pSourceEdge->IsDynamic() || pDestEdge->IsDynamic())
        return false;
    float shortest = kFarAway;
    bool shortestDir = false;
    for (int dir = 0; dir < 2; dir++) {
        const bool hiV = dir != 0;
        CAICellEdge *edge = pSourceEdge;
        ZeroVector3 point = *pSourcePoint;
        float distance = 0.0f;
        for (int steps = 1; steps <= 101; steps++) {
            CAICellEdge *next = FindSharedClosedEdge(edge->GetParentCell(nullptr), edge, hiV, nullptr, nullptr);
            if (!next)
                return false;
            const ZeroVector3 previous = point;
            edge->ComputeMovePoint(next, hiV, CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE, point);
            distance += (point - previous).GetLength();
            const bool straight = !bStraightOnly || !(Zero_abs(MeasureAngle(edge, next, hiV) - 3.1415927f) > 0.01f);
            if (next == pSourceEdge || ((next->_typeBits & 0x15) && !bAllowDoors) ||
                    (next->IsWindow() && !bAllowWindows) || next->IsWorldEdge() || distance > maxDistance || !straight)
                break;
            if (next == pDestEdge) {
                if (!pOutShortestDir)
                    return true;
                if (distance < shortest) {
                    shortest = distance;
                    shortestDir = hiV;
                }
                break;
            }
            edge = next;
        }
    }
    if (!(shortest < kFarAway))
        return false;
    *pOutShortestDir = shortestDir;
    return true;
}

bool CAICellmap::TraceToCorner(CAICellEdge *pSourceEdge, bool hiV, CAICellEdge **pOutEdge, ZeroVector3 *pOutCorner) {
    if (!pSourceEdge || pSourceEdge->IsDynamic())
        return false;
    CAICellEdge *edge = pSourceEdge;
    CAICellEdge *next = FindSharedClosedEdge(edge->GetParentCell(nullptr), edge, hiV, nullptr, nullptr);
    for (int loops = 0; next != pSourceEdge && !next->IsWorldEdge(); loops++) {
        if (IsCorner(edge, next, hiV)) {
            if (pOutEdge)
                *pOutEdge = edge;
            if (pOutCorner)
                *pOutCorner = hiV ? edge->_v2 : edge->_v1;
            return true;
        }
        if (loops > 100)
            break;
        edge = next;
        next = FindSharedClosedEdge(edge->GetParentCell(nullptr), edge, hiV, nullptr, nullptr);
    }
    return false;
}

bool CAICellmap::IsPotentialLowerCoverPos(ZeroVector3 &pos, bool *pbMedCover) {
    float dToE;
    CAICellEdge *edge;
    if (!GetEdgeDataNearPoint(pos, nullptr, nullptr, nullptr, nullptr, nullptr, &dToE, &edge, nullptr, nullptr,
                nullptr) ||
            !edge || !edge->IsLowerCover() || !(dToE < CRulesManager::Get().COVER_PROXIMITYTHRESHOLD))
        return false;
    if (pbMedCover)
        *pbMedCover = edge->IsMedCover();
    return true;
}

bool CAICellmap::BlockEdge(CRC crcEdgeName, CRC crcGroupDefName, bool bGhostOnly, bool bBlockedForHumans) {
    CAICellEdge *edge = FindEdgeByName(crcEdgeName);
    if (!edge)
        return false;
    if (!bGhostOnly) {
        edge->_BlockedGroup = crcGroupDefName;
        if (bBlockedForHumans)
            edge->_typeBits |= AICellEdge::HUMANBLOCKED;
        else
            edge->_typeBits &= static_cast<unsigned short>(~AICellEdge::HUMANBLOCKED);
        if (!crcGroupDefName.GetCRC() && !bBlockedForHumans) {
            CHavokManager::Get().RemoveGhostWall(crcEdgeName);
            return true;
        }
    }
    CHavokManager::Get().CreateGhostWall(edge->_v1, edge->_v2, crcEdgeName);
    return true;
}

bool CAICellmap::ReserveCell(CAICell *pCell, CAITeam *pTeam) {
    CAITeam *owner = GetCellReservation(pCell);
    if (owner == pTeam)
        return true;
    if (owner && pTeam)
        return false;
    const CRC kCell = pCell->GetName();
    if (pTeam)
        _ReservedCells.Insert(pTeam->_Label, kCell);
    else
        _ReservedCells.Remove(kCell);
    return true;
}

CAITeam *CAICellmap::GetCellReservation(CAICell *pCell) {
    auto *node = _ReservedCells.Find(pCell->GetName());
    return node ? CAIManager::Get().GetTeamByCRC(node->info, false) : nullptr;
}

void CAICellmap::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(static_cast<uint32_t>(_ReservedCells.count), 32);
        for (auto *node = _ReservedCells.Minimum(); node; node = node->Next()) {
            pStream->WriteCRC(node->key);
            pStream->WriteCRC(node->info);
        }
    } else if (pass == LSP_LOAD) {
        _ReservedCells.RemoveAll();
        for (int count = static_cast<int>(pStream->ReadBits(32)); count > 0; count--) {
            const CRC kKey = pStream->ReadCRC();
            const CRC kData = pStream->ReadCRC();
            _ReservedCells.Insert(kData, kKey);
        }
    }
}

ZeroList<CAICell *> *CAICellmap::GetCellList() {
    return _CellList;  // inlined
}

ZeroList<CAIDynamicCell *> &CAICellmap::GetDynamicCellList() {
    return _DynamicCellList;  // inlined
}

CAILocalNodeGraph *CAICellmap::GetNodeGraph(TGraphType type) {
    return type == GRAPH_VEHICLES ? _pVehicleNodeGraph : _pPeopleNodeGraph;  // inlined
}

}  // namespace fswth
