// What the parts of the narrow phase that work with corners and edges share
#pragma once
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>

#include "fswth/libraries/physics/Fours.h"
#include "fswth/libraries/physics/Math.h"

namespace fswth {

// Where two lines (from, way) are nearest within their ends
struct hkClosest {
    enum { END_A = 1, START_A = 2, END_B = 4, START_B = 8 };
    int ends = 0;  // which ends hold them there
    float s = 0, u = 0;
    float aa, bb, ab, aw, bw;

    hkClosest(const hkVector4 &fromA, const hkVector4 &a, const hkVector4 &fromB, const hkVector4 &b) {
        const hkVector4 w = fromB - fromA;
        ab = a.dot3(b);
        aw = a.dot3(w);
        bw = b.dot3(w);
        aa = a.dot3(a);
        bb = b.dot3(b);
        const float area = std::fabs(bb * aa - ab * ab), top = bb * aw - bw * ab;
        if (area * area > top * area && !(top > 0)) {
            s = 0;
            ends = START_A;
        } else if (area * area > top * area && area > (std::fabs(bb * aa) + ab * ab) * 9.536743e-7f) {
            s = top / area;
        } else {
            s = 1;
            ends = END_A;
        }
        u = ab * s - bw;
        if (u < bb && u > 0) {
            u /= bb;
            return;
        }
        ends = u < bb ? START_B : END_B;
        u = u < bb ? 0.0f : 1.0f;
        s = ab * u + aw;
        if (!(s > 0)) {
            s = 0;
            ends |= START_A;
        } else if (s < aa) {
            s /= aa;
        } else {
            s = 1;
            ends |= END_A;
        }
    }
};

// One convex part as seen from the other: its corners there, and in its own space, where the farthest one is looked for
struct hkCornersOf {
    const hkVector4 *own, *corners;
    int count;
    const hkRotation *turn;  // null: its own space is the common one
    bool box;
    const hkFours *fours = nullptr;  // a hull's own corners once more, for the vector unit

    // The one that a first look goes by
    int first() const { return count == 2 ? 1 : 0; }
    hkVector4 inOwn(const hkVector4 &way) const { return turn ? turn->transposed(way) : way; }
    int farthest(const hkVector4 &way) const { return farthestIn(inOwn(way)); }
    // That way and the opposite one
    void ends(const hkVector4 &way, int &there, int &back) const {
        if (fours && fours->ends(inOwn(way), there, back))
            return;
        there = farthest(way);
        back = farthest(-way);
    }
    // Which of several that are as far counts is the original's, by the kind of the part
    int farthestIn(const hkVector4 &there) const {
        if (fours)
            if (const int i = fours->farthest(there); i >= 0)
                return i;
        const int n = count;
        if (n == 1)
            return 0;
        if (n == 2)  // a capsule's second end, unless the first is farther
            return (own[1] - own[0]).dot3(there) < 0 ? 0 : 1;
        if (box) {  // by the signs alone, that of a zero too: directions that stand on a side are full of them
            int best = 0;
            for (int i = 0; i < 3; i++) {
                const hkVector4 edge = own[0] - own[1 << i];
                float along = -0.0f;
                for (int k = 0; k < 3; k++)
                    if (edge[k] != 0)
                        along += edge[k] * there[k];
                best |= std::signbit(along) << i;
            }
            return best;
        }
        if (n == 3) {  // a triangle's second, then the third, then the first
            float f[3];
            for (int i = 0; i < 3; i++)
                f[i] = there.dot3(own[i]);
            const int best = f[2] > f[1] ? 2 : 1;
            return f[0] > f[best] ? 0 : best;
        }
        // A hull's corners go by fours: of one four the last counts, of several the first
        int best = 0;
        float most = -FLT_MAX;
        for (int i = 0; i < n; i += 4) {
            int last = i;
            float far = -FLT_MAX;
            for (int k = i; k < std::min(i + 4, n); k++)
                if (const float d = there.dot3(own[k]); d >= far) {
                    far = d;
                    last = k;
                }
            if (far > most) {
                most = far;
                best = last;
            }
        }
        return best;
    }
};

// Up to four corners of each of two convex parts, in one space
struct hkCorners {
    int na = 0, nb = 0;
    uint16_t ia[4], ib[4];
    hkVector4 a[4], b[4];
    hkVector4 normal;  // from b to a

    void addA(int i, const hkVector4 &p) {
        ia[na] = static_cast<uint16_t>(i);
        a[na++] = p;
    }
    void addB(int i, const hkVector4 &p) {
        ib[nb] = static_cast<uint16_t>(i);
        b[nb++] = p;
    }
};
// From some corners to those of the nearest features of the two; normal: from b to a, of any length. false: they run into each other, c is
// where that was seen
bool hkFindNearestCorners(const hkCornersOf &a, const hkCornersOf &b, hkCorners &c);
// Two parts that run into each other: the corners where they would touch last on the shortest way out, as near as a tenth of a
// millimetre, and the direction. c: the corners where the overlap was seen. between: from A's origin to B's. false: found none
bool hkFindWayOut(const hkCornersOf &a, const hkCornersOf &b, const hkVector4 &between, hkCorners &c);
// The same for A out of two parts at once. way: from A into them, with how far; on: on A, where it would touch each of the two last
bool hkFindWayOutOfBoth(const hkCornersOf &a, const hkCornersOf (&b)[2], const hkVector4 &between, hkVector4 &way, hkVector4 (&on)[2]);

}  // namespace fswth
