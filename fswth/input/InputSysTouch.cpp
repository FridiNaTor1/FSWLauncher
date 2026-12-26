#include "fswth/input/InputSysTouch.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>

#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/runtime/prompts.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "platform/pad.h"
#include "platform/window.h"

namespace fswth::mission_touch {

using namespace fsw::touch;
using namespace fsw::input;

bool g_bHints = true;

// The controller's buttons as the original names them
static constexpr uint16_t A = kCross, B = kCircle, X = kSquare, Y = kTriangle, ZOOM = kL2, SHOT = kR2, TEAM1 = kR1, TEAM2 = kL1,
                          TYPE = kL3, REPORTS = kSelect;
static constexpr uint16_t ARMS[] = {kUp, kRight, kDown, kLeft};  // the D-pad's soldiers

// ---- Controls

void Controls::Reset() {
    *this = Controls();
}

// A toggle that the game did not take, or has ended, lets go
void Controls::Latch::Settle(bool state, float dt) {
    wait = on && !state ? wait + dt : 0.0f;
    if (wait > 1.2f) {
        on = false;
        wait = 0.0f;
    }
}

void Controls::Layout() {
    const Context &c = _Context;
    const View view = c.screen == Screen::CUTSCENE ? View::Cutscene
                    : c.mode == Mode::GPS          ? View::Map
                                                   : View::Buttons;
    auto places = Places(c.width, c.height, c.hudLeft, c.hudRight, view);
    // Without a wide strip at the side: this game's lessons and objectives fill the top, so these two go to the right edge
    if (const float u = static_cast<float>(c.height) / 100.0f, w = static_cast<float>(c.width);
            view == View::Buttons && std::min(c.hudLeft, w - c.hudRight) < 30.0f * u) {
        places[kPause] = {w - 11.0f * u, 34.5f * u, 5.5f * u};
        places[kGps] = {w - 31.0f * u, 36.0f * u, 5.5f * u};
    }
    for (size_t i = 0; i < _Buttons.size(); i++) {
        _Buttons[i] = {};
        _Buttons[i].place = places[i];
    }
    const auto set = [&](int slot, Icon icon, uint16_t bit, bool bRadial = false, bool bLit = false) {
        Button &button = _Buttons[static_cast<size_t>(slot)];
        button.shown = true;
        button.icon = icon;
        button.bit = bit;
        button.radial = bRadial;
        button.lit = bLit;
    };
    const auto latch = [&](int slot, Icon icon, uint16_t bit, bool bLit) {
        set(slot, icon, bit, false, bLit);
        _Buttons[static_cast<size_t>(slot)].kind = Button::LATCH;
    };
    const auto move = [&] {
        set(kBig, Icon::Move, 0);
        _Buttons[kBig].kind = Button::MOVE;
    };
    if (c.screen != Screen::HUD && c.screen != Screen::CUTSCENE)
        return;
    set(kPause, Icon::Pause, kStart);
    if (c.screen == Screen::CUTSCENE)
        return;
    const Icon one = Own(OwnIcon::One), two = Own(OwnIcon::Two), go = Own(OwnIcon::Go), map = Own(OwnIcon::TeamMap);
    const auto pair = [&](bool bShown) {
        if (bShown) {
            set(kSpecial, one, TEAM1, !c.opFor);
            set(kGps, two, TEAM2, !c.opFor);
        }
    };
    if (c.mode != Mode::REPLAY)
        set(kReport, Icon::Report, REPORTS);
    if (c.mode != Mode::GPS && c.mode != Mode::CHOICE)
        latch(kZoom, Icon::Zoom, ZOOM, c.zoomed);
    switch (c.mode) {
    case Mode::TEAM:
        move();
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::StopCover, B, true);
        set(kTeam, map, Y);
        set(kFace, Own(OwnIcon::FaceReload), A, true);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        pair(c.opFor);
        break;
    case Mode::MOVE:
        set(kBig, go, A, true, true);
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::StopCover, B, true);
        set(kTeam, map, Y);
        set(kFace, Own(OwnIcon::Units), TYPE);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        pair(true);
        break;
    case Mode::SECTOR:
        set(kBig, Icon::FireSuppress, A, true, true);
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::Back, B, true);
        set(kTeam, map, Y);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        pair(true);
        break;
    case Mode::GRENADE:
        set(kBig, Icon::Throw, A, true, true);
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::Back, B);
        set(kTeam, map, Y);
        set(kFace, Own(OwnIcon::Axis), TYPE);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        pair(c.opFor);
        break;
    case Mode::PRECISION:
        set(kBig, Icon::Fire, A, false, true);
        latch(kStop, Icon::Back, SHOT, true);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, true);
        break;
    case Mode::VEHICLE:
        move();
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::StopCover, B);
        set(kTeam, map, Y);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        break;
    case Mode::VEHICLE_MOVE:
        set(kBig, go, A, false, true);
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::Back, B);
        set(kTeam, map, Y);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        break;
    case Mode::VEHICLE_TARGET:
        set(kBig, Icon::Fire, A, false, true);
        set(kAim, Icon::Aim, X, true);
        set(kStop, Icon::Back, B);
        set(kTeam, map, Y);
        latch(kSoldier, Own(OwnIcon::Shot), SHOT, false);
        break;
    case Mode::RADAR:
        set(kBig, go, A, false, true);
        set(kStop, Icon::Back, B);
        latch(kTeam, map, Y, true);
        if (c.opFor)
            set(kFace, Own(OwnIcon::Units), TYPE);
        break;
    case Mode::SPAWN:
        set(kBig, go, A, false, true);
        set(kStop, Icon::Back, B);
        set(kTeam, map, Y);
        break;
    case Mode::GPS:
        set(kAim, Icon::Recon, X);
        set(kStop, Icon::Back, B);
        break;
    case Mode::CHOICE:
        set(kBig, go, A, false, true);
        set(kStop, Icon::Back, B);
        pair(!c.opFor);
        _Buttons[kSpecial].radial = _Buttons[kGps].radial = false;
        break;
    case Mode::WATCH:
        set(kTeam, map, Y);
        break;
    case Mode::REPLAY:
        set(kBig, Icon::Pause, A, false, true);
        set(kPause, go, kStart);
        set(kStop, Icon::Back, B);
        set(kTeam, map, Y);
        set(kAim, Icon::Page, X);
        break;
    }
    if (c.zoomed) {
        // the zoom is for looking and shooting; the rest needs it off first, as in the first game
        const bool bAims = c.mode == Mode::SECTOR || c.mode == Mode::GRENADE || c.mode == Mode::PRECISION ||
                c.mode == Mode::VEHICLE_TARGET;
        for (int i = 0; i < kSlots; i++)
            if (i != kZoom && i != kPause && i != kAim && i != kSoldier && !(bAims && (i == kBig || i == kStop)) &&
                    c.mode != Mode::RADAR && c.mode != Mode::SPAWN && c.mode != Mode::REPLAY)
                _Buttons[static_cast<size_t>(i)].shown = false;
    }
}

