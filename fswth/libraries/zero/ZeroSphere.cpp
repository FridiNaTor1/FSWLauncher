#include "fswth/libraries/zero/ZeroSphere.h"

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroOBB.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static const float ASPECT = 0.5f;
[[maybe_unused]] static const float STAT_EPSILON = 1e-06f;
[[maybe_unused]] static const float SPHERE_TOL = 0.002f;
int (ZeroSphere::*ZeroSphere::PlaneTestArray[6])(const ZeroMatrix &, const ZeroPlane *) const = {
        &ZeroSphere::FrontTest, &ZeroSphere::RearTest, &ZeroSphere::LeftTest, &ZeroSphere::RightTest,
        &ZeroSphere::TopTest, &ZeroSphere::BottomTest};
// The order of the planes after each one that has culled last
static const unsigned int g_dwPlanes[36] = {0, 1, 2, 3, 4, 5, 1, 2, 3, 4, 5, 0, 2, 3, 4, 5, 0, 1, 3, 4,
        5, 0, 1, 2, 4, 5, 0, 1, 2, 3, 5, 0, 1, 2, 3, 4};
[[maybe_unused]] static ZeroRenderState renderStatesList[7] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE,
        0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 1),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

const ZeroSphere &GetIdentitySphere() {
    static const ZeroSphere identitySphere;
    return identitySphere;
}

float InternalSphere::AspectRatio(float x, float y) {
    UNPORTED_RETURN("InternalSphere::AspectRatio", float);  // no caller in the original
}

void InternalSphere::BoundingBox(const ZeroMatrix &Mat, const float *vertexArray, int vertexStride,
        const int *indexArray, int indexCount, ZeroVector3 &Min, ZeroVector3 &Max) {
    UNPORTED("InternalSphere::BoundingBox");  // no caller in the original
}

void InternalSphere::BoundingBox(const ZeroMatrix &Mat, const float *vertexArray, int vertexStride, int vertexCount,
        ZeroVector3 &Min, ZeroVector3 &Max) {
    UNPORTED("InternalSphere::BoundingBox");  // no caller in the original
}

void InternalSphere::Statistics(ZeroSphere &sphere, ZeroVector4 &eigenValues, ZeroVector4 &scaleVector,
        const float *vertexArray, int vertexStride, int vertexCount) {
    UNPORTED("InternalSphere::Statistics");  // no caller in the original
}

void InternalSphere::Statistics(ZeroSphere &sphere, ZeroVector4 &eigenValues, const ZeroVector3 &scaleVector,
        const float *vertexArray, int vertexStride, ZeroFace *const faceArray, int faceCount) {
    UNPORTED("InternalSphere::Statistics");  // no caller in the original
}

ZeroSphere::ZeroSphere() : _dwLastCullPlane(0) {}

ZeroSphere::ZeroSphere(const ZeroMatrix &matrix, const ZeroVector4 &sizeArg)
    : ZeroMatrix(matrix), size(sizeArg), _dwLastCullPlane(0) {
    size.w = Zero_sqrt(size.x * size.x + size.y * size.y + size.z * size.z);
}

ZeroSphere::ZeroSphere(const ZeroQuaternion &rotation, const ZeroVector3 &position, const ZeroVector4 &sizeArg)
    : ZeroSphere(ZeroMatrix(rotation, ZeroVector4(position, 1.0f)), sizeArg) {}

ZeroSphere::ZeroSphere(const ZeroSphere &sphere)
    : ZeroMatrix(sphere), size(sphere.size), offset(sphere.offset), _dwLastCullPlane(0) {}

ZeroSphere::ZeroSphere(CLoadData *data) {
    _dwLastCullPlane = 0;
}

void ZeroSphere::SetDimensions(const float *vertexArray, int strideInBytes, int vertexCount,
        const ZeroMatrix *basis) {
    UNPORTED("ZeroSphere::SetDimensions");  // no caller in the original
}

void ZeroSphere::SetDimensions(const float *vertexArray, int strideInBytes, ZeroFace *const faceArray,
        int faceCount, const ZeroMatrix *basis) {
    UNPORTED("ZeroSphere::SetDimensions");  // no caller in the original
}

float ZeroSphere::RayBoxHit(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &unnormalizeNormal) const {
    return ZeroOBB(*this, size).RayBoxHit(p0, p1, unnormalizeNormal);
}

float ZeroSphere::RaySphereHit(const ZeroVector3 &p0Arg, const ZeroVector3 &p1Arg,
        ZeroVector3 &unnormalizeNormal) const {
    return 0.0f;
}

