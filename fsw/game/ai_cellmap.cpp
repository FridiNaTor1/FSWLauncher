#include "game/ai_cellmap.h"

#include "game/camera.h"
#include "game/objects.h"
#include "game/physics.h"

#include "game/ai_tuning.h"
#include "game/rules_manager.h"
#include "zero/zero_time.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace fsw::game {

using scene::Vec3;

namespace {
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
int16_t rd16(const uint8_t* p) { return int16_t(uint16_t(p[0]) | uint16_t(p[1]) << 8); }
float rdf(const uint8_t* p) {
    const uint32_t u = rd32(p);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
// the original's normalisation: x (1 / |v|) unless |v| is 0
Vec3 Unit(const Vec3& v) {
    const float l = Len(v);
    const float s = l != 0.0f ? 1.0f / l : 0.0f;
    return v * s;
}

// RectangleOverlap 0x15db58 (x / z; the overlap rectangle itself is not used by the callers ported here)
bool RectangleOverlap(const Vec3& lo1, const Vec3& hi1, const Vec3& lo2, const Vec3& hi2) {
    return lo1.x <= hi2.x && lo2.x <= hi1.x && lo1.z <= hi2.z && lo2.z <= hi1.z;
}
}  // namespace

// ---- CAICellEdge

bool CAICellEdge::IsCollidable(bool any) const {
    if (!IsClosed()) return false;
    if (any) return true;
    if ((typeBits & 0x17) != 0 && (typeBits & 4) == 0) return false;
    return ((typeBits >> 8) & 1) == 0;
}

// ZeroPointRayDistance 0x423298
Vec3 CAICellEdge::ClosestPoint(const Vec3& p) const {
    const Vec3 d = v2 - v1;
    const float dd = scene::Dot(d, d);
    const float t = scene::Dot(d, p - v1);
    if (t < 0.0f) return v1;
    if (dd < t) return v2;
    const float s = t / dd;
    return {v1.x + d.x * s, v1.y + d.y * s, v1.z + d.z * s};
}

float CAICellEdge::Distance(const Vec3& p, Vec3* closest) const {
    const Vec3 c = ClosestPoint(p);
    if (closest) *closest = c;
    return Len(c - p);
}

bool CAICellEdge::IsParent(const CAICell* c) const {
    if (!dynamic) return parent == c;
    for (const CAICell* x : crossCells)
        if (x == c) return true;
    return false;
}

CAICell* CAICellEdge::GetParentCell(const Vec3* p) const {
    if (!dynamic || !p || !parent || !parent->isDynamic) return parent;
    for (CAICell* c : static_cast<const CAIDynamicCell*>(parent)->footprint)
        if (c->ContainsPoint(*p, true, nullptr)) return c;
    return CAICellmap::Get()->GetCell(*p);
}

bool CAICellEdge::IsIndoor() const { return parent && parent->IsIndoor(); }

Vec3 CAICellEdge::InwardNormal() const {
    const Vec3 direction = Unit(v2 - v1);
    return {-direction.z, 0.0f, direction.x};
}

CAICellEdge* CAICellEdge::FindStairLanding(bool far, Vec3* anchor) {
    CAICellEdge* landing = this;
    if (far) {
        if (!other || other->edges.size() != 4 || otherIndex >= other->edges.size()) return nullptr;
        const CAICellEdge* exit = other->edges[(otherIndex + 2) % 4];
        if (!exit->other || exit->otherIndex >= exit->other->edges.size()) return nullptr;
        landing = exit->other->edges[exit->otherIndex];
    }
    if (!landing->parent) return nullptr;
    *anchor = (landing->v1 + landing->v2) * 0.5f + landing->InwardNormal() * 1.2f;
    anchor->y = landing->parent->plane;
    return landing;
}

void CAICellEdge::Block(bool on) {
    ++cellmapRevision;
    typeBits = on ? (typeBits | 0x200) : (typeBits & 0xfdff);
    typeBits = on ? (typeBits | 8) : (typeBits & 0xfff7);
}

// ---- CAICell

void CAICell::Init(uint32_t f, uint16_t g, float p, const char* n) {
    ++cellmapRevision;
    flags = f | 1;
    plane = p;
    group = g;
    dirtyCounter = 0;
    footprintCounter = 0;
    if (n) name.assign(n, strnlen(n, 0x30));
}

void CAICell::AddEdge(CAICellEdge* e) {
    ++cellmapRevision;
    e->index = uint8_t(edges.size());
    edges.push_back(e);
    fullEdges.insert(fullEdges.begin(), e);
}

void CAICell::AddDynamicCell(CAIDynamicCell* d) {
    ++cellmapRevision;
    dynCells.insert(dynCells.begin(), d);
    Dirty();
}

void CAICell::AddDynamicCellEdge(CAICellEdge* e) {
    ++cellmapRevision;
    fullEdges.insert(fullEdges.begin(), e);
    Dirty();
}

void CAICell::Link(CAICell* o, CAICellEdge* e) {
    ++cellmapRevision;
    for (size_t i = 0; i < o->edges.size(); ++i) {
        CAICellEdge* t = o->edges[i];
        if (t->v1.x == e->v2.x && t->v1.z == e->v2.z && t->v2.x == e->v1.x && t->v2.z == e->v1.z) {
            e->other = o;
            t->other = this;
            e->otherIndex = uint8_t(i);
            t->otherIndex = e->index;
            return;
        }
    }
}

Vec3 CAICell::GetPos() const {
    float x = 0, z = 0, n = 0;
    for (const CAICellEdge* e : edges) {
        x += e->v1.x;
        n += 1.0f;
        z += e->v1.z;
    }
    return {x * (1.0f / n), plane, z * (1.0f / n)};
}

void CAICell::GetBounds(Vec3* lo, Vec3* hi) const {
    float minX = 1e36f, maxX = -1e36f, minZ = 1e36f, maxZ = -1e36f;
    for (const CAICellEdge* e : edges) {
        minX = std::fmin(minX, e->v1.x);
        maxX = std::fmax(maxX, e->v1.x);
        minZ = std::fmin(minZ, e->v1.z);
        maxZ = std::fmax(maxZ, e->v1.z);
    }
    *lo = {minX, 0, minZ};
    *hi = {maxX, 0, maxZ};
}

bool CAICell::ConnectedTo(const CAICell* o) const {
    for (const CAICellEdge* e : edges)
        if (e->other == o) return true;
    return false;
}

CAICellEdge* CAICell::FindNearestEdge(const Vec3& p, bool any, const CAICell* skipCell,
                                      const CAICellEdge* skipEdge) const {
    CAICellEdge* best = nullptr;
    float bestD = 1e36f;
    for (CAICellEdge* e : fullEdges) {
        if (e == skipEdge) continue;
        if (!any && !e->IsClosed()) continue;
        if (e->parent == skipCell) continue;
        const Vec3 c = e->ClosestPoint(p);
        const float dx = c.x - p.x, dy = c.y - 0.0f, dz = c.z - p.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d < bestD) bestD = d, best = e;
    }
    return best;
}

