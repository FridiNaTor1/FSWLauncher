// The way out of an overlap. All differences of a corner of A and one of B fill a convex body around the origin; its nearest side
// is the shortest way out. A polytope inside it grows from four of its corners: always its nearest side goes out to the
// farthest corner that way, until that gains less than a tenth of a millimetre. So the answer is one of those that are nearly
// the best, and which one depends on the start: the order of everything here is the original's.
#include <algorithm>
#include <bit>
#include <cfloat>
#include <limits>
#include <utility>

#include "fswth/libraries/physics/Closest.h"

namespace fswth {

namespace {
constexpr float kNear = 0.0001f;

struct Point {
    hkVector4 d;  // a - b
    uint16_t ia, ib;
};

constexpr int After(int i) { return i < 2 ? i + 1 : 0; }

struct Overlap {
    const hkCornersOf &a, &b;
    hkVector4 between;  // from A's origin to B's
    hkVector4 shift;    // of B: a hair's breadth, for when the corners as they are lead nowhere

    Point make(int ia, int ib) const {
        return {a.corners[ia] - (b.corners[ib] + shift), static_cast<uint16_t>(ia), static_cast<uint16_t>(ib)};
    }
    Point farthest(const hkVector4 &way) const { return make(a.farthest(way), b.farthest(-way)); }
    // Both ways along a line
    void ends(const hkVector4 &way, Point &there, Point &back) const {
        int at[2], to[2];
        a.ends(way, at[0], at[1]);
        b.ends(way, to[0], to[1]);
        there = make(at[0], to[1]);
        back = make(at[1], to[0]);
    }
    // The farther one of both, and how far
    Point farther(const hkVector4 &way, const hkVector4 &from, float &far) const {
        Point p, q;
        ends(way, p, q);
        const float there = (p.d - from).dot3(way), back = (q.d - from).dot3(-way);
        far = std::max(there, back);
        return back <= there ? p : q;
    }
};

// Some direction that stands on d
hkVector4 Across(const hkVector4 &d) {
    const int more = std::fabs(d.x) <= std::fabs(d.y) ? 1 : 0;
    int least = 1 - more, other = 2;
    if (std::fabs(d.z) < std::fabs(d[least]))
        std::swap(least, other);
    hkVector4 n;
    n[more] = d[other];
    n[other] = -d[more];
    return n;
}

enum Status { DONE, FLAT, AGAIN };

// Four corners with room between them. FLAT: there are none, n is the way out already
struct Start {
    Point p[4];
    int count = 0;
    hkVector4 n;

    Status build(const Overlap &o) {
        constexpr float kSmall = kNear * kNear;
        for (int added = -1;;) {
            float far, farQ;
            switch (count) {
            case 0:
                if (added >= 0)
                    return AGAIN;
                added = 0;
                n = -(o.between + o.shift);
                if (n.lengthSquared3() <= kSmall)
                    n = hkVector4(0, 1, 0);
                p[count++] = o.farthest(n);
                if (p[0].d.lengthSquared3() <= kSmall)
                    return FLAT;
                break;
            case 1: {
                if (p[0].d.lengthSquared3() <= kSmall) {
                    if (added >= 0)
                        return AGAIN;
                    count = 0;
                    break;
                }
                added = 1;
                Point there, back;
                o.ends(p[0].d, there, back);
                p[count++] = (back.d - p[0].d).lengthSquared3() <= (there.d - p[0].d).lengthSquared3() ? there : back;
                break;
            }
            case 2: {
                const hkVector4 way = p[0].d - p[1].d;
                if (way.lengthSquared3() <= kSmall) {
                    if (added >= 1)
                        return AGAIN;
                    count = 1;
                    break;
                }
                added = 2;
                hkVector4 across = Across(way), third = way.cross(across);
                across.normalize3();
                third.normalize3();
                const Point q = o.farther(across, p[0].d, far), r = o.farther(third, p[0].d, farQ);
                p[count++] = far <= farQ ? r : q;
                break;
            }
            case 3:
                n = (p[0].d - p[1].d).cross(p[1].d - p[2].d);
                if (n.lengthSquared3() == 0) {
                    if (added >= 2) {
                        n = Across(p[0].d - p[1].d);
                        n.normalize3();
                        return FLAT;
                    }
                    count = 2;
                    break;
                }
                n.normalize3();
                added = 3;
                p[count] = o.farther(n, p[0].d, far);
                if (far < kNear)
                    return FLAT;
                count++;
                break;
            default: {
                const hkVector4 normal = (p[0].d - p[1].d).cross(p[1].d - p[2].d);
                const float room = (p[3].d - p[0].d).dot3(normal);
                if (normal.lengthSquared3() * kSmall < room * room)
                    return DONE;
                if (added >= 3)
                    return AGAIN;
                count = 3;
            }
            }
        }
    }
};

class Polytope {
public:
    explicit Polytope(const Point *start) : m_nPoints(4), m_nTriangles(4) {
        std::copy_n(start, 4, m_points);
        static constexpr Edge kEdges[4][3] = {{{0, 2, 2}, {2, 3, 0}, {1, 1, 0}}, {{0, 0, 2}, {1, 3, 2}, {3, 2, 0}},
                {{0, 1, 2}, {3, 3, 1}, {2, 0, 0}}, {{1, 0, 1}, {2, 2, 1}, {3, 1, 1}}};
        for (int i = 0; i < 4; i++)
            std::copy_n(kEdges[i], 3, m_edges[i]);
        plane(3);
        if ((m_points[0].d - m_points[1].d).dot3(m_normals[3]) > 0)
            std::swap(m_points[0], m_points[1]);
        for (int i = 0; i < 4; i++)
            plane(i);
        std::fill_n(m_states, kMost, UNKNOWN);
        std::fill_n(m_outline, kMost + 1, NONE);
    }

