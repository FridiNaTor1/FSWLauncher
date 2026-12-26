#include "fswth/libraries/zero/ZeroSkinMesh.h"

#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroNode.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

const ZeroRttiInfo ZeroSkinMesh::rtti("ZeroSkinMesh");

// Until PostProcess the bones are the numbers of their nodes in the hierarchy
ZeroSkinMesh::ZeroSkinMesh(const ZeroMeshData &Data) : ZeroMesh(Data) {
    _paBones.SetCount(Data.boneCount, true);
    for (short i = 0; i < _paBones.GetCount(); i++)
        _paBones[i] = reinterpret_cast<ZeroObject *>(static_cast<intptr_t>(Data.boneMap[i]));
    _pBasePoses = new ZeroMatrix[static_cast<size_t>(Data.boneCount)];
    _MatrixPalette = new ZeroMatrix[static_cast<size_t>(Data.boneCount)];
}

ZeroSkinMesh::ZeroSkinMesh(const ZeroSkinMesh &Original)
    : ZeroMesh(Original), _pBasePoses(Original._pBasePoses),
      _MatrixPalette(new ZeroMatrix[static_cast<size_t>(Original._paBones.GetCount())]) {
    _paBones.SetCount(Original._paBones.GetCount(), true);
    for (short i = 0; i < _paBones.GetCount(); i++) {
        _paBones[i] = Original._paBones[i];
        _MatrixPalette[i] = Original._MatrixPalette[i];
    }
}

// The base poses are shared by all copies and belong to the level
ZeroSkinMesh::~ZeroSkinMesh() {
    Free();
}

void ZeroSkinMesh::Free() {
    delete[] _MatrixPalette;
    _MatrixPalette = nullptr;
}

static ZeroMatrix Blend(const ZeroMatrix *pMtx, const unsigned char *pIndices, const float *pWeights) {
    const float w[3] = {pWeights[0], pWeights[1], 1.0f - pWeights[1] - pWeights[0]};
    ZeroMatrix m;
    for (int e = 0; e < 16; e++)
        m.Element(e) = w[0] * pMtx[pIndices[0]].Element(e) + w[1] * pMtx[pIndices[1]].Element(e) +
            w[2] * pMtx[pIndices[2]].Element(e);
    return m;
}

static void Rotate(ZeroVector3a &v, const ZeroMatrix &m) {
    const float x = v.x, y = v.y, z = v.z;
    v.x = x * m.front___.x + y * m.up___.x + z * m.right___.x;
    v.y = x * m.front___.y + y * m.up___.y + z * m.right___.y;
    v.z = x * m.front___.z + y * m.up___.z + z * m.right___.z;
}

void Skin(ZeroVector3a &Pos, ZeroVector3a &Nrm, const ZeroMatrix *pMtx, const unsigned char *pIndices,
        const float *pWeights, short) {
    const ZeroMatrix m = Blend(pMtx, pIndices, pWeights);
    Rotate(Pos, m);
    Pos.x += m.posit___.x;
    Pos.y += m.posit___.y;
    Pos.z += m.posit___.z;
    Rotate(Nrm, m);
}

void Skin(ZeroVector3a &Pos, ZeroVector3a &Nrm, ZeroVector3a &Tang, ZeroVector3a &BNrm, const ZeroMatrix *pMtx,
        const unsigned char *pIndices, const float *pWeights, short nBones) {
    Skin(Pos, Nrm, pMtx, pIndices, pWeights, nBones);
    const ZeroMatrix m = Blend(pMtx, pIndices, pWeights);
    Rotate(Tang, m);
    Rotate(BNrm, m);
}

void ZeroSkinMesh::RemapBones(ZeroSkinMesh *pSource, ZeroObject *pDestObjectRoot) {
    const short nBones = pSource->_paBones.GetCount();
    if (_paBones.GetCount() != nBones) {
        _paBones.SetCount(nBones, true);
        delete[] _MatrixPalette;
        _MatrixPalette = new ZeroMatrix[static_cast<size_t>(nBones)];
    }
    _pBasePoses = pSource->_pBasePoses;
    for (short i = 0; i < nBones; i++) {
        _paBones[i] = pDestObjectRoot->Find(pSource->_paBones[i]->id);
        _MatrixPalette[i] = pSource->_MatrixPalette[i];
    }
}

