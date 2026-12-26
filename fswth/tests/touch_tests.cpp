// The touch controls (input/InputSysTouch.h): fingers in, the controller's buttons, the pointer or the menus' mouse out;
// every order that a controller can give has its place on the screen; and, with the game's data, the way from the title
// into a mission and through its pause menu with taps alone.
//   th_touch_tests [--pictures DIR]
#include <cstdio>
#include <cstring>
#include <set>

#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/input/InputSysBindings.h"
#include "fswth/runtime/prompts.h"
#include "fswth/tests/driver.h"
#include "fswth/ui/menueffects/CLegendsUI.h"
#include "fswth/tests/touch_hands.h"
#include "platform/pad.h"
#include "platform/prompt_cells.h"

using namespace fswth;
using namespace fswth::driver;
using namespace fswth::mission_touch;
using namespace fsw::input;
using fsw::touch::Event;
using fsw::touch::Phase;

namespace {

int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            failures++; \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

constexpr float DT = 1.0f / 30.0f;

Context Hud(Mode mode) {
    Context c;
    c.screen = Screen::HUD;
    c.mode = mode;
    c.width = 2340;
    c.height = 1080;
    c.hudLeft = 450.0f;
    c.hudRight = 1890.0f;
    c.soldiers = {{{600.0f, 850.0f, 50.0f}, {680.0f, 930.0f, 50.0f}, {600.0f, 1010.0f, 50.0f}, {520.0f, 930.0f, 50.0f}}};
    return c;
}

const Button *Find(const Controls &controls, uint16_t bit) {
    for (const Button &button : controls.GetButtons())
        if (button.shown && button.bit == bit)
            return &button;
    return nullptr;
}

const Button *FindMove(const Controls &controls) {
    for (const Button &button : controls.GetButtons())
        if (button.shown && button.kind == Button::MOVE)
            return &button;
    return nullptr;
}

Event At(Phase phase, int64_t finger, const Button *pButton, float dx = 0.0f, float dy = 0.0f) {
    return {phase, finger, pButton->place.x + dx, pButton->place.y + dy};
}

// ---- every order

void Reach() {
    static constexpr struct {
        bindings::Situation situation;
        Mode mode;
    } MODES[] = {{bindings::TEAM, Mode::TEAM}, {bindings::MOVEMENT, Mode::MOVE}, {bindings::TARGET, Mode::SECTOR}, {bindings::GRENADE, Mode::GRENADE},
            {bindings::PRECISION, Mode::PRECISION}, {bindings::VEHICLE, Mode::VEHICLE}, {bindings::VEHICLE_CURSOR, Mode::VEHICLE_MOVE},
            {bindings::VEHICLE_CURSOR, Mode::VEHICLE_TARGET}, {bindings::RADAR, Mode::RADAR}};
    for (const bool bOpFor : {false, true})
        for (const auto &[situation, mode] : MODES) {
            Controls controls;
            Context context = Hud(mode);
            context.opFor = bOpFor;
            controls.Update(context, {}, DT);
            for (int i = 0; i < bindings::COMMAND_COUNT; i++) {
                const bindings::Info &info = bindings::GetInfo(i);
                if (!(info.situations >> situation & 1) || !info.pad)
                    continue;
                const wchar text[] = {'{', prompts::GetCode(info.name), '}', 0};  // as in a lesson
                const prompts::PadCode code = prompts::GetPadCode(text);
                const bool bArm = i >= bindings::SOLDIER_UP && i <= bindings::SOLDIER_RIGHT;
                const bool bHas = code.move ? FindMove(controls) || mode == Mode::SECTOR : bArm || Find(controls, code.bit);
                // The aimed shot is the leader's alone: its button takes one back
                const bool bAim = mode == Mode::PRECISION && (i == bindings::REPORTS || i == bindings::SWITCH_TEAMS || i == bindings::TEAM1 ||
                        i == bindings::TEAM2 || i == bindings::CANCEL);
                // A fire team's two halves are given orders with a cursor; without one the two buttons do nothing
                const bool bHalf = (i == bindings::TEAM1 || i == bindings::TEAM2) && !bOpFor && (mode == Mode::TEAM || mode == Mode::GRENADE);
                // A vehicle has none
                const bool bCrew = (i == bindings::TEAM1 || i == bindings::TEAM2) && (mode == Mode::VEHICLE || mode == Mode::VEHICLE_MOVE ||
                        mode == Mode::VEHICLE_TARGET);
                const bool bUnits = i == bindings::ORDER_TYPE && mode == Mode::RADAR && !bOpFor;
                if (!bHas && !bAim && !bHalf && !bCrew && !bUnits) {
                    failures++;
                    std::printf("no touch button for %s, mode %d, other side %d\n", info.name, static_cast<int>(mode), bOpFor);
                }
            }
            // Nothing lies on something else, on a phone, a tablet and between them
            for (const int width : {2340, 1440, 1728, 1920}) {
                context.width = width;
                context.hudLeft = static_cast<float>(width) * 0.5f - 720.0f;
                context.hudRight = static_cast<float>(width) * 0.5f + 720.0f;
                Controls wide;
                wide.Update(context, {}, DT);
                const auto &buttons = wide.GetButtons();
                for (size_t i = 0; i < buttons.size(); i++)
                    for (size_t k = i + 1; buttons[i].shown && k < buttons.size(); k++) {
                        const auto &a = buttons[i].place, &b = buttons[k].place;
                        if (buttons[k].shown && std::hypot(a.x - b.x, a.y - b.y) < (a.r + b.r) * 0.98f) {
                            failures++;
                            std::printf("mode %d, width %d: buttons %zu and %zu overlap\n", static_cast<int>(mode), width, i, k);
                        }
                    }
            }
        }
}

// ---- fingers

void Buttons() {
    Controls c;
    Context team = Hud(Mode::TEAM);
    c.Update(team, {}, DT);
    const Button aim = *Find(c, kSquare);
    Output out = c.Update(team, {At(Phase::Down, 1, &aim)}, DT);
    CHECK(out.buttons == kSquare && out.lx < 0 && !out.mouse);
    for (int i = 0; i < 30; i++)
        out = c.Update(team, {}, DT);
    CHECK(out.buttons == kSquare);
    out = c.Update(team, {At(Phase::Up, 1, &aim)}, DT);
    CHECK(!out.buttons);
    // down and up between two steps
    out = c.Update(team, {At(Phase::Down, 2, &aim), At(Phase::Up, 2, &aim)}, DT);
    CHECK(out.buttons == kSquare);
    CHECK(!c.Update(team, {}, DT).buttons);
    // MOVE is for its own tap
    const Button move = *FindMove(c);
    CHECK(!c.Update(team, {At(Phase::Down, 3, &move)}, DT).move);
    out = c.Update(team, {At(Phase::Up, 3, &move)}, DT);
    CHECK(out.move && !out.buttons);
    // a soldier of the D-pad
    out = c.Update(team, {{Phase::Down, 4, 680.0f, 930.0f}, {Phase::Up, 4, 680.0f, 930.0f}}, DT);
    CHECK(out.buttons == kRight);
    c.Update(team, {}, DT);
    // free screen: the camera
    c.Update(team, {{Phase::Down, 5, 1100.0f, 400.0f}}, DT);
    out = c.Update(team, {{Phase::Move, 5, 1200.0f, 400.0f}}, DT);
    CHECK(out.rx > 200 && out.lx < 0 && !out.pointer);
    out = c.Update(team, {{Phase::Up, 5, 1200.0f, 400.0f}}, DT);
    CHECK(out.rx < 0 && !out.buttons);
}

void Radials() {
    Controls c;
    Context context = Hud(Mode::TEAM);
    c.Update(context, {}, DT);
    const Button cover = *Find(c, kCircle);
    // held, the menu comes, swiped to the left, let go when the menu has seen it
    c.Update(context, {At(Phase::Down, 1, &cover)}, DT);
    for (int i = 0; i < 8; i++)
        c.Update(context, {}, DT);
    context.radial = true;
    CHECK(c.Update(context, {}, DT).buttons == kCircle);
    Output out = c.Update(context, {At(Phase::Move, 1, &cover, -150.0f)}, DT);
    CHECK(out.buttons == kCircle && out.lx <= 1 && out.ly == 128);
    for (int i = 0; i < 6; i++)
        out = c.Update(context, {}, DT);
    out = c.Update(context, {At(Phase::Up, 1, &cover, -150.0f)}, DT);
    CHECK(!(out.buttons & kCircle));
    context.radial = false;
    for (int i = 0; i < 3; i++)
        out = c.Update(context, {}, DT);
    CHECK(!out.buttons && out.lx < 0);
    // a quick swipe: the button stays down until the menu was there and has seen the way
    c.Reset();
    c.Update(context, {}, DT);
    c.Update(context, {At(Phase::Down, 2, &cover)}, DT);
    out = c.Update(context, {At(Phase::Move, 2, &cover, 0.0f, -150.0f), At(Phase::Up, 2, &cover, 0.0f, -150.0f)}, DT);
    CHECK(out.buttons == kCircle && out.lx < 0);
    context.radial = true;
    int seen = 0, steps = 0;
    for (; steps < 20 && (out = c.Update(context, {}, DT)).buttons; steps++)
        seen += out.ly >= 0 && out.ly <= 1;
    CHECK(seen >= 3 && steps < 20);
    // the way back to the middle: nothing chosen
    c.Reset();
    context.radial = false;
    c.Update(context, {}, DT);
    c.Update(context, {At(Phase::Down, 3, &cover)}, DT);
    context.radial = true;
    c.Update(context, {At(Phase::Move, 3, &cover, 150.0f)}, DT);
    out = c.Update(context, {At(Phase::Move, 3, &cover)}, DT);
    CHECK(out.buttons == kCircle);
}

void Latches() {
    Controls c;
    Context context = Hud(Mode::TEAM);
    c.Update(context, {}, DT);
    const Button zoom = *Find(c, kL2);
    const auto tap = [&](const Button &button) {
        c.Update(context, {At(Phase::Down, 1, &button)}, DT);
        return c.Update(context, {At(Phase::Up, 1, &button)}, DT).buttons;
    };
    CHECK(tap(zoom) == kL2);
    context.zoomed = true;
    for (int i = 0; i < 60; i++)
        CHECK(c.Update(context, {}, DT).buttons == kL2);
    CHECK(!tap(zoom));
    context.zoomed = false;
    // the game does not take it: it lets go by itself
    CHECK(tap(zoom) == kL2);
    for (int i = 0; i < 60; i++)
        c.Update(context, {}, DT);
    CHECK(!c.Update(context, {}, DT).buttons);
    // the aimed shot, fired, and back
    const Button shot = *Find(c, kR2);
    CHECK(tap(shot) == kR2);
    context = Hud(Mode::PRECISION);
    context.precision = true;
    c.Update(context, {}, DT);
    const Button fire = *Find(c, kCross);
    CHECK(c.Update(context, {At(Phase::Down, 2, &fire)}, DT).buttons == (kCross | kR2));
    CHECK(c.Update(context, {At(Phase::Up, 2, &fire)}, DT).buttons == kR2);
    CHECK(!tap(*Find(c, kR2)));
    // the map stays after a longer press on TEAM
    context = Hud(Mode::TEAM);
    c.Reset();
    c.Update(context, {}, DT);
    const Button map = *Find(c, kTriangle);
    c.Update(context, {At(Phase::Down, 3, &map)}, DT);
    context = Hud(Mode::RADAR);
    CHECK(c.Update(context, {}, DT).buttons == kTriangle);
    CHECK(c.Update(context, {At(Phase::Up, 3, &map)}, DT).buttons == kTriangle);
    // a tap on it is the pointer and then a click, there
    Output out = c.Update(context, {{Phase::Down, 4, 1000.0f, 500.0f}}, DT);
    CHECK(out.pointer && !out.click && out.x == 1000.0f);
    out = c.Update(context, {{Phase::Up, 4, 1002.0f, 500.0f}}, DT);
    int clicks = out.click;
    for (int i = 0; i < 6; i++) {
        out = c.Update(context, {}, DT);
        clicks += out.click;
        CHECK(!out.click || out.x == 1002.0f);
    }
    CHECK(clicks == 1);
    CHECK(!tap(*Find(c, kTriangle)));
}

void Pointers() {
    Controls c;
    Context context = Hud(Mode::MOVE);
    c.Update(context, {}, DT);
    Output out = c.Update(context, {{Phase::Down, 1, 1000.0f, 500.0f}}, DT);
    CHECK(out.pointer && out.x == 1000.0f && out.y == 500.0f && out.rx < 0);
    // the second one turns the camera
    c.Update(context, {{Phase::Down, 2, 1300.0f, 400.0f}}, DT);
    out = c.Update(context, {{Phase::Move, 2, 1200.0f, 400.0f}}, DT);
    CHECK(out.pointer && out.rx >= 0 && out.rx < 60);
    // the order is for the place that was seen
    const Button go = *Find(c, kCross);
    out = c.Update(context, {At(Phase::Down, 3, &go)}, DT);
    CHECK(!out.pointer && out.buttons == kCross);
    // another state: the fingers that stay down mean nothing any more
    c.Update(context, {At(Phase::Up, 3, &go)}, DT);
    context = Hud(Mode::TEAM);
    out = c.Update(context, {{Phase::Move, 1, 900.0f, 500.0f}}, DT);
    CHECK(!out.pointer && out.lx < 0);
    // a film: only the pause
    context.screen = Screen::CUTSCENE;
    c.Update(context, {}, DT);
    int shown = 0;
    for (const Button &button : c.GetButtons())
        shown += button.shown;
    CHECK(shown == 1 && Find(c, kStart));
    // a menu: the finger is the mouse
    context.screen = Screen::MENU;
    c.Update(context, {}, DT);
    out = c.Update(context, {{Phase::Down, 9, 700.0f, 300.0f}, {Phase::Up, 9, 700.0f, 300.0f}}, DT);
    bool bDown = false, bUp = false;
    for (int i = 0; i < 6; i++) {
        bDown |= out.mouse && out.mouseDown && out.x == 700.0f;
        bUp |= bDown && !out.mouseDown;
        out = c.Update(context, {}, DT);
    }
    CHECK(bDown && bUp && !out.buttons);
}

// ---- the game

std::filesystem::path g_Pictures;

void Show(const char *what) {
    if (g_Pictures.empty())
        return;
    display::TakePicture(g_Pictures / (std::string(what) + ".png"));
    Frames(1);
}

// With the touch screen alone
bool Tap(uint16_t button, enetstate wanted, int tries = 20) {
    PadState pad;
    for (int i = 0; i < tries && State() != wanted; i++)
        for (int n = 0; n < 40 && State() != wanted; n++) {
            pad.buttons = n < 3 ? button : 0;
            touch_hands::g_Hands.Play(pad);
            Frames(1);
        }
    return State() == wanted;
}

bool TapControl(CUIControl *pControl, enetstate wanted) {
    ZeroVector3 min(1e7f, 1e7f, 1e7f), max(-1e7f, -1e7f, -1e7f);
    pControl->GetExtents(min, max);
    const Context &c = Get().GetContext();
    const float scale = std::min(static_cast<float>(c.width) / 640.0f, static_cast<float>(c.height) / 480.0f);
    const float x = static_cast<float>(c.width) * 0.5f + ((min.x + max.x) * 0.5f - 320.0f) * scale;
    const float y = static_cast<float>(c.height) * 0.5f + ((min.y + max.y) * 0.5f - 240.0f) * scale;
    static int64_t s_Finger = 5000;
    fsw::touch::push({Phase::Down, ++s_Finger, x, y});
    Frames(2);
    fsw::touch::push({Phase::Up, s_Finger, x, y});
    for (int i = 0; i < 60 && State() != wanted; i++)
        Frames(1);
    return State() == wanted;
}

// The entry of the list of the page that is open
bool TapEntry(int entry, enetstate wanted) {
    Frames(30);
    CUIMenu *pMenu = CStateUpdate::Get()._pCurrentMenu;
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    CUIControl *pEntry = pList ? pList->GetChild(entry) : nullptr;
    if (pEntry && pEntry->GetWidth() <= 0.0f)  // only its words are as large as they are
        pEntry = pEntry->GetChild(0);
    return pEntry && TapControl(pEntry, wanted);
}

void Play(const std::filesystem::path &user) {
    CHECK(Start(user, g_Pictures.empty() ? g_Pictures : g_Pictures / "x", false));
    CHECK(fsw::touch::enabled());
    CHECK(Tap(kCross, NETSTATE_MAINMENU, 60));
    CHECK(IsActive() && prompts::IsTouch());
    Frames(30);
    Show("main");
    CHECK(TapEntry(0, NETSTATE_PLAYMENU));
    Frames(30);
    Show("play");
    CHECK(Tap(kCircle, NETSTATE_MAINMENU, 2));
    // The cloud save: without an account first the sign-in. From there to the page with the card
    CHECK(TapEntry(4, NETSTATE_PROFILESELECTION));
    Frames(30);
    Show("profiles");
    CHECK(TapControl(g_Legends->CloudUploadText, NETSTATE_CHOOSEACCOUNT));
    CHECK(Tap(kCircle, NETSTATE_PROFILESELECTION, 2));
    Frames(30);
    CHECK(TapControl(g_Legends->CloudDownloadText, NETSTATE_CHOOSEACCOUNT));
    CHECK(TapEntry(0, NETSTATE_GAMESPY_LOGIN));
    CHECK(TapEntry(4, NETSTATE_DISCORD));
    Frames(30);
    Show("discord");
    CHECK(TapEntry(1, NETSTATE_GAMESPY_LOGIN));
    CHECK(Tap(kCircle, NETSTATE_CHOOSEACCOUNT, 2));
    CHECK(Tap(kCircle, NETSTATE_PROFILESELECTION, 2));
    CHECK(TapEntry(1, NETSTATE_MAINMENU));
    Frames(30);
    CHECK(SelectEntry(0));
}

// Android's back button: the system sends the press and the release at once
void PressBack() {
    SDL_Event event{};
    event.key.keysym.scancode = SDL_SCANCODE_AC_BACK;
    for (const uint32_t type : {SDL_KEYDOWN, SDL_KEYUP}) {
        event.type = type;
        fsw::pad::handleEvent(event);  // not by SDL's queue: SDL 2 on top of SDL 3 loses this key
    }
    Frames(40);
}

// While the fingers play it pauses a mission, and on its pages it goes back; nothing is given up without a question
void Back() {
    CHECK(ChooseMission(5) && driver::Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
    for (int i = 0; i < 3000 && CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE); i++)
        Frame();
    for (int i = 0; i < 90; i++)
        Frame();
    SDL_Event finger{};
    finger.type = SDL_FINGERDOWN;
    fsw::pad::handleEvent(finger);
    Frames(5);
    CHECK(IsActive() && State() == NETSTATE_SINGLEPLAYERLOOP);
    PressBack();
    CHECK(IsActive() && State() == NETSTATE_SINGLEPLAYERPAUSEMENU);
    Show("back");
    PressBack();
    CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
    // The map
    PadState pad;
    for (int n = 0; n < 60; n++) {
        pad.buttons = n < 3 ? kTriangle : 0;
        touch_hands::g_Hands.Play(pad);
        Frames(1);
    }
    CHECK(State() == NETSTATE_RADARMAP);
    PressBack();
    CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
    PressBack();
    for (const auto &[entry, page] : {std::pair{1, NETSTATE_REPLAYNAMESELECTION}, std::pair{2, NETSTATE_OPTIONS}}) {
        CHECK(State() == NETSTATE_SINGLEPLAYERPAUSEMENU && SelectEntry(entry));
        Press(gamepad::A);
        CHECK(State() == page);
        PressBack();
    }
    // The original's question before the end takes only its two answers
    CHECK(State() == NETSTATE_SINGLEPLAYERPAUSEMENU && SelectEntry(3));
    Press(gamepad::A);
    CHECK(State() == NETSTATE_QUITCONFIRMMENU);
    PressBack();
    CHECK(State() == NETSTATE_QUITCONFIRMMENU);
}

}  // namespace

int main(int argc, char **argv) {
    if (!fsw::touch::enabled()) {
        std::puts("skipped: needs FSW_DEV_TOUCH=1");  // asked for before main()
        return 77;
    }
    if (argc > 2 && !std::strcmp(argv[1], "--pictures"))
        g_Pictures = argv[2];
    Reach();
    Buttons();
    Radials();
    Latches();
    Pointers();
    std::printf("%d failures without the game\n", failures);
    if (failures || !std::getenv("FSW_TEST_TH_INSTALL"))
        return failures != 0;
    Install();
    const std::filesystem::path user = NewUserFolder();
    g_Devices = true;
    Play(user);
    Back();
    End(failures, user);
}
