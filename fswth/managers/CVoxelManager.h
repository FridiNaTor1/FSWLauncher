#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CVoxel.h"

namespace fswth {

class CVoxelManager {
public:
    ~CVoxelManager();
    static CVoxelManager &Get();
    void addVoxel(CVoxelObject *lpObject);
    void Cleanup();
    void createVoxels();
    unsigned int getNumVoxels();
    CVoxel *getVoxels(unsigned int *);
    void setCurrent(unsigned int dwIndex);
    unsigned int getCurrentIndex();
    CVoxel *getCurrent();
    CVoxel *findVoxelFromZeroObject(ZeroObject *lpObject);
    CVoxelManager(const CVoxelManager &) = default;
    CVoxelManager();
    CVoxelManager &operator=(const CVoxelManager &) = default;

    unsigned int _dwNumVoxels;
    CVoxel _voxels[32];
    unsigned int _dwCurrent;
};

}  // namespace fswth
