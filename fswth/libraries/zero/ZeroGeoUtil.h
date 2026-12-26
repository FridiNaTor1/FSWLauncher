#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace GeoUtil {

int cmp_vertex_x(const void *elem1, const void *elem2);
int cmp_vertex_y(const void *elem1, const void *elem2);
int cmp_vertex_z(const void *elem1, const void *elem2);
int SortVertices(float *const vertexList, const int vertexStride, const int vertexCount,
        unsigned int *const indexList, const int looseCount, const float tolerance, float *const blackList,
        const int blackStride, const int blackCount);

}  // namespace GeoUtil

int VertexListToIndexList(float *const vertexList, const int strideInBytes, const int vertexCount,
        unsigned int *const indexList, const int looseInBytes, const float tolerance, float *const blackList,
        const int blackStride, const int blackCount);
int VertexListToIndexListEx(ZeroVector3 *pVertices, const ZeroVector3 *pNormals, unsigned int *pIndexes,
        unsigned int nVertices, float fTolerance, float fMinDot);
int TriangleStripToTriangleList(int indexCount, const unsigned short *indexStripArray,
        unsigned short *indexTriangleArrayOut);

}  // namespace fswth