bool CAICell::ContainsPoint(const Vec3& p, bool dyn, const CAICell* skip) const {
    const float tol = IsStairs() ? 4.0f : 2.0f;
    if (tol < std::fabs(p.y - plane)) return false;
    for (const CAICellEdge* e : edges)
        if ((p.x - e->v1.x) * -(e->v2.z - e->v1.z) + (p.z - e->v1.z) * (e->v2.x - e->v1.x) < 0.0f) return false;
    if (dyn)
        for (const CAIDynamicCell* d : dynCells)
            if (d != skip && d->ContainsPoint(p)) return false;
    return true;
}

// ---- CAIDynamicCell

bool CAIDynamicCell::ContainsPoint(const Vec3& p) const {
    if (!active) return false;
    // (the dynamic cells wind the other way round: the sign is the static cells' turned over)
    for (const CAICellEdge* e : edges)
        if ((p.x - e->v1.x) * -(e->v1.z - e->v2.z) + (p.z - e->v1.z) * (e->v1.x - e->v2.x) < 0.0f) return false;
    return true;
}

bool CAIDynamicCell::ContainsPointIncInactive(const Vec3& p) const {
    for (const CAICellEdge* e : edges)
        if ((p.x - e->v1.x) * -(e->v1.z - e->v2.z) + (p.z - e->v1.z) * (e->v1.x - e->v2.x) < 0.0f) return false;
    return true;
}

