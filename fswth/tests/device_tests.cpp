// Changing the device while playing: two controllers (SDL's virtual ones of two makers), keys and the mouse through SDL's
// events, in the menus and in a mission. The pictures of the buttons belong to the new device in the same step, nothing
// held on the old one goes on, and a controller that is unplugged stops the game.
//   th_device_tests [--pictures DIR]
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/runtime/prompts.h"
#include "fswth/tests/driver.h"
#include "platform/pad.h"

using namespace fswth;
using namespace fswth::driver;
using prompts::Family;

namespace {

int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            failures++; \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

std::filesystem::path g_Pictures;

void Show(const char *what) {
    if (g_Pictures.empty())
        return;
    display::TakePicture(g_Pictures / (std::string(what) + ".png"));
    Frames(1);
}

struct Pad {
    SDL_Joystick *joystick = nullptr;
    Family family;

    Pad(const char *name, uint16_t vendor, uint16_t product, Family is) : family(is) {
        SDL_VirtualJoystickDesc desc{};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        desc.naxes = SDL_CONTROLLER_AXIS_MAX;
        desc.vendor_id = vendor;
        desc.product_id = product;
        desc.name = name;
        joystick = SDL_JoystickOpen(SDL_JoystickAttachVirtualEx(&desc));
        Axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        Axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
    }
    void Button(int button, bool down) const {
        SDL_JoystickSetVirtualButton(joystick, button, down ? SDL_PRESSED : SDL_RELEASED);
    }
    void Axis(int axis, int value) const {
        SDL_JoystickSetVirtualAxis(joystick, axis, static_cast<Sint16>(value));
    }
    void Unplug() const {
        const SDL_JoystickID id = SDL_JoystickInstanceID(joystick);
        for (int i = 0; i < SDL_NumJoysticks(); i++)
            if (SDL_JoystickGetDeviceInstanceID(i) == id) {
                SDL_JoystickDetachVirtual(i);
                return;
            }
    }
};

void KeyEvent(SDL_Scancode code, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = code;
    event.key.keysym.sym = SDL_GetKeyFromScancode(code);
    SDL_PushEvent(&event);
}

void MouseMotion(int x, int y) {
    SDL_Event event{};
    event.type = SDL_MOUSEMOTION;
    event.motion.x = 300 + x, event.motion.y = 200 + y;
    event.motion.xrel = x, event.motion.yrel = y;
    SDL_PushEvent(&event);
}

void MouseButton(int button, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.button = static_cast<Uint8>(button);
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.button.x = 300, event.button.y = 200;
    SDL_PushEvent(&event);
}

// What the texts and the HUD show for the console's A now
bool Shows(Family family) {
    return prompts::GetFamily() == family && prompts::IsKeyboard() == (family == Family::Keyboard);
}

ZeroTexGroup *Picture() {
    return prompts::GetPicture(u'A').texture;
}

bool Neutral() {
    const gamepad::State &pad = gamepad::Get(0);
    const auto still = [](int16_t axis) { return axis > -2000 && axis < 2000; };
    return !pad.buttons && std::all_of(std::begin(pad.analog), std::end(pad.analog), [](uint8_t v) { return !v; }) &&
            still(pad.leftX) && still(pad.leftY) && still(pad.rightX) && still(pad.rightY);
}

// Everything let go: nothing goes on, for one step after the other
void CheckNeutral(int line) {
    Frames(2);
    for (int i = 0; i < 10; i++) {
        Frames(1);
        if (!Neutral()) {
            failures++;
            std::printf("%s:%d: something is still held\n", __FILE__, line);
            return;
        }
    }
}

// Every device after every other, with a button of the one before still held when the next one begins
void Change(const Pad &xbox, const Pad &sony) {
    enum { XBOX, SONY, KEYS, MOUSE, COUNT };
    const auto hold = [&](int device, bool down) {
        // Nothing that changes a menu or a mission: a click of the left stick, F12, a little way of the mouse
        if (device == XBOX || device == SONY)
            (device == XBOX ? xbox : sony).Button(SDL_CONTROLLER_BUTTON_LEFTSTICK, down);
        else if (device == KEYS)
            KeyEvent(SDL_SCANCODE_F12, down);
        else if (down)
            MouseMotion(6, 0);
    };
    const Family family[COUNT] = {Family::Xbox, Family::PlayStation, Family::Keyboard, Family::Keyboard};
    ZeroTexGroup *pictures[COUNT] = {};
    for (int from = 0; from < COUNT; from++)
        for (int to = 0; to < COUNT; to++) {
            if (from == to)
                continue;
            hold(from, true);
            Frames(1);
            CHECK(Shows(family[from]));
            pictures[from] = Picture();
            hold(to, true);
            Frames(1);  // one step
            if (!Shows(family[to])) {
                failures++;
                std::printf("from device %d to %d: the pictures did not follow\n", from, to);
            }
            CHECK((family[from] == family[to]) == (Picture() == pictures[from]) || !pictures[from]);
            hold(from, false);
            Frames(1);
            CHECK(Shows(family[to]));  // letting go is no use of it
            hold(to, false);
            CheckNeutral(__LINE__);
        }
    CHECK(pictures[XBOX] && pictures[SONY] && pictures[XBOX] != pictures[SONY]);
}

void Tap(const Pad &pad, int button, int wait = 40) {
    pad.Button(button, true);
    Frames(3);
    pad.Button(button, false);
    Frames(wait);
}

float Azimuth() {
    return g_CameraManager->_CameraMain._Azimuth;
}

}  // namespace

