#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

namespace HUDUtil {

float CalcCosFromTan(float Tan);
bool IsVehicleControllable(CCore *pVehicleCore);
ZeroTexGroup *CreateTexGroup(CRC);
CWeapon *GetCurrentWeapon();
const CWeaponParams *GetCurrentWeaponParams();

// The option "HUD aspect": the parts at the sides stand where a picture of this shape ends (0: at the display's edges).
// The original's is 4:3
void SetShape(float ratio);
// So far apart from the 4:3 screen's place, in its 640 across; 0: nothing moves
float GetSideShift();
ZeroPoint<float> AtLeft(const ZeroPoint<float> &place);
ZeroPoint<float> AtRight(const ZeroPoint<float> &place);

// While it lives what is drawn on the screen marks these places in the world (XBDrawState::SetPlaces)
class PlaceMark {
public:
    explicit PlaceMark(const ZeroVector3 *pPlaces, int nPlaces = 1, int nVertices = 0);
    ~PlaceMark();
    PlaceMark(const PlaceMark &) = delete;
    PlaceMark &operator=(const PlaceMark &) = delete;
};

}  // namespace HUDUtil

// How much wider than 4:3 the picture is, at least 1
float GetScreenWide();
float GetScreenTall();

enum HUD_FLASH : int {
    HUD_FLASH_COMPASS, HUD_FLASH_ICON, HUD_FLASH_COVER, HUD_FLASH_OBJECTIVE, HUD_FLASH_INFO, HUD_FLASH_DPAD,
    HUD_FLASH_COUNT,
};

float HUDIntersect_CalcT(const ZeroPoint<float> &P0, const ZeroPoint<float> &P1, const ZeroPoint<float> &Point,
        const ZeroPoint<float> &Normal);
void HUDChangeRes(const ZeroPoint<float> &src, ZeroPoint<float> &dest, float oldW, float oldH);
bool HUDIsNormalSideOfLine(const ZeroPoint<float> &Point, const ZeroPoint<float> &LinePoint,
        const ZeroPoint<float> &LineNormal);
bool HUDClipPoly2D(const ZeroPoint<float> *inVerts, ZeroColorValue *inColors, unsigned int inCount,
        const ZeroPoint<float> &LinePoint, const ZeroPoint<float> &LineNormal, ZeroPoint<float> *outVerts,
        ZeroColorValue *outColors, unsigned int &outCount);
ZeroArea<int> HUDCalcTextArea(const wchar *Text, CUIFont *pFont, const ZeroPoint<int> &Center);
bool ProjectToScreen(ZeroCamera *pCam, const ZeroVector3 &WorldPos, ZeroPoint<float> &outPoint, float LIMIT,
        float CLIP_DIST);
// Takes a stick's dead zone of a half off; false: inside it
bool HUDCutDeadZone(float &value);
bool HUDLinearUpdate(float &ValueToUpdate, float Target, float Speed, float dt);
void HUDLinearSetup(float &CurrentValue, float inTarget, float &outTarget, float &Speed, float TimeDuration);
CRC HUDSoldierDisplayNameKey(CHuman *pHuman);
const wchar *HUDSoldierDisplayName(CHuman *pHuman);
void HUDFlash(HUD_FLASH flash, float time);
float GetHUDAlpha(HUD_FLASH flash);
void UpdateHUDFlash(float dt);
bool GetScreenPos(ZeroCamera *pCam, const ZeroVector3 &pos, ZeroPoint<float> &outPoint);
TScreenEdge ProjectToScreen(ZeroCamera *pCam, const ZeroVector3 &WorldPos, ZeroPoint<float> &outPoint);
ZeroPoint<float> GetAspectScale();
ZeroPoint<float> GetAspectOffset();

}  // namespace fswth
