// The nearest features of two convex parts: from a few corners of each, a corner, an edge or a triangle, to those that nothing is
// nearer than. In turns one of A and one of B that is farther along the way to the other comes in, and what the nearest point does not
// need goes out. Which one goes, and which one is asked first, is the original's: of several equal answers it decides
// which comes, and for parts that overlap it is where the way out starts.
#include <cmath>
#include <utility>

#include "fswth/libraries/physics/Closest.h"

namespace fswth {

namespace {
enum class Next { MEASURE, OVERLAP, AGAIN };

// Up to four corners of one of the two, and the part they are from
struct Side {
    int &n;
    uint16_t *index;
    hkVector4 *p;

    void drop(int i) {
        n--;
        index[i] = index[n];
        p[i] = p[n];
    }
    void swap(int i, int k) {
        std::swap(index[i], index[k]);
        std::swap(p[i], p[k]);
    }
};

bool Below(float f) { return std::signbit(f); }
constexpr int Before(int i) { return (i + 2) % 3; }
constexpr int After(int i) { return (i + 1) % 3; }

class Search {
public:
    Search(const hkCornersOf &a, const hkCornersOf &b, hkCorners &c)
        : m_partA(a), m_partB(b), m_a{c.na, c.ia, c.a}, m_b{c.nb, c.ib, c.b}, m_n(c.normal) {}

    // false: they overlap
    bool run() {
        float tolerance = 1e-10f;
        for (bool turnOfA = true;; turnOfA = !turnOfA) {
            tolerance += tolerance;
            m_only = 0;
            Next next;
            while ((next = reduce()) == Next::AGAIN) {}
            const float size = m_n.lengthSquared3(), gap = m_n.dot3(m_a.p[0] - m_b.p[0]), least = size * tolerance;
            if (next == Next::OVERLAP || std::fabs(gap) * gap <= least || size < tolerance)
                return false;
            const bool askA = m_a.n != m_partA.count && m_only != 1;
            const bool askB = m_b.n != m_partB.count && m_only != -1;
            if (!(turnOfA && askA && add(m_partA, m_a, -m_n, least)) && !(askB && add(m_partB, m_b, m_n, least)) &&
                    !(!turnOfA && askA && add(m_partA, m_a, -m_n, least)))
                return true;
        }
    }

private:
    // The farthest corner, if it is farther than all that are there
    static bool add(const hkCornersOf &part, Side &side, const hkVector4 &way, float least) {
        const hkVector4 there = part.inOwn(way);
        const int corner = part.farthestIn(there);
        for (int i = 0; i < side.n; i++) {
            const float gain = there.dot3(part.own[corner] - part.own[side.index[i]]);
            if (i ? std::fabs(gain) * gain < least : std::fabs(gain) * gain <= least)
                return false;
        }
        side.index[side.n] = static_cast<uint16_t>(corner);
        side.p[side.n++] = part.corners[corner];
        return true;
    }

    Next reduce() {
        switch (m_a.n * 8 + m_b.n) {
        case 1 * 8 + 1:
            m_n = m_a.p[0] - m_b.p[0];
            return measure();
        case 1 * 8 + 2:
            return pointEdge(m_a.p[0], m_b, 1);
        case 2 * 8 + 1:
            return pointEdge(m_b.p[0], m_a, -1);
        case 2 * 8 + 2:
            return edges();
        case 1 * 8 + 4:
        case 1 * 8 + 3:
            return pointTriangle(m_a.p[0], m_b, 1);
        case 4 * 8 + 1:
        case 3 * 8 + 1:
            return pointTriangle(m_b.p[0], m_a, -1);
        case 2 * 8 + 3:
            return edgeTriangle(m_a, m_b, 1);
        case 3 * 8 + 2:
            return edgeTriangle(m_b, m_a, -1);
        }
        return Next::OVERLAP;
    }
    Next measure() {
        m_lastB = m_b.n;
        return Next::MEASURE;
    }

