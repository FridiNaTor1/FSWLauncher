#include "fswth/hud/hud_util/CHUDUtil.h"

#include <string>
#include <algorithm>
#include <cmath>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/hud/designators/CHUDDesignator.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/as_original.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

[[maybe_unused]] static const float FLASH_FREQ = 2.0f;
[[maybe_unused]] static float g_HUDFlashTime[6];

float HUDUtil::CalcCosFromTan(float Tan) {
    return 1.0f / std::sqrt(Tan * Tan + 1.0f);
}

bool HUDUtil::IsVehicleControllable(CCore *pVehicleCore) {
    if (!pVehicleCore || !pVehicleCore->_pActor)
        return false;
    const CAIVehicle *pVehicle = pVehicleCore->_pActor->GetVehiclePtr();
    return pVehicle && pVehicle->_bActive;
}

ZeroTexGroup *HUDUtil::CreateTexGroup(CRC TextureCRC) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroTextureDesc desc(pVideo->translucentIndex, 1);
    desc.wrap = true;
    ZeroSurface *pSurface = pVideo->UseSurface(TextureCRC, desc);
    if (!pSurface)
        return nullptr;
    ZeroSurface *surfaces[4] = {pSurface};
    ZeroTexGroup *pTexGroup = ZeroTexGroup::Create(surfaces, 1);
    pSurface->Release();
    return pTexGroup;
}

CWeapon *HUDUtil::GetCurrentWeapon() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (!pCore || !pCore->_pActor)
        return nullptr;
    CAISoldier *pSoldier = pCore->_pActor->GetSoldierPtr();
    if (!pSoldier || !pSoldier->_pSoldier)
        return nullptr;
    CSoldier *pBody = pSoldier->_pSoldier->GetSoldier();
    return pBody ? pBody->_pCurrentWeapon : nullptr;
}

const CWeaponParams *HUDUtil::GetCurrentWeaponParams() {
    const CWeapon *pWeapon = GetCurrentWeapon();
    return pWeapon ? pWeapon->_pParams : nullptr;
}

float HUDIntersect_CalcT(const ZeroPoint<float> &P0, const ZeroPoint<float> &P1, const ZeroPoint<float> &Point,
        const ZeroPoint<float> &Normal) {
    const float length = Normal.x * (P1.x - P0.x) + Normal.y * (P1.y - P0.y);
    if (std::fabs(length) < 0.0001f)
        return 0.0f;
    return (Normal.x * (Point.x - P0.x) + Normal.y * (Point.y - P0.y)) / length;
}

void HUDChangeRes(const ZeroPoint<float> &src, ZeroPoint<float> &dest, float oldW, float oldH) {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    dest.x = src.x * static_cast<float>(pVideo->_Width) / oldW;
    dest.y = src.y * static_cast<float>(pVideo->_Height) / oldH;
}

bool HUDIsNormalSideOfLine(const ZeroPoint<float> &Point, const ZeroPoint<float> &LinePoint,
        const ZeroPoint<float> &LineNormal) {
    return LineNormal.x * (Point.x - LinePoint.x) + LineNormal.y * (Point.y - LinePoint.y) >= 0.0f;
}

bool HUDClipPoly2D(const ZeroPoint<float> *inVerts, ZeroColorValue *inColors, unsigned int inCount,
        const ZeroPoint<float> &LinePoint, const ZeroPoint<float> &LineNormal, ZeroPoint<float> *outVerts,
        ZeroColorValue *outColors, unsigned int &outCount) {
    outCount = 0;
    if (!inVerts || !inColors || !outVerts || !outColors)
        return false;
    unsigned int last = 0;
    bool bLastInside = HUDIsNormalSideOfLine(inVerts[0], LinePoint, LineNormal);
    for (unsigned int n = 0; n <= inCount; n++) {
        const unsigned int i = n == inCount ? 0 : n;
        const bool bInside = HUDIsNormalSideOfLine(inVerts[i], LinePoint, LineNormal);
        if (bInside != bLastInside) {
            const float t = HUDIntersect_CalcT(inVerts[last], inVerts[i], LinePoint, LineNormal);
            outVerts[outCount] = ZeroPoint<float>(inVerts[last].x * (1.0f - t) + inVerts[i].x * t,
                    inVerts[last].y * (1.0f - t) + inVerts[i].y * t);
            outColors[outCount++] = inColors[last] * (1.0f - t) + inColors[i] * t;
        }
        if (bInside && n != inCount) {
            outVerts[outCount] = inVerts[i];
            outColors[outCount++] = inColors[i];
        }
        last = i;
        bLastInside = bInside;
    }
    return outCount != 0;
}

