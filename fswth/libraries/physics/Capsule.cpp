// A capsule on a triangle: up to three points, each with its fixed place, worked out anew in every step. (Two other convex
// parts keep one point for a pair of features, see Contacts.cpp.)
#include <algorithm>
#include <cfloat>
#include <cmath>

#include "fswth/libraries/physics/Closest.h"
#include "fswth/libraries/physics/World.h"

namespace fswth {

namespace {
constexpr float kEpsilon = 1.1920929e-7f, kTouching = 1.4210855e-14f;

hkVector4 Normal(const hkVector4 &way, float distance) {
    hkVector4 n = way * (1 / way.length3());
    n.w = distance;
    return n;
}

struct Pair {
    const hkVector4 *ends, *corners;
    float radiusA, radiusB;
    hkCapsulePoint *out;

    // On B's surface, from a place on A's axis
    void set(hkCapsulePoint &p, const hkVector4 &onAxis, const hkVector4 &normal, float distance) const {
        p.normal = hkVector4(normal.x, normal.y, normal.z, distance - (radiusA + radiusB));
        p.position = onAxis + normal * (radiusB - distance);
    }

    // The capsule beside an edge: the nearest place, and if they are nearly parallel one for each end of what lies together
    void edge(const hkVector4 &from, const hkVector4 &to) const {
        const float radius = radiusA + radiusB;
        hkVector4 start = ends[0], other = ends[1], a = other - start, b = to - from;
        if (a.dot3(b) < 0) {
            std::swap(start, other);
            a = a * -1;
        }
        const hkClosest c(start, a, from, b);
        const hkVector4 at = start + a * c.s;
        hkVector4 way = at - (from + b * c.u);
        const float square = way.dot3(way), reach = radius + out[0].normal.w;
        if (reach * reach <= square) {
            const float length = std::sqrt(square);
            out[0].normal = Normal(way, length - radius);  // (the place stays, as in the original)
            return;
        }
        float distance = std::sqrt(square);
        if (square < kEpsilon) {
            // On top of each other: any way that is square to the axis
            const float v[3] = {a.x, a.y, a.z};
            float n[3] = {};
            const int y = std::fabs(v[0]) <= std::fabs(v[1]), x = !y;
            int least = x, last = 2;
            if (std::fabs(v[2]) < std::min(std::fabs(v[0]), std::fabs(v[1]))) {
                least = 2;
                last = x;
            }
            n[least] = 0;
            n[y] = v[last];
            n[last] = -v[y];
            way = hkVector4(n[0], n[1], n[2]);
            distance = 0;
        }
        set(out[0], at, Normal(way, 0), distance);
        const float square2 = c.bb * c.aa;
        if (square2 * 0.2f < std::fabs(square2 - c.ab * c.ab))
            return;
        // Either end: the start of one of the two beside the inside of the other
        hkVector4 q = from;
        const float perA = c.bb * (1 / square2), perB = 1 / square2 * c.aa;
        float alongA = c.aw, alongB = -c.bw;
        int done = hkClosest::START_A | hkClosest::START_B;
        for (int i = 1; i < 3; i++) {
            const bool inA = alongA > 0, inB = alongB > 0;
            if (!(c.ends & done) && !(inB && c.bb < alongB) && !(inA && c.aa < alongA)) {
                if (inA && (!inB || alongA * alongA * perA < alongB * alongB * perB))
                    start += a * (perA * alongA);
                else if (inB)
                    q += b * (alongB * perB);
                const hkVector4 between = start - q;
                const float d = between.dot3(between), far = radius + out[i].normal.w;
                if (d < far * far) {
                    const hkVector4 n = d <= kEpsilon ? out[0].normal : Normal(between, 0);
                    set(out[i], start, n, std::sqrt(d));
                }
            }
            q = to;
            start = other;
            a = a * -1;
            b = b * -1;
            alongB = c.bb - alongB - c.ab;
            alongA = c.aa - alongA - c.ab;
            done = hkClosest::END_A | hkClosest::END_B;
        }
    }
};
}  // namespace

void hkCapsuleOnTriangle(const hkVector4 (&ends)[2], float radiusA, const hkVector4 (&corners)[3], float radiusB,
        const hkTriangleMeasures &m, hkCapsulePoint (&out)[3]) {
    for (hkCapsulePoint &p : out)
        p.normal.w = FLT_MAX;
    const float radius = radiusA + radiusB;
    // The sides of the triangle: edges[i] lies opposite of corner i. The planes on them look outwards
    const hkVector4 sides[3] = {corners[2] - corners[1], corners[0] - corners[2], corners[1] - corners[0]};
    const hkVector4 up = sides[0].cross(sides[1]) * m.perArea;
    hkVector4 planes[4];
    for (int i = 0; i < 3; i++)
        planes[i] = (sides[i] * m.perLength[i]).cross(up);
    planes[3] = up;
    float d[2][4];
    bool in[2][4], over[2];
    for (int k = 0; k < 2; k++) {
        const hkVector4 at = ends[k] - corners[0];
        for (int i = 0; i < 4; i++) {
            d[k][i] = planes[i].dot3(at) - (i ? 0.0f : m.area * m.perLength[0]);
            in[k][i] = std::signbit(d[k][i]);
        }
        over[k] = in[k][0] && in[k][1] && in[k][2];
    }

    if (in[0][3] != in[1][3]) {
        const float t = d[0][3] / (d[0][3] - d[1][3]);
        bool through = true;
        for (int i = 0; i < 3; i++)
            through = through && std::signbit((1 - t) * d[0][i] + t * d[1][i]);
        if (through) {
            // The axis goes through the triangle: one point, on the shortest way out: past an end or over a side
            hkCapsulePoint &p = out[1];
            p.normal.w = -FLT_MAX;
            for (int k = 0; k < 2; k++)
                if (over[k] && p.normal.w < -std::fabs(d[k][3]) - radius) {
                    const hkVector4 n = in[k][3] ? up : up * -1;
                    p.position = ends[k] + up * ((in[k][3] ? radiusB : -radiusB) - d[k][3]);
                    p.normal = hkVector4(n.x, n.y, n.z, -std::fabs(d[k][3]) - radius);
                }
            const float rise = d[1][3] - d[0][3];
            for (int i = 0; i < 3; i++) {
                const float out1 = d[1][i] - d[0][i], per = 1 / (out1 * out1 + rise * rise);
                const float away = d[0][3] * out1 - rise * d[0][i], square = away * away * per;
                const float least = radius + p.normal.w, at = -((rise * d[0][3] + out1 * d[0][i]) * per);
                if (!(square < least * least) || !(at > -0.0001f) || !(at < 1.0001f))
                    continue;
                const hkVector4 way = planes[i] * std::fabs(rise) + up * (rise < 0 ? out1 : -out1);
                const float distance = -std::sqrt(square);
                Pair{ends, corners, radiusA, radiusB, out}.set(p, ends[0] * (1 - at) + ends[1] * at, Normal(way, 0), distance);
            }
            return;
        }
    }

    const Pair pair{ends, corners, radiusA, radiusB, out};
    constexpr int kFrom[3] = {1, 2, 0}, kTo[3] = {2, 0, 1};
    bool beside = false;
    for (int i = 0; i < 3; i++)
        beside |= !in[0][i] && !in[1][i];
    if (beside) {
        for (int i = 0; i < 3; i++)
            if (!in[0][i] && !in[1][i])
                pair.edge(corners[kFrom[i]], corners[kTo[i]]);
        return;
    }
    // Each end for itself
    const hkVector4 axis = ends[1] - ends[0];
    for (int k = 0; k < 2; k++) {
        hkCapsulePoint &p = out[k];
        if (over[k]) {
            const float sign = in[k][3] ? -1.0f : 1.0f;
            pair.set(p, ends[k], up * sign, d[k][3] * sign);
            continue;
        }
        for (int i = 0; i < 3; i++) {
            if (in[k][i])
                continue;
            const hkVector4 from = corners[kFrom[i]], side = corners[kTo[i]] - from;
            const hkClosest c(ends[0], axis, from, side);
            const hkVector4 at = ends[0] + axis * c.s;
            hkVector4 way = at - (from + side * c.u);
            const float square = way.dot3(way), reach = radius + p.normal.w;
            if (!(square < reach * reach) || (c.ends & (k ? hkClosest::START_A : hkClosest::END_A)))
                continue;  // (the other end takes that one)
            hkVector4 n = way;
            if (!c.ends || square <= kTouching) {
                n = axis.cross(side);
                if (c.ends) {
                    way = planes[i];
                    if (n.dot3(n) <= kTouching)
                        n = way;
                }
            }
            n = Normal(n, 0);
            const float distance = n.dot3(way);
            pair.set(p, at, distance < 0 ? n * -1 : n, std::fabs(distance));
        }
    }
}

hkTriangleMeasures::hkTriangleMeasures(const hkVector4 (&corners)[3]) {
    const hkVector4 sides[3] = {corners[2] - corners[1], corners[0] - corners[2], corners[1] - corners[0]};
    for (int i = 0; i < 3; i++)
        perLength[i] = 1 / sides[i].length3();
    area = sides[0].cross(sides[1]).length3();
    perArea = 1 / area;
}

}  // namespace fswth
