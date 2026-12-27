#include "fswth/ui/menusystem/MenuKeyboard.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/ui/UIMouseCursor.h"
#include "fswth/ui/menueffects/CLegendsUI.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/ControlsMenu.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"
#include "platform/input_frame.h"
#include "platform/window.h"

namespace fswth::menu_keyboard {

using namespace fsw::input;

struct KeyButton {
    SDL_Scancode key;
    uint16_t button;
};
static constexpr KeyButton MENU_KEYS[] = {
    {SDL_SCANCODE_UP, kUp}, {SDL_SCANCODE_DOWN, kDown}, {SDL_SCANCODE_LEFT, kLeft}, {SDL_SCANCODE_RIGHT, kRight},
    {SDL_SCANCODE_RETURN, kCross}, {SDL_SCANCODE_KP_ENTER, kCross}, {SDL_SCANCODE_ESCAPE, kCircle},
    {SDL_SCANCODE_DELETE, kSquare}, {SDL_SCANCODE_TAB, kTriangle}, {SDL_SCANCODE_PAGEUP, kL2},
    {SDL_SCANCODE_PAGEDOWN, kR2},
};
// Films and "press start" between the menus and a mission; a mission has keys of its own (input/InputSysMouse)
static constexpr KeyButton FILM_KEYS[] = {
    {SDL_SCANCODE_SPACE, kCross}, {SDL_SCANCODE_RETURN, kCross}, {SDL_SCANCODE_KP_ENTER, kCross},
    {SDL_SCANCODE_ESCAPE, kStart},
};
static constexpr uint32_t LEFT_BUTTON = 1u << SDL_BUTTON_LEFT, RIGHT_BUTTON = 1u << SDL_BUTTON_RIGHT,
                          MIDDLE_BUTTON = 1u << SDL_BUTTON_MIDDLE;

static KbmState g_Now, g_Last;    // without the held ones
static KbmState g_Held;           // down since before the menu opened or closed
static bool g_bMenu;
static bool g_bInUse = true;
static uint16_t g_Pulse;          // buttons a click stands for, down for one frame
static int g_WheelLast, g_WheelSteps;
static float g_MapZoom, g_MapDragX, g_MapDragY;  // the way still to go

static bool Pressed(int key) {
    return g_Now.key(key) && !g_Last.key(key);
}

static bool Pressed(uint32_t button) {
    return (g_Now.mouseButtons & button) && !(g_Last.mouseButtons & button);
}

bool IsInUse() {
    return g_bInUse;
}

static bool MenuHasInput() {
    return CMenuSystem::IsInited() && CMenuSystem::Get().HasInput();
}

// "Press start": neither a list nor a button of its own
static bool IsStartPage() {
    const enetstate state = CNetState::Get().GetState();
    return state == NETSTATE_XBSTARTMENU || state == NETSTATE_XBCONTROLLERLOST;
}

static bool IsMapPage() {
    const enetstate state = CNetState::Get().GetState();
    return state == NETSTATE_REPORTING || state == NETSTATE_OBJECTIVES;
}

void ControlMap(float &x, float &y, float &zoom) {
    if (!g_bMenu)
        return;
    x += static_cast<float>(g_Now.key(SDL_SCANCODE_D) - g_Now.key(SDL_SCANCODE_A));
    y += static_cast<float>(g_Now.key(SDL_SCANCODE_W) - g_Now.key(SDL_SCANCODE_S));
    // As far in a step as the stick goes at the most, the rest in the next ones
    constexpr float WAY = 22.0f;
    const auto drag = [](float &left, float &axis) {
        const float now = std::clamp(left / WAY, -1.0f, 1.0f);
        if (std::fabs(now) < 0.02f)
            return;
        left -= now * WAY;
        axis += now < 0.0f ? now * 0.5f - 0.5f : now * 0.5f + 0.5f;  // its first half does nothing
    };
    drag(g_MapDragX, x);
    drag(g_MapDragY, y);
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);
    zoom = std::max(zoom, g_MapZoom);
}

