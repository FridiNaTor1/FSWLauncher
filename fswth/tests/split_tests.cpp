// Split screen without a level: where the windows are, whose ears hear a sound, what belongs to which player.
#include <cmath>
#include <cstdio>
#include <numbers>

#include <SDL.h>

#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "platform/input_frame.h"
#include "platform/pad.h"

using namespace fswth;
using split_screen::Options;
using split_screen::Pair;
using split_screen::Window;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) \
            failures++, std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
    } while (0)

static bool Overlap(const Window &a, const Window &b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

static void Windows() {
    static constexpr int SIZES[][2] = {{640, 480}, {1280, 800}, {1920, 1080}, {3440, 1440}, {5120, 1440}, {1365, 767}};
    for (const auto &size : SIZES)
        for (int count = 1; count <= 4; count++)
            for (const Pair pair : {Pair::AUTOMATIC, Pair::SIDE_BY_SIDE, Pair::ABOVE})
                for (int bits = 0; bits < 4; bits++) {
                    const Options options{pair, (bits & 1) != 0, (bits & 2) != 0};
                    const auto windows = split_screen::Divide(count, size[0], size[1], options);
                    CHECK(static_cast<int>(windows.size()) >= count);
                    int area = 0;
                    for (size_t i = 0; i < windows.size(); i++) {
                        const Window &w = windows[i];
                        CHECK(w.x >= 0 && w.y >= 0 && w.width > 0 && w.height > 0);
                        CHECK(w.x + w.width <= size[0] && w.y + w.height <= size[1]);
                        area += w.width * w.height;
                        for (size_t j = 0; j < i; j++)
                            CHECK(!Overlap(w, windows[j]));
                    }
                    CHECK(area == size[0] * size[1]);
                }
    CHECK((split_screen::Divide(1, 1920, 1080, {})[0] == Window{0, 0, 1920, 1080}));
    CHECK((split_screen::Divide(2, 1920, 1080, {})[1] == Window{0, 540, 1920, 540}));
    CHECK((split_screen::Divide(2, 3440, 1440, {})[1] == Window{1720, 0, 1720, 1440}));
    CHECK((split_screen::Divide(2, 1920, 1080, {.pair = Pair::SIDE_BY_SIDE})[1] == Window{960, 0, 960, 1080}));
    CHECK((split_screen::Divide(4, 1920, 1080, {.row = true})[3] == Window{960, 540, 960, 540}));  // too narrow for a row
    CHECK((split_screen::Divide(4, 5120, 1440, {.row = true})[3] == Window{3840, 0, 1280, 1440}));
    CHECK(split_screen::Divide(3, 1920, 1080, {.wide = false}).size() == 4);  // the last one is free
    CHECK((split_screen::Divide(3, 1920, 1080, {})[0] == Window{0, 0, 1920, 540}));
}

static ZeroMatrix At(float x, float z, float turn) {
    const float c = std::cos(turn), s = std::sin(turn);
    return ZeroMatrix(ZeroVector4(c, 0.0f, s, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f), ZeroVector4(-s, 0.0f, c, 0.0f),
            ZeroVector4(x, 2.0f, z, 1.0f));
}

static bool Near(const ZeroVector3 &a, const ZeroVector3 &b) {
    return (a - b).GetLength() < 1e-3f;
}

static void Ears() {
    auto *engine = new CSoundEngineXACT;  // stays, as in the game
    const ZeroMatrix ears[3] = {At(0.0f, 0.0f, 0.3f), At(100.0f, 0.0f, 2.0f), At(0.0f, 100.0f, -1.0f)};
    // One player: everything as it is
    engine->SetListener(ears[0], ZeroVector3());
    const ZeroVector3 shot(97.0f, 3.0f, 5.0f);
    CHECK(engine->GetNearestListener(shot) == 0 && Near(engine->ToMixer(0, shot, false), shot));
    local_players::SetCount(3);
    int player = 0;
    local_players::ForEach([&] { engine->SetListener(ears[player++], ZeroVector3()); });
    CHECK(engine->GetNearestListener(ZeroVector3(3.0f, 0.0f, 3.0f)) == 0);
    CHECK(engine->GetNearestListener(ZeroVector3(3.0f, 0.0f, 90.0f)) == 2);
    const int nearest = engine->GetNearestListener(shot);
    CHECK(nearest == 1);
    // The mixer has the first one's ears: it hears the shot from where the second one does
    const ZeroVector3 heard = engine->ToMixer(nearest, shot, false);
    const ZeroVector3 own = ears[1].UnrotateVector(shot - ZeroVector3(ears[1].posit___));
    CHECK(Near(ears[0].UnrotateVector(heard - ZeroVector3(ears[0].posit___)), own));
    CHECK(std::fabs(engine->GetListenerDistanceSq(shot) - own.GetLengthSq()) < 1e-2f);
    local_players::SetCount(1);
}

static void Players() {
    CHECK(player_devices::GetKeyboardPlayer() == 0 && !player_devices::IsLost(0));
    player_devices::Set({{false, 5}, {true, -1}, {false, 7}});
    CHECK(player_devices::GetKeyboardPlayer() == 1);
    CHECK(player_devices::IsLost(0) && !player_devices::IsLost(1) && player_devices::IsLost(2) && !player_devices::IsLost(3));
    player_devices::Set({{false, 5}, {false, 7}});
    CHECK(player_devices::GetKeyboardPlayer() == -1);
    player_devices::Set({});

    local_players::SetCount(4);
    local_players::PerPlayer<int> own;
    local_players::ForEach([&] { *own = 10 + local_players::Current(); });
    CHECK(own[0] == 10 && own[3] == 13 && local_players::Current() == 0);
    {
        const local_players::Scope scope(2);
        CHECK(*own == 12);
    }
    local_players::SetCount(1);
}

static void Drain() {
    SDL_Event event;
    while (SDL_PollEvent(&event))
        fsw::pad::handleEvent(event);
}

static SDL_Joystick *Plug(const char *name) {
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.vendor_id = 0x045e;
    desc.product_id = 0x028e;
    desc.name = name;
    SDL_Joystick *joystick = SDL_JoystickOpen(SDL_JoystickAttachVirtualEx(&desc));
    Drain();
    return joystick;
}

static void Unplug(SDL_Joystick *joystick) {
    const SDL_JoystickID id = SDL_JoystickInstanceID(joystick);
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_JoystickGetDeviceInstanceID(i) == id) {
            SDL_JoystickDetachVirtual(i);
            break;
        }
    Drain();
}

