// The narrow phase: where the convex parts of two bodies touch
#include <algorithm>
#include <atomic>
#include <cfloat>

#include "fswth/libraries/physics/Closest.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/runtime/beside.h"

namespace fswth {

namespace {
// A polytope with its corners and planes in the world. The buffers live on between calls.
struct Placed {
    std::vector<hkVector4> verts, normals, edges;  // the normals with their plane's w
    const hkPolytope *p = nullptr;
    // An edge as the arc between the normals of its faces: two edges touch along their common normal only where the
    // arc of the one crosses the arc of the other's opposite
    struct Arc {
        hkVector4 point, along, n[2], pole;  // pole: n[1] x n[0]
    };
    std::vector<Arc> arcs;

    void addArc(const hkVector4 &from, const hkVector4 &to, const hkVector4 &n0, const hkVector4 &n1) {
        Arc arc{from, to - from, {n0, n1}, n1.cross(n0)};
        if (arc.along.normalize3() > 0.0001f && arc.pole.lengthSquared3() > 1e-6f)
            arcs.push_back(arc);
    }
    void setArcs() {
        arcs.clear();
        for (int i = 0; i < p->nSeams; i++) {
            const hkPolytope::Seam &seam = p->seams[i];
            addArc(verts[seam.vertex[0]], verts[seam.vertex[1]], normals[seam.face[0]], normals[seam.face[1]]);
        }
        // Around a flat outline the normal turns by half a circle, over the side
        if (p->nFaces == 2)
            for (int i = 0; i < p->faces[0].count; i++) {
                const hkVector4 &from = corner(0, i), &to = corner(0, i + 1);
                hkVector4 side = (to - from).cross(normals[0]);
                if (side.normalize3() < 0.0001f)
                    continue;
                addArc(from, to, normals[0], side);
                addArc(from, to, side, normals[1]);
            }
    }

