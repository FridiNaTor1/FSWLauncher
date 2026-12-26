#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class ZeroPolySoup : public ZeroUnknown {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    virtual void Create(const ZeroPolySoupBuilder &, void (*)(const int, const int)) = 0;
    virtual ~ZeroPolySoup();
    ZeroPolySoup(const ZeroPolySoup &) = default;
    ZeroPolySoup();
    virtual bool Load(ZeroFile &) = 0;
    virtual void Save(ZeroFile &) const = 0;
    virtual void DebugSave(ZeroFile &) const = 0;
    virtual unsigned int GetPolygonId(const int *polyIndex);
    virtual void ForAllSectors(const ZeroVector3 &, const ZeroVector3 &, ZeroIntersectStatus (*)(void *,
            const int *, int, const float *, int, IntersectionPolygon *), void *) const = 0;
    virtual void ForAllSectorsRayHit(const ZeroVector3 &, const ZeroVector3 &, ZeroIntersectStatus (*)(void *,
            const int *, int, const float *, int, IntersectionPolygon *), void *, IntersectionPolygon *) const = 0;
    virtual float RayHit(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &normal,
            IntersectionPolygon *pTestPoly) const;
    virtual float RayTest(const ZeroVector3 &p0, const ZeroVector3 &p1, IntersectionPolygon *pTestPoly) const;
    ZeroPolySoup &operator=(const ZeroPolySoup &) = default;

    static const ZeroRttiInfo rtti;
};

struct ZeroPolySoupRayHit {
    ZeroPolySoupRayHit(const ZeroVector3 &, const ZeroVector3 &);
    static ZeroIntersectStatus RayHit(void *context, const int *indexArray, int indexCount, const float *polygon,
            int strideInBytes, IntersectionPolygon *pTestPoly);
    static ZeroIntersectStatus RayTest(void *context, const int *indexArray, int indexCount, const float *polygon,
            int strideInBytes, IntersectionPolygon *pTestPoly);

    ZeroVector3 p0;
    ZeroVector3 p1;
    ZeroVector3 normal;
    float t;
};

class ZeroPolySoupBuilder {
public:
    typedef ZeroDynArrayBig<ZeroVector3,512> VertexArray;
    typedef ZeroDynArrayBig<int,512> IndexArray;

    ZeroPolySoupBuilder();
    void Begin();
    void End();
    void AddMesh(const float *vertex, int vertexCount, int strideInBytes, const float *blackList, int blackCount,
            int blackStride, int faceCount, const int *faceIndexCount, const int *faceID, const int *faceIndices,
            const ZeroMatrix &worldMatrix);

    ZeroDynArrayBig<int,512> m_faceArray;
    ZeroDynArrayBig<int,512> m_indexArray;
    ZeroDynArrayBig<ZeroVector3,512> m_vertexArray;
    ZeroDynArrayBig<ZeroVector3,512> m_blackArray;
};

}  // namespace fswth
