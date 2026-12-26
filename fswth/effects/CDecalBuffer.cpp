#include "fswth/effects/CDecalBuffer.h"

#include <algorithm>
#include <cmath>

#include "fswth/debug/DebugDraw.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static const float FADE_TIME = 1.0f / 30.0f;
static const float FAR_AWAY = 10000.0f;  // where the vertices of a hidden decal lie

// A texture coordinate has 11 bits behind the point. The texture repeats, so the whole part of x is free: it goes from
// 15 down to -16 while the decal fades.
const int CDecalTexCoord::step = 0x800;

CDecal::CDecal() {
    _numIndices = 0;
}

CDecalBuffer::CDecalBuffer(int numDecals, int numTriangles, int numVertices, float fStickOutDistance,
        int numOfFadingDecals)
    : _pDecals(new CDecal[numDecals]), _decalBufferSize(numDecals), _numUsedDecals(0), _lastDecalID(0),
      _pIndices(new unsigned short[numTriangles * 3]), _indexBufferSize(numTriangles * 3), _numUsedIndices(0),
      _iIndexWrite(0), _pLocalVertices(new CDecalVertex[numVertices]), _pVertices(new CDecalVertex[numVertices]),
      _vertexBufferSize(numVertices), _numUsedVertices(0), _iVertexWrite(0), _fStickOutDistance(fStickOutDistance),
      _fFadeTimer(0.0f), _numOfFadingDecals(numOfFadingDecals), _bChanged(true) {}

CDecalBuffer::~CDecalBuffer() {
    delete[] _pDecals;
    delete[] _pIndices;
    delete[] _pLocalVertices;
    delete[] _pVertices;
}

// When a ring is more than 90 % full the oldest decals fade
void CDecalBuffer::Update(float fDeltaTime) {
    _fFadeTimer += fDeltaTime;
    if (_fFadeTimer < FADE_TIME)
        return;
    _fFadeTimer = std::max(_fFadeTimer - FADE_TIME, -FADE_TIME);
    if (_numUsedIndices * 100 / _indexBufferSize <= 90 && _numUsedVertices * 100 / _vertexBufferSize <= 90 &&
            _numUsedDecals * 100 / _decalBufferSize <= 90)
        return;
    int iDecal = static_cast<int>(_lastDecalID) % _decalBufferSize;
    for (int fading = _numOfFadingDecals, n = 0; fading && n < _decalBufferSize; n++) {
        const CDecal &decal = _pDecals[iDecal];
        if (decal.IsUsed()) {
            for (int i = 0, v = decal._iFirstVertex; i < decal._numVertices; i++, v = (v + 1) % _vertexBufferSize) {
                _pVertices[v]._texCoord.FadeStep();
                _pLocalVertices[v]._texCoord.FadeStep();
            }
            fading--;
            _bChanged = true;
        }
        iDecal = (iDecal + 1) % _decalBufferSize;
    }
}

static bool IsHidden(const ZeroObject *object) {
    for (; object; object = object->GetParent()) {
        if (object->_Flags & ZeroObject::FLAG_HIDDEN)
            return true;
        if (object->IsTypeID(CProp::GetRttiTypeID()) || object->_Flags & 0x400)
            break;
    }
    return false;
}

// Hides the decals of hidden objects
void CDecalBuffer::PreRender() {
    for (Carrier &carrier : _Carriers) {
        if (carrier.hidden || !IsHidden(carrier.object))
            continue;
        for (int i = 0; i < _decalBufferSize; i++)
            if (_pDecals[i].IsUsed() && _pDecals[i]._pParentObj == carrier.object &&
                    _pLocalVertices[_pDecals[i]._iFirstVertex]._pos.x != FAR_AWAY)
                HideDecal(i);
        carrier.hidden = true;
    }
}

void CDecalBuffer::AddCarrier(const ZeroObject *pObject) {
    _bSettled = false;
    if (!pObject)
        return;
    auto carrier = std::ranges::find(_Carriers, pObject, &Carrier::object);
    if (carrier == _Carriers.end())
        carrier = _Carriers.insert(carrier, {pObject, 0, 0.0f, false});
    carrier->decals++;
    carrier->hidden = false;
}

void CDecalBuffer::RemoveCarrier(const ZeroObject *pObject) {
    const auto carrier = std::ranges::find(_Carriers, pObject, &Carrier::object);
    if (carrier != _Carriers.end() && !--carrier->decals)
        _Carriers.erase(carrier);
}