void ZeroSkinMesh::Render(ZeroObject &Owner, uint32_t nFlags) {
    for (short i = 0; i < _paBones.GetCount(); i++)
        MatrixMultiply(_MatrixPalette[i], _pBasePoses[i], _paBones[i]->_WorldMtx);
    if (nFlags & 4) {
        RenderNow();
        return;
    }
    for (short i = 0; i < _paMaterials.GetCount(); i++)
        ZeroVideo::GetVideo()->Submit(Owner, i);
}

void ZeroSkinMesh::RenderNow() {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->SetMatrices(_MatrixPalette, _paBones.GetCount());
    for (short i = 0; i < _paMaterials.GetCount(); i++)
        pVideo->Render(*_paPrimitives[i], _paMaterials[i]);
}

void ZeroSkinMesh::RenderSetup(ZeroRenderItem &) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    if (pVideo->IsGFXEnabled(GFX_ENABLE_CPUSKINNING) && !(_Flags & 1))
        pVideo->SetMatrices(&GetIdentityMatrix(), 1);
    else
        pVideo->SetMatrices(_MatrixPalette, _paBones.GetCount());
}

// The bones of a copy are those nodes of its hierarchy that stand where the original's bones stand in theirs
void ZeroSkinMesh::PostProcess(ZeroObject &Owner, ZeroObject *pOriginal) {
    constexpr int MAX_NODES = 0x800;
    std::vector<ZeroBaseNode *> nodes(MAX_NODES);
    CBCollect collect;
    collect.All(nodes.data(), MAX_NODES);
    Owner.GetRoot()->EnumDepthFirst(collect);
    if (!pOriginal) {
        for (short i = 0; i < _paBones.GetCount(); i++) {
            _paBones[i] = static_cast<ZeroObject *>(nodes[reinterpret_cast<uintptr_t>(_paBones[i])]);
            MatrixMultiply(_pBasePoses[i], Owner._WorldMtx, _paBones[i]->_WorldMtx.GetInverse());
        }
        return;
    }
    std::vector<ZeroBaseNode *> originals(MAX_NODES);
    CBCollect collectOriginal;
    collectOriginal.All(originals.data(), MAX_NODES);
    pOriginal->GetRoot()->EnumDepthFirst(collectOriginal);
    const auto *pMesh = static_cast<ZeroSkinMesh *>(pOriginal->_pMesh);
    short nBone = 0;
    for (int i = 0; nBone < _paBones.GetCount() && i < collectOriginal._nCount; i++)
        if (pMesh->_paBones[nBone] == originals[static_cast<size_t>(i)])
            _paBones[nBone++] = static_cast<ZeroObject *>(nodes[static_cast<size_t>(i)]);
}

ZeroRenderDescriptor *ZeroSkinMesh::GetPrimitive(short nPrim) const {
    return _paPrimitives[nPrim];
}

ZeroRenderDescriptor *ZeroSkinMesh::GetPrimitiveEx(short nPrim) {
    return _paPrimitives[nPrim];
}

void ZeroSkinMesh::ReplacePrimitive(short nPrm, ZeroRenderDescriptor *pNewPrim) {
    ZeroMesh::ReplacePrimitive(nPrm, pNewPrim);
}

void ZeroSkinMesh::AttachPrimitives(ZeroList<ZeroMaterial *> &MtlList, ZeroList<ZeroRenderDescriptor *> &PrmList) {
    ZeroMesh::AttachPrimitives(MtlList, PrmList);
}

void ZeroSkinMesh::AttachPrimitive(ZeroMaterial *pMtl, ZeroRenderDescriptor *pDesc) {
    ZeroMesh::AttachPrimitive(pMtl, pDesc);
}

short ZeroSkinMesh::GetBoneCount() const {
    return _paBones.GetCount();  // inlined
}

// Not in the executable: skinning on the CPU was taken out of this version
void ZeroSkinMesh::SkinPrim(short) {
    UNPORTED("ZeroSkinMesh::SkinPrim");  // no caller in the original
}

CRC ZeroSkinMesh::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

ZeroMesh *ZeroSkinMesh::CreateClone() {
    return new ZeroSkinMesh(*this);
}

ZeroMesh *ZeroSkinMesh::CreateCopy() const {
    return new ZeroSkinMesh(*this);
}

bool ZeroSkinMesh::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroMesh::IsTypeID(idcrc);
}

CRC ZeroSkinMesh::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
