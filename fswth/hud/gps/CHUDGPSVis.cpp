#include "fswth/hud/gps/CHUDGPSVis.h"

#include "fswth/hud/gps/CHUDGPS.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_util/CHUDIconPanel.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

static const char *s_IconFilename[24] = {"", "HUD_GPS_BUDDYTEAM", "HUD_GPS_CASEVAC",
        "HUD_GPS_FIRETEAM", "HUD_GPS_OBJECTIVE", "HUD_GPS_PERSONNELCARRIER", "HUD_GPS_SINGLESOLDIER",
        "HUD_GPS_SMALLARMS", "HUD_GPS_BMP", "HUD_GPS_APC", "HUD_GPS_CUBBYHOLE", "HUD_GPS_LABELA", "HUD_GPS_LABELB",
        "HUD_GPS_LABELC", "HUD_GPS_LABELD", "2_HUD_A", "2_HUD_B", "2_HUD_C", "2_HUD_D", "HUD_GPS_CCP",
        "HUD_GPS_LARGECIRCLE", "HUD_GPS_CROSSOUT", "2_HUD_RADIO", "WHITE"};
static bool s_bStaticsInitialized;
static int s_refCount;
static CHUDIconPanel s_Icon[24];

bool CHUDGPSVis::Setup() {
    if (s_refCount++ < 1 && !s_bStaticsInitialized) {
        for (int i = 1; i < HUD_GPS_ICON_COUNT; i++)
            if (*s_IconFilename[i])
                s_Icon[i].Load(s_IconFilename[i]);
        s_bStaticsInitialized = true;
    }
    return true;
}

void CHUDGPSVis::Cleanup() {
    Wipe();
    if (--s_refCount < 1) {
        for (int i = 1; i < HUD_GPS_ICON_COUNT; i++)
            s_Icon[i].Cleanup();
        s_bStaticsInitialized = false;
    }
}

void CHUDGPSVis::SubmitCone(ZeroCamera *pCam, THUDGPSIcon Icon, const ZeroVector3 &WorldPos, float len, float angle,
        float width) {
    if (IsFlag(VISIBLE) && Icon >= 0 && Icon < HUD_GPS_ICON_COUNT)
        s_Icon[Icon].SubmitViewCone(pCam, TransformWorldToGPSScreen(WorldPos), len, angle, width, _IconColor);
}

void CHUDGPSVis::SubmitIcon(ZeroCamera *pCam, THUDGPSIcon Icon, const ZeroVector3 &WorldPos) {
    SubmitIcon(pCam, Icon, TransformWorldToGPSScreen(WorldPos), 0x22);
}

void CHUDGPSVis::SubmitIcon(ZeroCamera *pCam, THUDGPSIcon Icon, const ZeroPoint<float> &ScreenPos, int JustifyFlags) {
    if (!IsFlag(VISIBLE) || Icon < 0 || Icon >= HUD_GPS_ICON_COUNT)
        return;
    if (_IconScreenDims.x < 0.0001f || _IconScreenDims.y < 0.0001f || !s_Icon[Icon].IsValid())
        return;
    ZeroPoint<float> pos = ScreenPos;
    if (JustifyFlags & 2)
        pos.x -= _IconScreenDims.x * 0.5f;
    else if (JustifyFlags & 4)
        pos.x -= _IconScreenDims.x;
    if (JustifyFlags & 0x20)
        pos.y -= _IconScreenDims.y * 0.5f;
    else if (JustifyFlags & 0x40)
        pos.y -= _IconScreenDims.y;
    const ZeroArea<float> xz = {pos, pos + _IconScreenDims};
    const ZeroArea<float> uv = {ZeroPoint<float>(0.0f, 0.0f), ZeroPoint<float>(1.0f, 1.0f)};
    s_Icon[Icon].SubmitXZUV(pCam, xz, uv, _IconColor, 0.0f);
}

ZeroPoint<float> CHUDGPSVis::TransformWorldToGPSScreen(const ZeroVector3 &WorldPos) {
    const CHUDGPSManager &gps = CHUDGPSManager::Get();
    const ZeroVector3 way = WorldPos - gps._MapCenter;
    return ZeroPoint<float>((gps._EastVec.Dot(way) / gps._MapExtents.x + 1.0f) * 0.5f,
            (-gps._NorthVec.Dot(way) / gps._MapExtents.z + 1.0f) * 0.5f);
}

void CHUDGPSVis::Wipe() {
    _Flags = 0;
    _IconScreenDims.x = 0.13f;
    _IconScreenDims.y = 0.13f;
}

ZeroPoint<float> CHUDGPSVis::VecToPoint(const ZeroVector3 &v) {
    return ZeroPoint<float>(v.x, v.z);  // inlined
}

ZeroVector3 CHUDGPSVis::PointToVec(const ZeroPoint<float> &p) {
    return ZeroVector3(p.x, 0.0f, p.y);  // inlined
}

void CHUDGPSVis::SetFlag(CHUDGPSVis::TFlag flag, bool bSet) {
    _Flags = bSet ? _Flags | flag : _Flags & ~flag;  // inlined
}

void CHUDGPSVis::ClearFlag(CHUDGPSVis::TFlag flag) {
    _Flags &= ~flag;  // inlined
}

bool CHUDGPSVis::IsFlag(CHUDGPSVis::TFlag flag) {
    return (_Flags & flag) != 0;  // inlined
}

CHUDGPSVis::CHUDGPSVis() {
    Wipe();  // inlined
}

void CHUDGPSVis::SetIconColor(const ZeroColor &value) {
    _IconColor = value;  // inlined
}

void CHUDGPSVis::SetIconDims(const ZeroPoint<float> &dims) {
    _IconScreenDims = dims;  // inlined
}

void CHUDGPSVis::CalcTransforms() {}

}  // namespace fswth
