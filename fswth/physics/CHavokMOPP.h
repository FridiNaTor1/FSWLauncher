#pragma once
#include "fswth/fwd.h"

namespace fswth {
namespace import {
struct TriangleTree;
}

class CHavokMopp {
public:
    CHavokMopp();
    ~CHavokMopp();
    void Init(hkMoppBvTreeShape *pShape, uint32_t nTriangles, const unsigned short *pTriangleIndices,
            unsigned short nVertices, const ZeroVector3 *pVertices, unsigned short nReferences, CRC *pReferences);
    void Init(hkMoppCode *pCode, uint32_t nTriangles, const unsigned short *pTriangleIndices,
            unsigned short nVertices, const ZeroVector3 *pVertices, unsigned short nReferences, CRC *pReferences,
            const import::TriangleTree *pTree = nullptr);
    void ResolveReference();
    hkMoppBvTreeShape *GetShape() const;
    uint32_t GetTriangleCount() const;
    const unsigned short *GetIndices() const;
    unsigned short GetVertexCount() const;
    const ZeroVector3 *GetVertices() const;
    HK_MATERIAL GetPolygonMaterial(const unsigned int &kKey) const;
    ZeroObject *GetPolygonObject(const unsigned int &kKey) const;

    hkMoppBvTreeShape *_pShape;
    uint32_t _nTriangles;
    const unsigned short *_pTriangleIndices;
    unsigned short _nVertices;
    const ZeroVector3 *_pVertices;
    bool _bReferencesResolved;
    unsigned short _nReferences;
    ZeroObject **_pReferences;  // was in one place with the names
    const CRC *_pUnresolvedReferences;
};

}  // namespace fswth
