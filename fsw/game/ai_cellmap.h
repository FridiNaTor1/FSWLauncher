#pragma once
// The AI's navigation cells (C:/FSW/FSW/AI/Cellmap/CAICellmap.cpp, CAICell / CAICellEdge (Ten Hammers names
// fsw/ai/cellmap/caicell.cpp, caicelledge.cpp); SLES_531.14), ported:
//
//   CAICellmap::Load 0x281cb0      "level.cell" (the level's memory file, loaded by CBuilding::InitInstance): magic
//                                  'CELL' (u32 0x43454c4c), s16 cell count, s16 edge count, then per cell a 0x2c
//                                  record {char name[0x20]; s32 group; s32 flags; f32 plane}, then per cell an s16
//                                  edge count and per edge a 0x1e record {u32 ?; s16 other cell (-1 none); u32
//                                  typeBits (low 16 used); f32 typeParm; f32 x1, z1, x2, z2}. Every cell joins the
//                                  cell list at its head (the list runs from the last cell to the first); the edges
//                                  get y = 0 (the map is 2D; the cell's plane is its height). Finally each cell
//                                  Links every edge whose other cell lies after it in memory to the other cell's
//                                  reversed twin (the edge indices of both sides). Other magics: LoadOldFormat (not
//                                  in the PS2 levels).
//   CAICellmap::Setup 0x280e60     (CAIManager::Setup in PerMissionInit) the bounds made symmetric around the
//                                  origin, a 32 x 32 grid over them (+0x2014 the z extent, +0x2018 the x extent,
//                                  +0x14 + row x 0x100 + column x 8 the lists): every cell joins the lists of the
//                                  grid squares its bounds (shifted by half the extents) overlap (RectangleOverlap);
//                                  then the people node graph (CAILocalNodeGraph::Build per cell, BuildNeighbours),
//                                  the vehicle graph from "RoadData", the dynamic cells' footprints (later parts)
//   CAICellmap::GetBounds 0x285040, GetCell 0x2851e8 (the grid square's list when the grid flag 0x70ef1b is set (it
//                                  is, in .data) and the point is on the grid, else the whole list; the first cell
//                                  other than `skip` that ContainsPoint(p, true, skip))
//   CAICell::Init 0x27eaf0, AddEdge 0x27f2c0, Link 0x27ebe0, GetPos 0x27ec90, GetBounds 0x27ed68, ConnectedTo
//                                  0x27ee58, ContainsPoint 0x27f100 (|y - plane| within 2 (4 on stairs), then the
//                                  point on the inner side of every edge: (p - v1) . (-(v2 - v1).z, 0, (v2 - v1).x)
//                                  >= 0, i.e. the cells wind clockwise seen from above; with `dyn`, not inside one
//                                  of the cell's dynamic cells other than `skip`)
//   CAICellEdge::Init 0x27f8c0, IsCollidable 0x27f910, Distance 0x27f980 / ClosestPoint 0x27fcb8
//                                  (ZeroPointRayDistance 0x423298: the segment's nearest point), Block 0x27fc70
//   CAICellmap::IntersectCircle 0x283410, FindEdgesInCircle 0x2834d8 (the cells reachable through edges within
//                                  r + 0.2 of the centre (y 0) whose plane is within 2 of the centre's height, each
//                                  visited once per query (the dirty counter as the stamp); closed edges (no other
//                                  cell, or typeBits) are collected, open ones (and typeBits bit 3 unless `active`)
//                                  are crossed), FreeCircleFromClosedEdges 0x2837e0 (below)
//   CAICellmap::GetEdgeDataNearPoint 0x285d00  the cell's (given, else GetCell's) nearest closed edge: its full edge
//                                  list (GetFullEdgeList: head first, i.e. the edges in reverse index order) with
//                                  the point's y zeroed, the first strictly nearer edge wins (dynamic edges of an
//                                  inactive cell skipped); GetEdgeProximityData 0x285ba0 the edge's nearer vertex
//                                  (v1 when strictly nearer, else v2 with atV2); then CalculatePositionCode 0x285948
//                                  (the TPosCode below), with FindSharedClosedEdge 0x2853b8 (the closed edge met
//                                  walking round the vertex: the next (atV2) / previous edge of the cell, through
//                                  open edges into their cells' twins' neighbours), IsCorner 0x285578, MeasureAngle
//                                  0x285318 (CCWVectorAngleDiff 0x15cec8 of the edge and the reversed other edge;
//                                  2 pi minus it at v1)
//   Dynamic cells (C:/FSW/FSW/AI/Cellmap, CAIDynamicCell / CAIDynamicCellEdge): the props' footprints.
//   CAIDynamicCellPrototype::Setup 0x288bc0 (LoadWLD): the pak's prototype table (WldHeader+0xf4, count +0x16c;
//                                  {u32 name CRC, s32 edge count, edges*} of 0xc, each edge 0x20 {f32 a[3], b[3],
//                                  parm, u32 flags})
//   CAICellmap::CreateDynamicCell 0x282428 (CProp::InitInstance for a WLDProp with a prototype (+0x48 >= 0),
//                                  UpdateStaticProps 0x282198 for the pak's static props (WldHeader+0xf8, count
//                                  +0x170; {object*, s32 prototype, ...} of 0x18; the object's world matrix)): a new
//                                  dynamic cell (flags 0 | dirty, group 0, plane 0) whose edges are the prototype's
//                                  last record first (v1 = the record's b, v2 = a; flags & 0x33ff with bits 10 / 11
//                                  (or else 14 / 15) swapped to 11 / 10 (15 / 14)); SetMatrix 0x2883e0 places them
//                                  (x and z of each local end through the matrix, y 0; tipped props (up.y below 0.8)
//                                  BuildFromHavok instead: not with CreateDynamicCell's null prop); the cellmap's
//                                  dynamic list (+0xc) gets it at its head
//   CAIDynamicCell::CalcFootprint 0x286980 (CAICellmap::Setup for every dynamic cell, head first; Update when one
//                                  is dirty): each edge's static cells: from the cell holding v1 (GetCell skipping
//                                  the dynamic cell) LineCellCollides to v2; when that is stopped by a closed edge
//                                  (or v1 is in no cell), from v2's cell back to v1; every cell met (in the list's
//                                  order) gets the edge (AddDynamicCellEdge: the head of its full edge list), the
//                                  edge the cell (+0x3c), and once per footprint pass the cell gets the dynamic cell
//                                  (AddDynamicCell: +0x44) and the dynamic cell the static one (+0x6c);
//                                  then CalcGraphNodes (the path nodes: with the pathfinder)
//   CAICellmap::LineCellCollides 0x2829c8 / LineCellCollides_ 0x282ac0: false unless the start cell
//                                  ContainsPoint(a, true, skip); the line in y 0 through the cells: each cell's full
//                                  edge list (dynamic edges only when not skipped and of an active cell; the edge
//                                  must be the cell's own (IsParent)), not the edge back into the previous cell:
//                                  where a and b lie on different sides of the edge and the edge's ends on
//                                  different sides of the line, a closed edge (no other cell; with `blocked`
//                                  typeBits bit 3; or typeBits bit 8) stops it (true: the hit point at the
//                                  crossing, the edge's normal), an open one goes on into the other cell from the
//                                  crossing (unless that is b, within 0.001)
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/level_data.h"
#include "interface/crc.h"
#include "scene/scene_math.h"

