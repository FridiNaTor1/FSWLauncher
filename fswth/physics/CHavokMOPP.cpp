#include "fswth/physics/CHavokMOPP.h"

#include "fswth/effects/CDecalManager.h"
#include "fswth/libraries/physics/Shapes.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/SceneManager.h"

namespace fswth {

CHavokMopp::CHavokMopp() {
    _pShape = nullptr;
    _nTriangles = 0;
    _pTriangleIndices = nullptr;
    _nVertices = 0;
    _pVertices = nullptr;
    _bReferencesResolved = true;
    _pUnresolvedReferences = nullptr;
    _pReferences = nullptr;
    _nReferences = 0;
}

CHavokMopp::~CHavokMopp() {
    if (_pShape)
        _pShape->removeReference();
    delete[] _pReferences;
}

void CHavokMopp::Init(hkMoppCode *pCode, uint32_t nTriangles, const unsigned short *pTriangleIndices,
        unsigned short nVertices, const ZeroVector3 *pVertices, unsigned short nReferences, CRC *pReferences,
        const import::TriangleTree *pTree) {
    hkMeshShape *pMesh = new hkMeshShape(0.01f);
    pMesh->addSubpart({pVertices, nVertices, pTriangleIndices, static_cast<int>(nTriangles)});
    hkMoppBvTreeShape *pShape = new hkMoppBvTreeShape(pMesh, hkMoppBvTreeShape::LEVEL_REACH, pCode, pTree);
    pMesh->removeReference();
    Init(pShape, nTriangles, pTriangleIndices, nVertices, pVertices, nReferences, pReferences);
    pShape->removeReference();
}

void CHavokMopp::Init(hkMoppBvTreeShape *pShape, uint32_t nTriangles, const unsigned short *pTriangleIndices,
        unsigned short nVertices, const ZeroVector3 *pVertices, unsigned short nReferences, CRC *pReferences) {
    _nTriangles = nTriangles;
    _pTriangleIndices = pTriangleIndices;
    _nVertices = nVertices;
    _pVertices = pVertices;
    _nReferences = nReferences;
    _bReferencesResolved = false;
    _pUnresolvedReferences = pReferences;
    _pShape = pShape;
    pShape->addReference();
}

// The original writes the objects over their names in the pak
void CHavokMopp::ResolveReference() {
    if (_bReferencesResolved || !_pUnresolvedReferences)
        return;
    ZeroObject *pRoot = CSceneManager::Get()._pGraphRoot;
    if (!pRoot)
        return;
    _pReferences = new ZeroObject *[_nReferences];
    for (int i = 0; i < _nReferences; i++)
        _pReferences[i] = CSceneManager::FindByPadding1(_pUnresolvedReferences[i], pRoot);
    _bReferencesResolved = true;
}

HK_MATERIAL CHavokMopp::GetPolygonMaterial(const unsigned int &kKey) const {
    // A contact without a triangle counts as one with the first.
    const unsigned int key = kKey < _nTriangles ? kKey : 0;
    return _nTriangles ? static_cast<HK_MATERIAL>(_pTriangleIndices[key * 4 + 3] >> 12) : HK_MATERIAL_NONE;
}

ZeroObject *CHavokMopp::GetPolygonObject(const unsigned int &kKey) const {
    if (kKey >= _nTriangles || !_pReferences)
        return nullptr;
    const int iReference = _pTriangleIndices[kKey * 4 + 3] & 0xfff;
    return iReference < _nReferences ? _pReferences[iReference] : nullptr;
}

hkMoppBvTreeShape *CHavokMopp::GetShape() const {
    return _pShape;  // inlined
}

uint32_t CHavokMopp::GetTriangleCount() const {
    return _nTriangles;  // inlined
}

const unsigned short *CHavokMopp::GetIndices() const {
    return _pTriangleIndices;  // inlined
}

unsigned short CHavokMopp::GetVertexCount() const {
    return _nVertices;  // inlined
}

const ZeroVector3 *CHavokMopp::GetVertices() const {
    return _pVertices;  // inlined
}

}  // namespace fswth
