#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"

#include <cfloat>
#include <cmath>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "effects/particles/CParticleEffect.h"

namespace fswth {

bool ZeroMesh::s_bCloneCreatesCopy;
const ZeroRttiInfo ZeroMesh::rtti("ZeroMesh");

template <typename T>
static void Replace(T *&pOld, T *pNew) {
    if (pOld)
        pOld->Release();
    pOld = pNew;
    if (pNew)
        pNew->AddRef();
}

template <typename Array>
static void ReleaseAll(Array &a) {
    for (short i = 0; i < a.GetCount(); i++)
        if (a[i])
            a[i]->Release();
    a.SetCount(0, true);
}

ZeroMesh::ZeroMesh() : _Flags(0) {}

ZeroMesh::ZeroMesh(const ZeroMesh &Original)
    : ZeroUnknown(), _kExtents(Original._kExtents), _kExtentOffset(Original._kExtentOffset), _Flags(Original._Flags) {
    _paMaterials.SetCount(Original._paMaterials.GetCount(), true);
    _paPrimitives.SetCount(Original._paPrimitives.GetCount(), true);
    for (short i = 0; i < _paMaterials.GetCount(); i++) {
        _paMaterials[i] = Original._paMaterials[i];
        if (_paMaterials[i])
            _paMaterials[i]->AddRef();
    }
    for (short i = 0; i < _paPrimitives.GetCount(); i++) {
        _paPrimitives[i] = Original.GetPrimitive(i);
        _paPrimitives[i]->AddRef();
    }
}

ZeroMesh::ZeroMesh(const ZeroMeshData &Data) : _Flags(Data.modelType == 6 ? 1 : 0) {}

ZeroMesh::~ZeroMesh() {
    ZeroMesh::Cleanup();
}

void ZeroMesh::Cleanup() {
    _Standing.Change();
    ReleaseAll(_paMaterials);
    ReleaseAll(_paPrimitives);
}

void ZeroMesh::AttachPrimitivesFrom(ZeroMesh *pSource) {
    _Standing.Change();
    _Flags = pSource->_Flags;
    _paMaterials.SetCount(pSource->_paMaterials.GetCount(), true);
    _paPrimitives.SetCount(pSource->_paPrimitives.GetCount(), true);
    for (short i = 0; i < _paMaterials.GetCount(); i++) {
        _paMaterials[i] = pSource->_paMaterials[i];
        if (_paMaterials[i])
            _paMaterials[i]->AddRef();
    }
    for (short i = 0; i < _paPrimitives.GetCount(); i++) {
        _paPrimitives[i] = pSource->_paPrimitives[i];
        _paPrimitives[i]->AddRef();
    }
}

void ZeroMesh::AttachPrimitives(ZeroList<ZeroMaterial *> &MtlList, ZeroList<ZeroRenderDescriptor *> &PrmList) {
    _Standing.Change();
    _paMaterials.SetCount(MtlList.count, true);
    _paPrimitives.SetCount(PrmList.count, true);
    short n = 0;
    for (auto *link = MtlList.first; link; link = link->next, n++) {
        if (link->info)
            link->info->AddRef();
        _paMaterials[n] = link->info;
    }
    n = 0;
    for (auto *link = PrmList.first; link; link = link->next, n++) {
        link->info->AddRef();
        _paPrimitives[n] = link->info;
    }
}

void ZeroMesh::PostProcess(ZeroObject &, ZeroObject *) {}

void ZeroMesh::AttachPrimitive(ZeroMaterial *pMtl, ZeroRenderDescriptor *pDesc) {
    _Standing.Change();
    _paMaterials.SetCount(1, true);
    _paPrimitives.SetCount(1, true);
    pMtl->AddRef();
    _paMaterials[0] = pMtl;
    pDesc->AddRef();
    _paPrimitives[0] = pDesc;
}

void ZeroMesh::ReplaceMaterial(short nMtl, ZeroMaterial *pNewMaterial) {
    _Standing.Change();
    Replace(_paMaterials[nMtl], pNewMaterial);
}

// A material that others use too is copied first
void ZeroMesh::ReplaceTexture(CRC OriginalCRC, ZeroSurface *pReplacement) {
    for (short i = 0; i < _paMaterials.GetCount(); i++) {
        ZeroMaterial *pMtl = _paMaterials[i];
        if (!pMtl)
            continue;
        for (ZeroSurface *pTexture : pMtl->_pTextures) {
            if (!pTexture || pTexture->id != OriginalCRC)
                continue;
            if (pMtl->ref != 1) {
                _Standing.Change();
                pMtl = static_cast<ZeroMaterial *>(pMtl->CreateClone());
                Replace(_paMaterials[i], pMtl);
                pMtl->Release();
            }
            pMtl->ReplaceTexture(OriginalCRC, pReplacement);
            break;
        }
    }
}

bool ZeroMesh::FindTexture(CRC TextureCRC) {
    for (short i = 0; i < _paMaterials.GetCount(); i++)
        if (_paMaterials[i])
            for (int k = 0; k < 4; k++)
                if (_paMaterials[i]->_pTextures[k] && _paMaterials[i]->_pTextures[k]->id == TextureCRC)
                    return true;
    return false;
}

void ZeroMesh::ReplacePrimitive(short nPrm, ZeroRenderDescriptor *pNewPrim) {
    _Standing.Change();
    Replace(_paPrimitives[nPrm], pNewPrim);
}

// Drawn in this frame only, somewhere else than its object
void ZeroMesh::RenderDynamic(const ZeroMatrix &WorldMtx, uint32_t nFlags) {
    ZeroObject *pObject = ZeroVideo::GetTempObject();
    XBVideo::GetVideo()->_State.NameObject(pObject);
    pObject->SetWorldMatrix(WorldMtx);
    Replace(pObject->_pMesh, this);
    Render(*pObject, nFlags);
}

void ZeroMesh::Render(ZeroObject &Owner, uint32_t nFlags) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroVideo::s_nRenderedObjects++;
    if (nFlags & 4) {
        pVideo->SetMatrices(&Owner._WorldMtx, 1);
        RenderNow();
        return;
    }
    for (short i = 0; i < _paMaterials.GetCount(); i++)
        pVideo->Submit(Owner, i);
}