    void set(const hkPolytope &poly, const hkTransform &t) {
        p = &poly;
        verts.resize(poly.nVerts);
        normals.resize(poly.nFaces);
        edges.resize(poly.nEdges);
        for (int i = 0; i < poly.nVerts; i++)
            verts[i] = t.transform(poly.verts[i]);
        for (int i = 0; i < poly.nFaces; i++) {
            normals[i] = t.m_rotation * poly.faces[i].plane;
            normals[i].w = poly.faces[i].plane.w - normals[i].dot3(t.m_translation);
        }
        for (int i = 0; i < poly.nEdges; i++)
            edges[i] = t.m_rotation * poly.edges[i];
    }
    const hkVector4 &corner(int face, int i) const { return verts[p->loop[p->faces[face].first + i % p->faces[face].count]]; }
    float lowest(const hkVector4 &n) const {
        float f = FLT_MAX;
        for (const hkVector4 &v : verts)
            f = std::min(f, n.dot3(v));
        return f;
    }
    float highest(const hkVector4 &n) const {
        float f = -FLT_MAX;
        for (const hkVector4 &v : verts)
            f = std::max(f, n.dot3(v));
        return f;
    }
};

// The nearest point of the hull's surface to a point outside
float PointToHull(const hkVector4 &p, const Placed &h, hkVector4 &on, hkVector4 &n) {
    float best = FLT_MAX, bestPlane = -FLT_MAX;
    int inside = -1;
    for (int f = 0; f < h.p->nFaces; f++) {
        const float d = h.normals[f].dot3(p) + h.normals[f].w;
        if (d > bestPlane) {
            bestPlane = d;
            inside = f;
        }
        if (d <= 0)
            continue;
        hkVector4 q = p - h.normals[f] * d;
        const int count = h.p->faces[f].count;
        float nearest = FLT_MAX;
        hkVector4 onEdge;
        bool within = true;
        for (int i = 0; i < count; i++) {
            const hkVector4 &a = h.corner(f, i), e = h.corner(f, i + 1) - a;
            if (e.cross(h.normals[f]).dot3(q - a) <= 0)
                continue;
            within = false;
            const hkVector4 c = a + e * std::clamp(e.dot3(p - a) / std::max(e.dot3(e), 1e-12f), 0.0f, 1.0f);
            if ((c - p).lengthSquared3() < nearest) {
                nearest = (c - p).lengthSquared3();
                onEdge = c;
            }
        }
        if (!within)
            q = onEdge;
        const float dd = within ? d * d : nearest;
        if (dd < best) {
            best = dd;
            on = q;
            n = h.normals[f];
        }
    }
    if (bestPlane <= 0) {
        n = h.normals[inside];
        on = p - n * bestPlane;
        return bestPlane;
    }
    const float d = std::sqrt(best);
    if (d > 0.0005f)
        n = (p - on) * (1.0f / d);
    return d;
}

// A triangle's corners so that its normal goes along n
void Turn(hkCorners &c, const hkVector4 &n) {
    if (c.na == 3 && (c.a[1] - c.a[0]).cross(c.a[2] - c.a[0]).dot3(n) < 0)
        std::swap(c.ia[1], c.ia[2]);
    if (c.nb == 3 && (c.b[1] - c.b[0]).cross(c.b[2] - c.b[0]).dot3(n) < 0)
        std::swap(c.ib[1], c.ib[2]);
}
// The highest number first, the others after it the way round they have
void Write(const uint16_t *index, int n, uint16_t *to) {
    const auto most = static_cast<int>(std::max_element(index, index + n) - index);
    for (int i = 0; i < n; i++)
        to[i] = index[(most + i) % n];
}

// The shortest way of a out of b: its direction, and how far it is, below 0
float WayOut(const Placed &a, const Placed &b, hkVector4 &way) {
    float best = -FLT_MAX;
    const auto offer = [&](const hkVector4 &n, float d, float handicap = 1e-6f) {
        if (d > best + handicap) {
            best = d;
            way = hkVector4(n.x, n.y, n.z);
        }
    };
    for (const hkVector4 &n : b.normals)
        offer(n, a.lowest(n) + n.w);
    for (const hkVector4 &n : a.normals)
        offer(-n, b.lowest(n) + n.w);
    if (a.p->nFaces && b.p->nFaces) {
        for (const Placed::Arc &u : a.arcs)
            for (const Placed::Arc &v : b.arcs) {
                const float c0 = -v.n[0].dot3(u.pole), c1 = -v.n[1].dot3(u.pole);
                if (c0 * c1 >= 0)
                    continue;
                const float a0 = -u.n[0].dot3(v.pole), a1 = -u.n[1].dot3(v.pole);
                if (a0 * a1 >= 0 || c0 * a1 >= 0)
                    continue;
                hkVector4 n = u.along.cross(v.along);
                if (n.normalize3() < 0.01f)
                    continue;
                if (n.dot3(v.n[0] + v.n[1]) < 0)
                    n = -n;
                offer(n, n.dot3(u.point - v.point));
            }
        return best;
    }
    // One of them is a point or a segment
    for (const hkVector4 &u : a.edges)
        for (const hkVector4 &v : b.edges) {
            hkVector4 n = u.cross(v);
            if (n.normalize3() < 0.01f)
                continue;
            offer(n, a.lowest(n) - b.highest(n));
            offer(-n, a.lowest(-n) - b.highest(-n));
        }
    if (best == -FLT_MAX) {
        way = hkVector4(0, 1, 0);
        best = a.lowest(way) - b.highest(way);
    }
    return best;
}

void Start(hkCorners &c, const hkFeature &from, const hkVector4 *a, const hkVector4 *b) {
    c.na = c.nb = 0;
    for (int i = 0; i < from.a; i++)
        c.addA(from.v[i], a[from.v[i]]);
    for (int i = 0; i < from.b; i++)
        c.addB(from.v[from.a + i], b[from.v[from.a + i]]);
}

// What a search needs to write in, kept between them. Two can go on at the same time, each with its own
struct Room {
    std::vector<hkVector4> cornersA, cornersB;
    Placed a, b;
};
Room g_rooms[2];

void Find(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &bInA, hkNearest &out, Room &room);
}  // namespace

bool hkCastSphereConvex(const hkVector4 &from, const hkVector4 &to, float radius, const hkPolytope &b, const hkTransform &tb,
        float &fraction, hkVector4 &n, hkVector4 &position) {
    constexpr float kNear = 0.01f;
    constexpr int kSteps = 20;
    static Placed hull;
    hull.set(b, tb);
    const hkVector4 path = to - from;
    const auto measure = [&](const hkVector4 &p) {
        float d;
        if (b.nFaces) {
            hkVector4 on;
            d = PointToHull(p, hull, on, n);
        } else {
            const hkVector4 &a = hull.verts[0], e = hull.verts.back() - a;
            const float ee = e.dot3(e);
            n = p - (a + e * (ee > 0 ? std::clamp(e.dot3(p - a) / ee, 0.0f, 1.0f) : 0.0f));
            d = n.normalize3();
            if (d < 1e-5f)
                n = hkVector4(0, 1, 0);
        }
        position = p + n * (b.radius - d);
        return d - radius - b.radius;
    };
    float d = measure(from);
    float inward = -path.dot3(n);
    if (d > inward || inward <= FLT_EPSILON)
        return false;
    fraction = d > 0 ? d / inward : 0;
    // The shape is convex: nothing is nearer than the distance along the normal allows. The one that comes near enough takes
    // the rest of that way at once, so a ball that would just pass an edge touches it.
    for (int i = 0; i < kSteps && d > kNear; i++) {
        d = measure(from + path * fraction);
        inward = -path.dot3(n);
        if (inward <= 0 || inward < fraction * inward + d)
            return false;
        fraction += d / inward;
    }
    return true;
}

void hkFindNearest(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &tb, hkNearest &out) {
    hkTransform bInA;
    bInA.setMulInverseMul(ta, tb);
    Find(a, ta, b, bInA, out, g_rooms[0]);
}
void hkFindNearestIn(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &bInA, hkNearest &out) {
    Find(a, ta, b, bInA, out, g_rooms[0]);
}

namespace {
void Find(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &bInA, hkNearest &out, Room &room) {
    room.cornersB.resize(b.nVerts);
    const hkVector4 *cornersA = a.verts;
    hkVector4 *cornersB = room.cornersB.data();
    for (int i = 0; i < b.nVerts; i++)
        cornersB[i] = bInA.transform(b.verts[i]);
    const hkCornersOf ofA{a.verts, cornersA, a.nVerts, nullptr, a.box, a.fours}, ofB{b.verts, cornersB, b.nVerts, &bInA.m_rotation, b.box, b.fours};
    hkFeature &f = out.feature;
    if (!f.a) {
        // The first time: a triangle as a whole and one corner, else one of each
        const hkVector4 &first = cornersA[ofA.first()];
        if (b.nVerts == 3) {
            const hkVector4 n = (cornersB[1] - cornersB[0]).cross(cornersB[2] - cornersB[0]);
            f = {1, 3, {static_cast<uint16_t>(ofA.farthest(n.dot3(first - cornersB[0]) < 0 ? -n : n)), 0, 1, 2}};
        } else {
            const hkVector4 &firstB = cornersB[ofB.first()];
            const int i = ofA.farthest(firstB - first);
            f = {1, 1, {static_cast<uint16_t>(i), static_cast<uint16_t>(ofB.farthest(cornersA[i] - firstB))}};
        }
    }
    hkCorners c;
    Start(c, f, cornersA, cornersB);
    if (hkFindNearestCorners(ofA, ofB, c)) {
        c.normal.normalize3();
    } else if (hkFindWayOut(ofA, ofB, bInA.m_translation, c)) {
        Turn(c, -c.normal);
    } else {
        // None was found: exactly, with the one just drawn out of the other the nearest feature is where they touch last
        Placed &pa = room.a, &pb = room.b;
        const hkPolytope whole = b.shape ? b.shape->getPolytope() : b;
        pa.set(a, hkTransform());
        pb.set(whole, bInA);
        pa.setArcs();
        pb.setArcs();
        hkVector4 way;
        const float depth = WayOut(pa, pb, way);
        const hkVector4 move = way * (0.05f - depth);
        room.cornersA.assign(a.verts, a.verts + a.nVerts);
        for (hkVector4 &p : room.cornersA)
            p += move;
        cornersA = room.cornersA.data();
        Start(c, f, cornersA, cornersB);
        hkFindNearestCorners({cornersA, cornersA, a.nVerts, nullptr, a.box}, ofB, c);
        c.normal = way;
        for (int i = 0; i < c.na; i++)
            c.a[i] -= move;
        Turn(c, -way);
    }
    const hkVector4 &normal = c.normal;
    const float distance = normal.dot3(c.a[0] - c.b[0]);
    f = {static_cast<uint8_t>(c.na), static_cast<uint8_t>(c.nb), {}};
    // A feature is told by its corners and the way round them, and that is the other one while they run into each other:
    // a point on a triangle starts anew when that begins or ends, as in the original
    Write(c.ia, c.na, f.v);
    Write(c.ib, c.nb, f.v + c.na);
    hkVector4 at;
    if (c.na > 1 && c.nb == 1) {
        at = c.b[0] + normal * b.radius;
    } else {
        at = c.a[0];
        if (c.na == 2 && c.nb == 2) {
            const hkVector4 along = c.a[1] - c.a[0];
            at += along * hkClosest(c.a[0], along, c.b[0], c.b[1] - c.b[0]).s;
        }
        at += normal * (b.radius - distance);
    }
    out.position = ta.transform(at);
    out.normal = ta.m_rotation * normal;
    out.normal.w = distance - a.radius - b.radius;
}
}  // namespace

bool hkFollowFeature(const hkFeature &f, const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &tb,
        const hkVector4 &apart, float tolerance, hkVector4 &position, hkVector4 &normal) {
    hkVector4 p[3], q[3];
    for (int i = 0; i < f.a; i++)
        p[i] = ta.transform(a.verts[f.v[i]]);
    for (int i = 0; i < f.b; i++)
        q[i] = tb.transform(b.verts[f.v[f.a + i]]);
    const float reach = (a.radius + b.radius + tolerance) * (a.radius + b.radius + tolerance);
    normal = hkVector4(apart.x, apart.y, apart.z);
    hkVector4 onA, way;  // from b to a
    // A corner beside an edge, no farther from it than they can touch: the nearest point of the edge
    const auto beside = [&](const hkVector4 &at, const hkVector4 *edge, hkVector4 &on) {
        const hkVector4 e = edge[1] - edge[0], to = at - edge[0];
        const float t = to.dot3(e), rest = (edge[1] - at).dot3(e);
        if (e.cross(to).lengthSquared3() > e.lengthSquared3() * reach || t < 0 || rest < 0)
            return false;
        on = edge[0] + e * (t / (t + rest));
        return true;
    };
    // A corner over a triangle
    const auto over = [&](const hkVector4 &at, const hkVector4 *t) {
        hkVector4 n = (t[1] - t[0]).cross(t[2] - t[0]);
        for (int i = 0; i < 3; i++)
            if ((t[(i + 1) % 3] - t[i]).cross(at - t[i]).dot3(n) < 0)
                return false;
        n.normalize3();
        normal = n.dot3(normal) < 0 ? -n : n;
        return true;
    };
    switch (f.a * 4 + f.b) {
    case 5:
        onA = p[0];
        way = p[0] - q[0];
        if (way.lengthSquared3() > reach)
            return false;
        break;
    case 6: {
        hkVector4 on;
        if (!beside(p[0], q, on))
            return false;
        onA = p[0];
        way = p[0] - on;
        break;
    }
    case 9:
        if (!beside(q[0], p, onA))
            return false;
        way = onA - q[0];
        break;
    case 7:
        if (!over(p[0], q))
            return false;
        onA = p[0];
        way = p[0] - q[0];
        break;
    case 13:
        if (!over(q[0], p))
            return false;
        way = p[0] - q[0];
        onA = q[0] + normal * normal.dot3(way);
        break;
    case 10: {
        // Two edges, as long as they cross seen along what stands on both
        const hkVector4 u = p[1] - p[0], v = q[1] - q[0], n = u.cross(v), byV = v.cross(n), byU = u.cross(n);
        const float a0 = (p[0] - q[0]).dot3(byV), a1 = (p[1] - q[0]).dot3(byV);
        const float b0 = (q[0] - p[0]).dot3(byU), b1 = (q[1] - p[0]).dot3(byU);
        if ((a0 < 0) == (a1 < 0) || (b0 < 0) == (b1 < 0))
            return false;
        onA = p[0] + u * (a0 / (a0 - a1));
        way = onA - (q[0] + v * (b0 / (b0 - b1)));
        break;
    }
    default:
        return false;
    }
    const float distance = normal.dot3(way);
    position = onA + normal * (b.radius - distance);
    normal.w = distance - a.radius - b.radius;
    return normal.w < tolerance;
}

bool hkWayOutOfBoth(const hkPolytope &a, const hkTransform &ta, const hkPolytope (&b)[2], const hkTransform &tb, hkVector4 (&position)[2],
        hkVector4 (&normal)[2]) {
    static std::vector<hkVector4> corners[2];
    hkTransform bInA;
    bInA.setMulInverseMul(ta, tb);
    for (int i = 0; i < 2; i++) {
        corners[i].resize(b[i].nVerts);
        for (int k = 0; k < b[i].nVerts; k++)
            corners[i][k] = bInA.transform(b[i].verts[k]);
    }
    const auto ofB = [&](int i) { return hkCornersOf{b[i].verts, corners[i].data(), b[i].nVerts, &bInA.m_rotation, b[i].box, b[i].fours}; };
    const hkCornersOf ofA{a.verts, a.verts, a.nVerts, nullptr, a.box, a.fours}, both[2] = {ofB(0), ofB(1)};
    hkVector4 way, on[2];
    if (!hkFindWayOutOfBoth(ofA, both, bInA.m_translation, way, on))
        return false;
    for (int i = 0; i < 2; i++) {
        position[i] = ta.transform(on[i]);
        normal[i] = ta.m_rotation * -way;
        normal[i].w = -way.w - a.radius - b[i].radius;
    }
    return true;
}

// ---- Two bodies

namespace {
constexpr float kDeep = -0.005f;     // a point that is not of a corner or of two edges starts only this deep
constexpr float kSearch = -0.01f;    // the nearest features are looked for only if the parts may be this deep
constexpr float kWeld = 0.0015f;     // how much deeper than an old point a new one on an edge of the mesh has to be
constexpr int kKeyBits = 20;

uint64_t PathKey(const hkCdBody &body) {
    uint64_t key = 0;
    for (const hkCdBody *p = &body; p->m_parent; p = p->m_parent)
        key = key << kKeyBits | (p->m_shapeKey & 0xfffff);
    return key;
}
}  // namespace

struct hkWorld::Narrow {
    Narrow(hkWorld &world, hkBodyPair &pair, float dt)
        : m_world(world), m_pair(pair), m_filter(world.m_collisionFilter), m_tolerance(world.m_collisionTolerance) {
        const hkMotion &a = pair.a->m_motion, &b = pair.b->m_motion;
        m_way = (a.m_movedLinear - b.m_movedLinear) * dt;
        m_turn = a.m_movedAngular.length3() * dt * pair.a->m_radius + b.m_movedAngular.length3() * dt * pair.b->m_radius;
        m_anew = pair.a->m_warped || pair.b->m_warped;
    }

