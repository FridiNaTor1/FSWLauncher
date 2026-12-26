#pragma once
#include "fswth/fwd.h"

namespace fswth {

void DrawCompass(ZeroCamera *pCam);
const char *GetHMS(int elapsedSec);
bool DeadzoneHelper(float &Input);
void SquareUpInput(float x, float y, float &outX, float outY);
void UILineCleanup();
void UILine3D(ZeroCamera *pCam, ZeroVector3, ZeroVector3, ZeroColor, ZeroColor);
void UICircle3D(ZeroCamera *lpCamera, ZeroVector3, float, int, ZeroColor);
void UIPlaySound(CRC);

extern CRC UI_SELECT_SOUND;
extern CRC UI_CONFIRM_SOUND;
extern CRC UI_CANCEL_SOUND;
extern CRC UI_DENY_SOUND;

}  // namespace fswth
