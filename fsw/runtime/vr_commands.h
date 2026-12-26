#pragma once
#include <cstring>

#include "game/ai_tuning.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "game/hud_designators.h"
#include "game/hud_dpad.h"
#include "game/inven.h"
#include "game/lesson_vr.h"
#include "game/movement_cursor.h"
#include "game/physics.h"
#include "game/rifle.h"
#include "game/rules_manager.h"
#include "game/target_cursor.h"
#include "game/ui_config.h"
#include "game/vr_own_rifle.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "sound/sound_engine.h"
#include "script/script_manager.h"
#include "platform/point_input.h"
#include "platform/xr_equipment.h"
#include "platform/xr_orders.h"
#include "platform/xr_place.h"
#include "platform/xr_preferences.h"
#include "platform/xr_ray.h"
#include "platform/xr_rifle.h"
#include "platform/log.h"
#include "render/display_list.h"
#include "runtime/vr_look.h"
#include "runtime/vr_throw.h"
#include "script/player_goals.h"
#include "script/triggers.h"

namespace fsw::xr {
// From the hands to the game: what one of them points at is marked, a sign of an arm sends the team (Pointing, platform/xr_pointer.h; Signs,
// platform/xr_signs.h; Orders, platform/xr_orders.h), and the pad's buttons follow. No order, camera or cursor is touched here.
inline HandRay commandRay;

// What the hand is busy with is not the cursor's: the wrist display, the radio at the ear, the GPS at the hip; also when the hand only points
// at the display from near.
inline bool occupied(const Sample& s, const HandRay& ray) {
    const auto& h = s.hand[1];
    if (receiver.consumed || tileAt(s) >= 0) return true;
    if (wristVisible(s)) {
        const auto panel = wristFrame(s);
        const auto to = panel.Translation() - ray.from;
        const float along = Dot(to,ray.way);
        // (over its keys, or on the way to them)
        Mat4 inv;
        if (h.there() && Inverse(panel,&inv)) {
            const auto tip = TransformPoint(h.tip,inv);
            if (std::abs(tip.x) < .13f && std::abs(tip.y) < .13f && tip.z > -.03f && tip.z < .20f) return true;
        }
        if (length(to) < .12f || (along > 0 && along < .45f && length(Cross(to,ray.way)) < .09f)) return true;
    }
    // (as Controls::update reaches for them; the binoculars are the left hand's)
    const auto near = [&](Vec3 at, float r) { return length(h.grip.Translation()-at) < r; };
    Mat4 inv;
    return (Inverse(s.head,&inv) && Ear::ear(TransformPoint(h.grip.Translation(),inv)) < .19f) || near(pocket(s,seated()),.24f);
}

// The fire sector that a bounding move has opened: its end is the order
inline bool boundOpen(const game::CHUDCmd& hud) { return hud.state == &game::CHUDTeamTargetingState::s_Instance && hud.flags & 4; }
// What a lesson calls the order's button (CScriptManager::GetDigitalIndex), by the cursor that is open
inline int tapped(const game::CHUDCmd& hud) {
    using namespace game;
    if (CTargetCursor::Get()->active) return CTargetCursor::Get()->kind == 7 ? script::kActTargetFire : script::kActTargetPress;
    if (hud.state != &CHUDGrenadeState::s_Instance) return script::kActMoveCursorHold;
    if (CMovementCursor::Get()->mode == CMovementCursor::kModeTarget) return script::kActCursorAtWaypoint;
    return hud.grenade.item == 2 ? script::kActGrenade2 : script::kActGrenade1;
}

// The button that puts away what is open: Circle, or the target button where a lesson has locked that one. A grenade also goes the way it came, by the target button held.
struct WayOut { uint16_t button = 0; bool held = false; };
inline WayOut wayOut(const game::CHUDCmd& hud) {
    const auto* scripts = script::CScriptManager::Get();
    const auto free = [&](int action) { return !scripts->locksOn || !scripts->IsLocked(action); };
    if (free(script::kActButton10)) return {kCircle};
    if (free(script::kActButton11)) return {kSquare};
    if (hud.state == &game::CHUDGrenadeState::s_Instance && free(script::kActButton11Repeat)) return {kSquare,true};
    return {};
}

inline Field field(const game::CHUDCmd& hud, Vec3 place) {
    using namespace game;
    Field f;
    const auto* cursor = CMovementCursor::Get();
    const auto* target = CTargetCursor::Get();
    const bool obeys = hud.CurrTeamCanOrder();
    const auto aims = [&] {
        const Vec3 to = place - target->eye;
        const float flat = std::hypot(to.x,to.z);
        const float yaw = std::remainder(std::atan2(to.z,to.x)-target->yaw,6.2831853f);
        return std::abs(yaw) < .04f && (std::abs(std::atan2(to.y,flat)-target->pitch) < .04f || std::abs(target->pitch) > .3f);
    };
    if (hud.state == &CHUDInactiveState::s_Instance) {
        const auto* scripts = script::CScriptManager::Get();
        f.opens = obeys && !(hud.flags & 0x1010);
        f.square = scripts->locksOn && scripts->IsLocked(script::kActLeftStick) && !scripts->IsLocked(script::kActButton11);
    } else if (hud.state == &CHUDSoldierInactiveState::s_Instance && oneMan) {
        // (one man has no such cursor: who points there means his team, as with an order)
        f.leaves = f.opens = obeys && !(hud.flags & 0x1010);
    } else if (hud.state == &CHUDMoveCursorState::s_Instance) {
        f.kind = Field::Ground;
        f.accepts = obeys && cursor->IsAtValidPos();
        f.turns = f.keeps = true;
        f.turning = cursor->formOrient;
        if (const auto* team = CAIManager::Get()->GetTeamFromUI(hud.GetCurrTeam()); team && hud.GetCurrTeam() != 3) {
            const auto way = cursor->loc.pos - (team->leader ? team->leader->GetWorldPos() : Vec3{});
            f.bounds = std::sqrt(Dot(way,way)) > CAITuning::Get()->movementShortdistance;
        }
    } else if (target->active) {
        f.kind = Field::Aim;
        f.accepts = obeys;
        f.bounds = hud.state == &CHUDTeamTargetingState::s_Instance;
        // (the fire sector of a bound is the end of that order)
        f.keeps = f.bounds && !(hud.flags & 4);
        f.aimed = aims();
        if (target->kind == 7) {
            f.keeps = f.waits = true;
            const auto* inven = CInvenManager::Get()->GetTeamInven(hud.GetCurrTeam());
            f.accepts = obeys && inven && inven->GetQuantity(4);
        }
    } else if (hud.state == &CHUDGrenadeState::s_Instance) {
        if (cursor->mode == CMovementCursor::kModeTarget) {
            f.kind = Field::Ground;
            f.accepts = cursor->IsTargetPos() && cursor->IsAtValidPos();
            f.rests = true;
        } else if (hud.grenade.count > 1) {
            f.kind = Field::Throw;
            f.keeps = f.waits = true;
            const auto* inven = CInvenManager::Get()->GetTeamInven(hud.GetCurrTeam());
            f.accepts = obeys && inven && inven->GetQuantity(hud.grenade.item);
        }
    }
    const auto* scripts = script::CScriptManager::Get();
    f.stays = scripts->locksOn && scripts->IsLocked(script::kActButton10);
    const auto way = wayOut(hud);
    f.closes = way.button, f.held = way.held;
    f.locked = f.kind != Field::Closed && scripts->locksOn && scripts->IsLocked(tapped(hud));
    return f;
}

// The enemy that the hand points at, of those that the HUD shows for the team: a little over two degrees beside him will do, and
// more than three for the one that it had already.
// (`wide`: so many times as much, for one who only looks at him.)
inline bool enemyAt(const game::CHUDCmd& hud, Vec3 from, Vec3 way, const void*& held, Vec3& spot, float wide=1) {
    using namespace game;
    const auto* manager = game::CHUDDesignatorManager::Get();
    const int team = hud.GetCurrTeam() & 3;
    // (at Iron the player finds them himself)
    if (CRulesManager::CurrentDifficulty() == CRulesManager::Difficulty::iron) { held = nullptr; return false; }
    float best = 1;
    const void* found = nullptr;
    for (const auto& e : manager->Enemies()) {
        const auto& contact = e.team[team];
        if (!contact.visible || e.deathRemaining > 0) continue;
        const void* who = e.actor ? static_cast<const void*>(e.actor) : e.vehicle;
        const Vec3 body = contact.position + Vec3{0,e.vehicle ? 1.f : .1f,0};
        const Vec3 to = body - from;
        const float along = Dot(to,way);
        if (along < 3) continue;
        // (from his boots to the mark over his head)
        Vec3 beside = from + way*along - body;
        beside.y = beside.y > 0 ? std::max(0.f,beside.y-1.2f) : std::min(0.f,beside.y+.8f);
        const float off = length(beside)/along/(who == held ? .060f : .040f)/wide;
        if (off < best) best = off, found = who, spot = body;
    }
    held = found;
    return found != nullptr;
}
// One of those stands so near to this place that a frag which comes down there gets him, wherever it rolls to.
inline bool someoneBy(const game::CHUDCmd& hud, Vec3 at) {
    using namespace game;
    if (CRulesManager::CurrentDifficulty() == CRulesManager::Difficulty::iron) return false;
    const auto& enemies = CHUDDesignatorManager::Get()->Enemies();
    return std::any_of(enemies.begin(),enemies.end(),[&](const auto& e) {
        const auto& contact = e.team[hud.GetCurrTeam() & 3];
        const Vec3 him = contact.position;
        return contact.visible && e.deathRemaining <= 0 && std::hypot(him.x-at.x,him.z-at.z) < blast && std::abs(him.y-at.y) < 2.5f;
    });
}

// A man down: the cursor finds him within the game's own radius; the hand's place goes to him from a little farther.
inline void casualtyAt(float distance, Vec3& spot) {
    using namespace game;
    const auto* viewed = CHUDCmd::Get()->viewed;
    if (!viewed) return;
    float best = UIConfig::Get()->deadOrInjuredRadius + .03f*distance;
    const Vec3 at = spot;
    for (const auto* a : CAIManager::Get()->GetHumanTargetList()) {
        if (!(a->actorFlags & 2u) || !a->human || a->side != viewed->side || !a->IsDeadOrKnockedOut() || a->human->carrier) continue;
        const Vec3 body = a->GetWorldPos();
        const float off = std::hypot(body.x-at.x,body.z-at.z);
        if (std::abs(body.y-at.y) < 1.5f && off < best) best = off, spot = {body.x,at.y,body.z};
    }
}

// What a lesson waits for: a sign, and where it wants the cursor or the look
struct Asked {
    struct Place {
        Vec3 at, cursor;    // the instructor's waypoint; where the cursor stands for it
        bool only = false;  // the lesson takes no other
    };
    Sign sign = Sign::None;
    std::vector<Place> places;
    std::vector<Vec3> ways;
    std::vector<Vec3> targets;   // what has to go down
    std::optional<Vec3> sector;  // where it wants the fire sector
    bool more = false;           // with all they have
    bool shown = false;          // ... and an enemy whom one can mark is about there, or is one of them
};
// Where the cursor stands for it. Some places are tried a tick (each asks the AI for the team's formation there), and now and then the one that did.
struct Waypoint {
    Asked::Place place;
    int next = 0, good = -1;
    double looked = -1;
    void update(const script::CCursorLocatorTrigger& condition, Vec3 at, double now) {
        constexpr int all = script::CCursorLocatorTrigger::kCursorPlaces;
        if (length(at-place.at) > .01f || now < looked) *this = {}, place = {at,at}, looked = now;
        Vec3 p;
        if (next == all) {
            // (while the team is under way there is none)
            if (now-looked < (good < 0 ? 1.2 : .5)) return;
            looked = now;
            if (good >= 0 && condition.CursorPlace(good,&p)) return;
            next = 0;
        }
        for (int k = 0; k < 4 && next < all; ++k) {
            if (condition.CursorPlace(next,&p)) { place.cursor = p, good = next, next = all, looked = now; return; }
            if (++next == all) place.cursor = at, good = -1, looked = now;
        }
    }
};
// The lesson is about the bounding move now: a move alone isn't taken, or its fire sector is open
inline bool bounds() {
    const auto* scripts = script::CScriptManager::Get();
    const auto& hud = *game::CHUDCmd::Get();
    if (hud.state == &game::CHUDTeamTargetingState::s_Instance) return hud.flags & 4;
    return !scripts->IsLocked(script::kActMoveCursorRepeat) && scripts->IsLocked(script::kActButton11);
}
// An enemy whom the headset shows, about there as the lesson's camera sees it; or one of those who have to go down
inline bool enemyAbout(const std::optional<Vec3>& place, const std::vector<Vec3>& targets) {
    const auto* camera = game::GetVideoCamera();
    const int team = game::CHUDCmd::Get()->GetCurrTeam() & 3;
    for (const auto& e : game::CHUDDesignatorManager::Get()->Enemies()) {
        const auto& c = e.team[team];
        if (!c.visible || e.deathRemaining > 0) continue;
        if (!place && !targets.empty()) {
            if (std::any_of(targets.begin(),targets.end(),[&](const Vec3& p) { return length(p-c.position) < 2; })) return true;
            continue;
        }
        if (!place || !camera) return true;
        const Vec3 from = camera->local.Translation();
        if (Dot(Normalize(*place-from),Normalize(c.position-from)) > .94f) return true;
    }
    return false;
}
inline Asked lessonAsks(const std::vector<script::PlayerTask>& tasks, double now) {
    using Goal = script::PlayerGoal;
    Asked out;
    static Waypoint waypoint;
    const auto place = [&](const Goal& goal) {
        if (goal.kind == Goal::Cursor && goal.waypoint) waypoint.update(*goal.waypoint,goal.pos,now);
        for (const auto& p : out.places) if (length(p.at-goal.pos) < .01f) return;
        out.places.push_back({goal.pos,length(goal.pos-waypoint.place.at) < .01f ? waypoint.place.cursor : goal.pos,goal.kind == Goal::Cursor});
    };
    bool leads = false;
    if (script::CScriptManager::Get()->locksOn) {
        out.ways = script::LessonLooks(), out.sector = script::LessonSector(), out.targets = script::LessonTargets(), out.more = script::LessonSuppresses();
        for (const auto& goal : script::LessonPlaces()) place(goal), leads = true;
    }
    for (const auto& task : tasks)
        for (const auto& goal : task.goals) {
            if (goal.kind == Goal::Cursor || goal.kind == Goal::Stand) place(goal);
            if (goal.kind == Goal::Press && goal.number == script::kActTargetRepeat) out.more = true;
            if (out.sign != Sign::None) continue;
            if (goal.kind == Goal::Bound) out.sign = Sign::Bound;
            // (the fire sector after the movement cursor is the bounding move's)
            if (goal.kind == Goal::TargetCursor || goal.kind == Goal::Aim) out.sign = leads || bounds() ? Sign::Bound : Sign::Fire;
            if (goal.kind == Goal::Press) switch (goal.number) {
                case script::kActMoveCursorHold: out.sign = Sign::MoveOut; break;
                case script::kActMoveCursorRepeat: out.sign = Sign::Bound; break;
                case script::kActMoveCursor: out.sign = Sign::Face; break;
                case script::kActTargetPress: case script::kActTargetRepeat: case script::kActTargetFire: out.sign = Sign::Fire; break;
                case script::kActButton10: out.sign = Sign::Halt; break;
                case script::kActButton10Repeat: out.sign = Sign::Cover; break;
                default: break;
            }
        }
    if (out.sign == Sign::Fire || (out.sign == Sign::None && !out.targets.empty())) out.shown = enemyAbout(out.sector,out.targets);
    return out;
}
// The words for the first thing that he can do about it now (game/lesson_vr.h)
struct Open {
    bool place = false, foe = false, lob = false;  // what is marked: a place, an enemy whom the lesson means, where a grenade goes
    bool ground = false, aims = false;             // the cursor on the ground is there; a fire sector is
    bool throws = false, launches = false;         // a grenade waits; the launcher does
    bool leaves = true;                            // it can be put away
    bool supports = false;                         // the cursor for the support's target is there
    bool map = false, items = false;               // the GPS; the keys choose what is thrown
    bool astray = false;                           // another man than the leader was chosen at the wrist, and where that one stands something stopped the throw
};
// What it is about first is a man who is to be carried, or the support's target
inline bool firstTime(const std::vector<script::PlayerTask>& tasks) {
    using Goal = script::PlayerGoal;
    for (const auto& task : tasks)
        for (const auto& goal : task.goals)
            if (goal.kind != Goal::None && goal.kind != Goal::Wait) return goal.kind == Goal::Lift || goal.kind == Goal::Aid || goal.kind == Goal::Support;
    return false;
}
inline lesson::Prompt lessonPrompt(const std::vector<script::PlayerTask>& tasks, const Asked& asked, const Open& now) {
    using Goal = script::PlayerGoal;
    using namespace lesson;
    const auto* scripts = script::CScriptManager::Get();
    const bool hands = handsMode(), map = now.map, items = now.items;
    // (a grenade that is still chosen, and this is about something else: put away first)
    const bool away = (now.throws || now.launches) && now.leaves, before = away || (now.supports && now.leaves);
    const Prompt place = away ? Cancel : hands ? Mark : Move, send = away ? Cancel : (hands ? now.place : now.ground) ? Action : place;
    // (shown first, and the sign then, or that alone where nobody is; by controllers the sector is turned there before the trigger)
    const Prompt shoots = away ? Cancel : (hands ? now.foe || !asked.shown : now.aims) ? asked.more ? Suppress : Fire : Target;
    const auto throws = [&](int item) {
        const int chosen = game::CHUDDPad::Get()->grenadeItem;
        if (now.astray && !now.launches) return away ? Cancel : Up;
        if (item == script::kActTargetFire) return now.launches ? hands && !now.lob ? Mark : Fire : items ? Launcher : Item;
        if (!now.throws) return Item;
        if (chosen != (item == script::kActGrenade2 ? 2 : 1)) return item == script::kActGrenade2 ? Smoke : Frag;
        return hands && !now.lob ? Mark : Throw;
    };
    for (const auto& task : tasks)
        for (const auto& goal : task.goals) {
            switch (goal.kind) {
            case Goal::None: case Goal::Wait: continue;
            case Goal::Team: return goal.number == 3 ? Asset : Switch;
            case Goal::SoldierView: case Goal::TeamView: return Soldier;
            // (the game takes neither of the two while something is chosen for a throw or for the support)
            case Goal::Gps: return before ? Cancel : GPS;
            case Goal::Look: return asked.sign == Sign::Face ? Face : map ? Pan : Camera;
            case Goal::Cursor: return place;
            case Goal::Stand: case Goal::Lift: case Goal::Aid: return send;
            case Goal::GrenadeCursor: return now.astray ? Up : Item;
            case Goal::SupportCursor: return items ? Support : Item;
            case Goal::Support: return now.supports ? hands ? Mark : Action : items ? Support : Item;
            case Goal::TargetCursor:
                // (the launcher's)
                if (now.throws && !scripts->IsLocked(script::kActDPadDown)) return Launcher;
                return asked.sign == Sign::Bound ? send == Action ? Bound : send : hands ? shoots : Target;
            // (the fire sector of a bound is open and stays so until the pinch. If it has gone after all, the order begins anew)
            case Goal::Aim: return asked.sign == Sign::Bound && !now.aims ? send == Action ? Bound : send : hands && asked.sign == Sign::Bound ? Mark : hands ? shoots : Aim;
            case Goal::Bound: return now.aims ? hands ? Mark : Action : send == Action ? Bound : send;
            case Goal::Down:
                // (what he has for it: what he has chosen first)
                if (const int item = now.launches ? script::kActTargetFire : game::CHUDDPad::Get()->grenadeItem == 2 ? script::kActGrenade2 : script::kActGrenade1;
                    (now.launches || now.throws) && !scripts->IsLocked(item)) return throws(item);
                if (!scripts->IsLocked(script::kActTargetPress) || !scripts->IsLocked(script::kActButton11)) return shoots;
                for (int item : {script::kActGrenade1,script::kActTargetFire,script::kActGrenade2}) if (!scripts->IsLocked(item)) return throws(item);
                return Count;
            case Goal::Press: break;
            default: return Count;
            }
            switch (goal.number) {
            case script::kActDPadUp: return items ? Support : Up;
            case script::kActDPadDown: return items ? Launcher : Down;
            case script::kActDPadLeft: return items ? Frag : Left;
            case script::kActDPadRight: return items ? Smoke : Right;
            case script::kActButton11: return map ? Recon : hands ? shoots : Target;
            case script::kActTargetPress: return map ? Recon : shoots;
            case script::kActMoveCursorHold: return send;
            case script::kActMoveCursor: return map ? Page : Face;
            case script::kActSwitchTeam: return map ? Help : Switch;
            case script::kActSwitchTeamRepeat: return Asset;
            case script::kActButton10: return map ? Close : Cancel;
            case script::kActButton10Repeat: return Cover;
            case script::kActButton11Repeat: return Item;
            case script::kActMoveCursorRepeat: return send == Action ? Bound : send;
            case script::kActTargetRepeat: return shoots;
            case script::kActGrenade1: case script::kActGrenade2: case script::kActTargetFire: return throws(goal.number);
            case script::kActR2: return before ? Cancel : GPS;
            case script::kActL2: return before ? Cancel : Report;
            case script::kActL1: return map ? MapZoom : Zoom;
            case script::kActR1: return Soldier;
            case script::kActR3: return Face;
            case script::kActLeftStick: case script::kActLeftStickCursor: return Move;
            case script::kActRightStick: return map ? Pan : Camera;
            default: return Count;
            }
        }
    return Count;
}
// The instructor's place is meant if the hand points about there: some three degrees beside it, or two metres on the ground before it. (Far away the
// ground is so slanting that a tenth of a degree moves the line's end by a metre.) `spot`: where the line ends, if it does.
template <class Trace> std::optional<Vec3> lessonPlace(const Asked& asked, Vec3 from, Vec3 way, Vec3 eyes, float reach, const std::optional<Vec3>& spot, Trace&& trace) {
    std::optional<Vec3> found;
    float best = 1;
    for (const auto& p : asked.places) {
        const Vec3 to = p.at-from;
        const float far = std::hypot(to.x,to.z);
        if (far > reach+3) continue;
        // (a wall right before him stops the line: where the lesson takes no other place, about there is there)
        const bool wall = p.only && far > 4 && spot && std::hypot(spot->x-eyes.x,spot->z-eyes.z) < 2.5f;
        float off = std::acos(std::clamp(Dot(Normalize(to),way),-1.f,1.f))/(wall ? .17f : .056f);
        if (spot && std::abs(p.at.y-spot->y) < 1.6f) off = std::min(off,std::hypot(p.at.x-spot->x,p.at.z-spot->z)/std::min(2.2f,.9f+.07f*far));
        Vec3 hit;
        // (through a wall that hides it only the place that is the only one: from where the team stands now he may not see it at all)
        if (off >= best || (!p.only && trace(eyes,p.at+Vec3{0,.35f,0},&hit) && length(hit-p.at) > 1)) continue;
        best = off, found = p.cursor;
    }
    return found;
}
// Why the lesson doesn't take a sign now. (Where the team may go or look is seen on the way: Orders.)
inline bool notNow(Sign sign, const Asked& asked) {
    const auto* scripts = script::CScriptManager::Get();
    if (!scripts->locksOn) return false;
    switch (sign) {
    case Sign::MoveOut: case Sign::Bound: return scripts->IsLocked(script::kActLeftStick) && !(sign == Sign::Bound && boundOpen(*game::CHUDCmd::Get()));
    // (its button may be taken while the sector is open already; whether it may go out is seen then: Orders)
    case Sign::Fire: return scripts->IsLocked(script::kActButton11) && !game::CTargetCursor::Get()->active;
    case Sign::Throw: return false;
    // (a grenade is put away by it as well)
    case Sign::Halt: case Sign::CeaseFire: return scripts->IsLocked(script::kActButton10) && !(game::CHUDCmd::Get()->state == &game::CHUDGrenadeState::s_Instance && wayOut(*game::CHUDCmd::Get()).button);
    case Sign::Cover: return scripts->IsLocked(script::kActButton10Repeat);
    case Sign::Face: return scripts->IsLocked(script::kActMoveCursor) && asked.ways.empty();
    default: return false;
    }
}

// A marked man takes his mark along. It ends with him, or when the team has long lost him.
inline void track(Marks::Target& target, int team, double now) {
    if (!target.on || !target.who) return;
    for (const auto& e : game::CHUDDesignatorManager::Get()->Enemies()) {
        if ((e.actor ? static_cast<const void*>(e.actor) : e.vehicle) != target.who) continue;
        if (e.deathRemaining > 0) { target = {}; return; }
        if (const auto& c = e.team[team]; c.visible) target.at = c.position + Vec3{0,e.vehicle ? 1.f : .1f,0}, target.time = now;
        break;
    }
    if (now - target.time > 20) target = {};
}

// The point of the fire sector's line that the lesson's camera sees at the place it wants, if `shown` is about there: it measures from its camera, the sector
// begins at the soldier's eyes. (CFireSectorTargetTrigger, script/training.cpp; CTargetCursor::GetTargetPos, 50 m out)
inline std::optional<Vec3> sectorFor(Vec3 place, Vec3 shown, float near=.86f) {
    const auto* camera = game::GetVideoCamera();
    if (!camera) return {};
    const Vec3 from = camera->local.Translation(), way = Normalize(place-from), eye = game::CTargetCursor::Get()->eye;
    if (Dot(way,Normalize(shown-from)) < near) return {};
    const Vec3 to = from-eye;
    const float b = Dot(way,to), root = b*b-Dot(to,to)+50*50;
    return from+way*(std::sqrt(std::max(0.f,root))-b);
}
// A man may be marked from before, and the lesson be about others now: where it wants the fire sector, or who has to go down.
inline bool meant(const Marks::Target& target, const std::optional<Vec3>& sector) { return target.on && (!sector || sectorFor(*sector,target.at)); }
inline bool meant(const Marks::Target& target, const Asked& asked) {
    const auto* viewed = game::CHUDCmd::Get()->viewed;
    if (!target.on || !viewed || asked.sector || asked.targets.empty()) return meant(target,asked.sector);
    // The order fires at whom its cone finds from where each man stands, and at nobody beside it (THUDConfigFloat +0xdc, its width a metre out:
    // CTargetCursor::GetConeWidth). Half of it from the soldier: so the others have him in theirs too.
    const float wide = .5f*game::HUDConfig().floats[0xdc/4];
    const Vec3 eye = game::SoldierEyePos(viewed);
    return std::any_of(asked.targets.begin(),asked.targets.end(),[&](const Vec3& p) {
        return length(p-target.at) < 1.5f || Dot(Normalize(p-eye),Normalize(target.at-eye))*std::sqrt(1+wide*wide) > 1;
    });
}
// FIRE at nobody who has been marked: at the enemy that he looks at, else the way he looks (none: a lesson wants it somewhere else)
inline Marks::Target looksAt(const game::CHUDCmd& hud, const Sample& s, const Asked& asked, double now) {
    const Vec3 eyes = TransformPoint(s.head.Translation(),s.reference), look = Normalize(TransformVector(s.head.Row(2)*-1,s.reference));
    const void* who = nullptr;
    Vec3 body;
    if (enemyAt(hud,eyes,look,who,body,5)) return {true,body,who,now};
    if (asked.sector) {
        const auto place = sectorFor(*asked.sector,eyes+look*50);
        return {place.has_value(),place.value_or(Vec3{}),nullptr,now};
    }
    // (level, if he looks at his hands or into the sky)
    const float up = std::clamp(look.y,-.25f,.5f), flat = std::hypot(look.x,look.z);
    if (flat < .2f) return {};
    const Vec3 way = Normalize(Vec3{look.x/flat,up/std::sqrt(1-up*up),look.z/flat});
    return {true,eyes+way*50,nullptr,now};
}

struct Command {
    Vec3 last, spot;            // the place that the cursors were given; the one that the hand points at
    bool caught = false, shows = false;  // (its line meets the ground)
    const void* enemy = nullptr;
    std::optional<Vec3> target;  // of a lesson, for a grenade: the line is at it
    Rest rest;
    uint32_t scene = 0;         // the marks lie in it
    int given = 0;              // orders so far: the first ones are told at the hand
    float relaxed = 0;
    bool again = false, pressed = false;
    double began = 0, noted = -10;  // of the order on its way; of the last line about a sign that wasn't one
    lesson::Prompt wants = lesson::Count;  // what a lesson asked for last
    double did = -10, makes = -10;         // it has been done; a sign of it is on its way
    double finger = -10;            // a hand has pointed
    double elsewhere = -10;         // it has been "Not that way"
    double squared = -10;           // the target button was pressed for a hand that points
    int side = 1;                   // the arm that gave it
    double fired = -10;             // FIRE has been taken
    int chosen = 0;                 // what waits for a throw
    bool denied = false;            // the key at the wrist is down that a lesson has locked
    int key = -1, mode = 0, events = 0;  // for the log: the key at the wrist that is down, and what is open
    double threw = -10;
    float owes = 0;                 // so long the other team's key is pressed once the grenade has been put away; since then, and when that was tried last
    double reached = -10, putAway = -10;
    // The flight to the place that the hand shows for a throw: some forty traces, so again only for another place and every tenth of a second (men move)
    struct Thrown { Vec3 place, from; int item = 0; bool guided = false; double time = -10; Flight flight; } thrown;
    const void* astray = nullptr;   // the man, not the leader, from whose place a throw didn't get there
    const char* told = nullptr;     // why a place is none; since then
    double since = 0;
    bool goesOn = false;            // ... and the last sign was no more than its going on
    bool launched = false;          // (it was the launcher's)
    void forget() {
        for (auto& m : marks) m = {};
        orders.stop();
        signs = {};
        steer = {};
        said = {};
        holding = {};
        lesson::ownRifle.rest();
        *this = {};
    }
};
inline Command command;
// How what is open gets there: the grenade by its arc, the launcher's round
inline Flight flightTo(const game::CHUDCmd& hud, Field::Kind kind, const std::optional<Vec3>& place, bool guided, Vec3 eyes) {
    if (!hud.viewed) return {place.value_or(Vec3{})};
    return kind == Field::Throw ? flight(hud.grenade,*hud.viewed,place,guided,eyes) : flight(*game::CTargetCursor::Get(),*hud.viewed,place,guided,eyes);
}
// While there is no world to point at, or the rifle is up. What has been marked stays marked.
inline void rest() {
    pointing = {};
    pointer = Pointer();
    orders.stop();
    signs = {};
    steer = {};
    holding = {};
}

// What the team does now, for the hand that sent it
inline const char* word(Field::Kind kind, int type) {
    using namespace game;
    const bool held = pointing.step == Pointing::Step::Hold;
    if (kind == Field::Ground && CMovementCursor::Get()->mode == CMovementCursor::kModeTarget) return "SUPPORT CALLED";
    if (kind == Field::Ground) return held ? "BOUND" : type == CMovementCursor::kTypeDeadOrInjured ? "CASUALTY" : type == CMovementCursor::kTypeCasevac ? "CASEVAC" : "MOVING";
    if (kind == Field::Throw) return CHUDDPad::Get()->grenadeItem == 2 ? "SMOKE OUT" : "FRAG OUT";
    return CTargetCursor::Get()->kind == 7 ? "M203" : held ? "SUPPRESSING" : "FIRING";
}

// What he has still to learn about his own rifle, where there is the time for it: the last lesson lets him walk about, and fire
inline void aboutRifle(const std::vector<script::PlayerTask>& tasks, float dt) {
    using namespace game;
    using Goal = script::PlayerGoal;
    const auto& settings = *CSettings::Get();
    const bool drill = settings.levelCRC == CSettings::s_TrainingCRC;
    // (it wants him somewhere, or somebody down)
    bool walks = true;
    for (const auto& task : tasks) for (const auto& goal : task.goals) walks &= goal.kind == Goal::Stand || goal.kind == Goal::Down;
    lesson::OwnRifle::Now now;
    // (in the lesson he hardly ever stops pointing: the next place is wanted at once)
    now.may = walks && preferences.ownFire && (!drill || settings.missionIndex == 4) && game::rifle::enabled(drill) && CCinematicManager::Get()->IsDone();
    now.up = rifleControl.raised, now.drill = drill, now.byHand = preferences.manualReload;
    now.rounds = game::rifle::rounds(), now.at = rifleControl.magazine.at;
    lesson::ownRifle.update(now,preferences.knowsRifle,preferences.knowsReload,dt);
    rifleControl.magazine.shown = lesson::ownRifle.shows == lesson::Magazine;
}

// Called once for a live local input poll, before the recording and Input::Query. Returns the place for the cursors.
inline uint64_t commands(input::PadState& pad, const game::CHUDCmd& hud, float dt) {
    using namespace game;
    const auto& s = sample();
    const auto& hand = s.hand[1];
    auto& c = command;
    if (c.scene != stereo::anchor.scene) c.forget(), c.scene = stereo::anchor.scene;
    const int team = hud.GetCurrTeam() & 3;
    auto& mine = marks[team];
    const auto* scripts = script::CScriptManager::Get();
    const auto tasks = scripts->locksOn ? script::LessonTasks() : std::vector<script::PlayerTask>{};
    const auto asked = lessonAsks(tasks,s.time);
    Open open;
    open.place = mine.place.on && !mine.place.wrong, open.foe = meant(mine.target,asked), open.lob = mine.lob.on;
    open.ground = hud.state == &CHUDMoveCursorState::s_Instance, open.aims = CTargetCursor::Get()->active, open.launches = open.aims && CTargetCursor::Get()->kind == 7;
    open.supports = CMovementCursor::Get()->state != CMovementCursor::kStateOff && CMovementCursor::Get()->mode == CMovementCursor::kModeTarget;
    open.throws = hud.state == &CHUDGrenadeState::s_Instance && !open.supports, open.leaves = wayOut(hud).button;
    open.map = hud.state == &CHUDGPSState::s_Instance, open.items = CHUDDPad::Get()->mode != 0;
    const auto* squad = CAIManager::Get()->GetTeamFromUI(hud.GetCurrTeam());
    if (!squad || hud.viewed == squad->leader || hud.viewed != c.astray || !scripts->locksOn) c.astray = nullptr;
    open.astray = c.astray;
    const auto stopped = [&](Field::Kind kind, const char* why) {
        if (why == blocked && kind == Field::Throw && squad && hud.viewed != squad->leader) c.astray = hud.viewed;
    };
    // (his log tells what he pressed at his wrist, and what was open then: no more than that it happened)
    const auto event = [&](const char* what, const char* how) { if (++c.events <= 2000) log::print("%s %s",what,how); };
    if (wristKey != std::exchange(c.key,wristKey) && wristKey >= 0) event("wrist:",tiles[wristKey].label);
    if (const int mode = hud.state->GetSuperstate() == CHUDSoldierInactiveState::s_Instance.GetSuperstate() ? 1 : hud.state == &CHUDGrenadeState::s_Instance ? 2+std::clamp(CHUDDPad::Get()->grenadeItem,0,4) : 0; mode != c.mode) {
        static constexpr const char* names[]{"mode: the view of one man","mode: grenades","mode: frag","mode: smoke","mode: support","mode: launcher"};
        const int was = std::exchange(c.mode,mode);
        if (was && !(was > 1 && mode > 1)) event(names[was-1],was == 1 ? "off" : s.time-c.threw < 1 ? "given" : "put away");
        if (mode) event(names[mode-1],mode == 1 ? "on" : "chosen");
    }
    const auto wants = lessonPrompt(tasks,asked,open);
    // (a team that is about his order to go takes no other one until it is there: the card waits as long)
    const bool goes = (hud.teamFlags[team] & 5) && !open.aims && !open.throws && (wants == lesson::Mark || wants == lesson::Move || wants == lesson::Action || wants == lesson::Bound);
    if (wants != lesson::Count && wants != std::exchange(c.wants,wants) && !goes) c.did = -10;
    const bool did = s.time-c.did < (wants == lesson::Count ? 4 : 1.5);
    lesson::asks = {!tasks.empty(),wants,asked.sign,open.place,did || goes,did,false,{},firstTime(tasks),s.time-c.elsewhere < 6};
    aboutRifle(tasks,dt);
    const auto about = [&](Vec3 at) { lesson::asks.placed = true, lesson::asks.at = at; };
    if (!asked.ways.empty()) about(asked.ways.front());
    else if (asked.sector && (open.aims || asked.sign == Sign::Fire)) about(*asked.sector);
    else if ((open.throws || open.launches) && !asked.targets.empty()) about(asked.targets.front());
    else if (!asked.places.empty()) about(asked.places.front().at);
    else if (mine.place.on) about(mine.place.stand);
    else if (open.foe) about(mine.target.at);
    else if (wants == lesson::Target && !asked.targets.empty()) about(asked.targets.front());
    // (the lesson may keep the map open and take BACK alone)
    stowButton = scripts->IsLocked(script::kActR2) && !scripts->IsLocked(script::kActButton10) ? kCircle : kR2;
    const auto play = [](const char* name) { CSoundEngine::Get()->Play(CalcStrCRC(name),-1.0f,true); };
    const auto say = [&](Said::Kind kind, const char* text, int side) {
        said = {kind,text,side,s.time};
        if (!std::strcmp(text,"Not that way")) c.elsewhere = s.time;
    };
    // A lesson that locks the view of one man wants him back at his team, and the key at the wrist stays down until it is poked again: so the view ends there, and the
    // key does nothing until the lesson allows it.
    if (oneMan && scripts->locksOn && scripts->IsLocked(script::kActR1)) {
        oneMan = false, pad.buttons &= ~kR1, SetPressuresFromButtons(pad);
        if (hud.state->GetSuperstate() != CHUDSoldierInactiveState::s_Instance.GetSuperstate()) say(Said::Missing,"Not now",0), play("Menu::hud_deny");
    }
    // Where a lesson keeps a cursor open, and has locked both buttons that would close it, it has left a third way out: the target button held, for the grenades. At the
    // wrist that is a poke that lasts a little, and the lesson knows nothing of it. So the key is locked as a whole.
    const bool kept = (hud.state == &CHUDMoveCursorState::s_Instance || hud.state == &CHUDTeamTargetingState::s_Instance) && !wayOut(hud).button;
    if (const bool presses = kept && pad.buttons & kSquare; presses) {
        pad.buttons &= ~kSquare, SetPressuresFromButtons(pad);
        if (!std::exchange(c.denied,true)) say(Said::Missing,"Not now",0), play("Menu::hud_deny");
    } else c.denied = false;
    // With a grenade, the launcher or the support chosen the game takes no other team. Who presses the key of one means that one: what was chosen is put away first, and
    // the button pressed then, for as long as it was. (Nor does it take the map or the handset. But a hand that fetches a grenade from the belt or winds up beside the
    // head can't be told from one that takes these: they stay where they are, and the card says how to put the grenade away.)
    const bool chosen = loaded = hud.state == &CHUDGrenadeState::s_Instance;
    const auto exit = wayOut(hud);
    if (chosen && exit.button && pad.buttons & kTriangle && !(scripts->locksOn && scripts->IsLocked(script::kActSwitchTeam) && scripts->IsLocked(script::kActSwitchTeamRepeat)))
        c.owes += dt, c.reached = s.time, pad.buttons &= ~kTriangle, SetPressuresFromButtons(pad);
    if (c.owes > 0) {
        if (s.time-c.reached > 1) c.owes = 0;
        else if (!chosen) {
            if (!(pad.buttons & kTriangle)) c.owes = std::max(0.f,c.owes-dt);
            pad.buttons |= kTriangle;
        }
        // (a grenade that is being thrown is out of his hand soon)
        else if (!orders.busy() && (exit.held || s.time-c.putAway > .35)) pointing.yield(), pad.buttons |= exit.button, c.putAway = s.time;
        SetPressuresFromButtons(pad);
    }
    pointer = Pointer();
    Pointing::In in;
    in.time = s.time;
    in.bare = hand.tracked;
    // (also one that the cameras have lost: what it has chosen waits for it)
    in.marks = hand.tracked && !preferences.quickOrders;
    // (after a step into another place the hand's world is the old one for a picture)
    const bool placed = s.focused && stereo::anchor.scene && stereo::anchor.serial == render::GetDisplay().shownSerial();
    const bool there = commandRay.update(s,1,dt);
    in.seen = hand.valid && there && placed;
    in.field = field(hud,c.last);
    // (a thumb may rest on a controller's stick as long as it likes: there the trigger leaves that view)
    if (in.field.leaves && !hand.tracked && !hand.press) in.field.opens = false;
    const auto* cursor = CMovementCursor::Get();
    const auto* target = CTargetCursor::Get();
    // (in the room: a turn of the player's by the stick is none of the hand's)
    const Vec3 line = commandRay.seen ? c.rest.update(commandRay.way,there ? dt : 0,there ? commandRay.moving : 0) : commandRay.way;
    const Vec3 from = TransformPoint(commandRay.from,s.reference), way = TransformVector(line,s.reference), eyes = TransformPoint(s.head.Translation(),s.reference);
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(a.x-b.x,a.z-b.z); };
    // (the cursor's farthest place from the man, less the step that the player stands beside him)
    const float farthest = UIConfig::Get()->maxCursorDist - .3f;
    const float reach = in.field.kind == Field::Aim ? 100.f : cursor->mode == CMovementCursor::kModeTarget ? farthest + 5.f : std::max(5.f,farthest-flat(from,cursor->GetSoldierPos()));
    in.away = in.seen && occupied(s,commandRay);
    // His own rifle comes up: his hands neither point nor make signs, and what they had open closes. A grenade that was chosen waits, with its place, until it is down again.
    const bool rifle = rifleControl.ready > .4f;
    in.away |= rifle;
    if (const auto* why = std::exchange(rifleControl.magazine.says,nullptr)) say(Said::Missing,why,1-Rifle::side());
    if (rifleControl.refused) say(Said::Missing,"Not now",Rifle::side());
    if (rifleControl.raised && !orders.busy()) {
        if (in.field.kind == Field::Closed) return rest(), 0;
        if (!in.field.waits) pointing.yield(), orders.close();
    }

