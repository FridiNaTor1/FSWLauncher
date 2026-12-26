#include "fswth/ui/menusystem/RenderFunctionRepository.h"

#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUITexture.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CCreditsManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/ui/menusystem/CStateUpdateXbox.h"

namespace fswth {

CUIDataRegistryObj g_RegistryStartMenuRender("StartMenuRender", reinterpret_cast<void *>(StartMenuRender),
        eRegRenderFunction);
CUIDataRegistryObj g_RegistryLoginRender("LoginRender", reinterpret_cast<void *>(AnimationRender),
        eRegRenderFunction);
CUIDataRegistryObj g_RegistryBackGroundRender("BackGroundRender", reinterpret_cast<void *>(BackGroundRender),
        eRegRenderFunction);
CUIDataRegistryObj g_RegistryMainMenuRender("MainMenuRender", reinterpret_cast<void *>(MainMenuRender),
        eRegRenderFunction);
CUIDataRegistryObj g_RegistryBackGroundScroll("BackGroundScroll", reinterpret_cast<void *>(BackgroundRender),
        eRegRenderFunction);
CUIDataRegistryObj g_RegistryCreditsRender("CreditsRender", reinterpret_cast<void *>(CreditsRender),
        eRegRenderFunction);
CUIDataRegistryObj g_RegistryBiosRender("BiosRender", reinterpret_cast<void *>(CreditsRender), eRegRenderFunction);

static float fCurrentU, fCurrentV;

void StartMenuRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    ContinueRendering(pControl, parentMatrix, pCam, currentChildOffset);
    UpdateLoadingBar(g_XBCachingProgress, -1.0f);
}

void AnimationRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    ContinueRendering(pControl, parentMatrix, pCam, currentChildOffset);
    const CNetState &state = CNetState::Get();
    UpdateLoadingBar((state._Flow->_bTimeOut ? state._Flow->_TimeOut.GetProgress() : state._Flow->_fProgress) * 100.0f, -1.0f);
}

void MainMenuRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    ContinueRendering(pControl, parentMatrix, pCam, currentChildOffset);
}

// The picture moves by a little every frame.
void BackgroundRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    CUIImage &image = static_cast<CUIImageControl *>(pControl)->_image;
    image._u0 = fCurrentU;
    image._v0 = fCurrentV;
    image._u1 = fCurrentU + 1.0f;
    image._v1 = fCurrentV + 1.0f;
    pControl->UpdateHeirarchy(0, parentMatrix, currentChildOffset, true);
    pControl->RenderHeirarchy(pCam, true);
    fCurrentU += 0.0005f;
}

// The control and its children, as without a function of its own
void ContinueRendering(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    ZeroMatrix matrix = pControl->_ModelToScreen;
    pControl->Render(pCam, matrix);
    for (auto *node = pControl->_ControlList.first; node; node = node->next)
        if (node->info)
            node->info->RenderHeirarchy(pCam, true);
}

void BackGroundRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    ZeroVideo::GetVideo()->BlitFill(ZeroColor(0u));
    ContinueRendering(pControl, parentMatrix, pCam, currentChildOffset);
}

void CreditsRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    ContinueRendering(pControl, parentMatrix, pCam, currentChildOffset);
    CCreditsManager::Get().Render();
}

}  // namespace fswth