    // Every part of A against every part of B
    struct PartsOfA final : hkLeafVisitor {
        explicit PartsOfA(Narrow &narrow) : n(narrow) {}
        bool wants(const hkCdBody &, uint32_t info) override { return n.meets(n.m_pair.b, info); }
        bool mesh(const hkMoppBvTreeShape &, const hkCdBody &) override { return true; }  // two meshes do not touch
        void leaf(const hkConvexShape &shape, const hkCdBody &body) override {
            PartsOfB parts(n, shape, body);
            const hkCollidable &b = n.m_pair.b->m_collidable;
            b.m_shape->forEachLeaf(b, hkAabb({-FLT_MAX, -FLT_MAX, -FLT_MAX}, {FLT_MAX, FLT_MAX, FLT_MAX}), parts);
        }
        Narrow &n;
    };
    struct PartsOfB final : hkLeafVisitor {
        PartsOfB(Narrow &narrow, const hkConvexShape &shape, const hkCdBody &body)
            : n(narrow), a(shape), ca(body), pa(shape.getPolytope()), key(PathKey(body)) {
            if (pa.nVerts > 4 && !pa.box && fours.set(pa.verts, pa.nVerts))
                pa.fours = &fours;
        }
        bool wants(const hkCdBody &, uint32_t info) override { return n.meets(n.m_pair.a, info); }
        bool mesh(const hkMoppBvTreeShape &shape, const hkCdBody &body) override {
            n.overMesh(a, ca, pa, key, shape, body);
            return true;
        }
        void leaf(const hkConvexShape &shape, const hkCdBody &body) override {
            bool search;
            hkManifold *m = n.approach(key, PathKey(body), search);
            if (!m)
                return;
            const hkPolytope pb = shape.getPolytope();
            hkNearest now;
            if (search) {
                now.feature = m->nearest;
                hkFindNearest(pa, *ca.m_motion, pb, *body.m_motion, now);
            }
            n.touch(*m, search ? &now : nullptr, pa, ca, pb, body, false);
        }
        Narrow &n;
        const hkConvexShape &a;
        const hkCdBody &ca;
        hkFours fours;
        hkPolytope pa;
        const uint64_t key;
    };

