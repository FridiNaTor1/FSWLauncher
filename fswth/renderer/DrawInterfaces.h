#pragma once
#include "fswth/fwd.h"

namespace fswth {

void DrawGrenadeCursor(ZeroCamera *pCam);
void DrawInterfaces(ZeroCamera *camera);
void SkipInterfaces(ZeroCamera *camera);  // for a step without a picture: what the game takes from their drawing
void DrawSharedInterfaces(ZeroCamera *camera);
void DrawTouch(ZeroCamera *camera);  // the touch screen's buttons, over everything
void ShowInterfaces(bool bShow);

}  // namespace fswth