namespace fsw::game {

class CAICell;
class CAIDynamicCell;
class CAICellEdge;

// CCoverZone (C:/FSW/FSW/Managers/RulesManager.cpp; 0x2c): a run of collinear closed edges as one piece of cover,
// built by CRulesManager::BuildCoverZones 0x19f430 (Setup) -> BuildCoverZonesFromCell 0x19f4a0 (outdoor, active
// cells of GetFullCellList 0x281308: the dynamic cells first, then the static list; a dynamic cell's prop when it is a
// degradable object) -> BuildCoverZoneFromEdge 0x19f618 (each closed edge (no other cell or typeBits, not bit 9)
// without a zone: from it FindSharedClosedEdge towards v1, then towards v2, while the next edge runs within 0.95
// (dot) of its direction; the corners met are the zone's ends; at least 1.5 long: both ends 0.2 inwards, every edge
// of the run gets the zone)
class CCoverZone {
public:
    scene::Vec3 a, b;                  // +0, +0xc
    float health = 1;  // GetHealth 0x1a00a8, static zones have no attached damageable object
    void* object = nullptr;            // +0x1c
    uint32_t damageTime = 0;           // +0x18 (ZeroTime ms of the last ApplyDamage)
    std::vector<CAICellEdge*> edges;   // +0x20 (head first)
    void ApplyDamage(float damage, const scene::Vec3& from);  // 0x1a0180
    CAICellEdge* GetEdge(const scene::Vec3& p) const;  // 0x1a00e8
    bool ContainsPoint(const scene::Vec3& p) const;  // 0x1a01d8
    scene::Vec3 GetVector() const;     // 0x19ff40 (b - a, normalised)
    scene::Vec3 GetNormal() const;     // 0x1a0040 (-v.z, 0, v.x)
};

// Counts every change of what a path over the cells depends on: the cells, their edges and block bits, where the
// dynamic cells stand and whether they are active. The pathfinder keeps its graph while the count stands still.
inline uint32_t cellmapRevision = 0;

class CAICellEdge {
public:
    scene::Vec3 v1, v2;             // +0, +0xc (y 0)
    CAICell* parent = nullptr;      // +0x18
    uint8_t index = 0;              // +0x1c (in the parent's edge array)
    CAICell* other = nullptr;       // +0x20
    uint8_t otherIndex = 0xff;      // +0x24 (the twin's index in the other cell)
    uint32_t name = 0;              // +0x2c (the record's first word)
    uint16_t typeBits = 0;          // +0x30 (bit 3 blocked (with 0x200), 8 not collidable, ...)
    float typeParm = 0;             // +0x34
    CCoverZone* coverZone = nullptr; // +0x28