    Next pointEdge(const hkVector4 &q, Side &edge, float sign) {
        const hkVector4 along = edge.p[1] - edge.p[0], first = edge.p[0] - q, second = edge.p[1] - q;
        const bool past = Below(second.dot3(along));
        if (past != Below(first.dot3(along))) {
            m_n = along.cross(second.cross(first)) * sign;
            return measure();
        }
        edge.drop(past ? 0 : 1);
        return Next::AGAIN;
    }

    Next edges() {
        const hkVector4 u = m_a.p[1] - m_a.p[0], v = m_b.p[1] - m_b.p[0];
        const int ends = hkClosest(m_a.p[0], u, m_b.p[0], v).ends;
        if (!ends) {
            m_n = u.cross(v);
            if (Below(m_n.dot3(m_a.p[0] - m_b.p[0])))
                m_n = -m_n;
            return measure();
        }
        if (ends & (hkClosest::END_A | hkClosest::START_A))
            m_a.drop(ends & hkClosest::END_A ? 0 : 1);
        if (ends & (hkClosest::END_B | hkClosest::START_B))
            m_b.drop(ends & hkClosest::END_B ? 0 : 1);
        return Next::AGAIN;
    }

    // Bit i: a point is on the inner side of the edge across from corner i. face: the way to the other goes along the triangle's
    // normal now, and it is turned to it
    int within(const hkVector4 &q, Side &t, bool face) {
        const hkVector4 e[3] = {t.p[2] - t.p[1], t.p[0] - t.p[2], t.p[1] - t.p[0]};
        const hkVector4 normal = e[0].cross(e[1]);
        int mask = 0;
        for (int i = 0; i < 3; i++) {
            m_over[i] = (q - t.p[After(i)]).cross(e[i]).dot3(normal);
            mask |= Below(m_over[i]) << i;
        }
        if (face) {
            m_n = normal;
            if (mask == 7 && Below(m_n.dot3(m_a.p[0] - m_b.p[0]))) {
                m_n = -m_n;
                t.swap(0, 1);
                std::swap(m_over[0], m_over[1]);
            }
        }
        return mask;
    }

    // With a fourth corner: the one goes that is across from the side the point is farthest over. -1: it is inside
    static int across(const hkVector4 &q, const hkVector4 *p, float sign) {
        float far[3], square[3];
        for (int i = 0; i < 3; i++) {
            const hkVector4 &from = p[After(i)], n = (p[Before(i)] - from).cross(p[3] - from);
            far[i] = n.dot3((q - p[3]) * sign);
            const float size = n.lengthSquared3();
            square[i] = size == 0 ? FLT_MAX : far[i] * std::fabs(far[i]) / size;
        }
        int best = square[0] <= square[1] ? 1 : 0;
        float most = square[best], second = square[1 - best];
        if (most <= square[2]) {
            best = 2;
            second = most;
            most = square[2];
        } else {
            second = std::max(second, square[2]);
        }
        if (most < 1e-6f)
            return -1;
        if (second * 1.1f < most)
            return best;
        // Two are about as far: the edge between them tells
        for (int i = 0; i < 3; i++) {
            float &next = far[After(i)], &before = far[Before(i)];
            if (next < 0 || before < 0)
                continue;
            const hkVector4 edge = p[3] - p[i], to = q - p[i], u = p[After(i)] - p[i], v = p[Before(i)] - p[i];
            (edge.dot3(u) * to.dot3(v) <= edge.dot3(v) * to.dot3(u) ? next : before) = -1;
        }
        for (int i = 0; i < 3; i++)
            if (far[i] > 0)
                return i;
        return -1;
    }

