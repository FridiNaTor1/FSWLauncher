#include "platform/pad.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

#include "embedded_gamecontrollerdb.h"
#include "platform/log.h"
#include "platform/press_queue.h"
#include "platform/steam_gamepad.h"
#include "platform/touch_input.h"
#include "platform/typing.h"

namespace fsw::pad {
// the touch screen was the last device used (touch_input.h; Android, or FSW_DEV_TOUCH on the desktop); a phone starts
// on touch until a controller, a key or a mouse is used
static bool lastTouch = touch::enabled();
namespace {
struct Controller {
    SDL_JoystickID id;
    SDL_GameController* handle;
    std::array<int, SDL_CONTROLLER_AXIS_MAX> directions{};
    std::optional<input::ControllerFamily> steamFamily;
    input::PressQueue presses;
};
std::vector<Controller> sControllers;
SDL_JoystickID sActive = -1;
bool sLastWasPad = true;
bool sPointer = touch::enabled();  // a finger or the mouse was used last, no key and no controller
input::KbmState sKbm;
input::Typing sTyping;
bool sStartedText = false;  // setTyping turned SDL's text events on
uint32_t sField = 0, sAsked = 0;
input::KbmState sFresh, sLate;  // keys no poll() has seen yet, and those of them that were let go already
int sPolled[2]{};  // sKbm's mouse position the last poll() gave out
bool sBackSeen = false, sBackRelease = false;  // Android's back button (handleEvent)
bool sCaptured = false;
input::ButtonMap sButtonMap[input::kPorts];
uint16_t sPhysical[input::kPorts] = {};
bool sKeepPresses = false;
bool sInited = false;
struct Motors {
    SDL_GameController* handle = nullptr;
    bool small = false;
    int big = 0;
};
Motors sMotors[input::kPorts];
Assignment assignment = Assignment::Active;
std::array<SDL_JoystickID, 2> assigned{-1, -1};
// a port whose controller was removed while in use and that has none now (controllerLost)
std::array<bool, 2> sLost{false, false};

void assignAvailable() {
    if (assignment == Assignment::Active) return;
    for (const auto& pad : sControllers) {
        if (pad.id == assigned[0] || pad.id == assigned[1]) continue;
        int first = assignment == Assignment::TwoPads ? 0 : 1;
        if (assigned[first] < 0) assigned[first] = pad.id;
        else if (assignment != Assignment::Keyboard && assigned[1 - first] < 0) assigned[1 - first] = pad.id;
    }
}

auto findController(SDL_JoystickID id) {
    return std::find_if(sControllers.begin(), sControllers.end(), [id](const Controller& c) { return c.id == id; });
}

SDL_GameController* controllerAt(int port) {
    if (port < 0 || port >= input::kPorts) return nullptr;
    if (assignment != Assignment::Active) {
        auto it = findController(assigned[port]);
        return it == sControllers.end() ? nullptr : it->handle;
    }
    const auto active = findController(sActive);
    if (active == sControllers.end()) return nullptr;
    if (port == 0) return active->handle;
    for (const auto& controller : sControllers)
        if (controller.id != sActive) return controller.handle;
    return nullptr;
}

std::optional<input::ControllerFamily> steamFamily(SDL_GameController* controller) {
#if defined(__linux__) && !defined(__ANDROID__)
    // SDL can report the physical device directly. If it still reports the virtual
    // IDs, use the joystick name because a controller mapping can hide the slot suffix.
    if (input::isSteamVirtual(SDL_GameControllerGetVendor(controller), SDL_GameControllerGetProduct(controller))) {
        if (const char* name = SDL_JoystickName(SDL_GameControllerGetJoystick(controller)))
            return input::readSteamGamepadFamily(name);
    }
#else
    (void)controller;
#endif
    return {};
}

void addController(int index) {
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
    if (id < 0 || findController(id) != sControllers.end()) return;
    if (SDL_GameController* c = SDL_GameControllerOpen(index)) {
        sControllers.push_back({id, c, {}, steamFamily(c), {}});
        assignAvailable();
        if (sActive < 0) sActive = id;
        log::print("pad: connected %s (instance %d)", SDL_GameControllerName(c), id);
    } else {
        log::print("pad: cannot open joystick %d (%s)", index, SDL_GetError());
    }
}

void noteController(Controller& controller) {
    if (sActive != controller.id || !sLastWasPad) controller.steamFamily = steamFamily(controller.handle);
    if (sActive != controller.id) log::print("pad: active instance %d", controller.id);
    sActive = controller.id;
    lastTouch = sPointer = false;
    sLastWasPad = true;
}

int axisDirection(Uint8 axis, Sint16 value, int previous) {
    const bool trigger = axis >= SDL_CONTROLLER_AXIS_TRIGGERLEFT;
    const int press = trigger ? 0x1080 : 0x4000;
    const int release = trigger ? 0xc00 : 0x3000;
    if (value >= press || (previous == 1 && value > release)) return 1;
    if (!trigger && (value <= -press || (previous == -1 && value < -release))) return -1;
    return 0;
}

uint8_t stick(Sint16 v) { return uint8_t(std::clamp((int(v) + 32768) >> 8, 0, 255)); }
uint8_t trigger(Sint16 v) { return uint8_t(std::clamp(int(v) >> 7, 0, 255)); }
// One controller's state; `physical`: its buttons before the map
input::PadState readPad(SDL_GameController* c, const input::ButtonMap& map, uint16_t& physical) {
    using namespace input;
    PadState p;
    p.connected = true;
    const auto known = std::find_if(sControllers.begin(), sControllers.end(), [c](const Controller& x) { return x.handle == c; });
    auto b = [&](SDL_GameControllerButton x) {
        const bool down = SDL_GameControllerGetButton(c, x) != 0;
        return known == sControllers.end() ? down : known->presses.down(int(x), down);
    };
    if (b(SDL_CONTROLLER_BUTTON_BACK)) p.buttons |= kSelect;
    if (b(SDL_CONTROLLER_BUTTON_LEFTSTICK)) p.buttons |= kL3;
    if (b(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) p.buttons |= kR3;
    if (b(SDL_CONTROLLER_BUTTON_START)) p.buttons |= kStart;
    if (b(SDL_CONTROLLER_BUTTON_DPAD_UP)) p.buttons |= kUp;
    if (b(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) p.buttons |= kRight;
    if (b(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) p.buttons |= kDown;
    if (b(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) p.buttons |= kLeft;
    if (b(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) p.buttons |= kL1;
    if (b(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) p.buttons |= kR1;
    if (b(SDL_CONTROLLER_BUTTON_Y)) p.buttons |= kTriangle;
    if (b(SDL_CONTROLLER_BUTTON_B)) p.buttons |= kCircle;
    if (b(SDL_CONTROLLER_BUTTON_A)) p.buttons |= kCross;
    if (b(SDL_CONTROLLER_BUTTON_X)) p.buttons |= kSquare;
    const uint8_t lt = trigger(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
    const uint8_t rt = trigger(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
    // (a trigger counts as pressed past about an eighth of its travel)
    if (lt > 0x20) p.buttons |= kL2;
    if (rt > 0x20) p.buttons |= kR2;
    physical = p.buttons;
    p.buttons = map.apply(p.buttons);
    // the trigger travel follows the trigger to the button it is mapped to (another button mapped to L2 / R2
    // presses it fully: SetPressuresFromButtons)
    auto travel = [&](uint16_t source) -> uint8_t { return source == kL2 ? lt : source == kR2 ? rt : 0; };
    p.pressure[kPL2] = travel(map.source[6]);
    p.pressure[kPR2] = travel(map.source[7]);
    p.lx = stick(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX));
    p.ly = stick(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY));
    p.rx = stick(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX));
    p.ry = stick(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY));
    SetPressuresFromButtons(p);
    return p;
}
// Ctrl+V (Cmd+V on a Mac) by the letter on the key, or by its place on layouts without Latin letters; Shift+Insert.
bool pasteKey(const SDL_Keysym& key) {
    if (key.mod & KMOD_ALT) return false;
    if (key.scancode == SDL_SCANCODE_INSERT) return key.mod & KMOD_SHIFT;
#ifdef __APPLE__
    const int modifier = KMOD_GUI;
#else
    const int modifier = KMOD_CTRL;
#endif
    return (key.mod & modifier) && (key.sym == SDLK_v || (key.sym > 0x7f && key.scancode == SDL_SCANCODE_V));
}
}  // namespace

bool init() {
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");  // Android has the controllers; SDL's own driver would ask for each by a dialog
#endif
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        log::print("pad: SDL game controllers unavailable (%s): keyboard only", SDL_GetError());
        return false;
    }
    SDL_RWops* rw = SDL_RWFromConstMem(fsw_gamecontrollerdb, int(sizeof fsw_gamecontrollerdb));
    const int added = rw ? SDL_GameControllerAddMappingsFromRW(rw, 1) : 0;
    log::print("pad: %d controller mappings from SDL_GameControllerDB", added);
    sInited = true;
    const int count = SDL_NumJoysticks();
    log::print("pad: SDL enumerated %d joystick(s)", count);
    for (int i = 0; i < count; ++i) {
        const bool mapped = SDL_IsGameController(i) == SDL_TRUE;
        const char* name = SDL_JoystickNameForIndex(i);
        log::print("pad: joystick %d %04x:%04x %s (%s)", i, unsigned(SDL_JoystickGetDeviceVendor(i)),
                   unsigned(SDL_JoystickGetDeviceProduct(i)), name ? name : "unknown", mapped ? "mapped" : "unmapped");
        if (mapped) addController(i);
    }
    return true;
}

void setMotors(int port, bool small, int big) {
    if (port < 0 || port >= input::kPorts) return;
    Motors& m = sMotors[port];
    SDL_GameController* c = controllerAt(port);
    // a port that moved to another controller stops the old one
    if (m.handle && m.handle != c) SDL_GameControllerRumble(m.handle, 0, 0, 0);
    m.handle = c;
    m.small = small;
    m.big = std::clamp(big, 0, 255);
    if (c) SDL_GameControllerRumble(c, Uint16(m.big * 257), small ? 0xffff : 0, m.small || m.big ? 0xffff : 0);
}

void shutdown() {
    for (auto& m : sMotors) m = {};
    for (const auto& c : sControllers) SDL_GameControllerClose(c.handle);
    sControllers.clear();
    assign(Assignment::Active);
    sActive = -1;
    lastTouch = false;
    sLastWasPad = true;
    sLost.fill(false);
    sKbm = {};
    if (sInited) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    sInited = false;
}

void handleEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_CONTROLLERDEVICEADDED:
        addController(e.cdevice.which);
        break;
    case SDL_CONTROLLERDEVICEREMOVED:
        if (const auto c = findController(e.cdevice.which); c != sControllers.end()) {
            log::print("pad: disconnected %s (instance %d)", SDL_GameControllerName(c->handle), c->id);
            const SDL_GameController* removed = c->handle;
            const bool held[2] = {controllerAt(0) == removed, controllerAt(1) == removed};
            for (auto& m : sMotors)
                if (m.handle == c->handle) m.handle = nullptr;
            SDL_GameControllerClose(c->handle);
            sControllers.erase(c);
            for (auto& id : assigned) if (id == e.cdevice.which) id = -1;
            assignAvailable();
            if (sActive == e.cdevice.which) sActive = sControllers.empty() ? -1 : sControllers.front().id;
            // port 0 only while the player was on the pad (not the keyboard / mouse)
            for (int port = 0; port < 2; ++port)
                if (held[port] && !controllerAt(port) && (port || sLastWasPad)) sLost[port] = true;
        }
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        if (const auto c = findController(e.cbutton.which); c != sControllers.end()) {
            noteController(*c);
            if (sKeepPresses) c->presses.add(e.cbutton.button, e.cbutton.timestamp);
        }
        break;
    case SDL_CONTROLLERAXISMOTION:
        if (const auto c = findController(e.caxis.which); c != sControllers.end() && e.caxis.axis < c->directions.size()) {
            int& previous = c->directions[e.caxis.axis];
            const int direction = axisDirection(e.caxis.axis, e.caxis.value, previous);
            if (direction && direction != previous) noteController(*c);
            previous = direction;
        }
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        // Android's back button / gesture: Escape (the menus' Back, the mission's pause) without leaving the device
        // in use (a touch player has no keyboard)
        if (e.key.keysym.scancode == SDL_SCANCODE_AC_BACK) {
            // (Android sends the press and the release together: the release waits until a VBlank saw the press)
            if (e.type == SDL_KEYDOWN) sKbm.setKey(SDL_SCANCODE_ESCAPE, true), sBackSeen = false;
            else if (sBackSeen) sKbm.setKey(SDL_SCANCODE_ESCAPE, false);
            else sBackRelease = true;
            break;
        }
        // (the screen keyboard's keys: the player is still on the touch screen)
        if (e.type == SDL_KEYDOWN && !e.key.repeat && !keyboard::shown()) sLastWasPad = lastTouch = sPointer = false;
        // Its Done key comes with its release at once: a field's Return, Tab... are down until a VBlank saw them.
        if (const int code = e.key.keysym.scancode; sTyping.active() && !input::PrintingKey(code)) {
            if (e.type == SDL_KEYDOWN) sFresh.setKey(code, true), sLate.setKey(code, false);
            else if (sFresh.key(code)) {
                sLate.setKey(code, true);
                sTyping.up(code);
                break;
            }
        }
        sKbm.setKey(e.key.keysym.scancode, e.type == SDL_KEYDOWN);
        if (e.type == SDL_KEYUP) sTyping.up(e.key.keysym.scancode);
        else sTyping.down(e.key.keysym.scancode, e.key.repeat != 0);
        if (e.type == SDL_KEYDOWN && sTyping.active() && pasteKey(e.key.keysym)) {
            if (char* text = SDL_GetClipboardText()) {
                sTyping.paste(text);
                SDL_free(text);
            }
        }
        break;
    case SDL_TEXTINPUT:
#ifndef __APPLE__
        // (Alt with a letter is no text; AltGr is the right Alt, on Windows with Ctrl)
        if ((SDL_GetModState() & KMOD_LALT) && !(SDL_GetModState() & (KMOD_CTRL | KMOD_RALT | KMOD_MODE))) break;
#endif
        sTyping.text(e.text.text);
        break;
    case SDL_MOUSEMOTION:
        if (e.motion.which == SDL_TOUCH_MOUSEID) break;  // (touch_input.h has the fingers)
        if (std::abs(e.motion.xrel) > 2 || std::abs(e.motion.yrel) > 2) sLastWasPad = false, lastTouch = false, sPointer = true;
        if (sCaptured) {
            sKbm.mouseX += e.motion.xrel;
            sKbm.mouseY += e.motion.yrel;
        } else {
            sKbm.mouseX = e.motion.x;
            sKbm.mouseY = e.motion.y;
        }
        sKbm.hasMousePosition = true;
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (e.button.which == SDL_TOUCH_MOUSEID) break;
        if (e.type == SDL_MOUSEBUTTONDOWN) sLastWasPad = false, lastTouch = false, sPointer = true;
        if (!sCaptured) {
            sKbm.mouseX = e.button.x;
            sKbm.mouseY = e.button.y;
        }
        sKbm.hasMousePosition = true;
        if (e.button.button > 0 && e.button.button < 32) {
            if (e.type == SDL_MOUSEBUTTONDOWN) sKbm.mouseButtons |= 1u << e.button.button;
            else sKbm.mouseButtons &= ~(1u << e.button.button);
        }
        break;
    case SDL_MOUSEWHEEL:
        if (e.wheel.which == SDL_TOUCH_MOUSEID) break;
        if (e.wheel.x || e.wheel.y) sLastWasPad = false, lastTouch = false;
        sKbm.wheel += e.wheel.y;
        break;
    case SDL_WINDOWEVENT:
        if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            std::fill(std::begin(sKbm.keys), std::end(sKbm.keys), uint8_t{});
            sKbm.mouseButtons = 0;
            sFresh = sLate = {};
            sTyping.focusLost();
        }
        break;
    default:
        break;
    }
}

void assign(Assignment next) {
    if (next == assignment) return;
    assignment = next;
    assigned.fill(-1);
    assignAvailable();
}

input::InputFrame poll(bool keyboardFocus) {
    using namespace input;
    InputFrame f;
    std::fill(std::begin(sPhysical), std::end(sPhysical), uint16_t{});
    for (int port = 0; port < kPorts; ++port)
        if (SDL_GameController* c = controllerAt(port)) f.pad[port] = readPad(c, sButtonMap[port], sPhysical[port]);
    f.kbm = sKbm;
    sTyping.hide(f.kbm);
    sPolled[0] = sKbm.mouseX, sPolled[1] = sKbm.mouseY;
    for (int code = 0; code < 512; ++code)
        if (sLate.key(code)) sKbm.setKey(code, false);
    sFresh = sLate = {};
    sBackSeen = true;
    if (sBackRelease) sKbm.setKey(SDL_SCANCODE_ESCAPE, false), sBackRelease = false;
    if (keyboardFocus) {
        PadState& p = f.pad[0];
        p.connected = true;
        auto k = [&](SDL_Scancode s) { return f.kbm.key(s); };
        struct Map { SDL_Scancode key; uint16_t bit; };
        static const Map kMap[] = {
            {SDL_SCANCODE_UP, kUp}, {SDL_SCANCODE_DOWN, kDown}, {SDL_SCANCODE_LEFT, kLeft}, {SDL_SCANCODE_RIGHT, kRight},
            {SDL_SCANCODE_SPACE, kCross}, {SDL_SCANCODE_BACKSPACE, kCircle}, {SDL_SCANCODE_Q, kSquare},
            {SDL_SCANCODE_E, kTriangle}, {SDL_SCANCODE_1, kL1}, {SDL_SCANCODE_3, kR1}, {SDL_SCANCODE_Z, kL2},
            {SDL_SCANCODE_C, kR2}, {SDL_SCANCODE_RETURN, kStart}, {SDL_SCANCODE_TAB, kSelect}, {SDL_SCANCODE_F, kL3},
            {SDL_SCANCODE_H, kR3},
        };
        for (const Map& m : kMap)
            // (in a text field Return and Tab are the field's own, ui/ui_kbm.cpp)
            if (k(m.key) && !(sTyping.active() && (m.bit == kStart || m.bit == kSelect))) p.buttons |= m.bit;
        auto axis = [&](SDL_Scancode neg, SDL_Scancode pos, uint8_t& v) {
            if (k(neg) != k(pos)) v = k(neg) ? 0x00 : 0xff;
        };
        axis(SDL_SCANCODE_A, SDL_SCANCODE_D, p.lx);
        axis(SDL_SCANCODE_W, SDL_SCANCODE_S, p.ly);
        axis(SDL_SCANCODE_J, SDL_SCANCODE_L, p.rx);
        axis(SDL_SCANCODE_I, SDL_SCANCODE_K, p.ry);
        SetPressuresFromButtons(p);
    }
    return f;
}

void setTyping(uint32_t field, const keyboard::Field* screen) {
    const bool opened = field && field != sField;
    sField = field;
    sTyping.field(field, sKbm);
    const bool asked = screen && screen->asked != sAsked;
    if (screen) sAsked = screen->asked;
    if (!field) {
        if (sStartedText) keyboard::hide();
        sStartedText = false;
    } else if (screen && (asked || (opened && sPointer)) && keyboard::supported()) {
        keyboard::show(*screen);
        sStartedText = true;
    } else if ((opened && keyboard::shown()) || !SDL_IsTextInputActive()) {
        // (also after the player put the screen keyboard away: a real one still types)
        keyboard::textOnly();
        sStartedText = true;
    }
}

bool typing() { return sTyping.active(); }
std::u32string typed() { return sTyping.take(); }

void noteTouch() { lastTouch = sLastWasPad = sPointer = true; }
bool touchActive() { return lastTouch; }

void setButtonMap(const input::ButtonMap& map, int port) {
    if (port >= 0 && port < input::kPorts) sButtonMap[port] = map;
}

void nextPresses() {
    sKeepPresses = true;
    for (Controller& c : sControllers)
        c.presses.next(SDL_GetTicks(), [&](int b) { return SDL_GameControllerGetButton(c.handle, SDL_GameControllerButton(b)) != 0; });
}

uint16_t physicalButtons(int port) { return port >= 0 && port < input::kPorts ? sPhysical[port] : 0; }

int connectedControllers() { return int(sControllers.size()); }

bool controllerLost(int port) {
    if (port < 0 || port >= 2 || !sLost[port] || controllerAt(port)) return false;
    if (port == 0 && lastTouch) return false;
    return port || sLastWasPad;
}

bool activeDualSense() {
    const auto active = findController(sActive);
    return active != sControllers.end() && SDL_GameControllerGetType(active->handle) == SDL_CONTROLLER_TYPE_PS5;
}

static input::ControllerFamily familyOf(const Controller& controller) {
    using Family = input::ControllerFamily;
    SDL_GameController* c = controller.handle;
    const uint16_t vendor = SDL_GameControllerGetVendor(c), product = SDL_GameControllerGetProduct(c);
    if (input::isSteamVirtual(vendor, product) && controller.steamFamily) return *controller.steamFamily;
    const char* name = SDL_GameControllerName(c);
    Family fallback = Family::Xbox;
    switch (SDL_GameControllerGetType(c)) {
    case SDL_CONTROLLER_TYPE_PS3:
    case SDL_CONTROLLER_TYPE_PS4:
    case SDL_CONTROLLER_TYPE_PS5:
        fallback = Family::PlayStation;
        break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
        fallback = Family::Nintendo;
        break;
    default: break;
    }
    const char* steamDeck = std::getenv("SteamDeck");
    return input::controllerFamily(vendor, product, name ? name : "", steamDeck && std::string_view(steamDeck) == "1", fallback);
}

input::ControllerFamily lastInputFamily() {
    using Family = input::ControllerFamily;
    if (!sLastWasPad) return Family::Keyboard;
    if (lastTouch) return Family::PlayStation;  // (the lesson text keeps the pad's wording on touch for now)
    const auto active = findController(sActive);
    return active == sControllers.end() ? Family::Keyboard : familyOf(*active);
}

std::vector<SDL_JoystickID> controllers() {
    std::vector<SDL_JoystickID> ids;
    for (const auto& c : sControllers) ids.push_back(c.id);
    return ids;
}

SDL_JoystickID controllerOf(int port) {
    SDL_GameController* c = controllerAt(port);
    return c ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) : -1;
}