bool Controls::IsTaken(Role role) const {
    return std::any_of(_Fingers.begin(), _Fingers.end(), [role](const Finger &f) { return f.role == role; });
}

// A finger on free screen
Controls::Role Controls::FreeRole() const {
    switch (_Context.mode) {
    case Mode::MOVE:
    case Mode::VEHICLE_MOVE:
    case Mode::RADAR:
    case Mode::SPAWN:
        if (!IsTaken(Role::POINTER))
            return Role::POINTER;
        break;
    case Mode::SECTOR:
    case Mode::GRENADE:
    case Mode::PRECISION:
    case Mode::VEHICLE_TARGET:
    case Mode::GPS:
        if (!IsTaken(Role::LEFT_STICK))
            return Role::LEFT_STICK;
        break;
    case Mode::CHOICE:
        return IsTaken(Role::CHOICE) ? Role::NONE : Role::CHOICE;
    default:
        break;
    }
    return IsTaken(Role::RIGHT_STICK) ? Role::NONE : Role::RIGHT_STICK;
}

// One of the four ways, or none this near
static void GetWay(float dx, float dy, float least, int &x, int &y) {
    x = y = 0;
    if (std::hypot(dx, dy) < least)
        return;
    if (std::fabs(dx) > std::fabs(dy))
        x = dx < 0.0f ? -1 : 1;
    else
        y = dy < 0.0f ? -1 : 1;
}

