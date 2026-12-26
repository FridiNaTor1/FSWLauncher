#pragma once
#include "fswth/fwd.h"

namespace fswth {

bool LANGameVisible(unsigned int dt, CUIControl *pControl);
bool LANScrollVisible(unsigned int dt, CUIControl *pControl);
bool LANLockVisible(unsigned int dt, CUIControl *pControl);
bool LANUnLockVisible(unsigned int dt, CUIControl *pControl);

extern CUIDataRegistryObj g_RegistryLANGameVisible;
extern CUIDataRegistryObj g_RegistryLANScrollVisible;
extern CUIDataRegistryObj g_RegistryLANGameUnLockVisible;
extern CUIDataRegistryObj g_RegistryLANGameLockVisible;

}  // namespace fswth