input::PadState readController(SDL_JoystickID id, const input::ButtonMap& map) {
    const auto c = findController(id);
    uint16_t physical;
    return c == sControllers.end() ? input::PadState{} : readPad(c->handle, map, physical);
}

input::ControllerFamily controllerFamily(SDL_JoystickID id) {
    const auto c = findController(id);
    return c == sControllers.end() ? input::ControllerFamily::Keyboard : familyOf(*c);
}

void rumbleController(SDL_JoystickID id, uint16_t low, uint16_t high) {
    if (const auto c = findController(id); c != sControllers.end())
        SDL_GameControllerRumble(c->handle, low, high, low || high ? 0xffff : 0);
}

const char* controllerName(int port) {
    SDL_GameController* c = controllerAt(port);
    const char* name = c ? SDL_GameControllerName(c) : nullptr;
    return name ? name : "";
}
static void takeMotion() {
    SDL_PumpEvents();
    SDL_Event e[64];
    for (int n; (n = SDL_PeepEvents(e, 64, SDL_GETEVENT, SDL_MOUSEMOTION, SDL_MOUSEMOTION)) > 0;)
        for (int i = 0; i < n; ++i) handleEvent(e[i]);
}
bool freshPointer(int& x, int& y) {
    if (sCaptured) return false;
    takeMotion();
    x = sKbm.mouseX, y = sKbm.mouseY;
    return sKbm.hasMousePosition;
}
std::array<int, 2> freshMotion() {
    if (!sCaptured) return {};
    takeMotion();
    return {sKbm.mouseX - sPolled[0], sKbm.mouseY - sPolled[1]};
}
void setCapturedMouse(SDL_Window* window, bool captured, int x, int y) {
    if (captured == sCaptured) return;
    sCaptured = captured;
    SDL_SetRelativeMouseMode(captured ? SDL_TRUE : SDL_FALSE);
    if (!captured && window) {
        SDL_WarpMouseInWindow(window, x, y);
        sKbm.mouseX = x;
        sKbm.mouseY = y;
    }
    sPolled[0] = sKbm.mouseX, sPolled[1] = sKbm.mouseY;
}

}  // namespace fsw::pad
