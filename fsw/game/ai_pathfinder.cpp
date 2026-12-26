#include "game/ai_actions.h"

#include "scene/det_math.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <span>

#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/ai_tuning.h"
#include "game/objects.h"

namespace fsw::game {

using scene::Vec3;

namespace {
constexpr size_t kNoNode = std::numeric_limits<size_t>::max();

struct PathNode {
    Vec3 pos;
    CAICell* cell;
    const CAICellEdge* edge = nullptr;
    size_t across = kNoNode;
    size_t obstacle = kNoNode;
    size_t slot = 0, corner = 0;  // its place in the cell's list and in the obstacle's
};

bool IsOpenPortal(const CAICellEdge& edge, bool blockDoors) {
    if (!edge.other || edge.otherIndex >= edge.other->edges.size()) return false;
    const unsigned bits = edge.typeBits | edge.other->edges[edge.otherIndex]->typeBits;
    return !(bits & 0x100u) && !(blockDoors && (bits & 8u));
}

bool CanTraverseSegment(CAICellmap& map, const PathNode& from, const PathNode& to, bool blockDoors) {
    static std::vector<CAICell*> traversed;  // (the decisions run on one thread; kept for its memory)
    traversed.clear();
    const bool sameCell = from.cell == to.cell;
    if (map.LineCellCollides(from.cell, from.pos, to.pos, nullptr, nullptr, nullptr, false,
                             sameCell ? nullptr : &traversed, nullptr, blockDoors, false))
        return false;
    if (sameCell) return true;

    // The collision query works in X/Z. A clear segment must also reach the
    // destination cell, which can be on a different floor at the same X/Z.
    if (std::find(traversed.begin(), traversed.end(), to.cell) != traversed.end()) return true;

    // The trace stops at a portal within 1 mm of its endpoint. GetCell can
    // have assigned that point to the far side without the trace entering it.
    for (const CAICell* cell : traversed) {
        for (const CAICellEdge* edge : cell->edges) {
            if (edge->other == to.cell && IsOpenPortal(*edge, blockDoors) &&
                edge->Distance({to.pos.x, 0.0f, to.pos.z}) <= 0.001f)
                return true;
        }
    }
    return false;
}

float Distance(const Vec3& a, const Vec3& b) {
    const Vec3 d = a - b;
    return std::sqrt(scene::Dot(d, d));
}

Vec3 EdgeNormal(const CAICellEdge& edge) {
    const Vec3 direction = edge.v2 - edge.v1;
    return scene::Normalize({-direction.z, 0.0f, direction.x});
}

const CAICellEdge* EdgeSharingVertex(const CAICellEdge& edge, const Vec3& vertex) {
    const auto matches = [&](const Vec3& p) { return p.x == vertex.x && p.y == vertex.y && p.z == vertex.z; };
    for (const CAICellEdge* candidate : edge.parent->edges) {
        if (candidate != &edge && (matches(candidate->v1) || matches(candidate->v2))) return candidate;
    }
    return nullptr;
}

// A short edge has one node on each side. On a long edge the end nodes
// leave room for the walls that meet the portal, with a third node between them.
struct Portal {
    Vec3 node[3];
    unsigned count;
    const Vec3* begin() const { return node; }
    const Vec3* end() const { return node + count; }
};
Portal PortalNodes(const CAICell& cell, const CAICellEdge& edge, float spacing) {
    const Vec3 middle = (edge.v1 + edge.v2) * 0.5f;
    const Vec3 normal = EdgeNormal(edge);
    const auto placed = [&](Vec3 p) {
        p.y = cell.plane;
        return cell.ContainsPoint(p, false, nullptr) ? p : cell.GetPos();
    };
    if (Distance(edge.v1, edge.v2) < 3.0f * spacing) return {{placed(middle + normal * spacing)}, 1};

    const Vec3 direction = scene::Normalize(edge.v2 - edge.v1);
    const auto endNode = [&](bool atEnd) {
        const Vec3 vertex = atEnd ? edge.v2 : edge.v1;
        const CAICellEdge* wall = EdgeSharingVertex(edge, vertex);
        if (!wall) return placed(vertex + normal * 0.7f);

        const Vec3 alongPortal = direction * (atEnd ? -1.0f : 1.0f);
        const Vec3 wallDirection = scene::Normalize(wall->v2 - wall->v1);
        const Vec3 alongWall = wallDirection * (atEnd ? 1.0f : -1.0f);
        const Vec3 bisector = (alongPortal + alongWall) * 0.5f;
        const float halfAngle = CAICellmap::MeasureAngle(&edge, wall, atEnd) * 0.5f;
        const float clearance = scene::det::Sin(halfAngle);
        const Vec3 offset = scene::Dot(bisector, bisector) < 0.05f || clearance < 0.001f
                                ? normal * 0.7f : scene::Normalize(bisector) * (0.7f / clearance);
        return placed(vertex + offset);
    };
    const Vec3 first = endNode(false), last = endNode(true);
    return {{first, last, placed((first + last) * 0.5f)}, 3};
}

Vec3 ClosestPoint(Vec3 a, Vec3 b, Vec3 p) {
    const Vec3 v = b - a;
    const float vv = scene::Dot(v, v);
    return vv > 0 ? a + v * std::clamp(scene::Dot(p - a, v) / vv, 0.0f, 1.0f) : a;
}

void Tighten(CAICellmap& map, std::vector<Vec3>& path, bool blockDoors, std::vector<bool>* protectedNode = nullptr) {
    // Tighten 0x28c190 tests the sharpest horizontal turn first.
    // Only the post-obstacle pass supplies protected nodes and
    // CanShort's three-dimensional -0.2 cutoff.
    float ceiling = 1e36f;
    for (;;) {
        size_t remove = 0;
        float best = -1e36f;
        for (size_t i = 1; i + 1 < path.size(); ++i) {
            // 0x28e828 sets node flag 1 on inserted and replaced zone points.
            if (protectedNode && (*protectedNode)[i]) continue;
            auto incoming = path[i - 1] - path[i], outgoing = path[i + 1] - path[i];
            incoming.y = outgoing.y = 0;
            const float score = scene::Dot(scene::Normalize(incoming), scene::Normalize(outgoing));
            if (score > best && score < ceiling) {
                best = score;
                remove = i;
            }
        }
        if (!remove) break;
        // A failed CanShort excludes all turns tied with this one until a node is removed.
        ceiling = best;
        const auto& from = path[remove - 1];
        const auto& to = path[remove + 1];
        const auto& via = path[remove];
        if (std::fabs(from.y - to.y) > 2 ||
            (protectedNode && scene::Dot(scene::Normalize(from - via), scene::Normalize(to - via)) < -0.2f)) continue;
        auto* cell = map.GetCell(from);
        if (!cell) continue;
        if (!protectedNode) {
            auto* destination = map.GetCell(to);
            if (!destination || !CanTraverseSegment(map, {from, cell}, {to, destination}, blockDoors)) continue;
        } else if (map.LineCellCollides(cell, from, to, nullptr, nullptr, nullptr, false,
                                       nullptr, nullptr, blockDoors, false)) continue;
        ceiling = 1e36f;
        path.erase(path.begin() + remove);
        if (protectedNode) protectedNode->erase(protectedNode->begin() + remove);
    }
}

// The original's nodes stay with their cells, and only a dirty cell looks at its neighbours again
// (UpdateNeighbourVisibility 0x288d90). Here the graph stays as a whole until anything it is made of changes, and
// remembers which nodes see each other once a search has asked.
class WalkGraph {
public:
    static WalkGraph& Get(CAICellmap& map) {
        static WalkGraph graph;
        const float spacing = CAITuning::Get()->formationLineformationspacing;
        if (graph.m_map != &map || graph.m_revision != cellmapRevision || graph.m_spacing != spacing) {
            graph.m_map = &map;
            graph.m_revision = cellmapRevision;
            graph.m_spacing = spacing;
            graph.Build();
        }
        return graph;
    }

private:
    void Build() {
        const float spacing = m_spacing;
        m_nodes.clear();
        m_obstacles.clear();
        for (auto& nodes : m_cells) nodes.clear();
        m_cells.resize(m_map->Cells().size());
        for (CAICell* cell : m_map->CellList()) {
            for (CAICellEdge* edge : cell->edges) {
                CAICell* other = edge->other;
                if (!other || cell->id >= other->id || !IsOpenPortal(*edge, false)) continue;
                CAICellEdge* twin = other->edges[edge->otherIndex];
                const Portal near = PortalNodes(*cell, *edge, spacing);
                const Portal far = PortalNodes(*other, *twin, spacing);
                size_t counterparts[3];
                unsigned count = 0;
                for (const Vec3& p : far) {
                    if (other->ContainsPoint(p, true, nullptr)) counterparts[count++] = Add(p, other, twin);
                }
                for (const Vec3& p : near) {
                    if (!cell->ContainsPoint(p, true, nullptr)) continue;
                    size_t best = kNoNode;
                    float bestDistance = std::numeric_limits<float>::infinity();
                    for (size_t candidate : std::span(counterparts, count)) {
                        if (m_nodes[candidate].across != kNoNode) continue;
                        const float distance = Distance(p, m_nodes[candidate].pos);
                        if (distance < bestDistance && CanTraverseSegment(*m_map, {p, cell}, m_nodes[candidate], false)) {
                            best = candidate;
                            bestDistance = distance;
                        }
                    }
                    const size_t node = Add(p, cell, edge);
                    if (best != kNoNode) {
                        m_nodes[node].across = best;
                        m_nodes[best].across = node;
                    }
                }
            }
        }
        for (const CAIDynamicCell* obstacle : m_map->DynamicCells()) {
            if (!obstacle->IsActive()) continue;
            // CalcGraphNodes (0x286ce0) calls FindNeighbours (0x288ef0)
            // for both the obstacle and the floor cell at the offset point.
            // The corner can be across a portal outside the footprint.
            auto& corners = m_obstacles.emplace_back();
            for (const CAICellEdge* edge : obstacle->edges) {
                const CAICellEdge* adjoining = EdgeSharingVertex(*edge, edge->v1);
                if (!adjoining) continue;
                const Vec3 normals = EdgeNormal(*edge) + EdgeNormal(*adjoining);
                const Vec3 outward = scene::Dot(normals, normals) < 0.04f ? EdgeNormal(*edge) : scene::Normalize(normals);
                const Vec3 candidate = edge->v1 + outward * 0.5f;
                CAICell* cell = m_map->GetCell(candidate);
                if (!cell) continue;
                const size_t node = Add(candidate, cell, edge);
                m_nodes[node].obstacle = m_obstacles.size() - 1;
                m_nodes[node].corner = corners.size();
                corners.push_back(node);
            }
        }
        // room for every ordered pair of a cell's nodes, then of an obstacle's
        size_t pairs = 0;
        m_cellPairs.clear();
        for (const auto& nodes : m_cells) {
            m_cellPairs.push_back(pairs);
            pairs += nodes.size() * nodes.size();
        }
        m_obstaclePairs.clear();
        for (const auto& corners : m_obstacles) {
            m_obstaclePairs.push_back(pairs);
            pairs += corners.size() * corners.size();
        }
        m_sees.assign(pairs, Unknown);
    }

