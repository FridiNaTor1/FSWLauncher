#include "fswth/libraries/physics/Shapes.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

#include "fswth/import/triangle_tree.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

namespace {
hkShapeRayCastInput ToChild(const hkShapeRayCastInput &input, const hkTransform &t) {
    hkShapeRayCastInput r = input;
    r.m_from = t.inverseTransform(input.m_from);
    r.m_to = t.inverseTransform(input.m_to);
    return r;
}

// A solid of density 1, as the sums of its volume, its volume times centre and its tensor about the body's origin
void AddSolid(const hkTransform &t, float volume, const hkVector4 &center, const hkMatrix3 &inertia, hkMassProperties &sum) {
    const hkVector4 c = t.transform(center);
    const hkMatrix3 r = t.m_rotation * inertia * t.m_rotation.transpose();
    const float cc = c.dot3(c);
    hkVector4 *out = sum.m_inertiaTensor.columns();
    const hkVector4 *in = r.columns();
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            out[i][k] += in[i][k] + volume * ((i == k ? cc : 0.0f) - c[i] * c[k]);
    sum.m_volume += volume;
    sum.m_centerOfMass += c * volume;
}
}  // namespace

// ---- hkShape, hkConvexShape

void hkShape::castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body, hkRayHitCollector &collector) const {
    hkShapeRayCastOutput output;
    output.m_hitFraction = collector.m_earlyOutHitFraction;
    if (castRay(input, output)) {
        output.m_normal = body.m_motion->m_rotation * output.m_normal;
        output.m_shapeKey = body.m_shapeKey;
        collector.addRayHit(body, output);
    }
}

void hkConvexShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    const hkPolytope p = getPolytope();
    out = hkAabb();
    for (int i = 0; i < p.nVerts; i++)
        out.include(t.transform(p.verts[i]));
    out.expandBy(p.radius + tolerance);
}

void hkConvexShape::forEachLeaf(const hkCdBody &body, const hkAabb &, hkLeafVisitor &visitor) const {
    visitor.leaf(*this, body);
}

// ---- Sphere

hkPolytope hkSphereShape::getPolytope() const {
    static const hkVector4 s_Center;
    hkPolytope p;
    p.verts = &s_Center;
    p.nVerts = 1;
    p.radius = m_radius;
    return p;
}

bool hkSphereShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    const hkVector4 d = input.m_to - input.m_from;
    const float b = d.dot3(input.m_from), a = d.dot3(d), c = input.m_from.dot3(input.m_from) - m_radius * m_radius;
    if (b >= 0 || c < 0)
        return false;
    const float disc = b * b - a * c;
    if (disc <= 0)
        return false;
    const float t = (-b - std::sqrt(disc)) / a;
    if (t < 0 || t >= output.m_hitFraction)
        return false;
    output.m_hitFraction = t;
    output.m_normal = (input.m_from + d * t) * (1.0f / m_radius);
    output.m_shapeKey = HK_INVALID_SHAPE_KEY;
    return true;
}

void hkSphereShape::addMassProperties(const hkTransform &t, hkMassProperties &sum) const {
    hkMassProperties p;
    const float volume = 4.0f / 3.0f * 3.1415927f * m_radius * m_radius * m_radius;
    hkInertiaTensorComputer::computeSphereVolumeMassProperties(m_radius, volume, p);
    AddSolid(t, volume, hkVector4(), p.m_inertiaTensor, sum);
}

// ---- Capsule

hkPolytope hkCapsuleShape::getPolytope() const {
    hkPolytope p;
    p.verts = m_vertices;
    p.nVerts = 2;
    p.radius = m_radius;
    return p;
}

bool hkCapsuleShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    const hkVector4 a = m_vertices[0], axis = m_vertices[1] - a, d = input.m_to - input.m_from, m = input.m_from - a;
    const float aa = axis.dot3(axis), r2 = m_radius * m_radius;
    const float s0 = aa > 0 ? std::clamp(m.dot3(axis) / aa, 0.0f, 1.0f) : 0.0f;
    if ((m - axis * s0).lengthSquared3() < r2)
        return false;  // from inside
    float best = output.m_hitFraction;
    hkVector4 normal;
    bool hit = false;
    // The tube
    const float md = m.dot3(axis), nd = d.dot3(axis);
    const float qa = aa * d.dot3(d) - nd * nd, qb = aa * m.dot3(d) - nd * md, qc = aa * (m.dot3(m) - r2) - md * md;
    const float disc = qb * qb - qa * qc;
    if (qa > 0 && disc >= 0) {
        const float t = (-qb - std::sqrt(disc)) / qa, s = md + t * nd;
        if (t >= 0 && t < best && s >= 0 && s <= aa) {
            best = t;
            normal = (m + d * t - axis * (s / aa)) * (1.0f / m_radius);
            hit = true;
        }
    }
    // The ends
    if (!hit)
        for (const hkVector4 &c : m_vertices) {
            const hkVector4 e = input.m_from - c;
            const float b = d.dot3(e), dd = d.dot3(d), q = b * b - dd * (e.dot3(e) - r2);
            if (b >= 0 || q < 0)
                continue;
            const float t = (-b - std::sqrt(q)) / dd;
            if (t >= 0 && t < best) {
                best = t;
                normal = (e + d * t) * (1.0f / m_radius);
                hit = true;
            }
        }
    if (!hit)
        return false;
    output.m_hitFraction = best;
    output.m_normal = normal;
    output.m_shapeKey = HK_INVALID_SHAPE_KEY;
    return true;
}

void hkCapsuleShape::addMassProperties(const hkTransform &t, hkMassProperties &sum) const {
    hkVector4 axis = m_vertices[1] - m_vertices[0];
    const float h = axis.normalize3(), r2 = m_radius * m_radius;
    const float tube = 3.1415927f * r2 * h, ends = 4.0f / 3.0f * 3.1415927f * r2 * m_radius;
    const float along = tube * r2 * 0.5f + ends * r2 * 0.4f;
    const float across = tube * (r2 * 0.25f + h * h / 12.0f) + ends * (r2 * 0.4f + h * h * 0.25f + h * m_radius * 0.375f);
    hkMatrix3 inertia;
    hkVector4 *c = inertia.columns();
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            c[i][k] = (i == k ? across : 0.0f) + (along - across) * axis[i] * axis[k];
    AddSolid(t, tube + ends, (m_vertices[0] + m_vertices[1]) * 0.5f, inertia, sum);
}

// ---- Polytopes

hkPolytope hkPolytopeShape::getPolytope() const {
    hkPolytope p;
    p.verts = m_vertices.data();
    p.nVerts = static_cast<int>(m_vertices.size());
    p.faces = m_faces.data();
    p.nFaces = static_cast<int>(m_faces.size());
    p.loop = m_loop.data();
    p.edges = m_edges.data();
    p.nEdges = static_cast<int>(m_edges.size());
    p.seams = m_seams.data();
    p.nSeams = static_cast<int>(m_seams.size());
    p.radius = m_radius;
    p.box = m_isBox;
    return p;
}