    bool meets(const hkEntity *p, uint32_t info) const {
        return !m_filter || !info || m_filter->isCollisionEnabled(p->m_collidable.m_collisionFilterInfo, info);
    }

    // Where the manifold of two parts is, looked for from a place on; the size: there is none yet
    size_t find(uint64_t keyA, uint64_t keyB, size_t from) const {
        const std::vector<hkManifold> &all = m_pair.manifolds;
        for (size_t n = 0, i = from; n < all.size(); n++, i++) {
            if (i >= all.size())
                i -= all.size();
            if (all[i].key[0] == keyA && all[i].key[1] == keyB)
                return i;
        }
        return all.size();
    }
    // Nothing is known of them from the last step
    bool isNews(const hkManifold &m) const { return m_anew || m.stamp != m_world.m_stamp - 1; }

    // How far the two parts may have come together by the way of their bodies. null: not near
    hkManifold *approach(uint64_t keyA, uint64_t keyB, bool &search, bool always = false) {
        std::vector<hkManifold> &all = m_pair.manifolds;
        size_t i = find(keyA, keyB, m_at);
        const bool isNew = i == all.size();
        if (isNew) {
            i = std::min(m_at, all.size());
            all.insert(all.begin() + i, hkManifold{{keyA, keyB}});
        }
        m_at = i + 1;
        hkManifold &m = all[i];
        search = isNew || isNews(m);
        m.stamp = m_world.m_stamp;
        if (search)
            return &m;
        m.apart.w += m.apart.dot3(m_way) - m_turn;
        if (m.apart.w >= m_tolerance) {
            clear(m);
            return nullptr;
        }
        search = m.apart.w <= kSearch;
        return search || m.nPoints || always ? &m : nullptr;
    }