namespace {
// (a parked vehicle sets the same matrix again and again)
void Place(CAICellEdge& e, const Vec3& v1, const Vec3& v2) {
    const auto same = [](const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    if (!same(e.v1, v1) || !same(e.v2, v2)) ++cellmapRevision;
    e.v1 = v1;
    e.v2 = v2;
}
}  // namespace

void CAIDynamicCell::SetMatrixFast(const scene::Mat4& m) {
    for (size_t i = 0; i < edges.size() && i < local.size(); ++i)
        Place(*edges[i], scene::TransformPoint(local[i].v1, m), scene::TransformPoint(local[i].v2, m));
}

void CAIDynamicCell::SetMatrix(const scene::Mat4& m) {
    // (with a prop tipped over (up.y below 0.8) BuildFromHavok 0x2878f8 rebuilds the edges from its Havok body;
    // CreateDynamicCell passes no prop, and the props do not move without the physics task)
    auto place = [&m](const Vec3& l) {
        return Vec3{l.x * m.m[0][0] + l.y * m.m[1][0] + l.z * m.m[2][0] + m.m[3][0], 0.0f,
                    l.x * m.m[0][2] + l.y * m.m[1][2] + l.z * m.m[2][2] + m.m[3][2]};
    };
    for (size_t i = 0; i < edges.size() && i < local.size(); ++i)
        Place(*edges[i], place(local[i].v1), place(local[i].v2));
    Dirty();
}

void CAIDynamicCell::ClearFootprint() {
    for (CAICell* c : footprint) {  // CAICell::RemoveDynamicCell 0x27f010 (slot 8)
        for (size_t i = 0; i < c->dynCells.size(); ++i)
            if (c->dynCells[i] == this) {
                c->dynCells.erase(c->dynCells.begin() + long(i));
                break;
            }
        for (CAICellEdge* e : edges)
            for (size_t i = 0; i < c->fullEdges.size(); ++i)
                if (c->fullEdges[i] == e) {
                    c->fullEdges.erase(c->fullEdges.begin() + long(i));
                    break;
                }
        c->Dirty();
    }
    if (!footprint.empty()) ++cellmapRevision;
    footprint.clear();
    for (CAICellEdge* e : edges) e->crossCells.clear();
}

void CAIDynamicCell::CalcFootprint() {
    CAICellmap* cm = CAICellmap::Get();
    const uint32_t pass = cm->NextFootprintPass();
    ClearFootprint();
    if (IsActive()) {
        for (CAICellEdge* e : edges) {
            std::vector<CAICell*> list;
            bool back = true;
            if (CAICell* c = cm->GetCell(e->v1, this))
                back = cm->LineCellCollides(c, e->v1, e->v2, nullptr, nullptr, nullptr, true, &list, this, false, true);
            if (back)
                if (CAICell* c = cm->GetCell(e->v2, this))
                    cm->LineCellCollides(c, e->v2, e->v1, nullptr, nullptr, nullptr, true, &list, this, false, true);
            for (CAICell* c : list) {
                e->crossCells.insert(e->crossCells.begin(), c);
                c->AddDynamicCellEdge(e);
                if (c->footprintCounter < pass) {
                    c->footprintCounter = pass;
                    footprint.insert(footprint.begin(), c);
                    c->AddDynamicCell(this);
                }
            }
        }
    }
    // The pathfinder derives its dynamic nodes from the current footprint when it needs a new graph.
}

// ---- CAICellmap

CAICellmap* CAICellmap::Get() {
    static CAICellmap m;
    return &m;
}

void CAICellmap::Reset() {
    ++cellmapRevision;
    m_cells.clear();
    m_edges.clear();
    m_list.clear();
    for (auto& row : m_grid)
        for (auto& l : row) l.clear();
    m_levelHeight = m_levelWidth = 0;
    m_visit = 0;
    m_dynList.clear();
    m_dynCells.clear();
    m_dynEdges.clear();
    m_coverZones.clear();
}

// ---- cover zones (CRulesManager)

// CCoverZone::ApplyDamage 0x1a0180: the attached object's TakeHit (slot 0x98, TakeHitInternal) with the damage
// truncated to an int, then the time of the hit.
void CCoverZone::ApplyDamage(float damage, const scene::Vec3& from) {
    if (object) static_cast<CProp*>(object)->TakeHit(int(damage), from);
    damageTime = ZeroTime::GetTimeMs();
}

// CCoverZone::GetEdge 0x1a00e8. Preserve list order for ties.
CAICellEdge* CCoverZone::GetEdge(const scene::Vec3& p) const {
    CAICellEdge* result = nullptr;
    float best = 1e36f;
    for (auto* edge : edges) {
        const float distance = edge->Distance(p);
        if (distance < best) {
            best = distance;
            result = edge;
        }
    }
    return result;
}

// CCoverZone::ContainsPoint 0x1a01d8. Endpoints do not protect a slot.
bool CCoverZone::ContainsPoint(const scene::Vec3& p) const {
    const auto along = GetVector();
    const float distance = scene::Dot(p - a, along);
    if (distance < 0.1f || Len(b - a) - distance < 0.1f) return false;
    return Len(p - (a + along * distance)) <= CRulesManager::Get()->coverProximitythreshold;
}

scene::Vec3 CCoverZone::GetVector() const {
    scene::Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const float n = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const float r = n != 0.0f ? 1.0f / n : 0.0f;
    return {d.x * r, d.y * r, d.z * r};
}

scene::Vec3 CCoverZone::GetNormal() const {
    const scene::Vec3 v = GetVector();
    return {-v.z, 0.0f, v.x};
}

float CAICellmap::GetPlane(const CAICellEdge* e) const { return e && e->parent ? e->parent->plane : 0.0f; }

// GetFullCellList 0x281308: the dynamic list's cells, then the static list's, each put at the head of the result
std::vector<CAICell*> CAICellmap::FullCellList() const {
    std::vector<CAICell*> full;
    full.reserve(m_dynList.size() + m_list.size());
    for (CAIDynamicCell* d : m_dynList) full.insert(full.begin(), d);
    for (CAICell* c : m_list) full.insert(full.begin(), c);
    return full;
}

void CAICellmap::BuildCoverZones() {
    for (CAICell* c : FullCellList()) BuildCoverZonesFromCell(c);
}

// BuildCoverZonesFromCell 0x19f4a0
void CAICellmap::BuildCoverZonesFromCell(CAICell* c) {
    if (c->IsIndoor() || !c->IsActive()) return;
    auto* object = c->isDynamic ? static_cast<CAIDynamicCell*>(c)->prop : nullptr;
    // the cell's own edges (slot 32 count / slot 31 GetEdge: a dynamic cell's local edges)
    const std::vector<CAICellEdge*> own = c->edges;
    for (CAICellEdge* e : own) {
        if (e->coverZone) continue;
        if ((e->other == nullptr || e->typeBits != 0) && !((e->typeBits >> 9) & 1)) BuildCoverZoneFromEdge(e, object);
    }
}

bool CAICellmap::BuildCoverZoneFromEdge(CAICellEdge* e0, void* object) {
    std::vector<CAICellEdge*> run{e0};
    std::vector<scene::Vec3> ends;
    bool back = false;
    auto unit2 = [](const CAICellEdge* e, float* x, float* z) {
        const float dx = e->v2.x - e->v1.x, dy = e->v2.y - e->v1.y, dz = e->v2.z - e->v1.z;
        const float n = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float r = n != 0.0f ? 1.0f / n : 0.0f;
        *x = dx * r, *z = dz * r;
    };
    for (;;) {
        int count = 0;
        CAICellEdge* cur = e0;
        bool closedLoop = false;
        for (;;) {
            CAICellEdge* next = FindSharedClosedEdge(cur->parent, cur, back, nullptr);
            if (!next) return false;
            float x0, z0, xn, zn;
            unit2(e0, &x0, &z0);
            unit2(next, &xn, &zn);
            if ((-z0) * (-zn) + 0.0f + x0 * xn < 0.95f) {
                ends.push_back(back ? next->v1 : next->v2);
                break;
            }
            run.push_back(next);
            if (100 < ++count) return false;
            cur = next;
            if (cur == e0) {
                closedLoop = true;
                break;
            }
        }
        (void)closedLoop;
        back = !back;
        if (back) continue;
        if (ends.empty()) return false;
        scene::Vec3 p0 = ends[0], p1 = ends.size() > 1 ? ends[1] : ends[0];
        float dx = p1.x - p0.x, dz = p1.z - p0.z;
        const float n2 = std::sqrt(dx * dx + dz * dz);
        const float r = n2 != 0.0f ? 1.0f / n2 : 0.0f;
        dx *= r, dz *= r;
        const float ex = p0.x - p1.x, ey = p0.y - p1.y, ez = p0.z - p1.z;
        if (!(1.5f <= std::sqrt(ex * ex + ey * ey + ez * ez))) return false;
        p0.x += dx * 0.2f, p0.z += dz * 0.2f;
        p1.x -= dx * 0.2f, p1.z -= dz * 0.2f;
        auto zone = std::make_unique<CCoverZone>();
        zone->a = p0, zone->b = p1, zone->object = object;
        if (object) zone->health = static_cast<CProp*>(object)->GetHealth();
        for (CAICellEdge* e : run) {
            e->coverZone = zone.get();
            zone->edges.insert(zone->edges.begin(), e);
        }
        m_coverZones.insert(m_coverZones.begin(), std::move(zone));
        return true;
    }
}

int CAICellmap::Load(const uint8_t* data, size_t size) {
    if (!data || size < 8) return 4;
    if (rd32(data) != 0x43454c4cu) return 3;  // (LoadOldFormat: not in the PS2 levels)
    Reset();
    const int nCells = rd16(data + 4), nEdges = rd16(data + 6);
    if (nCells < 0 || nEdges < 0 || size_t(8 + nCells * 0x2c) > size) return 3;
    m_cells.reserve(size_t(nCells));
    m_edges.resize(size_t(nEdges));
    const uint8_t* p = data + 8;
    for (int i = 0; i < nCells; ++i, p += 0x2c) {
        m_cells.push_back(std::make_unique<CAICell>());
        CAICell* c = m_cells.back().get();
        c->id = i;
        char name[0x21] = {};
        std::memcpy(name, p, 0x20);
        c->Init(rd32(p + 0x24), uint16_t(rd32(p + 0x20)), rdf(p + 0x28), name);
        m_list.insert(m_list.begin(), c);
    }
    int edge = 0;
    for (int i = 0; i < nCells; ++i) {
        if (size_t(p - data) + 2 > size) return 3;
        const int n = rd16(p);
        p += 2;
        CAICell* c = m_cells[size_t(i)].get();
        for (int k = 0; k < n; ++k, p += 0x1e) {
            if (edge >= nEdges || size_t(p - data) + 0x1e > size) return 3;
            CAICellEdge& e = m_edges[size_t(edge++)];
            e.Init(uint16_t(rd32(p + 6)), rdf(p + 10), 0, c);
            c->AddEdge(&e);
            const int other = rd16(p + 4);
            e.other = other >= 0 && other < nCells ? m_cells[size_t(other)].get() : nullptr;
            e.name = rd32(p);  // (not read by the original's Load: the edge's +0x2c stays as constructed)
            e.v1 = {rdf(p + 0xe), 0, rdf(p + 0x12)};
            e.v2 = {rdf(p + 0x16), 0, rdf(p + 0x1a)};
        }
    }
    // the links, cell list order (head first); `c < o`: the cells lie in one array in record order
    for (CAICell* c : m_list)
        for (size_t k = 0; k < c->edges.size(); ++k) {
            CAICellEdge* e = c->edges[k];
            if (e->other && c->id < e->other->id) c->Link(e->other, e);
        }
    return 0;
}

void CAICellmap::GetBounds(Vec3* lo, Vec3* hi) const {
    float minX = 1e36f, maxX = -1e36f, minZ = 1e36f, maxZ = -1e36f;
    for (const CAICell* c : m_list) {
        Vec3 a, b;
        c->GetBounds(&a, &b);
        if (a.x < minX) minX = a.x;
        if (maxX < b.x) maxX = b.x;
        if (a.z < minZ) minZ = a.z;
        if (maxZ < b.z) maxZ = b.z;
    }
    float x0 = -maxX;
    if (minX < x0) x0 = minX;
    float z0 = -maxZ;
    if (minZ < z0) z0 = minZ;
    float x1 = -minX;
    if (x1 <= maxX) x1 = maxX;
    float z1 = -minZ;
    if (z1 <= maxZ) z1 = maxZ;
    *lo = {x0, 0, z0};
    *hi = {x1, 0, z1};
}

void CAICellmap::Setup() {
    Vec3 lo, hi;
    GetBounds(&lo, &hi);
    m_levelHeight = hi.z - lo.z;
    const float sz = (hi.z - lo.z) * 0.03125f;
    m_levelWidth = hi.x - lo.x;
    const float sx = (hi.x - lo.x) * 0.03125f;
    for (auto& row : m_grid)
        for (auto& l : row) l.clear();
    for (CAICell* c : m_list) {
        Vec3 a, b;
        c->GetBounds(&a, &b);
        a.x += m_levelWidth * 0.5f, a.z += m_levelHeight * 0.5f;
        b.x += m_levelWidth * 0.5f, b.z += m_levelHeight * 0.5f;
        for (int row = 0; row < 32; ++row)
            for (int col = 0; col < 32; ++col) {
                const Vec3 g0{float(col) * sx, 0, float(row) * sz};
                const Vec3 g1{g0.x + sx, 0, g0.z + sz};
                if (RectangleOverlap(g0, g1, a, b)) m_grid[row][col].insert(m_grid[row][col].begin(), c);
            }
    }
    // The soldier graph builds on demand in Pathfind and stays until a cell changes. The vehicle graph from "RoadData"
    // is still pending.
    if (!m_list.empty())
        for (CAICell* c : m_list) c->Clean();
    for (CAIDynamicCell* d : m_dynList) d->CalcFootprint();
    CRulesCache::Get()->Flush();  // (PerMissionInit's CAICellmap::Update)
}

// UpdateDirtyCells 0x2813f8 (CAICellmap::Update 0x281208 calls it when a dynamic cell's Update or a static cell
// reports dirty): every dirty cell of GetFullCellList gives up the cover zones of its own edges (removed from the
// rules manager's list, every edge of such a zone cleared, the zones deleted once), the rules cache is flushed, then
// each dirty cell builds its zones again (UpdateCoverZonesFromCell 0x19f3d8: outdoor cells only, through
// BuildCoverZonesFromCell) and is cleaned. (CAILocalNodeGraph::UpdateNeighbourVisibility 0x288d90 before the rebuild
// belongs to the people node graph: the port's pathfinder builds its graph again when cellmapRevision has moved.)
void CAICellmap::UpdateDirtyCells() {
    bool dirty = false;
    for (CAIDynamicCell* d : m_dynList) dirty = dirty || d->IsGraphDirty();
    for (CAICell* c : m_list) dirty = dirty || c->IsGraphDirty();
    if (!dirty) return;
    const std::vector<CAICell*> full = FullCellList();
    std::vector<CCoverZone*> dead;  // (head first, each zone once)
    for (CAICell* c : full) {
        if (!c->IsGraphDirty()) continue;
        for (CAICellEdge* e : c->edges) {
            CCoverZone* zone = e->coverZone;
            if (!zone) continue;
            if (std::find(dead.begin(), dead.end(), zone) == dead.end()) dead.insert(dead.begin(), zone);
            for (CAICellEdge* member : zone->edges) member->coverZone = nullptr;
            e->coverZone = nullptr;
        }
    }
    for (CCoverZone* zone : dead)
        m_coverZones.erase(std::find_if(m_coverZones.begin(), m_coverZones.end(),
                                        [zone](const auto& z) { return z.get() == zone; }));
    CRulesCache::Get()->Flush();
    for (CAICell* c : full) {
        if (!c->IsGraphDirty()) continue;
        if (!c->IsIndoor()) BuildCoverZonesFromCell(c);
        c->Clean();
    }
}

CAIDynamicCell* CAICellmap::CreateDynamicCell(const char* name, const CAIDynamicCellPrototype* proto,
                                              const scene::Mat4& m) {
    if (!proto) return nullptr;
    m_dynCells.push_back(std::make_unique<CAIDynamicCell>());
    CAIDynamicCell* d = m_dynCells.back().get();
    d->id = -1;
    // CAIDynamicCell(0, 0, plane, name): the plane is whatever $f12 holds at the call (0 for every dynamic cell of
    // mout1_start)
    d->Init(0, 0, 0.0f, name);
    d->isDynamic = true;
    d->active = true;
    // the records into a list at its head, then the list from its head: the last record becomes edge 0
    for (size_t k = proto->edges.size(); k-- > 0;) {
        const CAIDynamicCellPrototype::Edge& r = proto->edges[k];
        uint16_t bits = uint16_t(r.flags & 0x33ff);
        if (r.flags & 0x400)
            bits |= 0x800;
        else if (r.flags & 0x4000)
            bits |= 0x8000;
        if (r.flags & 0x800)
            bits |= 0x400;
        else if (r.flags & 0x8000)
            bits |= 0x4000;
        m_dynEdges.push_back(std::make_unique<CAICellEdge>());
        CAICellEdge* e = m_dynEdges.back().get();
        e->dynamic = true;
        e->Init(bits, r.parm, uint8_t(k), d);
        e->v1 = r.b;
        e->v2 = r.a;
        d->AddEdge(e);  // CAIDynamicCell::AddEdge 0x286758: CAICell::AddEdge and the local copy
        d->local.push_back(*e);
    }
    d->SetMatrix(m);
    m_dynList.insert(m_dynList.begin(), d);
    ++cellmapRevision;
    return d;
}

bool CAICellmap::LineCellCollides(CAICell* cell, const Vec3& a, const Vec3& b, Vec3* hit, Vec3* normal,
                                  CAICellEdge** edge, bool blocked, std::vector<CAICell*>* list, const CAICell* skip,
                                  bool blockedBit3, bool skipDynamic) {
    m_lccBlockedBit3 = blockedBit3;
    m_lccSkipDynamic = skipDynamic;
    m_lccHit = hit, m_lccNormal = normal, m_lccEdge = edge;
    if (!cell || !cell->ContainsPoint(a, true, skip)) return false;
    return LineCellCollides_(cell, {a.x, 0.0f, a.z}, {b.x, 0.0f, b.z}, nullptr, blocked, list) != 0;
}

int CAICellmap::LineCellCollides_(CAICell* cell, const Vec3& a, const Vec3& b, CAICell* prev, bool blocked,
                                  std::vector<CAICell*>* list) {
    int result = 0;
    if (list) list->insert(list->begin(), cell);
    for (size_t i = 0; i < cell->fullEdges.size(); ++i) {
        CAICellEdge* e = cell->fullEdges[i];
        if (e->IsDynamic() && (m_lccSkipDynamic || !e->parent->IsActive())) continue;
        if (!e->IsParent(cell)) continue;
        const Vec3 v1 = e->v1, v2 = e->v2;
        const float nx = -(v2.z - v1.z), nz = v2.x - v1.x;
        if (prev && prev == e->other) continue;
        bool open = false;
        if (e->other) {
            if (m_lccBlockedBit3 && ((e->typeBits >> 3) & 1) != 0)
                open = false;
            else
                open = ((e->typeBits >> 8) & 1) == 0;
        }
        const int sa = 0.0f <= (a.x - v1.x) * nx + (a.z - v1.z) * nz ? 1 : -1;
        const int sb = 0.0f <= (b.x - v1.x) * nx + (b.z - v1.z) * nz ? 1 : -1;
        if (sa == sb) continue;
        const float lx = -(b.z - a.z), lz = b.x - a.x;
        const int s1 = 0.0f <= (v1.x - a.x) * lx + (v1.z - a.z) * lz ? 1 : -1;
        const int s2 = 0.0f <= (v2.x - a.x) * lx + (v2.z - a.z) * lz ? 1 : -1;
        if (s1 == s2) continue;
        // (VU0: the dot products of x, y and z; the normal's y is 0)
        const float da = std::fabs((a.x - v1.x) * nx + (a.y - v1.y) * 0.0f + (a.z - v1.z) * nz);
        const float total = da + std::fabs((b.x - v1.x) * nx + (b.y - v1.y) * 0.0f + (b.z - v1.z) * nz);
        if (!open || total == 0.0f) {
            const float t = total == 0.0f ? 0.0f : da / total;
            if (m_lccHit) *m_lccHit = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
            if (m_lccNormal) *m_lccNormal = Unit({nx, 0.0f, nz});
            if (m_lccEdge) *m_lccEdge = e;
            return 1;
        }
        const float t = da / total;
        const Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
        const bool atB = std::fabs(p.x - b.x) <= 0.001f && std::fabs(p.y - b.y) <= 0.001f && std::fabs(p.z - b.z) <= 0.001f;
        if (!atB) result = LineCellCollides_(e->other, p, b, cell, blocked, list);
        if (result) return 1;
    }
    return result;
}

// 0x2864f8, 0x49d3c8, 0x49d400. The reverse edge retains its bits.
// Pathfinding also checks the blocked flag on the cell across the portal.
bool CAICellmap::BlockEdge(const Vec3& point, bool block, bool wallOnly) {
    auto* cell = GetCell(point);
    auto* edge = cell ? cell->FindNearestEdge(point, true, nullptr, nullptr) : nullptr;
    if (!edge) return false;
    auto* havok = CHavokManager::Get();
    if (wallOnly) {
        havok->AddGhostWall(edge->v1, edge->v2, point);
        return true;
    }
    edge->Block(block);
    if (block) havok->AddGhostWall(edge->v1, edge->v2, point);
    else havok->RemoveGhostWall(point);
    if (auto* other = edge->other) {
        ++cellmapRevision;
        if (block) other->flags |= CAICell::kBlocked;
        else other->flags &= ~uint32_t(CAICell::kBlocked);
        other->Dirty();
    }
    return true;
}

CAICell* CAICellmap::GetCell(const Vec3& p, const CAICell* skip) const {
    const std::vector<CAICell*>* l = &m_list;
    if (m_gridOn && m_levelWidth != 0.0f && m_levelHeight != 0.0f) {
        const float fx = (p.x + m_levelWidth * 0.5f) / (m_levelWidth * 0.03125f);
        const float fz = (p.z + m_levelHeight * 0.5f) / (m_levelHeight * 0.03125f);
        // (cvt.w.s truncates; the column is compared unsigned, the row signed)
        const uint32_t col = uint32_t(int32_t(fx));
        const int32_t row = int32_t(fz);
        if (col <= 0x1f && row >= 0 && row < 32) l = &m_grid[row][col];
    }
    for (CAICell* c : *l)
        if (c != skip && c->ContainsPoint(p, true, skip)) return c;
    return nullptr;
}

bool CAICellmap::IntersectCircle(const Vec3& centre, float r, std::vector<CAICellEdge*>* out, CAICell* cell) {
    ++m_visit;
    m_centreY = centre;
    m_centre = {centre.x, 0, centre.z};
    m_radius = r;
    if (!cell && !(cell = GetCell(centre))) return false;
    FindEdgesInCircle(cell, out);
    return !out->empty();
}

void CAICellmap::FindEdgesInCircle(CAICell* c, std::vector<CAICellEdge*>* found) {
    if (c->dirtyCounter == m_visit) return;
    c->dirtyCounter = m_visit;
    for (CAICellEdge* e : c->edges) {
        if (!(e->Distance(m_centre) <= m_radius + 0.2f)) continue;
        if (!(std::fabs(m_centreY.y - c->plane) <= 2.0f)) continue;
        bool cross = true;
        if (e->IsClosed()) {
            if (m_active || ((e->typeBits >> 3) & 1) == 0) {
                // the edge's parent cell (GetParentCell) must be active: static cells always are
                if (e->parent->IsActive()) found->insert(found->begin(), e);
            }
        }
        if (cross && e->other) FindEdgesInCircle(e->other, found);
    }
    for (CAIDynamicCell* d : c->dynCells) FindEdgesInCircle(d, found);
}

bool CAICellmap::FreeCircleFromClosedEdges(const Vec3& centre, float r, Vec3* out, CAICell* cell, Normals* normals,
                                           bool any, bool active) {
    m_active = active;
    std::vector<CAICellEdge*> list;
    Vec3 p = centre;
    if (!IntersectCircle(p, r, &list, cell)) return false;
    p.y = 0.0f;
    while (!list.empty()) {
        float depth = FLT_MAX;
        Vec3 normal{};
        CAICellEdge* chosen = nullptr;
        for (size_t i = 0; i < list.size();) {
            CAICellEdge* e = list[i];
            if (!e->IsCollidable(any) || r + 0.2f < e->Distance(p)) {
                list.erase(list.begin() + long(i));
                continue;
            }
            const Vec3 a = e->v1, b = e->v2;
            Vec3 d = Unit(b - a);
            d.y = 0.0f;
            const Vec3 n{-d.z, 0.0f, d.x};
            const Vec3 pa = p - a, pb = p - b;
            int region;
            if (0.0f < -d.x * pa.x + -d.y + -d.z * pa.z) region = 0.0f < n.x * pa.x + 0.0f + n.z * pa.z ? 1 : 0;
            else if (0.0f < d.x * pb.x + 0.0f + d.z * pb.z) region = 0.0f < n.x * pb.x + 0.0f + n.z * pb.z ? 3 : 2;
            else region = 0.0f < n.x * pa.x + 0.0f + n.z * pa.z ? 4 : 5;
            switch (region) {
            case 0:  // before v1, behind the edge: the end as a plane, along -d
                normal = {-d.x, -0.0f, -d.z};
                depth = r - std::fabs(-d.x * pa.x + -d.z * pa.z);
                break;
            case 1:  // before v1, in front: away from v1
                depth = r - Len(p - a);
                normal = Unit(p - a);
                break;
            case 2:  // past v2, behind: along d
                normal = d;
                depth = r - std::fabs(d.x * pb.x + d.y * pb.y + d.z * pb.z);
                break;
            case 3:  // past v2, in front: away from v2
                depth = r - Len(p - b);
                normal = Unit(p - b);
                break;
            case 4:  // along the edge, in front: along the normal
                normal = n;
                depth = r - (n.x * pa.x + n.y * pa.y + n.z * pa.z);
                break;
            default:  // along the edge, behind it: through it
                normal = n;
                depth = n.x * -pa.x + n.y * -pa.y + n.z * -pa.z;
                depth = depth < r ? depth + r : -1.0f;
                break;
            }
            chosen = e;
            ++i;
        }
        if (depth == FLT_MAX) break;
        if (0.0f <= depth) {
            Vec3 n = normal;
            for (const Vec3& m : normals->list) {
                const float dot = n.x * m.x + n.y * m.y + n.z * m.z;
                if (0.0f < dot) n = Unit(n - m * dot);
            }
            ++normals->count;
            p = p + n * depth;
            normals->list.push_back({-n.x, -n.y, -n.z});
        }
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i] == chosen) {
                list.erase(list.begin() + long(i));
                break;
            }
    }
    *out = p;
    return true;
}

