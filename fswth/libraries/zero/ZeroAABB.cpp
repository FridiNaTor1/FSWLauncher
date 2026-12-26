#include "fswth/libraries/zero/ZeroAABB.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/unported.h"

namespace fswth {

const ZeroRttiInfo LodPolySoup::rtti("LodPolySoup");
[[maybe_unused]] static int fakeIndices[32] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
        20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
ZeroVector3 *pPolyVert0;
ZeroVector3 *ZeroAABBTree::m_vertexArray;
int *ZeroAABBTree::m_indexArray;
const ZeroRttiInfo ZeroAABB::rtti("ZeroAABB");

bool ZeroAABBBox::RayIntersect(const ZeroVector3 &q0, const ZeroVector3 &q1) const {
    UNPORTED_RETURN("ZeroAABBBox::RayIntersect", bool);  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBBuilderBox::CalcExtends(int indexCount, const int *indexArray, const ZeroVector3 *points) {
    UNPORTED("ZeroAABBBuilderBox::CalcExtends");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::CalcNodeCount(int &count) const {
    UNPORTED("ZeroAABBTree::CalcNodeCount");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::CalcBoxFromBoxArray(ZeroAABBBuilderBox *boxArray, int boxCount) {
    UNPORTED("ZeroAABBTree::CalcBoxFromBoxArray");  // only the rays through meshes use the tree, and no game code asks for them
}

int ZeroAABBTree::CalcCost(const ZeroAABBBuilderBox *boxArray, int boxCount, int axis, float value) const {
    UNPORTED_RETURN("ZeroAABBTree::CalcCost", int);  // only the rays through meshes use the tree, and no game code asks for them
}

int ZeroAABBTree::SpliteBoxArray(ZeroAABBBuilderBox *boxArray, int boxCount) {
    UNPORTED_RETURN("ZeroAABBTree::SpliteBoxArray", int);  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::ShufleVertexAndIndices(ZeroAABBTree::TreeNode, int *, int &, const ZeroVector3 *,
        void (*)(const int, const int)) const {
    UNPORTED("ZeroAABBTree::ShufleVertexAndIndices");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::SortVertexArray(int *indexmap, int &indx, const ZeroVector3 *input, void (*meterFunc)(const int,
        const int)) const {
    UNPORTED("ZeroAABBTree::SortVertexArray");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::RemapIndex(ZeroAABBTree::TreeNode, const int *) const {
    UNPORTED("ZeroAABBTree::RemapIndex");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::RemapIndex(const int *indexMap) const {
    UNPORTED("ZeroAABBTree::RemapIndex");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::Build(ZeroAABBBuilderBox *boxArray, int boxCount, ZeroAABBTree *&allocator,
        void (*meterFunc)(const int, const int)) {
    UNPORTED("ZeroAABBTree::Build");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::SortVertexArray(int indexCount, int vertexCount, void (*meterFunc)(const int, const int)) const {
    UNPORTED("ZeroAABBTree::SortVertexArray");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::ForAllSectors(const ZeroVector3 &min, const ZeroVector3 &max,
        ZeroIntersectStatus (*callback)(void *, const int *, int, const float *, int, IntersectionPolygon *),
        void *context) const {
    UNPORTED("ZeroAABBTree::ForAllSectors");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::ForAllSectorsRayHit(const ZeroVector3 &l0, const ZeroVector3 &l1,
        ZeroIntersectStatus (*callback)(void *, const int *, int, const float *, int, IntersectionPolygon *),
        void *context, IntersectionPolygon *pTestPoly) const {
    UNPORTED("ZeroAABBTree::ForAllSectorsRayHit");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::Load(ZeroFile &file, ZeroAABBTree *root) {
    UNPORTED("ZeroAABBTree::Load");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABBTree::DebugPrint(ZeroFile &file, const ZeroAABBTree *root) const {
    UNPORTED("ZeroAABBTree::DebugPrint");  // only the rays through meshes use the tree, and no game code asks for them
}

ZeroAABB::ZeroAABB() {
    UNPORTED("ZeroAABB::ZeroAABB");  // no caller in the original
}

ZeroAABB::~ZeroAABB() {
    UNPORTED("ZeroAABB::~ZeroAABB");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABB::Create(const ZeroPolySoupBuilder &builder, void (*meterFunc)(const int, const int)) {
    UNPORTED("ZeroAABB::Create");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABB::DebugSave(ZeroFile &file) const {
    UNPORTED("ZeroAABB::DebugSave");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABB::Save(ZeroFile &file) const {}

bool ZeroAABB::Load(ZeroFile &file) {
    UNPORTED_RETURN("ZeroAABB::Load", bool);  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABB::ForAllSectors(const ZeroVector3 &min, const ZeroVector3 &max, ZeroIntersectStatus (*callback)(void *,
        const int *, int, const float *, int, IntersectionPolygon *), void *context) const {
    UNPORTED("ZeroAABB::ForAllSectors");  // only the rays through meshes use the tree, and no game code asks for them
}

void ZeroAABB::ForAllSectorsRayHit(const ZeroVector3 &p0, const ZeroVector3 &p1,
        ZeroIntersectStatus (*callback)(void *, const int *, int, const float *, int, IntersectionPolygon *),
        void *context, IntersectionPolygon *pTestPoly) const {
    UNPORTED("ZeroAABB::ForAllSectorsRayHit");  // only the rays through meshes use the tree, and no game code asks for them
}

bool ZeroAABB::IntersectionPolyInOtherDamageLevels(IntersectionPolygon *pPoly, int currentDamageLevel) {
    UNPORTED_RETURN("ZeroAABB::IntersectionPolyInOtherDamageLevels", bool);  // no caller in the original
}

CRC ZeroAABB::GetRttiTypeID() {
    UNPORTED_RETURN("ZeroAABB::GetRttiTypeID", CRC);  // inlined
}

int ZeroAABB::GetIndexCount() const {
    return m_indexCount;  // inlined
}

int *ZeroAABB::GetIndexPool() const {
    UNPORTED_RETURN("ZeroAABB::GetIndexPool", int *);  // inlined
}

int ZeroAABBTree::CalcNodeCount() const {
    UNPORTED_RETURN("ZeroAABBTree::CalcNodeCount", int);  // inlined
}

void ZeroAABBTree::SetVertexIndexArray(int *, ZeroVector3 *) {
    UNPORTED("ZeroAABBTree::SetVertexIndexArray");  // inlined
}

void ZeroAABBTree::Save(ZeroFile &, const ZeroAABBTree *) const {
    UNPORTED("ZeroAABBTree::Save");  // inlined
}

void ZeroAABBTree::TreeNode::SetLeafNode(unsigned int, unsigned int) {
    UNPORTED("ZeroAABBTree::TreeNode::SetLeafNode");  // inlined
}

bool ZeroAABBTree::TreeNode::IsLeafNode() const {
    UNPORTED_RETURN("ZeroAABBTree::TreeNode::IsLeafNode", bool);  // inlined
}

unsigned int ZeroAABBTree::TreeNode::GetIndexCount() const {
    UNPORTED_RETURN("ZeroAABBTree::TreeNode::GetIndexCount", unsigned int);  // inlined
}

unsigned int ZeroAABBTree::TreeNode::GetFaceIndices() const {
    UNPORTED_RETURN("ZeroAABBTree::TreeNode::GetFaceIndices", unsigned int);  // inlined
}

void ZeroAABBTree::TreeNode::SetNodePointer(ZeroAABBTree *) {
    UNPORTED("ZeroAABBTree::TreeNode::SetNodePointer");  // inlined
}

ZeroAABBTree *ZeroAABBTree::TreeNode::GetNodePointer() const {
    UNPORTED_RETURN("ZeroAABBTree::TreeNode::GetNodePointer", ZeroAABBTree *);  // inlined
}

bool ZeroAABBBox::BoxIntersect(const ZeroVector3 &, const ZeroVector3 &) const {
    UNPORTED_RETURN("ZeroAABBBox::BoxIntersect", bool);  // inlined
}

LodPolySoup::LodPolySoup() {
    UNPORTED("LodPolySoup::LodPolySoup");  // inlined
}

void LodPolySoup::Create(const ZeroPolySoupBuilder &, void (*)(const int, const int)) {
    UNPORTED("LodPolySoup::Create");  // inlined
}

bool LodPolySoup::Load(ZeroFile &) {
    UNPORTED_RETURN("LodPolySoup::Load", bool);  // inlined
}

void LodPolySoup::Save(ZeroFile &) const {
    UNPORTED("LodPolySoup::Save");  // inlined
}

void LodPolySoup::DebugSave(ZeroFile &) const {
    UNPORTED("LodPolySoup::DebugSave");  // inlined
}

void LodPolySoup::ForAllSectors(const ZeroVector3 &, const ZeroVector3 &, ZeroIntersectStatus (*)(void *,
        const int *, int, const float *, int, IntersectionPolygon *), void *) const {
    UNPORTED("LodPolySoup::ForAllSectors");  // inlined
}

void LodPolySoup::ForAllSectorsRayHit(const ZeroVector3 &, const ZeroVector3 &, ZeroIntersectStatus (*)(void *,
        const int *, int, const float *, int, IntersectionPolygon *), void *, IntersectionPolygon *) const {
    UNPORTED("LodPolySoup::ForAllSectorsRayHit");  // inlined
}

bool LodPolySoup::IsTypeID(CRC) const {
    UNPORTED_RETURN("LodPolySoup::IsTypeID", bool);  // inlined
}

CRC LodPolySoup::GetTypeID() const {
    UNPORTED_RETURN("LodPolySoup::GetTypeID", CRC);  // inlined
}

CRC LodPolySoup::GetRttiTypeID() {
    UNPORTED_RETURN("LodPolySoup::GetRttiTypeID", CRC);  // inlined
}

LodPolygon::LodPolygon() {
    UNPORTED("LodPolygon::LodPolygon");  // inlined
}

bool ZeroAABB::IsTypeID(CRC) const {
    UNPORTED_RETURN("ZeroAABB::IsTypeID", bool);  // only the rays through meshes use the tree, and no game code asks for them
}

CRC ZeroAABB::GetTypeID() const {
    UNPORTED_RETURN("ZeroAABB::GetTypeID", CRC);  // only the rays through meshes use the tree, and no game code asks for them
}

unsigned int ZeroAABB::GetPolygonId(const int *polyIndex) {
    UNPORTED_RETURN("ZeroAABB::GetPolygonId", unsigned int);  // only the rays through meshes use the tree, and no game code asks for them
}

}  // namespace fswth