    void drop(hkManifold &m, int i) {
        if (m.points[i].id >= 0)
            m_world.removeContact(m_pair, m.points[i].id);
        m.points[i] = m.points[--m.nPoints];
    }
    void clear(hkManifold &m) {
        while (m.nPoints)
            drop(m, m.nPoints - 1);
        std::fill_n(m.places, 3, -1);
    }

    // The points of two parts now. search: what one has just found, if there was one; weld: B is a triangle of a mesh.
    // false: a search found nothing that counts
    bool touch(hkManifold &m, const hkNearest *search, const hkPolytope &a, const hkCdBody &ca, const hkPolytope &b, const hkCdBody &cb, bool weld) {
        const hkTransform &ta = *ca.m_motion, &tb = *cb.m_motion;
        bool found = !search;
        int from = 0;
        if (search) {
            const hkNearest &now = *search;
            m.nearest = now.feature;
            m.apart = now.normal;
            if (now.normal.w >= m_tolerance) {
                clear(m);
                return false;
            }
            const hkFeature &f = now.feature;
            for (int i = 0; i < m.nPoints && !found; i++)
                if (m.points[i].feature == f) {
                    std::swap(m.points[i], m.points[0]);
                    m.points[0].position = now.position;
                    m.points[0].normal = now.normal;
                    found = true;
                    from = 1;
                }
            // A corner touches at one place
            for (int i = 0; i < m.nPoints && !found;) {
                const hkFeature &o = m.points[i].feature;
                if ((f.a == 1 && o.a == 1 && f.v[0] == o.v[0]) || (f.b == 1 && o.b == 1 && f.v[f.a] == o.v[o.a]))
                    drop(m, i);
                else
                    i++;
            }
        }
        for (int i = from; i < m.nPoints;) {
            auto &p = m.points[i];
            if (hkFollowFeature(p.feature, a, ta, b, tb, m.apart, m_tolerance, p.position, p.normal))
                i++;
            else
                drop(m, i);
        }
        if (!found && search->normal.w < (search->feature.a + search->feature.b == 4 ? m_tolerance : kDeep))
            found = add(m, *search, ca, cb, weld);
        return found && m.nPoints;
    }