Output Controls::Update(const Context &context, const std::vector<Event> &events, float dt) {
    // Steps in which a menu sees a way before it is chosen (HUDRadialMenu::SetDesiredDir waits for two)
    constexpr int SEEN = 4, PATIENCE = 12;
    Output out;
    const Context last = _Context;
    // The button that holds a radial menu open stays what it was, though the order's state is already over
    const bool bHeld = context.radial && (_KeepBit || std::any_of(_Fingers.begin(), _Fingers.end(), [](const Finger &f) {
        return f.role == Role::BUTTON && f.bit;
    }));
    if (!bHeld && (context.screen != last.screen || context.mode != last.mode))
        for (Finger &f : _Fingers)
            if (context.screen != last.screen || f.role == Role::POINTER || f.role == Role::BUTTON || f.role == Role::CHOICE)
                f.role = Role::NONE;
    if (context.screen != Screen::HUD) {
        _Zoom = _Shot = {};
        _bMap = false;
        _KeepBit = 0;
        _KeepSteps = _ClickSteps = _WaySteps = _WayX = _WayY = 0;
    }
    if (context.mode == Mode::RADAR && last.mode != Mode::RADAR)
        _bMap = true;
    else if (context.mode != Mode::RADAR)
        _bMap = false;
    _Context = context;
    if (!bHeld)
        Layout();
    if (context.screen != Screen::MENU)
        _Menu.Clear();
    const float u = static_cast<float>(context.height) / 100.0f;

    uint16_t tapped = 0;
    for (const Event &e : events) {
        auto it = std::find_if(_Fingers.begin(), _Fingers.end(), [&](const Finger &f) { return f.id == e.finger; });
        if (e.phase == Phase::Down) {
            if (it != _Fingers.end())
                _Fingers.erase(it);
            Finger f{e.finger, Role::NONE, -1, 0, e.x, e.y, e.x, e.y, true};
            if (context.screen == Screen::MENU) {
                // one pointer: the newest finger is it
                for (Finger &other : _Fingers)
                    if (other.role == Role::MENU) {
                        _Menu.Up(other.x, other.y);
                        other.role = Role::NONE;
                    }
                f.role = Role::MENU;
                _Menu.Down(e.x, e.y);
            } else if (context.screen != Screen::NONE) {
                float best = 1e9f;
                for (int i = 0; i < kSlots; i++) {
                    const Button &button = _Buttons[static_cast<size_t>(i)];
                    const float way = std::hypot(e.x - button.place.x, e.y - button.place.y);
                    if (button.shown && way <= button.place.r * 1.15f && way < best) {
                        f.slot = i;
                        best = way;
                    }
                }
                if (f.slot >= 0) {
                    const Button &button = _Buttons[static_cast<size_t>(f.slot)];
                    f.role = Role::BUTTON;
                    if (button.kind == Button::HOLD) {
                        f.bit = button.bit;
                        if (button.radial && !bHeld && !_KeepBit)
                            _WaySteps = _WayX = _WayY = 0;
                    } else if (button.kind == Button::LATCH) {
                        if (button.bit == Y) {
                            _bMap = false;
                        } else {
                            Latch &latch = button.bit == ZOOM ? _Zoom : _Shot;
                            latch.on = !(latch.on || button.lit);
                            latch.wait = 0.0f;
                        }
                    }
                } else if (context.screen == Screen::HUD) {
                    for (size_t i = 0; i < context.soldiers.size() && !f.bit; i++)
                        if (const Place &at = context.soldiers[i]; std::hypot(e.x - at.x, e.y - at.y) < at.r)
                            f.bit = ARMS[i];
                    f.role = f.bit ? Role::SOLDIER : FreeRole();
                }
            }
            _Fingers.push_back(f);
            continue;
        }
        if (it == _Fingers.end())
            continue;
        it->x = e.x;
        it->y = e.y;
        if (it->role == Role::MENU && e.phase == Phase::Move)
            _Menu.Move(e.x, e.y);
        if (e.phase != Phase::Up)
            continue;
        switch (it->role) {
        case Role::MENU:
            _Menu.Up(e.x, e.y);
            break;
        case Role::BUTTON: {
            const Button &button = _Buttons[static_cast<size_t>(it->slot)];
            if (button.kind == Button::MOVE && button.shown)
                out.move = true;
            int x, y;
            GetWay(it->x - it->x0, it->y - it->y0, 5.0f * u, x, y);
            if (it->bit && button.radial && (x || y) && (_WaySteps < SEEN || x != _WayX || y != _WayY)) {
                // a quick swipe: the button stays down until the menu has seen the way
                if (x != _WayX || y != _WayY)
                    _WaySteps = 0;
                _WayX = x;
                _WayY = y;
                _KeepBit = it->bit;
                _KeepSteps = PATIENCE;
            } else if (it->fresh) {
                tapped |= it->bit;
            }
            break;
        }
        case Role::SOLDIER:
            if (it->fresh)
                tapped |= it->bit;
            break;
        case Role::POINTER:
            _PointerX = e.x;
            _PointerY = e.y;
            out.pointer = true;
            if ((context.mode == Mode::RADAR || context.mode == Mode::SPAWN) && std::hypot(e.x - it->x0, e.y - it->y0) < 4.0f * u)
                _ClickSteps = 3;
            break;
        case Role::CHOICE: {
            int x, y;
            GetWay(e.x - static_cast<float>(context.width) * 0.5f, e.y - static_cast<float>(context.height) * 0.5f, 5.0f * u, x, y);
            if (x || y) {
                if (x != _WayX || y != _WayY)
                    _WaySteps = 0;
                _WayX = x;
                _WayY = y;
                _KeepSteps = PATIENCE;
            }
            break;
        }
        default:
            break;
        }
        _Fingers.erase(it);
    }

    _Zoom.Settle(context.zoomed, dt);
    _Shot.Settle(context.precision, dt);
    std::array<bool, kSlots> pressed{};
    out.buttons = tapped;
    bool bButton = tapped != 0 || _KeepBit;
    for (const Finger &f : _Fingers) {
        switch (f.role) {
        case Role::BUTTON: {
            const Button &button = _Buttons[static_cast<size_t>(f.slot)];
            if (!button.shown)
                break;
            pressed[static_cast<size_t>(f.slot)] = bButton = true;
            out.buttons |= f.bit;
            if (button.radial && f.bit && !_KeepBit) {
                int x, y;
                GetWay(f.x - f.x0, f.y - f.y0, 5.0f * u, x, y);
                if ((x || y) && (x != _WayX || y != _WayY)) {
                    _WayX = x;
                    _WayY = y;
                    _WaySteps = 0;
                }
            }
            break;
        }
        case Role::SOLDIER:
            out.buttons |= f.bit;
            break;
        case Role::POINTER:
            _PointerX = f.x;
            _PointerY = f.y;
            out.pointer = true;
            break;
        case Role::CHOICE:
            GetWay(f.x - static_cast<float>(context.width) * 0.5f, f.y - static_cast<float>(context.height) * 0.5f, 5.0f * u, _WayX, _WayY);
            break;
        case Role::LEFT_STICK:
        case Role::RIGHT_STICK: {
            const StickValue value = Read({f.x0, f.y0, f.x, f.y, StickRadius(context.height)});
            (f.role == Role::LEFT_STICK ? out.lx : out.rx) = StickByte(value.x);
            (f.role == Role::LEFT_STICK ? out.ly : out.ry) = StickByte(value.y);
            break;
        }
        default:
            break;
        }
    }
    // The menu's way, only while there is a menu: else the stick would open the cursor
    if (_KeepBit) {
        out.buttons |= _KeepBit;
        if (--_KeepSteps <= 0 || _WaySteps >= SEEN)
            _KeepBit = 0;
    } else if (_KeepSteps > 0) {  // chosen by a finger on the picture: then A
        _KeepSteps--;
        if (_WaySteps >= SEEN) {
            out.buttons |= A;
            _KeepSteps = 0;
        }
    }
    if ((context.radial || context.mode == Mode::CHOICE) && (_WayX || _WayY)) {
        _WaySteps++;
        out.lx = StickByte(static_cast<float>(_WayX));
        out.ly = StickByte(static_cast<float>(_WayY));
    }
    if (!context.radial && context.mode != Mode::CHOICE && !_KeepBit && !IsTaken(Role::BUTTON))
        _WayX = _WayY = _WaySteps = 0;
    // An order is for the place that was seen when its button was pressed
    if (bButton)
        out.pointer = false;
    out.x = _PointerX;
    out.y = _PointerY;
    if (_ClickSteps > 0 && --_ClickSteps == 0)
        out.click = true;
    if (const MenuPointer::State menu = _Menu.Step(); menu.active) {
        out.mouse = true;
        out.mouseDown = menu.down;
        out.x = menu.x;
        out.y = menu.y;
    }
    for (size_t i = 0; i < _Held.size(); i++)
        _Held[i] = pressed[i] ? _Held[i] + dt : 0.0f;
    for (Finger &f : _Fingers)
        f.fresh = false;
    if (_Zoom.on)
        out.buttons |= ZOOM;
    if (_Shot.on)
        out.buttons |= SHOT;
    if (_bMap)
        out.buttons |= Y;
    return out;
}

