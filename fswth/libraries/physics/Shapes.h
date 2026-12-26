#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "fswth/libraries/physics/Math.h"
#include "fswth/libraries/physics/PairRay.h"
#include "fswth/libraries/physics/WideTree.h"

namespace fswth {
namespace import {
struct TriangleTree;
}

// Counted objects start with one reference, which their creator owns.
class hkReferencedObject {
public:
    hkReferencedObject() : m_serial(s_nextSerial++) {}
    hkReferencedObject(const hkReferencedObject &) : hkReferencedObject() {}
    hkReferencedObject &operator=(const hkReferencedObject &) { return *this; }
    virtual ~hkReferencedObject() {}
    void addReference() const { m_referenceCount++; }
    void removeReference() const {
        if (--m_referenceCount == 0)
            delete this;
    }

    mutable int m_referenceCount = 1;
    const uint64_t m_serial;  // an order that is the same on every machine, unlike the address

protected:
    struct Passing {};  // made for one question only: nobody asks for its order, and two cores make them at once
    explicit hkReferencedObject(Passing) : m_serial(0) {}

private:
    static inline uint64_t s_nextSerial = 0;
};

enum hkShapeType : int {  // the original library's numbers where the game tests them
    HK_SHAPE_SPHERE = 4, HK_SHAPE_TRIANGLE = 6, HK_SHAPE_BOX = 7, HK_SHAPE_CAPSULE = 8, HK_SHAPE_CONVEX_VERTICES = 9,
    HK_SHAPE_LIST = 12, HK_SHAPE_CONVEX_TRANSLATE = 14, HK_SHAPE_CONVEX_TRANSFORM = 15, HK_SHAPE_TRIANGLE_COLLECTION = 16,
    HK_SHAPE_MOPP = 24, HK_SHAPE_TRANSFORM = 25, HK_SHAPE_PLANE = 26,
};

constexpr unsigned int HK_INVALID_SHAPE_KEY = 0xffffffff;
constexpr float hkConvexShapeDefaultRadius = 0.05f;

struct hkShapeRayCastInput {
    hkVector4 m_from, m_to;
    uint32_t m_filterInfo = 0;
    const hkGroupFilter *m_rayShapeCollectionFilter = nullptr;
    bool m_bAnyHit = false;  // the first hit found will do, it needn't be the nearest
    bool m_bLongWay = false;
};

struct hkShapeRayCastOutput {
    hkVector4 m_normal;
    unsigned int m_shapeKey = HK_INVALID_SHAPE_KEY;
    float m_hitFraction = 1.0f;
};

// A shape at a place, and the body or collection it is a part of
class hkCdBody {
public:
    hkCdBody() = default;
    hkCdBody(const hkShape *pShape, const hkTransform *pMotion, const hkCdBody *pParent = nullptr,
            unsigned int key = HK_INVALID_SHAPE_KEY)
        : m_shape(pShape), m_shapeKey(key), m_motion(pMotion), m_parent(pParent) {}
    const hkCollidable *getRootCollidable() const;

    const hkShape *m_shape = nullptr;
    unsigned int m_shapeKey = HK_INVALID_SHAPE_KEY;
    const hkTransform *m_motion = nullptr;
    const hkCdBody *m_parent = nullptr;
};

class hkRayHitCollector {
public:
    virtual ~hkRayHitCollector() {}
    virtual void addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output) = 0;

    float m_earlyOutHitFraction = 1.0f;
};

struct hkMassProperties {
    float m_volume = 0, m_mass = 0;
    hkVector4 m_centerOfMass;
    hkMatrix3 m_inertiaTensor;
};

class hkConvexShape;
class hkFours;

// The corners, faces and edges of a convex shape without its radius; no faces: a point or a segment
struct hkPolytope {
    struct Face {
        hkVector4 plane;  // n * p + w = 0, the normal to the outside
        int first, count;  // of loop, counter-clockwise
    };
    const hkVector4 *verts = nullptr;
    int nVerts = 0;
    const Face *faces = nullptr;
    int nFaces = 0;
    const uint16_t *loop = nullptr;
    const hkVector4 *edges = nullptr;  // directions
    int nEdges = 0;
    struct Seam {
        uint16_t vertex[2], face[2];
    };
    const Seam *seams = nullptr;  // every edge with the two faces it joins; none for a flat outline
    int nSeams = 0;
    float radius = 0;
    bool box = false;  // its corners count the signs: bit 0, 1, 2 set where x, y, z are negative
    const hkFours *fours = nullptr;  // the corners once more, if somebody has made them for many searches
    const hkConvexShape *shape = nullptr;  // of corners alone: who has the rest
};

class hkConvexShape;
class hkMoppBvTreeShape;

// The convex parts of a shape near a place
class hkLeafVisitor {
public:
    virtual ~hkLeafVisitor() {}
    virtual bool wants(const hkCdBody &collection, uint32_t childFilterInfo) { return true; }
    virtual bool mesh(const hkMoppBvTreeShape &shape, const hkCdBody &body) { return false; }  // true: not its triangles
    virtual void leaf(const hkConvexShape &shape, const hkCdBody &body) = 0;
};