void Merge(const KbmState &keys, PadState &pad, bool bOwnPointer) {
    const mission_shells::Focus focus(std::max(player_devices::GetKeyboardPlayer(), 0));
    const bool bMenu = MenuHasInput();
    if (bMenu != g_bMenu) {
        g_bMenu = bMenu;
        g_Held = keys;
        g_Pulse = 0;
        g_WheelSteps = 0;
        g_MapZoom = g_MapDragX = g_MapDragY = 0.0f;
    }
    if (controls_menu::IsWaiting())
        g_Held = keys;
    g_Last = g_Now;
    g_Now = keys;
    for (size_t i = 0; i < std::size(g_Held.keys); i++) {
        g_Held.keys[i] &= keys.keys[i];
        g_Now.keys[i] = static_cast<uint8_t>(keys.keys[i] & ~g_Held.keys[i]);
    }
    g_Held.mouseButtons &= keys.mouseButtons;
    g_Now.mouseButtons = keys.mouseButtons & ~g_Held.mouseButtons;

    uint16_t buttons = 0;
    if (bMenu) {
        for (const KeyButton &key : MENU_KEYS)
            if (g_Now.key(key.key))
                buttons |= key.button;
        if ((buttons & kCross) && IsStartPage())
            buttons |= kStart;
        if (g_Now.mouseButtons & RIGHT_BUTTON)
            buttons |= kCircle;
        if (IsMapPage())
            g_MapZoom = std::clamp(g_MapZoom + 0.25f * static_cast<float>(keys.wheel - g_WheelLast), 0.0f, 1.0f);
        else
            g_WheelSteps = std::clamp(g_WheelSteps + keys.wheel - g_WheelLast, -8, 8);
        if (g_Pulse) {
            buttons |= g_Pulse;
            g_Pulse = 0;
        } else if (g_WheelSteps) {
            // down in one frame, up in the next
            static bool bUp;
            bUp = !bUp;
            if (bUp) {
                buttons |= g_WheelSteps > 0 ? kUp : kDown;
                g_WheelSteps += g_WheelSteps > 0 ? -1 : 1;
            }
        }
    } else if (!mission_mouse::IsInMission()) {
        for (const KeyButton &key : FILM_KEYS)
            if (g_Now.key(key.key))
                buttons |= key.button;
        if (g_Now.mouseButtons & LEFT_BUTTON)
            buttons |= kCross;
    }
    const auto off = [](uint8_t axis) { return axis < 0x40 || axis > 0xc0; };
    mission_mouse::SetState(g_Now, pad.buttons || off(pad.lx) || off(pad.ly) || off(pad.rx) || off(pad.ry), bOwnPointer);
    g_WheelLast = keys.wheel;
    if (pad.buttons || buttons)
        g_bInUse = !pad.buttons;
    pad.buttons |= buttons;
    if (buttons)
        SetPressuresFromButtons(pad);
}

// The place in a picture as one in the menus' 640 x 480, which lie in the middle of a wider picture
static ZeroPoint<int> ToMenu(float x, float y, int width, int height) {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float wide = std::max(static_cast<float>(width) / static_cast<float>(height) * 0.75f, 1.0f);
    const float tall = std::max(static_cast<float>(height) / static_cast<float>(width) * 4.0f / 3.0f, 1.0f);
    return ZeroPoint<int>(static_cast<int>(((x - 0.5f) * wide + 0.5f) * static_cast<float>(pVideo->_Width)),
            static_cast<int>(((y - 0.5f) * tall + 0.5f) * static_cast<float>(pVideo->_Height)));
}

static ZeroPoint<int> ToMenu(float x, float y) {
    int width, height;
    display::TargetSize(width, height);
    return ToMenu(x, y, width, height);
}

// 0 to 1 in the picture
static ZeroVector2 GetPlace(int x, int y) {
    int windowWidth = 0, windowHeight = 0;
    if (SDL_Window *pWindow = fsw::window::handle())
        SDL_GetWindowSize(pWindow, &windowWidth, &windowHeight);
    if (windowWidth <= 0 || windowHeight <= 0)
        display::TargetSize(windowWidth, windowHeight);
    float across = static_cast<float>(x) / static_cast<float>(windowWidth), down = static_cast<float>(y) / static_cast<float>(windowHeight);
    display::ToPicture(across, down);
    return ZeroVector2(across, down);
}