bool ZeroSphere::RayBoxTest(const ZeroVector3 &p0, const ZeroVector3 &p1) const {
    return true;
}

bool ZeroSphere::RaySphereTest(const ZeroVector3 &p0, const ZeroVector3 &p1) const {
    return true;
}

// -1: outside of the plane, 1: cut by it, 0: inside
static int SideTest(float distance, float radius) {
    const int nearSide = distance - radius < 0.0f, farSide = distance + radius < 0.0f;
    return nearSide & farSide ? -1 : nearSide | farSide;
}

static int HorizontalTest(const ZeroSphere &s, const ZeroMatrix &m, const ZeroPlane &p) {
    return SideTest(m.posit___.z * p.z + m.posit___.x * p.x,
            Zero_abs(p.x * m.front___.x + m.front___.z * p.z) * s.size.x +
                Zero_abs(m.up___.x * p.x + m.up___.z * p.z) * s.size.y +
                Zero_abs(m.right___.x * p.x + m.right___.z * p.z) * s.size.z);
}

static int VerticalTest(const ZeroSphere &s, const ZeroMatrix &m, const ZeroPlane &p) {
    return SideTest(m.posit___.y * p.y + m.posit___.x * p.x,
            Zero_abs(p.x * m.front___.x + m.front___.y * p.y) * s.size.x +
                Zero_abs(m.up___.x * p.x + m.up___.y * p.y) * s.size.y +
                Zero_abs(m.right___.x * p.x + m.right___.y * p.y) * s.size.z);
}

int ZeroSphere::FrontTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const {
    return SideTest(plane[5].x * matrix.posit___.x + plane[5].w,
            Zero_abs(matrix.front___.x) * size.x + Zero_abs(matrix.up___.x) * size.y +
                Zero_abs(matrix.right___.x) * size.z);
}

int ZeroSphere::RearTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const {
    return SideTest(plane[4].x * matrix.posit___.x + plane[4].w,
            Zero_abs(matrix.front___.x) * size.x + Zero_abs(matrix.up___.x) * size.y +
                Zero_abs(matrix.right___.x) * size.z);
}

int ZeroSphere::LeftTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const {
    return HorizontalTest(*this, matrix, plane[0]);
}

int ZeroSphere::RightTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const {
    return HorizontalTest(*this, matrix, plane[1]);
}

int ZeroSphere::BottomTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const {
    return VerticalTest(*this, matrix, plane[2]);
}

int ZeroSphere::TopTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const {
    return VerticalTest(*this, matrix, plane[3]);
}

int ZeroSphere::VisibilityTestLow(const ZeroCamera *camera, const ZeroMatrix &view) const {
    int result = 0;
    for (unsigned int i = 0; i < 6; i++) {
        const unsigned int plane = g_dwPlanes[_dwLastCullPlane * 6 + i];
        result |= (this->*PlaneTestArray[plane])(view, camera->viewVolume);
        if (result == -1) {
            // What was outside of a plane is most likely still outside of it: that one comes first the next time
            const_cast<ZeroSphere *>(this)->_dwLastCullPlane = plane;
            return -1;
        }
    }
    return result;
}

int ZeroSphere::VisibilityTest(const ZeroCamera *camera) const {
    return VisibilityTestLow(camera, *this * ZeroVideo::GetVideo()->_mViewMatrix);
}

int ZeroSphere::VisibilityTest(const ZeroCamera *camera, const ZeroMatrix &world) const {
    return VisibilityTestLow(camera, world * ZeroVideo::GetVideo()->_mViewMatrix);
}

void ZeroSphere::GetExtents(ZeroVector3 &, ZeroVector3 &) const {
    UNPORTED("ZeroSphere::GetExtents");  // inlined
}

void ZeroSphere::SetDimensions(const float *vertexArray, int strideInBytes, const int *indexArray, int indexCount,
        const ZeroMatrix *basis) {
    UNPORTED("ZeroSphere::SetDimensions");  // no caller in the original
}

void ZeroSphere::SetDimensions(float, float, float) {
    UNPORTED("ZeroSphere::SetDimensions");  // inlined
}

void ZeroSphere::SetDimensionsFromTriStrips(const float *vertexArray, int strideInBytes,
        const unsigned short *faceArray, int faceCount, const ZeroMatrix *basis) {}

void ZeroSphere::Scale(float, float, float) {
    UNPORTED("ZeroSphere::Scale");  // inlined
}

ZeroSphere &ZeroSphere::operator=(const ZeroMatrix &m) {
    ZeroMatrix::operator=(m);
    return *this;
}

}  // namespace fswth
