#include "fswth/libraries/zero/ZeroPaletteMesh.h"

#include <cstring>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroNode.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "effects/particles/CParticleEffect.h"

namespace fswth {

static const ZeroVector3 g_FarPos(100000.0f, 100000.0f, 100000.0f);
const ZeroRttiInfo ZeroPaletteMesh::rtti("ZeroPaletteMesh");
ZeroDynArray<ZeroPaletteMeshExtents,1> ZeroPaletteMesh::s_aExtents;

// PostProcess fills in the bones
ZeroPaletteMesh::ZeroPaletteMesh(const ZeroPaletteMesh &Original) : ZeroMesh(Original) {
    _paBones.SetCount(Original._paBones.GetCount(), true);
}

ZeroPaletteMesh::~ZeroPaletteMesh() {}

ZeroRenderDescriptor *ZeroPaletteMesh::GetPrimitiveEx(short nPrim) {
    if (ZeroVideo::GetVideo()->IsGFXEnabled(GFX_ENABLE_CPUMESHPALETTE))
        return &_SkinnedPrim;
    return _paPrimitives[nPrim];
}

// All parts of the mesh are one draw
void ZeroPaletteMesh::Render(ZeroObject &Owner, uint32_t nFlags) {
    if (nFlags & 4) {
        RenderSetup(&Owner);
        RenderNow();
        return;
    }
    if (ZeroVideo::GetVideo()->IsGFXEnabled(GFX_ENABLE_CPUMESHPALETTE))
        SkinPrim();
    ZeroVideo::GetVideo()->Submit(Owner, 0);
}

void ZeroPaletteMesh::RenderNow() {
    if (ZeroVideo::GetVideo()->IsGFXEnabled(GFX_ENABLE_CPUMESHPALETTE))
        SkinPrim();
    ZeroVideo::GetVideo()->Render(*GetPrimitiveEx(0), _paMaterials[0]);
}

// What is hidden or culled goes far away, shrunk to a point
void ZeroPaletteMesh::RenderSetup(ZeroObject *) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroVector3 kNone(0.0f, 0.0f, 0.0f);
    if (pVideo->IsGFXEnabled(GFX_ENABLE_CPUMESHPALETTE)) {
        pVideo->SetMatrix(0, GetIdentityMatrix(), kNone);
        return;
    }
    for (short i = 0; i < _paBones.GetCount(); i++) {
        const ZeroObject *pBone = _paBones[i];
        if (pBone->_Flags & ZeroObject::FLAGS_INVISIBLE)
            pVideo->SetMatrix(i, GetNullMatrix(), g_FarPos);
        else
            pVideo->SetMatrix(i, pBone->_WorldMtx, kNone);
    }
}

void ZeroPaletteMesh::RenderSetup(ZeroRenderItem &Item) {
    RenderSetup(Item._pObject);
}

// The bones are the nodes without a palette mesh of their own, by their place in the hierarchy
void ZeroPaletteMesh::PostProcess(ZeroObject &Owner, ZeroObject *pOriginal) {
    constexpr int MAX_NODES = 0x800;
    std::vector<ZeroBaseNode *> nodes(MAX_NODES);
    MyCollect collect;
    collect.ByNotID(nodes.data(), MAX_NODES, rtti.typeId);
    Owner.GetRoot()->EnumDepthFirst(collect);
    if (!pOriginal) {
        for (short i = 0; i < _paBones.GetCount(); i++)
            _paBones[i] = static_cast<ZeroObject *>(nodes[reinterpret_cast<uintptr_t>(_paBones[i])]);
        return;
    }
    std::vector<ZeroBaseNode *> originals(MAX_NODES);
    MyCollect collectOriginal;
    collectOriginal.ByNotID(originals.data(), MAX_NODES, rtti.typeId);
    pOriginal->GetRoot()->EnumDepthFirst(collectOriginal);
    const auto *pMesh = static_cast<ZeroPaletteMesh *>(pOriginal->_pMesh);
    short nBone = 0;
    for (int i = 0; nBone < _paBones.GetCount() && i < collectOriginal._nCount; i++)
        if (pMesh->_paBones[nBone] == originals[static_cast<size_t>(i)]) {
            _paBones[nBone++] = static_cast<ZeroObject *>(nodes[static_cast<size_t>(i)]);
            i = -1;
        }
}

// The whole mesh in world space, turned on the CPU (GFX_ENABLE_CPUMESHPALETTE)
void ZeroPaletteMesh::SkinPrim() {
    ZeroRenderDescriptor *pSource = _paPrimitives[0];
    _SkinnedPrim.format = pSource->format;
    _SkinnedPrim.vertexCount = pSource->vertexCount;
    _SkinnedPrim.primitive = pSource->primitive;
    _SkinnedPrim.indexCount = 0;
    ZeroVertexRecord src{}, dst{};
    pSource->Lock(4, src);
    _SkinnedPrim.Lock(5, dst);
    std::memcpy(dst.data, src.data, src.position.Stride * _SkinnedPrim.vertexCount);
    for (unsigned int i = 0; i < _SkinnedPrim.vertexCount; i++) {
        const int n = static_cast<int>(i);
        const ZeroObject *pBone = _paBones[src.GetColor1(n)->a];
        ZeroVector3 position(10000.0f, 10000.0f, 10000.0f);
        if (!pBone->IsHidden()) {
            position = pBone->_WorldMtx.TransformVector(src.GetPosition(n));
            ZeroVector3 normal;
            if (src.normal.pBytes && src.GetNormal(n, normal)) {
                normal = pBone->_WorldMtx.RotateVector(normal);
                std::memcpy(dst.normal.pBytes + dst.normal.Stride * i, &normal, 12);
            }
        }
        dst.SetPosition(n, position);
        dst.GetColor1(n)->a = 0xff;
    }
    _SkinnedPrim.Unlock();
    pSource->Unlock();
    _SkinnedPrim.RefIndices(*pSource);
}

void ZeroPaletteMesh::SetOriginalExtentsList(ZeroPaletteMeshExtents *pExtents, int lCount) {
    s_aExtents.SetCount(lCount, true);
    if (lCount == 0)
        s_aExtents.Reset();
    for (int i = 0; i < lCount; i++)
        s_aExtents[i] = pExtents[i];
}

// 1 is the first
const ZeroPaletteMeshExtents *ZeroPaletteMesh::GetOriginalExtents(int lIndex) {
    return lIndex > 0 && lIndex <= s_aExtents.GetCount() ? &s_aExtents[lIndex - 1] : nullptr;
}

ZeroObject *ZeroPaletteMesh::GetBone(int n) const {
    return _paBones[n];  // inlined
}

short ZeroPaletteMesh::GetBoneCount() const {
    return _paBones.GetCount();  // inlined
}

const ZeroMatrix &ZeroPaletteMesh::GetWorldMatrixSlow(char n) const {
    return _paBones[static_cast<unsigned char>(n)]->GetWorldMatrixSlow();  // inlined
}

const ZeroMatrix &ZeroPaletteMesh::GetWorldMatrixFast(char n) const {
    return _paBones[static_cast<unsigned char>(n)]->GetWorldMatrixFast();  // inlined
}

CRC ZeroPaletteMesh::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

ZeroMesh *ZeroPaletteMesh::CreateClone() {
    return new ZeroPaletteMesh(*this);
}

ZeroMesh *ZeroPaletteMesh::CreateCopy() const {
    return new ZeroPaletteMesh(*this);
}

bool ZeroPaletteMesh::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroMesh::IsTypeID(idcrc);
}

CRC ZeroPaletteMesh::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
