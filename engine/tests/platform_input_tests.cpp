#include "platform/frame_pacer.h"
#include "platform/vk_internal.h"
#include "platform/prompt_atlas.h"
#include "platform/pad.h"
#include "platform/steam_gamepad.h"
#include "platform/touch_input.h"
#include "platform/video_driver.h"

#include <cstdio>
#include <cstdlib>

using fsw::input::ControllerFamily;
using namespace fsw::pad;

namespace {
void check(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "%s (SDL: %s)\n", what, SDL_GetError());
    std::exit(1);
}

void drainEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) handleEvent(event);
}

int addJoystick(const char* name, Uint16 vendor, Uint16 product, bool gamepad) {
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = gamepad ? SDL_JOYSTICK_TYPE_GAMECONTROLLER : SDL_JOYSTICK_TYPE_UNKNOWN;
    desc.nbuttons = gamepad ? SDL_CONTROLLER_BUTTON_MAX : 1;
    desc.naxes = gamepad ? SDL_CONTROLLER_AXIS_MAX : 0;
    desc.vendor_id = vendor;
    desc.product_id = product;
    desc.name = name;
    const int index = SDL_JoystickAttachVirtualEx(&desc);
    check(index >= 0, "attach joystick");
    return index;
}

int indexOf(SDL_JoystickID id) {
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_JoystickGetDeviceInstanceID(i) == id) return i;
    return -1;
}
}  // namespace