// ---- the edge data near a point

float AngleNormalize(float a) {
    constexpr float k2Pi = 6.2831855f;
    return a - std::floor(a / k2Pi) * k2Pi;
}
float VectorAngle2D(const Vec3& v) { return AngleNormalize(-Zero_atan2(v.z, v.x)); }
float CCWVectorAngleDiff(const Vec3& a, const Vec3& b) { return AngleNormalize(VectorAngle2D(b) - VectorAngle2D(a)); }

// The direction counter-clockwise more than half a turn from the edge (pointing into the wall side): along the edge,
// whichever way is nearer, its y kept, normalised
bool CAICellEdge::FacingInto(Vec3* dir) const {
    const Vec3 e{v2.x - v1.x, v2.y - v1.y, v2.z - v1.z};
    const float l = std::sqrt(e.x * e.x + e.y * e.y + e.z * e.z);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    const Vec3 u{e.x * inv, e.y * inv, e.z * inv};
    if (!(3.1415927f < CCWVectorAngleDiff(*dir, u))) return false;
    const float y = dir->y;
    const float d = u.x * dir->x + u.y * dir->y + u.z * dir->z;
    Vec3 r = 0.0f < d ? u : Vec3{-u.x, -u.y, -u.z};
    r.y = y;
    const float rl = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
    const float ri = rl != 0.0f ? 1.0f / rl : 0.0f;
    *dir = {r.x * ri, r.y * ri, r.z * ri};
    return true;
}