namespace {
struct HullTriangle {
    int v[3];
    int next[3];  // over the edge v[i], v[i + 1]
    double n[3], d;
    double area;
    bool alive = true;
};

// The convex hull of points, one after the other
class HullBuilder {
public:
    explicit HullBuilder(const std::vector<hkVector4> &points) : m_points(points) {
        float size = 0;
        for (const hkVector4 &p : points)
            size = std::max({size, std::fabs(p.x - points[0].x), std::fabs(p.y - points[0].y), std::fabs(p.z - points[0].z)});
        m_epsilon = 1e-5 * size + 1e-7;
        if (!start())
            return;
        for (size_t i = 0; i < points.size(); i++)
            add(static_cast<int>(i));
    }

    std::vector<HullTriangle> m_triangles;

    double above(const HullTriangle &t, int p) const {
        const hkVector4 &v = m_points[p];
        return t.n[0] * v.x + t.n[1] * v.y + t.n[2] * v.z + t.d;
    }

private:
    HullTriangle make(int a, int b, int c) const {
        HullTriangle t{};
        t.alive = true;
        const hkVector4 &p = m_points[a], &q = m_points[b], &r = m_points[c];
        const double u[3] = {double(q.x) - p.x, double(q.y) - p.y, double(q.z) - p.z};
        const double w[3] = {double(r.x) - p.x, double(r.y) - p.y, double(r.z) - p.z};
        for (int i = 0; i < 3; i++)
            t.n[i] = u[(i + 1) % 3] * w[(i + 2) % 3] - u[(i + 2) % 3] * w[(i + 1) % 3];
        t.area = std::sqrt(t.n[0] * t.n[0] + t.n[1] * t.n[1] + t.n[2] * t.n[2]);
        for (double &n : t.n)
            n = t.area > 0 ? n / t.area : 0;
        t.d = -(t.n[0] * p.x + t.n[1] * p.y + t.n[2] * p.z);
        t.v[0] = a;
        t.v[1] = b;
        t.v[2] = c;
        return t;
    }

    bool start() {
        const int n = static_cast<int>(m_points.size());
        int a = 0, b = 0, c = 0, d = 0;
        for (int i = 0; i < n; i++)
            if (m_points[i].x < m_points[a].x)
                a = i;
        for (int i = 0; i < n; i++)
            if ((m_points[i] - m_points[a]).lengthSquared3() > (m_points[b] - m_points[a]).lengthSquared3())
                b = i;
        double best = 0;
        for (int i = 0; i < n; i++)
            if (const double area = make(a, b, i).area; area > best) {
                best = area;
                c = i;
            }
        if (best <= m_epsilon * m_epsilon)
            return false;
        const HullTriangle base = make(a, b, c);
        best = 0;
        for (int i = 0; i < n; i++)
            if (const double h = std::fabs(above(base, i)); h > best) {
                best = h;
                d = i;
            }
        if (best <= m_epsilon)
            return false;
        if (above(base, d) > 0)
            std::swap(b, c);
        m_triangles = {make(a, b, c), make(a, d, b), make(b, d, c), make(c, d, a)};
        for (HullTriangle &t : m_triangles)
            for (int i = 0; i < 3; i++)
                t.next[i] = find(t.v[(i + 1) % 3], t.v[i]);
        return true;
    }

    int find(int from, int to) const {
        for (size_t k = 0; k < m_triangles.size(); k++)
            for (int i = 0; i < 3; i++)
                if (m_triangles[k].v[i] == from && m_triangles[k].v[(i + 1) % 3] == to)
                    return static_cast<int>(k);
        return -1;
    }

    void add(int p) {
        int top = -1;
        double height = m_epsilon;
        for (size_t k = 0; k < m_triangles.size(); k++)
            if (const double h = m_triangles[k].alive ? above(m_triangles[k], p) : 0; h > height) {
                height = h;
                top = static_cast<int>(k);
            }
        if (top < 0)
            return;
        // What the point sees, in one piece, goes; its rim is joined with the point
        std::vector<int> seen{top};
        m_triangles[top].alive = false;
        struct Edge { int from, to, beyond; };
        std::vector<Edge> rim;
        for (size_t s = 0; s < seen.size(); s++)
            for (int i = 0; i < 3; i++) {
                const HullTriangle t = m_triangles[seen[s]];
                HullTriangle &other = m_triangles[t.next[i]];
                if (!other.alive)
                    continue;
                if (above(other, p) > 0) {
                    other.alive = false;
                    seen.push_back(t.next[i]);
                }
            }
        for (int k : seen)
            for (int i = 0; i < 3; i++)
                if (const HullTriangle &t = m_triangles[k]; m_triangles[t.next[i]].alive)
                    rim.push_back({t.v[i], t.v[(i + 1) % 3], t.next[i]});
        const int first = static_cast<int>(m_triangles.size());
        for (const Edge &e : rim)
            m_triangles.push_back(make(e.from, e.to, p));
        for (size_t k = 0; k < rim.size(); k++) {
            HullTriangle &t = m_triangles[first + k];
            t.next[0] = rim[k].beyond;
            HullTriangle &beyond = m_triangles[rim[k].beyond];
            for (int i = 0; i < 3; i++)
                if (beyond.v[i] == rim[k].to && beyond.v[(i + 1) % 3] == rim[k].from)
                    beyond.next[i] = first + static_cast<int>(k);
            for (size_t o = 0; o < rim.size(); o++) {
                if (rim[o].from == rim[k].to)
                    t.next[1] = first + static_cast<int>(o);
                if (rim[o].to == rim[k].from)
                    t.next[2] = first + static_cast<int>(o);
            }
        }
    }

    const std::vector<hkVector4> &m_points;
    double m_epsilon;
};
}  // namespace