void CDecalBuffer::CopyIndicesToVertexBuffer(int iIndex, int numIndices, unsigned short offset, unsigned short *pDest) {
    for (int i = 0; i < numIndices; i++)
        pDest[i] = static_cast<unsigned short>(_pIndices[iIndex + i] + offset);
}

void CDecalBuffer::CopyWorldVerticesToVertexBuffer(ZeroVertexRecord &rec, int iVertex, int numVertices) {
    for (const CDecalVertex *v = _pVertices + iVertex, *end = v + numVertices; v < end; v++) {
        rec.AddVertexPos(v->_pos);
        rec.AddVertexUVPreCompressed(0, v->_texCoord.x, v->_texCoord.y);
    }
}

void CDecalBuffer::CopyLocalVerticesToVertexBuffer(ZeroVertexRecord &rec, int iVertex, int numVertices,
        const ZeroMatrix &worldMat) {
    for (const CDecalVertex *v = _pLocalVertices + iVertex, *end = v + numVertices; v < end; v++) {
        rec.AddVertexPos(worldMat.TransformVector(v->_pos));
        rec.AddVertexUVPreCompressed(0, v->_texCoord.x, v->_texCoord.y);
    }
}

void CDecalBuffer::UpdateWorldSpaceVertices(int iVertex, int numVertices, const ZeroMatrix &worldMat) {
    for (; numVertices; numVertices--, iVertex = (iVertex + 1) % _vertexBufferSize)
        _pVertices[iVertex]._pos = worldMat.TransformVector(_pLocalVertices[iVertex]._pos);
}

void CDecalBuffer::HideDecal(int iDecal) {
    int v = _pDecals[iDecal]._iFirstVertex;
    for (int i = _pDecals[iDecal]._numVertices; i; i--, v = (v + 1) % _vertexBufferSize)
        _pVertices[v]._pos = _pLocalVertices[v]._pos = ZeroVector3(FAR_AWAY, FAR_AWAY, FAR_AWAY);
    _bChanged = true;
}

// The number that tells whether an object has moved
static float MatrixSignature(const ZeroMatrix &m) {
    return m.posit___.z + m.posit___.y + m.posit___.x + m.up___.y + m.front___.x;
}

// All decals, the oldest first. While an object moves its decals are taken from their place on the object.
void CDecalBuffer::Render(ZeroVertexRecord &rec, int &iIndexWrite, int &iVertexWrite) {
    _bSettled = true;
    int iDecal = static_cast<int>(_lastDecalID) % _decalBufferSize;
    for (int n = 0; n < _decalBufferSize; n++, iDecal = (iDecal + 1) % _decalBufferSize) {
        CDecal &decal = _pDecals[iDecal];
        if (!decal.IsUsed())
            continue;
        const int indices = std::min<int>(decal._numIndices, _indexBufferSize - decal._iFirstIndex);
        const auto offset = static_cast<unsigned short>(iVertexWrite);
        CopyIndicesToVertexBuffer(decal._iFirstIndex, indices, offset, rec.indexArray + iIndexWrite);
        CopyIndicesToVertexBuffer(0, decal._numIndices - indices, offset, rec.indexArray + iIndexWrite + indices);
        iIndexWrite += decal._numIndices;
        iVertexWrite += decal._numVertices;
        const int vertices = std::min<int>(decal._numVertices, _vertexBufferSize - decal._iFirstVertex);
        if (const ZeroObject *parent = decal._pParentObj) {
            const float signature = MatrixSignature(parent->_WorldMtx);
            if (signature != decal._fMatrixSignature) {
                decal._wasInMotion = 1;
                decal._fMatrixSignature = signature;
                _bSettled = false;
                CopyLocalVerticesToVertexBuffer(rec, decal._iFirstVertex, vertices, parent->_WorldMtx);
                CopyLocalVerticesToVertexBuffer(rec, 0, decal._numVertices - vertices, parent->_WorldMtx);
                continue;
            }
            if (decal._wasInMotion) {
                UpdateWorldSpaceVertices(decal._iFirstVertex, decal._numVertices, parent->_WorldMtx);
                decal._wasInMotion = 0;
            }
        }
        CopyWorldVerticesToVertexBuffer(rec, decal._iFirstVertex, vertices);
        CopyWorldVerticesToVertexBuffer(rec, 0, decal._numVertices - vertices);
    }
    for (Carrier &carrier : _Carriers)
        carrier.signature = MatrixSignature(carrier.object->_WorldMtx);
}

