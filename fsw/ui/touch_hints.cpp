#include "ui/touch_hints.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "dev_switch.h"
#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "game/kbm_input.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/pc_options.h"
#include "game/physics.h"
#include "game/target_cursor.h"
#include "interface/crc.h"
#include "main/level.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "mmi/system.h"
#include "render/display_list.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "script/player_goals.h"
#include "script/script_manager.h"
#include "ui/our_art.h"

namespace ui::touch {
namespace {

using fsw::scene::Dot;
using fsw::scene::Normalize;
using fsw::scene::Vec3;
using fsw::script::PlayerGoal;
using Gesture = Hint::Gesture;
namespace in = fsw::input;

Hint Tap(int slot, const char* text) { return {Gesture::Tap, slot, 0, {}, text}; }
Hint Hold(int slot, const char* text) { return {Gesture::Hold, slot, 0, {}, text}; }
Hint Arm(uint16_t arm, const char* text) { return {Gesture::Tap, -1, arm, {}, text}; }
Hint Swipe(std::optional<Vec3> to, const char* text) { return {Gesture::Swipe, -1, 0, to, text}; }

// Out of whatever is open, to the team's own view
Hint Leave(const Situation& now) {
    if (now.mode == Mode::Soldier || now.mode == Mode::SoldierAim) return Tap(kSoldier, "touch.hint.soldieroff");
    if (now.mode == Mode::Gps) return now.locked(fsw::script::kActButton10) ? Tap(kGps, "touch.hint.gps") : Tap(kStop, "touch.hint.gpsoff");
    return Tap(kStop, "touch.hint.back");
}

bool Open(const Situation& now) { return now.mode != Mode::Team && now.mode != Mode::Move && now.mode != Mode::Facing; }

// A special item: the menu, its arm, the aim, the trigger
Hint Item(const Situation& now, int item) {
    static constexpr struct { uint16_t arm; int action; const char* pick; const char* use; } items[] = {
        {},
        {in::kLeft, fsw::script::kActDPadLeft, "touch.hint.frag", "touch.hint.throw"},
        {in::kRight, fsw::script::kActDPadRight, "touch.hint.smoke", "touch.hint.throw"},
        {in::kUp, fsw::script::kActDPadUp, "touch.hint.support", "touch.hint.call"},
        {in::kDown, fsw::script::kActDPadDown, "touch.hint.launcher", "touch.hint.launch"},
    };
    if (now.mode != Mode::Grenade) return Open(now) && now.mode != Mode::Soldier ? Leave(now) : Tap(kSpecial, "touch.hint.specials");
    if (now.item != item) return Arm(items[item].arm, items[item].pick);
    if (now.target && !now.aimed) return item == 3 ? Hint{Gesture::Place, -1, 0, now.target, "touch.hint.place"} : Swipe(now.target, "touch.hint.aimitem");
    return Tap(kBig, items[item].use);
}

Hint Fire(const Situation& now, bool suppress) {
    if (now.mode == Mode::Aim || now.mode == Mode::SoldierAim) {
        if (now.target && !now.aimed) return Swipe(now.target, "touch.hint.sight");
        return suppress ? Hold(kBig, "touch.hint.suppress") : Tap(kBig, "touch.hint.fire");
    }
    if (now.mode == Mode::Grenade || now.mode == Mode::Gps) return Leave(now);
    return Tap(kAim, "touch.hint.aim");
}

Hint Send(const Vec3& to, const Situation& now) {
    if (now.underway) return {};
    if (now.mode == Mode::Facing) return Tap(kFace, "touch.hint.facingoff");
    if (now.mode == Mode::Move) {
        if (now.placed && !now.locked(fsw::script::kActMoveCursorHold)) return Tap(kBig, "touch.hint.go");
        return {Gesture::Place, -1, 0, to, "touch.hint.place"};
    }
    return Open(now) ? Leave(now) : Tap(kBig, "touch.hint.move");
}

Hint Press(int action, const Situation& now) {
    using namespace fsw::script;
    switch (action) {
    case kActDPadUp: case kActDPadDown: case kActDPadLeft: case kActDPadRight: {
        static constexpr uint16_t arms[] = {in::kUp, in::kDown, in::kLeft, in::kRight};
        static constexpr const char* items[] = {"touch.hint.support", "touch.hint.launcher", "touch.hint.frag", "touch.hint.smoke"};
        if (now.mode != Mode::Team && now.mode != Mode::Soldier && now.mode != Mode::Grenade) return Leave(now);
        return Arm(arms[action - kActDPadUp], now.mode == Mode::Grenade ? items[action - kActDPadUp] : "touch.hint.man");
    }
    case kActTargetPress: return Fire(now, false);
    case kActTargetRepeat: return Fire(now, true);
    case kActMoveCursorHold:
        return now.mode == Mode::Move ? Tap(kBig, "touch.hint.go") : Open(now) ? Leave(now) : Tap(kBig, "touch.hint.move");
    case kActMoveCursorRepeat:
        return now.mode == Mode::Move ? Hold(kBig, "touch.hint.bound") : Open(now) ? Leave(now) : Tap(kBig, "touch.hint.move");
    case kActMoveCursor:
        if (now.mode == Mode::Gps) return Tap(kBig, "touch.hint.page");
        return now.mode == Mode::Team ? Tap(kFace, "touch.hint.face") : Leave(now);
    case kActSwitchTeam: return now.mode == Mode::Grenade || now.mode == Mode::Gps ? Leave(now) : Tap(kTeam, "touch.hint.team");
    case kActSwitchTeamRepeat: return now.mode == Mode::Grenade || now.mode == Mode::Gps ? Leave(now) : Hold(kTeam, "touch.hint.third");
    case kActButton10: return now.mode == Mode::Team ? Tap(kStop, "touch.hint.stop") : Leave(now);
    case kActButton10Repeat: return now.mode == Mode::Team || now.mode == Mode::Move ? Hold(kStop, "touch.hint.cover") : Leave(now);
    case kActButton11: return now.mode == Mode::Grenade || now.mode == Mode::Gps ? Leave(now) : Tap(kAim, "touch.hint.aim");
    case kActButton11Repeat: return Open(now) && now.mode != Mode::Soldier ? Leave(now) : Tap(kSpecial, "touch.hint.specials");
    case kActGrenade1: return Item(now, 1);
    case kActGrenade2: return Item(now, 2);
    case kActTargetFire: return Item(now, 4);
    case kActCursorAtWaypoint: return Item(now, 3);
    case kActR2: return now.mode == Mode::Gps ? Leave(now) : Tap(kGps, "touch.hint.gps");
    case kActL2: return Open(now) && now.mode != Mode::Soldier ? Leave(now) : Tap(kReport, "touch.hint.report");
    case kActLeftStick: return Open(now) ? Leave(now) : now.mode == Mode::Team ? Tap(kBig, "touch.hint.move") : Hint{};
    case kActRightStick: return Swipe({}, "touch.hint.look");
    case kActR1: return Tap(kSoldier, "touch.hint.soldier");
    case kActL1: return Tap(kZoom, "touch.hint.zoom");
    default: return {};
    }
}

}  // namespace

Hint Choose(const PlayerGoal& goal, const Situation& now) {
    Hint h;
    switch (goal.kind) {
    case PlayerGoal::Press: h = Press(goal.number, now); break;
    case PlayerGoal::Team: h = Press(goal.number == 3 ? fsw::script::kActSwitchTeamRepeat : fsw::script::kActSwitchTeam, now); break;
    case PlayerGoal::Cursor:
        if (now.mode == Mode::Move) h = {Gesture::Place, -1, 0, goal.pos, "touch.hint.place"};
        else h = Send(goal.pos, now);
        break;
    case PlayerGoal::Stand: h = Send(goal.pos, now); break;
    case PlayerGoal::Down: {
        using namespace fsw::script;
        if (goal.actor && !now.locked(kActTargetPress) && !now.locked(kActButton11)) h = Fire(now, false);
        else
            for (const auto& [action, item] : {std::pair{kActGrenade1, 1}, {kActTargetFire, 4}, {kActGrenade2, 2}})
                if (!now.locked(action)) { h = Item(now, item); break; }
        break;
    }
    case PlayerGoal::Aim:
        if (now.mode == Mode::Aim || now.mode == Mode::SoldierAim) h = Swipe(goal.pos, "touch.hint.sight");
        else h = Press(fsw::script::kActButton11, now);
        break;
    case PlayerGoal::Look: h = Swipe(goal.pos, "touch.hint.look"); break;
    case PlayerGoal::SoldierView: h = Tap(kSoldier, "touch.hint.soldier"); break;
    case PlayerGoal::TeamView: h = Tap(kSoldier, "touch.hint.soldieroff"); break;
    case PlayerGoal::Gps: h = Press(fsw::script::kActR2, now); break;
    case PlayerGoal::GrenadeCursor: h = Press(fsw::script::kActButton11Repeat, now); break;
    case PlayerGoal::TargetCursor:
        if (now.mode == Mode::Grenade) h = Item(now, 4);
        else h = Press(now.mode == Mode::Move && !now.locked(fsw::script::kActMoveCursorRepeat) ? fsw::script::kActMoveCursorRepeat
                                                                                               : fsw::script::kActButton11, now);
        break;
    case PlayerGoal::Bound: h = Fire(now, false); break;
    case PlayerGoal::Support:
    case PlayerGoal::SupportCursor: h = Item(now, 3); break;
    default: break;
    }
    // The zoom leaves few buttons on the screen: off with it before anything else
    const bool aiming = now.mode == Mode::Aim || now.mode == Mode::Grenade || now.mode == Mode::SoldierAim;
    if (now.zoomed && ((h.slot >= 0 && h.slot != kZoom && h.slot != kAim && h.slot != kSpecial &&
                        !((h.slot == kBig || h.slot == kStop) && aiming)) || h.arm))
        h = Tap(kZoom, "touch.hint.zoomoff");
    return h;
}

// ---- the hint of the moment

namespace {

HintView gView;
Hint gHint;
float gRest = 0;       // the hint stays away while the player does it
int gRefused = 0;      // the last refused action seen
float gLook = 0;       // until the next look for the place
std::optional<Vec3> gWay;
bool gHidden = false;
bool gTouched = false;

float Flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z); }