void hkPolytopeShape::buildFaces() {
    HullBuilder hull(m_vertices);
    std::vector<HullTriangle> &triangles = hull.m_triangles;
    std::vector<int> order, face(triangles.size(), -1);
    for (size_t k = 0; k < triangles.size(); k++)
        if (triangles[k].alive)
            order.push_back(static_cast<int>(k));
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return triangles[a].area > triangles[b].area; });
    // Triangles that lie flat with the largest of them are one face
    for (int seed : order) {
        if (face[seed] >= 0)
            continue;
        const HullTriangle &s = triangles[seed];
        const int number = static_cast<int>(m_faces.size());
        face[seed] = number;
        std::vector<int> parts{seed};
        for (size_t k = 0; k < parts.size(); k++)
            for (int next : triangles[parts[k]].next) {
                const HullTriangle &t = triangles[next];
                if (face[next] >= 0 || (t.area > 0 && t.n[0] * s.n[0] + t.n[1] * s.n[1] + t.n[2] * s.n[2] < 0.999))
                    continue;
                if (std::max({std::fabs(hull.above(s, t.v[0])), std::fabs(hull.above(s, t.v[1])),
                            std::fabs(hull.above(s, t.v[2]))}) > 0.002)
                    continue;
                face[next] = number;
                parts.push_back(next);
            }
        // Around the rim
        std::vector<std::pair<int, int>> rim;
        for (int k : parts)
            for (int i = 0; i < 3; i++)
                if (face[triangles[k].next[i]] != number)
                    rim.push_back({triangles[k].v[i], triangles[k].v[(i + 1) % 3]});
        hkPolytope::Face out{hkVector4(static_cast<float>(s.n[0]), static_cast<float>(s.n[1]), static_cast<float>(s.n[2])),
                static_cast<int>(m_loop.size()), 0};
        for (int at = rim[0].first; out.count < static_cast<int>(rim.size());) {
            m_loop.push_back(static_cast<uint16_t>(at));
            out.count++;
            for (const auto &e : rim)
                if (e.first == at) {
                    at = e.second;
                    break;
                }
        }
        float top = -FLT_MAX;
        for (const hkVector4 &v : m_vertices)
            top = std::max(top, out.plane.dot3(v));
        out.plane.w = -top;
        m_faces.push_back(out);
    }
    if (triangles.empty())
        buildFlatFaces();
    for (const hkPolytope::Face &f : m_faces)
        for (int i = 0; i < f.count; i++) {
            const uint16_t a = m_loop[f.first + i], b = m_loop[f.first + (i + 1) % f.count];
            hkVector4 e = m_vertices[b] - m_vertices[a];
            if (e.normalize3() < 0.0001f)
                continue;
            bool known = false;
            for (const hkVector4 &o : m_edges)
                known |= std::fabs(o.dot3(e)) > 0.9999f;
            if (!known)
                m_edges.push_back(e);
        }
    buildSeams();
}

void hkPolytopeShape::buildSeams() {
    m_seams.clear();
    if (m_faces.size() <= 2)
        return;
    struct Half {
        uint32_t key;  // the lower corner first
        uint16_t face;
    };
    std::vector<Half> halves;
    for (size_t f = 0; f < m_faces.size(); f++)
        for (int i = 0; i < m_faces[f].count; i++) {
            const uint16_t a = m_loop[m_faces[f].first + i], b = m_loop[m_faces[f].first + (i + 1) % m_faces[f].count];
            halves.push_back({static_cast<uint32_t>(std::min(a, b)) << 16 | std::max(a, b), static_cast<uint16_t>(f)});
        }
    std::stable_sort(halves.begin(), halves.end(), [](const Half &a, const Half &b) { return a.key < b.key; });
    for (size_t i = 0; i + 1 < halves.size(); i++)
        if (halves[i].key == halves[i + 1].key) {
            m_seams.push_back({{static_cast<uint16_t>(halves[i].key >> 16), static_cast<uint16_t>(halves[i].key)},
                    {halves[i].face, halves[i + 1].face}});
            i++;
        }
}

// Corners in one plane (a sheet of tin or glass): the outline, seen from both sides
void hkPolytopeShape::buildFlatFaces() {
    const int n = static_cast<int>(m_vertices.size());
    hkVector4 normal;
    float best = 0;
    for (int b = 1; b < n; b++)
        for (int c = b + 1; c < n; c++) {
            const hkVector4 x = (m_vertices[b] - m_vertices[0]).cross(m_vertices[c] - m_vertices[0]);
            if (x.lengthSquared3() > best) {
                best = x.lengthSquared3();
                normal = x;
            }
        }
    if (best <= 0)
        return;
    normal.normalize3();
    normal.w = 0;
    // From one corner to the next that has all others to its left
    int at = 0;
    for (int i = 1; i < n; i++)
        if (m_vertices[i].x < m_vertices[at].x || (m_vertices[i].x == m_vertices[at].x && (m_vertices[i].y < m_vertices[at].y ||
                (m_vertices[i].y == m_vertices[at].y && m_vertices[i].z < m_vertices[at].z))))
            at = i;
    std::vector<uint16_t> outline;
    const int first = at;
    do {
        outline.push_back(static_cast<uint16_t>(at));
        int next = -1;
        for (int i = 0; i < n; i++) {
            const hkVector4 to = m_vertices[i] - m_vertices[at];
            if (to.lengthSquared3() < 1e-8f)
                continue;
            if (next < 0) {
                next = i;
                continue;
            }
            const hkVector4 known = m_vertices[next] - m_vertices[at];
            const float side = normal.dot3(known.cross(to));
            const float straight = 1e-5f * std::sqrt(known.lengthSquared3() * to.lengthSquared3());
            if (side < -straight || (side <= straight && to.lengthSquared3() > known.lengthSquared3()))
                next = i;
        }
        at = next;
    } while (at != first && static_cast<int>(outline.size()) < n);
    const int count = static_cast<int>(outline.size());
    for (int back = 0; back < 2; back++) {
        hkPolytope::Face face{back ? normal * -1.0f : normal, static_cast<int>(m_loop.size()), count};
        face.plane.w = -face.plane.dot3(m_vertices[first]);
        m_faces.push_back(face);
        for (int i = 0; i < count; i++)
            m_loop.push_back(outline[back ? count - 1 - i : i]);
    }
}

void hkPolytopeShape::addMassProperties(const hkTransform &t, hkMassProperties &sum) const {
    if (m_faces.size() == 2) {  // a sheet is as thick as its radius makes it
        const hkVector4 out = m_faces[0].plane * std::max(m_radius, 0.005f);
        std::vector<ZeroVector3> corners;
        for (int i = 0; i < m_faces[0].count; i++) {
            const hkVector4 &v = m_vertices[m_loop[i]];
            corners.push_back(ZeroVector3(v.x + out.x, v.y + out.y, v.z + out.z));
            corners.push_back(ZeroVector3(v.x - out.x, v.y - out.y, v.z - out.z));
        }
        hkConvexVerticesShape(corners.data(), static_cast<int>(corners.size()), {}, 0).addMassProperties(t, sum);
        return;
    }
    float volume = 0;
    hkVector4 center;
    float cov[3][3] = {};
    for (const hkPolytope::Face &face : m_faces) {
        const hkVector4 a = m_vertices[m_loop[face.first]];
        for (int i = 1; i + 1 < face.count; i++) {
            const hkVector4 b = m_vertices[m_loop[face.first + i]], c = m_vertices[m_loop[face.first + i + 1]];
            const float v = a.dot3(b.cross(c)) / 6.0f;
            const hkVector4 s = a + b + c;
            volume += v;
            center += s * (v * 0.25f);
            for (int j = 0; j < 3; j++)
                for (int k = 0; k < 3; k++)
                    cov[j][k] += v / 20.0f * (s[j] * s[k] + a[j] * a[k] + b[j] * b[k] + c[j] * c[k]);
        }
    }
    if (!(volume > 0))
        return;
    center *= 1.0f / volume;
    const float cc = center.dot3(center);
    hkMatrix3 inertia;
    hkVector4 *col = inertia.columns();
    const float trace = cov[0][0] + cov[1][1] + cov[2][2];
    for (int j = 0; j < 3; j++)
        for (int k = 0; k < 3; k++)
            col[j][k] = (j == k ? trace - volume * cc : 0.0f) - cov[j][k] + volume * center[j] * center[k];
    AddSolid(t, volume, center, inertia, sum);
}