    bool add(hkManifold &m, const hkNearest &now, const hkCdBody &ca, const hkCdBody &cb, bool weld) {
        auto &p = m.points;
        const auto contact = [&] { return m_world.addContact(m_pair, ca, cb, now.position, now.normal); };
        if (m.nPoints == 4) {
            const int i = replaced(m, now);
            if (i == 4)
                return true;
            m_world.removeContact(m_pair, p[i].id);
            p[i] = p[0];
            const int id = contact();
            if (id < 0) {
                p[0] = p[--m.nPoints];
                return false;
            }
            p[0] = {now.feature, id, now.position, now.normal};
            return true;
        }
        // On an edge of the mesh: its neighbours have a say
        int id = -1;
        if (!weld || now.feature.b == 3) {
            id = contact();
            if (id < 0)
                return true;
        }
        p[m.nPoints++] = p[0];
        p[0] = {now.feature, id, now.position, now.normal};
        return true;
    }

    // Which of the four points makes room for the new one, so that they stay far from each other. 4: none
    static int replaced(const hkManifold &m, const hkNearest &now) {
        const auto &p = m.points;
        float d[4];
        for (int i = 0; i < 4; i++)
            d[i] = (p[i].position - now.position).lengthSquared3();
        const auto position = [&](int i) -> const hkVector4 & { return i == 4 ? now.position : p[i].position; };
        int far = 0, near = 0;
        for (int i = 1; i < 4; i++) {
            far = d[i] > d[far] ? i : far;
            near = d[i] < d[near] ? i : near;
        }
        int second = 4, third = 0, fourth = 0;
        float most = d[far] * 1.05f;
        for (int i = 0; i < 4; i++)
            if (const float f = (p[i].position - position(far)).lengthSquared3(); f > most) {
                most = f;
                second = i;
            }
        const hkVector4 line = position(far) - position(second);
        most = 0;
        for (int i = 0; i < 5; i++)
            if (const float f = (position(i) - position(far)).cross(line).lengthSquared3(); f > most) {
                most = f;
                third = i;
            }
        most = 0;
        for (int i = 0; i < 5; i++)
            if (const float f = (position(i) - position(third)).lengthSquared3(); f > most && i != far && i != second) {
                most = f;
                fourth = i;
            }
        const auto kept = [&](int i) { return i == far || i == second || i == third || i == fourth; };
        const float deeper = now.normal.w - p[near].normal.w;
        if (!kept(4) && deeper < 0 && d[near] < deeper * deeper * 526.0f) {
            // Deeper and close by: for the one whose place and depth it takes best
            int best = 4;
            float ratio = 0.030461743f;
            for (int i = 0; i < 4; i++) {
                const float w = p[i].normal.w - now.normal.w, t = w * w + 1e-9f;
                if (d[i] * ratio < t) {
                    best = i;
                    if (i < 3)
                        ratio = t / (d[i] + 1e-9f);
                }
            }
            return best;
        }
        for (int i = 0; i < 4; i++)
            if (!kept(i))
                return i;
        return 4;
    }

    void overMesh(const hkConvexShape &a, const hkCdBody &ca, const hkPolytope &pa, uint64_t keyA, const hkMoppBvTreeShape &shape,
            const hkCdBody &body) {
        const uint64_t meshKey = PathKey(body);
        int depth = 0;
        for (const hkCdBody *p = &body; p->m_parent; p = p->m_parent)
            depth += kKeyBits;
        const hkMeshShape &mesh = *shape.getMesh();
        auto over = std::find_if(m_pair.meshes.begin(), m_pair.meshes.end(),
                [&](const hkMeshOverlap &o) { return o.key[0] == keyA && o.key[1] == meshKey; });
        const bool isNew = over == m_pair.meshes.end();
        if (isNew)
            over = m_pair.meshes.insert(over, hkMeshOverlap{{keyA, meshKey}});
        over->seen = true;

        hkTransform aInB;
        aInB.setMulInverseMul(*body.m_motion, *ca.m_motion);
        hkAabb box;
        a.getAabb(aInB, m_tolerance * 0.5f, box);
        if (isNew || m_anew || !over->box.contains(box)) {
            // A little more, and most of it ahead
            const hkVector4 ahead = body.m_motion->m_rotation.transposed(m_way), size = (box.m_max - box.m_min) * 0.4f;
            box.expandBy(m_tolerance * 0.5f);
            for (int i = 0; i < 3; i++) {
                box.m_min[i] += std::max(std::min(ahead[i], 0.0f) * 2.0f, -size[i]);
                box.m_max[i] += std::min(std::max(ahead[i], 0.0f) * 2.0f, size[i]);
            }
            over->box = box;
            over->near.clear();
            shape.queryAabb(box, over->near);
            std::sort(over->near.begin(), over->near.end());
            const auto isOf = [&](const hkManifold &m) {
                return m.key[0] == keyA && (depth ? m.key[1] & ((uint64_t(1) << depth) - 1) : 0) == meshKey;
            };
            for (size_t i = 0; i < m_pair.manifolds.size();) {
                hkManifold &m = m_pair.manifolds[i];
                if (!isOf(m) || std::binary_search(over->near.begin(), over->near.end(), static_cast<unsigned int>(m.key[1] >> depth))) {
                    i++;
                    continue;
                }
                clear(m);
                m_pair.manifolds.erase(m_pair.manifolds.begin() + i);
                m_at -= i < m_at;
            }
        }
        std::vector<Triangle> touched;
        const hkCapsuleShape *capsule = a.getType() == HK_SHAPE_CAPSULE ? static_cast<const hkCapsuleShape *>(&a) : nullptr;
        hkTransform meshInA;
        if (!capsule)
            meshInA.setMulInverseMul(*ca.m_motion, *body.m_motion);
        std::vector<hkMeshSearch> &ahead = m_world.m_searches;
        ahead.clear();
        if (m_world.m_beside && !capsule && over->near.size() >= SEARCHES_FOR_TWO)
            searchAhead(over->near, keyA, meshKey, depth, {mesh, pa, *ca.m_motion, meshInA, ahead});
        size_t done = 0;
        for (const unsigned int key : over->near) {
            bool search;
            hkManifold *m = approach(keyA, static_cast<uint64_t>(key) << depth | meshKey, search, capsule);
            if (!m)
                continue;
            const hkTriangleShape triangle = mesh.getTriangle(key);
            if (capsule) {
                capsuleOn(*m, *capsule, ca, triangle, body, touched, key);
                continue;
            }
            const hkPolytope corners = triangle.getCorners();
            hkNearest now;
            const hkNearest *found = nullptr;
            if (search && ahead.empty()) {
                now.feature = m->nearest;
                Find(pa, *ca.m_motion, corners, meshInA, now, g_rooms[0]);
                found = &now;
            } else if (search) {
                found = &ahead[done++].now;
            }
            if (touch(*m, found, pa, ca, corners, hkCdBody(&triangle, body.m_motion, &body, key), true))
                touched.push_back({m_at - 1, key, 0, true, -1});
        }
        weld(touched, pa, ca, mesh, body, capsule);
    }