// The cursor gets there (or to within a step) when a finger drags it straight to the place
bool Reaches(const fsw::game::CMovementCursor& cursor, const Vec3& place) {
    fsw::game::CMovementCursor::LocationData end;
    return cursor.MoveTo(place, &end) && Flat(end.pos, place) < .4f && cursor.IsAcceptable(end.pos, cursor.loc.pos.y);
}

// The cursor goes straight to the finger and stops at what is between: then the farthest corner of the way a man would
// walk that it reaches, or a place a little outside that corner, for the cursor is wider than a man's way
std::optional<Vec3> FirstPlace(const fsw::game::CMovementCursor& cursor, const Vec3& place, fsw::game::CAISoldier* leader) {
    std::vector<Vec3> way;
    if (Flat(cursor.loc.pos, place) < 1.5f || Reaches(cursor, place)) return {};
    if (!fsw::game::Pathfind(cursor.loc.pos, place, leader, true, &way, true)) return {};
    std::optional<Vec3> first;
    for (int i = std::min<int>(int(way.size()), 6) - 1; i >= 0; --i) {
        const Vec3& p = way[i];
        if (Flat(cursor.loc.pos, p) < .3f || Flat(p, place) < 1) continue;
        const Vec3 a = i ? way[i - 1] : cursor.loc.pos, b = i + 1 < int(way.size()) ? way[i + 1] : place;
        const float la = std::max(.01f, Flat(p, a)), lb = std::max(.01f, Flat(p, b));
        Vec3 out{(p.x - a.x) / la + (p.x - b.x) / lb, 0, (p.z - a.z) / la + (p.z - b.z) / lb};
        const float l = std::hypot(out.x, out.z);
        out = l > .05f ? out * (1 / l) : Vec3{};
        for (const float far : {0.f, .5f, 1.f, 1.5f, 2.f}) {
            const Vec3 at = p + out * far;
            if (Flat(cursor.loc.pos, at) > .7f && Reaches(cursor, at)) return at;
        }
        if (Flat(cursor.loc.pos, p) > .7f) first = p;
    }
    return first;
}