float CAICellmap::MeasureAngle(const CAICellEdge* e1, const CAICellEdge* e2, bool atV2) {
    const Vec3 a{e1->v2.x - e1->v1.x, 0.0f, e1->v2.z - e1->v1.z};
    const Vec3 b{e2->v1.x - e2->v2.x, 0.0f, e2->v1.z - e2->v2.z};
    const float r = CCWVectorAngleDiff(a, b);
    return atV2 ? r : 6.2831855f - r;
}

CAICellEdge* CAICellmap::FindSharedClosedEdge(CAICell* cell, CAICellEdge* edge, bool atV2, CAICell** outCell) const {
    auto step = [atV2](const CAICell* c, int idx) {
        const int n = int(c->edges.size());
        if (atV2) return idx < n - 1 ? (idx + 1) & 0xff : 0;
        return ((idx == 0 ? n : idx) - 1) & 0xff;
    };
    CAICell* cur = cell;
    CAICellEdge* e = cell->edges[size_t(step(cell, edge->index))];
    for (;;) {
        if (e->IsClosed()) {
            if (outCell) *outCell = cur;
            return e;
        }
        CAICell* o = e->other;
        if (int(o->edges.size()) <= int(e->otherIndex)) return nullptr;  // (the original tests <, then reads past)
        const CAICellEdge* twin = o->edges[e->otherIndex];
        e = o->edges[size_t(step(o, twin->index))];
        cur = o;
        if (o == cell) return nullptr;
    }
}

