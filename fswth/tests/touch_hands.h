#pragma once
// Hands on the touch screen for a pilot that thinks in a controller's buttons and sticks (pilot.h, FSW_DEV_TOUCH=1): what
// it wants held, they do with fingers on what the screen shows: a button by its picture, a way in a radial menu by
// swiping from its button, a stick by a finger on free screen, a cursor on the ground by pulling the pointer. What the
// screen does not offer is counted: with these controls nobody could do it.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_misc/HUDFloodFill.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/menueffects/CLegendsUI.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth::touch_hands {

using namespace mission_touch;
using fsw::input::PadState;
using fsw::touch::Phase;

inline const ZeroVector3 *g_pGround = nullptr;  // where on the ground the pilot wants the cursor

class Hands {
public:
    int taps = 0, swipes = 0, far = 0;  // far: orders to cells beyond the 15 m that the original marks around a man, for a stick
    std::map<std::pair<int, int>, int> missing;  // mode, button: how often it was wanted and not there
    std::map<std::pair<int, int>, int> done;

    // Before the step in which the pilot wants this
    void Play(const PadState &wanted) {
        const Context &context = Get().GetContext();
        _Step++;
        for (auto it = _Later.begin(); it != _Later.end();)
            if (it->first <= _Step) {
                Send(Phase::Up, it->second);
                it = _Later.erase(it);
            } else {
                ++it;
            }
        const auto pressed = static_cast<uint16_t>(wanted.buttons & ~_Last), released = static_cast<uint16_t>(_Last & ~wanted.buttons);
        _Last = wanted.buttons;
        if (context.screen != Screen::HUD) {
            LetGo();
            if (context.screen == Screen::MENU && pressed)
                TapPage(context, pressed);
            return;
        }
        const float lx = Way(wanted.lx), ly = Way(wanted.ly), rx = Way(wanted.rx), ry = Way(wanted.ry);
        const bool bLeft = std::hypot(lx, ly) > 0.1f, bRight = std::hypot(rx, ry) > 0.1f;
        for (int i = 0; i < 16; i++) {
            const auto bit = static_cast<uint16_t>(1 << i);
            if (pressed & bit)
                Press(context, bit);
            if (released & bit)
                Release(bit);
        }
        const float u = static_cast<float>(context.height) / 100.0f;
        bool bRadial = false;
        for (auto &[bit, held] : _Held)
            if (held.radial) {
                bRadial = true;
                if (bLeft && !held.swiped) {
                    held.swiped = true;
                    swipes++;
                    Move(held.finger, held.finger.x + (std::fabs(lx) > std::fabs(ly) ? std::copysign(14.0f * u, lx) : 0.0f),
                            held.finger.y + (std::fabs(lx) > std::fabs(ly) ? 0.0f : std::copysign(14.0f * u, ly)));
                }
            }
        const Mode mode = context.mode;
        if (bRadial)
            return;
        if ((mode == Mode::TEAM || mode == Mode::VEHICLE) && bLeft) {
            if (_Step - _Opened > 12)
                for (const Button &button : Get().GetButtons())
                    if (button.shown && button.kind == Button::MOVE)
                        Tap(button.place.x, button.place.y), _Opened = _Step;
            if (_Opened != _Step && _Step - _Opened > 12)
                missing[{static_cast<int>(mode), -1}]++;
        }
        if (mode == Mode::CHOICE)
            return Choose(context, lx, ly, bLeft);
        const bool bPointer = mode == Mode::MOVE || mode == Mode::VEHICLE_MOVE || mode == Mode::RADAR || mode == Mode::SPAWN;
        const bool bAim = mode == Mode::SECTOR || mode == Mode::GRENADE || mode == Mode::PRECISION || mode == Mode::VEHICLE_TARGET ||
                mode == Mode::GPS;
        // The first finger on free screen is the pointer's or the aim's, the second the camera's
        if (bPointer && g_pGround)
            PointAtGround(context);
        else if (bPointer)
            Point(context, lx, ly, bLeft || bRight);
        else if (bAim)
            Stick(_Left, context, 0.30f, lx, ly, bLeft || bRight);
        else
            LetGo(_Left);
        Stick(_Right, context, 0.62f, rx, ry, bRight && !(bPointer || bAim) ? true : bRight && _Left.down);
    }