    // The nearest side after it has gone out as far as it does. false: nothing is right any more
    bool grow(const Overlap &o, int &nearest) {
        while (true) {
            nearest = nearestSide();
            const Status status = push(o, nearest);
            if (status != DONE)
                return status == FLAT;
            if (full())
                return true;
        }
    }
    bool full() const { return m_nPoints > kMost - 1; }
    // One side goes out to the farthest corner that way. FLAT: it is as far as it gets
    Status push(const Overlap &o, int side) {
        Point &p = m_points[m_nPoints++];
        const hkVector4 n = m_normals[side];
        p = o.farthest(n);
        for (const Edge &e : m_edges[side])
            if ((p.d - m_points[e.vertex].d).dot3(n) < kNear)
                return FLAT;
        return goOut(side, m_nPoints - 1);
    }

    // Of two such bodies the side of each, so that the way out of both is the shortest. The first side of the second one is
    // never looked at (as in the original).
    static hkVector4 nearestOfBoth(const Polytope &a, const Polytope &b, int &sideA, int &sideB) {
        constexpr float kNone = FLT_EPSILON;
        float best = FLT_MAX, shareA = 0, shareB = 0;
        sideA = sideB = 0;
        for (int i = a.m_nTriangles; i--;) {
            const float da = a.m_distances[i];
            if (!(da * da <= best))
                continue;
            for (int k = b.m_nTriangles; --k > 0;) {
                const float db = b.m_distances[k], c = a.m_normals[i].dot3(b.m_normals[k]);
                if (!(db * db <= best) || !(c >= -0.5f))
                    continue;
                // The shortest vector that goes as far along both normals, by its shares of the two
                const float fa = da - c * db, fb = db - c * da;
                float sa, sb, square;
                if ((fa <= kNone && da <= kNone) || (fa > kNone && fb <= kNone && db <= 0)) {
                    sa = sb = 0.5f;
                    square = -(c * c);
                } else if (fa <= kNone) {
                    sa = 0;
                    sb = 1;
                    square = db * db;
                } else if (fb <= kNone) {
                    sa = 1;
                    sb = 0;
                    square = da * da;
                } else {
                    float x, y;
                    if (fa <= fb) {
                        const float f = fa / fb;
                        sb = 1.0f / (c * f + 1.0f);
                        sa = f * sb;
                        x = sb * db;
                        y = f * x;
                    } else {
                        const float f = fb / fa;
                        sa = 1.0f / (c * f + 1.0f);
                        sb = f * sa;
                        y = sa * da;
                        x = y * f;
                    }
                    const float along = c * x + y;
                    square = along * along + (1.0f - c * c) * x * x;
                }
                if (square < best) {
                    best = square;
                    shareA = sa;
                    shareB = sb;
                    sideA = i;
                    sideB = k;
                }
            }
        }
        hkVector4 way = a.m_normals[sideA] * shareA + b.m_normals[sideB] * shareB;
        way.normalize3();
        way.w = best >= 0 ? std::sqrt(best) : 0.0f;
        return way;
    }