// The place to drag to, and whether the camera sees it
void LookForWay(const Hint& hint, const Context& ctx) {
    using namespace fsw::game;
    gWay = {}, gHidden = false;
    const auto* camera = GetVideoCamera();
    if (hint.gesture != Gesture::Place || !hint.place || !camera) return;
    const auto* cursor = CMovementCursor::Get();
    const auto* team = CAIManager::Get()->GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam());
    if (ctx.mode == Mode::Move && cursor->state != CMovementCursor::kStateOff && team && team->leader)
        gWay = FirstPlace(*cursor, *hint.place, team->leader);
    Vec3 hit;
    gHidden = CPhysicsManager::TraceLine(camera->local.Translation(), gWay.value_or(*hint.place) + Vec3{0, .3f, 0}, &hit, nullptr, false, false);
}

Hint Now(const Context& ctx) {
    using namespace fsw::game;
    auto* sm = fsw::script::CScriptManager::Get();
    const auto tasks = fsw::script::LessonTasks();
    if (tasks.empty()) return {};
    Situation now;
    now.mode = ctx.mode, now.zoomed = ctx.zoomed, now.item = ctx.specialItem;
    now.locked = [sm](int action) { return sm->locksOn && sm->IsLocked(action); };
    const auto* hud = CHUDCmd::Get();
    const auto* target = CTargetCursor::Get();
    const auto* cursor = CMovementCursor::Get();
    const auto* camera = GetVideoCamera();
    if (hud->viewed && camera) {
        now.target = fsw::script::LessonTarget(hud->viewed->GetWorldPos());
        if (now.target) {
            const auto eye = camera->local.Translation();
            if (target->active)
                now.aimed = Dot(Normalize(target->GetTargetPos() - eye), Normalize(*now.target - eye)) > .9985f;
            else if (hud->grenade.count > 1) now.aimed = Flat(hud->grenade.points[hud->grenade.count - 1], *now.target) < 1.5f;
            else if (ctx.mode == Mode::Grenade) now.aimed = Flat(cursor->loc.pos, *now.target) < 2;
        }
    }
    const auto move = fsw::script::LessonMove();
    if (const auto* team = CAIManager::Get()->GetTeamFromUI(hud->GetCurrTeam()))
        now.underway = std::any_of(team->soldiers.begin(), team->soldiers.end(), [](const CAISoldier* s) {
            return !s->IsDeadOrKnockedOut() && !s->IsFinished();
        });
    for (const auto& task : tasks)
        for (const auto& goal : task.goals) {
            // (the call for support: the marked area; an enemy somewhere else is no reason to leave it)
            Situation own = now;
            const auto* box = goal.kind == fsw::script::PlayerGoal::Support && cursor->supportArea ? sm->GetTriggerBox(cursor->supportArea) : nullptr;
            if (box) own.target = box->transform.Translation(), own.aimed = cursor->IsTargetPos(cursor->loc.pos);
            if (goal.kind == fsw::script::PlayerGoal::Down && ctx.mode == Mode::Grenade && ctx.specialItem == 3) continue;
            // (after an order the script's own word for "there" is an old one)
            own.placed = Flat(cursor->loc.pos, goal.pos) < 3 && (move.guided ? move.placed : Flat(cursor->loc.pos, goal.pos) < 1.5f);
            if (Hint h = Choose(goal, own); h.gesture != Gesture::None) return h;
            if (now.underway) return {};
        }
    return {};
}

}  // namespace