    // The signs of both arms: not of a hand that holds or presses something
    Signs::In arms;
    arms.tall = place.tall;
    arms.marked = mine.any(), arms.place = mine.place.on;
    arms.throws = in.field.waits;
    if (!in.field.waits) mine.lob = {};
    // (what was marked for a grenade may lie behind a wall for the launcher)
    if (const int item = !in.field.waits ? 0 : in.field.kind == Field::Aim ? 3 : hud.grenade.item; item != std::exchange(c.chosen,item) && mine.lob.on &&
        flightTo(hud,in.field.kind,mine.lob.at,false,eyes).why) mine.lob = {};
    arms.asked = asked.sign;
    arms.free[0] = !rifle && !binoculars.held && radioHand != 0 && !gpsOpen && tileAt(s) < 0 && wristNear < 0;
    arms.free[1] = !rifle && radioHand != 1 && !gpsOpen && !in.away && !hand.press && !pointing.pinching();
    for (int i : {0,1}) arms.from[i] = rifleControl.gave[i];
    // (an arm that shows a place on the ground may be as flat and as level as one that shows a direction, also while the cursor isn't there yet)
    const bool shown = pointing.engaged() && in.field.kind == Field::Ground && c.shows, wanted = !asked.places.empty() && asked.sign != Sign::Face;
    if (shown || wanted) arms.face[1] = wanted && (shown || s.time-c.finger < .5) ? 0 : 1.7f;
    // (... or an enemy, or where a grenade or the support's fire goes)
    if (in.field.kind == Field::Aim || in.field.kind == Field::Throw || in.field.rests || asked.sign == Sign::Fire) arms.face[0] = arms.face[1] = 0;
    const auto taken = signs.update(s,arms);
    constexpr const char* sides[]{"left","right"};
    if (const auto& r = signs.report; r.on && s.time - c.noted > 1) {
        c.noted = s.time;
        log::print("sign: %s arm down, %s got to %.0f %%%s%s (%.2f, wants %.2f)",sides[r.side],signNames[int(r.sign)],100*r.part,r.why ? ": " : "",r.why ? r.why : "",r.is,r.wants);
    }
    if (const auto& w = signs.show; w.miss && w.time == s.time && !notNow(w.sign,asked)) say(Said::Missing,w.miss,w.side);
    holding = {};
    if (const auto& w = signs.show; !w.miss && !w.taken && w.part > 0) {
        holding = {signNames[int(w.sign)],w.side,w.part};
        if (w.sign == asked.sign) c.makes = s.time;
    }
    lesson::asks.done |= s.time-c.makes < .4;
    const bool alone = hud.state == &CHUDSoldierInactiveState::s_Instance;
    if (taken.sign != Sign::None) {
        const char* name = taken.again ? "SUPPRESS" : signNames[int(taken.sign)];
        const char* why = nullptr;
        // (an arm that goes on after its FIRE has been obeyed asks for no more than that, where a lesson or the game has no use for SUPPRESS)
        c.goesOn = taken.again && s.time-c.fired < (c.launched ? 5 : 3);
        if (taken.sign == Sign::Cancel) {
            if (!mine.any() && !in.field.waits && !in.field.rests) why = "Nothing is marked";
            else if (in.field.waits || in.field.rests) orders.close(true);
            else orders.stop();
            if (!why) mine = {}, pointing.yield();
        } else if (notNow(taken.sign,asked)) why = "Not now";
        // (the grenade alone is put away where a lesson has locked the team's own halt)
        else if (taken.sign == Sign::Halt && in.field.stays && (in.field.waits || in.field.rests)) orders.close(true), pointing.yield();
        else if (c.goesOn && c.launched) why = "The launcher has it";  // (it takes him some seconds, and the team's fire would call him off)
        else if (in.field.waits && (taken.sign == Sign::Throw || taken.sign == Sign::Fire)) {
            // (to the mark, or where the hand has shown the arc's end)
            auto goes = mine;
            if (!goes.lob.on) {
                const bool same = taken.side && taken.sign == Sign::Fire;
                const auto shown = pointing.shown(same ? taken.since : s.time,same);
                goes.lob = {shown.on,shown.at};
                why = shown.why;
            }
            // (he may stand elsewhere by now)
            if (!why) why = flightTo(hud,in.field.kind,goes.lob.on ? std::optional(goes.lob.at) : std::nullopt,false,eyes).why;
            // (a mark that it doesn't get to is none: kept, it would stop the next throw as well, wherever he points then)
            if (why) mine.lob = {}, stopped(in.field.kind,why);
            if (!why) why = orders.begin(Sign::Throw,goes);
            if (!why) c.began = c.did = s.time, c.side = taken.side, pointing.yield();
        }
        else {
            Vec3 to = TransformVector(taken.way,s.reference);
            if (taken.sign == Sign::Face) {
                // He looks where he points, more exactly than an arm points there; and a lesson has its own place there.
                const Vec3 look = TransformVector(lookAlong(s.head),s.reference), arm = to;
                if (std::abs(turnTo(arm,look)) < .44f) to = look;
                const Vec3 eye = CCameraManager::Get()->Main()->GetWorldMatrix().Translation();
                for (const auto& p : asked.ways) {
                    const Vec3 there = Normalize(Vec3{p.x-eye.x,0,p.z-eye.z});
                    if (std::min(std::abs(turnTo(arm,there)),std::abs(turnTo(look,there))) < .61f) to = there;
                }
            }
            auto goes = mine;
            // (The fire sector of the bound is open already: this is its end. Where a hand has turned it, it stays, unless that hangs and shows the ground before him.
            // While a lesson wants it somewhere: see below)
            const bool ends = taken.sign == Sign::Bound && boundOpen(hud);
            if (ends && !asked.sector) {
                goes = {};
                if (target->pitch < -.3f) goes.target = looksAt(hud,s,asked,s.time);
            }
            if (taken.sign == Sign::Fire && !meant(goes.target,asked) && !alone) {
                // (a mark beside whom the lesson wants down gives way to an enemy that he looks at, where it leaves him nothing else to do)
                const auto look = looksAt(hud,s,asked,s.time);
                if (!meant(goes.target,asked.sector) || (look.who && scripts->IsLocked(script::kActLeftStick))) goes.target = look;
            }
            if (taken.sign == Sign::Fire && !goes.target.on && !alone && asked.sector) why = "Not that way";
            else why = orders.begin(taken.sign,goes,to,taken.again || asked.more,alone,ends);
            if (!why) c.began = c.did = s.time, c.side = taken.side, pointing.yield();
        }
        if (!why && taken.sign == Sign::Fire) c.fired = s.time, c.launched = in.field.waits;
        log::print("sign: %s arm, %s%s%s%s",sides[taken.side],name,why ? ": " : "",why ? why : "",why && c.goesOn ? ", its FIRE stands" : "");
        if (!why || !c.goesOn) {
            say(why ? Said::Missing : Said::Done,why ? why : name,taken.side);
            play(why ? "Menu::hud_deny" : "Menu::hud_select");
        }
    }
    for (int i=1;i<4;++i) track(marks[i].target,i,s.time);
    if (std::exchange(wristClear,false) && mine.any()) {
        mine = {};
        say(Said::Done,"MARK REMOVED",0);
        play("Menu::hud_select");
    }
    marked = mine.any();
    const auto merge = [&](uint16_t buttons, bool open) {
        if (open && !in.field.square) pad.ly = 0;
        else if (open && s.time-c.squared > .5) buttons |= kSquare, c.squared = s.time;
        if (buttons) pad.buttons |= buttons, SetPressuresFromButtons(pad);
    };
    // (where nobody may go, the order goes out as from a pad, and a soldier says no)
    const bool barred = in.field.kind == Field::Ground && !pointing.enemy &&
                        (cursor->type == CMovementCursor::kTypeTempNoGo || cursor->type == CMovementCursor::kTypePermNoGo);
    if (orders.busy()) {
        Orders::In o;
        o.time = s.time;
        o.field = in.field;
        o.soldier = pad.buttons & kR1 || alone || hud.state == &CHUDSoldierTargetingState::s_Instance;
        const auto& goal = orders.marks.place;
        // (the cursor keeps some metres from the camera, which has moved since: a place at the player's feet is as near as it gets)
        const float off = flat(cursor->loc.pos,goal.stand), away = flat(goal.stand,cursor->GetSoldierPos());
        o.stands = off < .35f, o.near = off < (away < 8 ? 4.f : 1.3f), o.far = away > farthest + .3f;
        const bool aims = in.field.kind == Field::Aim;
        o.locked = scripts->IsLocked(orders.sign == Sign::Face ? script::kActMoveCursor :
                                     orders.sign == Sign::Throw ? aims ? script::kActTargetFire : hud.grenade.item == 2 ? script::kActGrenade2 : script::kActGrenade1 : aims ? orders.sign == Sign::Fire && orders.again ? script::kActTargetRepeat : script::kActTargetPress :
                                     orders.sign == Sign::Bound ? script::kActMoveCursorRepeat : script::kActMoveCursorHold);
        o.looks = steer.there;
        if (auto man = orders.marks.target; man.who) if (track(man,team,s.time); man.on) orders.follow(man.at);
        if ((o.turned = aims && asked.sector)) {
            // (a man whom he has marked for something else gives way to where he looks: the lesson takes the sector of its bound nowhere but there)
            const auto& man = orders.marks.target;
            auto place = man.on ? sectorFor(*asked.sector,man.at) : std::nullopt;
            if (!man.on || (!place && orders.sign == Sign::Bound)) place = sectorFor(*asked.sector,eyes+TransformVector(s.head.Row(2)*-50,s.reference));
            if (place) o.leads = true, o.sector = *place;
        }
        const auto sign = orders.sign;
        const auto out = orders.tick(o);
        steer.on = out.look;
        steer.way = orders.way;
        if (out.team) oneMan = false, pad.buttons &= ~kR1, SetPressuresFromButtons(pad);
        merge(out.buttons,out.open);
        if (out.place) c.last = out.at;
        if (out.ordered) {
            ++c.given;
            log::print("order: %s given after %.2f s",signNames[int(sign)],s.time-c.began);
            if (static const bool told = fsw::DevSwitch("FSW_DEV_XR_BEHIND"); told && out.place) log::print("behind: given at %.2f %.2f",out.at.x,out.at.z);
            if (sign == Sign::MoveOut || sign == Sign::Bound) {
                answer = {goal.on ? goal.stand : cursor->loc.pos,!barred,s.time};
                if (!mine.target.who) mine.target = {};
            } else if ((sign == Sign::Fire || sign == Sign::Throw) && out.place) answer = {out.at,true,s.time};
            if (sign == Sign::MoveOut || sign == Sign::Bound || boundOpen(hud)) mine.place = {};
            if (sign == Sign::Throw) mine.lob = {}, c.threw = s.time, say(Said::Done,word(in.field.kind,cursor->type),c.side);
        }
        if (out.failed) {
            log::print("order: %s not given after %.2f s: %s%s",signNames[int(sign)],s.time-c.began,out.failed,c.goesOn ? ", its FIRE stands" : "");
            // (a lesson's card asks for the mark again then, not for the sign)
            if (out.wrong && mine.place.time == goal.time) mine.place.wrong = true;
            if (!c.goesOn) {
                c.did = c.fired = -10;
                say(Said::No,out.failed,c.side);
                play("Menu::hud_deny");
            }
        }
        return out.place ? input::point::pack(out.at) : 0;
    }
    steer.on = false;