    // From side to side to the one that the origin is over
    int over(int start) {
        std::fill_n(m_states, kMost, UNKNOWN);
        const float limit = m_distances[start];
        int at = start, from = -1, fromEdge = -1;
        while (m_states[at] != VISITED) {
            m_states[at] = VISITED;
            int i = 0;
            for (; i < 3; i++) {
                if (at == from && i == fromEdge)
                    continue;
                const hkVector4 &v = point(at, i), e = point(at, After(i)) - v;
                const float side = e.cross(m_normals[at]).dot3(v);
                if (std::fabs(side) * side < e.lengthSquared3() * -1e-10f
                        && (limit <= 0 || limit * 0.9f <= m_distances[m_edges[at][i].twin]))
                    break;
            }
            if (i == 3)
                break;
            from = m_edges[at][i].twin;
            fromEdge = m_edges[at][i].twinEdge;
            at = from;
        }
        return at;
    }

    const hkVector4 &normal(int i) const { return m_normals[i]; }
    const Point &corner(int i, int k) const { return m_points[m_edges[i][k].vertex]; }

private:
    static constexpr int kMost = 55;

    // Of a triangle: from this corner to the next; the triangle on the other side
    struct Edge {
        uint8_t vertex, twin, twinEdge;
    };
    enum State : uint8_t { UNKNOWN, SEEN, HIDDEN, VISITED };
    // An edge of the outline: triangle * 4 + edge
    using Side = uint16_t;
    static constexpr Side NONE = 0xffff;

    const hkVector4 &point(int side, int i) const { return m_points[m_edges[side][i].vertex].d; }
    // false: it is none
    bool plane(int side) {
        const hkVector4 &a = point(side, 0), &b = point(side, 1);
        hkVector4 n = (a - b).cross(b - point(side, 2));
        const float square = n.lengthSquared3();
        const bool good = square > 0;
        if (good)
            n = n * n.perLength(square);
        m_normals[side] = n;
        m_distances[side] = n.dot3(a);
        return good;
    }

    // The first of those with the least distance
    int nearestSide() const {
        // As whole numbers they have the same order, as long as none is below 0
        int32_t least = std::numeric_limits<int32_t>::max(), signs = 0;
        int nearest = 0;
        for (int i = 0; i < m_nTriangles; i++) {
            const auto bits = std::bit_cast<int32_t>(m_distances[i]);
            signs |= bits;
            if (bits < least) {
                least = bits;
                nearest = i;
            }
        }
        if (signs < 0) {
            nearest = 0;
            for (int i = 1; i < m_nTriangles; i++)
                if (m_distances[i] < m_distances[nearest])
                    nearest = i;
        }
        return nearest;
    }

    // The outline of what is seen from p, each edge by the hidden side it belongs to. false: too close to tell
    bool look(int at, const hkVector4 &p) {
        for (int i = 0; i < 3; i++) {
            const Edge e = m_edges[at][i];
            if (m_states[e.twin] == UNKNOWN) {
                if (!judge(e.twin, p) || (m_states[e.twin] == SEEN && !look(e.twin, p)))
                    return false;
            }
            if (m_states[e.twin] == HIDDEN) {
                m_outline[m_edges[e.twin][e.twinEdge].vertex] = m_last = static_cast<Side>(e.twin * 4 + e.twinEdge);
                m_nOutline++;
            }
        }
        m_distances[at] = FLT_MAX;
        m_free[m_nFree++] = static_cast<uint8_t>(at);
        return true;
    }
    bool judge(int side, const hkVector4 &p) {
        m_judged[m_nJudged++] = static_cast<uint8_t>(side);
        const float f = m_normals[side].dot3(p - point(side, 0));
        if (f <= m_low) {
            m_low = std::max(m_low, f + 1e-7f);
            m_states[side] = HIDDEN;
        } else {
            m_high = std::min(m_high, f);
            m_states[side] = SEEN;
        }
        return m_low < m_high;
    }

