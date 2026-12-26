#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CDecalTexCoord {
public:
    CDecalTexCoord &operator=(const ZeroVector2 &);
    void FadeStep();

    short x;
    short y;
    static const int step;
};

class CDecalVertex {
public:
    ZeroVector3 _pos;
    CDecalTexCoord _texCoord;
};

class CDecal {
public:
    CDecal();
    bool IsUsed() const;
    void SetUnused();

    ZeroVector3 _pos;
    ZeroObject *_pParentObj;
    float _fMatrixSignature;
    unsigned short _numIndices;
    unsigned short _iFirstIndex;
    unsigned short _numVertices;
    unsigned short _iFirstVertex : 15;
    unsigned short _wasInMotion : 1;
    uint32_t _ID;
};

class CDecalBuffer {
public:
    CDecalBuffer(int numDecals, int numTriangles, int numVertices, float fStickOutDistance, int numOfFadingDecals);
    ~CDecalBuffer();
    void Update(float fDeltaTime);
    void PreRender();
    void Render(ZeroVertexRecord &rec, int &iIndexWrite, int &iVertexWrite);
    void Reset();
    void RemoveAll();
    uint32_t PutDecalTriangles(ZeroObject *pParent, const ZeroMatrix &kParentMatrix,
            const ZeroVector3 *pIndexedVertices, int numIndexedVertices, unsigned short *pIndices, int numIndices,
            const ZeroVector2 &texCoordA, const ZeroVector2 &texCoordB, const ZeroMatrix &boxOrientation,
            const ZeroVector3 &boxHalfExtents, const ZeroVector3 &collisionNormal);
    void MakeRoom(int numIndices, int numVertices);
    void RemoveDecal(uint32_t id);
    void RemoveDecal(int iDecal);
    bool IsGoodSpotForDecal(const ZeroVector3 &pos, float fRadius);
    void DebugRender(ZeroCamera *pCamera, const char *pGroupName);
    int GetIndexBufferSize() const;
    int GetNumberOfUsedDecals() const;
    int GetNumberOfUsedIndices() const;
    int GetNumberOfUsedVertices() const;
    void CopyIndicesToVertexBuffer(int iIndex, int numIndices, unsigned short offset, unsigned short *pDest);
    void CopyWorldVerticesToVertexBuffer(ZeroVertexRecord &, int, int);
    void CopyLocalVerticesToVertexBuffer(ZeroVertexRecord &rec, int iVertex, int numVertices,
            const ZeroMatrix &worldMat);
    void UpdateWorldSpaceVertices(int iVertex, int numVertices, const ZeroMatrix &worldMat);
    void HideDecal(int iDecal);
    bool IsChanged() const;
    void AddCarrier(const ZeroObject *pObject);
    void RemoveCarrier(const ZeroObject *pObject);

    CDecal *_pDecals;
    int _decalBufferSize;
    int _numUsedDecals;
    uint32_t _lastDecalID;
    unsigned short *_pIndices;
    int _indexBufferSize;
    int _numUsedIndices;
    int _iIndexWrite;
    CDecalVertex *_pLocalVertices;
    CDecalVertex *_pVertices;
    int _vertexBufferSize;
    int _numUsedVertices;
    int _iVertexWrite;
    float _fStickOutDistance;
    float _fFadeTimer;
    int _numOfFadingDecals;
    bool _bChanged;  // the original writes the picture's vertices anew for every picture; here only after a change
    // Of the port: the objects that have decals on them, each once. Hundreds of decals are on a few of them, which lie apart in the
    // memory, and in most pictures nothing about them is new
    struct Carrier {
        const ZeroObject *object;
        int decals;       // so many
        float signature;  // of its matrix in the vertices that were written last
        bool hidden;      // all of its decals are
    };
    std::vector<Carrier> _Carriers;
    bool _bSettled = false;  // no decal has moved since the vertices were written last
};

}  // namespace fswth