    Next pointTriangle(const hkVector4 &q, Side &t, float sign) {
        if (t.n == 4) {
            const int out = across(q, t.p, sign);
            if (out < 0)
                return Next::OVERLAP;
            t.drop(out);
        }
        const int mask = within(q, t, true);
        switch (mask) {
        case 7:
            return measure();
        case 1:
        case 2:
        case 4: {  // outside of two edges: one of them, or the corner between
            const int i = mask / 2, before = Before(i), after = After(i);
            const hkVector4 to = q - t.p[i];
            const bool notBefore = Below(to.dot3(t.p[before] - t.p[i])), notAfter = Below(to.dot3(t.p[after] - t.p[i]));
            if (!notBefore) {
                t.drop(after);
            } else {
                t.drop(before);
                if (notAfter)
                    t.drop(after == 2 ? before : after);
            }
            return Next::AGAIN;
        }
        default:
            t.drop(mask == 3 ? 2 : mask == 6 ? 0 : 1);
            return Next::AGAIN;
        }
    }

    // One of the two has just got its last corner. only: which one's farthest corner is not asked for next
    Next edgeTriangle(Side &edge, Side &t, int only) {
        const bool fresh = m_lastB == 2;  // the triangle did
        if (fresh) {
            const hkVector4 u = t.p[1] - t.p[2], v = t.p[0] - t.p[2], normal = u.cross(v);
            const float first = normal.dot3(edge.p[0] - t.p[0]), second = normal.dot3(edge.p[1] - t.p[0]);
            if (Below(first) == Below(second)) {
                if (std::fabs(second) < std::fabs(first))
                    edge.swap(0, 1);
                if (within(edge.p[0], t, true) == 7) {
                    edge.n--;
                    return measure();
                }
            } else if (within(through(edge, first, second), t, false) == 7) {
                return Next::OVERLAP;
            }
            const hkVector4 way = edge.p[1] - edge.p[0];
            t.drop(apart(edge.p[0], way, t.p[2], u) > apart(edge.p[0], way, t.p[2], v) ? 1 : 0);
            return Next::AGAIN;
        }
        const float last[3] = {m_over[0], m_over[1], m_over[2]};
        const float first = m_n.dot3(edge.p[0] - t.p[0]), second = m_n.dot3(edge.p[1] - t.p[0]);
        if (Below(first * second) && within(through(edge, first, second), t, false) == 7)
            return Next::OVERLAP;
        const int mask = within(edge.p[1], t, false);
        if (mask == 7) {
            edge.drop(0);
            m_only = only;
            return measure();
        }
        // Outside of two edges: the one it went over first on its way from the edge's other corner
        const auto later = [&](int i, int k) { return (m_over[i] - last[i]) * last[k] <= (m_over[k] - last[k]) * last[i]; };
        int out = 0;
        if (mask == 5 || mask == 3)
            out = mask == 5 ? 1 : 2;
        else if (mask == 1)
            out = later(1, 2) ? 1 : 2;
        else if (mask == 2)
            out = later(2, 0) ? 2 : 0;
        else if (mask == 4)
            out = later(0, 1) ? 0 : 1;
        t.drop(out);
        return Next::AGAIN;
    }
    static hkVector4 through(const Side &edge, float first, float second) {
        const float f = first / (first - second);
        return edge.p[0] * (1.0f - f) + edge.p[1] * f;
    }
    static float apart(const hkVector4 &fromA, const hkVector4 &a, const hkVector4 &fromB, const hkVector4 &b) {
        const hkClosest near(fromA, a, fromB, b);
        return (fromA + a * near.s - (fromB + b * near.u)).lengthSquared3();
    }

    const hkCornersOf &m_partA, &m_partB;
    Side m_a, m_b;
    hkVector4 &m_n;       // from B to A, any length
    float m_over[3] = {};  // of the triangle last looked at: how far inside its edges, below 0
    int m_only = 0, m_lastB = 0;
};
}  // namespace

bool hkFindNearestCorners(const hkCornersOf &a, const hkCornersOf &b, hkCorners &c) {
    return Search(a, b, c).run();
}

}  // namespace fswth