// In the menu that has the input: over the whole display or in a player's window
static ZeroPoint<int> ToOwnMenu(ZeroVector2 place) {
    if (!split_screen::IsActive() || (mission_shells::IsOpen() && !mission_shells::IsInWindow()))
        return ToMenu(place.x, place.y);
    int width, height;
    display::TargetSize(width, height);
    const split_screen::Window window = split_screen::GetWindow(local_players::Current());
    return ToMenu((place.x * static_cast<float>(width) - static_cast<float>(window.x)) / static_cast<float>(window.width),
            (place.y * static_cast<float>(height) - static_cast<float>(window.y)) / static_cast<float>(window.height),
            window.width, window.height);
}

static bool Contains(CUIControl *pControl, const ZeroPoint<int> &at) {
    ZeroVector3 min(1e7f, 1e7f, 1e7f), max(-1e7f, -1e7f, -1e7f);
    pControl->GetExtents(min, max);
    const float x = static_cast<float>(at.x), y = static_cast<float>(at.y);
    const float wider = mission_touch::IsActive() ? 8.0f : 0.0f, higher = wider * 1.5f;  // for a finger
    return x >= min.x - wider && x <= max.x + wider && y >= min.y - higher && y <= max.y + higher;
}

// The button whose picture is in a text below the pointer: "{A} ACCEPT"
static uint16_t FindButton(CUIControl *pControl, const ZeroPoint<int> &at) {
    if (!pControl || !pControl->Visible(0, true))
        return 0;
    if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl); pText && Contains(pText, at)) {
        static constexpr struct {
            char16_t name;
            uint16_t button;
        } BUTTONS[] = {{u'A', kCross}, {u'B', kCircle}, {u'X', kSquare}, {u'Y', kTriangle}, {u'L', kL2}, {u'R', kR2}};
        const wchar *text = LocationGetString(pText->GetKeyCRC());
        for (; text && *text; text++)
            if (text[0] == u'{' && text[1] && text[2] == u'}')
                for (const auto &button : BUTTONS)
                    if (button.name == text[1])
                        return button.button;
    }
    for (auto it = pControl->_ControlList.GetHead(); it; ++it)
        if (const uint16_t button = FindButton(*it, at))
            return button;
    return 0;
}

static void Click(const ZeroPoint<int> &at) {
    CUIMenu *pMenu = CUIMenuManager::Get().GetTopMenu();
    if (IsStartPage()) {
        g_Pulse |= kStart;
    } else if (!pMenu || !globals._bVideoDone) {
        g_Pulse |= kCross;
    } else if (const uint16_t button = FindButton(g_Legends->LegendControl, at) | FindButton(pMenu, at)) {
        g_Pulse |= button;
    } else {
        InputEventDigital event{};
        event._DigitalID = CUIInputSystem::eMouseClick;
        event._Type = 1;
        CMenuSystem::InputDigitalEventCallback(event);
    }
}

static void SendKey(char letter) {
    InputKeyEvent event{};
    event._Type = INPUT_KEY_EVENT_DOWN;
    event._VirtualKey = static_cast<unsigned char>(letter >= 'a' && letter <= 'z' ? letter - 'a' + 'A' : letter);
    event._Char = static_cast<unsigned char>(letter);
    Input::ProcessKeyEvent(event);
}