namespace {
// ComputeMovePoint 0x2800b8. Offset the wall into its cell. At a bend
// use the closest point on the second extended segment (ZeroRayRayDistance
// 0x423478). The cell vertices are horizontal, so an intersection or an
// endpoint projection supplies that point.
Vec3 WallMovePoint(const CAICellEdge& a, const CAICellEdge& b, bool atV2, float offset) {
    const Vec3 u = Unit(a.v2 - a.v1), v = Unit(b.v2 - b.v1);
    const Vec3 shift = a.InwardNormal() * offset, nextShift = b.InwardNormal() * offset;
    const Vec3 delta = u - v;
    if (std::fabs(delta.x) <= 0.01f && std::fabs(delta.y) <= 0.01f && std::fabs(delta.z) <= 0.01f)
        return (atV2 ? a.v2 : a.v1) + shift;

    const Vec3 a0 = a.v1 + shift - u * offset, a1 = a.v2 + shift + u * offset;
    const Vec3 b0 = b.v1 + nextShift - v * offset, b1 = b.v2 + nextShift + v * offset;
    const Vec3 d = a1 - a0, e = b1 - b0, r = a0 - b0;
    const float dd = scene::Dot(d, d), ee = scene::Dot(e, e), de = scene::Dot(d, e);
    const float dr = scene::Dot(d, r), er = scene::Dot(e, r);
    if (ee == 0) return b0;
    const float det = dd * ee - de * de;
    const float s = det > 0 ? std::clamp((de * er - ee * dr) / det, 0.0f, 1.0f) : 0.0f;
    const float t = (de * s + er) / ee;
    return b0 + e * std::clamp(t, 0.0f, 1.0f);
}
}  // namespace

