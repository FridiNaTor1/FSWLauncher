#include "ui/touch_ui.h"

#include <algorithm>
#include <cmath>

#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "game/hud_dpad.h"
#include "game/kbm_input.h"
#include "game/movement_cursor.h"
#include "game/pc_options.h"
#include "game/players.h"
#include "main/level.h"
#include "main/menu_text.h"
#include "render/display_list.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "script/script.h"
#include "ui/our_art.h"
#include "ui/touch_hints.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"
#include "zero/input.h"

namespace ui::touch {
namespace {
using fsw::input::PadBit;
namespace in = fsw::input;
}  // namespace

// ---- Controls

void Controls::Reset() {
    m_fingers.clear();
    m_held.fill(0);
    m_zoomLatch = m_soldierLatch = m_specialLatch = false;
    m_zoomWait = m_soldierWait = m_specialWait = 0;
    m_pulse = 0;
    m_menu.Reset();
    m_ctx = {};
    for (auto& b : m_buttons) b.shown = false;
}

// What stands on the places (platform/touch_buttons.h)
void Controls::Layout(const Context& ctx) {
    using fsw::touch::View;
    const auto places = fsw::touch::Places(ctx.outW, ctx.outH, ctx.hudLeft, ctx.hudRight,
                                           ctx.screen == Screen::Hud && ctx.mode == Mode::Gps ? View::Map
                                           : ctx.screen == Screen::Cutscene                   ? View::Cutscene
                                                                                              : View::Buttons);
    for (int i = 0; i < kSlots; ++i) {
        m_buttons[size_t(i)] = {};
        const auto [x, y, r] = places[size_t(i)];
        m_buttons[size_t(i)].x = x, m_buttons[size_t(i)].y = y, m_buttons[size_t(i)].r = r;
    }
    auto set = [&](int slot, Icon icon, Button::Kind kind, uint16_t bit, bool hold = false, bool lit = false) {
        Button& b = m_buttons[size_t(slot)];
        b.shown = true, b.icon = icon, b.kind = kind, b.bit = bit, b.holdAction = hold, b.lit = lit;
    };
    using K = Button;
    if (ctx.screen == Screen::Cutscene) {
        set(kPause, Icon::Pause, K::Hold, in::kStart);
        return;
    }
    if (ctx.screen != Screen::Hud) return;
    set(kPause, Icon::Pause, K::Hold, in::kStart);
    set(kZoom, Icon::Zoom, K::Latch, in::kL1, false, ctx.zoomed);
    switch (ctx.mode) {
    case Mode::Team:
    case Mode::Move:
    case Mode::Facing:
        if (ctx.mode == Mode::Team) set(kBig, Icon::Move, K::MoveCommand, 0);
        else set(kBig, Icon::GoBound, K::Hold, in::kCross, true, true);
        set(kAim, Icon::Aim, K::Hold, in::kSquare);
        set(kSpecial, Icon::Specials, K::Until, in::kSquare);
        set(kStop, Icon::StopCover, K::Hold, in::kCircle, true);
        set(kTeam, Icon::Team, K::Hold, in::kTriangle, true);
        if (ctx.mode == Mode::Team) set(kFace, Icon::Face, K::Hold, in::kR3);
        else set(kFace, Icon::Facing, K::Hold, in::kL3, false, ctx.mode == Mode::Facing);
        set(kSoldier, Icon::Soldier, K::Latch, in::kR1, false, ctx.soldierView);
        set(kGps, Icon::Gps, K::Hold, in::kR2);
        set(kReport, Icon::Report, K::Hold, in::kL2);
        break;
    case Mode::Aim:
        set(kBig, Icon::FireSuppress, K::Hold, in::kCross, true, true);
        set(kStop, Icon::Back, K::Hold, in::kCircle);
        set(kTeam, Icon::Team, K::Hold, in::kTriangle, true);
        break;
    case Mode::Grenade:
        // the game's D-pad picks the item (CHUDGrenadeState::HandleButton: up the support, left frag, right smoke, down
        // the grenade launcher); Cross executes it: a throw for the grenades, a shot / the call for the others
        set(kBig, ctx.specialItem == 1 || ctx.specialItem == 2 ? Icon::Throw : Icon::Fire, K::Hold, in::kCross, false,
            true);
        set(kStop, Icon::Back, K::Hold, in::kCircle);
        break;
    case Mode::Gps:
        set(kBig, Icon::Page, K::Hold, in::kCross, false, true);
        set(kAim, Icon::Recon, K::Hold, in::kSquare);
        set(kTeam, Icon::Help, K::Hold, in::kTriangle);
        set(kStop, Icon::Back, K::Hold, in::kCircle);
        set(kGps, Icon::Gps, K::Hold, in::kR2, false, true);
        m_buttons[kZoom].shown = false;
        break;
    case Mode::Soldier:
        set(kBig, Icon::Fire, K::Hold, in::kCross, false, true);
        set(kAim, Icon::Aim, K::Hold, in::kSquare);
        set(kSpecial, Icon::Specials, K::Until, in::kSquare);
        set(kTeam, Icon::Team, K::Hold, in::kTriangle, true);
        set(kSoldier, Icon::Soldier, K::Latch, in::kR1, false, true);
        set(kGps, Icon::Gps, K::Hold, in::kR2);
        set(kReport, Icon::Report, K::Hold, in::kL2);
        break;
    case Mode::SoldierAim:
        set(kBig, Icon::Fire, K::Hold, in::kCross, false, true);
        set(kStop, Icon::Back, K::Hold, in::kCircle);
        set(kSoldier, Icon::Soldier, K::Latch, in::kR1, false, true);
        break;
    }
    if (ctx.zoomed) {
        // the zoom is for looking and shooting (the game hides its D-pad, the designators and the compass in it): only
        // aiming, specials, firing / throwing and back stay; the rest needs the zoom off first
        const bool aiming = ctx.mode == Mode::Aim || ctx.mode == Mode::Grenade || ctx.mode == Mode::SoldierAim;
        for (int i = 0; i < kSlots; ++i) {
            const bool keep = i == kZoom || i == kPause || i == kAim || i == kSpecial ||
                              (i == kBig && (aiming || ctx.mode == Mode::Soldier)) || (i == kStop && aiming);
            if (!keep) m_buttons[size_t(i)].shown = false;
        }
    }
}

// A finger on free screen: in move mode the first one places the cursor; in the aiming states (and while setting the
// facing) the first one is the left stick; every other one is the right stick (the camera, the GPS map).
Controls::Role Controls::FreeRole() const {
    auto taken = [&](Role r) {
        return std::any_of(m_fingers.begin(), m_fingers.end(), [r](const Finger& f) { return f.role == r; });
    };
    switch (m_ctx.mode) {
    case Mode::Move:
        if (!taken(Role::Pointer)) return Role::Pointer;
        break;
    case Mode::Grenade:
        // (the support's place is picked with the movement cursor)
        if (m_ctx.specialItem == 3) {
            if (!taken(Role::Pointer)) return Role::Pointer;
            break;
        }
        [[fallthrough]];
    case Mode::Facing:
    case Mode::Aim:
    case Mode::SoldierAim:
        if (!taken(Role::LeftStick)) return Role::LeftStick;
        break;
    default: break;
    }
    return taken(Role::RightStick) ? Role::None : Role::RightStick;
}

uint16_t Controls::DPadBit(float x, float y) const {
    const float dx = x - m_ctx.dpadX, dy = y - m_ctx.dpadY;
    if (!m_ctx.dpad || std::hypot(dx, dy) > m_ctx.dpadR || std::hypot(dx, dy) < m_ctx.dpadR * 0.2f) return 0;
    if (std::fabs(dx) > std::fabs(dy)) return dx < 0 ? in::kLeft : in::kRight;
    return dy < 0 ? in::kUp : in::kDown;
}

Output Controls::Update(const Context& ctx, const std::vector<fsw::touch::Event>& events, float dt) {
    Output out;
    if (ctx.screen != m_ctx.screen || (ctx.screen == Screen::Hud && ctx.mode != m_ctx.mode)) {
        // a new screen or HUD state: in the HUD the sticks and the D-pad keep their fingers (a camera finger stays
        // one); a button lets go (its place may hold another one now); anything else waits for the next touch
        for (Finger& f : m_fingers)
            if (ctx.screen != Screen::Hud || ctx.screen != m_ctx.screen || f.role == Role::Pointer ||
                f.role == Role::Button)
                f.role = Role::None;
    }
    if (ctx.screen != Screen::Hud) m_zoomLatch = m_soldierLatch = m_specialLatch = false;
    m_ctx = ctx;
    Layout(ctx);
    if (ctx.screen != Screen::Menu) m_menu.Clear();
    // a button released in the same VBlank it was pressed still counts for this one (released at the next)
    uint16_t tapped = 0;
    for (const fsw::touch::Event& e : events) {
        auto it = std::find_if(m_fingers.begin(), m_fingers.end(), [&](const Finger& f) { return f.id == e.finger; });
        if (e.phase == fsw::touch::Phase::Down) {
            if (it != m_fingers.end()) m_fingers.erase(it);
            Finger f{e.finger, Role::None, -1, 0, e.x, e.y, e.x, e.y, true};
            switch (ctx.screen) {
            case Screen::Menu: {
                // one pointer: a new finger ends the last one's touch where it is (two thumbs typing overlap) and
                // becomes the pointer; the old finger is ignored from then on
                auto held = std::find_if(m_fingers.begin(), m_fingers.end(), [](const Finger& g) { return g.role == Role::Menu; });
                if (held != m_fingers.end()) {
                    m_menu.Up(held->x, held->y);
                    held->role = Role::None;
                }
                f.role = Role::Menu;
                m_menu.Down(e.x, e.y);
                break;
            }
            case Screen::Video:
                f.role = Role::Tap;
                m_pulse = 3;  // Cross for three VBlanks: the movie's skip (PlayMovie: any button after a release)
                break;
            case Screen::Hud:
            case Screen::Cutscene: {
                int best = -1;
                float bestD = 1e9f;
                for (int i = 0; i < kSlots; ++i) {
                    const Button& b = m_buttons[size_t(i)];
                    const float d = std::hypot(e.x - b.x, e.y - b.y);
                    if (b.shown && d <= b.r * 1.15f && d < bestD) best = i, bestD = d;
                }
                if (best >= 0) {
                    const Button& b = m_buttons[size_t(best)];
                    f.role = Role::Button, f.slot = best, f.bit = b.bit;
                    if (b.kind == Button::Until) m_specialLatch = true, m_specialWait = 0;
                    if (b.kind == Button::Latch) {
                        bool& latch = b.bit == in::kL1 ? m_zoomLatch : m_soldierLatch;
                        // a tap turns it off when it is on (or the game shows it on), else on
                        latch = !(latch || b.lit);
                        (b.bit == in::kL1 ? m_zoomWait : m_soldierWait) = 0;
                    }
                } else if (ctx.screen == Screen::Hud) {
                    if (const uint16_t bit = DPadBit(e.x, e.y)) f.role = Role::DPad, f.bit = bit;
                    else f.role = FreeRole();
                }
                break;
            }
            case Screen::None: break;
            }
            m_fingers.push_back(f);
            continue;
        }
        if (it == m_fingers.end()) continue;
        it->x = e.x, it->y = e.y;
        if (it->role == Role::Menu) {
            if (e.phase == fsw::touch::Phase::Up) {
                m_menu.Up(e.x, e.y);
                m_fingers.erase(it);
            } else {
                m_menu.Move(e.x, e.y);
            }
            continue;
        }
        if (e.phase != fsw::touch::Phase::Up) continue;
        if (it->role == Role::Button) {
            const Button& b = m_buttons[size_t(it->slot)];
            if (b.kind == Button::MoveCommand && b.shown) out.moveCommand = true;
            else if (b.kind == Button::Hold && it->fresh && b.shown) tapped |= it->bit;
        } else if (it->role == Role::DPad && it->fresh) {
            tapped |= it->bit;
        }
        m_fingers.erase(it);
    }
    // the toggles follow the game: one that the game did not take (a locked button, a refused soldier view) lets go
    auto settle = [&](bool& latch, float& wait, bool state) {
        wait = latch && !state ? wait + dt : 0;
        if (wait > 0.6f) latch = false, wait = 0;
    };
    settle(m_zoomLatch, m_zoomWait, ctx.zoomed);
    settle(m_soldierLatch, m_soldierWait, ctx.soldierView);
    // SPECIALS: Square held until the special-item state opens (the game's first repeat, 0.5 s), let go in the VBlank
    // it is open (a further repeat there would cancel it); refused (no grenadier, a locked button): let go at 1 s
    if (m_specialLatch) {
        m_specialWait += dt;
        if ((ctx.screen == Screen::Hud && ctx.mode == Mode::Grenade) || m_specialWait > 1.0f)
            m_specialLatch = false, m_specialWait = 0;
    }
    std::array<bool, kSlots> pressed{};
    out.buttons = tapped;
    for (const Finger& f : m_fingers) {
        switch (f.role) {
        case Role::Button: {
            const Button& b = m_buttons[size_t(f.slot)];
            if (!b.shown) break;
            pressed[size_t(f.slot)] = true;
            if (b.kind == Button::Hold) out.buttons |= b.bit;
            break;
        }
        case Role::DPad: out.buttons |= f.bit; break;
        case Role::Pointer:
            out.pointer = true, out.px = f.x, out.py = f.y;
            break;
        case Role::LeftStick:
        case Role::RightStick: {
            const auto [dx, dy] = fsw::touch::Read({f.x0, f.y0, f.x, f.y, fsw::touch::StickRadius(m_ctx.outH)});
            (f.role == Role::LeftStick ? out.lx : out.rx) = fsw::touch::StickByte(dx);
            (f.role == Role::LeftStick ? out.ly : out.ry) = fsw::touch::StickByte(dy);
            break;
        }
        default: break;
        }
    }
    // GO (and the call for support) is for the place that was seen when it was pressed: a finger that shakes or lifts meanwhile moves nothing (past a
    // corner a pixel is a house further). The order goes out when the button is let go: that VBlank too.
    const bool go = ctx.screen == Screen::Hud && (pressed[kBig] || (tapped & in::kCross));
    if (go || m_going) out.pointer = false;
    m_going = go;
    // the menus' pointer: the next queued down / move / release (one per VBlank), else the finger held where it is
    if (const auto menu = m_menu.Step(); menu.active)
        out.mouse = true, out.mouseDown = menu.down, out.mx = menu.x, out.my = menu.y;
    for (int i = 0; i < kSlots; ++i) m_held[size_t(i)] = pressed[size_t(i)] ? m_held[size_t(i)] + dt : 0;
    for (Finger& f : m_fingers) f.fresh = false;
    if (m_zoomLatch) out.buttons |= in::kL1;
    if (m_soldierLatch) out.buttons |= in::kR1;
    if (m_specialLatch) out.buttons |= in::kSquare;
    if (m_pulse > 0) {
        out.buttons |= in::kCross;
        --m_pulse;
    }
    return out;
}

std::vector<Controls::Stick> Controls::Sticks() const {
    std::vector<Stick> out;
    for (const Finger& f : m_fingers)
        if (f.role == Role::LeftStick || f.role == Role::RightStick) out.push_back({f.x0, f.y0, f.x, f.y, fsw::touch::StickRadius(m_ctx.outH)});
    return out;
}

// ---- the runtime's hooks

namespace {
Controls gControls;
bool gActive = false;
bool gMovie = false;
Output gOut;
int gOutW = 0, gOutH = 0;
}  // namespace

Controls& Get() { return gControls; }
bool Active() { return gActive; }
void SetFullScreenMovie(bool on) { gMovie = on; }

Context Gather(int outW, int outH) {
    using namespace fsw::game;
    Context c;
    c.outW = outW, c.outH = outH;
    const auto l = fsw::render::ComputeFrameLayout(outW, outH);
    float aspect = 0;
    switch (Options().hudAspect) {
    case HudAspect::Ratio4x3: aspect = 4.0f / 3; break;
    case HudAspect::Ratio16x9: aspect = 16.0f / 9; break;
    case HudAspect::Ratio16x10: aspect = 16.0f / 10; break;
    case HudAspect::Screen: aspect = 0; break;
    }
    const float half = fsw::render::kFrameWidth * 0.5f +
                       fsw::render::AnchorOffsetX(l, fsw::render::Anchor::Right, aspect);
    c.hudLeft = l.centreX - half * l.scaleX;
    c.hudRight = l.centreX + half * l.scaleX;
    if (gMovie) {
        c.screen = Screen::Video;
        return c;
    }
    if (g_IsInShell || MenuManager()->IsActive()) {
        c.screen = Screen::Menu;
        return c;
    }
    const CHUDCmd* h = CHUDCmd::Get();
    if (!h->state || !(h->flags & 1) || fsw::coop::Split()) return c;
    if ((h->flags & 0x1000) || fsw::script::CScript::BordersVisible()) {
        c.screen = Screen::Cutscene;
        return c;
    }
    c.screen = Screen::Hud;
    const CHUDCmdStateBase* s = h->state;
    if (s == &CHUDMoveCursorState::s_Instance) c.mode = CMovementCursor::Get()->formOrient ? Mode::Facing : Mode::Move;
    else if (s == &CHUDTeamTargetingState::s_Instance) c.mode = Mode::Aim;
    else if (s == &CHUDGrenadeState::s_Instance) c.mode = Mode::Grenade;
    else if (s == &CHUDGPSState::s_Instance) c.mode = Mode::Gps;
    else if (s == &CHUDSoldierTargetingState::s_Instance) c.mode = Mode::SoldierAim;
    else if (s->GetSuperstate() == 2) c.mode = Mode::Soldier;
    c.soldierView = s->GetSuperstate() == 2;
    c.zoomed = (CCameraManager::Get()->Main()->flags >> 3) & 1;
    c.specialItem = CHUDDPad::Get()->grenadeItem;
    const CHUDDPad::TouchArea& d = CHUDDPad::Get()->Touch();
    c.dpad = d.valid && !CHUDDPad::Get()->hidden;
    c.dpadX = d.x, c.dpadY = d.y, c.dpadR = d.r;
    return c;
}

void Frame(bool active, const std::vector<fsw::touch::Event>& events, fsw::input::InputFrame& frame, int winW, int winH,
           int outW, int outH, float dt) {
    if (active != gActive) gControls.Reset(), ResetHint();
    gActive = active;
    gOut = {};
    gOutW = outW, gOutH = outH;
    fsw::game::kbm::SetTouch(active);
    fsw::menutext::SetTouch(active);
    ui::kbm::SetTouchMenus(active);
    if (!active || winW <= 0 || winH <= 0 || outW <= 0 || outH <= 0) return;
    const float sx = float(outW) / float(winW), sy = float(outH) / float(winH);
    std::vector<fsw::touch::Event> scaled = events;
    for (auto& e : scaled) e.x *= sx, e.y *= sy;
    gOut = gControls.Update(Gather(outW, outH), scaled, dt);
    UpdateHint(gControls.Last(), gControls.Fingers() > 0, dt);
    in::PadState& p = frame.pad[0];
    p.connected = true;
    p.buttons |= gOut.buttons;
    if (gOut.lx >= 0) p.lx = uint8_t(gOut.lx), p.ly = uint8_t(gOut.ly);
    if (gOut.rx >= 0) p.rx = uint8_t(gOut.rx), p.ry = uint8_t(gOut.ry);
    in::SetPressuresFromButtons(p);
    if (gOut.mouse) {
        frame.kbm.mouseX = int32_t(gOut.mx / sx);
        frame.kbm.mouseY = int32_t(gOut.my / sy);
        frame.kbm.hasMousePosition = true;
        if (gOut.mouseDown) frame.kbm.mouseButtons |= 1u << 1;
        else frame.kbm.mouseButtons &= ~(1u << 1);
    }
}

void AfterMapping() {
    if (!gActive) return;
    fsw::game::kbm::TouchPointer(gOut.pointer, gOut.px, gOut.py, gOutW, gOutH, gOut.moveCommand);
}

bool IconGlyph(Icon icon, fsw::render::Material2D* m, float uv[4]) {
    const XBSurfaceRef* atlas = OurArtSurface(OurArt::TouchIcons);
    if (!atlas || atlas->width <= 0) return false;
    // (a prompt atlas' window leaves its cell's gutter out, a ninth)
    constexpr float kCell = fsw::touch::kIconCell, kEdge = kCell / 9;
    const float x = float(int(icon) % fsw::touch::kIconColumns) * kCell,
                y = float(int(icon) / fsw::touch::kIconColumns) * kCell;
    *m = atlas->material;
    uv[0] = (x + kEdge) / float(atlas->width), uv[1] = (y + kEdge) / float(atlas->height);
    uv[2] = (x + kCell - kEdge) / float(atlas->width), uv[3] = (y + kCell - kEdge) / float(atlas->height);
    return true;
}

bool PromptGlyph(std::string_view texture, fsw::render::Material2D* m, float uv[4]) {
    if (!gActive) return false;
    // a slot: the picture it has in the present state
    static constexpr struct { std::string_view texture; int slot; Icon icon; } glyphs[] = {
        {"pBUTTON_BOUNDIcon.tga", -1, Icon::GoBound},       {"pBUTTON_ACTIONIcon.tga", kBig, Icon::GoBound},
        {"pBUTTON_THIRDASSETIcon.tga", -1, Icon::Team},     {"pBUTTON_SWITCHIcon.tga", -1, Icon::Team},
        {"pBUTTON_GRENADECURSORIcon.tga", -1, Icon::Specials}, {"pBUTTON_TARGETIcon.tga", -1, Icon::Aim},
        {"pBUTTON_CANCELIcon.tga", kStop, Icon::StopCover}, {"pBUTTON_TAKECOVERIcon.tga", -1, Icon::StopCover},
        {"pBUTTON_REPORTIcon.tga", -1, Icon::Report},       {"pBUTTON_GPSIcon.tga", -1, Icon::Gps},
        {"pTRIGGER_SECONDARYIcon.tga", -1, Icon::Zoom},     {"pTRIGGER_PRIMARYIcon.tga", -1, Icon::Soldier},
        {"pANALOG_MOVEMENTIcon.tga", -1, Icon::Finger},     {"pANALOG_CAMERAIcon.tga", -1, Icon::Finger},
        {"pDPAD_UPIcon.tga", -1, Icon::Finger},             {"pDPAD_DOWNIcon.tga", -1, Icon::Finger},
        {"pDPAD_LEFTIcon.tga", -1, Icon::Finger},           {"pDPAD_RIGHTIcon.tga", -1, Icon::Finger},
        {"HUD_GPSIcon_A.tga", -1, Icon::Page},              {"HUD_GPSIcon_B.tga", -1, Icon::Back},
        {"HUD_GPSIcon_X.tga", -1, Icon::Recon},             {"HUD_GPSIcon_Y.tga", -1, Icon::Help},
    };
    const auto* g = std::find_if(std::begin(glyphs), std::end(glyphs), [&](const auto& e) { return e.texture == texture; });
    if (g == std::end(glyphs)) return false;
    Icon icon = g->icon;
    if (g->slot >= 0) {
        const Context& ctx = gControls.Last();
        const Button& b = gControls.Buttons()[size_t(g->slot)];
        if (g->slot == kBig && ctx.mode == Mode::Team) icon = Icon::Face;  // (Cross in team view)
        else if (b.shown) icon = b.icon;
    }
    return IconGlyph(icon, m, uv);
}

void Draw(fsw::render::DisplayList& list, const fsw::render::FrameLayout& l) {
    if (!gActive) return;
    const Controls& c = gControls;
    const Context& ctx = c.Last();
    if (ctx.screen != Screen::Hud && ctx.screen != Screen::Cutscene) return;
    const XBSurfaceRef* atlas = OurArtSurface(OurArt::TouchIcons);
    if (!atlas || atlas->width <= 0) return;
    // the HUD's D-pad colour (s_RINameColor), so the buttons match the guide exactly
    const uint32_t colour = fsw::game::HUDConfig().designators.colour & 0xffffffu;
    constexpr int kCell = fsw::touch::kIconCell, kCols = fsw::touch::kIconColumns;
    const auto fx = [&](float ox) { return (ox - l.centreX) / l.scaleX + fsw::render::kFrameWidth * 0.5f; };
    const auto fy = [&](float oy) { return (oy - l.centreY) / l.scaleY + fsw::render::kFrameHeight * 0.5f; };
    fsw::render::Material2D icons = atlas->material;
    icons.space = fsw::render::Space2D::Frame;
    icons.blend.enable = true;
    icons.wide = true;
    icons.anchor = fsw::render::Anchor::Centre;
    auto quad = [&](Icon icon, float x, float y, float r, uint32_t argb) {
        const int cell = int(icon);
        const float u0 = float((cell % kCols) * kCell) / float(atlas->width);
        const float v0 = float((cell / kCols) * kCell) / float(atlas->height);
        const float u1 = u0 + float(kCell) / float(atlas->width), v1 = v0 + float(kCell) / float(atlas->height);
        fsw::render::DrawQuad2D(list, icons, fx(x - r), fy(y - r), fx(x + r), fy(y + r), u0, v0, u1, v1, argb);
    };
    fsw::render::Material2D flat;
    flat.space = fsw::render::Space2D::Frame;
    flat.wide = true;
    const Locks locks = LockedControls(ctx, c.Buttons());
    for (int i = 0; i < kSlots; ++i) {
        const Button& b = c.Buttons()[size_t(i)];
        if (!b.shown) continue;
        const float held = c.Held(i);
        const bool down = held > 0;
        // the disc: dark, the colour while pressed, a little of it while its state is on
        if (locks.slots >> i & 1) {  // a script has locked it: dark, so that the ones to use stand out
            quad(Icon::Disc, b.x, b.y, b.r, 0x50000000u);
            quad(Icon::Rim, b.x, b.y, b.r, 0x48000000u | colour);
            quad(b.icon, b.x, b.y, b.r, 0x48000000u | colour);
            continue;
        }
        quad(Icon::Disc, b.x, b.y, b.r, down ? 0x90000000u | colour : b.lit ? 0x58000000u | colour : 0x78000000u);
        quad(Icon::Rim, b.x, b.y, b.r, 0xff000000u | colour);
        quad(b.icon, b.x, b.y, b.r, down ? 0xffffffffu : 0xff000000u | colour);
        if (b.holdAction && down) {
            // the hold ring: full at the game's first repeat (the hold action)
            const float f = std::min(1.0f, held / Controls::kRepeatDelay);
            const int n = std::max(1, int(48 * f));
            const float r0 = b.r * 1.06f, r1 = b.r * 1.18f;
            std::vector<Font::Vertex> v;
            for (int k = 0; k < n; ++k) {
                const float a0 = -1.5707964f + 6.2831855f * f * float(k) / float(n);
                const float a1 = -1.5707964f + 6.2831855f * f * float(k + 1) / float(n);
                const uint32_t col = 0xff000000u | (f >= 1 ? 0xffffffu : colour);
                const Font::Vertex p0{fx(b.x + r0 * std::cos(a0)), fy(b.y + r0 * std::sin(a0)), col, 0, 0};
                const Font::Vertex p1{fx(b.x + r1 * std::cos(a0)), fy(b.y + r1 * std::sin(a0)), col, 0, 0};
                const Font::Vertex p2{fx(b.x + r1 * std::cos(a1)), fy(b.y + r1 * std::sin(a1)), col, 0, 0};
                const Font::Vertex p3{fx(b.x + r0 * std::cos(a1)), fy(b.y + r0 * std::sin(a1)), col, 0, 0};
                v.insert(v.end(), {p0, p1, p2, p0, p2, p3});
            }
            fsw::render::DrawTriangles2D(list, flat, v.data(), v.size());
        }
    }
    // the floating sticks: a faint ring where the finger went down, a dot under it
    for (const Controls::Stick& s : c.Sticks()) {
        quad(Icon::Stick, s.x0, s.y0, s.r, 0x70000000u | colour);
        quad(Icon::Disc, s.x, s.y, s.r * 0.22f, 0x90000000u | colour);
    }
    DrawHint(list, l);
}

}  // namespace ui::touch