    // CAIDynamicCellEdge (0x44): the static cells the edge runs through (+0x3c, head first)
    bool dynamic = false;
    std::vector<CAICell*> crossCells;

    void Init(uint16_t bits, float parm, uint8_t idx, CAICell* cell) {
        parent = cell, typeBits = bits, typeParm = parm, index = idx;
    }
    bool IsClosed() const { return other == nullptr || typeBits != 0; }
    bool IsDynamic() const { return dynamic; }  // slot 2
    bool IsParent(const CAICell* c) const;      // slot 3 (0x49d4e8; CAIDynamicCellEdge 0x288b80: a crossed cell)
    // slot 1: CAICellEdge 0x27f8d8 the parent; CAIDynamicCellEdge 0x288ad8 (with a point) the first static cell of
    // the dynamic cell's footprint (+0x6c) that ContainsPoint(p, true, null), else CAICellmap::GetCell(p)
    CAICell* GetParentCell(const scene::Vec3* p) const;
    // the "low wall" test the position code repeats: typeBits bit 6 with a height below 9.9 (the original tests
    // parm < 1.1, then 1.0 < parm < 9.9)
    bool IsLowWall() const { return ((typeBits >> 6) & 1) != 0 && (typeParm < 1.1f || (1.0f < typeParm && typeParm < 9.9f)); }
    bool IsCollidable(bool any) const;                               // 0x27f910
    scene::Vec3 ClosestPoint(const scene::Vec3& p) const;            // 0x27fcb8
    float Distance(const scene::Vec3& p, scene::Vec3* closest = nullptr) const;  // 0x27f980
    bool IsIndoor() const;                                           // 0x27f8e0 (the parent cell's)
    scene::Vec3 InwardNormal() const;
    // FindLandingData (0x26e3b0). The far landing is across the opposite edge of the stair cell.
    CAICellEdge* FindStairLanding(bool far, scene::Vec3* anchor);
    void Block(bool on);                                             // 0x27fc70
    bool FacingInto(scene::Vec3* dir) const;                         // 0x27fd08
};

class CAICell {
public:
    enum Flags { kDirty = 1, kIndoor = 2, kDoorSill = 4, kStairs = 8, kVisited = 0x20, kBlocked = 0x40 };
    uint32_t flags = 1;             // +0xc
    uint16_t group = 0;             // +0x10
    std::string name;               // +0x12 (char[0x30])
    std::vector<CAICellEdge*> edges;  // +0x4c count / +0x50 array (index order)
    float plane = 0;                // +0x5c (the cell's height)
    uint32_t dirtyCounter = 0;      // +0x60 (FindEdgesInCircle's visit stamp)
    uint32_t footprintCounter = 0;  // +0x64
    int id = -1;                    // the record index (the port's; the original compares addresses, which follow it)
    std::vector<CAIDynamicCell*> dynCells;  // +0x44 (GetDynamicCellList: head first)
    std::vector<CAICellEdge*> fullEdges;    // +0x54 (GetFullEdgeList: the cell's edges and the dynamic edges
                                            // through it, head first)
    bool isDynamic = false;                 // (CAIDynamicCell)
    bool active = true;                     // CAIDynamicCell +0x80 (static cells are always active)
    virtual ~CAICell() = default;