void ZeroMesh::RenderNow() {
    if (_Flags & 1)
        return;
    for (short i = 0; i < _paMaterials.GetCount(); i++)
        ZeroVideo::GetVideo()->Render(*GetPrimitive(i), _paMaterials[i]);
}

void ZeroMesh::RenderSetup(ZeroRenderItem &Item) {
    ZeroVideo::GetVideo()->SetMatrices(&Item._pObject->_WorldMtx, 1);
}

void ZeroMesh::DebugRender(ZeroCamera *, const ZeroColorValue &) {}

void ZeroMesh::CalcExtents() {
    ZeroVector3 kMin(FLT_MAX, FLT_MAX, FLT_MAX), kMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    bool bValid = false;
    for (short i = 0; i < _paPrimitives.GetCount(); i++) {
        ZeroRenderDescriptor *pPrim = GetPrimitive(i);
        ZeroVertexRecord kRecord{};
        if (!pPrim->Lock(0, kRecord))
            continue;
        for (unsigned int n = 0; n < pPrim->vertexCount; n++) {
            const ZeroVector3 v = kRecord.GetPosition(static_cast<int>(n));
            kMin.Set(std::fmin(kMin.x, v.x), std::fmin(kMin.y, v.y), std::fmin(kMin.z, v.z));
            kMax.Set(std::fmax(kMax.x, v.x), std::fmax(kMax.y, v.y), std::fmax(kMax.z, v.z));
            bValid = true;
        }
        pPrim->Unlock();
    }
    if (!bValid) {
        _kExtents.Set(0.0f, 0.0f, 0.0f, 0.0f);
        _kExtentOffset.Set(0.0f, 0.0f, 0.0f);
        return;
    }
    const float x = (kMax.x - kMin.x) * 0.5f, y = (kMax.y - kMin.y) * 0.5f, z = (kMax.z - kMin.z) * 0.5f;
    _kExtents.Set(x, y, z, std::sqrt(z * z + y * y + x * x));
    _kExtentOffset.Set(x + kMin.x, y + kMin.y, z + kMin.z);
}

uint32_t ZeroMesh::CheckFlags(uint32_t Flags) {
    return _Flags & Flags;  // inlined
}

uint32_t ZeroMesh::SetFlags(uint32_t Flags) {
    _Standing.Change();
    return _Flags |= Flags;  // inlined
}

uint32_t ZeroMesh::ClearFlags(uint32_t Flags) {
    _Standing.Change();
    return _Flags &= ~Flags;  // inlined
}

ZeroMaterial *ZeroMesh::GetMaterial(short nMtl) const {
    return _paMaterials[nMtl];  // inlined
}

short ZeroMesh::GetNumMaterials() const {
    return _paMaterials.GetCount();  // inlined
}

short ZeroMesh::GetNumPrimitives() const {
    return _paPrimitives.GetCount();  // inlined
}

void ZeroMesh::SetExtents(const ZeroVector4 &kExtents, const ZeroVector3 &kOffset) {
    _kExtents = kExtents;  // inlined
    _kExtentOffset = kOffset;
}

const ZeroVector4 &ZeroMesh::GetExtents() const {
    return _kExtents;  // inlined
}

const ZeroVector3 &ZeroMesh::GetExtentOffset() const {
    return _kExtentOffset;  // inlined
}

bool ZeroMesh::GetCloneCreatesCopy() {
    return s_bCloneCreatesCopy;  // inlined
}

bool ZeroMesh::SetCloneCreatesCopy(bool bCopy) {
    const bool bOld = s_bCloneCreatesCopy;  // inlined
    s_bCloneCreatesCopy = bCopy;
    return bOld;
}

CRC ZeroMesh::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

ZeroMeshData::ZeroMeshData() : modelType(0), boneCount(0), boneMap() {}  // inlined

ZeroMesh *ZeroMesh::CreateClone() {
    if (s_bCloneCreatesCopy)
        return CreateCopy();
    AddRef();
    return this;
}

ZeroMesh *ZeroMesh::CreateCopy() const {
    return new ZeroMesh(*this);
}

ZeroRenderDescriptor *ZeroMesh::GetPrimitive(short nPrim) const {
    return _paPrimitives[nPrim];
}

ZeroRenderDescriptor *ZeroMesh::GetPrimitiveEx(short nPrim) {
    return GetPrimitive(nPrim);
}

bool ZeroMesh::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroUnknown::rtti.IsTypeID(idcrc);
}

CRC ZeroMesh::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