// Not in the original: whether the vertices of the last picture still hold
bool CDecalBuffer::IsChanged() const {
    if (_bChanged)
        return true;
    if (_bSettled)
        return std::ranges::any_of(_Carriers, [](const Carrier &carrier) { return MatrixSignature(carrier.object->_WorldMtx) != carrier.signature; });
    for (int i = 0; i < _decalBufferSize; i++)
        if (_pDecals[i].IsUsed() && _pDecals[i]._pParentObj &&
                (_pDecals[i]._wasInMotion
                        || MatrixSignature(_pDecals[i]._pParentObj->_WorldMtx) != _pDecals[i]._fMatrixSignature))
            return true;
    return false;
}

void CDecalBuffer::RemoveAll() {
    for (int i = 0; i < _decalBufferSize; i++)
        RemoveDecal(i);
}

uint32_t CDecalBuffer::PutDecalTriangles(ZeroObject *pParent, const ZeroMatrix &kParentMatrix,
        const ZeroVector3 *pIndexedVertices, int numIndexedVertices, unsigned short *pIndices, int numIndices,
        const ZeroVector2 &texCoordA, const ZeroVector2 &texCoordB, const ZeroMatrix &boxOrientation,
        const ZeroVector3 &boxHalfExtents, const ZeroVector3 &collisionNormal) {
    if (numIndexedVertices <= 0 || numIndexedVertices >= _vertexBufferSize || numIndices <= 0 ||
            numIndices >= _indexBufferSize)
        return 0xffffffff;
    MakeRoom(numIndices, numIndexedVertices);
    AddCarrier(pParent);
    CDecal &decal = _pDecals[static_cast<int>(_lastDecalID) % _decalBufferSize];
    decal._ID = _lastDecalID;
    decal._pParentObj = pParent;
    decal._fMatrixSignature = 1337.0f;
    decal._numIndices = static_cast<unsigned short>(numIndices);
    decal._iFirstIndex = static_cast<unsigned short>(_iIndexWrite);
    decal._numVertices = static_cast<unsigned short>(numIndexedVertices);
    decal._iFirstVertex = static_cast<unsigned short>(_iVertexWrite) & 0x7fff;
    decal._wasInMotion = 1;
    decal._pos = ZeroVector3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < numIndexedVertices; i++)
        decal._pos += pIndexedVertices[i];
    decal._pos *= 1.0f / static_cast<float>(numIndexedVertices);
    for (int i = 0; i < numIndices; i++) {
        _pIndices[_iIndexWrite] = pIndices[i];
        _iIndexWrite = (_iIndexWrite + 1) % _indexBufferSize;
    }
    const float du = texCoordB.x - texCoordA.x, dv = texCoordB.y - texCoordA.y;
    for (int i = 0; i < numIndexedVertices; i++) {
        CDecalVertex &local = _pLocalVertices[_iVertexWrite], &world = _pVertices[_iVertexWrite];
        local._pos = pIndexedVertices[i] + collisionNormal * _fStickOutDistance;
        world._pos = kParentMatrix.TransformVector(local._pos);
        const ZeroVector3 d = boxOrientation.UntransformVector(pIndexedVertices[i]);
        local._texCoord = ZeroVector2(d.z * (du / boxHalfExtents.z) * -0.5f + texCoordA.x + du * 0.5f,
                d.y * (dv / boxHalfExtents.y) * 0.5f + dv * 0.5f + texCoordA.y);
        world._texCoord = local._texCoord;
        _iVertexWrite = (_iVertexWrite + 1) % _vertexBufferSize;
    }
    _numUsedVertices += numIndexedVertices;
    _numUsedIndices += numIndices;
    _numUsedDecals++;
    _lastDecalID = (_lastDecalID + 1) % static_cast<uint32_t>(_decalBufferSize * 0xffff);
    _bChanged = true;
    return decal._ID;
}

