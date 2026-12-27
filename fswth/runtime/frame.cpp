#include "fswth/runtime/frame.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <iterator>

#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/runtime/debug_menu.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/gamepad.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/runtime/prompts.h"
#include "fswth/ui/menusystem/ControlsMenu.h"
#include "fswth/ui/menusystem/MenuKeyboard.h"
#include "platform/input_frame.h"
#include "platform/pad.h"
#include "platform/touch_input.h"
#include "platform/window.h"

namespace fswth::frame {

static Options g_Options;
static fsw::input::Replay g_Replay;
static fsw::input::InputFrame g_Input;
static fsw::input::KbmState g_Keys;
static std::array<fsw::input::PadState, gamepad::PORTS> g_Pads;
static uint32_t g_Count;
static bool g_Quit;

// The devices of this machine count
static bool IsLive() {
    return !g_Options.hidden || g_Options.devices;
}

static bool HasFocus() {
    return g_Options.hidden || fsw::window::hasFocus();
}

bool Init(const Options &options) {
    g_Options = options;
    g_Count = 0;
    g_Quit = false;
    if (!options.input.empty() && !g_Replay.open(options.input)) {
        std::fprintf(stderr, "can't read the input file %s\n", options.input.string().c_str());
        return false;
    }
    if (IsLive())
        fsw::pad::init();
    return true;
}

void Shutdown() {
    if (IsLive())
        fsw::pad::shutdown();
}

// Keys and mouse buttons that went down since the last step: one that is up again before the step was still pressed
static fsw::input::KbmState g_Taps;

static void KeepTap(const SDL_Event &event) {
    if (event.type == SDL_KEYDOWN && !event.key.repeat)
        g_Taps.setKey(event.key.keysym.scancode, true);
    else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.which != SDL_TOUCH_MOUSEID)
        g_Taps.mouseButtons |= 1u << event.button.button;
}

static void AddTaps(fsw::input::KbmState &keys) {
    for (size_t i = 0; i < std::size(keys.keys); i++)
        keys.keys[i] |= g_Taps.keys[i];
    keys.mouseButtons |= g_Taps.mouseButtons;
    g_Taps = {};
}

bool KeepAlive() {
    if (!IsLive())
        return true;
    for (SDL_Event event; SDL_PollEvent(&event);) {
        g_Quit |= event.type == SDL_QUIT;
        if (event.type == SDL_APP_WILLENTERBACKGROUND)
            display::EnterBackground();
        if (event.type == SDL_APP_WILLENTERBACKGROUND || event.type == SDL_APP_TERMINATING)
            files::Settle();  // the system may end the program there without another word
        fsw::window::handleEvent(event);
        int width = 1, height = 1;
        if (fsw::touch::enabled())
            SDL_GetWindowSize(fsw::window::handle(), &width, &height);
        fsw::pad::handleEvent(event);
        if (debug_menu::HandleEvent(event))
            continue;
        if (fsw::touch::handleEvent(event, width, height))
            continue;
        KeepTap(event);
    }
    return !g_Quit;
}

void SetInput(const fsw::input::InputFrame &input) {
    g_Input = input;
}

// In a mission the mouse belongs to the camera, or its pointer to the cursors: it stays in the window
static void HoldMouse() {
    static mission_mouse::Use last = mission_mouse::NONE;
    const mission_mouse::Use use = HasFocus() && !debug_menu::IsOpen() && !mission_touch::IsActive() ? mission_mouse::GetUse() : mission_mouse::NONE;
    if (use == last)
        return;
    last = use;
    if (g_Options.hidden)
        return;
    int width = 0, height = 0;
    SDL_GetWindowSize(fsw::window::handle(), &width, &height);
    float x = 0.5f, y = 0.5f;
    if (use == mission_mouse::POINTER)
        mission_mouse::GetPlace(x, y);
    display::ToWindow(x, y);
    fsw::pad::setCapturedMouse(fsw::window::handle(), use == mission_mouse::CAPTURED,
            static_cast<int>(x * static_cast<float>(width)), static_cast<int>(y * static_cast<float>(height)));
    SDL_SetWindowGrab(fsw::window::handle(), use == mission_mouse::NONE ? SDL_FALSE : SDL_TRUE);
    mission_mouse::ForgetPlace();
}

bool Begin() {
    if (g_Options.last && g_Count >= g_Options.last)
        return false;
    if (!KeepAlive())
        return false;
    fsw::input::InputFrame input = g_Input;
    const bool bOwnPointer = IsLive() && g_Options.input.empty();
    if (bOwnPointer)
        HoldMouse();
    if (IsLive()) {
        player_devices::Rumble();
        fsw::pad::setButtonMap(prompts::GetButtonMap(0));
        fsw::pad::nextPresses();
        input = fsw::pad::poll(false);
        gamepad::SetDeadZone(input.pad[0], player_devices::GetDeadZone(0));
        AddTaps(input.kbm);
        debug_menu::TakeInput(input);
    }
    if (!g_Options.input.empty())
        input = g_Replay.at(g_Count);
    mission_touch::SetInput(input, static_cast<float>(StepMs()) * 0.001f);
    prompts::SetInput(input, bOwnPointer);
    // The keyboard; not for somebody whose controller was just unplugged: the game stops and says so
    static bool s_bWasLost;
    const bool bLost = IsLive() && player_devices::Get().empty() && fsw::pad::controllerLost(0);
    const bool bBack = s_bWasLost && !bLost;
    s_bWasLost = bLost;
    if (!bLost)  // without the focus too, as in the first game: the original would say that the controller is gone
        for (int port = 0; port < (!IsLive() ? std::min(local_players::Count(), static_cast<int>(std::size(input.pad))) : 1); port++)
            input.pad[port].connected = true;
    std::array<fsw::input::PadState, gamepad::PORTS> pads;
    if (player_devices::Get().empty())
        std::copy(std::begin(input.pad), std::end(input.pad), pads.begin());
    else
        pads = player_devices::Read(input.pad[0].connected);
    g_Keys = input.kbm;
    g_Pads = pads;
    for (int port = 0; port < gamepad::PORTS; port++)
        controls_menu::Filter(port, pads[static_cast<size_t>(port)]);
    fsw::input::PadState nobody;  // everybody has a controller: the keyboard only joins (SplitScreenMenu)
    const int keyboard = player_devices::GetKeyboardPlayer();
    menu_keyboard::Merge(input.kbm, keyboard < 0 ? nobody : pads[static_cast<size_t>(keyboard)], bOwnPointer);
    if (bBack)  // the key that takes over counts from the next step on: the game must see it go down
        pads[0] = {.connected = pads[0].connected};
    for (int port = 0; port < gamepad::PORTS; port++)
        gamepad::Set(port, gamepad::FromPad(pads[static_cast<size_t>(port)]));
    g_Count++;
    return true;
}

const fsw::input::KbmState &GetKeys() {
    return g_Keys;
}

const fsw::input::PadState &GetPad(int player) {
    return g_Pads[static_cast<size_t>(player)];
}

uint32_t Count() {
    return g_Count;
}

uint32_t FixedStep() {
    return g_Options.step;
}

uint32_t StepMs() {
    return g_Options.step ? g_Options.step : 33;
}

uint32_t FirstStep() {
    return g_Options.firstStep;
}

uint64_t TimeMs() {
    if (g_Options.step && !g_Options.realTime)
        return static_cast<uint64_t>(g_Count) * g_Options.step;
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

uint64_t ShownMs() {
    return StepMs() == 33 ? static_cast<uint64_t>(g_Count) * 1000 / 30 : TimeMs();
}

}  // namespace fswth::frame
