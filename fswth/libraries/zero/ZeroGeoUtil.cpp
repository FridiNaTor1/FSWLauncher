#include "fswth/libraries/zero/ZeroGeoUtil.h"

#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static float *vertexArray;
[[maybe_unused]] static int vertexStride;

int GeoUtil::cmp_vertex_x(const void *elem1, const void *elem2) {
    UNPORTED_RETURN("GeoUtil::cmp_vertex_x", int);  // no game code asks for rays through meshes
}

int GeoUtil::cmp_vertex_y(const void *elem1, const void *elem2) {
    UNPORTED_RETURN("GeoUtil::cmp_vertex_y", int);  // no game code asks for rays through meshes
}

int GeoUtil::cmp_vertex_z(const void *elem1, const void *elem2) {
    UNPORTED_RETURN("GeoUtil::cmp_vertex_z", int);  // no game code asks for rays through meshes
}

int GeoUtil::SortVertices(float *const vertexList, const int vertexStride, const int vertexCount,
        unsigned int *const indexList, const int looseCount, const float tolerance, float *const blackList,
        const int blackStride, const int blackCount) {
    UNPORTED_RETURN("GeoUtil::SortVertices", int);  // no caller in the original
}

int VertexListToIndexList(float *const vertexList, const int strideInBytes, const int vertexCount,
        unsigned int *const indexList, const int looseInBytes, const float tolerance, float *const blackList,
        const int blackStride, const int blackCount) {
    UNPORTED_RETURN("VertexListToIndexList", int);  // no caller in the original
}

int VertexListToIndexListEx(ZeroVector3 *pVertices, const ZeroVector3 *pNormals, unsigned int *pIndexes,
        unsigned int nVertices, float fTolerance, float fMinDot) {
    UNPORTED_RETURN("VertexListToIndexListEx", int);  // no caller in the original
}

int TriangleStripToTriangleList(int indexCount, const unsigned short *indexStripArray,
        unsigned short *indexTriangleArrayOut) {
    UNPORTED_RETURN("TriangleStripToTriangleList", int);  // no caller in the original
}

}  // namespace fswth
