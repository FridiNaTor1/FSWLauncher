#include "fswth/runtime/player_devices.h"

#include <SDL.h>

#include <algorithm>

#include "fswth/runtime/gamepad.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/prompts.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "platform/input_frame.h"
#include "platform/pad.h"

namespace fswth::player_devices {

static std::vector<Device> g_Devices;

static bool IsFree(int32_t controller) {
    return std::none_of(g_Devices.begin(), g_Devices.end(), [&](const Device &d) { return d.controller == controller; });
}

static bool IsConnected(int32_t controller) {
    const std::vector<SDL_JoystickID> ids = fsw::pad::controllers();
    return std::find(ids.begin(), ids.end(), controller) != ids.end();
}

void Set(const std::vector<Device> &devices) {
    g_Devices = devices;
}

const std::vector<Device> &Get() {
    return g_Devices;
}

int GetKeyboardPlayer() {
    if (g_Devices.empty())
        return 0;
    const auto it = std::find_if(g_Devices.begin(), g_Devices.end(), [](const Device &d) { return d.keyboard; });
    return it == g_Devices.end() ? -1 : static_cast<int>(it - g_Devices.begin());
}

bool IsLost(int player) {
    return player >= 0 && player < static_cast<int>(g_Devices.size()) && !g_Devices[static_cast<size_t>(player)].keyboard &&
            !IsConnected(g_Devices[static_cast<size_t>(player)].controller);
}

int32_t GetFirst() {
    return fsw::pad::controllerOf(0);
}

bool HasJoined(Device &device, const fsw::input::KbmState &keys) {
    static std::vector<int32_t> held;
    std::vector<int32_t> down;
    bool joined = false;
    const auto look = [&](int32_t id, bool pressed, bool free) {
        if (!pressed)
            return;
        down.push_back(id);
        if (!joined && free && std::find(held.begin(), held.end(), id) == held.end()) {
            joined = true;
            device = {id < 0, id};
        }
    };
    look(-1, keys.key(SDL_SCANCODE_RETURN) || keys.key(SDL_SCANCODE_SPACE), g_Devices.empty() || GetKeyboardPlayer() < 0);
    for (const SDL_JoystickID id : fsw::pad::controllers())
        look(id, fsw::pad::readController(id).buttons & (fsw::input::kCross | fsw::input::kStart), IsFree(id));
    held = down;
    return joined;
}

std::array<fsw::input::PadState, 4> Read(bool keyboard) {
    // A player without a controller takes one that nobody has
    for (size_t i = 0; i < g_Devices.size(); i++)
        if (IsLost(static_cast<int>(i)))
            for (const SDL_JoystickID id : fsw::pad::controllers())
                if (IsFree(id)) {
                    g_Devices[i].controller = id;
                    break;
                }
    std::array<fsw::input::PadState, 4> pads;
    for (size_t i = 0; i < std::min(g_Devices.size(), pads.size()); i++) {
        if (g_Devices[i].controller >= 0)
            pads[i] = fsw::pad::readController(g_Devices[i].controller, prompts::GetButtonMap(static_cast<int>(i)));
        gamepad::SetDeadZone(pads[i], GetDeadZone(static_cast<int>(i)));
        if (g_Devices[i].keyboard && keyboard)
            pads[i].connected = true;
    }
    return pads;
}

int GetDeadZone(int player) {
    const local_players::Scope turn(player);
    return CUIControllerSettings::Get()._deadZone;
}

void Rumble() {
    struct Last {
        int32_t controller = -1;
        gamepad::Motors motors;
    };
    static Last last[gamepad::PORTS];
    for (int port = 0; port < gamepad::PORTS; port++) {
        const auto i = static_cast<size_t>(port);
        const int32_t controller = !g_Devices.empty() ? i < g_Devices.size() ? g_Devices[i].controller : -1
                                 : port == 0          ? fsw::pad::controllerOf(0)
                                                      : -1;
        const gamepad::Motors motors = gamepad::GetMotors(port);
        if (controller == last[i].controller && motors.left == last[i].motors.left && motors.right == last[i].motors.right)
            continue;
        if (controller != last[i].controller && last[i].controller >= 0)
            fsw::pad::rumbleController(last[i].controller, 0, 0);
        last[i] = {controller, motors};
        if (controller >= 0)
            fsw::pad::rumbleController(controller, motors.left, motors.right);
    }
}

}  // namespace fswth::player_devices
