#pragma once
#include "fswth/fwd.h"

namespace fswth {

void LANGameUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);

extern CUIDataRegistryObj g_RegistryLANGameUpdate;

}  // namespace fswth