const HintView& CurrentHint() { return gView; }

void ResetHint() {
    gView = {};
    gHint = {};
    gRest = 0;
}

void UpdateHint(const Context& ctx, bool finger, float dt) {
    using namespace fsw;
    const auto* hud = game::CHUDCmd::Get();
    if (ctx.screen != Screen::Hud || !game::Options().touchHints || !hud->viewed || game::CCinematicManager::Get()->Cineractive()) {
        gView.strength = std::max(0.f, gView.strength - dt / .2f);
        if (gView.strength <= 0) ResetHint();
        return;
    }
    const auto* sm = script::CScriptManager::Get();
    const Hint hint = Now(ctx);
    if (!(hint == gHint)) gRest = 0, gHint = hint;
    gHint.place = hint.place;
    if ((gLook -= dt) <= 0) gLook = .2f, LookForWay(hint, ctx);
    gView.way = gWay, gView.hidden = gHidden;
    // Away while the player does it, back after a while of nothing or at a refused button
    const bool movement = hint.gesture == Gesture::Swipe || hint.gesture == Gesture::Place;
    if (finger && movement) gRest = 2.5f;
    else if (finger && !gTouched && hint.slot >= 0 && Get().Held(hint.slot) > 0) gRest = 4;
    else if (!finger) gRest = std::max(0.f, gRest - dt);
    gTouched = finger;
    if (sm->lockedTried != gRefused) gRefused = sm->lockedTried, gRest = 0;
    const bool show = gHint.gesture != Gesture::None && gRest <= 0;
    // (another one: the old one fades first)
    const bool same = gView.hint == gHint;
    if (same) gView.hint.place = gHint.place;
    gView.strength = std::clamp(gView.strength + (show && same ? dt / .25f : -dt / .15f), 0.f, 1.f);
    if (gView.strength <= 0) gView.hint = gHint, gView.time = 0;
    gView.time += dt;
}

Locks LockedControls(const Context& ctx, const std::array<Button, kSlots>& buttons) {
    using namespace fsw::script;
    Locks out;
    const auto* sm = CScriptManager::Get();
    if (!sm->locksOn || ctx.screen != Screen::Hud) return out;
    auto lock = [&](int slot, std::initializer_list<int> actions) {
        if (buttons[size_t(slot)].shown && std::all_of(actions.begin(), actions.end(), [&](int a) { return sm->IsLocked(a); }))
            out.slots |= 1u << slot;
    };
    lock(kZoom, {kActL1});
    lock(kSoldier, {kActR1});
    lock(kGps, {kActR2});
    lock(kReport, {kActL2});
    lock(kTeam, {kActSwitchTeam, kActSwitchTeamRepeat});
    lock(kAim, {kActButton11});
    lock(kSpecial, {kActButton11Repeat});
    const bool cover = ctx.mode == Mode::Team || ctx.mode == Mode::Move || ctx.mode == Mode::Facing;
    if (cover) lock(kStop, {kActButton10, kActButton10Repeat});
    else lock(kStop, {kActButton10});
    switch (ctx.mode) {
    case Mode::Team: lock(kBig, {kActLeftStick}), lock(kFace, {kActMoveCursor}); break;
    case Mode::Move: case Mode::Facing: lock(kBig, {kActMoveCursorHold, kActMoveCursorRepeat}), lock(kFace, {kActL3}); break;
    case Mode::Aim: lock(kBig, {kActTargetPress, kActTargetRepeat}); break;
    case Mode::SoldierAim: lock(kBig, {kActTargetPress}); break;
    case Mode::Gps: case Mode::Soldier: lock(kBig, {kActMoveCursor}); break;
    case Mode::Grenade:
        lock(kBig, {ctx.specialItem == 1 ? kActGrenade1 : ctx.specialItem == 2 ? kActGrenade2 : ctx.specialItem == 3 ? kActCursorAtWaypoint : kActTargetFire});
        break;
    }
    for (const auto& [action, arm] : {std::pair{kActDPadUp, in::kUp}, {kActDPadDown, in::kDown}, {kActDPadLeft, in::kLeft}, {kActDPadRight, in::kRight}})
        if (sm->IsLocked(action)) out.arms |= arm;
    return out;
}

