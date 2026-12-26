#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroPlane.h"

namespace fswth {

class ZeroConvexHull {
public:
    typedef ZeroDynArray<ZeroPlane,256> tplanearray;

    ZeroConvexHull();
    ~ZeroConvexHull();
    void AddPlane(const ZeroPlane &rPlane);
    bool IsSphereInside(const ZeroSphere &rSphere) const;
    bool IsBoxInside(const ZeroSphere &rSphere) const;
    float BuildOccluderVolume(const ZeroVector3 &rvPos, const ZeroVector3 &rvDir, const ZeroSphere &rOccluder);

    ZeroDynArray<ZeroPlane,256> _PlaneArray;
};

void DebugRenderSphere(const ZeroColor &color, const ZeroSphere &Sphere);
ZeroVector3 *DebugRenderFrustum(const ZeroColor &color, const bool bUpdate);

}  // namespace fswth