// Controllers join with a press, stay with their player, and another one takes the place of one that is unplugged
static void Controllers() {
    using fsw::input::kCross;
    if (SDL_Init(SDL_INIT_JOYSTICK) || !fsw::pad::init()) {
        failures++;
        return;
    }
    Drain();
    SDL_Joystick *pads[3] = {Plug("one"), Plug("two"), Plug("three")};
    int32_t ids[3];
    for (int i = 0; i < 3; i++)
        ids[i] = SDL_JoystickInstanceID(pads[i]);
    const auto press = [&](int pad, bool down) {
        SDL_JoystickSetVirtualButton(pads[pad], SDL_CONTROLLER_BUTTON_A, down ? SDL_PRESSED : SDL_RELEASED);
        Drain();
    };
    fsw::input::KbmState keys;
    player_devices::Device device;
    std::vector<player_devices::Device> players;
    player_devices::Set({});
    CHECK(!player_devices::HasJoined(device, keys));
    for (const int pad : {1, 0}) {
        press(pad, true);
        CHECK(player_devices::HasJoined(device, keys) && device == (player_devices::Device{false, ids[pad]}));
        CHECK(!player_devices::HasJoined(device, keys));  // once for a press
        players.push_back({false, ids[pad]});
        player_devices::Set(players);
        press(pad, false);
        CHECK(!player_devices::HasJoined(device, keys));
        press(pad, true);
        CHECK(!player_devices::HasJoined(device, keys));  // has a player
        press(pad, false);
        player_devices::HasJoined(device, keys);
    }
    const auto pressed = [&](int player) { return (player_devices::Read(false)[static_cast<size_t>(player)].buttons & kCross) != 0; };
    press(0, true);
    CHECK(!pressed(0) && pressed(1));
    press(0, false);
    press(2, true);
    CHECK(!pressed(0) && !pressed(1));  // nobody's

    // The first player's goes: one that is free becomes theirs, the second player's stays
    Unplug(pads[1]);
    player_devices::Read(false);
    CHECK(!player_devices::IsLost(0) && player_devices::Get()[0].controller != ids[1] && player_devices::Get()[1].controller == ids[0]);
    if (SDL_NumJoysticks() == 2) {  // no real ones at this machine
        CHECK(player_devices::Get()[0].controller == ids[2] && pressed(0) && !pressed(1));
        // Nothing free any more
        Unplug(pads[2]);
        player_devices::Read(false);
        CHECK(player_devices::IsLost(0) && !player_devices::IsLost(1) && !player_devices::Read(false)[0].connected);
        SDL_Joystick *back = Plug("back");
        CHECK(player_devices::Read(false)[0].connected && !player_devices::IsLost(0));
        CHECK(player_devices::Get()[0].controller == SDL_JoystickInstanceID(back));
    }
    player_devices::Set({});
}

int main(int, char **) {
    Windows();
    Controllers();
    Ears();
    Players();
    std::printf("split_tests: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