    // The searches of a part over a mesh, if they are many: none hangs on what another one finds, so they are worked out by two at
    // once before the triangles are gone through in their order
    struct Searches {
        const hkMeshShape &mesh;
        const hkPolytope &a;
        const hkTransform &ta, &meshInA;
        std::vector<hkMeshSearch> &all;
        std::atomic<size_t> next = 0;

        void run(Room &room) {
            for (size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < all.size();)
                Find(a, ta, mesh.getTriangle(all[i].key).getCorners(), meshInA, all[i].now, room);
        }
    };
    static constexpr size_t SEARCHES_FOR_TWO = 6;

    void searchAhead(const std::vector<unsigned int> &near, uint64_t keyA, uint64_t meshKey, int depth, Searches searches) {
        // Which ones approach() will ask for
        size_t at = m_at;
        for (const unsigned int key : near) {
            const size_t i = find(keyA, static_cast<uint64_t>(key) << depth | meshKey, at);
            if (i == m_pair.manifolds.size()) {
                searches.all.push_back({key, {}});
                continue;
            }
            at = i + 1;
            const hkManifold &m = m_pair.manifolds[i];
            if (isNews(m) || m.apart.w + (m.apart.dot3(m_way) - m_turn) <= kSearch)
                searches.all.push_back({key, {m.nearest, {}, {}}});
        }
        if (searches.all.size() < SEARCHES_FOR_TWO) {
            searches.all.clear();
            return;
        }
        const bool beside = m_world.m_beside->Offer([](void *p) { static_cast<Searches *>(p)->run(g_rooms[1]); }, &searches);
        searches.run(g_rooms[0]);
        if (beside)
            m_world.m_beside->TakeBack();
    }

    // A triangle with one of its points
    struct Triangle {
        size_t manifold;
        unsigned int key;
        int point;
        bool speaks;  // the nearest or the newest: what the others are measured by
        int id;
    };

    void capsuleOn(hkManifold &m, const hkCapsuleShape &a, const hkCdBody &ca, const hkTriangleShape &b, const hkCdBody &cb,
            std::vector<Triangle> &touched, unsigned int key) {
        const hkTransform &ta = *ca.m_motion, &tb = *cb.m_motion;
        const hkVector4 ends[2] = {ta.transform(a.m_vertices[0]), ta.transform(a.m_vertices[1])};
        const hkVector4 corners[3] = {tb.transform(b.m_vertices[0]), tb.transform(b.m_vertices[1]), tb.transform(b.m_vertices[2])};
        hkCapsulePoint now[3];
        hkCapsuleOnTriangle(ends, a.m_radius, corners, b.m_radius, hkTriangleMeasures(b.m_vertices), now);
        const int speaker = now[1].normal.w <= now[0].normal.w ? 1 : 0;
        m.apart = now[speaker].normal;
        m.nPoints = 0;
        for (int i = 0; i < 3; i++) {
            if (now[i].normal.w >= m_tolerance) {
                if (m.places[i] >= 0)
                    m_world.removeContact(m_pair, m.places[i]);
                m.places[i] = -1;
                continue;
            }
            if (m.places[i] < 0 || i == speaker)
                touched.push_back({m_at - 1, key, m.nPoints, i == speaker, -1});
            m.points[m.nPoints++] = {{}, m.places[i], now[i].position, now[i].normal};
        }
    }

