#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

struct ZeroMeshData {
    ZeroMeshData();

    unsigned int modelType;
    int boneCount;
    int boneMap[256];
};

class ZeroMesh : public ZeroUnknown {
public:
    ZeroMesh(const ZeroMeshData &Data);
    ZeroMesh(const ZeroMesh &Original);
    ZeroMesh();
    virtual ~ZeroMesh();
    virtual void Cleanup();
    virtual ZeroMesh *CreateClone() override;
    virtual ZeroMesh *CreateCopy() const;
    virtual void RenderNow();
    virtual void Render(ZeroObject &Owner, uint32_t nFlags);
    void RenderDynamic(const ZeroMatrix &WorldMtx, uint32_t nFlags);
    virtual void RenderSetup(ZeroRenderItem &Item);
    // RenderSetup gives the matrix of the object, no bones
    virtual bool IsRigid() const { return true; }
    virtual void DebugRender(ZeroCamera *pCamera, const ZeroColorValue &Color);
    virtual void PostProcess(ZeroObject &Owner, ZeroObject *pOriginal);
    uint32_t CheckFlags(uint32_t);
    uint32_t SetFlags(uint32_t);
    uint32_t ClearFlags(uint32_t);
    ZeroMaterial *GetMaterial(short) const;
    virtual ZeroRenderDescriptor *GetPrimitive(short nPrim) const;
    virtual ZeroRenderDescriptor *GetPrimitiveEx(short nPrim);
    short GetNumMaterials() const;
    short GetNumPrimitives() const;
    void ReplaceMaterial(short nMtl, ZeroMaterial *pNewMaterial);
    void ReplaceTexture(CRC, ZeroSurface *);
    virtual void ReplacePrimitive(short nPrm, ZeroRenderDescriptor *pNewPrim);
    bool FindTexture(CRC);
    void CalcExtents();
    void SetExtents(const ZeroVector4 &, const ZeroVector3 &);
    const ZeroVector4 &GetExtents() const;
    const ZeroVector3 &GetExtentOffset() const;
    virtual void AttachPrimitivesFrom(ZeroMesh *pSource);
    virtual void AttachPrimitives(ZeroList<ZeroMaterial *> &MtlList, ZeroList<ZeroRenderDescriptor *> &PrmList);
    virtual void AttachPrimitive(ZeroMaterial *pMtl, ZeroRenderDescriptor *pDesc);
    static bool GetCloneCreatesCopy();
    static bool SetCloneCreatesCopy(bool);
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroMesh &operator=(const ZeroMesh &) = default;

    ZeroDynArray<ZeroMaterial *,2> _paMaterials;
    ZeroDynArray<ZeroRenderDescriptor *,2> _paPrimitives;
    ZeroVector4 _kExtents;
    ZeroVector3 _kExtentOffset;
    uint32_t _Flags;
    StandingMark _Standing;
    static bool s_bCloneCreatesCopy;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