// ---- drawing

bool PlaceText(float x, float y, float gap, float w, float h, const Area& screen, const std::vector<Area>& taken, Area* out) {
    float best = 1e18f;
    // around the point, further out step by step
    for (int ring = 0; ring < 10; ++ring) {
        const float away = gap * (1 + .6f * float(ring));
        for (int k = 0; k < 24; ++k) {
            const float a = 6.2831853f * float(k) / 24, dx = std::cos(a), dy = std::sin(a);
            // the box's nearest edge or corner at that distance
            const float cx = x + dx * (away + w / 2 * std::abs(dx)) , cy = y + dy * (away + h / 2 * std::abs(dy));
            Area b{cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
            const float nx = std::max({b.x0 - x, x - b.x1, 0.f}), ny = std::max({b.y0 - y, y - b.y1, 0.f});
            const float d = std::hypot(nx, ny);
            if (d < gap * .8f || d > best) continue;
            if (b.x0 < screen.x0 || b.y0 < screen.y0 || b.x1 > screen.x1 || b.y1 > screen.y1) continue;
            if (std::any_of(taken.begin(), taken.end(), [&](const Area& t) {
                    return b.x0 < t.x1 && b.x1 > t.x0 && b.y0 < t.y1 && b.y1 > t.y0;
                })) continue;
            best = d, *out = b;
        }
    }
    return best < 1e17f;
}

namespace {

// A line in pieces: words, and the pictures of the buttons that carry no letters
struct Piece {
    std::u16string word;
    int icon = -1;
    float w = 0;
};
constexpr struct { std::u16string_view token; Icon icon; } kPictures[] = {
    {u"FACE", Icon::Face}, {u"FACING", Icon::Facing}, {u"STOP", Icon::StopCover}, {u"BACK", Icon::Back}, {u"TEAM", Icon::Team},
    {u"ZOOM", Icon::Zoom}, {u"SOLDIER", Icon::Soldier}, {u"REPORT", Icon::Report}, {u"THROW", Icon::Throw},
    {u"FIRE", Icon::FireSuppress}, {u"PAGE", Icon::Page},
};

std::vector<Piece> Pieces(const std::u16string& text) {
    std::vector<Piece> out;
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == u' ') { ++i; continue; }
        if (text[i] == u'[') {
            const size_t end = text.find(u']', i);
            if (end == text.npos) break;
            const std::u16string_view token(text.data() + i + 1, end - i - 1);
            for (const auto& p : kPictures)
                if (p.token == token) out.push_back({{}, int(p.icon)});
            i = end + 1;
            continue;
        }
        size_t end = i;
        // (Japanese has no spaces: it may break anywhere)
        if (text[i] >= 0x3000 && text[i] < 0xac00) end = i + 1;
        else while (end < text.size() && text[end] != u' ' && text[end] != u'[' && !(text[end] >= 0x3000 && text[end] < 0xac00)) ++end;
        out.push_back({text.substr(i, end - i)});
        i = end;
    }
    return out;
}

bool Wide(const Piece& p) { return p.icon < 0 && !p.word.empty() && p.word[0] >= 0x3000 && p.word[0] < 0xac00; }

}  // namespace

