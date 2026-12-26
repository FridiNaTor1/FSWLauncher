#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace HUDSafeAreaDisplay {

void SetVisible(bool bVisible);
bool GetVisible();
void Submit(ZeroCamera *pCam);

}  // namespace HUDSafeAreaDisplay

}  // namespace fswth
