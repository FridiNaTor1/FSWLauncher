#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class ZeroOBB : public ZeroMatrix {
public:
    ZeroOBB(const ZeroOBB &obb);
    ZeroOBB(const ZeroQuaternion &rotation, const ZeroVector3 &position, const ZeroVector3 &sizeArg);
    ZeroOBB(const ZeroMatrix &matrix, const ZeroVector4 &sizeArg);
    ZeroOBB();
    ZeroOBB &operator=(const ZeroMatrix &m);
    void SetDimensions(float, float, float);
    void Scale(float, float, float);
    void GetWorldPoints(ZeroVector3 *pOutPoints);
    float RayBoxHit(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &unnormalizeNormal) const;
    bool PointInBox(const ZeroVector3 &p0) const;
    ZeroOBB &operator=(const ZeroOBB &) = default;

    ZeroVector3 size;
};

const ZeroOBB &GetIdentityOBB();

}  // namespace fswth