// 0x285ff0. These callers ask only whether either walk reaches the
// destination edge. The final stretch along it is not charged.
bool CAICellmap::TraceWall(CAICellEdge* start, Vec3 position, CAICellEdge* target, float limit,
                           const Vec3& destination, bool* towardV2) const {
    if (!start || !target) return false;
    if (start == target) {
        if (towardV2) *towardV2 = scene::Dot(destination - position, target->v2 - target->v1) > 0;
        return true;
    }
    if (start->IsDynamic() || target->IsDynamic()) return false;
    const float offset = CAITuning::Get()->formationEdgeselectionsnapdistance;
    // With a direction output, compare both ways around the wall.
    // An equal length leaves the first (v1) direction in place.
    float best = 1e36f;
    for (bool atV2 : {false, true}) {
        auto* edge = start;
        Vec3 from = position;
        float length = 0;
        for (int step = 0; step < 101 && edge->parent; ++step) {
            auto* next = FindSharedClosedEdge(edge->parent, edge, atV2, nullptr);
            if (!next || next == start || (next->typeBits & 0x200)) break;
            Vec3 point = WallMovePoint(*edge, *next, atV2, offset);
            point.y = GetPlane(edge);
            length += Len(point - from);
            if (length > limit) break;
            if (next == target) {
                if (!towardV2) return true;
                if (length < best) {
                    best = length;
                    *towardV2 = atV2;
                }
                break;
            }
            from = point;
            edge = next;
        }
    }
    return best < 1e36f;
}