class hkShape : public hkReferencedObject {
public:
    hkShape() = default;
    virtual int getType() const = 0;
    virtual void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const = 0;
    // Both ends in the shape's space; hits only before output.m_hitFraction. No hit from inside a solid.
    virtual bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const = 0;
    virtual void castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
            hkRayHitCollector &collector) const;
    virtual void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const = 0;
    virtual void addMassProperties(const hkTransform &t, hkMassProperties &sum) const {}

    uint32_t m_userData = 0;

protected:
    explicit hkShape(Passing p) : hkReferencedObject(p) {}
};

class hkConvexShape : public hkShape {
public:
    explicit hkConvexShape(float radius) : m_radius(radius) {}
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const override;
    virtual hkPolytope getPolytope() const = 0;

    float m_radius;

protected:
    hkConvexShape(float radius, Passing p) : hkShape(p), m_radius(radius) {}
};

class hkSphereShape : public hkConvexShape {
public:
    explicit hkSphereShape(float radius) : hkConvexShape(radius) {}
    int getType() const override { return HK_SHAPE_SPHERE; }
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    hkPolytope getPolytope() const override;
    void addMassProperties(const hkTransform &t, hkMassProperties &sum) const override;
};

class hkCapsuleShape : public hkConvexShape {
public:
    hkCapsuleShape(const hkVector4 &a, const hkVector4 &b, float radius) : hkConvexShape(radius), m_vertices{a, b} {}
    int getType() const override { return HK_SHAPE_CAPSULE; }
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    hkPolytope getPolytope() const override;
    void addMassProperties(const hkTransform &t, hkMassProperties &sum) const override;

    hkVector4 m_vertices[2];
};

// Corners and faces kept with the shape
class hkPolytopeShape : public hkConvexShape {
public:
    using hkConvexShape::hkConvexShape;
    hkPolytope getPolytope() const override;
    void addMassProperties(const hkTransform &t, hkMassProperties &sum) const override;

    std::vector<hkVector4> m_vertices;
    std::vector<hkPolytope::Face> m_faces;
    std::vector<uint16_t> m_loop;
    std::vector<hkVector4> m_edges;
    std::vector<hkPolytope::Seam> m_seams;

protected:
    bool m_isBox = false;
    void buildSeams();
    // The convex hull of the corners
    void buildFaces();
    void buildFlatFaces();
};

class hkBoxShape : public hkPolytopeShape {
public:
    hkBoxShape(const hkVector4 &halfExtents, float radius = hkConvexShapeDefaultRadius);
    int getType() const override { return HK_SHAPE_BOX; }
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;

    hkVector4 m_halfExtents;
};

class hkConvexVerticesShape : public hkPolytopeShape {
public:
    hkConvexVerticesShape(const ZeroVector3 *pVertices, int nVertices, const std::vector<hkVector4> &planes,
            float radius = hkConvexShapeDefaultRadius);
    int getType() const override { return HK_SHAPE_CONVEX_VERTICES; }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;

    std::vector<hkVector4> m_planeEquations;
    hkAabb m_box;  // of the corners
};

class hkTriangleShape : public hkConvexShape {
public:
    hkTriangleShape(const hkVector4 &a, const hkVector4 &b, const hkVector4 &c, float radius);
    int getType() const override { return HK_SHAPE_TRIANGLE; }
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    hkPolytope getPolytope() const override;
    hkPolytope getCorners() const;  // the corners alone, for a search: of its many triangles only few need the rest

    hkVector4 m_vertices[3];

private:
    mutable hkVector4 m_edges[3];  // these when somebody asks
    mutable hkPolytope::Face m_faces[2];
};

// A convex shape at another place in its body: a part of the shape, not a body of its own
class hkConvexTransformShape : public hkPolytopeShape {
public:
    hkConvexTransformShape(const hkConvexShape *pChild, const hkTransform &t);
    ~hkConvexTransformShape() override;
    int getType() const override { return HK_SHAPE_CONVEX_TRANSFORM; }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;

    const hkConvexShape *m_childShape;
    hkTransform m_transform;
};

class hkConvexTranslateShape : public hkConvexTransformShape {
public:
    hkConvexTranslateShape(const hkConvexShape *pChild, const hkVector4 &translation)
        : hkConvexTransformShape(pChild, hkTransform(hkRotation(), translation)) {}
    int getType() const override { return HK_SHAPE_CONVEX_TRANSLATE; }
};

class hkTransformShape : public hkShape {
public:
    hkTransformShape(const hkShape *pChild, const hkTransform &t);
    ~hkTransformShape() override;
    int getType() const override { return HK_SHAPE_TRANSFORM; }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    void castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
            hkRayHitCollector &collector) const override;
    void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const override;
    void addMassProperties(const hkTransform &t, hkMassProperties &sum) const override;

    const hkShape *m_childShape;
    hkTransform m_transform;
};

class hkListShape : public hkShape {
public:
    struct ChildInfo {
        const hkShape *m_shape;
        uint32_t m_collisionFilterInfo;
    };

