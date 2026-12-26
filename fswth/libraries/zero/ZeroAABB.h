#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroPolySoups.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum ZeroIntersectStatus : int {
    stopSearch, continueSearch,
};

struct IntersectionPolygon {
    int aIndices[64];
    int indexCount;
    const float *pVertices;
    int strideInBytes;
};

class LodPolySoup : public ZeroPolySoup {
public:
    LodPolySoup(const LodPolySoup &) = default;
    LodPolySoup();
    virtual void Create(const ZeroPolySoupBuilder &, void (*)(const int, const int)) override;
    virtual bool Load(ZeroFile &) override;
    virtual void Save(ZeroFile &) const override;
    virtual void DebugSave(ZeroFile &) const override;
    virtual void ForAllSectors(const ZeroVector3 &, const ZeroVector3 &, ZeroIntersectStatus (*)(void *,
            const int *, int, const float *, int, IntersectionPolygon *), void *) const override;
    virtual void ForAllSectorsRayHit(const ZeroVector3 &, const ZeroVector3 &, ZeroIntersectStatus (*)(void *,
            const int *, int, const float *, int, IntersectionPolygon *), void *,
            IntersectionPolygon *) const override;
    virtual ~LodPolySoup() = default;
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    LodPolySoup &operator=(const LodPolySoup &) = default;

    LodPolygon *_paLodPolygons;
    int _nLodPolygons;
    static const ZeroRttiInfo rtti;
};

class LodPolygon {
public:
    LodPolygon();

    int _nVertices;
    ZeroVector3 *_paVertices;
};

class ZeroAABBBox {
public:
    bool BoxIntersect(const ZeroVector3 &, const ZeroVector3 &) const;
    bool RayIntersect(const ZeroVector3 &q0, const ZeroVector3 &q1) const;

    ZeroVector3 m_min;
    ZeroVector3 m_max;
};

class ZeroAABB : public ZeroPolySoup {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    virtual ~ZeroAABB();
    ZeroAABB(const ZeroAABB &) = default;
    ZeroAABB();
    int GetIndexCount() const;
    int *GetIndexPool() const;
    virtual void Create(const ZeroPolySoupBuilder &builder, void (*meterFunc)(const int, const int)) override;
    virtual bool Load(ZeroFile &file) override;
    virtual void Save(ZeroFile &file) const override;
    virtual void DebugSave(ZeroFile &file) const override;
    virtual unsigned int GetPolygonId(const int *polyIndex) override;
    bool IntersectionPolyInOtherDamageLevels(IntersectionPolygon *pPoly, int currentDamageLevel);
    virtual void ForAllSectors(const ZeroVector3 &min, const ZeroVector3 &max,
            ZeroIntersectStatus (*callback)(void *, const int *, int, const float *, int, IntersectionPolygon *),
            void *context) const override;
    virtual void ForAllSectorsRayHit(const ZeroVector3 &p0, const ZeroVector3 &p1,
            ZeroIntersectStatus (*callback)(void *, const int *, int, const float *, int, IntersectionPolygon *),
            void *context, IntersectionPolygon *pTestPoly) const override;
    ZeroAABB &operator=(const ZeroAABB &) = default;

    int m_indexCount;
    int m_vertexCount;
    int *m_indices;
    void *m_aabb;
    ZeroVector3 *m_localVertex;
    int _nowLightingDamageState;
    LodPolySoup *_paDamagePolySoups[16];
    int _nDamageLevels;
    static const ZeroRttiInfo rtti;
};

class ZeroAABBBuilderBox : public ZeroAABBBox {
public:
    void CalcExtends(int indexCount, const int *indexArray, const ZeroVector3 *points);

    int m_poygonIndex;
    int m_indexCount;
};

class ZeroAABBTree : public ZeroAABBBox {
public:
    class TreeNode {
    public:
        void SetLeafNode(unsigned int, unsigned int);
        bool IsLeafNode() const;
        unsigned int GetIndexCount() const;
        unsigned int GetFaceIndices() const;
        void SetNodePointer(ZeroAABBTree *);
        ZeroAABBTree *GetNodePointer() const;

        unsigned int index;
    };

    int CalcNodeCount() const;
    void CalcNodeCount(int &count) const;
    void CalcBoxFromBoxArray(ZeroAABBBuilderBox *boxArray, int boxCount);
    int CalcCost(const ZeroAABBBuilderBox *boxArray, int boxCount, int axis, float value) const;
    int SpliteBoxArray(ZeroAABBBuilderBox *boxArray, int boxCount);
    void ShufleVertexAndIndices(ZeroAABBTree::TreeNode, int *, int &, const ZeroVector3 *, void (*)(const int,
            const int)) const;
    void SortVertexArray(int indexCount, int vertexCount, void (*meterFunc)(const int, const int)) const;
    void SortVertexArray(int *indexmap, int &indx, const ZeroVector3 *input, void (*meterFunc)(const int,
            const int)) const;
    void RemapIndex(const int *indexMap) const;
    void RemapIndex(ZeroAABBTree::TreeNode, const int *) const;
    void Build(ZeroAABBBuilderBox *boxArray, int boxCount, ZeroAABBTree *&allocator, void (*meterFunc)(const int,
            const int));
    void SetVertexIndexArray(int *, ZeroVector3 *);
    void ForAllSectors(const ZeroVector3 &min, const ZeroVector3 &max, ZeroIntersectStatus (*callback)(void *,
            const int *, int, const float *, int, IntersectionPolygon *), void *context) const;
    void ForAllSectorsRayHit(const ZeroVector3 &l0, const ZeroVector3 &l1, ZeroIntersectStatus (*callback)(void *,
            const int *, int, const float *, int, IntersectionPolygon *), void *context,
            IntersectionPolygon *pTestPoly) const;
    void Save(ZeroFile &, const ZeroAABBTree *) const;
    void Load(ZeroFile &file, ZeroAABBTree *root);
    void DebugPrint(ZeroFile &file, const ZeroAABBTree *root) const;

    ZeroAABBTree::TreeNode m_back;
    ZeroAABBTree::TreeNode m_front;
    static int *m_indexArray;
    static ZeroVector3 *m_vertexArray;
};

extern ZeroVector3 *pPolyVert0;

}  // namespace fswth
