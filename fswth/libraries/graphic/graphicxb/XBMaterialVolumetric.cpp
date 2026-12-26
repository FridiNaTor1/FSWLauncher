#include "fswth/libraries/graphic/graphicxb/XBMaterialVolumetric.h"

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static ZeroRenderState g__voxelRStates[3] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage g__voxelTexStatesWrapAlphaKill[7] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
ZeroStateGroup *g__lpDefaultVoxelStates;
ZeroStateGroup *g__lpShadowVoxelStates;
ZeroSurface *g__lpNoise;

void XBVolumetricMaterial::Create(const ZeroMaterialDesc &Desc) {
    ZeroMaterial::Create(Desc);
    if (!g__lpDefaultVoxelStates) {
        ZeroTextureStage *kill = g__voxelTexStatesWrapAlphaKill, *wrap = g_TexStatesWrap;
        g__lpDefaultVoxelStates = ZeroStateGroup::Create(8, g__voxelRStates, kill, wrap, wrap, wrap);
        g__lpShadowVoxelStates = ZeroStateGroup::Create(8, g__voxelRStates, kill, wrap, wrap, g_TexStatesClamp);
        g__lpNoise = ZeroVideo::GetVideo()->UseSurface(CRC("Noisemap"));
    }
    SetTexGroup(ZeroTexGroup::Create(_pTextures[0], g__lpNoise, g__lpNoise, g__lpNoise));
    XBMaterial::Setup(g__lpDefaultVoxelStates, true, false, false);
    _pStateGroups[1] = g__lpShadowVoxelStates;
    _dwFlags = 4;
    XBVoxelManager::Get().addMaterial(this);
}

void XBVolumetricMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVoxelManager &manager = XBVoxelManager::Get();
    manager.commitVoxel(manager.findVoxel(this));
    XBVideo::GetVideo()->Draw(Desc);
}

}  // namespace fswth