    void Init(uint32_t f, uint16_t g, float p, const char* n);  // 0x27eaf0
    void AddEdge(CAICellEdge* e);                               // 0x27f2c0
    void AddDynamicCell(CAIDynamicCell* d);                     // 0x27eea0 (slot 5)
    void AddDynamicCellEdge(CAICellEdge* e);                    // 0x27ef18 (slot 7)
    void Dirty() { flags |= kDirty; }                           // 0x27f000 (slot 17)
    void Clean() { flags &= ~uint32_t(kDirty); }                // 0x49d368 (slot 18)
    bool IsGraphDirty() const { return flags & kDirty; }        // slot 16
    void Link(CAICell* o, CAICellEdge* e);                      // 0x27ebe0
    scene::Vec3 GetPos() const;                                 // 0x27ec90
    void GetBounds(scene::Vec3* lo, scene::Vec3* hi) const;     // 0x27ed68
    bool ConnectedTo(const CAICell* o) const;                   // 0x27ee58
    bool ContainsPoint(const scene::Vec3& p, bool dyn, const CAICell* skip) const;  // 0x27f100
    // FindNearestEdge 0x27f610 (slot 40): over the full edge list, without `skipEdge`, the nearest (x / z) of the
    // closed edges, or with `any` of all edges whose cell is not `skipCell`
    CAICellEdge* FindNearestEdge(const scene::Vec3& p, bool any, const CAICell* skipCell,
                                 const CAICellEdge* skipEdge) const;
    bool IsIndoor() const { return (flags >> 1) & 1; }
    bool IsDoorSill() const { return (flags >> 2) & 1; }
    bool IsStairs() const { return (flags >> 3) & 1; }
    bool IsBlocked() const { return (flags >> 6) & 1; }
    bool IsActive() const { return active; }  // slot 20 (CAIDynamicCell::IsActive: +0x80)
};

// CAIDynamicCell (0x84): a prop's footprint, its edges closed (no other cell)
class CAIDynamicCell : public CAICell {
public:
    std::vector<CAICell*> footprint;   // +0x6c (the static cells it overlaps, head first)
    std::vector<CAICellEdge> local;    // +0x74 / +0x78 (the edges in the prototype's frame)
    class CProp* prop = nullptr;        // +0x7c (CProp::Setup)
    bool ContainsPoint(const scene::Vec3& p) const;  // 0x287760 (slot 42; false when inactive)
    void SetMatrix(const scene::Mat4& m);            // 0x2883e0 (no prop: no BuildFromHavok)
    // SetActive 0x288a40: a change marks the cell dirty (slot 17)
    void SetActive(bool on) {
        if (active != on) {
            Dirty();
            ++cellmapRevision;
        }
        active = on;
    }
    // SetMatrixFast 0x288718 (CAIManager::UpdateMovingDynamicCellStatus): the edges through the whole matrix (y
    // too), the footprint and the dirty flag left alone
    void SetMatrixFast(const scene::Mat4& m);
    // ContainsPointIncInactive 0x287830 (CSoldier::Update's DEATHHACK test): ContainsPoint without the active test
    bool ContainsPointIncInactive(const scene::Vec3& p) const;
    void CalcFootprint();                            // 0x286980
    void ClearFootprint();                           // 0x2868c8
};

// CAIDynamicCellPrototype (0xc): the pak's footprint shapes (game/level_data.h)
using CAIDynamicCellPrototype = LevelCellPrototype;

class CAICellmap {
public:
    static CAICellmap* Get();
    void Reset();
    // Load 0x281cb0 from a level.cell image: 0 loaded, 3 malformed, 4 no file
    int Load(const uint8_t* data, size_t size);
    void Setup();  // 0x280e60 (the grid; the node graphs and dynamic footprints with their parts)
    // Update 0x281208 (g_AIDynamicCellActive 0x70ef36: 1, never written) -> UpdateDirtyCells 0x2813f8 when a cell
    // changed: the dirty cells' cover zones dropped, CRulesCache::Flush, the zones built again
    // (UpdateCoverZonesFromCell 0x19f3d8) and the cells cleaned
    void UpdateDirtyCells();
    std::vector<CAICell*> FullCellList() const;  // GetFullCellList 0x281308
    bool Loaded() const { return !m_cells.empty(); }