    // CanTraverseSegment between two nodes of a list, answered once.
    bool Sees(size_t from, size_t to, size_t pair) const {
        uint8_t& known = m_sees[pair];
        if (known == Unknown) known = CanTraverseSegment(*m_map, m_nodes[from], m_nodes[to], false) ? Yes : No;
        return known == Yes;
    }
    // ... `to` at `index` of the list of `from`'s cell / obstacle
    bool SeesInCell(size_t from, size_t to, size_t index) const {
        const PathNode& node = m_nodes[from];
        const size_t cell = size_t(node.cell->id);
        return Sees(from, to, m_cellPairs[cell] + node.slot * m_cells[cell].size() + index);
    }
    bool SeesCorner(size_t from, size_t to, size_t index) const {
        const PathNode& node = m_nodes[from];
        return Sees(from, to, m_obstaclePairs[node.obstacle] + node.corner * m_obstacles[node.obstacle].size() + index);
    }

public:
    bool Search(const Vec3& from, CAICell* startCell, const Vec3& to, CAICell* endCell,
                bool allowIndoorChange, bool squad, std::vector<Vec3>* result) {
        // Pathfind 0x28ce14..0x28ce2c selects one node at each end.
        // Search 0x49e3c0 starts at the destination and works back.
        const size_t end = ChooseNodeByCell(from, startCell, to);
        const size_t start = ChooseNodeByCell(to, endCell, from);
        if (start == kNoNode || end == kNoNode) return false;
        const Vec3 target = m_nodes[end].pos;
        // The open list is kept sorted by InsertSortedFunc 0x49e2e0 with
        // OpenListSort 0x49e1b8: a node goes in front of the first entry
        // with a strictly larger total, so equal totals leave first in,
        // first out. A re-opened node is removed and inserted again, which
        // puts it behind its equals; the sequence number does the same.
        struct Candidate {
            size_t node;
            float total;
            float travelled;
            unsigned sequence;
            bool operator>(const Candidate& other) const {
                return total > other.total || (total == other.total && sequence > other.sequence);
            }
        };
        unsigned pushed = 0;
        std::priority_queue<Candidate, std::vector<Candidate>, std::greater<>> open;
        std::vector<float> costs(m_nodes.size(), std::numeric_limits<float>::infinity());
        std::vector<size_t> previous(m_nodes.size(), kNoNode);
        costs[start] = 0.0f;
        open.push({start, Distance(m_nodes[start].pos, target), 0.0f, pushed++});

        while (!open.empty()) {
            const Candidate current = open.top();
            open.pop();
            if (current.node == end) break;
            if (current.travelled > costs[current.node]) continue;
            const PathNode& node = m_nodes[current.node];
            const auto visit = [&](size_t next) {
                // UpdateNeighbourVisibility 0x288d90 marks the links of a cell a script has blocked, and NodeToNodeValid
                // 0x28c560 closes them to the player's teams alone: the enemies inside still come out.
                if (squad && (node.cell->IsBlocked() || m_nodes[next].cell->IsBlocked())) return;
                // It compares the owning edges only when both exist. FindPath 0x261728 passes action bit 3.
                const auto* edge = m_nodes[next].edge;
                if (!allowIndoorChange && node.edge && edge && node.edge->IsIndoor() != edge->IsIndoor()) return;
                const float cost = current.travelled + Distance(node.pos, m_nodes[next].pos);
                if (cost >= costs[next]) return;
                costs[next] = cost;
                previous[next] = current.node;
                open.push({next, cost + Distance(m_nodes[next].pos, target), cost, pushed++});
            };
            // Search walks the node's neighbour list (CAIGraphNode +4), which AddNeighbour 0x49dd00 prepends to.
            // BuildNeighbours 0x28b1b8 adds the link across the portal in its first pass and the visible nodes of
            // the same cell in its second, so the across link is the last one visited.
            if (node.obstacle != kNoNode) {
                const auto& corners = m_obstacles[node.obstacle];
                for (size_t i = 0; i < corners.size(); ++i)
                    if (node.cell != m_nodes[corners[i]].cell && SeesCorner(current.node, corners[i], i)) visit(corners[i]);
            }
            const auto& local = m_cells[size_t(node.cell->id)];
            for (size_t i = 0; i < local.size(); ++i)
                if (local[i] != current.node && SeesInCell(current.node, local[i], i)) visit(local[i]);
            if (node.across != kNoNode) visit(node.across);
        }
        if (start != end && previous[end] == kNoNode) return false;

        result->push_back(from);
        for (size_t node = end; node != kNoNode; node = previous[node]) result->push_back(m_nodes[node].pos);
        result->push_back(to);
        return true;
    }

private:
    // HaveUnblockedNeighbour 0x49df48 tests the link before applying
    // soldier-specific restrictions in NodeToNodeValid.
    bool HaveUnblockedNeighbour(size_t id) const {
        const auto& node = m_nodes[id];
        if (node.across != kNoNode) return true;
        const auto& local = m_cells[size_t(node.cell->id)];
        for (size_t i = 0; i < local.size(); ++i)
            if (local[i] != id && SeesInCell(id, local[i], i)) return true;
        if (node.obstacle == kNoNode) return false;
        const auto& corners = m_obstacles[node.obstacle];
        for (size_t i = 0; i < corners.size(); ++i)
            if (corners[i] != id && SeesCorner(id, corners[i], i)) return true;
        return false;
    }