bool Controls::HasButton(uint16_t padBit) const {
    return std::any_of(_Buttons.begin(), _Buttons.end(), [padBit](const Button &button) { return button.shown && button.bit == padBit; });
}

std::vector<Stick> Controls::GetSticks() const {
    std::vector<Stick> sticks;
    for (const Finger &f : _Fingers)
        if (f.role == Role::LEFT_STICK || f.role == Role::RIGHT_STICK)
            sticks.push_back({f.x0, f.y0, f.x, f.y, StickRadius(_Context.height)});
    return sticks;
}

// ---- in the game

static Controls g_Controls;
static Output g_Out;
static Pointer g_Pointer;
static bool g_bActive;
static float g_Time;

Controls &Get() {
    return g_Controls;
}

bool IsActive() {
    return g_bActive;
}

const Pointer &GetPointer() {
    return g_Pointer;
}

bool IsMoveDown() {
    return g_Out.move;
}

bool IsClickDown() {
    return g_Out.click;
}

static void GetSize(int &width, int &height) {
    width = height = 0;
    if (SDL_Window *pWindow = fsw::window::handle())
        SDL_GetWindowSize(pWindow, &width, &height);
    if (width <= 0 || height <= 0)
        display::TargetSize(width, height);
}

// The menus' 640 x 480 lie in the middle of the picture
static float GetScale(const Context &c) {
    return std::min(static_cast<float>(c.width) / 640.0f, static_cast<float>(c.height) / 480.0f);
}

