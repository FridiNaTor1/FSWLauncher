#pragma once
#include "fswth/fwd.h"
#include "fswth/gameobject/GameObject.h"

namespace fswth {

class CVoxelObject : public CGameObject {
public:
    CVoxelObject(CVoxelObject &) = default;
    CVoxelObject(CLoadData *data);
    CVoxelObject(const ZeroObjectData &data);
    CVoxelObject();
    virtual ~CVoxelObject();
    virtual void Render(uint32_t nFlags) override;
    virtual void RenderDynamic(const ZeroMatrix &WorldMtx, uint32_t nFlags) override;
    virtual void RenderSetup(ZeroRenderItem &item) override;
    virtual void PostProcess(ZeroBaseNode *pOriginal) override;
    CVoxelObject &operator=(const CVoxelObject &) = default;
};

}  // namespace fswth