    Vec3 hit;
    if (in.seen) {
        // (how far the hand is from the player's middle, wherever he looks meanwhile)
        const Vec3 wrist = (hand.tracked ? hand.joints[1] : hand.grip.Translation()) - s.head.Translation();
        in.wrist = {0,wrist.y,-std::hypot(wrist.x,wrist.z)};
        in.way = line;
        in.press = hand.press;
        in.fist = hand.tracked && hand.shape == Shape::Fist;
        in.sign = hand.tracked && signs.busy(1);
        in.finger = hand.tracked ? points(hand,signs.arm(1)) && !in.sign && in.wrist.z < -.16f : hand.pointing;
        in.clear = !hand.tracked || hand.indexOut() > .5f;
        // (the thumb lies on the stick that turns the player as well)
        if (!hand.tracked && in.field.kind == Field::Closed && (std::abs(s.sticks[2]) > .3f || std::abs(s.sticks[3]) > .3f)) in.finger = false;
        // To open a cursor: not the hand in the lap, nor a finger that only hangs down
        if (in.field.kind == Field::Closed && hand.tracked && (in.wrist.y < -.62f || commandRay.way.y < -.88f)) in.finger = false;
        if (in.finger) c.finger = s.time;
        if (hand.tracked) in.gap = length(hand.joints[5]-hand.joints[10])/std::max(.03f,length(hand.joints[7]-hand.joints[22]));
    }
    const auto trace = [](Vec3 a, Vec3 b, Vec3* at) {
        Vec3 h;
        const bool any = CPhysicsManager::TraceLine(a,b,&h,nullptr,false,false);
        if (any) *at = h;
        return any;
    };
    const bool asks = in.seen && !in.away && (in.finger || in.field.kind != Field::Closed || pointing.engaged());
    c.shows = false;
    Ground met;
    bool guided = false;  // the place is the instructor's
    bool gets = false;    // a grenade for somebody there gets him
    // (his target that the line is at already is held a little longer, as an enemy is)
    const auto held = std::exchange(c.target,std::nullopt);
    const auto wide = [&](Vec3 at) { return held && length(*held-at) < .5f ? 1.45f : 1.f; };
    // What is thrown there ends where the mark stands, or it is no place to mark and he is told why.
    const auto lands = [&] {
        in.sure = guided, in.feet = !guided && (in.field.kind == Field::Throw || way.y < -.2f) && flat(in.spot,eyes) < tooClose;
        // (a hand that hangs shows his feet too, and means nothing by it. Fingers that close to pinch point no more)
        if (in.feet) { in.why = s.time-c.finger < .5 && in.wrist.y > -.62f ? closeBy : nullptr; return; }
        auto& t = c.thrown;
        const Vec3 at = hud.viewed ? hud.viewed->GetFeetPos() : Vec3{};
        if (const int item = hud.grenade.item; length(in.spot-t.place) > .02f || length(at-t.from) > .02f || item != t.item || guided != t.guided || std::abs(s.time-t.time) > .1)
            t = {in.spot,at,item,guided,s.time,flightTo(hud,in.field.kind,in.spot,guided,eyes)};
        if ((in.why = t.flight.why)) return;
        in.spot = hit = t.flight.end;
        gets = t.flight.cut ? asked.targets.empty() && someoneBy(hud,t.flight.end) : guided;
        met.cut = t.flight.cut && !gets;
    };
    if (asks) {
        Vec3 end = from + way*reach;
        if (in.field.kind == Field::Aim) {
            trace(from,end,&end);
            // (somebody else looks there, from beside: a wall right in front of the hand is no direction for him)
            in.spot = from + way*std::max(10.f,length(end-from));
            in.found = true;
            hit = end;
            if (asked.sector) if (const auto place = sectorFor(*asked.sector,end,.985f)) guided = true, in.spot = *place;
            // (the launcher fires along the line: at a lesson's target to its middle, over what stands before its feet)
            if (float best = .06f; target->kind == 7)
                for (const auto& at : asked.targets) {
                    const Vec3 middle = at+Vec3{0,.9f,0};
                    if (const float off = std::acos(std::clamp(Dot(Normalize(middle-from),way),-1.f,1.f))/wide(at); off < best)
                        best = off, guided = true, in.spot = hit = middle, c.target = at;
                }
            if (target->kind == 7) {
                if (!guided) in.spot = end;
                lands();
            } else in.feet = way.y < -.2f && flat(hit,eyes) < 4;
        } else {
            Vec3 floor = from - Vec3{0,1.4f,0};
            trace(from,from-Vec3{0,3,0},&floor);
            // (what a finger shows for a throw may lie behind his cover)
            met = ground(from,way,floor.y,reach,trace,&eyes,in.field.kind == Field::Throw && s.time-c.finger < .5 ? tooClose : 0);
            in.found = met.found, hit = met.end;
            if (in.found) in.spot = met.spot;
            if (in.field.kind == Field::Ground && cursor->mode == CMovementCursor::kModeMove) {
                if (in.found) casualtyAt(length(in.spot-from),in.spot);
                if (const auto place = lessonPlace(asked,from,way,eyes,reach,in.found ? std::optional(in.spot) : std::nullopt,trace))
                    guided = in.found = true, in.spot = hit = *place, met.cut = met.passed = false;
            }
            // (a grenade for an enemy goes to his feet, one of a lesson to its target, which may be out of sight: where the line comes near it or the grenade would.
            // If none gets to that one's feet, it goes where he shows it.)
            if (in.field.kind == Field::Throw) {
                const auto shown = std::tuple(in,met,hit);
                Vec3 body, feet;
                bool one = enemyAt(hud,from,way,c.enemy,body);
                for (int i = 0; i < 2; ++i) {
                    if (const auto at = aimsAt(asked.targets,from,way,in.found ? std::optional(in.spot) : std::nullopt,held)) body = *at+Vec3{0,.5f,0}, one = true, c.target = at;
                    if (one && flat(body,from) < reach && trace(body,body-Vec3{0,3,0},&feet))
                        guided = in.found = true, in.spot = feet, hit = feet, met.cut = met.passed = false;
                    if (in.found && (!i || guided)) lands();
                    // (once more from where it comes down: the farthest place on the way to one far behind the target)
                    if (guided || !in.found || in.why || in.feet || asked.targets.empty()) break;
                }
                if (c.target && in.why) {
                    std::tie(in,met,hit) = shown, guided = false, c.target.reset();
                    if (in.found) lands();
                }
            }
            if ((c.shows = in.found)) {
                // A wall, a corner or a door that the cursor has caught holds it a little longer, unless the hand goes on.
                if (!guided && c.caught && commandRay.moving < .5f && flat(in.spot,c.spot) < .20f+.010f*length(in.spot-from) && std::abs(in.spot.y-c.spot.y) < 1) in.spot = c.spot;
                c.caught = cursor->state != CMovementCursor::kStateOff && cursor->type != CMovementCursor::kTypeNormal && flat(cursor->loc.pos,in.spot) < 1.f;
                c.spot = in.spot;
            } else c.caught = false;
        }
        if ((in.field.kind == Field::Ground && cursor->mode == CMovementCursor::kModeMove) || (in.field.kind == Field::Aim && target->kind != 7)) {
            Vec3 body;
            in.enemy = enemyAt(hud,from,way,c.enemy,body);
            if (in.enemy) in.target = body, in.who = c.enemy, in.found = true;
        }
        in.own = in.marks && !in.why && (in.field.waits ? mine.lob.on && flat(in.spot,mine.lob.at) < 1.f+.04f*length(in.spot-from) : in.enemy ? mine.target.on && mine.target.who == in.who
                                       : mine.place.on && in.field.kind == Field::Ground &&
                                             std::min(flat(in.spot,mine.place.at),flat(in.spot,mine.place.stand)) < .8f+.04f*length(in.spot-from));
    } else if (in.seen) c.caught = false;
    // A controller's trigger is the pinch: while the cursor is the hand's, the pad doesn't have it.
    const bool trigger = !hand.tracked && hand.press && (pointing.engaged() || pointing.pinching());
    if (trigger) pad.buttons &= ~kCross, pad.pressure[input::kPCross] = 0;
    // Another button of the player's comes first
    auto out = pointing.tick(in);
    // (development: how far behind the hand the game is. Where its line of this very picture ends, the place that goes to the cursors, and
    // where these stand after the tick before)
    if (static const bool told = fsw::DevSwitch("FSW_DEV_XR_BEHIND"); told && in.seen && in.field.kind != Field::Closed) {
        Vec3 a, b, now, end;
        HandRay::aim(s,1,a,b);
        a = TransformPoint(a,s.reference), b = TransformVector(b,s.reference);
        Vec3 floor = a - Vec3{0,1.4f,0};
        trace(a,a-Vec3{0,3,0},&floor);
        const auto line = ground(a,b,floor.y,reach,trace,&eyes);
        now = line.spot, end = line.end;
        const auto& throws = hud.grenade;
        const auto lands = throws.count > 1 ? throws.points[throws.count-1] : Vec3{};
        log::print("behind: %d %.4f %d %d %.2f  %.2f %.2f  %.2f %.2f  %.2f %.2f  %.4f %.4f  %.4f %.4f  %.2f %.2f",s.frame,s.time,int(in.field.kind),int(line.found),
                   commandRay.moving,now.x,now.z,out.at.x,out.at.z,cursor->loc.pos.x,cursor->loc.pos.z,std::atan2(b.z,b.x),std::asin(b.y),
                   target->yaw,target->pitch,lands.x,lands.z);
    }
    // The line ends where the hand points now, for there the next pinch marks.
    const auto ends = out;
    // (a grenade's arc stays where it has been marked until then, and an unmarked one where the hand has shown it)
    if (in.field.waits && !out.marked) {
        if (mine.lob.on) out.place = true, out.at = mine.lob.at;
        else if (!out.place && pointing.aimed.on && !pointing.aimed.feet) out.place = true, out.at = pointing.aimed.at;
    }
    if (out.open && in.field.leaves) oneMan = false, pad.buttons &= ~kR1, SetPressuresFromButtons(pad);
    merge(out.buttons,out.open);
    if (out.place) c.last = out.at;
    if (out.marked) {
        if (in.field.waits) mine.lob = {true,out.there};
        else if (out.enemy || in.field.kind == Field::Aim) mine.target = {true,out.there,out.who,s.time};
        else {
            auto& p = mine.place;
            p = {};
            p.on = true, p.time = s.time;
            // (the instructor's waypoint: the very place that his lesson takes. The cursor may have come to lie up to a third of a metre beside it just now, and
            // the order's would go on from there)
            const bool his = std::any_of(asked.places.begin(),asked.places.end(),[&](const Asked::Place& w) {
                return length(w.cursor-out.there) < .02f && flat(w.cursor,cursor->loc.pos) < .35f;
            });
            p.at = out.there, p.stand = his ? out.there : cursor->loc.pos;
            p.turned = out.turned, p.facing = out.facing;
            p.count = cursor->Places(p.men);
        }
        log::print("mark: team %d, %s %.0f m away",team,in.field.waits ? "for a throw" : out.enemy ? "a man" : in.field.kind == Field::Aim ? "a sector" : "a place",length(out.there-from));
    }
    if (out.removed) (in.field.waits ? (void)(mine.lob = {}) : out.enemy ? (void)(mine.target = {}) : (void)(mine.place = {}));
    if (out.marked || out.removed) {
        marked = mine.any();
        say(Said::Done,out.removed ? "MARK REMOVED" : !in.field.waits && (out.enemy || in.field.kind == Field::Aim) ? "TARGET MARKED" : "MARKED",1);
        play("Menu::hud_select");
        if (out.marked) answer = {out.enemy ? out.there : in.field.kind == Field::Aim ? hit : cursor->loc.pos,true,s.time};
    }
    if (out.refused) {
        play("Menu::hud_deny");
        const char* why = out.why ? out.why : out.feet ? closeBy : !in.field.locked || in.field.kind == Field::Ground ? nullptr : asked.sector && !in.field.waits ? "Not that way" : "Not now";
        say(Said::No,why ? why : "Not here",1);
        if (in.field.waits) stopped(in.field.kind,why);
        if (why) log::print("%s, %.0f m away: %s",in.field.waits ? "mark: none for a throw" : "pinch: not taken",length(pointing.pinned-from),why);
    }
    if (out.ordered && boundOpen(hud)) mine.place = {};  // (they go there)
    if (out.refused || out.ordered) {
        const bool yes = out.ordered && !barred;
        answer = {pointing.turning ? cursor->loc.pos : out.place ? out.at : c.spot,yes,s.time};
        if (yes) say(Said::Done,word(in.field.kind,cursor->type),1);
    }
    // "Busy" is for who tries again, not for who has just been obeyed: a new pinch, or a finger that has been away.
    c.relaxed = in.finger && in.seen ? 0 : c.relaxed + dt;
    if (out.ordered || in.field.opens) c.again = false;
    else if (in.field.kind == Field::Closed && !pointing.pinching() && ((in.press && !c.pressed) || c.relaxed > .4f)) c.again = true;
    c.pressed = in.press;
    if (fsw::DevSwitch("FSW_DEV_XR_LOG")) {
        static Pointing::State was{};
        static Field::Kind had{};
        static int seen = 0, foes = 0;
        if (++seen % 60 == 0) {
            foes = 0;
            Mat4 inv;
            Inverse(Mul(yawFrame(s.head),s.reference),&inv);
            const auto where = [&](const char* what, Vec3 at) {
                const auto p = TransformPoint(at,inv);
                log::print("point: %d %s at %.2f %.2f %.2f, %.0f degrees to the right, %.1f down, %.1f m",s.frame,what,at.x,at.y,at.z,
                           57.3*std::atan2(p.x,-p.z),57.3*std::atan2(-p.y,std::hypot(p.x,p.z)),length(p));
            };
            for (const auto& e : CHUDDesignatorManager::Get()->Enemies()) {
                const auto& c = e.team[team];
                if (c.visible && e.deathRemaining <= 0 && ++foes < 5) where("enemy",c.position);
            }
            const auto* areas = CMovementCursor::MissionAreas();
            if (areas->supportAvailable) {
                const auto box = [&](uint32_t name) {
                    if (const auto* b = scripts->GetTriggerBox(name)) where("support",b->transform.Translation());
                };
                box(areas->supportArea);
                for (const auto name : areas->targetTriggers) box(name);
            }
        }
        if (out.buttons || out.refused || out.marked || was != pointing.state || had != in.field.kind)
            log::print("point: %d state %d step %d field %d buttons %04x%s%s%s%s spot %.2f %.2f %.2f cursor %.2f %.2f %.2f ok %d enemy %d",
                       s.frame,int(pointing.state),int(pointing.step),int(in.field.kind),unsigned(out.buttons),out.ordered ? " ORDER" : "",
                       out.refused ? " REFUSED" : "",out.marked ? " MARKED" : "",pointing.turning ? " turn" : "",c.last.x,c.last.y,c.last.z,cursor->loc.pos.x,
                       cursor->loc.pos.y,cursor->loc.pos.z,int(in.field.accepts),int(pointing.enemy));
        was = pointing.state;
        had = in.field.kind;
    }
    // The first orders are told at the hand, a few words at a time; a lesson has its own.
    if (out.ordered) ++c.given;
    if (c.given < 3 && in.seen && !in.away && hand.tracked && !options.classic && in.wrist.z < -.16f && in.wrist.y > -.62f && !scripts->locksOn) {
        if (in.field.kind == Field::Closed && in.field.opens && !pointing.pinching() && !mine.any()) pointer.hint = 1;
        else if (in.field.kind != Field::Closed && in.field.accepts && !barred && pointing.state == Pointing::State::Point && !in.own) pointer.hint = 2;
        if (mine.place.on && in.marks && s.time-mine.place.time > 1.5) pointer.hint = 3;
    }
    if (pointer.hint == 1 || pointer.hint == 3) pointer.begin(TransformPoint(hand.tip,s.reference));
    if (!in.seen || in.away || !asks || in.sign) return out.place ? input::point::pack(out.at) : 0;
    // The line, and what it says
    pointer.begin(hand.tracked ? TransformPoint(hand.tip,s.reference) : from);
    if (in.enemy) hit = in.target;
    // (a hand that hangs, sinks or lies before him has no line: what it has shown for a throw stays)
    const bool hangs = in.field.waits && (pointing.lies || (in.feet && (!in.why || (pointing.stands() && !pointing.pinching()))));
    // Where no grenade gets to over what stands before him, the line ends at that.
    const char* none = in.field.waits && !hangs ? pointing.engaged() ? pointing.why : in.why : nullptr;
    const bool stops = none && met.passed;
    if (stops) hit = met.met;
    const bool over = met.passed && !in.enemy && !stops;
    if (hangs) ;
    else if (over) pointer.bend(met.over,hit);
    else pointer.segment(hit);
    if (!hangs && !stops && !in.enemy && in.found && in.field.kind != Field::Aim) pointer.segment(ends.place ? ends.at : in.spot);
    pointer.show = pointing.engaged() && ((in.found && !hangs) || ends.place);
    pointer.held = pointing.still();
    pointer.ring = pointing.ring;
    pointer.lies = in.field.kind != Field::Aim && !stops;
    pointer.ground = in.field.kind == Field::Ground;
    // (a pinch holds the place, so does an enemy)
    if (pointing.state == Pointing::State::Point && !pointing.still() && !pointing.turning && !in.enemy && in.found && !met.passed && !guided && !hangs)
        pointer.newer = follows(from,way,in.spot,in.field.kind != Field::Aim,commandRay.moving);
    pointer.target = stops ? hit : ends.place ? ends.at : in.enemy ? in.target : in.spot;
    if (out.refused && (out.why || out.feet)) answer.at = pointer.target;
    pointer.actual = in.field.kind == Field::Ground ? cursor->loc.pos : pointer.target;
    pointer.accepted = in.field.accepts && !barred && !none && !(in.field.locked && boundOpen(hud));
    pointer.mark = pointing.enemy ? Pointer::Mark::Enemy : pointer.accepted ? Pointer::Mark::Good : Pointer::Mark::Refused;
    if (none != std::exchange(c.told,none)) c.since = s.time;
    if (in.field.kind == Field::Closed) {
        const bool busy = !in.field.opens && hud.state == &CHUDInactiveState::s_Instance;
        pointer.mark = in.field.opens || (busy && !c.again) ? Pointer::Mark::Wait : Pointer::Mark::Refused;
        if (busy && c.again) pointer.label = "BUSY";
    } else if (pointing.turning) pointer.label = "FACING";
    else if (pointing.ring > 0) pointer.label = in.marks && in.field.keeps ? "REMOVE" : in.field.kind == Field::Aim || pointing.enemy ? "SUPPRESS" : "BOUND";
    // (not at each edge that the hand passes)
    else if (none) pointer.label = s.time-c.since > .25 ? none : nullptr;
    else if (met.cut && !in.enemy && !hangs && in.field.kind != Field::Aim && pointing.state == Pointing::State::Point) pointer.label = tooFar;
    // (its farthest place may lie some metres before him)
    else if (gets && !hangs && pointing.state == Pointing::State::Point) pointer.label = "TARGET";
    else if (pointing.enemy) pointer.label = in.marks && in.field.keeps ? pointer.hint ? "PINCH: MARK" : "TARGET" : pointer.hint ? "PINCH: FIRE" : "FIRE";
    return out.place ? input::point::pack(out.at) : 0;
}
}