hkBoxShape::hkBoxShape(const hkVector4 &halfExtents, float radius) : hkPolytopeShape(radius), m_halfExtents(halfExtents) {
    m_isBox = true;
    for (int i = 0; i < 8; i++)
        m_vertices.push_back({i & 1 ? -halfExtents.x : halfExtents.x, i & 2 ? -halfExtents.y : halfExtents.y,
                i & 4 ? -halfExtents.z : halfExtents.z});
    static const uint16_t loops[6][4] = {{7, 3, 1, 5}, {6, 4, 0, 2}, {7, 6, 2, 3}, {5, 1, 0, 4}, {7, 5, 4, 6}, {3, 2, 0, 1}};
    for (int f = 0; f < 6; f++) {
        hkVector4 n;
        n[f / 2] = f & 1 ? 1.0f : -1.0f;
        n.w = -halfExtents[f / 2];
        m_faces.push_back({n, f * 4, 4});
        m_loop.insert(m_loop.end(), loops[f], loops[f] + 4);
    }
    m_edges = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    buildSeams();
}

// The ray meets the box grown by its radius
bool hkBoxShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    float t0 = 0, t1 = output.m_hitFraction;
    hkVector4 normal;
    bool entered = false;
    for (int i = 0; i < 3; i++) {
        const float h = m_halfExtents[i] + m_radius;
        for (int side = 0; side < 2; side++) {
            const float s = side ? -1.0f : 1.0f;
            const float from = s * input.m_from[i] - h, to = s * input.m_to[i] - h;
            if (from >= 0) {
                if (to >= 0)
                    return false;
                const float t = from / (from - to);
                if (t >= t0) {
                    t0 = t;
                    normal = hkVector4();
                    normal[i] = s;
                }
                entered = true;
            } else if (to >= 0) {
                t1 = std::min(t1, from / (from - to));
            }
        }
    }
    if (!entered || t1 < t0)
        return false;
    output.m_hitFraction = t0;
    output.m_normal = normal;
    output.m_shapeKey = HK_INVALID_SHAPE_KEY;
    return true;
}

hkConvexVerticesShape::hkConvexVerticesShape(const ZeroVector3 *pVertices, int nVertices,
        const std::vector<hkVector4> &planes, float radius)
    : hkPolytopeShape(radius), m_planeEquations(planes) {
    for (int i = 0; i < nVertices; i++)
        m_vertices.push_back(hkVector4(pVertices[i]));
    for (const hkVector4 &v : m_vertices)
        m_box.include(v);
    buildFaces();
}

// Of the turned box, not of the turned corners
void hkConvexVerticesShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    const hkVector4 half = (m_box.m_max - m_box.m_min) * 0.5f, center = t.transform((m_box.m_max + m_box.m_min) * 0.5f);
    const hkVector4 &x = t.m_rotation.m_col0, &y = t.m_rotation.m_col1, &z = t.m_rotation.m_col2;
    hkVector4 reach;
    for (int i = 0; i < 3; i++)
        reach[i] = std::fabs(x[i]) * half.x + std::fabs(y[i]) * half.y + std::fabs(z[i]) * half.z;
    out = hkAabb(center - reach, center + reach);
    out.expandBy(m_radius + tolerance);
}

// Against the planes alone, without the radius
bool hkConvexVerticesShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    float t0 = -1, t1 = output.m_hitFraction;
    hkVector4 normal;
    for (size_t i = m_planeEquations.size(); i-- > 0;) {  // of two planes hit at once the later one counts
        const hkVector4 &p = m_planeEquations[i];
        const float from = p.dot3(input.m_from) + p.w, to = p.dot3(input.m_to) + p.w;
        if (from < 0) {
            if (to >= 0)
                t1 = std::min(t1, from / (from - to));
        } else {
            if (to >= 0)
                return false;
            const float t = from / (from - to);
            if (t > t0) {
                t0 = t;
                normal = hkVector4(p.x, p.y, p.z);
            }
        }
        if (t1 < t0)
            return false;
    }
    if (t0 < 0)
        return false;
    output.m_hitFraction = t0;
    output.m_normal = normal;
    output.m_shapeKey = HK_INVALID_SHAPE_KEY;
    return true;
}

hkTriangleShape::hkTriangleShape(const hkVector4 &a, const hkVector4 &b, const hkVector4 &c, float radius)
    : hkConvexShape(radius, Passing()), m_vertices{a, b, c} {}

hkPolytope hkTriangleShape::getCorners() const {
    hkPolytope p;
    p.verts = m_vertices;
    p.nVerts = 3;
    p.radius = m_radius;
    p.shape = this;
    return p;
}

hkPolytope hkTriangleShape::getPolytope() const {
    static const uint16_t s_Loop[6] = {0, 1, 2, 0, 2, 1};
    const hkVector4 &a = m_vertices[0], &b = m_vertices[1], &c = m_vertices[2];
    m_edges[0] = b - a;
    m_edges[1] = c - b;
    m_edges[2] = a - c;
    hkVector4 n = m_edges[0].cross(c - a);
    n.normalize3();
    n.w = -n.dot3(a);
    m_faces[0] = {n, 0, 3};
    m_faces[1] = {-n, 3, 3};
    m_faces[1].plane.w = -n.w;
    for (hkVector4 &e : m_edges)
        e.normalize3();
    hkPolytope p;
    p.verts = m_vertices;
    p.nVerts = 3;
    p.faces = m_faces;
    p.nFaces = 2;
    p.loop = s_Loop;
    p.edges = m_edges;
    p.nEdges = 3;
    p.radius = m_radius;
    return p;
}

// Both sides, the normal to the ray's start; the edges reach out by a ten thousandth
static constexpr float RAY_SLOP = 0.0001f;

bool hkTriangleShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    const hkVector4 &a = m_vertices[0], &b = m_vertices[1], &c = m_vertices[2];
    const hkVector4 n = (b - a).cross(c - a);
    const float d = n.dot3(a), from = n.dot3(input.m_from) - d, to = n.dot3(input.m_to) - d;
    if (!(from * to < 0 || (from == 0 && to != 0)))
        return false;
    const float t = from / (from - to);
    if (t >= output.m_hitFraction)
        return false;
    const hkVector4 p = input.m_from * (1.0f - t) + input.m_to * t, pa = a - p, pb = b - p, pc = c - p;
    const float slop = n.dot3(n) * -RAY_SLOP;
    if (pa.cross(pb).dot3(n) < slop || pb.cross(pc).dot3(n) < slop || pc.cross(pa).dot3(n) < slop)
        return false;
    output.m_hitFraction = t;
    output.m_normal = from <= 0 ? -n : n;
    output.m_normal.normalize3();
    output.m_shapeKey = HK_INVALID_SHAPE_KEY;
    return true;
}

// ---- Shapes at another place