void DrawHint(fsw::render::DisplayList& list, const fsw::render::FrameLayout& l) {
    using namespace fsw;
    const HintView& view = gView;
    const Hint& hint = view.hint;
    if (view.strength <= 0 || hint.gesture == Gesture::None) return;
    const Controls& c = Get();
    const Context& ctx = c.Last();
    if (ctx.screen != Screen::Hud) return;
    const XBSurfaceRef* atlas = OurArtSurface(OurArt::TouchIcons);
    if (!atlas || atlas->width <= 0) return;
    const float W = float(l.outW), H = float(l.outH), u = H / 100, s = view.strength;
    const uint32_t colour = game::HUDConfig().designators.colour & 0xffffffu, white = 0xffffffu;
    const auto a = [&](float strength, uint32_t rgb) { return uint32_t(std::clamp(strength * s, 0.f, 1.f) * 255) << 24 | rgb; };
    const auto fx = [&](float x) { return (x - l.centreX) / l.scaleX + render::kFrameWidth * .5f; };
    const auto fy = [&](float y) { return (y - l.centreY) / l.scaleY + render::kFrameHeight * .5f; };
    render::Material2D icons = atlas->material;
    icons.space = render::Space2D::Frame;
    icons.blend.enable = true, icons.wide = true, icons.anchor = render::Anchor::Centre;
    const auto picture = [&](int icon, float x, float y, float r, uint32_t argb) {
        constexpr int kCell = 160, kCols = 8;
        const float aw = float(atlas->width), ah = float(atlas->height);
        const float u0 = float(icon % kCols * kCell) / aw, v0 = float(icon / kCols * kCell) / ah;
        render::DrawQuad2D(list, icons, fx(x - r), fy(y - r), fx(x + r), fy(y + r), u0, v0, u0 + kCell / aw, v0 + kCell / ah, argb);
    };
    render::Material2D flat;
    flat.space = render::Space2D::Frame;
    flat.blend.enable = true, flat.wide = true;
    const auto shape = [&](std::initializer_list<std::array<float, 2>> fan, uint32_t argb) {
        std::vector<Font::Vertex> v;
        const auto* p = fan.begin();
        const auto vertex = [&](const std::array<float, 2>& q) { return Font::Vertex{fx(q[0]), fy(q[1]), argb, 0, 0}; };
        for (size_t i = 2; i < fan.size(); ++i) v.insert(v.end(), {vertex(p[0]), vertex(p[i - 1]), vertex(p[i])});
        render::DrawTriangles2D(list, flat, v.data(), v.size());
    };
    // A plump arrow with a dark rim, its point at (x, y), coming from the direction (dx, dy)
    const auto arrow = [&](float x, float y, float dx, float dy, float size) {
        for (const auto& [grow, argb] : {std::pair{u * .55f, a(.85f, 0x14100cu)}, std::pair{0.f, a(1, white)}}) {
            const float head = size * .55f, half = size * .42f + grow, stem = size * .16f + grow, nx = -dy, ny = dx;
            const float tip = -grow * 1.4f, back = size + grow;
            const auto at = [&](float along, float across) { return std::array<float, 2>{x + dx * along + nx * across, y + dy * along + ny * across}; };
            shape({at(tip, 0), at(head + grow, half), at(head + grow, -half)}, argb);
            shape({at(head, stem), at(back, stem), at(back, -stem), at(head, -stem)}, argb);
        }
    };
    const float beat = .5f + .5f * std::sin(view.time * 6.2831853f * .9f);  // calm: nine beats in ten seconds
    const float bob = u * 1.6f * beat;

    // What the text must not cover: the compass band, the info line, the objective's box, the subtitles, the controls
    const auto ox = [&](float x) { return l.centreX + (x - 320) * l.scaleX; };
    const auto oy = [&](float y) { return l.centreY + (y / 480 * render::kFrameHeight - render::kFrameHeight * .5f) * l.scaleY; };
    std::vector<Area> taken = {{ox(70), 0, ox(570), oy(118)}, {ox(480), 0, ox(640), oy(215)}, {ox(60), oy(375), ox(580), H},
                               {ox(500), oy(335), ox(625), oy(462)}};  // (the last: the picture of the formation and the cover)
    for (const Button& b : c.Buttons())
        if (b.shown) taken.push_back({b.x - b.r, b.y - b.r, b.x + b.r, b.y + b.r});
    if (ctx.dpad) taken.push_back({ctx.dpadX - ctx.dpadR, ctx.dpadY - ctx.dpadR, ctx.dpadX + ctx.dpadR, ctx.dpadY + ctx.dpadR});

    const char* text = hint.text;
    float x = W * .5f, y = H * .5f, r = 0;  // what the arrow points at
    // dev only: FSW_DEV_HINT_LOG=1 writes what a hint asks for and where, for a program that follows them on a real screen
    static const bool told = fsw::DevSwitch("FSW_DEV_HINT_LOG") != nullptr;
    const auto tell = [&](const char* what, float x0, float y0, float x1, float y1) {
        static float next = 0;
        if (!told || s < 1 || (view.time < next && view.time > next - .5f)) return;
        next = view.time + .4f;
        const Vec3 at = fsw::game::CMovementCursor::Get()->loc.pos, to = view.way ? *view.way : hint.place ? *hint.place : Vec3{};
        MMI::BootLog("hint at: %s %.0f %.0f %.0f %.0f %s (cursor %.1f %.1f, place %.1f %.1f)", what, double(x0), double(y0),
                     double(x1), double(y1), text, double(at.x), double(at.z), double(to.x), double(to.z));
    };
    bool pointed = true;
    if (hint.slot >= 0) {
        const Button& b = c.Buttons()[size_t(hint.slot)];
        if (!b.shown) return;
        x = b.x, y = b.y, r = b.r;
    } else if (hint.arm) {
        if (!ctx.dpad) return;
        const float reach = ctx.dpadR * .62f;
        x = ctx.dpadX + (hint.arm == in::kLeft ? -reach : hint.arm == in::kRight ? reach : 0);
        y = ctx.dpadY + (hint.arm == in::kUp ? -reach : hint.arm == in::kDown ? reach : 0);
        r = ctx.dpadR * .34f;
    }
    if (r > 0) {
        // the blink: the button lights up and a ring leaves it
        picture(int(Icon::Disc), x, y, r, a(.42f * beat, white));
        picture(int(Icon::Rim), x, y, r * 1.02f, a(.35f + .65f * beat, white));
        const float t = std::fmod(view.time * .9f, 1.f);
        picture(int(Icon::Rim), x, y, r * (1.05f + .4f * t), a((1 - t) * .8f, white));
        if (hint.slot >= 0) picture(int(c.Buttons()[size_t(hint.slot)].icon), x, y, r, a(.3f + .7f * beat, white));
        tell(hint.gesture == Gesture::Hold ? "hold" : "tap", x, y, x, y);
        if (hint.gesture == Gesture::Hold) {
            // the ring fills as it does under a held finger
            const float f = std::min(1.f, std::fmod(view.time, 2.2f) / 1.2f);
            std::vector<Font::Vertex> v;
            for (int k = 0; k < int(48 * f); ++k) {
                const auto at = [&](int i, float radius) {
                    const float q = -1.5707964f + 6.2831855f * float(i) / 48;
                    return Font::Vertex{fx(x + radius * std::cos(q)), fy(y + radius * std::sin(q)), a(1, white), 0, 0};
                };
                const float r0 = r * 1.08f, r1 = r * 1.22f;
                v.insert(v.end(), {at(k, r0), at(k, r1), at(k + 1, r1), at(k, r0), at(k + 1, r1), at(k + 1, r0)});
            }
            if (!v.empty()) render::DrawTriangles2D(list, flat, v.data(), v.size());
        }
    } else {
        // A finger movement: from the middle of the free screen to the place, or that way. The movement cursor is taken
        // along from where it is, for it jumps to a finger that lands elsewhere and the view turns after it
        float x0 = W * .5f, y0 = oy(300);
        if (const auto* camera = game::GetVideoCamera(); camera && hint.gesture == Gesture::Place && ctx.mode == Mode::Move) {
            const auto at = game::kbm::PointAt(game::CMovementCursor::Get()->loc.pos, *camera, l);
            if (at && (*at)[0] > W * .08f && (*at)[0] < W * .92f && (*at)[1] > oy(90) && (*at)[1] < H * .92f &&
                std::none_of(taken.begin() + 4, taken.end(), [&](const Area& b) {
                    const float more = (b.x1 - b.x0) * .075f + 2.5f * u;  // (a button takes a finger beside it too)
                    return (*at)[0] > b.x0 - more && (*at)[0] < b.x1 + more && (*at)[1] > b.y0 - more && (*at)[1] < b.y1 + more;
                }))
                x0 = (*at)[0], y0 = (*at)[1];
        }
        float tx = x0 + 22 * u, ty = y0, wayX = 22 * u, wayY = 0;
        bool seen = false;
        if (const auto* camera = game::GetVideoCamera(); camera && hint.place) {
            const auto at = game::kbm::PointAt(view.way.value_or(*hint.place), *camera, l);
            // (a place far to one side is under the buttons, and the view turns away under a finger that goes there)
            const float side = hint.gesture == Gesture::Place ? .2f : .06f;
            seen = at && (*at)[0] > W * side && (*at)[0] < W * (1 - side) && (*at)[1] > oy(70) && (*at)[1] < H * .92f;
            // (a finger on the wall in front of it leads the team to that wall: turn that way first)
            if (view.hidden && seen && std::abs((*at)[0] - W * .5f) > W * .15f) seen = false;
            if (hint.gesture == Gesture::Place && seen) {
                tx = (*at)[0], ty = (*at)[1];
            } else {
                // which way from what the sight, the throw or the camera is on now
                const auto* sight = game::CTargetCursor::Get();
                const auto& throwing = game::CHUDCmd::Get()->grenade;
                const auto from = sight->active        ? game::kbm::PointAt(sight->GetTargetPos(), *camera, l)
                                  : throwing.count > 1 ? game::kbm::PointAt(throwing.points[throwing.count - 1], *camera, l)
                                                       : std::nullopt;
                if (at) wayX = (*at)[0] - (from ? (*from)[0] : W * .5f), wayY = (*at)[1] - (from ? (*from)[1] : H * .5f);
                else wayX = std::copysign(W, Dot(view.way.value_or(*hint.place) - camera->local.Translation(), camera->local.Row(2)));
                // (at the end of the finger's way it is there: a short way for a little)
                const float way = std::max(1.f, std::hypot(wayX, wayY)), length = std::clamp(way * .5f, 9 * u, 22 * u);
                if (hint.gesture == Gesture::Place) tx = x0 + std::copysign(22 * u, wayX);
                else tx = x0 + wayX / way * length, ty = y0 + wayY / way * length;
                if (hint.gesture == Gesture::Place) pointed = false;
            }
        }
        // the finger's way: it lands, moves, lifts
        const float t = std::fmod(view.time, 2.0f) / 2.0f, go = std::clamp((t - .15f) / .55f, 0.f, 1.f);
        const float ease = go * go * (3 - 2 * go), shown = std::min(1.f, std::min(t / .1f, (1 - t) / .15f));
        const float mx = x0 + (tx - x0) * ease, my = y0 + (ty - y0) * ease;
        constexpr int kDots = 9;
        for (int k = 0; k <= kDots; ++k) {
            const float q = float(k) / kDots;
            picture(int(Icon::Disc), x0 + (tx - x0) * q, y0 + (ty - y0) * q, u * .7f, a(q <= ease ? .9f : .4f, white));
        }
        picture(int(Icon::Stick), mx, my, u * 5.5f, a(.9f * shown, white));
        picture(int(Icon::Finger), mx + u * 2.2f, my + u * 5.2f, u * 7.5f, a(shown, white));
        if (hint.gesture == Gesture::Place && hint.place && !seen) text = "touch.hint.edge";
        else if (hint.gesture == Gesture::Place && view.way) text = "touch.hint.way";
        // (under a button of ours: a finger that lands there presses that, one that comes from the free screen does not)
        else if (hint.gesture == Gesture::Place && std::any_of(taken.begin() + 4, taken.end(), [&](const Area& b) {
                     return tx > b.x0 && tx < b.x1 && ty > b.y0 && ty < b.y1;
                 }))
            text = "touch.hint.drag";
        if (hint.gesture == Gesture::Place && seen) tell("place", x0, y0, tx, ty);
        else tell(hint.gesture == Gesture::Place ? "edge" : "swipe", x0, y0, x0 + wayX, y0 + wayY);
        if (hint.gesture == Gesture::Place && seen) x = tx, y = ty, r = u * 1.5f;
        else x = (x0 + tx) / 2, y = (y0 + ty) / 2, r = u * 5, pointed = false;
        taken.push_back({std::min(x0, tx) - 5 * u, std::min(y0, ty) - 4 * u, std::max(x0, tx) + 9 * u, std::max(y0, ty) + 11 * u});
    }

    // the line of text, wrapped
    const auto font = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
    const char16_t* line = text ? menutext::Find(CalcStrCRC(text)) : nullptr;
    if (!font.font || !font.surface || !line) return;
    auto pieces = Pieces(line);
    const float scale = 3.7f * u / float(std::max<int>(1, font.font->headerByte(5))), step = 4.9f * u, space = 1.3f * u, side = 6 * u;
    for (Piece& p : pieces)
        p.w = p.icon >= 0 ? side : float(font.font->Width(reinterpret_cast<const uint16_t*>(p.word.c_str()), int(p.word.size()))) * scale;
    const float limit = std::min(52 * u, W * .4f);
    struct Placed { const Piece* p; float x; int row; };
    std::vector<Placed> placed;
    std::vector<float> widths{0};
    for (const Piece& p : pieces) {
        const float before = widths.back() > 0 && !(Wide(p) && !placed.empty() && Wide(*placed.back().p)) ? space : 0;
        if (widths.back() > 0 && widths.back() + before + p.w > limit) widths.push_back(0);
        const float at = widths.back() > 0 ? widths.back() + before : 0;
        placed.push_back({&p, at, int(widths.size()) - 1});
        widths.back() = at + p.w;
    }
    const float w = *std::max_element(widths.begin(), widths.end()) + 4 * u, h = step * float(widths.size()) + 3 * u;
    Area box;
    const float gap = pointed ? r + 11 * u : r;
    if (!PlaceText(x, y, gap, w, h, {2 * u, 2 * u, W - 2 * u, H - 2 * u}, taken, &box)) return;
    if (pointed) {
        // from the text's side
        float dx = std::clamp(x, box.x0, box.x1) - x, dy = std::clamp(y, box.y0, box.y1) - y;
        const float n = std::max(1e-3f, std::hypot(dx, dy));
        dx /= n, dy /= n;
        arrow(x + dx * (r + u * 1.2f + bob), y + dy * (r + u * 1.2f + bob), dx, dy, 7.5f * u);
    }
    shape({{box.x0, box.y0}, {box.x1, box.y0}, {box.x1, box.y1}, {box.x0, box.y1}}, a(.62f, 0x000000u));
    for (float edge : {box.y0, box.y1 - u * .3f})
        shape({{box.x0, edge}, {box.x1, edge}, {box.x1, edge + u * .3f}, {box.x0, edge + u * .3f}}, a(1, colour));
    render::Material2D letters = font.surface->material;
    letters.space = render::Space2D::Frame;
    letters.blend.enable = true, letters.wide = true, letters.anchor = render::Anchor::Centre;
    for (const Placed& q : placed) {
        const float px = (box.x0 + box.x1 - widths[size_t(q.row)]) / 2 + q.x, py = box.y0 + 1.5f * u + step * (float(q.row) + .5f);
        if (q.p->icon >= 0) {
            picture(q.p->icon, px + side / 2, py, side * .62f, a(1, colour));
            continue;
        }
        std::vector<Font::Vertex> v;
        font.font->Draw(v, 0, 0, reinterpret_cast<const uint16_t*>(q.p->word.c_str()), unsigned(q.p->word.size()), a(1, white));
        for (auto& p : v) p.x = fx(px + p.x * scale), p.y = fy(py - 1.85f * u + p.y * scale);
        render::DrawTriangles2D(list, letters, v.data(), v.size());
    }
}

}  // namespace ui::touch