    void GetBounds(scene::Vec3* lo, scene::Vec3* hi) const;  // 0x285040
    // CAIDynamicCellPrototype::Setup 0x288bc0 (the table stays the caller's)
    void SetPrototypes(const std::vector<CAIDynamicCellPrototype>* p) { m_prototypes = p; }
    const CAIDynamicCellPrototype* Prototype(int i) const {
        return m_prototypes && i >= 0 && size_t(i) < m_prototypes->size() ? &(*m_prototypes)[size_t(i)] : nullptr;
    }
    CAIDynamicCell* CreateDynamicCell(const char* name, const CAIDynamicCellPrototype* proto, const scene::Mat4& m);
    // UpdateStaticProps 0x282198: a dynamic cell for each static prop with a prototype, at its object's world
    // matrix (`world` gives it); `object` gets each prop with its cell (or null): the object's health, degradable
    // and LOD value fields
    template <class WorldOf, class Object>
    void UpdateStaticProps(const std::vector<LevelStaticProp>& props, WorldOf world, Object object);
    template <class WorldOf>
    void UpdateStaticProps(const std::vector<LevelStaticProp>& props, WorldOf world) {
        UpdateStaticProps(props, world, [](const LevelStaticProp&, CAIDynamicCell*) {});
    }
    uint32_t NextFootprintPass() { return ++m_footprintPass; }
    // the dynamic cells (+0xc), head first (the last created first)
    const std::vector<CAIDynamicCell*>& DynamicCells() const { return m_dynList; }
    // LineCellCollides 0x2829c8 (cell, a, b, hit, normal, edge, blocked, list, skip, param_10, skipDynamic)
    bool LineCellCollides(CAICell* cell, const scene::Vec3& a, const scene::Vec3& b, scene::Vec3* hit,
                          scene::Vec3* normal, CAICellEdge** edge, bool blocked, std::vector<CAICell*>* list,
                          const CAICell* skip, bool blockedBit3, bool skipDynamic);
    // BlockEdge 0x2864f8 (point, block, wall only): the nearest edge of the point's cell; with `wallOnly` (a
    // "ghost_wall" spawn locator, CScriptManager::AddSpawnLocator 0x2eed80) only CHavokManager::AddGhostWall on it,
    // else the edge's block bit and AddGhostWall / RemoveGhostWall(point)
    bool BlockEdge(const scene::Vec3& point, bool block, bool wallOnly = false);
    CAICell* GetCell(const scene::Vec3& p, const CAICell* skip = nullptr) const;  // 0x2851e8
    // IntersectCircle 0x283410: the closed edges near the circle (centre's y ignored except for the planes), in the
    // order the original's list holds them (the last found first)
    bool IntersectCircle(const scene::Vec3& centre, float r, std::vector<CAICellEdge*>* out, CAICell* cell);
    // FreeCircleFromClosedEdges 0x2837e0 (centre, r, out, cell, normals, any, active): pushes the circle (y 0) out of
    // the collidable closed edges near it, one edge per round (the last of the list that still touches it); each
    // push direction loses its components along the earlier pushes' normals (`normals`, oldest first, holds the
    // reversed directions; its count goes up per push). False when the centre is in no cell (out unchanged).
    // TPosCode (CalculatePositionCode): what an order at the point means; CAIManager::SetupAction picks the action
    // by it (MoveToWall 0 / 3, MoveToCorner 1, MoveToOpen 2, Door 4, Stairs 5, refused 6)
    enum TPosCode { kPosWall = 0, kPosCorner = 1, kPosOpen = 2, kPosWallBit5 = 3, kPosDoor = 4, kPosStairs = 5,
                    kPosNoOrder = 6 };
    struct EdgeData {
        float distance = 1e36f;        // to the nearest closed edge (param_7)
        CAICellEdge* edge = nullptr;   // the edge (param_8)
        scene::Vec3 closest{1e36f, 1e36f, 1e36f};  // its nearest point (param_11)
        float vertexDistance = 1e36f;  // to the edge's nearer vertex (param_4)
        bool atV2 = false;             // the nearer vertex is v2 (param_10)
        scene::Vec3 vertex;            // that vertex (param_5)
        int code = kPosOpen;           // TPosCode (param_9)
        CAICellEdge* shared = nullptr; // FindSharedClosedEdge's edge when the code looked for a corner (param_6)
    };
    // GetEdgeDataNearPoint 0x285d00: false when there is no cell (or the cell has no edges); `cellPos` (param_2)
    // is CalculatePositionCode's indoor test point (may be null)
    bool GetEdgeDataNearPoint(const scene::Vec3& p, const scene::Vec3* cellPos, CAICell* cell, EdgeData* out) const;
    int CalculatePositionCode(const scene::Vec3* p, CAICell* cell, CAICellEdge* edge, float dist, bool atV2,
                              float vertexDist, CAICellEdge** shared) const;  // 0x285948
    // TraceWall 0x285ff0 for team orders and IsSingleFile. Both
    // permit doors and low obstacles, with no straight-line restriction.
    bool TraceWall(CAICellEdge* start, scene::Vec3 position, CAICellEdge* target, float limit,
                   const scene::Vec3& destination = {}, bool* towardV2 = nullptr) const;
    // FindSharedClosedEdge 0x2853b8 without its move point (param_5 null)
    CAICellEdge* FindSharedClosedEdge(CAICell* cell, CAICellEdge* edge, bool atV2, CAICell** outCell) const;
    bool IsCorner(CAICellEdge* e1, CAICellEdge* e2, bool atV2) const;  // 0x285578
    static float MeasureAngle(const CAICellEdge* e1, const CAICellEdge* e2, bool atV2);  // 0x285318