hkConvexTransformShape::hkConvexTransformShape(const hkConvexShape *pChild, const hkTransform &t)
    : hkPolytopeShape(pChild->m_radius), m_childShape(pChild), m_transform(t) {
    pChild->addReference();
    const hkPolytope p = pChild->getPolytope();
    for (int i = 0; i < p.nVerts; i++)
        m_vertices.push_back(t.transform(p.verts[i]));
    for (int i = 0; i < p.nFaces; i++) {
        hkVector4 n = t.m_rotation * p.faces[i].plane;
        n.w = p.faces[i].plane.w - n.dot3(t.m_translation);
        m_faces.push_back({n, p.faces[i].first, p.faces[i].count});
        for (int k = 0; k < p.faces[i].count; k++)
            m_loop.push_back(p.loop[p.faces[i].first + k]);
    }
    for (int i = 0; i < p.nEdges; i++)
        m_edges.push_back(t.m_rotation * p.edges[i]);
    m_seams.assign(p.seams, p.seams + p.nSeams);
    m_isBox = p.box;
}

void hkConvexTransformShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    hkTransform child;
    child.setMul(t, m_transform);
    m_childShape->getAabb(child, tolerance, out);
}

hkConvexTransformShape::~hkConvexTransformShape() {
    m_childShape->removeReference();
}

bool hkConvexTransformShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    if (!m_childShape->castRay(ToChild(input, m_transform), output))
        return false;
    output.m_normal = m_transform.m_rotation * output.m_normal;
    return true;
}

hkTransformShape::hkTransformShape(const hkShape *pChild, const hkTransform &t) : m_childShape(pChild), m_transform(t) {
    pChild->addReference();
}

hkTransformShape::~hkTransformShape() {
    m_childShape->removeReference();
}

void hkTransformShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    hkTransform child;
    child.setMul(t, m_transform);
    m_childShape->getAabb(child, tolerance, out);
}

bool hkTransformShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    if (!m_childShape->castRay(ToChild(input, m_transform), output))
        return false;
    output.m_normal = m_transform.m_rotation * output.m_normal;
    return true;
}

void hkTransformShape::castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
        hkRayHitCollector &collector) const {
    hkTransform t;
    t.setMul(*body.m_motion, m_transform);
    const hkCdBody child(m_childShape, &t, &body);
    m_childShape->castRayWithCollector(ToChild(input, m_transform), child, collector);
}

void hkTransformShape::forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const {
    hkTransform t;
    t.setMul(*body.m_motion, m_transform);
    const hkCdBody child(m_childShape, &t, &body);
    m_childShape->forEachLeaf(child, region, visitor);
}

void hkTransformShape::addMassProperties(const hkTransform &t, hkMassProperties &sum) const {
    hkTransform child;
    child.setMul(t, m_transform);
    m_childShape->addMassProperties(child, sum);
}

// ---- List

hkListShape::hkListShape(const hkShape *const *ppShapes, int nShapes) {
    for (int i = 0; i < nShapes; i++) {
        ppShapes[i]->addReference();
        m_childInfo.push_back({ppShapes[i], 0});
    }
}

hkListShape::~hkListShape() {
    for (const ChildInfo &c : m_childInfo)
        c.m_shape->removeReference();
}

void hkListShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    out = hkAabb();
    for (const ChildInfo &c : m_childInfo) {
        hkAabb box;
        c.m_shape->getAabb(t, tolerance, box);
        out.include(box);
    }
}

bool hkListShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    bool hit = false;
    for (size_t i = 0; i < m_childInfo.size(); i++) {
        if (input.m_rayShapeCollectionFilter &&
            !input.m_rayShapeCollectionFilter->isCollisionEnabled(input.m_filterInfo, m_childInfo[i].m_collisionFilterInfo))
            continue;
        if (m_childInfo[i].m_shape->castRay(input, output)) {
            output.m_shapeKey = static_cast<unsigned int>(i);
            hit = true;
        }
    }
    return hit;
}

void hkListShape::castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
        hkRayHitCollector &collector) const {
    for (size_t i = 0; i < m_childInfo.size(); i++) {
        if (input.m_rayShapeCollectionFilter &&
            !input.m_rayShapeCollectionFilter->isCollisionEnabled(input.m_filterInfo, m_childInfo[i].m_collisionFilterInfo))
            continue;
        const hkCdBody child(m_childInfo[i].m_shape, body.m_motion, &body, static_cast<unsigned int>(i));
        m_childInfo[i].m_shape->castRayWithCollector(input, child, collector);
        if (input.m_bAnyHit && collector.m_earlyOutHitFraction <= 0)
            return;
    }
}

void hkListShape::forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const {
    for (size_t i = 0; i < m_childInfo.size(); i++) {
        if (!visitor.wants(body, m_childInfo[i].m_collisionFilterInfo))
            continue;
        hkAabb box;
        m_childInfo[i].m_shape->getAabb(*body.m_motion, 0, box);
        if (!box.overlaps(region))
            continue;
        const hkCdBody child(m_childInfo[i].m_shape, body.m_motion, &body, static_cast<unsigned int>(i));
        m_childInfo[i].m_shape->forEachLeaf(child, region, visitor);
    }
}

void hkListShape::addMassProperties(const hkTransform &t, hkMassProperties &sum) const {
    for (const ChildInfo &c : m_childInfo)
        c.m_shape->addMassProperties(t, sum);
}

// ---- Plane

void hkPlaneShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    out = hkAabb();
    for (int i = 0; i < 8; i++)
        out.include(t.transform({i & 1 ? m_aabb.m_max.x : m_aabb.m_min.x, i & 2 ? m_aabb.m_max.y : m_aabb.m_min.y,
                i & 4 ? m_aabb.m_max.z : m_aabb.m_min.z}));
    out.expandBy(tolerance);
}

bool hkPlaneShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    const float from = m_plane.dot3(input.m_from) + m_plane.w, to = m_plane.dot3(input.m_to) + m_plane.w;
    if (from < 0 || to >= 0)
        return false;
    const float t = from / (from - to);
    if (t >= output.m_hitFraction)
        return false;
    const hkVector4 p = input.m_from * (1.0f - t) + input.m_to * t;
    if (!m_aabb.contains(hkAabb(p, p)))
        return false;
    output.m_hitFraction = t;
    output.m_normal = hkVector4(m_plane.x, m_plane.y, m_plane.z);
    output.m_shapeKey = HK_INVALID_SHAPE_KEY;
    return true;
}

// ---- Meshes

hkTriangleShape hkMeshShape::getTriangle(unsigned int key) const {
    const unsigned short *i = m_part.m_indexBase + key * 4;
    const ZeroVector3 *v = m_part.m_vertexBase;
    return hkTriangleShape(hkVector4(v[i[0]]), hkVector4(v[i[1]]), hkVector4(v[i[2]]), m_radius);
}

void hkMeshShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    out = hkAabb();
    for (int i = 0; i < m_part.m_numVertices; i++)
        out.include(t.transform(hkVector4(m_part.m_vertexBase[i])));
    out.expandBy(m_radius + tolerance);
}