    // All sides that the new corner sees make room for a cone to it. FLAT: no room for more, take what there is
    Status goOut(int from, int to) {
        m_low = 1e-7f;
        m_high = FLT_MAX;
        m_nOutline = m_nJudged = 0;
        // Whoever comes to the end leaves everything as it was: only after a FLAT here there is something of the last time
        const bool left = std::exchange(m_open, true);
        if (left)
            std::fill_n(m_outline, kMost + 1, NONE);
        const hkVector4 p = m_points[to].d;
        if (!judge(from, p) || m_states[from] != SEEN || !look(from, p))
            return AGAIN;
        const int n = m_nOutline;
        if (m_nFree - m_nTriangles + kMost < n)
            return FLAT;
        uint8_t fresh[kMost];
        for (int i = 0; i < n; i++)
            fresh[i] = m_nFree ? m_free[--m_nFree] : static_cast<uint8_t>(m_nTriangles++);
        const Side first = m_last;
        Side s = first;
        for (int i = 0; i < n; i++) {
            if (s == NONE)
                return AGAIN;
            const uint8_t at = fresh[i], before = fresh[i ? i - 1 : n - 1], next = fresh[i + 1 < n ? i + 1 : 0];
            const auto hidden = static_cast<uint8_t>(s / 4), edge = static_cast<uint8_t>(s % 4);
            const uint8_t start = m_edges[hidden][edge].vertex, end = m_edges[hidden][After(edge)].vertex;
            m_edges[at][0] = {end, hidden, edge};
            m_edges[at][1] = {start, before, 2};
            m_edges[at][2] = {static_cast<uint8_t>(to), next, 1};
            m_edges[hidden][edge].twin = at;
            m_edges[hidden][edge].twinEdge = 0;
            if (!plane(at))
                return AGAIN;
            s = std::exchange(m_outline[end], NONE);
        }
        if (left)
            std::fill_n(m_states, kMost, UNKNOWN);
        for (int i = 0; i < m_nJudged; i++)
            m_states[m_judged[i]] = UNKNOWN;
        m_open = false;
        return s == first ? DONE : AGAIN;
    }

