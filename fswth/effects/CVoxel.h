#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/sky/SkyFlat.h"

namespace fswth {

// Smoke with a volume: a flat quad of the level becomes a stack of shells and a grid of fins across them
class CVoxel {
public:
    CVoxel();
    ~CVoxel();
    void build();

    CVoxelObject *_lpObject;
    bool _bInit;
    ZeroRenderDescriptor *_lpOriginalDesc;
    ZeroRenderDescriptor *_lpNewDesc;
    ZeroMatrix _mtx;
    XBVoxel *_lpVoxel;
    ZeroMaterial *_lpMaterial;
};

struct VoxelCorner {
    ZeroVector3 position, normal;
    ZeroUV uv;
};

// The two halves of CVoxel::build
void MoveVoxelUVs(VoxelCorner (&corners)[4]);
void AddVoxelShells(ZeroVertexRecord &rec, const VoxelCorner (&corners)[4], const XBVoxelParms &parms);
void AddVoxelFins(ZeroVertexRecord &rec, const VoxelCorner (&corners)[4], const XBVoxelParms &parms,
    ZeroRandom &random);

void ProcessVoxelInfo(FScope *fScope);

}  // namespace fswth
