#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

struct XBVoxelParms {
    uint32_t dwNumShells;
    uint32_t dwNumFins;
    float extrusionLen;
    uint32_t dwFlags;
    ZeroVector3 scroll;
    float baseAlpha;
    float tipAlpha;
};

struct XBVoxel {
    XBVoxelParms parms;
    XBMaterial *lpMtl;
    bool bDirty;
    bool bInit;
    char lpszName[33];
};

class XBVoxelManager {
public:
    ~XBVoxelManager();
    static XBVoxelManager &Get();
    void reset();
    void addMaterial(XBMaterial *lpMaterial);
    XBVoxel *findVoxel(const XBMaterial *lpMaterial);
    XBVoxel *findVoxel(CRC);
    uint32_t getNumVoxels();
    void update();
    void patchVoxels();
    void patchShaders();
    void dirtyVoxels();
    void cleanVoxels();
    void uninitVoxels();
    void commitVoxel(XBVoxel *lpVoxel);
    const XBVoxel *getVoxels();
    XBVoxelManager(const XBVoxelManager &) = default;
    XBVoxelManager();
    void buildTextures();
    XBVoxelManager &operator=(const XBVoxelManager &) = default;

    XBVoxel _voxels[32];
    uint32_t _dwNumVoxels;
    ZeroVector4 _c_misc;
    XBSurface *_lpParticles;
};

}  // namespace fswth