    Point m_points[kMost + 1];
    hkVector4 m_normals[kMost];
    float m_distances[kMost];
    Edge m_edges[kMost][3];
    State m_states[kMost];
    int m_nPoints, m_nTriangles;
    uint8_t m_free[kMost], m_judged[kMost + 1];
    int m_nFree = 0, m_nJudged = 0;
    Side m_outline[kMost + 1], m_last = 0;  // by the corner an edge begins at
    int m_nOutline = 0;
    bool m_open = false;
    float m_low, m_high;
};

// Whether the origin is over the inside of a triangle, and the shares of its corners there
bool Inside(const hkVector4 &a, const hkVector4 &b, const hkVector4 &c, float (&share)[3]) {
    const hkVector4 u = a - b, v = c - b;
    const float uu = u.dot3(u), vv = v.dot3(v), uv = u.dot3(v), area = uu * vv - uv * uv;
    if (area > 0) {
        const float ub = -u.dot3(b), vb = -v.dot3(b), s = vv * ub - uv * vb, t = uu * vb - uv * ub, part = 1.0f / area;
        share[0] = s * part;
        share[1] = (area - s - t) * part;
        share[2] = t * part;
        return s >= 0 && t >= 0 && area - s - t >= 0;
    }
    share[0] = share[1] = share[2] = 1.0f / 3;
    return true;
}

template <int N>
void Drop(uint16_t (&index)[N], hkVector4 (&corner)[N], int &n, int i) {
    n--;
    index[i] = index[n];
    corner[i] = corner[n];
}
template <int N>
void DropDoubles(uint16_t (&index)[N], hkVector4 (&corner)[N], int &n) {
    if (index[1] == index[2] || index[0] == index[2])
        n--;
    if (n > 1 && index[0] == index[1])
        Drop(index, corner, n, 0);
}

bool Over(const hkVector4 &p, const hkVector4 *t) {
    const hkVector4 n = (t[2] - t[1]).cross(t[0] - t[2]);
    for (int i = 0; i < 3; i++)
        if (!((p - t[i]).cross(t[(i + 1) % 3] - t[i]).dot3(n) < 0))
            return false;
    return true;
}

// Three corners of each, or three and two: what they touch with is one over the other's triangle, or the two nearest edges
void Fewer(hkCorners &c) {
    if (c.nb == 3)
        for (int i = 0; i < c.na; i++)
            if (Over(c.a[i], c.b)) {
                c.ia[0] = c.ia[i];
                c.a[0] = c.a[i];
                c.na = 1;
                return;
            }
    if (c.na == 3)
        for (int i = 0; i < c.nb; i++)
            if (Over(c.b[i], c.a)) {
                c.ib[0] = c.ib[i];
                c.b[0] = c.b[i];
                c.nb = 1;
                return;
            }
    float least = FLT_MAX;
    int edgeA = 0, edgeB = 0;
    for (int i = 0; i < (c.na == 3 ? 3 : 1); i++)
        for (int k = 0; k < (c.nb == 3 ? 3 : 1); k++) {
            const hkVector4 u = c.a[(i + 1) % 3] - c.a[i], v = c.b[(k + 1) % 3] - c.b[k];
            const hkClosest near(c.a[i], u, c.b[k], v);
            const float d = (c.a[i] + u * near.s - (c.b[k] + v * near.u)).lengthSquared3();
            if (d < least) {
                least = d;
                edgeA = i;
                edgeB = k;
            }
        }
    if (c.na == 3)
        Drop(c.ia, c.a, c.na, (edgeA + 2) % 3);
    if (c.nb == 3)
        Drop(c.ib, c.b, c.nb, (edgeB + 2) % 3);
}
}  // namespace

bool hkFindWayOut(const hkCornersOf &a, const hkCornersOf &b, const hkVector4 &between, hkCorners &c) {
    Overlap o{a, b, between, {}};
    Start start;
    const auto pair = [&](int i, int k) { start.p[start.count++] = o.make(c.ia[i], c.ib[k]); };
    pair(0, 0);
    if (c.nb < 3) {
        if (c.na >= 3) {
            pair(1, 0);
            pair(2, 0);
            if (c.na == 4)
                pair(3, 0);
            else if (c.nb == 2)
                pair(0, 1);
        }
    } else {
        pair(0, 1);
        pair(0, 2);
        if (c.nb == 4)
            pair(0, 3);
        else if (c.na > 1)
            pair(1, 0);
    }
    Point p[3];
    for (int tries = 0;;) {
        const Status status = start.build(o);
        if (status == FLAT) {
            if (start.count == 2)
                start.p[2] = start.p[1];
            std::copy_n(start.p, 3, p);
            c.normal = start.n;
            break;
        }
        if (status == DONE) {
            Polytope polytope(start.p);
            int nearest;
            if (polytope.grow(o, nearest)) {
                for (int i = 0;; i++) {
                    for (int k = 0; k < 3; k++)
                        p[k] = polytope.corner(nearest, k);
                    if (float share[3]; i == 10 || Inside(p[0].d, p[1].d, p[2].d, share))
                        break;
                    nearest = polytope.over(nearest);
                }
                c.normal = -polytope.normal(nearest);
                break;
            }
        }
        if (++tries == 20)
            return false;
        start.count = tries == 1 ? 1 : 0;
        if (tries > 1) {
            uint32_t r = static_cast<uint32_t>(tries);
            for (int i = 0; i < 3; i++) {
                r = (r * 0xc1c64e6du + 0x3039u) & 0x7fffffff;
                o.shift[i] += (static_cast<float>(r) * 4.656613e-10f - 0.0001f) * 0.0002f;
            }
        }
    }
    const int n = start.count == 1 ? 1 : 3;
    c.na = c.nb = n;
    for (int i = 0; i < n; i++) {
        c.ia[i] = p[i].ia;
        c.ib[i] = p[i].ib;
        c.a[i] = a.corners[p[i].ia];
        c.b[i] = b.corners[p[i].ib];
    }
    if (n == 3) {
        DropDoubles(c.ia, c.a, c.na);
        DropDoubles(c.ib, c.b, c.nb);
        if (c.na + c.nb > 4)
            Fewer(c);
    }
    return true;
}

bool hkFindWayOutOfBoth(const hkCornersOf &a, const hkCornersOf (&b)[2], const hkVector4 &between, hkVector4 &way, hkVector4 (&on)[2]) {
    const Overlap overlaps[2] = {{a, b[0], between, {}}, {a, b[1], between, {}}};
    Start starts[2];
    for (int i = 0; i < 2; i++)
        if (starts[i].build(overlaps[i]) != DONE)
            return false;
    Polytope bodies[2] = {Polytope(starts[0].p), Polytope(starts[1].p)};
    int sides[2];
    for (bool grown = true; grown;) {
        way = Polytope::nearestOfBoth(bodies[0], bodies[1], sides[0], sides[1]);
        grown = false;
        for (int i = 0; i < 2; i++) {
            if (bodies[i].full())
                continue;
            const Status status = bodies[i].push(overlaps[i], sides[i]);
            if (status == AGAIN)
                return false;
            grown |= status == DONE;
        }
    }
    for (int i = 0; i < 2; i++) {
        float share[3];
        for (int tries = 0;; tries++) {
            const auto &c = [&](int k) -> const Point & { return bodies[i].corner(sides[i], k); };
            if (Inside(c(0).d, c(1).d, c(2).d, share) || tries == 9) {
                on[i] = a.corners[c(0).ia] * share[0] + a.corners[c(1).ia] * share[1] + a.corners[c(2).ia] * share[2];
                break;
            }
            sides[i] = bodies[i].over(sides[i]);
        }
    }
    return true;
}

}  // namespace fswth