bool hkMeshShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    bool hit = false;
    for (int i = 0; i < m_part.m_numTriangles; i++)
        if (getTriangle(i).castRay(input, output)) {
            output.m_shapeKey = static_cast<unsigned int>(i);
            hit = true;
        }
    return hit;
}

void hkMeshShape::forEachLeaf(const hkCdBody &body, const hkAabb &, hkLeafVisitor &visitor) const {
    for (int i = 0; i < m_part.m_numTriangles; i++) {
        const hkTriangleShape triangle = getTriangle(i);
        visitor.leaf(triangle, hkCdBody(&triangle, body.m_motion, &body, static_cast<unsigned int>(i)));
    }
}

// ---- The tree of a mesh

hkMoppCode *hkMoppCode::read(const char *pData, size_t size, size_t *pUsed) {
    float head[4];
    int32_t bytes;
    if (size < 20)
        return nullptr;
    std::memcpy(head, pData, 16);
    std::memcpy(&bytes, pData + 16, 4);
    if (bytes <= 0 || static_cast<size_t>(bytes) > size - 20 || !(head[3] > 0))
        return nullptr;
    hkMoppCode *pCode = new hkMoppCode;
    pCode->m_offset = hkVector4(head[0], head[1], head[2]);
    pCode->m_scale = head[3];
    pCode->m_data.assign(pData + 20, pData + 20 + bytes);
    if (pUsed)
        *pUsed = 20 + static_cast<size_t>(bytes);
    return pCode;
}

// Every command either narrows what is asked for, parts it in two or names a triangle. All jumps go forward, and behind the
// end there are only zeros (= the end of a branch), so a damaged tree ends too
void hkMoppCode::queryAabb(const hkAabb &aabb, std::vector<unsigned int> &hits) const {
    struct Place {
        size_t at;
        int high[3], low[3], from[3];  // in the units of the cell the branch is in
        unsigned int first;            // is added to the numbers of its triangles
        int shift;
    };
    hits.clear();
    const auto units = [&](float f, float from) {
        return static_cast<int>(std::lrintf(std::clamp((f - from) * m_scale, -1e9f, 1e9f)));
    };
    int high[3], low[3];
    Place now{};
    for (int i = 0; i < 3; i++) {
        low[i] = units(aabb.m_min[i], m_offset[i]) - 1;
        high[i] = units(aabb.m_max[i], m_offset[i]) + 1;
        now.low[i] = low[i] >> 16;
        now.high[i] = (high[i] >> 16) + 1;
    }
    std::vector<Place> later;
    bool done = false;
    while (!done || !later.empty()) {
        if (done) {
            now = later.back();
            later.pop_back();
            done = false;
        }
        const auto byte = [&](int i) -> int { return now.at + i < m_data.size() ? m_data[now.at + i] : 0; };
        const auto word = [&](int i) { return byte(i) << 8 | byte(i + 1); };
        // Two branches: the first for what is below `below`, the second for what is above `above`
        const auto part = [&](int lowest, int highest, int below, int above, int size, int first, int second) {
            Place other = now;
            const bool goFirst = lowest < below, goSecond = highest > above;
            other.at += size + second;
            now.at += size + first;
            if (goFirst && goSecond)
                later.push_back(other);
            else if (goSecond)
                now = other;
            else
                done = !goFirst;
        };
        const int *const h = now.high, *const l = now.low;
        const int command = byte(0), axis = (command - 0x10) % 16;
        switch (command) {
        case 0x01: case 0x02: case 0x03: case 0x04:  // into a cell, `command` times half as big
            now.shift += command;
            for (int i = 0; i < 3; i++) {
                now.from[i] = static_cast<int>(static_cast<unsigned int>(now.from[i] + byte(1 + i)) << command);
                const int cell = std::max(16 - now.shift, 0);
                now.low[i] = (low[i] >> cell) - now.from[i];
                now.high[i] = (high[i] >> cell) + 1 - now.from[i];
            }
            now.at += 4;
            break;
        case 0x05: now.at += 2 + byte(1); break;
        case 0x06: now.at += 3 + word(1); break;
        case 0x07: now.at += 4 + (word(1) << 8 | byte(3)); break;
        case 0x09: now.first += byte(1); now.at += 2; break;
        case 0x0a: now.first += word(1); now.at += 3; break;
        case 0x0b: now.first = static_cast<unsigned int>(word(1)) << 16 | word(3); now.at += 5; break;
        case 0x10: case 0x11: case 0x12: part(l[axis], h[axis], byte(1), byte(2), 4, 0, byte(3)); break;
        case 0x13: part(l[1] + l[2], h[1] + h[2], byte(1) * 2, byte(2) * 2, 4, 0, byte(3)); break;
        case 0x14: part(l[1] - h[2], h[1] - l[2], byte(1) * 2 - 255, byte(2) * 2 - 255, 4, 0, byte(3)); break;
        case 0x15: part(l[0] + l[2], h[0] + h[2], byte(1) * 2, byte(2) * 2, 4, 0, byte(3)); break;
        case 0x16: part(l[0] - h[2], h[0] - l[2], byte(1) * 2 - 255, byte(2) * 2 - 255, 4, 0, byte(3)); break;
        case 0x17: part(l[0] + l[1], h[0] + h[1], byte(1) * 2, byte(2) * 2, 4, 0, byte(3)); break;
        case 0x18: part(l[0] - h[1], h[0] - l[1], byte(1) * 2 - 255, byte(2) * 2 - 255, 4, 0, byte(3)); break;
        case 0x19: part(l[0] + l[1] + l[2], h[0] + h[1] + h[2], byte(1) * 3, byte(2) * 3, 4, 0, byte(3)); break;
        case 0x1a: part(l[0] + l[1] - h[2], h[0] + h[1] - l[2], (byte(1) - 85) * 3, (byte(2) - 85) * 3, 4, 0, byte(3)); break;
        case 0x1b: part(l[0] - h[1] + l[2], h[0] - l[1] + h[2], (byte(1) - 85) * 3, (byte(2) - 85) * 3, 4, 0, byte(3)); break;
        case 0x1c: part(l[0] - h[1] - h[2], h[0] - l[1] - l[2], (byte(1) - 170) * 3, (byte(2) - 170) * 3, 4, 0, byte(3)); break;
        case 0x20: case 0x21: case 0x22: part(l[axis], h[axis], byte(1) + 1, byte(1), 3, 0, byte(2)); break;
        case 0x23: case 0x24: case 0x25: part(l[axis - 3], h[axis - 3], byte(1), byte(2), 7, word(3), word(5)); break;
        case 0x26: case 0x27: case 0x28:
            done = h[axis - 6] < byte(1) || l[axis - 6] >= byte(2);
            now.at += 3;
            break;
        case 0x29: case 0x2a: case 0x2b:
            done = high[axis - 9] < (word(1) << 8 | byte(3)) || low[axis - 9] > (word(4) << 8 | byte(6));
            now.at += 7;
            break;
        case 0x50: hits.push_back(now.first + byte(1)); done = true; break;
        case 0x51: hits.push_back(now.first + word(1)); done = true; break;
        case 0x52: hits.push_back(now.first + (word(1) << 8 | byte(3))); done = true; break;
        case 0x53: hits.push_back(now.first + (static_cast<unsigned int>(word(1)) << 16 | word(3))); done = true; break;
        case 0x60: case 0x61: case 0x62: case 0x63: now.at += 2; break;  // properties, nobody asks for them
        case 0x64: case 0x65: case 0x66: case 0x67: now.at += 3; break;
        case 0x68: case 0x69: case 0x6a: case 0x6b: now.at += 5; break;
        default:
            if (command >= 0x30 && command < 0x50)
                hits.push_back(now.first + (command - 0x30));
            done = true;
        }
    }
}