int main(int argc, char **argv) {
    for (int i = 1; i + 1 < argc; i += 2)
        if (!std::strcmp(argv[i], "--pictures"))
            g_Pictures = argv[i + 1];
    Install();
    const std::filesystem::path user = NewUserFolder();
    if (SDL_Init(SDL_INIT_EVENTS | SDL_INIT_JOYSTICK)) {
        std::printf("skipped: %s\n", SDL_GetError());
        return 77;
    }
    if (SDL_NumJoysticks()) {
        std::puts("skipped: a controller is connected to this machine");
        return 77;
    }
    // The menus and the start of a mission with the driver's own pad; the devices are there from the beginning
    g_Devices = true;
    CHECK(Start(user, g_Pictures.empty() ? g_Pictures : g_Pictures / "x"));
    const Pad xbox("Xbox 360 Controller", 0x045e, 0x028e, Family::Xbox);
    const Pad sony("DualSense Wireless Controller", 0x054c, 0x0ce6, Family::PlayStation);
    Frames(5);
    CHECK(fsw::pad::connectedControllers() == 2);
    Change(xbox, sony);

    // The menu obeys whoever it is
    const int first = Selected();
    Tap(xbox, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    CHECK(Selected() != first);
    KeyEvent(SDL_SCANCODE_UP, true);
    Frames(3);
    KeyEvent(SDL_SCANCODE_UP, false);
    Frames(40);
    CHECK(Selected() == first);
    Tap(sony, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    CHECK(Selected() != first);
    Show("menu-playstation");
    KeyEvent(SDL_SCANCODE_UP, true);
    Frames(3);
    KeyEvent(SDL_SCANCODE_UP, false);
    Frames(40);
    Show("menu-keyboard");

    CHECK(ChooseMission(5) && Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
    if (failures)
        End(failures, user);
    for (int i = 0; i < 3000 && CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE); i++)
        Frame();
    for (int i = 0; i < 90; i++)
        Frame();
    Change(xbox, sony);

    // A stick held on one controller while another device takes over: the camera stops when the new one is in use
    xbox.Axis(SDL_CONTROLLER_AXIS_RIGHTX, 32767);
    Frames(15);
    float azimuth = Azimuth();
    Frames(5);
    CHECK(azimuth != Azimuth());
    Show("mission-xbox");
    sony.Button(SDL_CONTROLLER_BUTTON_LEFTSTICK, true);
    Frames(1);
    CHECK(Shows(Family::PlayStation) && Neutral() == false);  // only the click of the stick
    CHECK(gamepad::Get(0).rightX < 2000 && gamepad::Get(0).buttons == gamepad::LEFT_THUMB);
    sony.Button(SDL_CONTROLLER_BUTTON_LEFTSTICK, false);
    CheckNeutral(__LINE__);
    Show("mission-playstation");
    xbox.Axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
    CheckNeutral(__LINE__);
    CHECK(Shows(Family::PlayStation));

    // The mouse turns the camera at once, a controller takes it back
    azimuth = Azimuth();
    for (int i = 0; i < 10; i++) {
        MouseMotion(20, 0);
        Frames(1);
    }
    CHECK(Shows(Family::Keyboard) && Azimuth() != azimuth && mission_mouse::GetUse() == mission_mouse::CAPTURED);
    Show("mission-keyboard");
    Frames(30);
    azimuth = Azimuth();
    sony.Axis(SDL_CONTROLLER_AXIS_RIGHTX, -32768);
    Frames(20);
    CHECK(Shows(Family::PlayStation) && Azimuth() != azimuth);
    sony.Axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
    CheckNeutral(__LINE__);

    // A key and a mouse button held while the controller plays, let go meanwhile
    KeyEvent(SDL_SCANCODE_TAB, true);
    MouseButton(SDL_BUTTON_MIDDLE, true);
    Frames(10);
    Tap(xbox, SDL_CONTROLLER_BUTTON_LEFTSTICK, 5);
    KeyEvent(SDL_SCANCODE_TAB, false);
    MouseButton(SDL_BUTTON_MIDDLE, false);
    CheckNeutral(__LINE__);
    CHECK(!frame::GetKeys().key(SDL_SCANCODE_TAB) && !frame::GetKeys().mouseButtons);

    // The one in use is unplugged with a button held: the other one is there
    CHECK(State() == NETSTATE_SINGLEPLAYERLOOP || State() == NETSTATE_HINT);
    xbox.Button(SDL_CONTROLLER_BUTTON_LEFTSTICK, true);
    xbox.Axis(SDL_CONTROLLER_AXIS_RIGHTX, 32767);
    Frames(5);
    xbox.Unplug();
    CheckNeutral(__LINE__);
    CHECK(State() != NETSTATE_XBCONTROLLERLOST);
    // The last one too: the game stops until it is back or somebody presses the keyboard's key for START
    sony.Button(SDL_CONTROLLER_BUTTON_LEFTSTICK, true);
    Frames(3);
    sony.Unplug();
    Frames(30);
    CHECK(State() == NETSTATE_XBCONTROLLERLOST && Neutral());
    Show("lost");
    const Pad back("DualSense Wireless Controller", 0x054c, 0x0ce6, Family::PlayStation);
    Frames(10);
    CHECK(State() == NETSTATE_XBCONTROLLERLOST);
    Tap(back, SDL_CONTROLLER_BUTTON_START);
    CHECK(State() == NETSTATE_SINGLEPLAYERLOOP || State() == NETSTATE_HINT);
    CHECK(Shows(Family::PlayStation));
    back.Unplug();
    Frames(30);
    CHECK(State() == NETSTATE_XBCONTROLLERLOST);
    KeyEvent(SDL_SCANCODE_RETURN, true);
    Frames(3);
    KeyEvent(SDL_SCANCODE_RETURN, false);
    Frames(40);
    CHECK(State() == NETSTATE_SINGLEPLAYERLOOP || State() == NETSTATE_HINT);
    CHECK(Shows(Family::Keyboard));
    CheckNeutral(__LINE__);
    End(failures, user);
}