ZeroArea<int> HUDCalcTextArea(const wchar *Text, CUIFont *pFont, const ZeroPoint<int> &Center) {
    if (!pFont || !Text || !*Text)
        return ZeroArea<int>(Center, Center);
    const int height = static_cast<int>(static_cast<float>(pFont->_header._nHeight) * CUIFont::s_FontScale);
    const ZeroPoint<int> half(pFont->GetWidth(Text, true, -1) / 2, height / 2);
    return ZeroArea<int>(Center - half, Center + half);
}

// Into -LIMIT..LIMIT of the screen, false when it lay outside or behind
bool ProjectToScreen(ZeroCamera *pCam, const ZeroVector3 &WorldPos, ZeroPoint<float> &outPoint, float LIMIT,
        float CLIP_DIST) {
    const ZeroMatrix &proj = pCam->GetProjMatrix(), &world = pCam->_WorldMtx;
    const ZeroVector3 d = WorldPos - ZeroVector3(world.posit___);
    const float depth = d.Dot(ZeroVector3(world.front___));
    if (depth < CLIP_DIST)
        return false;
    bool bInside = true;
    float x = proj[2][0] * (1.0f / depth) * d.Dot(ZeroVector3(world.right___));
    float y = proj[1][1] * (1.0f / depth) * d.Dot(ZeroVector3(world.up___));
    if (y < -LIMIT || y > LIMIT) {
        const float s = y < -LIMIT ? 0.0f - LIMIT / y : LIMIT / y;
        x *= s;
        y *= s;
        bInside = false;
    }
    if (x < -LIMIT || x > LIMIT) {
        const float s = x < -LIMIT ? 0.0f - LIMIT / x : LIMIT / x;
        x *= s;
        y *= s;
        bInside = false;
    }
    outPoint = ZeroPoint<float>(x, y);
    return bInside;
}

bool HUDCutDeadZone(float &value) {
    if (std::fabs(value) <= 0.5f) {
        value = 0.0f;
        return false;
    }
    value = (value - (value < 0.0f ? -0.5f : 0.5f)) * 2.0f;
    return true;
}

bool HUDLinearUpdate(float &ValueToUpdate, float Target, float Speed, float dt) {
    const float distance = Target - ValueToUpdate, step = std::fabs(Speed) * dt;
    if (std::fabs(distance) <= std::fabs(step)) {
        ValueToUpdate = Target;
        return true;
    }
    ValueToUpdate += distance < 0.0f ? -step : step;
    return false;
}

void HUDLinearSetup(float &CurrentValue, float inTarget, float &outTarget, float &Speed, float TimeDuration) {
    outTarget = inTarget;
    if (TimeDuration > 0.0001f) {
        Speed = (inTarget - CurrentValue) / TimeDuration;
    } else {
        CurrentValue = inTarget;
        Speed = 0.0f;
    }
}

CRC HUDSoldierDisplayNameKey(CHuman *pHuman) {
    if (!pHuman)
        return CRC();
    return CRC((std::string("charnames.display.") + pHuman->_DisplayName.GetString()).c_str());
}

const wchar *HUDSoldierDisplayName(CHuman *pHuman) {
    return pHuman ? LocationGetString(HUDSoldierDisplayNameKey(pHuman)) : u"";
}

void HUDFlash(HUD_FLASH flash, float time) {
    g_HUDFlashTime[flash] = time;
}

float GetHUDAlpha(HUD_FLASH flash) {
    return (std::cos(g_HUDFlashTime[flash] * (FLASH_FREQ * 6.2831855f)) + 1.0f) * 0.5f;
}

void UpdateHUDFlash(float dt) {
    for (float &time : g_HUDFlashTime)
        time = std::max(time - dt, 0.0f);
}

// The original's 16:9 picture was 640 pixels wide too, the display stretched it. Ours keeps the 4:3 screen in its shape
// in the middle of a wider one: a place in the world can be beside it, below 0 or above its width.
float GetScreenWide() {
    const ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera;
    return pCamera ? std::max(pCamera->GetAspectRatio() * 0.75f, 1.0f) : 1.0f;
}

