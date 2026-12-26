#include "fswth/managers/CVoxelManager.h"

#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/objects/voxel/CVoxelObject.h"

namespace fswth {

CVoxelManager::CVoxelManager() : _dwNumVoxels(0), _dwCurrent(0) {}

CVoxelManager::~CVoxelManager() {}

void CVoxelManager::Cleanup() {
    for (unsigned int i = 0; i < _dwNumVoxels; i++) {
        if (_voxels[i]._lpNewDesc)
            _voxels[i]._lpNewDesc->Release();
        _voxels[i]._lpNewDesc = nullptr;
    }
    _dwNumVoxels = 0;
    XBVoxelManager::Get().reset();
}

CVoxelManager &CVoxelManager::Get() {
    static CVoxelManager unique;
    return unique;
}

void CVoxelManager::addVoxel(CVoxelObject *lpObject) {
    if (_dwNumVoxels < 32)
        _voxels[_dwNumVoxels++]._lpObject = lpObject;
}

void CVoxelManager::createVoxels() {
    for (unsigned int i = 0; i < _dwNumVoxels; i++)
        _voxels[i].build();
}

CVoxel *CVoxelManager::findVoxelFromZeroObject(ZeroObject *lpObject) {
    for (unsigned int i = 0; i < _dwNumVoxels; i++)
        if (_voxels[i]._lpObject == lpObject)
            return &_voxels[i];
    return nullptr;
}

void CVoxelManager::setCurrent(unsigned int dwIndex) {
    if (dwIndex < 32)
        _dwCurrent = dwIndex;
}

CVoxel *CVoxelManager::getCurrent() {
    return &_voxels[_dwCurrent];
}

unsigned int CVoxelManager::getNumVoxels() {
    return _dwNumVoxels;  // inlined
}

CVoxel *CVoxelManager::getVoxels(unsigned int *lpNumVoxels) {
    *lpNumVoxels = _dwNumVoxels;  // inlined
    return _voxels;
}

unsigned int CVoxelManager::getCurrentIndex() {
    return _dwCurrent;  // inlined
}

}  // namespace fswth