bool CAICellmap::IsCorner(CAICellEdge* e1, CAICellEdge* e2, bool atV2) const {
    const uint16_t bits = e1->typeBits;
    if (((atV2 ? bits >> 10 : bits >> 11) & 1) != 0 && !e1->IsLowWall()) return true;
    if (((atV2 ? bits >> 14 : bits >> 15) & 1) != 0) return false;
    if (e1->IsDynamic()) return false;
    const float a = MeasureAngle(e1, e2, atV2);
    if (3.1515927f < a && CAITuning::Get()->cellmapCollinearwallthreshold < a) return !e1->IsLowWall();
    if (a <= 3.1315928f) return false;
    return e1->IsLowWall() != e2->IsLowWall();
}

int CAICellmap::CalculatePositionCode(const Vec3* p, CAICell* cell, CAICellEdge* edge, float dist, bool atV2,
                                      float vertexDist, CAICellEdge** shared) const {
    if (shared) *shared = nullptr;
    if (!edge) return kPosOpen;
    const uint16_t bits = edge->typeBits;
    if ((bits >> 12) & 1) return kPosNoOrder;
    int code = kPosOpen;
    if (bits != 0 && ((bits >> 9) & 1) == 0 && dist < CAITuning::Get()->cellmapWallorderthreshold) {
        code = kPosWall;
        if (((bits >> 13) & 1) != 0 && !edge->IsDynamic()) return kPosCorner;
        if (vertexDist < CAITuning::Get()->cellmapCornerorderthreshold) {
            CAICellEdge* s = FindSharedClosedEdge(cell, edge, atV2, nullptr);
            if (shared) *shared = s;
            if (s) code = IsCorner(edge, s, atV2) ? kPosCorner : kPosWall;
        }
    }
    if (code == kPosWall) {
        if (bits & 0x17)
            code = kPosDoor;
        else if ((bits >> 5) & 1)
            code = kPosWallBit5;
        else if ((bits >> 8) & 1)
            code = kPosStairs;
    }
    if (cell->IsIndoor()) {
        if (cell->IsDoorSill() || !(code == kPosDoor || code == kPosStairs)) code = kPosOpen;
    }
    if (p) {
        const CAICell* c = GetCell(*p);
        if (!c || (c->IsIndoor() && !cell->IsIndoor())) code = kPosOpen;
    }
    return code;
}

bool CAICellmap::GetEdgeDataNearPoint(const Vec3& p, const Vec3* cellPos, CAICell* cell, EdgeData* out) const {
    if (!cell) cell = GetCell(p);
    if (!cell || cell->edges.empty()) return false;
    const Vec3 q{p.x, 0.0f, p.z};
    EdgeData d;
    for (CAICellEdge* e : cell->fullEdges) {  // GetFullEdgeList: head first
        if (!e->IsClosed()) continue;
        if (e->IsDynamic() && !e->parent->IsActive()) continue;
        Vec3 c;
        const float dist = e->Distance(q, &c);
        if (dist < d.distance) d.distance = dist, d.closest = c, d.edge = e;
    }
    if (!d.edge) {
        d.distance = 1e36f;
        d.closest = {1e36f, 1e36f, 1e36f};
    } else {  // GetEdgeProximityData
        const float d1 = Len(q - d.edge->v1), d2 = Len(q - d.edge->v2);
        if (d1 < d2)
            d.vertexDistance = d1, d.vertex = d.edge->v1, d.atV2 = false;
        else
            d.vertexDistance = d2, d.vertex = d.edge->v2, d.atV2 = true;
    }
    d.code = CalculatePositionCode(cellPos, d.edge ? d.edge->parent : nullptr, d.edge, d.distance, d.atV2,
                                   d.vertexDistance, &d.shared);
    *out = d;
    return true;
}

}  // namespace fsw::game
