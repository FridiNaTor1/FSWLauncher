#include "fswth/hud/hud_indicators/CHUDCompass.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"

namespace fswth {

const char *CHUDCompass::_dirs[8] = {"S", "SE", "E", "NE", "N", "NW", "W", "SW"};
const char *CHUDCompass::_otherchars[3] = {"O", "A", "B"};
ZeroMaterial *s_pMaterial;

CHUDCompass &CHUDCompass::Get() {
    static local_players::PerPlayer<CHUDCompass> singleton;
    return *singleton;
}

// Nothing in the game draws this compass; the one on the screen is CUICompass.
void CHUDCompass::Render(ZeroCamera *pCam) {
    UNPORTED("CHUDCompass::Render");  // no caller in the original
}

CHUDCompass::CHUDCompass() {
    _radius = 2.0f;
    _height = 0.08f;
    _up = 1.1f;
    _away = 0.25f;
    _center = ZeroVector3(0.0f, 0.0f, 0.0f);
    _compassColor = ZeroColor(0xff, 0xff, 0xff, 0xff);
    _numsegments = 32;
    _dAngle = 0.19634955f;
    _compassAngle = 80.0f;
    _invCompassAngle = 0.0125f;
    _sradtodeg = 57.295776f;
    _currCameraDirection = 0.0f;
    _matrix = GetIdentityMatrix();
    _objectiveCount = 0;
    BLACK = ZeroColor(0x00, 0x00, 0x00, 0xff);
}

CHUDCompass::~CHUDCompass() {}

void CHUDCompass::DrawCompass(ZeroCamera *pCam, CUIFont *pFont) {
    UNPORTED("CHUDCompass::DrawCompass");  // no caller in the original
}

void CHUDCompass::RenderLine(ZeroCamera *pCam, ZeroVector3 &p0, ZeroVector3 &p1, ZeroColor &color) {
    UNPORTED("CHUDCompass::RenderLine");  // no caller in the original
}

void CHUDCompass::RenderText(ZeroCamera *pCam, ZeroVector3 &p, int i, ZeroColor &col, CUIFont *pFont) {
    UNPORTED("CHUDCompass::RenderText");  // no caller in the original
}

bool CHUDCompass::AddObjective(CRC id, ZeroVector3 *pPos) {
    if (FindObjective(id) >= 0 || _objectiveCount == MAX_OBJECTIVES)
        return false;
    CObjective &objective = _objectives[_objectiveCount++];
    objective._id = id;
    objective._pPos = pPos;
    objective._pZObject = nullptr;
    return true;
}

bool CHUDCompass::AddObjective(CRC id, ZeroObject *pObj) {
    if (FindObjective(id) >= 0 || _objectiveCount == MAX_OBJECTIVES)
        return false;
    CObjective &objective = _objectives[_objectiveCount++];
    objective._id = id;
    objective._pPos = nullptr;
    objective._pZObject = pObj;
    return true;
}

bool CHUDCompass::RemoveObjective(CRC id) {
    int i = FindObjective(id);
    if (i < 0)
        return false;
    for (; i < _objectiveCount - 1; i++)
        _objectives[i] = _objectives[i + 1];  // the original moves only the names down and loses the places
    _objectives[--_objectiveCount] = CObjective();
    return true;
}

bool CHUDCompass::RemoveAllObjectives() {
    _objectiveCount = 0;
    return true;
}

int CHUDCompass::FindObjective(CRC id) {
    for (int i = 0; i < _objectiveCount; i++)
        if (_objectives[i]._id == id)
            return i;
    return -1;
}

void CHUDCompass::Cleanup() {
    if (s_pMaterial)
        s_pMaterial->Release();
    s_pMaterial = nullptr;
}

CHUDCompass::CObjective::~CObjective() {}

CHUDCompass::CObjective::CObjective() {
    _pZObject = nullptr;
    _pPos = nullptr;
}

}  // namespace fswth