    // ChooseNodeByCell 0x28c6a8 ranks visible nodes by squared distance
    // to the finite segment. AddNode prepends, so visit newest first.
    size_t ChooseNodeByCell(Vec3 from, CAICell* cell, Vec3 to) const {
        const auto& nodes = m_cells[size_t(cell->id)];
        size_t best = kNoNode;
        float bestDistance = 1e36f;
        for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
            const auto& pos = m_nodes[*it].pos;
            if (!HaveUnblockedNeighbour(*it) ||
                m_map->LineCellCollides(cell, from, pos, nullptr, nullptr, nullptr, false,
                                        nullptr, nullptr, true, false)) continue;
            const Vec3 delta = pos - ClosestPoint(from, to, pos);
            const float distance = scene::Dot(delta, delta);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = *it;
            }
        }
        return best;
    }

    size_t Add(const Vec3& p, CAICell* cell, const CAICellEdge* edge = nullptr) {
        const size_t id = m_nodes.size();
        auto& nodes = m_cells[size_t(cell->id)];
        m_nodes.push_back({p, cell, edge});
        m_nodes.back().slot = nodes.size();
        nodes.push_back(id);
        return id;
    }

    // what it was built from
    CAICellmap* m_map = nullptr;
    uint32_t m_revision = 0;
    float m_spacing = 0;