    // On the open map; the space of ZeroVideo
    void TapMap(const ZeroPoint<float> &at) {
        const Context &context = Get().GetContext();
        const ZeroVideo *pVideo = ZeroVideo::GetVideo();
        Tap(at.x / static_cast<float>(pVideo->_Width) * static_cast<float>(context.width),
                at.y / static_cast<float>(pVideo->_Height) * static_cast<float>(context.height));
    }

    // The first finger, as parts of the picture
    std::pair<float, float> GetPointer() const {
        const Context &context = Get().GetContext();
        return {_Left.x / static_cast<float>(context.width), _Left.y / static_cast<float>(context.height)};
    }

    int Tell() const {
        int all = 0;
        for (const auto &[what, count] : done)
            std::printf("touch: mode %d, button %04x: %d times\n", what.first, static_cast<unsigned>(what.second), count);
        for (const auto &[what, count] : missing) {
            std::printf("touch: mode %d has no button %04x, wanted %d times\n", what.first, static_cast<unsigned>(what.second & 0xffff), count);
            all += count;
        }
        std::printf("touch: %d taps, %d swipes, %d orders beyond a stick's 15 m\n", taps, swipes, far);
        return all;
    }

private:
    struct Finger {
        int64_t id = 0;
        float x = 0.0f, y = 0.0f;
        bool down = false;
    };
    struct Held {
        Finger finger;
        bool radial = false, swiped = false, latch = false;
    };

    static float Way(uint8_t value) {
        return std::clamp((static_cast<float>(value) - 128.0f) / 127.0f, -1.0f, 1.0f);
    }
    static void Send(Phase phase, const Finger &finger) {
        fsw::touch::push({phase, finger.id, finger.x, finger.y});
    }
    Finger Down(float x, float y) {
        Finger finger{++_Id, x, y, true};
        Send(Phase::Down, finger);
        return finger;
    }
    static void Move(Finger &finger, float x, float y) {
        finger.x = x;
        finger.y = y;
        Send(Phase::Move, finger);
    }
    static void LetGo(Finger &finger) {
        if (finger.down)
            Send(Phase::Up, finger);
        finger.down = false;
    }
    void LetGo() {
        LetGo(_Left);
        LetGo(_Right);
        for (auto &[bit, held] : _Held)
            LetGo(held.finger);
        _Held.clear();
    }
    void Tap(float x, float y) {
        _Later.emplace_back(_Step + 2, Down(x, y));
        taps++;
    }

    static bool IsFar() {
        HUDFloodFill fill = *g_HUDFloodFill;
        fill._RadiusSq = s_MaxFloodfillDist * s_MaxFloodfillDist;
        CAICell *pCell = MovementCursor()._PresentLocationData._pCell;
        return pCell && !fill.IsCellCloseEnough(pCell);
    }

    void Press(const Context &context, uint16_t bit) {
        static constexpr uint16_t ARMS[] = {fsw::input::kUp, fsw::input::kRight, fsw::input::kDown, fsw::input::kLeft};
        const auto what = std::pair(static_cast<int>(context.mode), static_cast<int>(bit));
        for (size_t i = 0; i < 4; i++)
            if (bit == ARMS[i]) {
                const fsw::touch::Place &at = context.soldiers[i];
                if (at.r <= 0.0f) {
                    missing[what]++;
                    return;
                }
                done[what]++;
                return Tap(at.x, at.y);
            }
        for (const Button &button : Get().GetButtons()) {
            if (!button.shown || button.bit != bit || button.kind == Button::MOVE)
                continue;
            done[what]++;
            if (context.mode == Mode::MOVE && bit == fsw::input::kCross)
                far += IsFar();
            if (button.kind == Button::LATCH) {
                Tap(button.place.x, button.place.y);
                _Held[bit] = {.latch = true};
                return;
            }
            _Held[bit] = {Down(button.place.x, button.place.y), button.radial};
            taps++;
            return;
        }
        missing[what]++;
    }
    void Release(uint16_t bit) {
        const auto it = _Held.find(bit);
        if (it == _Held.end())
            return;
        if (it->second.latch) {
            for (const Button &button : Get().GetButtons())
                if (button.shown && button.bit == bit && button.kind == Button::LATCH) {
                    Tap(button.place.x, button.place.y);
                    break;
                }
        } else {
            LetGo(it->second.finger);
        }
        _Held.erase(it);
    }

