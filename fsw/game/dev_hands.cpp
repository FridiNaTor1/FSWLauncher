#include "game/dev_hands.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

#include "dev_switch.h"
#include "game/camera.h"
#include "game/objects.h"
#include "game/hud_cmd.h"
#include "game/hud_dpad.h"
#include "game/kbm_bindings.h"
#include "game/kbm_input.h"
#include "mmi/system.h"
#include "platform/touch_input.h"
#include "render/frame_layout.h"
#include "ui/touch_hints.h"
#include "ui/touch_ui.h"

namespace fsw::game::hands {
namespace {

using ui::touch::Mode;

struct State {
    int now = 0;
    // touch: a finger each for the buttons, the free screen (the cursor, the aim) and the camera
    bool down[4] = {};
    float x[4] = {}, y[4] = {};
    int tapUntil = 0, nextTap = 0, latchAt = -1000;
    uint16_t button = 0, missing = 0;
    // keyboard and mouse
    int mouseX = 5000, mouseY = 5000;
    int keyUntil = 0, key = -1;
    uint16_t last = 0;
};
State g;
Fingers gPush = nullptr;

float Part(uint8_t v) { return (float(v) - 128) / 127; }
bool Far(uint8_t v) { return std::abs(int(v) - 128) > 8; }

void Finger(int id, bool down, float x, float y) {
    using touch::Phase;
    if (!down && !g.down[id]) return;
    if (down && g.down[id] && x == g.x[id] && y == g.y[id]) return;
    if (!down) x = g.x[id], y = g.y[id];
    gPush({!down ? Phase::Up : g.down[id] ? Phase::Move : Phase::Down, id, x, y});
    g.down[id] = down, g.x[id] = x, g.y[id] = y;
}

void Miss(uint16_t bit, Mode mode) {
    if (g.missing == bit) return;
    g.missing = bit;
    MMI::BootLog("hands: nothing for button %04x in mode %d", unsigned(bit), int(mode));
}

// The place in window pixels, held in the window (its edge turns the camera)
bool PlaceAt(const scene::Vec3& place, int w, int h, float* x, float* y) {
    const auto* camera = GetVideoCamera();
    if (!camera) return false;
    auto at = kbm::PointAt(place, *camera, render::ComputeFrameLayout(w, h));
    if (!at) {
        const auto d = place - camera->local.Translation();
        *x = scene::Dot(d, camera->local.Row(2)) > 0 ? float(w) * .99f : float(w) * .01f, *y = float(h) * .5f;
        return true;
    }
    // (a man's hand shakes: FSW_DEV_SHAKE, pixels of 720)
    static const float shake = [] {
        const char* v = fsw::DevSwitch("FSW_DEV_SHAKE");
        return v ? float(std::atof(v)) : 0.f;
    }();
    static std::minstd_rand random(1);
    static float dx = 0, dy = 0;
    if (shake > 0 && g.now % 40 == 0) {
        std::uniform_real_distribution<float> off(-shake, shake);
        dx = off(random) * float(h) / 720, dy = off(random) * float(h) / 720;
    }
    (*at)[0] += dx, (*at)[1] += dy;
    *x = std::clamp((*at)[0], float(w) * .01f, float(w) * .99f);
    *y = std::clamp((*at)[1], float(h) * .01f, float(h) * .99f);
    return true;
}

void Touch(const Wish& wish, int w, int h) {
    using namespace ui::touch;
    const auto& controls = Get();
    const auto& ctx = controls.Last();
    if (!Active()) {  // the first touch takes over from the pad
        if (g.now % 20 == 5) Finger(3, true, float(w) * .5f, float(h) * .4f);
        if (g.now % 20 == 8) Finger(3, false, 0, 0);
        return;
    }
    if (ctx.screen != Screen::Hud) {
        for (int i = 0; i < 4; ++i) Finger(i, false, 0, 0);
        return;
    }
    const auto& buttons = controls.Buttons();
    const auto tap = [&](const Button& b) {
        if (g.now < g.nextTap || g.down[0]) return;
        Finger(0, true, b.x, b.y);
        g.tapUntil = g.now + 6, g.nextTap = g.now + 45;
    };
    // The toggles: soldier view and zoom
    if (g.now - g.latchAt > 45)
        for (const auto& [slot, bit, on] : {std::tuple{kSoldier, input::kR1, ctx.soldierView}, std::tuple{kZoom, input::kL1, ctx.zoomed}}) {
            if (bool(wish.pad.buttons & bit) == on) continue;
            if (!buttons[slot].shown) Miss(bit, ctx.mode);
            else tap(buttons[slot]), g.latchAt = g.now;
        }
    const uint16_t want = wish.pad.buttons & ~(input::kR1 | input::kL1);
    if (g.button) {
        if (want != g.button) Finger(0, false, 0, 0), g.button = 0;
    } else if (g.down[0]) {
        if (g.now >= g.tapUntil) Finger(0, false, 0, 0);
    } else if (want && want != g.last) {
        const Button* found = nullptr;
        if (want == input::kSquare && wish.hold && buttons[kSpecial].shown) found = &buttons[kSpecial];
        for (const auto& b : buttons)
            if (!found && b.shown && b.kind == Button::Hold && b.bit == want) found = &b;
        if (!found && want == input::kCross && ctx.mode == Mode::Team && buttons[kFace].shown) found = &buttons[kFace];
        if (found) {
            Finger(0, true, found->x, found->y);
            g.button = want;
        } else if (const float r = ctx.dpadR * .6f; ctx.dpad && (want & (input::kUp | input::kDown | input::kLeft | input::kRight))) {
            Finger(0, true, ctx.dpadX + (want == input::kLeft ? -r : want == input::kRight ? r : 0),
                   ctx.dpadY + (want == input::kUp ? -r : want == input::kDown ? r : 0));
            g.button = want;
        } else {
            Miss(want, ctx.mode);
        }
    }
    g.last = want;
    // The left stick: MOVE, or a finger on free screen that swipes; the cursor's finger goes to its place
    const float radius = float(h) * .09f;
    const bool left = Far(wish.pad.lx) || Far(wish.pad.ly), right = Far(wish.pad.rx) || Far(wish.pad.ry);
    float x, y;
    if (ctx.mode == Mode::Move || (ctx.mode == Mode::Grenade && ctx.specialItem == 3)) {
        if (wish.place && PlaceAt(*wish.place, w, h, &x, &y)) {
            // (a finger that would land on a button comes from the middle; it crosses what lies between)
            const float dx = x - g.x[1], dy = y - g.y[1], part = std::min(1.f, float(h) * .03f / std::max(1.f, std::hypot(dx, dy)));
            Finger(1, true, g.down[1] ? g.x[1] + dx * part : float(w) * .5f, g.down[1] ? g.y[1] + dy * part : float(h) * .45f);
        } else {
            Finger(1, false, 0, 0);
        }
    } else if (ctx.mode == Mode::Team) {
        Finger(1, false, 0, 0);
        if (left && g.now >= g.nextTap) {
            if (buttons[kBig].shown && buttons[kBig].kind == Button::MoveCommand) tap(buttons[kBig]);
            else Miss(0, ctx.mode);
        }
    } else {
        const float x0 = float(w) * .45f, y0 = float(h) * .5f;
        if (!left) Finger(1, false, 0, 0);
        else if (!g.down[1]) Finger(1, true, x0, y0);
        else Finger(1, true, x0 + Part(wish.pad.lx) * radius, y0 + Part(wish.pad.ly) * radius);
    }
    const float x0 = float(w) * .6f, y0 = float(h) * .4f;
    if (!right) Finger(2, false, 0, 0);
    else if (!g.down[2]) Finger(2, true, x0, y0);
    else Finger(2, true, x0 + Part(wish.pad.rx) * radius, y0 + Part(wish.pad.ry) * radius);
}

int Counts(uint8_t stick) {
    if (!Far(stick)) return 0;
    const float v = Part(stick);
    return int(std::copysign(1 + 8 * std::clamp((std::abs(v) - .66f) / .34f, 0.f, 1.f), v));
}

void Keys(const Wish& wish, input::KbmState& out, int w, int h) {
    const auto* hud = CHUDCmd::Get();
    const auto* state = hud->state;
    const bool team = state == &CHUDInactiveState::s_Instance, moving = state == &CHUDMoveCursorState::s_Instance;
    const bool grenade = state == &CHUDGrenadeState::s_Instance;
    const auto& bindings = kbm::PlayerBindings();
    out.hasMousePosition = true;
    if (!kbm::KeyboardPointer() && g.now % 20 < 10) ++g.mouseX;  // the first motion takes over from the pad
    const auto press = [&](int command) {
        const int key = bindings.keys[size_t(command)][0];
        if (key >= kbm::kMouseBase) out.mouseButtons |= 1u << (key - kbm::kMouseBase);
        else if (key >= 0) out.setKey(key, true);
    };
    static constexpr struct { uint16_t bit; int team, item; } arms[] = {
        {input::kUp, kbm::kSelectTL, kbm::kIndirectFire}, {input::kDown, kbm::kSelectG, kbm::kM203Grenade},
        {input::kLeft, kbm::kSelectAR, kbm::kFragGrenade}, {input::kRight, kbm::kSelectR, kbm::kSmokeGrenade}};
    const uint16_t want = wish.pad.buttons;
    if (want & input::kR1) press(kbm::kSoldierView);
    if (want & input::kL1) press(kbm::kZoom);
    // what the press is for is settled when it begins
    static int command = -1;
    const uint16_t button = want & ~(input::kR1 | input::kL1);
    if (button != g.last) {
        command = -1;
        if (button == input::kCross) command = team ? kbm::kFacing : kbm::kActionButton;
        else if (button == input::kSquare) command = wish.hold ? kbm::kFragGrenade : moving ? kbm::kCancel : kbm::kActionButton;
        else if (button == input::kCircle) command = wish.hold ? kbm::kTakeCover : kbm::kCancel;
        else if (button == input::kTriangle) command = kbm::kSwitchTeams;
        else if (button == input::kR2) command = kbm::kGps;
        else if (button == input::kL2) command = kbm::kReporting;
        if (state == &CHUDGPSState::s_Instance)
            command = button == input::kSquare ? kbm::kMovementCursor : button == input::kTriangle ? kbm::kReporting
                      : button == input::kCross ? kbm::kActionButton : command;
        for (const auto& a : arms)
            if (button == a.bit) command = grenade ? a.item : a.team;
    }
    g.last = button;
    if (command >= 0) press(command);
    const bool left = Far(wish.pad.lx) || Far(wish.pad.ly);
    if (team && left) {
        if (g.now >= g.nextTap) g.keyUntil = g.now + 4, g.nextTap = g.now + 45;
        if (g.now < g.keyUntil) press(kbm::kMovementCursor);
    }
    if (state == &CHUDGPSState::s_Instance) {  // the map: the roles' keys
        if (Far(wish.pad.rx)) press(Part(wish.pad.rx) > 0 ? kbm::kSelectR : kbm::kSelectAR);
        if (Far(wish.pad.ry)) press(Part(wish.pad.ry) > 0 ? kbm::kSelectG : kbm::kSelectTL);
        return;
    }
    float x, y;
    if (kbm::PointerState()) {
        if (wish.place && PlaceAt(*wish.place, w, h, &x, &y)) {
            const auto& p = kbm::Player();
            const float px = float(p.pointerX) * float(w) / 16384, py = float(p.pointerY) * float(h) / 16384;
            g.mouseX += int(std::clamp((x - px) * .8f, -40.f, 40.f));
            g.mouseY += int(std::clamp((y - py) * .8f, -40.f, 40.f));
        }
    } else {
        g.mouseX += Counts(wish.pad.rx) + (team ? 0 : Counts(wish.pad.lx));
        g.mouseY += Counts(wish.pad.ry) + (team ? 0 : Counts(wish.pad.ly));
    }
    out.mouseX = g.mouseX, out.mouseY = g.mouseY;
}

}  // namespace

Kind Which() {
    static const std::string kind = [] {
        const char* s = fsw::DevSwitch("FSW_DEV_HANDS");
        return std::string(s ? s : "");
    }();
    if (kind == "mixed") return g.now / 660 % 2 ? Kind::Keyboard : Kind::Touch;
    return kind == "touch" ? Kind::Touch : kind == "kbm" ? Kind::Keyboard : Kind::Pad;
}

float Slow() {
    static const float s = [] {
        const char* v = fsw::DevSwitch("FSW_DEV_SLOW");
        return v ? float(std::atof(v)) : 0.f;
    }();
    return s;
}

bool Work(const Wish& wish, input::InputFrame& frame, int w, int h, Fingers fingers) {
    gPush = fingers;
    ++g.now;
    static const char* hint = nullptr;
    if (const auto& view = ui::touch::CurrentHint(); (view.strength >= 1 ? view.hint.text : nullptr) != hint) {
        hint = view.strength >= 1 ? view.hint.text : nullptr;
        if (hint) MMI::BootLog("hint: t=%d %s", wish.tick, hint);
    }
    static Kind last = Which();
    const bool other = Which() != last;
    if (other) {  // (put down in the middle of whatever it was)
        for (int i = 0; i < 4; ++i) Finger(i, false, 0, 0);
        last = Which(), g.button = g.missing = g.last = 0, g.keyUntil = 0;
        MMI::BootLog("hands: t=%d %s", wish.tick, last == Kind::Touch ? "touch" : "keyboard and mouse");
    }
    if (Which() == Kind::Pad) frame.pad[0] = wish.pad;
    else if (Which() == Kind::Touch) Touch(wish, w, h);
    else Keys(wish, frame.kbm, w, h);
    return other && last == Kind::Keyboard;
}

}  // namespace fsw::game::hands