hkMoppBvTreeShape::hkMoppBvTreeShape(const hkMeshShape *pMesh, float reach, const hkMoppCode *pCode, const import::TriangleTree *pReady)
    : m_child(pMesh), m_code(pCode), m_reach(reach) {
    pMesh->addReference();
    if (pCode)
        pCode->addReference();
    const int n = std::max(pMesh->m_part.m_numTriangles, 0);
    import::TriangleTree tree;
    if (!pReady || !pReady->fits(n)) {
        static_assert(sizeof(ZeroVector3) == 12);
        tree.build(reinterpret_cast<const float *>(pMesh->m_part.m_vertexBase), pMesh->m_part.m_indexBase, n);
        pReady = &tree;
    }
    m_order.assign(pReady->order.begin(), pReady->order.end());
    m_nodes.reserve(pReady->nodes.size());
    for (const import::TriangleTree::Node &node : pReady->nodes) {
        const hkVector4 low(node.box.low[0], node.box.low[1], node.box.low[2]), high(node.box.high[0], node.box.high[1], node.box.high[2]);
        if (m_nodes.empty())
            m_box = {low, high};
        // Wider by all a ray may meet of a triangle: past two edges at once it reaches twice as far. The files' trees find a
        // triangle in any case where a ray passes that near to it (LEVEL_REACH).
        const hkVector4 slop = (high - low) * (2 * RAY_SLOP);
        const hkVector4 l = low - slop, h = high + slop;
        m_nodes.push_back({{l.x, l.y, l.z}, {h.x, h.y, h.z}, node.left, node.count});
        m_bPairs &= hkPairRay::Fits(&l.x, &h.x);
    }
    if (m_nodes.size() > 6) {
        m_wide.setCells(m_nodes[0].box());
        m_wide.build(m_nodes);
    }
}

hkMoppBvTreeShape::~hkMoppBvTreeShape() {
    m_child->removeReference();
    if (m_code)
        m_code->removeReference();
}

void hkMoppBvTreeShape::getAabb(const hkTransform &t, float tolerance, hkAabb &out) const {
    out = hkAabb();
    if (m_nodes.empty())
        return;
    const hkAabb &b = m_box;
    for (int i = 0; i < 8; i++)
        out.include(t.transform({i & 1 ? b.m_max.x : b.m_min.x, i & 2 ? b.m_max.y : b.m_min.y, i & 4 ? b.m_max.z : b.m_min.z}));
    out.expandBy(m_child->m_radius + tolerance);
}

// The files' trees have no triangle nearly without an area
static bool HasArea(const hkVector4 &a, const hkVector4 &b, const hkVector4 &c) {
    const hkVector4 area = (b - a).cross(c - a);
    return area.dot3(area) >= 1e-7f;
}

bool hkMoppBvTreeShape::meets(const hkShapeRayCastInput &input, unsigned int key) const {
    hkShapeRayCastOutput o;
    const hkTriangleShape triangle = m_child->getTriangle(key);
    return triangle.castRay(input, o) && HasArea(triangle.m_vertices[0], triangle.m_vertices[1], triangle.m_vertices[2]);
}

bool hkMoppBvTreeShape::castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    if (m_nodes.empty())
        return false;
    const hkBoxRay ray(input.m_from, input.m_to - input.m_from);
    const int found = m_wide.empty() || input.m_bLongWay ? -1 : castRayWide(ray, input, output);
    return found < 0 ? castRay(ray, input, output) : found > 0;
}

// 1: a hit, 0: none. Every triangle is looked at that comes no more than NEAR behind the first one, whatever way the search goes, so its
// order can't be seen in the answer. -1: it hangs on that of the tree of pairs, for two triangles lie nearly at the same place of the ray;
// or the ray doesn't fit
int hkMoppBvTreeShape::castRayWide(const hkBoxRay &ray, const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    constexpr float NEAR = 0x1p-13f;
    const hkCellRay cells(m_wide, ray, input.m_from, input.m_to - input.m_from);
    if (!cells.fits())
        return -1;
    const float far = output.m_hitFraction;
    hkShapeRayCastOutput first;
    first.m_hitFraction = FLT_MAX;
    float second = FLT_MAX;
    m_wide.walk(cells, far, [&](int leaf, float &limit) {
        const Node &node = m_nodes[static_cast<size_t>(leaf)];
        float enter;
        if (!ray.enters(node.low, node.high, far, enter))
            return false;
        for (int i = node.left; i < node.left + node.count; i++) {
            hkShapeRayCastOutput o;
            o.m_hitFraction = far;
            const unsigned int key = m_order[static_cast<size_t>(i)];
            const hkTriangleShape triangle = m_child->getTriangle(key);
            if (!triangle.castRay(input, o) || !HasArea(triangle.m_vertices[0], triangle.m_vertices[1], triangle.m_vertices[2]))
                continue;
            if (o.m_hitFraction < first.m_hitFraction) {
                second = first.m_hitFraction;
                first = o;
                first.m_shapeKey = key;
                limit = std::min(far, o.m_hitFraction + NEAR);
            } else {
                second = std::min(second, o.m_hitFraction);
            }
            if (input.m_bAnyHit)
                return true;
        }
        return false;
    });
    if (first.m_hitFraction == FLT_MAX)
        return 0;
    if (!input.m_bAnyHit && second <= first.m_hitFraction + NEAR)
        return -1;
    output.m_hitFraction = first.m_hitFraction;
    output.m_normal = first.m_normal;
    output.m_shapeKey = first.m_shapeKey;
    return 1;
}

