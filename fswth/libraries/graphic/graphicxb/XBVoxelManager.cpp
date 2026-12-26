#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterialVolumetric.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__voxelRStatesAdditive[5] = {
    ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
    ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 1),
    ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__voxelRStatesPlain[5] = {ZeroRenderState(ZERO_RENDERSTATE_SPECULARENABLE,
        1), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState g__voxelRStatesDisableZWrite[2] = {
    ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

XBVoxelManager::XBVoxelManager() : _lpParticles(nullptr) {
    reset();  // inlined
}

XBVoxelManager &XBVoxelManager::Get() {
    static XBVoxelManager unique;
    return unique;
}

void XBVoxelManager::reset() {
    _dwNumVoxels = 0;
    for (XBVoxel &voxel : _voxels)
        voxel = XBVoxel();
    _c_misc.Set(0.0f, 0.0f, 0.0f, 0.0f);
    g__lpDefaultVoxelStates = nullptr;
}

void XBVoxelManager::addMaterial(XBMaterial *lpMaterial) {
    if (_dwNumVoxels == 32)
        return;
    XBVoxel &voxel = _voxels[_dwNumVoxels++];
    voxel.lpMtl = lpMaterial;
    voxel.parms.dwNumShells = 10;
    voxel.parms.dwNumFins = 2;
    voxel.parms.extrusionLen = 1.0f;
    voxel.parms.dwFlags = 0;
    voxel.parms.scroll.Set(0.0f, 0.0f, 0.0f);
    voxel.parms.baseAlpha = 190.0f;
    voxel.parms.tipAlpha = 0.0f;
}

XBVoxel *XBVoxelManager::findVoxel(CRC materialName) {
    for (uint32_t i = 0; i < _dwNumVoxels; i++)
        if (_voxels[i].lpMtl->id == materialName)
            return &_voxels[i];
    return nullptr;
}

XBVoxel *XBVoxelManager::findVoxel(const XBMaterial *lpMaterial) {
    for (uint32_t i = 0; i < _dwNumVoxels; i++)
        if (_voxels[i].lpMtl == lpMaterial)
            return &_voxels[i];
    return nullptr;
}

void XBVoxelManager::update() {
    _c_misc.w = ZeroTime::GetVisTime().GetTime();
}

void XBVoxelManager::dirtyVoxels() {
    for (uint32_t i = 0; i < _dwNumVoxels; i++)
        _voxels[i].bDirty = true;
}

void XBVoxelManager::cleanVoxels() {
    for (uint32_t i = 0; i < _dwNumVoxels; i++)
        _voxels[i].bDirty = false;
}

void XBVoxelManager::uninitVoxels() {
    for (uint32_t i = 0; i < _dwNumVoxels; i++)
        _voxels[i].bInit = false;
}

// Three layers of noise that move at different speeds
void XBVoxelManager::commitVoxel(XBVoxel *lpVoxel) {
    if (!lpVoxel)
        return;
    XBVideo *video = XBVideo::GetVideo();
    const float time = ZeroTime::GetVisTime().GetTime();
    const ZeroVector3 &scroll = lpVoxel->parms.scroll;
    const float x = scroll.x * time, y = scroll.y * time, z = scroll.z * time;
    video->SetCustom(VOXEL_SCROLL, ZeroVector4(x, y, z, time));
    video->SetCustom(VOXEL_SCROLL + 1, ZeroVector4(x * 0.75f, y * 0.75f, z * 0.75f, 1.0f));
    video->SetCustom(VOXEL_SCROLL + 2, ZeroVector4(x * 0.5f, y * 0.5f, z * 0.5f, 1.0f));
    lpVoxel->bDirty = false;
}

void XBVoxelManager::patchVoxels() {
    if (!_dwNumVoxels)
        return;
    XBVideo *video = XBVideo::GetVideo();
    ZeroSurface *noise = video->UseSurface(CRC("Noisemap"));
    XBShader *shadowed = XBShaderFactory::Get().FindShader(0x2008);
    for (uint32_t i = 0; i < _dwNumVoxels; i++) {
        XBMaterial *mtl = _voxels[i].lpMtl;
        const uint32_t flags = _voxels[i].parms.dwFlags;
        mtl->_Known.Change();
        if (flags & 4) {
            mtl->_pTexGroups[1] =
                    ZeroTexGroup::Create(mtl->_pTexGroups[0]->_pTextures[0], noise, noise, video->UseReflection());
        }
        ZeroStateGroup *states = ZeroStateGroup::Modify(mtl->_pStateGroups[flags & 4 ? 1 : 0],
                flags & 1 ? g__voxelRStatesPlain : g__voxelRStatesAdditive);
        if (flags & 8)
            states = ZeroStateGroup::Modify(states, g__voxelRStatesDisableZWrite);
        mtl->SetStateGroup(states);
        if (flags & 4) {
            mtl->_pTexGroups[0] = mtl->_pTexGroups[1];
            mtl->_ShaderGroup.setShader(shadowed, GFXMODE_NORMAL, 0);
        }
    }
    if (noise)
        noise->Release();
}

void XBVoxelManager::buildTextures() {
    UNPORTED("XBVoxelManager::buildTextures");  // no caller in the original
}

XBVoxelManager::~XBVoxelManager() = default;

uint32_t XBVoxelManager::getNumVoxels() {
    return _dwNumVoxels;  // inlined
}

void XBVoxelManager::patchShaders() {
    UNPORTED("XBVoxelManager::patchShaders");  // no caller in the original
}

const XBVoxel *XBVoxelManager::getVoxels() {
    return _voxels;  // inlined
}

}  // namespace fswth
