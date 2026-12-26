#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace CGameWorld {

bool Setup();
void Reset();
ZeroTime &GetSimTime();
ZeroTime &GetVisTime();
float PushTimeScale(float fScale);
float PopTimeScale();
ZeroVideo *GetVideo();
ZeroCamera *GetCamera();
CUIFont *GetFont();
void SetFont(CUIFont *pFont);
bool HasUnlimitedGrenades();
void SetUnlimitedGrenades(bool bUnlimited);
bool HasUnlimitedAmmo();
void SetUnlimitedAmmo(bool bUnlimited);
CRC GetLevelMshID();
bool GetGoreOption();
void SetGoreOption(bool option);
void LoadWLD(char *pBuffer, int lSize);
extern float _afScaleStack[8];
extern int _lScaleStack;
extern bool _bUnlimitedAmmo;
extern bool _bUnlimitedGrenades;
extern CUIFont *_pDefaultFont;
extern CBuilding *_pBuilding;
extern bool _bGoreOption;
extern CRC _crcLevelMesh;

}  // namespace CGameWorld

}  // namespace fswth