    hkListShape(const hkShape *const *ppShapes, int nShapes);
    ~hkListShape() override;
    int getType() const override { return HK_SHAPE_LIST; }
    void setCollisionFilterInfo(unsigned int key, uint32_t filterInfo) { m_childInfo[key].m_collisionFilterInfo = filterInfo; }
    int getNumChildShapes() const { return static_cast<int>(m_childInfo.size()); }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    void castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
            hkRayHitCollector &collector) const override;
    void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const override;
    void addMassProperties(const hkTransform &t, hkMassProperties &sum) const override;

    std::vector<ChildInfo> m_childInfo;
};

// Half space
class hkPlaneShape : public hkShape {
public:
    hkPlaneShape(const hkVector4 &plane, const hkAabb &aabb) : m_plane(plane), m_aabb(aabb) {}
    int getType() const override { return HK_SHAPE_PLANE; }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const override {}

    hkVector4 m_plane;
    hkAabb m_aabb;
};

// Triangles of 8 bytes: three corners and a word for the game. Only a view; the owner keeps the data.
class hkMeshShape : public hkShape {
public:
    struct Subpart {
        const ZeroVector3 *m_vertexBase = nullptr;
        int m_numVertices = 0;
        const unsigned short *m_indexBase = nullptr;
        int m_numTriangles = 0;
    };

    explicit hkMeshShape(float radius) : m_radius(radius) {}
    int getType() const override { return HK_SHAPE_TRIANGLE_COLLECTION; }
    void addSubpart(const Subpart &part) { m_part = part; }
    hkTriangleShape getTriangle(unsigned int key) const;
    unsigned short getTriangleInfo(unsigned int key) const { return m_part.m_indexBase[key * 4 + 3]; }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const override;

    Subpart m_part;
    float m_radius;
};

// The tree the level's file has for a mesh: byte code that parts the triangles by planes in 45 degree steps. It finds a few
// more triangles than touch a box, and which ones decides from when on they are watched
class hkMoppCode : public hkReferencedObject {
public:
    // {offset, scale, size, code}. nullptr: damaged. pUsed: how many bytes it took
    static hkMoppCode *read(const char *pData, size_t size, size_t *pUsed = nullptr);
    void queryAabb(const hkAabb &aabb, std::vector<unsigned int> &hits) const;  // in the order of the tree

    hkVector4 m_offset;
    float m_scale = 0;
    std::vector<unsigned char> m_data;
};

// A mesh with a tree of boxes of ours. Every copy of the game gets it, as the PS2's trees are not the others' and which
// triangles are near must be the same for everybody. The file's own tree (pCode) can take its place for what is near, to
// compare with the original
class hkMoppBvTreeShape : public hkShape {
public:
    // How far around a triangle's box the files' trees find it for certain: the levels' and the props'
    static constexpr float LEVEL_REACH = 0.01f, PROP_REACH = 0.05f;
    // `pReady`: the mesh's tree, if somebody has built it
    explicit hkMoppBvTreeShape(const hkMeshShape *pMesh, float reach, const hkMoppCode *pCode = nullptr,
            const import::TriangleTree *pReady = nullptr);
    ~hkMoppBvTreeShape() override;
    int getType() const override { return HK_SHAPE_MOPP; }
    const hkMeshShape *getMesh() const { return m_child; }
    void getAabb(const hkTransform &t, float tolerance, hkAabb &out) const override;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const override;
    void castRayWithCollector(const hkShapeRayCastInput &input, const hkCdBody &body,
            hkRayHitCollector &collector) const override;
    bool meets(const hkShapeRayCastInput &input, unsigned int key) const;  // this triangle; then castRay() finds something too
    void forEachLeaf(const hkCdBody &body, const hkAabb &region, hkLeafVisitor &visitor) const override;
    // Triangles with an area whose box is no further from the box than the reach, in the order of their numbers.
    // With the file's tree what that finds
    void queryAabb(const hkAabb &aabb, std::vector<unsigned int> &hits) const;
    void queryObb(const hkTransform &obbToMopp, const hkVector4 &halfExtent, float radius,
            std::vector<unsigned int> &hits) const;

    using Node = hkPairNode;  // a leaf's things are m_order's
    const hkMeshShape *m_child;
    const hkMoppCode *m_code;
    float m_reach;
    std::vector<Node> m_nodes;
    hkAabb m_box;  // of all triangles, exact
    std::vector<unsigned int> m_order;
    bool m_bPairs = hkPairRay::kThere;  // its boxes are fit for it
    hkWideTree m_wide;                  // the same tree for rays, unless there is little of it

private:
    bool castRay(const hkBoxRay &ray, const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const;
    int castRayWide(const hkBoxRay &ray, const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) const;
};

namespace hkInertiaTensorComputer {
void computeBoxVolumeMassProperties(const hkVector4 &halfExtents, float mass, hkMassProperties &out);
void computeSphereVolumeMassProperties(float radius, float mass, hkMassProperties &out);
// Zero volume (a mesh): out stays as it is
void computeShapeVolumeMassProperties(const hkShape *pShape, float mass, hkMassProperties &out);
}  // namespace hkInertiaTensorComputer

}  // namespace fswth