int main(int argc, char** argv) {
    fsw::PresentationClock cadence;
    for (int cap : {0, 30, 50, 60, 30}) {
        int count = 0;
        for (int tick = 0; tick < 50; ++tick) {
            auto plan = cadence.tick(cap);
            check(plan.rate == (cap == 60 ? 60 : 50), "pacing rate");
            for (int i = 0; i < plan.count; ++i) {
                ++count;
                if (cap == 60)
                    check(std::abs((tick + (i ? 1.0f : plan.fraction)) * 6 - count * 5) < .001f, "pose time");
            }
        }
        check(count == (cap ? cap : 50), "present count per PAL second");
    }
    using fsw::vk::internal::tileVendor;
    for (unsigned id : {0x5143, 0x13b5, 0x1010, 0x106b, 0x14e4}) check(tileVendor(id), "tile GPU vendor");
    check(!tileVendor(0x1002) && !tileVendor(0x10de) && !tileVendor(0), "desktop and unknown GPU");
    using fsw::input::controllerFamily;
    using fsw::window::preferX11;
    for (auto family : {ControllerFamily::Keyboard, ControllerFamily::Xbox, ControllerFamily::PlayStation,
                        ControllerFamily::Nintendo, ControllerFamily::SteamDeck, ControllerFamily::SteamController,
                        ControllerFamily::SteamController2026}) {
        std::vector<uint8_t> pixels;
        int w = 0, h = 0;
        check(fsw::prompts::atlas(family, &pixels, &w, &h), "decode input prompts");
        check(w >= 992 && h >= (family == ControllerFamily::Keyboard ? 992 : 416), "prompt grid fits");
    }
    check(preferX11(":0", ""), "prefer X11 on an available display");
    check(!preferX11("", ""), "use the platform default without DISPLAY");
    check(!preferX11(":0", "wayland") && !preferX11(":0", "auto"), "honor an explicit driver choice");
    check(controllerFamily(0x28de, 0x1304, "Puck", false) == ControllerFamily::SteamController2026, "Puck");
    check(controllerFamily(0x28de, 0x1142, "", false) == ControllerFamily::SteamController, "Steam Controller (2015)");
    check(controllerFamily(0x28de, 0x1205, "", false) == ControllerFamily::SteamDeck, "Steam Deck");
    check(controllerFamily(0x28de, 0x11ff, "", false) == ControllerFamily::SteamController, "Steam virtual pad");
    check(controllerFamily(0x28de, 0x11ff, "", true) == ControllerFamily::SteamDeck, "Steam virtual pad on Steam Deck");
    check(controllerFamily(0x28de, 0x11ff, "", false, ControllerFamily::PlayStation) == ControllerFamily::PlayStation,
          "Steam Input can expose the underlying gamepad family");
    check(controllerFamily(0x054c, 0x0ce6, "", false) == ControllerFamily::PlayStation, "DualSense");
    check(controllerFamily(0x045e, 0x028e, "", false) == ControllerFamily::Xbox, "Xbox");
    check(controllerFamily(0, 0, "DualSense Wireless Controller", false) == ControllerFamily::PlayStation,
          "identify a controller by name when IDs are missing");

    const auto steamInfo = fsw::ini::parse("[slot 0]\r\nVID=0x28de\r\nPID=0x1304\r\n"
                                         "[slot 1]\nVID=1356\nPID=3302\n"
                                         "[slot 2]\nVID=0x045e\nPID=0x028e\n");
    const auto family = [&](const char* name) { return fsw::input::steamGamepadFamily(name, steamInfo); };
    check(family("Microsoft X-Box 360 pad 0") == ControllerFamily::SteamController2026, "Steam controller in slot zero");
    check(family("Microsoft X-Box 360 pad 1") == ControllerFamily::PlayStation, "DualSense behind Steam Input");
    check(family("Microsoft X-Box 360 pad 2") == ControllerFamily::Xbox, "Xbox behind Steam Input");
    check(!family("Microsoft X-Box 360 pad 9") && !family("Microsoft X-Box 360 pad unknown"),
          "no guessing without the corresponding Steam slot");

    check(argc == 2, "Steam metadata fixture path");
    check(SDL_setenv("SteamVirtualGamepadInfo", argv[1], 1) == 0, "set Steam metadata path");
    check(SDL_Init(SDL_INIT_JOYSTICK) == 0, "SDL joystick init");
    const int overlooked = addJoystick("Non-gamepad", 0, 0, false);
    const int xbox = addJoystick("Xbox Test Controller", 0x045e, 0x028e, true);
    const int sony = addJoystick("PlayStation Test Controller", 0x054c, 0x0ce6, true);
    check(overlooked < xbox && xbox < sony && !SDL_IsGameController(overlooked), "unmapped joystick precedes pads");
    check(init(), "pad init");
    drainEvents();
    const int initialCount = connectedControllers();
    check(initialCount >= 2, "initial pads opened even after unmapped devices");
    const int valve = addJoystick("Valve Test Controller", 0x28de, 0x1304, true);
    SDL_Joystick* third = SDL_JoystickOpen(valve);
    check(third != nullptr, "open late pad for test input");
    drainEvents();
    check(connectedControllers() == initialCount + 1, "hot-plug after both game ports are occupied");
    check(SDL_JoystickSetVirtualButton(third, SDL_CONTROLLER_BUTTON_A, SDL_PRESSED) == 0, "press south on late pad");
    drainEvents();
    check(lastInputFamily() == ControllerFamily::SteamController2026 && (poll(false).pad[0].buttons & fsw::input::kCross),
          "late pad controls port 0 on its first input");

    const auto activeId = SDL_JoystickInstanceID(third);
    SDL_Joystick* ps = SDL_JoystickOpen(sony);
    check(ps != nullptr, "open DualSense for test input");
    check(SDL_JoystickSetVirtualAxis(ps, SDL_CONTROLLER_AXIS_LEFTX, 2000) == 0, "send small stick motion");
    drainEvents();
    check(lastInputFamily() == ControllerFamily::SteamController2026, "small motion keeps the active pad");
    check(SDL_JoystickSetVirtualAxis(ps, SDL_CONTROLLER_AXIS_LEFTX, 24000) == 0, "send deliberate stick motion");
    drainEvents();
    check(lastInputFamily() == ControllerFamily::PlayStation && poll(false).pad[0].lx > 200,
          "stick input promotes the DualSense even while the previous pad holds a button");

    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.scancode = SDL_SCANCODE_SPACE;
    handleEvent(key);
    check(lastInputFamily() == ControllerFamily::Keyboard && (poll(true).pad[0].buttons & fsw::input::kCross),
          "keyboard becomes the latest device");
    SDL_Event click{};
    click.type = SDL_MOUSEBUTTONDOWN;
    click.button.button = SDL_BUTTON_RIGHT;
    click.button.x = 190;
    click.button.y = 340;
    handleEvent(click);
    const auto clickFrame = poll(false);
    const auto& pointing = clickFrame.kbm;
    check(pointing.hasMousePosition && pointing.mouseX == 190 && pointing.mouseY == 340 &&
              (pointing.mouseButtons & (1u << SDL_BUTTON_RIGHT)),
          "stationary click delivers absolute window coordinates");
    const auto bytes = fsw::input::SerializeFrame(clickFrame);
    fsw::input::InputFrame decoded;
    check(fsw::input::DeserializeFrame(bytes.data(), bytes.size(), &decoded) && decoded.kbm.hasMousePosition &&
              decoded.kbm.mouseX == 190 && decoded.kbm.mouseY == 340 && decoded.kbm.mouseButtons == pointing.mouseButtons,
          "recording keeps click positions and mouse buttons separate");
    check(SDL_JoystickSetVirtualButton(ps, SDL_CONTROLLER_BUTTON_B, SDL_PRESSED) == 0, "press east on DualSense");
    drainEvents();
    check(lastInputFamily() == ControllerFamily::PlayStation, "pad input can take over with a key held");

    assign(Assignment::TwoPads);
    check(poll(false).pad[1].lx > 200 && poll(false).pad[0].lx < 200, "split keeps the second controller on Bravo");
    assign(Assignment::Swapped);
    check(poll(false).pad[0].lx > 200, "swap split controllers");
    assign(Assignment::Keyboard);
    check(!poll(false).pad[0].connected && poll(false).pad[1].connected, "keyboard and one controller");
    assign(Assignment::TwoPads);
    const auto psId = SDL_JoystickInstanceID(ps);
    check(SDL_JoystickDetachVirtual(indexOf(psId)) == 0, "remove active pad");
    drainEvents();
    check((poll(false).pad[1].buttons & fsw::input::kCross) && !(poll(false).pad[0].buttons & fsw::input::kCross),
          "replacement fills only the vacant Bravo slot");
    assign(Assignment::Active);
    check(connectedControllers() == initialCount && poll(false).pad[0].connected, "replace the disconnected active pad");
    check(SDL_JoystickDetachVirtual(indexOf(activeId)) == 0, "remove late pad after device indices shifted");
    drainEvents();
    check(connectedControllers() == initialCount - 1, "remove by instance ID");
    const int virtualIndex = addJoystick("Steam Virtual Gamepad", 0x28de, 0x11ff, true);
    SDL_Joystick* virtualPad = SDL_JoystickOpen(virtualIndex);
    check(virtualPad != nullptr && SDL_IsGameController(virtualIndex), "Steam virtual gamepad is mapped");
    drainEvents();
    check(SDL_JoystickSetVirtualButton(virtualPad, SDL_CONTROLLER_BUTTON_B, SDL_PRESSED) == 0, "press east on Steam pad");
    drainEvents();
    check((poll(false).pad[0].buttons & fsw::input::kCircle) != 0, "Steam virtual input reaches the primary port");
#if defined(__linux__) && !defined(__ANDROID__)
    const int steamIndex = addJoystick("Microsoft X-Box 360 pad 0", 0x28de, 0x11ff, true);
    const int dualSenseIndex = addJoystick("Microsoft X-Box 360 pad 1", 0x28de, 0x11ff, true);
    SDL_Joystick* steam = SDL_JoystickOpen(steamIndex);
    SDL_Joystick* dualSense = SDL_JoystickOpen(dualSenseIndex);
    check(steam && dualSense, "open the two Steam virtual slots");
    drainEvents();
    check(SDL_JoystickSetVirtualButton(steam, SDL_CONTROLLER_BUTTON_A, SDL_PRESSED) == 0, "press south in Steam slot 0");
    drainEvents();
    check(lastInputFamily() == ControllerFamily::SteamController2026 && (poll(false).pad[0].buttons & fsw::input::kCross),
          "Steam slot 0 shows the Steam Controller prompts");
    check(SDL_JoystickSetVirtualButton(dualSense, SDL_CONTROLLER_BUTTON_X, SDL_PRESSED) == 0, "press west in Steam slot 1");
    drainEvents();
    check(lastInputFamily() == ControllerFamily::PlayStation && (poll(false).pad[0].buttons & fsw::input::kSquare),
          "Steam slot 1 shows PlayStation prompts after takeover");
    SDL_JoystickClose(dualSense);
    SDL_JoystickClose(steam);
#endif
    // The touch screen (touch_input.h, the Android touch controls): the last device wins.
    {
        auto key = [](SDL_Scancode code) {
            SDL_Event e{};
            e.type = SDL_KEYDOWN;
            e.key.keysym.scancode = code;
            handleEvent(e);
            e.type = SDL_KEYUP;
            handleEvent(e);
        };
        drainEvents();
        noteTouch();
        check(touchActive() && lastInputFamily() == ControllerFamily::PlayStation,
              "touch is the device in use and keeps the pad's prompts");
        check(!controllerLost(0), "no controller-lost box while touch is in use");
        key(SDL_SCANCODE_AC_BACK);
        check(touchActive(), "Android's back button does not leave touch");
        key(SDL_SCANCODE_A);
        check(!touchActive() && lastInputFamily() == ControllerFamily::Keyboard, "a key takes over from touch");
        fsw::touch::push({fsw::touch::Phase::Down, 7, 10, 20});
        fsw::touch::push({fsw::touch::Phase::Up, 7, 12, 22});
        check(touchActive(), "a finger takes it back");
        const auto events = fsw::touch::take();
        check(events.size() == 2 && events[0].phase == fsw::touch::Phase::Down && events[1].phase == fsw::touch::Phase::Up &&
                  events[1].finger == 7 && events[1].x == 12,
              "the fingers' events come in order");
        check(fsw::touch::take().empty(), "the queue is emptied");
        noteKeyboardMouse();
        check(!touchActive(), "the mouse takes over from touch");
        noteTouch();
        check(SDL_JoystickSetVirtualButton(virtualPad, SDL_CONTROLLER_BUTTON_A, SDL_RELEASED) == 0, "release south");
        drainEvents();
        check(SDL_JoystickSetVirtualButton(virtualPad, SDL_CONTROLLER_BUTTON_A, SDL_PRESSED) == 0, "press south");
        drainEvents();
        check(!touchActive(), "a controller takes over from touch");
    }
    SDL_JoystickClose(virtualPad);
    SDL_JoystickClose(ps);
    SDL_JoystickClose(third);
    shutdown();
    check(connectedControllers() == 0, "all controller references released");
    check(lastInputFamily() == ControllerFamily::Keyboard, "keyboard prompts when no controller is attached");
    SDL_Quit();
}
