#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroStr.h"

namespace fswth {

void InitVideo(ZeroStrT<64> &filename);
void MovieUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void THQLogoUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void PandemicLogoUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void MovieRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset);

extern ZeroStrT<64> g_szVideoName;
extern CUIDataRegistryObj g_RegistryTHQLogoUpdate;
extern CUIDataRegistryObj g_RegistryPandemicLogoUpdate;
extern CUIDataRegistryObj g_RegistryMovieUpdate;
extern CUIDataRegistryObj g_RegistryMovieRender;

}  // namespace fswth
