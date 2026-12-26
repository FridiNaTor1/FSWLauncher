#include "fswth/objects/voxel/CVoxelObject.h"

#include "fswth/managers/CVoxelManager.h"

namespace fswth {

CVoxelObject::CVoxelObject() {}

CVoxelObject::CVoxelObject(const ZeroObjectData &data) : CGameObject(data) {}

// Of a level's file: smoke with a box of its own
CVoxelObject::CVoxelObject(CLoadData *) {
    CVoxelManager &manager = CVoxelManager::Get();
    if (manager._dwNumVoxels != 0x20)
        manager._voxels[manager._dwNumVoxels++]._lpObject = this;
}

CVoxelObject::~CVoxelObject() {}

void CVoxelObject::Render(uint32_t nFlags) {
    ZeroObject::Render(nFlags);
}

void CVoxelObject::RenderDynamic(const ZeroMatrix &WorldMtx, uint32_t nFlags) {
    ZeroObject::RenderDynamic(WorldMtx, nFlags);
}

void CVoxelObject::RenderSetup(ZeroRenderItem &item) {
    CGameObject::RenderSetup(item);
}

void CVoxelObject::PostProcess(ZeroBaseNode *pOriginal) {
    ZeroObject::PostProcess(pOriginal);
}

}  // namespace fswth