    // Free screen near this part of it: no button, no soldier
    static std::pair<float, float> Free(const Context &context, float x) {
        const float r = fsw::touch::StickRadius(context.height) * 0.5f;
        for (const float y : {0.45f, 0.35f, 0.55f, 0.25f})
            for (const float aside : {0.0f, 0.06f, -0.06f}) {
                const float px = (x + aside) * static_cast<float>(context.width), py = y * static_cast<float>(context.height);
                const auto is = [&](const fsw::touch::Place &at) { return std::hypot(at.x - px, at.y - py) < at.r * 1.2f + r; };
                if (std::none_of(context.soldiers.begin(), context.soldiers.end(), is) &&
                        std::none_of(Get().GetButtons().begin(), Get().GetButtons().end(), [&](const Button &b) { return b.shown && is(b.place); }))
                    return {px, py};
            }
        return {x * static_cast<float>(context.width), 0.45f * static_cast<float>(context.height)};
    }
    void Stick(Finger &finger, const Context &context, float side, float x, float y, bool bWanted) {
        if (!bWanted)
            return LetGo(finger);
        if (!finger.down) {
            const auto [px, py] = Free(context, side);
            finger = Down(px, py);
            (&finger == &_Left ? _LeftX : _RightX) = px;
            (&finger == &_Left ? _LeftY : _RightY) = py;
            return;
        }
        const float r = fsw::touch::StickRadius(context.height);
        Move(finger, (&finger == &_Left ? _LeftX : _RightX) + x * r, (&finger == &_Left ? _LeftY : _RightY) + y * r);
    }
    void Point(const Context &context, float x, float y, bool bWanted) {
        if (!bWanted)
            return LetGo(_Left);
        const float width = static_cast<float>(context.width), height = static_cast<float>(context.height);
        if (!_Left.down) {
            float px, py;
            mission_mouse::GetPlace(px, py);
            // not on a button: from the free place beside it
            px = std::clamp(px * width, 0.2f * width, 0.72f * width);
            py = std::clamp(py * height, 0.2f * height, 0.62f * height);
            _Left = Down(px, py);
            return;
        }
        // The cursors go slower the less the stick is pushed; a finger does it with small ways
        const auto way = [&](float value) {
            const float push = std::max(std::fabs(value) - 0.5f, 0.0f) * 2.0f;
            return std::copysign(push * push * 0.022f * height, value);
        };
        Move(_Left, std::clamp(_Left.x + way(x), 0.02f * width, 0.98f * width), std::clamp(_Left.y + way(y), 0.02f * height, 0.98f * height));
    }
    // As a person does it: the finger onto the place itself, where the picture shows it; else the camera first
    void PointAtGround(const Context &context) {
        ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera;
        const ZeroMatrix &world = pCamera->_WorldMtx, projection = pCamera->GetProjMatrix();
        const ZeroVector3 way = *g_pGround - ZeroVector3(world.posit___);
        const auto along = [&](const ZeroVector3 &axis) { return way.x * axis.x + way.y * axis.y + way.z * axis.z; };
        const float width = static_cast<float>(context.width), height = static_cast<float>(context.height);
        const float depth = std::max(along(ZeroVector3(world.front___)), 0.01f);
        const float x = (along(ZeroVector3(world.right___)) / depth * projection.right___.x + 1.0f) * 0.5f * width;
        const float y = (1.0f - along(ZeroVector3(world.up___)) / depth * projection.up___.y) * 0.5f * height;
        if (x < 0.0f || y < 0.0f || x > width || y > height) {
            if (!_Left.down) {  // the second finger is the camera's
                const auto [px, py] = Free(context, 0.5f);
                _Left = Down(px, py);
            }
            return;
        }
        if (!_Left.down) {
            const auto is = [&](const fsw::touch::Place &at) { return std::hypot(at.x - x, at.y - y) < at.r * 1.2f; };
            const bool bFree = std::none_of(context.soldiers.begin(), context.soldiers.end(), is) &&
                    std::none_of(Get().GetButtons().begin(), Get().GetButtons().end(), [&](const Button &b) { return b.shown && is(b.place); });
            const auto [px, py] = bFree ? std::pair(x, y) : Free(context, 0.5f);
            _Left = Down(px, py);
            return;
        }
        const float far = std::hypot(x - _Left.x, y - _Left.y), most = 0.06f * height, part = far > most ? most / far : 1.0f;
        Move(_Left, _Left.x + (x - _Left.x) * part, _Left.y + (y - _Left.y) * part);
    }
    // The menu a toggle opened: the finger's way from the picture's middle, let go to take it
    void Choose(const Context &context, float x, float y, bool bWanted) {
        if (!bWanted)
            return LetGo(_Left);
        const float middleX = static_cast<float>(context.width) * 0.5f, middleY = static_cast<float>(context.height) * 0.5f,
                    r = static_cast<float>(context.height) * 0.12f;
        if (!_Left.down)
            _Left = Down(middleX + x * r, middleY + y * r);
        else
            Move(_Left, middleX + x * r, middleY + y * r);
    }

