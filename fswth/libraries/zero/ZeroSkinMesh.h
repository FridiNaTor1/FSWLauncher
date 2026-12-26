#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMesh.h"

namespace fswth {

class ZeroSkinMesh : public ZeroMesh {
public:
    ZeroSkinMesh() : _pBasePoses(nullptr), _MatrixPalette(nullptr) {}
    ZeroSkinMesh(const ZeroSkinMesh &Original);
    ZeroSkinMesh(const ZeroMeshData &Data);
    virtual ~ZeroSkinMesh();
    void Free();
    virtual ZeroMesh *CreateClone() override;
    virtual ZeroMesh *CreateCopy() const override;
    virtual void RenderNow() override;
    virtual void Render(ZeroObject &Owner, uint32_t nFlags) override;
    virtual void RenderSetup(ZeroRenderItem &Item) override;
    virtual bool IsRigid() const override { return false; }
    virtual void PostProcess(ZeroObject &Owner, ZeroObject *pOriginal) override;
    virtual ZeroRenderDescriptor *GetPrimitive(short nPrim) const override;
    virtual ZeroRenderDescriptor *GetPrimitiveEx(short nPrim) override;
    virtual void AttachPrimitives(ZeroList<ZeroMaterial *> &MtlList,
            ZeroList<ZeroRenderDescriptor *> &PrmList) override;
    virtual void AttachPrimitive(ZeroMaterial *pMtl, ZeroRenderDescriptor *pDesc) override;
    virtual void ReplacePrimitive(short nPrm, ZeroRenderDescriptor *pNewPrim) override;
    short GetBoneCount() const;
    void SkinPrim(short nPrim);
    virtual void RemapBones(ZeroSkinMesh *pSource, ZeroObject *pDestObjectRoot);
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroSkinMesh &operator=(const ZeroSkinMesh &) = default;

    ZeroDynArray<ZeroObject *,1> _paBones;
    ZeroMatrix *_pBasePoses;
    ZeroMatrix *_MatrixPalette;
    static const ZeroRttiInfo rtti;
};

void Skin(ZeroVector3a &Pos, ZeroVector3a &Nrm, const ZeroMatrix *pMtx, const unsigned char *pIndices,
        const float *pWeights, short nBones);
void Skin(ZeroVector3a &Pos, ZeroVector3a &Nrm, ZeroVector3a &Tang, ZeroVector3a &BNrm, const ZeroMatrix *pMtx,
        const unsigned char *pIndices, const float *pWeights, short nBones);

}  // namespace fswth