// Removes the oldest decals until there is room for one more
void CDecalBuffer::MakeRoom(int numIndices, int numVertices) {
    int iDecal = static_cast<int>(_lastDecalID) % _decalBufferSize;
    RemoveDecal(iDecal);
    while (_indexBufferSize - _numUsedIndices < numIndices || _vertexBufferSize - _numUsedVertices < numVertices) {
        iDecal = (iDecal + 1) % _decalBufferSize;
        RemoveDecal(iDecal);
    }
}

void CDecalBuffer::RemoveDecal(uint32_t id) {
    if (id == 0xffffffff)
        return;
    const int iDecal = static_cast<int>(id) % _decalBufferSize;
    if (_pDecals[iDecal]._ID != id)
        return;
    if (static_cast<int>(_lastDecalID) % _decalBufferSize == iDecal)
        RemoveDecal(iDecal);
    else
        HideDecal(iDecal);
}

void CDecalBuffer::RemoveDecal(int iDecal) {
    CDecal &decal = _pDecals[iDecal];
    if (!decal.IsUsed())
        return;
    _numUsedIndices -= decal._numIndices;
    _numUsedVertices -= decal._numVertices;
    _numUsedDecals--;
    RemoveCarrier(decal._pParentObj);
    decal.SetUnused();
    _bChanged = true;
}

// Not on a place that another decal of the group covers
bool CDecalBuffer::IsGoodSpotForDecal(const ZeroVector3 &pos, float) {
    CRandomManager::Get()._effectsRand.GetRand();
    for (int i = 0; i < _decalBufferSize; i++) {
        const CDecal &decal = _pDecals[i];
        if (!decal.IsUsed())
            continue;
        ZeroVector3 low = _pVertices[decal._iFirstVertex]._pos, high = low;
        for (int n = 1, v = (decal._iFirstVertex + 1) % _vertexBufferSize; n < decal._numVertices; n++) {
            const ZeroVector3 &p = _pVertices[v]._pos;
            low = ZeroVector3(std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z));
            high = ZeroVector3(std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z));
            v = (v + 1) % _vertexBufferSize;
        }
        const float more = 0.1f;
        if (pos.x <= high.x + more && pos.y <= high.y + more && pos.z <= high.z + more && low.x - more <= pos.x &&
                low.y - more <= pos.y && low.z - more <= pos.z)
            return false;
    }
    return true;
}

void CDecalBuffer::DebugRender(ZeroCamera *pCamera, const char *pGroupName) {
    int numUsedDecals = 0, numUsedIndices = 0, numUsedVertices = 0;
    for (int i = 0; i < _decalBufferSize; i++) {
        if (!_pDecals[i].IsUsed())
            continue;
        numUsedDecals++;
        numUsedIndices += _pDecals[i]._numIndices;
        numUsedVertices += _pDecals[i]._numVertices;
    }
    Debug::Printf(ZeroColor::WHITE, "%-8s  Decals: %4d/%4d   Triangles: %4d/%4d   Vertices: %4d/%4d",
            pGroupName ? pGroupName : "", numUsedDecals, _decalBufferSize, numUsedIndices / 3, _indexBufferSize / 3,
            numUsedVertices, _vertexBufferSize);
}

void CDecalBuffer::Reset() {}

int CDecalBuffer::GetIndexBufferSize() const {
    return _indexBufferSize;  // inlined
}

int CDecalBuffer::GetNumberOfUsedDecals() const {
    return _numUsedDecals;  // inlined
}

int CDecalBuffer::GetNumberOfUsedIndices() const {
    return _numUsedIndices;  // inlined
}

int CDecalBuffer::GetNumberOfUsedVertices() const {
    return _numUsedVertices;  // inlined
}

bool CDecal::IsUsed() const {
    return _numIndices != 0;  // inlined
}

void CDecal::SetUnused() {
    _numIndices = 0;  // inlined
}

CDecalTexCoord &CDecalTexCoord::operator=(const ZeroVector2 &uv) {  // inlined
    int u = static_cast<short>(static_cast<int>(uv.x * 2047.9688f - 0.5f)) + 15 * step;
    while (u > 0x7ffe)
        u -= step;
    while (u < -0x7ffe)
        u += step;
    x = static_cast<short>(u);
    y = static_cast<short>(static_cast<int>(uv.y * 2047.9688f - 0.5f));
    return *this;
}

void CDecalTexCoord::FadeStep() {  // inlined
    if (x > -0x7801)
        x = static_cast<short>(x - step);
}

}  // namespace fswth