// Letters where the keyboard's language has them; digits also where they need the shift key
static void SendLetters() {
    if (Pressed(SDL_SCANCODE_BACKSPACE))
        SendKey('\b');
    // The fields that know only capitals make them of the small ones (CUITextEntryControl::TypeChar).
    const bool bShift = g_Now.key(SDL_SCANCODE_LSHIFT) || g_Now.key(SDL_SCANCODE_RSHIFT);
    const bool bCapitals = bShift != ((SDL_GetModState() & KMOD_CAPS) != 0);
    for (int key = SDL_SCANCODE_A; key <= SDL_SCANCODE_SLASH; key++) {
        if (!Pressed(key))
            continue;
        const SDL_Keycode code = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(key));
        char letter = 0;
        if (code >= 'a' && code <= 'z')
            letter = static_cast<char>(bCapitals ? code - 'a' + 'A' : code);
        else if ((code >= '0' && code <= '9') || code == ' ')
            letter = static_cast<char>(code);
        else if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_0)
            letter = "1234567890"[key - SDL_SCANCODE_1];
        else if (key == SDL_SCANCODE_SPACE)
            letter = ' ';
        else if (key <= SDL_SCANCODE_Z && (code == SDLK_UNKNOWN || code > 0x7f))  // no Latin letters at all there
            letter = static_cast<char>((bCapitals ? 'A' : 'a') + key - SDL_SCANCODE_A);
        if (letter)
            SendKey(letter);
    }
    for (int key = SDL_SCANCODE_KP_1; key <= SDL_SCANCODE_KP_0; key++)
        if (Pressed(key))
            SendKey("1234567890"[key - SDL_SCANCODE_KP_1]);
}

void Update() {
    const mission_shells::Focus focus(std::max(player_devices::GetKeyboardPlayer(), 0));
    CUIMouseCursor &cursor = *CUIMouseCursor::Get();
    if (!g_bMenu || !MenuHasInput()) {
        const bool bPointer = mission_mouse::GetUse() == mission_mouse::POINTER;
        cursor.Show(bPointer && !mission_touch::IsActive());
        if (bPointer) {
            float x, y;
            mission_mouse::GetPlace(x, y);
            ZeroPoint<int> at = ToMenu(x, y);
            cursor.SetPos(at.x, at.y);
            mission_mouse::GetPointer(x, y);
            const split_screen::Window window = split_screen::GetWindow(std::max(player_devices::GetKeyboardPlayer(), 0));
            at = ToMenu(x, y, window.width, window.height);
            CUIInputSystem::Get()._mousepos = CUIPoint(at.x, at.y);  // what the radar's icons look at
        }
        return;
    }
    const bool bMoved = g_Now.hasMousePosition && (g_Now.mouseX != g_Last.mouseX || g_Now.mouseY != g_Last.mouseY);
    const bool bDown = g_Now.mouseButtons & LEFT_BUTTON;
    if (std::memcmp(g_Now.keys, g_Last.keys, sizeof g_Now.keys))
        cursor.Show(false);
    if (bMoved || Pressed(LEFT_BUTTON) || Pressed(RIGHT_BUTTON))
        cursor.Show(!mission_touch::IsActive());
    if (g_Now.hasMousePosition) {
        const ZeroVector2 place = GetPlace(g_Now.mouseX, g_Now.mouseY);
        ZeroPoint<int> at = ToOwnMenu(place);
        at.x = std::max(at.x, 0);
        at.y = std::max(at.y, 0);
        if (bMoved && IsMapPage() && (g_Last.mouseButtons & g_Now.mouseButtons & (LEFT_BUTTON | MIDDLE_BUTTON))) {
            const ZeroPoint<int> before = ToOwnMenu(GetPlace(g_Last.mouseX, g_Last.mouseY));
            g_MapDragX -= static_cast<float>(at.x - before.x);
            g_MapDragY += static_cast<float>(at.y - before.y);
        }
        const ZeroPoint<int> shown = ToMenu(place.x, place.y);
        cursor.SetPos(std::max(shown.x, 0), std::max(shown.y, 0));
        CUIInputSystem &input = CUIInputSystem::Get();
        if (Pressed(LEFT_BUTTON)) {
            input._mousepos = CUIPoint(at.x, at.y);
            Click(at);
        } else if (bDown) {  // pulls a slider, and stays on it
            input._mousepos = CUIPoint(at.x, at.y);
            input.SetEvent(CUIInputSystem::eMouseLDown);
        } else if (bMoved) {
            input.SetEvent(CUIInputSystem::eMouseMove, CUIPoint(at.x, at.y));
        }
    }
    SendLetters();
}

}  // namespace fswth::menu_keyboard