static Mode GetMode() {
    const HUDStateMachine &machine = *g_HUDStateMachine;
    const HUDState *pState = machine._pState;
    if (CReplayDisplay::Get().IsActive())
        return Mode::REPLAY;
    if (pState == &machine._HUDStateTeamMovementCursor)
        return Mode::MOVE;
    if (pState == &machine._HUDStateTeamTargetSector)
        return Mode::SECTOR;
    if (pState == &machine._HUDStateGrenade)
        return Mode::GRENADE;
    if (pState == &machine._HUDStatePrecision || pState == &machine._HUDStateVehiclePrecision)
        return Mode::PRECISION;
    if (pState == &machine._HUDStateVehicleInactive)
        return Mode::VEHICLE;
    if (pState == &machine._HUDStateVehicleMove)
        return Mode::VEHICLE_MOVE;
    if (pState == &machine._HUDStateVehicleTarget || pState == &machine._HUDStateVehicleTargetSmoke)
        return Mode::VEHICLE_TARGET;
    if (g_HUDRadar->_bVisible || pState == &machine._HUDStateTeamRadar || pState == &machine._HUDStateVehicleRadar)
        return g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH ? Mode::RADAR : Mode::SPAWN;
    if (pState == &machine._HUDStateGPS)
        return Mode::GPS;
    if (pState == &machine._HUDStateTeamSpectator || pState == &machine._HUDStateVehicleSpectator)
        return Mode::WATCH;
    return Mode::TEAM;
}

