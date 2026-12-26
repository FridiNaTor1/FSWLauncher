#pragma once
#include "fswth/fwd.h"

namespace fswth {

void StartMenuRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);
void AnimationRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);
void MainMenuRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);
void BackgroundRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);
void ContinueRendering(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);
void BackGroundRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);
void CreditsRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);

extern CUIDataRegistryObj g_RegistryStartMenuRender;
extern CUIDataRegistryObj g_RegistryLoginRender;
extern CUIDataRegistryObj g_RegistryBackGroundRender;
extern CUIDataRegistryObj g_RegistryMainMenuRender;
extern CUIDataRegistryObj g_RegistryBackGroundScroll;
extern CUIDataRegistryObj g_RegistryCreditsRender;
extern CUIDataRegistryObj g_RegistryBiosRender;

}  // namespace fswth
