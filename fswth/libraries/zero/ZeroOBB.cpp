#include "fswth/libraries/zero/ZeroOBB.h"

#include "fswth/runtime/unported.h"

namespace fswth {

const ZeroOBB &GetIdentityOBB() {
    static const ZeroOBB identitySphere;
    return identitySphere;
}

ZeroOBB::ZeroOBB() {}

ZeroOBB::ZeroOBB(const ZeroMatrix &matrix, const ZeroVector4 &sizeArg) : ZeroMatrix(matrix), size(sizeArg) {}

ZeroOBB::ZeroOBB(const ZeroQuaternion &rotation, const ZeroVector3 &position, const ZeroVector3 &sizeArg)
    : ZeroMatrix(rotation, ZeroVector4(position, 1.0f)), size(sizeArg) {}

ZeroOBB::ZeroOBB(const ZeroOBB &obb) : ZeroMatrix(obb), size(obb.size) {}

void ZeroOBB::GetWorldPoints(ZeroVector3 *pOutPoints) {
    static const signed char sides[8][3] = {{-1, -1, -1}, {-1, -1, 1}, {1, -1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, 1, 1},
            {1, 1, 1}, {1, 1, -1}};
    for (int i = 0; i < 8; i++)
        pOutPoints[i] = TransformVector(sides[i][0] * size.x, sides[i][1] * size.y, sides[i][2] * size.z);
}

bool ZeroOBB::PointInBox(const ZeroVector3 &p0) const {
    const ZeroVector3 p = UntransformVector(p0);
    return Zero_abs(p.x) <= size.x && Zero_abs(p.y) <= size.y && Zero_abs(p.z) <= size.z;
}

float ZeroOBB::RayBoxHit(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &unnormalizeNormal) const {
    const ZeroVector3 start = UntransformVector(p0), delta = UnrotateVector(p1 - p0);
    for (int axis = 0; axis < 3; axis++) {
        if (Zero_abs(delta[axis]) <= 0.0001f)
            continue;
        const bool forward = delta[axis] >= 0.0f;
        const float t = (forward ? (0.0f - start[axis]) - size[axis] : size[axis] - start[axis]) / delta[axis];
        if (t < 0.0f)
            continue;
        const int a = axis == 0 ? 1 : 0, b = axis == 2 ? 1 : 2;
        const float ha = delta[a] * t + start[a], hb = delta[b] * t + start[b];
        if (Zero_abs(ha) <= size[a] && Zero_abs(hb) <= size[b]) {
            unnormalizeNormal.Set(0.0f, 0.0f, 0.0f);
            unnormalizeNormal[axis] = forward ? -1.0f : 1.0f;
            return t;
        }
    }
    return 1.1f;
}

ZeroOBB &ZeroOBB::operator=(const ZeroMatrix &m) {
    ZeroMatrix::operator=(m);
    return *this;
}

void ZeroOBB::SetDimensions(float x, float y, float z) {
    size.Set(x, y, z);  // inlined
}

void ZeroOBB::Scale(float, float, float) {
    UNPORTED("ZeroOBB::Scale");  // inlined
}

}  // namespace fswth