bool hkMoppBvTreeShape::castRay(const hkBoxRay &ray, const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const {
    const hkPairRay pair(ray);
    const bool bPairs = m_bPairs && pair.fits();
    int stack[96], top = 0;
    bool hit = false;
    float enter;
    if (!ray.enters(m_nodes[0].low, m_nodes[0].high, output.m_hitFraction, enter))
        return false;
    stack[top++] = 0;
    while (top) {
        const Node &node = m_nodes[stack[--top]];
        if (node.count) {
            for (int i = node.left; i < node.left + node.count; i++) {
                hkShapeRayCastOutput o;
                o.m_hitFraction = output.m_hitFraction;
                // Equal distances: the first one the tree comes to, which is the same everywhere (TriangleTree::kBuilder)
                const hkTriangleShape triangle = m_child->getTriangle(m_order[i]);
                if (triangle.castRay(input, o) && HasArea(triangle.m_vertices[0], triangle.m_vertices[1], triangle.m_vertices[2])) {
                    output.m_hitFraction = o.m_hitFraction;
                    output.m_normal = o.m_normal;
                    output.m_shapeKey = m_order[i];
                    hit = true;
                    if (input.m_bAnyHit)
                        return true;
                }
            }
            continue;
        }
        float t[2];
        const Node &a = m_nodes[node.left], &b = m_nodes[node.left + 1];
        const unsigned in = bPairs ? pair.enters(a.low, a.high, b.low, b.high, output.m_hitFraction, t)
                : ray.enters(a.low, a.high, output.m_hitFraction, t[0]) | ray.enters(b.low, b.high, output.m_hitFraction, t[1]) << 1;
        if (in == 3) {
            const int nearer = t[1] < t[0] ? 1 : 0;
            stack[top++] = node.left + 1 - nearer;
            stack[top++] = node.left + nearer;
        } else if (in) {
            stack[top++] = node.left + static_cast<int>(in >> 1);
        }
    }
    return hit;
}

void hkMoppBvTreeShape::castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
        hkRayHitCollector &collector) const {
    hkShapeRayCastOutput output;
    output.m_hitFraction = collector.m_earlyOutHitFraction;
    if (!castRay(input, output))
        return;
    const hkTriangleShape triangle = m_child->getTriangle(output.m_shapeKey);
    output.m_normal = body.m_motion->m_rotation * output.m_normal;
    collector.addRayHit(hkCdBody(&triangle, body.m_motion, &body, output.m_shapeKey), output);
}

void hkMoppBvTreeShape::queryAabb(const hkAabb &aabb, std::vector<unsigned int> &hits) const {
    hits.clear();
    if (m_nodes.empty())
        return;
    if (m_code) {
        m_code->queryAabb(aabb, hits);
        std::sort(hits.begin(), hits.end());
        while (!hits.empty() && hits.back() >= static_cast<unsigned int>(m_child->m_part.m_numTriangles))
            hits.pop_back();
        return;
    }
    // What every tree of the files finds (measured over all levels, th_havok_level_tests): up to the reach everything but the
    // triangles without an area. Beyond the reach they find some by the way their cells happen to lie; ours doesn't.
    hkAabb wide = aabb;
    wide.expandBy(m_reach);
    int stack[96], top = 0;
    stack[top++] = 0;
    while (top) {
        const Node &node = m_nodes[stack[--top]];
        if (!node.box().overlaps(wide))
            continue;
        if (!node.count) {
            stack[top++] = node.left + 1;
            stack[top++] = node.left;
            continue;
        }
        for (int i = node.left; i < node.left + node.count; i++) {
            const unsigned short *k = m_child->m_part.m_indexBase + m_order[i] * 4;
            const hkVector4 corners[] = {hkVector4(m_child->m_part.m_vertexBase[k[0]]), hkVector4(m_child->m_part.m_vertexBase[k[1]]),
                    hkVector4(m_child->m_part.m_vertexBase[k[2]])};
            hkAabb box;
            for (const hkVector4 &corner : corners)
                box.include(corner);
            if (box.overlaps(wide) && HasArea(corners[0], corners[1], corners[2]))
                hits.push_back(m_order[i]);
        }
    }
    std::sort(hits.begin(), hits.end());
}

void hkMoppBvTreeShape::queryObb(const hkTransform &obbToMopp, const hkVector4 &halfExtent, float radius,
        std::vector<unsigned int> &hits) const {
    hkAabb box;
    for (int i = 0; i < 8; i++)
        box.include(obbToMopp.transform({i & 1 ? halfExtent.x : -halfExtent.x, i & 2 ? halfExtent.y : -halfExtent.y,
                i & 4 ? halfExtent.z : -halfExtent.z}));
    box.expandBy(radius);
    queryAabb(box, hits);
    // Triangles beyond one of the box's own sides
    std::erase_if(hits, [&](unsigned int key) {
        const unsigned short *k = m_child->m_part.m_indexBase + key * 4;
        hkAabb local;
        for (int c = 0; c < 3; c++)
            local.include(obbToMopp.inverseTransform(hkVector4(m_child->m_part.m_vertexBase[k[c]])));
        for (int a = 0; a < 3; a++)
            if (local.m_min[a] > halfExtent[a] + radius || local.m_max[a] < -halfExtent[a] - radius)
                return true;
        return false;
    });
}

void hkMoppBvTreeShape::forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const {
    if (visitor.mesh(*this, body))
        return;
    // The region in the mesh's space
    hkAabb local;
    for (int i = 0; i < 8; i++)
        local.include(body.m_motion->inverseTransform({i & 1 ? region.m_max.x : region.m_min.x,
                i & 2 ? region.m_max.y : region.m_min.y, i & 4 ? region.m_max.z : region.m_min.z}));
    local.expandBy(m_child->m_radius);
    std::vector<unsigned int> hits;
    queryAabb(local, hits);
    for (unsigned int key : hits) {
        const hkTriangleShape triangle = m_child->getTriangle(key);
        visitor.leaf(triangle, hkCdBody(&triangle, body.m_motion, &body, key));
    }
}

// ---- Mass

void hkInertiaTensorComputer::computeBoxVolumeMassProperties(const hkVector4 &h, float mass, hkMassProperties &out) {
    const float m = mass * 0.33333334f;
    out.m_inertiaTensor =
            hkMatrix3::diagonal((h.y * h.y + h.z * h.z) * m, (h.x * h.x + h.z * h.z) * m, (h.x * h.x + h.y * h.y) * m);
    out.m_centerOfMass = hkVector4();
    out.m_mass = mass;
    out.m_volume = h.z * h.y * h.x * 8.0f;
}

void hkInertiaTensorComputer::computeSphereVolumeMassProperties(float radius, float mass, hkMassProperties &out) {
    const float i = mass * radius * radius * 0.4f;
    out.m_inertiaTensor = hkMatrix3::diagonal(i, i, i);
    out.m_centerOfMass = hkVector4();
    out.m_mass = mass;
    out.m_volume = 4.0f / 3.0f * 3.1415927f * radius * radius * radius;
}

void hkInertiaTensorComputer::computeShapeVolumeMassProperties(const hkShape *pShape, float mass, hkMassProperties &out) {
    hkMassProperties sum;
    pShape->addMassProperties(hkTransform(), sum);
    if (!(sum.m_volume > 0))
        return;
    out.m_volume = sum.m_volume;
    out.m_mass = mass;
    out.m_centerOfMass = sum.m_centerOfMass * (1.0f / sum.m_volume);
    const hkVector4 &c = out.m_centerOfMass;
    const float density = mass / sum.m_volume, cc = c.dot3(c);
    hkVector4 *to = out.m_inertiaTensor.columns();
    const hkVector4 *from = sum.m_inertiaTensor.columns();
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            to[i][k] = (from[i][k] - sum.m_volume * ((i == k ? cc : 0.0f) - c[i] * c[k])) * density;
}

}  // namespace fswth
