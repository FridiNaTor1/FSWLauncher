#include <algorithm>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIcon.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/prompts.h"
#include "fswth/runtime/touch_buttons.h"
#include "platform/settings_ini.h"
#include "platform/vita_controls.h"
#include "platform/vita_platform.h"

namespace fswth::touch_buttons {

using fsw::vita::TouchIcon, fsw::vita::touchOptions;

enum { TEAM1, TEAM2, ICON_COUNT };
// InputXB's numbers (InputSysDefs.cpp): XTRA0, XTRA1, LTHUMB
static constexpr unsigned short BLACK = 12, WHITE = 13, LEFT_CLICK = 6;

static fsw::vita::TouchIcons<ICON_COUNT> g_Icons;
static fsw::vita::RearButton g_Rear;
static int g_Shown;  // steps for which the icons count as shown: the HUD is not drawn in every step

// A mission's maps have a line for the button now
static bool IsTaken(unsigned short button) {
    if (!mission_mouse::IsInMission())
        return false;
    const InputCapture *pCapture = g_InputSysManager->_PrimaryCaptureQueue.GetFocus();
    for (const InputMap *pMap = pCapture ? pCapture->_pInputMap : nullptr; pMap; pMap = pMap->_pNextMap)
        for (unsigned int i = 0; i < pMap->_DigitalMap.GetSize(); i++)
            if (const InputMapDigitalItem &item = pMap->_DigitalMap[i];
                    item._PhysicalID == button && item._DeviceIndex != INPUT_DEVICE_KEYBOARD && item._DeviceIndex != INPUT_DEVICE_MOUSE)
                return true;
    return false;
}

static std::array<TouchIcon, ICON_COUNT> GetIcons() {
    constexpr float AT = TouchIcon::kMargin + TouchIcon::kRadius;
    std::array<TouchIcon, ICON_COUNT> icons{};
    icons[TEAM1] = {touchOptions.icons && IsTaken(BLACK), false, false, fsw::input::kR1, AT, AT, TouchIcon::kRadius};
    icons[TEAM2] = {touchOptions.icons && IsTaken(WHITE), false, false, fsw::input::kL1, TouchIcon::kScreenW - AT, AT,
            TouchIcon::kRadius};
    return icons;
}

void Read(fsw::input::InputFrame &input) {
    using namespace fsw::input;
    PadState &pad = input.pad[0];
    // L and R are the triggers
    pad.buttons = static_cast<uint16_t>((pad.buttons & ~(kL1 | kR1)) | (pad.buttons & kL1 ? kL2 : 0) | (pad.buttons & kR1 ? kR2 : 0));
    std::array<TouchIcon, ICON_COUNT> icons = GetIcons();
    for (TouchIcon &icon : icons)
        icon.shown = icon.shown && g_Shown > 0;
    g_Shown = std::max(g_Shown - 1, 0);
    const fsw::vita::Touches touches = fsw::vita::touches();
    const uint32_t now = frame::Count() * frame::StepMs();
    pad.buttons |= g_Icons.update(icons, touches.front, now);
    if (g_Rear.update(touches.rear, now, touchOptions.rearFacing && IsTaken(LEFT_CLICK)))
        pad.buttons |= kL3;
}

void Submit() {
    static HUDIcon s_Icons[ICON_COUNT][3];
    constexpr int LAST = 255;
    const std::array<TouchIcon, ICON_COUNT> icons = GetIcons();
    g_Shown = 8;
    // The HUD's units: 480 from top to bottom, the 4:3 picture's 640 in the middle
    constexpr float UNIT = 480.0f / TouchIcon::kScreenH;
    const float left = 320.0f - 320.0f * GetScreenWide();
    for (size_t i = 0; i < icons.size(); i++) {
        if (!icons[i].shown)
            continue;
        const bool bPressed = g_Icons.icons()[i].pressed;
        const auto parts = prompts::GetTouchPictures(static_cast<int>(i));
        // As the first game's: a dark disc, the ring and the picture; the disc lights and the picture turns white under a finger
        const ZeroColor colours[] = {bPressed ? ZeroColor(0x90ffffff) : ZeroColor(0x78000000), ZeroColor(0xffd8d8d8),
                bPressed ? ZeroColor(0xffffffff) : ZeroColor(0xffd8d8d8)};
        for (size_t part = 0; part < parts.size(); part++) {
            HUDIcon &icon = s_Icons[i][part];
            if (!parts[part] || !icon.Setup(parts[part]))
                continue;
            icon._Pos = ZeroPoint<float>(left + icons[i].x * UNIT, icons[i].y * UNIT);
            icon._Dims = ZeroPoint<float>(2.0f * icons[i].r * UNIT, 2.0f * icons[i].r * UNIT);
            icon._HUDJustifyFlags = 0x22;  // around the middle
            icon._Color = colours[part];
            icon._bManaged = false;
            icon._bVisible = true;
            icon._RenderOrder = LAST;
            g_HUDIconManager->Add(&icon);
        }
    }
}

void Load(const fsw::ini::Document &doc) {
    const auto IsOn = [&](const char *key) {
        const std::string *text = doc.find("controls", key);
        return !text || *text != "0";
    };
    touchOptions.icons = IsOn("touch_icons");
    touchOptions.rearFacing = IsOn("rear_click");
}

void Save(fsw::ini::Document &doc) {
    doc.set("controls", "touch_icons", touchOptions.icons ? "1" : "0");
    doc.set("controls", "rear_click", touchOptions.rearFacing ? "1" : "0");
}

}  // namespace fswth::touch_buttons
