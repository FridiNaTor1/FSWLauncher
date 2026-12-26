#include "fswth/hud/hud_util/HUDConfig.h"

#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

[[maybe_unused]] static int s_THUDConfigIntDefault[22] = {320, 430, 8, 4, 320, 100, 8, 4, 20, 10, 320, 124, 480, 10,
        3, 310, 4, 530, 320, 410, 25, 200};
[[maybe_unused]] static float s_THUDConfigFloatDefault[106] = {0.35f, 0.3f, 0.3f, 10.0f, 1.0f, 0.25f, 0.25f, 0.3f,
        0.3f, 0.98f, 0.25f, 0.25f, 540.0f, 392.0f, 125.0f, 100.0f, 6.0f, 6.0f, 2.0f, 0.25f, 15.0f, 1.0f, 8.0f,
        10.0f, 0.1f, 0.4f, 0.5f, 0.8f, 1.1f, 1000.0f, 50.0f, 10.0f, 5.0f, 0.75f, 200.0f, 50.0f, 270.0f, 200.0f,
        2.0f, 0.3f, 50.0f, 2.0f, 0.5f, 0.1f, 1.0f, 0.5f, 0.0f, 1.0f, 0.5f, -0.4f, 0.7f, 0.8f, 0.975f, 30.0f, 10.0f,
        0.25f, 4.0f, -1.5f, 100.0f, 2.0f, 0.35f, 0.17f, 0.18f, 0.18f, 0.35f, 0.06f, 0.03f, 30.0f, 0.003f, 0.25f,
        1.0f, 1.5f, 1.5f, 30.0f, -1.1f, 0.9f, 0.00725f, 0.00725f, -1.0f, -0.75f, 0.9f, -0.1f, -1.0f, -0.79f, -0.75f,
        -0.35f, -0.13f, -0.125f, 0.9f, 5.0f, -0.037f, 10.0f, 0.2f, 1.0f, 0.1f, 0.1f, 1.5f, 1.0f, 0.35f, 2.0f, 0.2f,
        7.0f, 0.2f, 1.0f, 0.2f, 0.25f};
[[maybe_unused]] static ZeroColor s_THUDConfigColorDefault[23] = {ZeroColor(0xffe28a0c), ZeroColor(0x00000000),
        ZeroColor(0xff000000), ZeroColor(0xffff0000), ZeroColor(0xffe28a0c), ZeroColor(0x40000000),
        ZeroColor(0xc0ffff00), ZeroColor(0xffa00000), ZeroColor(0xffa0a000), ZeroColor(0xc0e28a0c),
        ZeroColor(0xffe28a0c), ZeroColor(0xffe28a0c), ZeroColor(0xff00ff00), ZeroColor(0xffffffff),
        ZeroColor(0xffffff00), ZeroColor(0xffffffff), ZeroColor(0xffffffff), ZeroColor(0xff000000),
        ZeroColor(0xffffff00), ZeroColor(0xffe28a0c), ZeroColor(0xffe28a0c), ZeroColor(0xff000000),
        ZeroColor(0xffe28a0c)};
CHUDConfig HUDConfig;

void CHUDConfig::SetupUsingDefaults() {
    _pConfigInt = s_THUDConfigIntDefault;
    _pConfigFloat = s_THUDConfigFloatDefault;
    _pConfigColor = s_THUDConfigColorDefault;
}

void CHUDConfig::SetInts(int *pArray, int count) {
    if (pArray && count == HUD_CFG_INT_COUNT)
        _pConfigInt = pArray;
}

void CHUDConfig::SetFloats(float *pArray, int count) {
    if (pArray && count == HUD_CFG_FLT_COUNT)
        _pConfigFloat = pArray;
}

void CHUDConfig::SetColors(ZeroColor *pArray, int count) {
    if (pArray && count == HUD_CFG_COLOR_COUNT)
        _pConfigColor = pArray;
}

void CHUDConfig::Clear() {
    _pConfigInt = nullptr;
    _pConfigFloat = nullptr;
    _pConfigColor = nullptr;
}

CHUDConfig::CHUDConfig() {
    Clear();
}

void CHUDConfig::Cleanup() {
    Clear();
}

const int &CHUDConfig::Int(THUDConfigInt i) const {
    return _pConfigInt[i];
}

unsigned int CHUDConfig::Unsigned(THUDConfigInt i) const {
    return static_cast<unsigned int>(_pConfigInt[i]);
}

const float &CHUDConfig::Float(THUDConfigFloat i) const {
    return _pConfigFloat[i];
}

ZeroVector3 CHUDConfig::Vector(THUDConfigFloat i) const {
    return ZeroVector3(_pConfigFloat[i], _pConfigFloat[i + 1], _pConfigFloat[i + 2]);
}

const ZeroColor &CHUDConfig::Color(THUDConfigColor i) const {
    return _pConfigColor[i];
}

}  // namespace fswth