    // On a page: the text that names the button, or the page itself
    static CUIStaticTextControl *Find(CUIControl *pControl, char16_t name) {
        if (!pControl || !pControl->Visible(0, true))
            return nullptr;
        if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl))
            for (const wchar *text = LocationGetString(pText->GetKeyCRC()); text && *text; text++)
                if (text[0] == u'{' && text[1] == name && text[2] == u'}')
                    return pText;
        for (auto it = pControl->_ControlList.GetHead(); it; ++it)
            if (CUIStaticTextControl *pText = Find(*it, name))
                return pText;
        return nullptr;
    }
    void TapPage(const Context &context, uint16_t pressed) {
        const char16_t name = pressed & fsw::input::kCross ? u'A' : pressed & fsw::input::kCircle ? u'B' : 0;
        float x = static_cast<float>(context.width) * 0.5f, y = static_cast<float>(context.height) * 0.45f;
        CUIStaticTextControl *pText = name ? Find(g_Legends->LegendControl, name) : nullptr;
        if (!pText && name)
            pText = Find(CUIMenuManager::Get().GetTopMenu(), name);
        if (pText) {
            ZeroVector3 min(1e7f, 1e7f, 1e7f), max(-1e7f, -1e7f, -1e7f);
            pText->GetExtents(min, max);
            const ZeroVideo *pVideo = ZeroVideo::GetVideo();
            const float scale = std::min(static_cast<float>(context.width) / 640.0f, static_cast<float>(context.height) / 480.0f);
            x += ((min.x + max.x) * 0.5f / static_cast<float>(pVideo->_Width) - 0.5f) * 640.0f * scale;
            y = static_cast<float>(context.height) * 0.5f + ((min.y + max.y) * 0.5f / static_cast<float>(pVideo->_Height) - 0.5f) * 480.0f * scale;
        }
        Tap(x, y);
    }

    std::map<uint16_t, Held> _Held;
    std::vector<std::pair<int, Finger>> _Later;
    Finger _Left, _Right;
    float _LeftX = 0.0f, _LeftY = 0.0f, _RightX = 0.0f, _RightY = 0.0f;
    uint16_t _Last = 0;
    int _Step = 0, _Opened = -100;
    int64_t _Id = 100;
};

inline Hands g_Hands;
inline bool g_bOn = false;
inline float g_Reach = 0.0f;  // sends the men this far at once, where the picture shows the way, instead of as far as a stick's pilot

}  // namespace fswth::touch_hands