// The same for a picture that is narrower than 4:3, a window of a split screen: above and below
float GetScreenTall() {
    const ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera;
    return pCamera ? std::max(4.0f / 3.0f / pCamera->GetAspectRatio(), 1.0f) : 1.0f;
}

bool GetScreenPos(ZeroCamera *pCam, const ZeroVector3 &pos, ZeroPoint<float> &outPoint) {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMatrix &m = pVideo->_ViewProjMatrix;
    const auto row = [&](int i) { return m[i].x * pos.x + m[i].y * pos.y + m[i].z * pos.z + m[i].w; };
    const float w = 1.0f / row(3);
    if (w < 0.0f)
        return false;
    outPoint.x = static_cast<float>(pVideo->_Width) * 0.5f * (row(0) * w * GetScreenWide() + 1.0f);
    outPoint.y = static_cast<float>(pVideo->_Height) * 0.5f * (1.0f - row(1) * w * GetScreenTall());
    return true;
}

// The place on the screen, moved to the inner edge when it lies outside; which edge
TScreenEdge ProjectToScreen(ZeroCamera *pCam, const ZeroVector3 &WorldPos, ZeroPoint<float> &outPoint) {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMatrix &proj = pCam->GetProjMatrix(), &world = pCam->_WorldMtx;
    const ZeroVector3 d = WorldPos - ZeroVector3(world.posit___);
    const float w = 1.0f / std::max(d.Dot(ZeroVector3(world.front___)), 0.1f);
    float x = proj[2][0] * w * d.Dot(ZeroVector3(world.right___));
    float y = proj[1][1] * w * d.Dot(ZeroVector3(world.up___));
    TScreenEdge edge = WITHIN_BOUNDARIES_SE;
    if (y < -0.8f || y > 0.8f) {
        edge = y < -0.8f ? BOTTOM_EDGE_SE : TOP_EDGE_SE;
        const float s = (y < -0.8f ? -0.8f : 0.8f) / y;
        x *= s;
        y *= s;
    }
    if (x < -0.8f || x > 0.8f) {
        edge = x < -0.8f ? LEFT_EDGE_SE : RIGHT_EDGE_SE;
        const float s = (x < -0.8f ? -0.8f : 0.8f) / x;
        x *= s;
        y *= s;
    }
    outPoint.x = (x * GetScreenWide() + 1.0f) * static_cast<float>(pVideo->_Width) * 0.5f;
    outPoint.y = (1.0f - y * GetScreenTall()) * static_cast<float>(pVideo->_Height) * 0.5f;
    return edge;
}

ZeroPoint<float> GetAspectScale() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    return ZeroPoint<float>(static_cast<float>(pVideo->_Width) * (1.0f / 640.0f) * (1.3333334f / pVideo->_pCamera->GetAspectRatio()) * GetScreenWide() / GetScreenTall(),
            static_cast<float>(pVideo->_Height) * (1.0f / 480.0f));
}

ZeroPoint<float> GetAspectOffset() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    return ZeroPoint<float>(static_cast<float>(pVideo->_Width) * (1.0f / 640.0f), static_cast<float>(pVideo->_Height) * (1.0f / 480.0f));
}

static float g_Shape = 4.0f / 3.0f;

void HUDUtil::SetShape(float ratio) {
    g_Shape = ratio;
}

float HUDUtil::GetSideShift() {
    if (AsOriginal())
        return 0.0f;
    const float wide = GetScreenWide();
    return 320.0f * ((g_Shape > 0.0f ? std::clamp(g_Shape * 0.75f, 1.0f, wide) : wide) - 1.0f);
}

ZeroPoint<float> HUDUtil::AtLeft(const ZeroPoint<float> &place) {
    return ZeroPoint<float>(place.x - GetSideShift(), place.y);
}

ZeroPoint<float> HUDUtil::AtRight(const ZeroPoint<float> &place) {
    return ZeroPoint<float>(place.x + GetSideShift(), place.y);
}

HUDUtil::PlaceMark::PlaceMark(const ZeroVector3 *pPlaces, int nPlaces, int nVertices) {
    XBVideo::GetVideo()->GetDrawState().SetPlaces(pPlaces, nPlaces, nVertices);
}

HUDUtil::PlaceMark::~PlaceMark() {
    XBVideo::GetVideo()->GetDrawState().SetPlaces(nullptr);
}

}  // namespace fswth