    std::vector<PathNode> m_nodes;
    std::vector<std::vector<size_t>> m_obstacles;
    std::vector<std::vector<size_t>> m_cells;
    enum : uint8_t { Unknown, No, Yes };
    std::vector<size_t> m_cellPairs, m_obstaclePairs;  // where a list's pairs start in m_sees
    mutable std::vector<uint8_t> m_sees;
};
}  // namespace

// AvoidOtherSoldiers 0x261480. Keep the first snapshot for retries of
// the same path. GetUSSoldierList (0x29b620) and AddPotentialObstacle
// each prepend, restoring the original roster order.
void CAISoldierPathAction::AvoidOtherSoldiers() {
    if (!(bits & 0x200)) {
        bits |= 0x200;
        obstacles.clear();
        for (const auto* other : CAIManager::Get()->USSoldiers()) {
            if (!other->team && (!(other->actorFlags & 2) || other->IsDeadOrKnockedOut())) continue;
            if (other == soldier || !other->body || (!other->side && soldier->side)) continue;
            if (!(other->flags98 & 0x2000)) {
                if (!(bits & 4) && other->ActiveTeam() == soldier->ActiveTeam()) continue;
                if (other->body->IsMoving()) continue;
            }
            // ConnectSiblings 0x261c28 links the two records with the same owner.
            const size_t circle = obstacles.size();
            obstacles.push_back({other->GetFeetPos(), other->GetStopFacing() * -1.0f});
            if (other->flags98 & 0x4000000) {
                obstacles[circle].sibling = circle + 1;
                obstacles.push_back({other->fireZonePos, other->fireZoneVec, 0, false, true, circle});
            }
        }
    }
    AdjustPathForObstacles();
}

