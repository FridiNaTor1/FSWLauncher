#include "fswth/main/GameWorld.h"

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/objects/buildings/Building.h"

namespace fswth {

float CGameWorld::_afScaleStack[8];
int CGameWorld::_lScaleStack;
bool CGameWorld::_bUnlimitedAmmo;
bool CGameWorld::_bUnlimitedGrenades;
CUIFont *CGameWorld::_pDefaultFont;
CBuilding *CGameWorld::_pBuilding;
bool CGameWorld::_bGoreOption;
CRC CGameWorld::_crcLevelMesh;

bool CGameWorld::Setup() {
    _bUnlimitedAmmo = false;
    _lScaleStack = 0;
    _pDefaultFont = CUIFont::GetFont("Console");
    return true;
}

void CGameWorld::Reset() {
    if (_pBuilding)
        _pBuilding->Release();
    _pBuilding = nullptr;
    ZeroTime::GetSimTime().Reset(0);
    ZeroTime::GetSimTime().SetScale(1.0f);
    ZeroTime::GetVisTime().SetScale(1.0f);
}

ZeroTime &CGameWorld::GetSimTime() {
    return ZeroTime::GetSimTime();
}

ZeroTime &CGameWorld::GetVisTime() {
    return ZeroTime::GetVisTime();
}

// Nothing calls the pair, and Pop gives back the scale it takes off, not the one below, as in the original.
float CGameWorld::PushTimeScale(float fScale) {
    if (_lScaleStack >= 8) {
        _lScaleStack++;
        return _afScaleStack[7];
    }
    const float previous = _lScaleStack > 0 ? _afScaleStack[_lScaleStack - 1] : 1.0f;
    _afScaleStack[_lScaleStack++] = fScale;
    GetSimTime().SetScale(fScale);
    return previous;
}

float CGameWorld::PopTimeScale() {
    _lScaleStack--;
    const float scale = _lScaleStack >= 0 && _lScaleStack < 8 ? _afScaleStack[_lScaleStack] : 1.0f;
    GetSimTime().SetScale(scale);
    return scale;
}

ZeroVideo *CGameWorld::GetVideo() {
    return ZeroVideo::GetVideo();
}

ZeroCamera *CGameWorld::GetCamera() {
    return ZeroVideo::GetVideo()->_pCamera;
}

CUIFont *CGameWorld::GetFont() {
    return _pDefaultFont;
}

void CGameWorld::SetFont(CUIFont *pFont) {
    _pDefaultFont = pFont;
}

bool CGameWorld::HasUnlimitedGrenades() {
    return _bUnlimitedGrenades || CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlimitedGrenades);
}

void CGameWorld::SetUnlimitedGrenades(bool bUnlimited) {
    _bUnlimitedGrenades = bUnlimited;
}

bool CGameWorld::HasUnlimitedAmmo() {
    return _bUnlimitedAmmo || CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlimitedAmmo);
}

void CGameWorld::SetUnlimitedAmmo(bool bUnlimited) {
    _bUnlimitedAmmo = bUnlimited;
}

CRC CGameWorld::GetLevelMshID() {
    return _crcLevelMesh;
}

bool CGameWorld::GetGoreOption() {
    return _bGoreOption;
}

void CGameWorld::SetGoreOption(bool option) {
    _bGoreOption = option;
}

}  // namespace fswth
