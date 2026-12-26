#include "fswth/libraries/zero/ZeroPolySoups.h"

#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState renderStates[5] = {ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_COLORVERTEX, 1), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
const ZeroRttiInfo ZeroPolySoup::rtti("ZeroPolySoup");

ZeroPolySoupBuilder::ZeroPolySoupBuilder() {
    UNPORTED("ZeroPolySoupBuilder::ZeroPolySoupBuilder");  // no caller in the original
}

void ZeroPolySoupBuilder::Begin() {
    UNPORTED("ZeroPolySoupBuilder::Begin");  // no caller in the original
}

void ZeroPolySoupBuilder::AddMesh(const float *vertex, int vertexCount, int strideInBytes, const float *blackList,
        int blackCount, int blackStride, int faceCount, const int *faceIndexCount, const int *faceID,
        const int *faceIndices, const ZeroMatrix &worldMatrix) {
    UNPORTED("ZeroPolySoupBuilder::AddMesh");  // no caller in the original
}

void ZeroPolySoupBuilder::End() {
    UNPORTED("ZeroPolySoupBuilder::End");  // no caller in the original
}

ZeroPolySoup::ZeroPolySoup() {
    UNPORTED("ZeroPolySoup::ZeroPolySoup");  // no caller in the original
}

ZeroPolySoup::~ZeroPolySoup() {
    UNPORTED("ZeroPolySoup::~ZeroPolySoup");  // no game code asks for rays through meshes
}

float ZeroPolySoup::RayHit(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &normal,
        IntersectionPolygon *pTestPoly) const {
    UNPORTED_RETURN("ZeroPolySoup::RayHit", float);  // no game code asks for rays through meshes
}

float ZeroPolySoup::RayTest(const ZeroVector3 &p0, const ZeroVector3 &p1, IntersectionPolygon *pTestPoly) const {
    UNPORTED_RETURN("ZeroPolySoup::RayTest", float);  // no game code asks for rays through meshes
}

CRC ZeroPolySoup::GetRttiTypeID() {
    UNPORTED_RETURN("ZeroPolySoup::GetRttiTypeID", CRC);  // inlined
}

unsigned int ZeroPolySoup::GetPolygonId(const int *polyIndex) {
    return 0;
}

ZeroPolySoupRayHit::ZeroPolySoupRayHit(const ZeroVector3 &, const ZeroVector3 &) {
    UNPORTED("ZeroPolySoupRayHit::ZeroPolySoupRayHit");  // inlined
}

bool ZeroPolySoup::IsTypeID(CRC) const {
    UNPORTED_RETURN("ZeroPolySoup::IsTypeID", bool);  // no game code asks for rays through meshes
}

CRC ZeroPolySoup::GetTypeID() const {
    UNPORTED_RETURN("ZeroPolySoup::GetTypeID", CRC);  // no game code asks for rays through meshes
}

ZeroIntersectStatus ZeroPolySoupRayHit::RayHit(void *context, const int *indexArray, int indexCount,
        const float *polygon, int strideInBytes, IntersectionPolygon *pTestPoly) {
    UNPORTED_RETURN("ZeroPolySoupRayHit::RayHit", ZeroIntersectStatus);  // no game code asks for rays through meshes
}

ZeroIntersectStatus ZeroPolySoupRayHit::RayTest(void *context, const int *indexArray, int indexCount,
        const float *polygon, int strideInBytes, IntersectionPolygon *pTestPoly) {
    UNPORTED_RETURN("ZeroPolySoupRayHit::RayTest", ZeroIntersectStatus);  // no game code asks for rays through meshes
}

}  // namespace fswth
