#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

struct ZeroPaletteMeshExtents {
    ZeroVector4 _kSize;
    ZeroVector3 _kOffset;
};

class ZeroPaletteMesh : public ZeroMesh {
public:
    ZeroPaletteMesh() {}
    ZeroPaletteMesh(const ZeroPaletteMesh &Original);
    virtual ~ZeroPaletteMesh();
    virtual ZeroMesh *CreateClone() override;
    virtual ZeroMesh *CreateCopy() const override;
    virtual ZeroRenderDescriptor *GetPrimitiveEx(short nPrim) override;
    virtual void RenderNow() override;
    virtual void Render(ZeroObject &Owner, uint32_t nFlags) override;
    virtual void RenderSetup(ZeroObject *pOwner);
    virtual void RenderSetup(ZeroRenderItem &Item) override;
    virtual bool IsRigid() const override { return false; }
    virtual void PostProcess(ZeroObject &Owner, ZeroObject *pOriginal) override;
    ZeroObject *GetBone(int) const;
    short GetBoneCount() const;
    const ZeroMatrix &GetWorldMatrixSlow(char) const;
    const ZeroMatrix &GetWorldMatrixFast(char) const;
    static void SetOriginalExtentsList(ZeroPaletteMeshExtents *pExtents, int lCount);
    static const ZeroPaletteMeshExtents *GetOriginalExtents(int lIndex);
    void SkinPrim();
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroPaletteMesh &operator=(const ZeroPaletteMesh &) = default;

    ZeroDynArray<ZeroObject *,1> _paBones;
    ZeroRenderDescriptor _SkinnedPrim;
    static ZeroDynArray<ZeroPaletteMeshExtents,1> s_aExtents;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