    struct Normals {
        int count = 0;
        std::vector<scene::Vec3> list;  // oldest first
    };
    bool FreeCircleFromClosedEdges(const scene::Vec3& centre, float r, scene::Vec3* out, CAICell* cell,
                                   Normals* normals, bool any, bool active);

    // CRulesManager::BuildCoverZones 0x19f430 (see CCoverZone)
    void BuildCoverZones();
    void BuildCoverZonesFromCell(CAICell* c);  // 0x19f4a0
    const std::vector<std::unique_ptr<CCoverZone>>& CoverZones() const { return m_coverZones; }
    float GetPlane(const CAICellEdge* e) const;  // CAICellEdge::GetPlane (slot 29 of the parent cell)
    // the cell list in the original's order (head first: the last record first)
    const std::vector<CAICell*>& CellList() const { return m_list; }
    const std::vector<std::unique_ptr<CAICell>>& Cells() const { return m_cells; }
    size_t EdgeCount() const { return m_edges.size(); }
    float LevelHeight() const { return m_levelHeight; }  // +0x2014 (z)
    float LevelWidth() const { return m_levelWidth; }    // +0x2018 (x)
    const std::vector<CAICell*>& GridList(int col, int row) const { return m_grid[row][col]; }

private:
    void FindEdgesInCircle(CAICell* c, std::vector<CAICellEdge*>* found);
    int LineCellCollides_(CAICell* cell, const scene::Vec3& a, const scene::Vec3& b, CAICell* prev, bool blocked,
                          std::vector<CAICell*>* list);
    const std::vector<CAIDynamicCellPrototype>* m_prototypes = nullptr;  // _kPrototypes
    bool BuildCoverZoneFromEdge(CAICellEdge* e, void* object);  // 0x19f618
    std::vector<std::unique_ptr<CCoverZone>> m_coverZones;  // CRulesManager +0x1c (head first)
    std::vector<std::unique_ptr<CAIDynamicCell>> m_dynCells;
    std::vector<std::unique_ptr<CAICellEdge>> m_dynEdges;
    std::vector<CAIDynamicCell*> m_dynList;  // +0xc (head first)
    uint32_t m_footprintPass = 0;            // gp-0x6bb4 (CalcFootprint's stamp)
    // LineCellCollides' globals
    scene::Vec3* m_lccHit = nullptr;         // 0x710dec
    scene::Vec3* m_lccNormal = nullptr;      // 0x710df0
    CAICellEdge** m_lccEdge = nullptr;       // 0x710df4
    bool m_lccBlockedBit3 = false;           // 0x710df8
    bool m_lccSkipDynamic = false;           // 0x710df9
    std::vector<std::unique_ptr<CAICell>> m_cells;  // record order (+4)
    std::vector<CAICellEdge> m_edges;               // +8
    std::vector<CAICell*> m_list;                   // +0 (head first)
    std::vector<CAICell*> m_grid[32][32];           // [row (z)][column (x)], head first
    float m_levelHeight = 0, m_levelWidth = 0;
    bool m_gridOn = true;  // 0x70ef1b (initialised 1)
    // IntersectCircle's globals
    uint32_t m_visit = 0;  // 0x70ef24
    scene::Vec3 m_centre, m_centreY;
    float m_radius = 0;
    bool m_active = false;  // 0x710e18
};

template <class WorldOf, class Object>
void CAICellmap::UpdateStaticProps(const std::vector<LevelStaticProp>& props, WorldOf world, Object object) {
    for (const LevelStaticProp& p : props) {
        CAIDynamicCell* cell = nullptr;
        const CAIDynamicCellPrototype* proto = Prototype(p.prototype);
        if ((p.placement || p.node >= 0) && p.prototype >= 0 && proto)
            cell = CreateDynamicCell(InvertCRC(proto->nameCrc), proto, p.placement ? *p.placement : world(p.node));
        object(p, cell);  // (the cell's +0x7c = the object when it is a degradable CGameObject)
    }
}

// AngleNormalize 0x15cf68 (into 0 .. 2 pi), VectorAngle2D 0x15cfc0 (-Zero_atan2(z, x), normalised), CCWVectorAngleDiff
// 0x15cec8 (VectorAngle2D(b) - VectorAngle2D(a), normalised)
float AngleNormalize(float a);
float VectorAngle2D(const scene::Vec3& v);
float CCWVectorAngleDiff(const scene::Vec3& a, const scene::Vec3& b);

}  // namespace fsw::game
