#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

namespace InternalSphere {

float AspectRatio(float x, float y);
void BoundingBox(const ZeroMatrix &Mat, const float *vertexArray, int vertexStride, const int *indexArray,
        int indexCount, ZeroVector3 &Min, ZeroVector3 &Max);
void BoundingBox(const ZeroMatrix &Mat, const float *vertexArray, int vertexStride, int vertexCount,
        ZeroVector3 &Min, ZeroVector3 &Max);
void Statistics(ZeroSphere &sphere, ZeroVector4 &eigenValues, ZeroVector4 &scaleVector, const float *vertexArray,
        int vertexStride, int vertexCount);
void Statistics(ZeroSphere &sphere, ZeroVector4 &eigenValues, const ZeroVector3 &scaleVector,
        const float *vertexArray, int vertexStride, ZeroFace *const faceArray, int faceCount);

}  // namespace InternalSphere

class ZeroFace {
public:
    unsigned int index[3];
};

union FLOATSIGN {
    union {
        float f;
        int i;
    };
};

class ZeroSphere : public ZeroMatrix {
public:
    typedef int (ZeroSphere::*CachedVisibilityTest)(const ZeroMatrix &, const ZeroPlane *) const;

    ZeroSphere(CLoadData *data);
    ZeroSphere(const ZeroSphere &sphere);
    ZeroSphere(const ZeroQuaternion &rotation, const ZeroVector3 &position, const ZeroVector4 &sizeArg);
    ZeroSphere(const ZeroMatrix &matrix, const ZeroVector4 &sizeArg);
    ZeroSphere();
    ZeroSphere &operator=(const ZeroMatrix &m);
    void GetExtents(ZeroVector3 &, ZeroVector3 &) const;
    void SetDimensions(const float *vertexArray, int strideInBytes, const int *indexArray, int indexCount,
            const ZeroMatrix *basis);
    void SetDimensions(const float *vertexArray, int strideInBytes, int vertexCount, const ZeroMatrix *basis);
    void SetDimensions(const float *vertexArray, int strideInBytes, ZeroFace *const faceArray, int faceCount,
            const ZeroMatrix *basis);
    void SetDimensions(float, float, float);
    void SetDimensionsFromTriStrips(const float *vertexArray, int strideInBytes, const unsigned short *faceArray,
            int faceCount, const ZeroMatrix *basis);
    void Scale(float, float, float);
    float RayBoxHit(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &unnormalizeNormal) const;
    float RaySphereHit(const ZeroVector3 &p0Arg, const ZeroVector3 &p1Arg, ZeroVector3 &unnormalizeNormal) const;
    bool RayBoxTest(const ZeroVector3 &p0, const ZeroVector3 &p1) const;
    bool RaySphereTest(const ZeroVector3 &p0, const ZeroVector3 &p1) const;
    int VisibilityTestLow(const ZeroCamera *camera, const ZeroMatrix &view) const;
    int VisibilityTest(const ZeroCamera *camera, const ZeroMatrix &world) const;
    int VisibilityTest(const ZeroCamera *camera) const;
    int FrontTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const;
    int RearTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const;
    int LeftTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const;
    int RightTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const;
    int TopTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const;
    int BottomTest(const ZeroMatrix &matrix, const ZeroPlane *plane) const;
    ZeroSphere &operator=(const ZeroSphere &) = default;

    ZeroVector4 size;
    ZeroVector3 offset;
    unsigned int _dwLastCullPlane;
    static int (ZeroSphere::*PlaneTestArray[6])(const ZeroMatrix &, const ZeroPlane *) const;
};

const ZeroSphere &GetIdentitySphere();

}  // namespace fswth