namespace {
// ZeroRayRayDistance 0x423478. Project onto both finite segments,
// recomputing the first projection if the second clamps to an end.
float SegmentGap(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3& onPath) {
    const Vec3 u = b - a, v = d - c, r = a - c;
    const float uu = scene::Dot(u, u), vv = scene::Dot(v, v), uv = scene::Dot(u, v);
    const float det = uu * vv - uv * uv;
    const float t = det > 0 ? (uv * scene::Dot(v, r) - vv * scene::Dot(u, r)) / det : 0;
    const Vec3 onZone = ClosestPoint(c, d, a + u * std::clamp(t, 0.0f, 1.0f));
    onPath = ClosestPoint(a, b, onZone);
    return Distance(onPath, onZone);
}
}  // namespace

// HaveRoomForProne 0x24b6a0. Gather closed edges around each end
// and the midpoint, then measure them against the whole body segment.
bool CAISoldier::HaveRoomForProne(const Vec3& facing) const {
    const Vec3 feet = GetFeetPos();
    const Vec3 head = feet + facing * 1.8f;
    auto* map = CAICellmap::Get();
    std::vector<CAICellEdge*> edges;
    for (const auto& p : {head, feet, (head + feet) * 0.5f}) {
        auto* cell = map->GetCell(p);
        if (!cell) return false;
        map->IntersectCircle(p, 0.25f, &edges, cell);
    }
    Vec3 closest;
    for (const auto* edge : edges)
        if (SegmentGap(head, feet, edge->v1, edge->v2, closest) < 0.25f) return false;
    // HotdogIntersect 0x251fc0 / 0x24a420. Include a teammate's
    // reserved destination even before their path begins.
    if (team) {
        const Vec3 a{head.x, 0, head.z}, b{feet.x, 0, feet.z};
        const auto overlaps = [&](Vec3 p) { return Distance(p, ClosestPoint(a, b, p)) < 0.5f; };
        for (const auto* mate : team->soldiers) {
            if (mate == this || (mate->flags98 & 0x10)) continue;
            auto p = mate->GetFeetPos();
            p.y = 0;
            if (overlaps(p) || (mate->side == 0 && mate->squadDestination && overlaps(*mate->squadDestination)))
                return false;
        }
    }
    return true;
}

