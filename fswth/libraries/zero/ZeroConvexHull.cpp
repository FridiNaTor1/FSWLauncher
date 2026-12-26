#include "fswth/libraries/zero/ZeroConvexHull.h"

#include "fswth/runtime/unported.h"

namespace fswth {

ZeroConvexHull::ZeroConvexHull() {
    _PlaneArray._pArray = nullptr;
    _PlaneArray._Capacity = 0;
    _PlaneArray._Count = 0;
}

ZeroConvexHull::~ZeroConvexHull() {}  // the list of planes empties itself

void ZeroConvexHull::AddPlane(const ZeroPlane &rPlane) {
    UNPORTED("ZeroConvexHull::AddPlane");  // no caller in the original
}

bool ZeroConvexHull::IsSphereInside(const ZeroSphere &rSphere) const {
    UNPORTED_RETURN("ZeroConvexHull::IsSphereInside", bool);  // no caller in the original
}

bool ZeroConvexHull::IsBoxInside(const ZeroSphere &rSphere) const {
    UNPORTED_RETURN("ZeroConvexHull::IsBoxInside", bool);  // software occlusion: never reached in the original
}

float ZeroConvexHull::BuildOccluderVolume(const ZeroVector3 &rvPos, const ZeroVector3 &rvDir,
        const ZeroSphere &rOccluder) {
    UNPORTED_RETURN("ZeroConvexHull::BuildOccluderVolume", float);  // software occlusion: never reached in the original
}

void DebugRenderSphere(const ZeroColor &color, const ZeroSphere &Sphere) {
    UNPORTED("DebugRenderSphere");  // no caller in the original
}

ZeroVector3 *DebugRenderFrustum(const ZeroColor &color, const bool bUpdate) {
    UNPORTED_RETURN("DebugRenderFrustum", ZeroVector3 *);  // no caller in the original
}

}  // namespace fswth