    // A new point on an edge or a corner of a triangle counts only if no neighbour touches there better: else the edges
    // inside a floor would hold what slides over them
    void weld(std::vector<Triangle> &touched, const hkPolytope &pa, const hkCdBody &ca, const hkMeshShape &mesh, const hkCdBody &body,
            bool capsule) {
        const auto pointOf = [&](const Triangle &t) -> auto & { return m_pair.manifolds[t.manifold].points[t.point]; };
        std::vector<size_t> open, against;
        for (size_t i = 0; i < touched.size(); i++)
            if (pointOf(touched[i]).id < 0)
                open.push_back(i);
        for (const size_t i : open) {
            const auto &p = pointOf(touched[i]);
            bool rejected = false, conflict = false;
            for (size_t k = 0; k < touched.size() && !rejected; k++) {
                if (k == i || !touched[k].speaks)
                    continue;
                const auto &o = pointOf(touched[k]);
                const bool old = o.id >= 0;
                const hkVector4 way = o.position - p.position;
                const float same = p.normal.dot3(o.normal), f = (same - 1) * pa.radius, ahead = p.normal.dot3(way);
                const float g = -o.normal.dot3(way) + f;
                if (g > pa.radius || (same > 0.9999f && !old))
                    continue;
                if (old || same >= 0.8f || f + ahead + g >= 0.1f || pa.radius * -2 <= o.normal.w + p.normal.w)
                    rejected = p.normal.w > o.normal.w - (old ? kWeld : 0.0f);
                else
                    conflict = true;
            }
            if (rejected)
                continue;
            const hkTriangleShape triangle = mesh.getTriangle(touched[i].key);
            touched[i].id = m_world.addContact(m_pair, ca, hkCdBody(&triangle, body.m_motion, &body, touched[i].key), p.position, p.normal);
            if (conflict)
                against.push_back(i);
        }
        // Two that push against each other, the most opposite first: one way out of both, for this step
        for (const size_t i : against)
            pointOf(touched[i]).feature = {};
        while (against.size() > 1) {
            size_t x = 0, y = 1;
            float least = 2;
            for (size_t i = 0; i < against.size(); i++)
                for (size_t k = i + 1; k < against.size(); k++)
                    if (const float f = pointOf(touched[against[i]]).normal.dot3(pointOf(touched[against[k]]).normal); f < least) {
                        least = f;
                        x = i;
                        y = k;
                    }
            auto &p = pointOf(touched[against[x]]), &o = pointOf(touched[against[y]]);
            const hkTriangleShape s = mesh.getTriangle(touched[against[x]].key), t = mesh.getTriangle(touched[against[y]].key);
            hkVector4 position[2], normal[2];
            if (hkWayOutOfBoth(pa, *ca.m_motion, {s.getCorners(), t.getCorners()}, *body.m_motion, position, normal)) {
                p.position = position[0];
                p.normal = normal[0];
                o.position = position[1];
                o.normal = normal[1];
            }
            // The last two fill the gaps
            const size_t n = against.size();
            against[y] = against[n - 1];
            against[x] = against[n - 2];
            against.resize(n - 2);
        }
        if (!against.empty() && touched[against[0]].id >= 0) {
            m_world.removeContact(m_pair, touched[against[0]].id);
            touched[against[0]].id = -1;
        }
        // A capsule's new contacts go to its free places from the last to the first: two at once change places (as in the original)
        for (size_t n = open.size(); n--;) {
            const Triangle &t = touched[open[n]];
            hkManifold &m = m_pair.manifolds[t.manifold];
            pointOf(t).id = t.id;
            if (capsule) {
                for (int i = 0; i < 3 && t.id >= 0; i++)
                    if (m.places[i] < 0) {
                        m.places[i] = t.id;
                        break;
                    }
            } else if (t.id < 0) {
                drop(m, 0);
            }
        }
    }

    void run() {
        PartsOfA parts(*this);
        const hkCollidable &a = m_pair.a->m_collidable;
        for (hkMeshOverlap &o : m_pair.meshes)
            o.seen = false;
        a.m_shape->forEachLeaf(a, hkAabb({-FLT_MAX, -FLT_MAX, -FLT_MAX}, {FLT_MAX, FLT_MAX, FLT_MAX}), parts);
        std::erase_if(m_pair.meshes, [](const hkMeshOverlap &o) { return !o.seen; });
        std::erase_if(m_pair.manifolds, [&](hkManifold &m) {
            if (m.stamp == m_world.m_stamp)
                return false;
            clear(m);
            return true;
        });
        for (const hkManifold &m : m_pair.manifolds)
            for (int i = 0; i < m.nPoints; i++)
                for (hkContact &c : m_pair.contacts)
                    if (c.id == m.points[i].id) {
                        c.position = m.points[i].position;
                        c.normal = m.points[i].normal;
                    }
    }

    hkWorld &m_world;
    hkBodyPair &m_pair;
    const hkGroupFilter *m_filter;
    const float m_tolerance;
    hkVector4 m_way;    // of A in the last step, as B sees it
    float m_turn;       // how much nearer a corner may have come by the turns
    bool m_anew;
    size_t m_at = 0;    // where the next parts were in the last step
};

void hkWorld::collidePair(hkBodyPair &pair, const hkStepInfo &step) {
    Narrow(*this, pair, step.m_deltaTime).run();
}

}  // namespace fswth