static Context GetContext() {
    Context c;
    GetSize(c.width, c.height);
    const float scale = GetScale(c), middle = static_cast<float>(c.width) * 0.5f;
    c.hudLeft = middle - 320.0f * scale;
    c.hudRight = middle + 320.0f * scale;
    c.screen = Screen::MENU;
    if (!mission_mouse::IsInMission())
        return c;
    const CCinematicManager &cinematic = CCinematicManager::Get();
    if (!CReplayDisplay::Get().IsActive() && ((cinematic._Border > 0.0f && cinematic._BorderDelta >= 0.0f) ||
            CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) || CScriptManager::Get()._bGameOver)) {
        c.screen = Screen::CUTSCENE;
        return c;
    }
    c.screen = Screen::HUD;
    c.mode = GetMode();
    c.zoomed = g_CameraManager->_CameraMain._bZoom && c.mode != Mode::PRECISION;
    c.precision = c.mode == Mode::PRECISION;
    c.radial = g_HUDRadialMenu->_bEnabled && g_HUDRadialMenu->_bMonitorButton;
    if (g_HUDRadialMenu->_bEnabled && !c.radial)
        c.mode = Mode::CHOICE;
    const CFaction *pFaction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    c.opFor = pFaction && !pFaction->_bUseSquadInterface;
    const CHUDDPad &pad = CHUDDPad::Get();
    if (!pad._hide && !CHUDCmd::Get().IsFlag(CHUDCmd::HIDE_DPAD_GUIDES))
        for (size_t i = 0; i < c.soldiers.size(); i++) {
            const HUDIcon &icon = pad._iconDirNWSE[i]._Back._Icon;
            if (!icon._bVisible)
                continue;
            // a finger is not a mouse: around the picture too
            c.soldiers[i] = {middle + (icon._Pos.x - 320.0f) * scale,
                    static_cast<float>(c.height) * 0.5f + (icon._Pos.y - 240.0f) * scale,
                    std::max(icon._Dims.x * 0.5f * scale, static_cast<float>(c.height) * 0.05f)};
        }
    return c;
}

void SetInput(InputFrame &input, float dt) {
    const bool bActive = fsw::touch::enabled() && fsw::pad::touchActive() && player_devices::Get().empty() &&
            local_players::Count() == 1;
    const std::vector<Event> events = fsw::touch::take();
    if (bActive != g_bActive)
        g_Controls.Reset();
    g_bActive = bActive;
    g_Out = {};
    g_Pointer.finger = false;
    if (!bActive)
        return;
    g_Time += dt;
    const Context context = GetContext();
    g_Out = g_Controls.Update(context, events, dt);
    if (g_Out.pointer || g_Out.click) {
        g_Pointer = {g_Out.pointer, g_Out.x / static_cast<float>(context.width), g_Out.y / static_cast<float>(context.height)};
    }
    PadState &pad = input.pad[0];
    pad.connected = true;
    pad.buttons |= g_Out.buttons;
    if (g_Out.lx >= 0) {
        pad.lx = static_cast<uint8_t>(g_Out.lx);
        pad.ly = static_cast<uint8_t>(g_Out.ly);
    }
    if (g_Out.rx >= 0) {
        pad.rx = static_cast<uint8_t>(g_Out.rx);
        pad.ry = static_cast<uint8_t>(g_Out.ry);
    }
    SetPressuresFromButtons(pad);
    if (g_Out.mouse) {
        input.kbm.mouseX = static_cast<int32_t>(g_Out.x);
        input.kbm.mouseY = static_cast<int32_t>(g_Out.y);
        input.kbm.hasMousePosition = true;
    }
    input.kbm.mouseButtons = g_Out.mouseDown ? 1u << SDL_BUTTON_LEFT : 0;
}

ZeroTexGroup *GetPicture(uint16_t padBit) {
    // where the button is not on the screen now
    static constexpr struct {
        uint16_t bit;
        Icon icon;
    } OTHERS[] = {{A, Own(OwnIcon::Go)}, {B, Icon::StopCover}, {X, Icon::Aim}, {Y, Own(OwnIcon::TeamMap)}, {ZOOM, Icon::Zoom},
            {SHOT, Own(OwnIcon::Shot)}, {TEAM1, Own(OwnIcon::One)}, {TEAM2, Own(OwnIcon::Two)}, {TYPE, Own(OwnIcon::Units)},
            {REPORTS, Icon::Report}, {kStart, Icon::Pause}};
    for (const Button &button : g_Controls.GetButtons())
        if (button.shown && button.bit == padBit)
            return prompts::GetTouchPicture(button.icon, true);
    for (const auto &other : OTHERS)
        if (other.bit == padBit)
            return prompts::GetTouchPicture(other.icon, true);
    return GetFinger();
}