Vec3 CAISoldierPathAction::Obstacle::Rear() const {
    return pos - scene::Normalize(Vec3{direction.x, 0, direction.z}) * radius;
}

// PointInObstacle 0x28dc18. The rear cap extends another radius behind Rear().
bool CAISoldierPathAction::Obstacle::Contains(Vec3 point) const {
    return Distance(point, zone ? ClosestPoint(Rear(), pos + direction, point) : pos) < radius;
}

// 0x28d6c0 and 0x28d930. Either endpoint in any elongated zone
// suppresses all zone adjustments for this path. Circles remain independent.
void CAISoldierPathAction::AdjustPathForObstacles() {
    // 0x28d6c0 still calls Tighten when the obstacle list is empty.
    if (path.size() < 2 || (path.size() == 2 && obstacles.empty())) return;
    bool allowZones = true;
    for (auto& obstacle : obstacles) {
        if (obstacle.Contains(path.front()) || obstacle.Contains(path.back())) {
            obstacle.used = true;
            if (obstacle.zone) allowZones = false;
        }
    }
    std::vector<bool> protectedNode(path.size());
    constexpr float radius = Obstacle::radius;
    auto& map = *CAICellmap::Get();
    const auto clear = [&](Vec3 p, Vec3 closest, const Vec3* zoneOrigin = nullptr) {
        auto* cell = map.GetCell(p);
        CAICellmap::EdgeData edge;
        if (!cell || cell->IsBlocked() || !map.GetEdgeDataNearPoint(p, nullptr, cell, &edge) ||
            edge.distance < CAITuning::Get()->formationEdgeselectionsnapdistance) return false;
        CAICellEdge* hit = nullptr;
        if (!map.LineCellCollides(cell, p, closest, nullptr, nullptr, &hit, false, nullptr, nullptr,
                                  soldier->ActiveTeam() != nullptr, false)) return true;
        return zoneOrigin && hit && hit->IsDynamic() && hit->coverZone && hit->coverZone->ContainsPoint(*zoneOrigin);
    };
    struct Candidate {
        Obstacle* obstacle;
        float distance;
    };
    std::vector<Candidate> candidates;
    for (size_t i = 0; i + 1 < path.size(); ++i) {
        const float length = Distance(path[i], path[i + 1]);
        if (length <= 0.5f) continue;
        candidates.clear();
        for (auto& obstacle : obstacles) {
            const auto closest = ClosestPoint(path[i], path[i + 1], obstacle.pos);
            obstacle.along = Distance(path[i], closest) / length;
            const float distance = Distance(obstacle.pos, closest);
            // InsertSortedPtr 0x49e838. Near ties depend on the pair,
            // so the comparison is unsuitable for std::sort.
            const auto before = [&](const Candidate& other) {
                if (std::fabs(obstacle.along - other.obstacle->along) < 0.01f) {
                    if (obstacle.zone != other.obstacle->zone) return obstacle.zone;
                    if (!obstacle.zone) return distance < other.distance;
                }
                return obstacle.along < other.obstacle->along;
            };
            candidates.insert(std::find_if(candidates.begin(), candidates.end(), before), {&obstacle, distance});
        }
        // 0x28dec8 advances the previous iterator only if it exists.
        // Inserting a bend on the first segment leaves it null until
        // AdjustPathForObstacles advances to the next original segment.
        const bool hasPrevious = i != 0;
        for (const auto& candidate : candidates) {
            auto* obstacle = candidate.obstacle;
            if (obstacle->zone && !allowZones) continue;
            const Vec3 a = path[i], b = path[i + 1], delta = b - a;
            const float length2 = scene::Dot(delta, delta);
            if (length2 < 0.0625f) break;
            if (obstacle->used) continue;  // sibling already adjusted this segment
            if (obstacle->zone) {
                // 0x28e828. Both legs must be clear, even when replacing a node.
                const Vec3 rear = obstacle->Rear();
                Vec3 closest;
                if (SegmentGap(a, b, rear, obstacle->pos + obstacle->direction, closest) > radius ||
                    !clear(rear, closest, &obstacle->pos)) continue;
                auto* cell = map.GetCell(rear);
                const auto blocked = [&](Vec3 end) {
                    return map.LineCellCollides(cell, rear, end, nullptr, nullptr, nullptr, false,
                                                nullptr, nullptr, true, false);
                };
                if (blocked(a) || blocked(b)) continue;
                if (obstacle->Contains(a)) {
                    path[i] = rear;
                    protectedNode[i] = true;
                } else if (obstacle->Contains(b)) {
                    path[i + 1] = rear;
                    protectedNode[i + 1] = true;
                } else {
                    path.insert(path.begin() + i + 1, rear);
                    protectedNode.insert(protectedNode.begin() + i + 1, true);
                    ++i;
                }
                obstacle->used = true;
                if (obstacle->sibling < obstacles.size()) obstacles[obstacle->sibling].used = true;
                continue;
            }
            // 0x28dec8 skips both segments adjacent to a zone waypoint.
            if (protectedNode[i] || protectedNode[i + 1]) continue;
            const Vec3 center = obstacle->pos;
            const Vec3 closest = a + delta * std::clamp(scene::Dot(center - a, delta) / length2, 0.0f, 1.0f);
            if (Distance(center, closest) > radius) continue;
            Vec3 offset = scene::Normalize(Vec3{delta.z, 0, -delta.x}) * (radius + 0.01f);
            if (scene::Dot(offset, obstacle->direction) < 0) offset = offset * -1.0f;
            Vec3 waypoint = center + offset;
            if (!clear(waypoint, closest)) {
                waypoint = center - offset;
                if (!clear(waypoint, closest)) continue;
            }
            if (Distance(a, center) < radius) path[i] = waypoint;
            else if (Distance(b, center) < radius) path[i + 1] = waypoint;
            else {
                if (hasPrevious) {
                    auto prev = path[i - 1] - a;
                    prev.y = 0;
                    if (scene::Dot(prev, waypoint - a) > 0) continue;
                }
                path.insert(path.begin() + i + 1, waypoint);
                protectedNode.insert(protectedNode.begin() + i + 1, false);
                ++i;
            }
            obstacle->used = true;
            if (obstacle->sibling < obstacles.size()) obstacles[obstacle->sibling].used = true;
        }
    }
    Tighten(map, path, soldier->ActiveTeam() != nullptr, &protectedNode);
}

bool Pathfind(const Vec3& from, const Vec3& to, CAISoldier* soldier, bool tryShort,
              std::vector<Vec3>* out, bool allowIndoorChange) {
    CAICellmap& map = *CAICellmap::Get();
    CAICell* start = map.GetCell(from);
    CAICell* end = map.GetCell(to);
    out->clear();
    if (!start || !end) return false;
    const bool blockDoors = soldier && soldier->team;
    // CanShort (0x28bea8) checks IsIndoor on both endpoint cells.
    if (tryShort && start->IsIndoor() == end->IsIndoor() && std::fabs(to.y - from.y) <= 2.0f &&
        CanTraverseSegment(map, {from, start}, {to, end}, blockDoors)) {
        out->push_back(from);
        out->push_back(to);
        return true;
    }
    if (!WalkGraph::Get(map).Search(from, start, to, end, !soldier || allowIndoorChange,
                                    blockDoors && soldier->side == 0, out)) return false;
    Tighten(map, *out, blockDoors);
    return true;
}

}  // namespace fsw::game