ZeroTexGroup *GetFinger() {
    return prompts::GetTouchPicture(Icon::Finger, true);
}

ZeroTexGroup *GetMove() {
    return prompts::GetTouchPicture(Icon::Move, true);
}

// The slots the lesson's text speaks of, and behind them the D-pad's four soldiers
static uint32_t GetWanted() {
    if (!g_bHints)
        return 0;
    uint32_t wanted = 0;
    for (const wchar *pText = CActivatePopup::GetText(); pText && *pText; pText++) {
        const prompts::PadCode code = prompts::GetPadCode(pText);
        for (int i = 0; i < kSlots; i++) {
            const Button &button = g_Controls.GetButtons()[static_cast<size_t>(i)];
            if (button.shown && (code.bit ? button.bit == code.bit : code.move && button.kind == Button::MOVE))
                wanted |= 1u << i;
        }
        for (int i = 0; i < 4; i++)
            if (code.bit == ARMS[i])
                wanted |= 1u << (kSlots + i);
    }
    return wanted;
}

void Submit(ZeroCamera *) {
    const Context &c = g_Controls.GetContext();
    if (!g_bActive || (c.screen != Screen::HUD && c.screen != Screen::CUTSCENE) || !g_HUDIconManager->IsValid())
        return;
    const float scale = GetScale(c);
    const auto across = [&](float x) { return 320.0f + (x - static_cast<float>(c.width) * 0.5f) / scale; };
    const auto down = [&](float y) { return 240.0f + (y - static_cast<float>(c.height) * 0.5f) / scale; };
    const auto color = [](ZeroColor c, int alpha) {
        c.a = static_cast<unsigned char>(alpha);
        return c;
    };
    const auto quad = [&](Icon icon, float x, float y, float r, ZeroColor tint) {
        ZeroTexGroup *pTexture = prompts::GetTouchPicture(icon, false);
        if (!pTexture)
            return;
        const float x0 = across(x - r), x1 = across(x + r), y0 = down(y - r), y1 = down(y + r);
        const HUD_VERTEX corners[] = {{ZeroVector2(x0, y0), ZeroVector2(0.0f, 0.0f), tint}, {ZeroVector2(x1, y0), ZeroVector2(1.0f, 0.0f), tint},
                {ZeroVector2(x1, y1), ZeroVector2(1.0f, 1.0f), tint}, {ZeroVector2(x0, y1), ZeroVector2(0.0f, 1.0f), tint}};
        g_HUDIconManager->SubmitFan(corners, 4, pTexture);
    };
    const ZeroColor own = s_HUDSelectedColor, white(0xff, 0xff, 0xff, 0xff), black(0, 0, 0, 0xff);
    const uint32_t wanted = GetWanted();
    const bool bBlink = std::fmod(g_Time, 1.0f) < 0.5f;
    for (int i = 0; i < kSlots; i++) {
        const Button &button = g_Controls.GetButtons()[static_cast<size_t>(i)];
        if (!button.shown)
            continue;
        const auto &[x, y, r] = button.place;
        const float held = g_Controls.GetHeld(i);
        const bool bDown = held > 0.0f, bWanted = (wanted >> i & 1) && bBlink;
        quad(Icon::Disc, x, y, r, bDown ? color(own, 0x90) : bWanted ? color(own, 0x80) : button.lit ? color(own, 0x58) : color(black, 0x78));
        quad(Icon::Rim, x, y, r, bWanted ? white : color(own, 0xff));
        quad(button.icon, x, y, r, bDown || bWanted ? white : color(own, 0xff));
    }
    for (int i = 0; i < 4; i++)
        if (const auto &[x, y, r] = c.soldiers[static_cast<size_t>(i)]; r > 0.0f && (wanted >> (kSlots + i) & 1) && bBlink)
            quad(Icon::Rim, x, y, r, white);
    for (const Stick &stick : g_Controls.GetSticks()) {
        quad(Icon::Stick, stick.x0, stick.y0, stick.r, color(own, 0x70));
        quad(Icon::Disc, stick.x, stick.y, stick.r * 0.22f, color(own, 0x90));
    }
}

}  // namespace fswth::mission_touch
