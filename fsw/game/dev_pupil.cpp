#include "game/dev_pupil.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_dpad.h"
#include "game/hud_widgets.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/target_cursor.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/cycle.h"
#include "mmi/system.h"
#include "script/player_goals.h"
#include "script/script_manager.h"

namespace fsw::game {
namespace {

using namespace script;

float Flat(const scene::Vec3& a, const scene::Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z); }

float Wrap(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

uint8_t Axis(float v) { return uint8_t(std::clamp(std::lround(128 + v * 127), 0l, 255l)); }

// A speed on the stick: out of the dead zone as long as there is something left to go
float Pace(float left, float full, float least = .66f) {
    if (std::abs(left) < 1e-4f) return 0;
    return std::copysign(std::clamp(std::abs(left) / full, 0.f, 1.f) * (1 - least) + least, left);
}

CAITeam* Commanded() { return CAIManager::Get()->GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam()); }

bool Moving(const CAITeam* team) {
    return team && std::any_of(team->soldiers.begin(), team->soldiers.end(), [](const CAISoldier* s) {
        return !s->IsDeadOrKnockedOut() && !s->IsFinished();
    });
}

}  // namespace

DevPupil* DevPupil::s_present = nullptr;

void DevPupil::Press(uint16_t button, float hold, float pause) {
    m_button = button;
    m_long = hold > .5f;
    m_holdUntil = m_tick + Ticks(hold);
    m_pauseUntil = m_holdUntil + Ticks(pause + hands::Slow());
}

void DevPupil::Stick(bool left, float x, float y) {
    (left ? m_pad.lx : m_pad.rx) = Axis(x);
    (left ? m_pad.ly : m_pad.ry) = Axis(-y);
}

std::vector<DevPupil::Task> DevPupil::Tasks() const {
    auto tasks = LessonTasks();
    // (the view of a soldier ends when its button is let go)
    for (auto& task : tasks) std::erase_if(task.goals, [](const Goal& g) { return g.kind == Goal::TeamView; });
    std::erase_if(tasks, [](const Task& t) { return t.goals.empty(); });
    return tasks;
}

// The camera towards the place with the right stick
bool DevPupil::Turn(const scene::Vec3& to, float cosine) {
    const auto* camera = GetVideoCamera();
    if (!camera) return false;
    const auto& m = camera->local;
    const auto d = scene::Normalize(to - m.Translation()), f = scene::Normalize(m.Row(0));
    if (scene::Dot(d, f) >= cosine) return true;
    const float yaw = Wrap(std::atan2(d.z, d.x) - std::atan2(f.z, f.x));
    const float pitch = std::asin(std::clamp(d.y, -1.f, 1.f)) - std::asin(std::clamp(f.y, -1.f, 1.f));
    // (without the zoom the stick only holds the view up or down as long as it is pushed; the mouse leaves it there)
    const bool zoom = ((CCameraManager::Get()->Main()->flags >> 3) & 1) || hands::Which() == hands::Kind::Keyboard;
    Stick(false, std::abs(yaw) > .01f ? Pace(yaw, .6f) : 0, zoom && std::abs(pitch) > .02f ? Pace(pitch, .6f) : 0);
    return false;
}

// The target cursor on the place with the left stick
bool DevPupil::AimAt(const scene::Vec3& to) {
    const auto* cursor = CTargetCursor::Get();
    const auto* camera = GetVideoCamera();
    if (!camera) return false;
    const auto eye = camera->local.Translation();
    const auto d = scene::Normalize(to - eye), f = scene::Normalize(cursor->GetTargetPos() - eye);
    const float yaw = Wrap(std::atan2(d.z, d.x) - std::atan2(f.z, f.x));
    const float pitch = std::asin(std::clamp(d.y, -1.f, 1.f)) - std::asin(std::clamp(f.y, -1.f, 1.f));
    if (std::abs(yaw) < .012f && std::abs(pitch) < .02f) return true;
    Stick(true, std::abs(yaw) > .01f ? Pace(yaw, .8f) : 0, std::abs(pitch) > .015f ? Pace(pitch, .8f) : 0);
    return false;
}

// The hand grenade's path to the place, then the throw
bool DevPupil::Throw(const scene::Vec3& to) {
    const auto& cursor = CHUDCmd::Get()->grenade;
    const auto* viewed = CHUDCmd::Get()->viewed;
    if (!viewed || cursor.count < 2) return false;
    if (CScriptManager::Get()->IsLocked(kActLeftStickCursor)) return true;
    const auto from = viewed->GetFeetPos(), lands = cursor.points[cursor.count - 1];
    const float yaw = Wrap(std::atan2(to.z - from.z, to.x - from.x) - cursor.yaw);
    const float far = Flat(from, to) - Flat(from, lands);
    if (std::abs(yaw) < .03f && (std::abs(far) < .35f + .1f * float(m_tick - m_since) / m_rate || (far > 0 && cursor.power >= .999f) || (far < 0 && cursor.power <= .001f)))
        return true;
    Stick(true, std::abs(yaw) > .02f ? Pace(yaw, 1.f) : 0, std::abs(far) > .3f ? Pace(far, 5.f) : 0);
    return false;
}

// The movement cursor on the place: the left stick, and the right one when the place is not in the picture
bool DevPupil::PlaceCursor(const scene::Vec3& to) {
    auto* cursor = CMovementCursor::Get();
    const auto* team = Commanded();
    if (!team || !team->leader) return false;
    if (cursor->state == CMovementCursor::kStateOff) {
        if (m_tick - m_steerAt < Ticks(1)) return false;
        if (!Turn({to.x, GetVideoCamera()->local.Translation().y - .8f, to.z}, .9f)) return false;
        Stick(true, 0, 1);
        return false;
    }
    m_steerAt = m_tick;
    if (m_tick - m_openAt < Ticks(hands::Slow())) return false;
    // After a while in vain on a place, others close by
    scene::Vec3 goal = to;
    if (m_tries > 0) {
        const int n = m_tries % 24;  // (at most a step away)
        const float angle = 2.4f * float(n), r = .06f * float(n);
        goal.x += r * std::cos(angle), goal.z += r * std::sin(angle);
    }
    // (around walls: the way a man would take)
    scene::Vec3 next = goal;
    std::vector<scene::Vec3> way;
    if (Flat(cursor->loc.pos, goal) > 1.5f) {
        if (Pathfind(cursor->loc.pos, goal, team->leader, true, &way, true)) {
            for (const auto& p : way)
                if (Flat(cursor->loc.pos, p) > .5f) { next = p; break; }
        } else if (Pathfind(team->leader->GetFeetPos(), goal, team->leader, true, &way, true)) {
            // (the cursor where no man can stand: back to the team's own way)
            float nearest = 1e9f;
            for (size_t i = 0; i + 1 < way.size(); ++i)
                for (float t = 0; t < 1; t += .1f)
                    if (const auto p = way[i] + (way[i + 1] - way[i]) * t; Flat(p, cursor->loc.pos) < nearest)
                        nearest = Flat(p, cursor->loc.pos), next = p;
        }
    }
    // In vain for long: away with the cursor, and once more from the team
    const bool lost = hands::Which() != hands::Kind::Pad && m_tick - m_openAt > Ticks(50) && Flat(cursor->loc.pos, goal) >= 6;
    if (((m_push >= 1 && m_tick - m_stuckAt > Ticks(8)) || lost) && !(CHUDCmd::Get()->flags & 0x2000) && !CScriptManager::Get()->IsLocked(kActButton10)) {
        Press(input::kCircle);
        m_stuckAt = m_tick, m_push = 0;
        return false;
    }
    const auto finger = m_place;
    if (hands::Which() != hands::Kind::Pad) {
        // (a finger or the mouse puts the cursor on the place itself if it is in sight, else as far on the way there as
        // the eye reaches)
        const auto eye = GetVideoCamera()->local.Translation();
        const auto seen = [&](const scene::Vec3& p) {
            scene::Vec3 hit;
            return !CPhysicsManager::TraceLine(eye, p + scene::Vec3{0, .3f, 0}, &hit, nullptr, false, false);
        };
        if (std::hypot(cursor->loc.pos.x - m_cursorAt.x, cursor->loc.pos.z - m_cursorAt.z) > .02f) m_movedAt = m_tick;
        // (held up by something it cannot be dragged over: the way around, a step at a time)
        if (m_tick - m_movedAt == Ticks(1)) m_aroundUntil = m_tick + Ticks(5);
        m_push = m_tick - m_movedAt > Ticks(4) ? 1.f : 0.f;
        if (m_push < 1) m_stuckAt = m_tick;
        const auto at = cursor->loc.pos;
        bool back = false;
        // (behind something, where pointing at the place itself hits that: around it until the instructor is content, in
        // short looks as long as the cursor stays far off)
        const bool far = Flat(at, goal) >= 6;
        const float look = far ? .5f : 1.2f;
        const int n = int(float(m_tick - m_openAt - Ticks(8)) / float(Ticks(look))) % 60;
        if (m_tick - m_openAt > Ticks(8) && Flat(at, goal) < 12 && n < (far ? 44 : 59)) {
            if (!far) m_stuckAt = m_tick;  // (the cursor stays open for all of it)
            const float angle = 2.4f * float(n), r = (far ? .42f : .35f) * std::sqrt(float(n));
            m_place = goal + scene::Vec3{r * std::cos(angle), 0, r * std::sin(angle)};
        } else if (Flat(at, goal) < 1.5f) {
            // (where the finger points and where the cursor stands differ a little: corrected by eye)
            m_place = goal + m_fix;
            m_fix = m_fix + (goal - at) * .04f;
            m_fix = {std::clamp(m_fix.x, -1.5f, 1.5f), 0, std::clamp(m_fix.z, -1.5f, 1.5f)};
        } else {
            m_fix = {};
            m_place = next;
            if (m_tick >= m_aroundUntil && seen(goal)) {
                m_place = goal;
            } else {
                // along the way, the furthest place in sight (or a step)
                bool found = false;
                auto from = at;
                way.push_back(goal);
                for (const auto& p : way) {
                    const float l = Flat(from, p);
                    for (float d = .5f; d < l; d += .5f) {
                        const auto q = from + (p - from) * (d / l);
                        if (Flat(q, at) < .7f || (m_tick < m_aroundUntil && Flat(q, at) > 2)) continue;
                        if (seen(q)) m_place = q, found = true;
                    }
                    from = p;
                }
                way.pop_back();
                // (the way leads back first: what is in sight ahead is behind a wall for the cursor)
                back = found && m_push >= 1;
                if (back) m_place = next;
                if (!found || back) Turn({next.x, eye.y - .8f, next.z}, .95f);
            }
        }
        // (the place at the edge of the picture or outside of it: another finger turns there)
        if (!back && Flat(eye, goal) > 1 && far && m_tick - m_openAt > Ticks(12)) {
            // (in vain so far: a look from the side, the next time from the other)
            const float a = (m_tick - m_openAt) / Ticks(20) % 2 ? -.7f : .7f, x = goal.x - eye.x, z = goal.z - eye.z;
            Turn({eye.x + x * std::cos(a) - z * std::sin(a), eye.y - .8f, eye.z + x * std::sin(a) + z * std::cos(a)}, .97f);
        } else if (!back && Flat(eye, goal) > 1) {
            Turn({goal.x, eye.y - .8f, goal.z}, .85f);
        }
        m_hasPlace = true;
        m_cursorAt = cursor->loc.pos;
    }
    const auto left = next - cursor->loc.pos;
    const float distance = std::hypot(left.x, left.z);
    // (far away a finger's width is a metre or more: good enough where no waypoint asks for the exact place)
    if (m_hasPlace && !m_guided && Flat(cursor->loc.pos, to) < .06f * Flat(team->leader->GetFeetPos(), to)) return m_place = finger, true;
    // (the call for support is good anywhere in the marked area)
    if (cursor->mode == CMovementCursor::kModeTarget && m_tick - m_openAt > Ticks(6) && cursor->IsTargetPos(cursor->loc.pos))
        return m_place = finger, true;
    if (distance < .05f) {
        if (m_nearAt < 0) m_nearAt = m_tick;
        if (m_tick - m_nearAt > Ticks(1.2f)) ++m_tries, m_nearAt = -1;
        return m_place = finger, true;
    }
    if (m_tick - m_since > Ticks(12) && (m_tick - m_since) % Ticks(4) == 0) ++m_tries, m_nearAt = -1;
    if (m_hasPlace) return false;
    const auto away = scene::Normalize(scene::Vec3{cursor->loc.pos.x - cursor->camWorld.Translation().x, 0,
                                                   cursor->loc.pos.z - cursor->camWorld.Translation().z});
    const auto& side = cursor->camRow2;
    float x = scene::Dot(left, side), y = scene::Dot(left, away);
    // (held at a corner: aside for a moment, once to the left and once to the right)
    if (Flat(cursor->loc.pos, m_anchor) > .3f || distance < .6f) m_anchor = cursor->loc.pos, m_anchorAt = std::max(m_anchorAt, m_tick);
    if (m_tick - m_anchorAt > Ticks(3)) m_aroundUntil = m_tick + Ticks(1), m_anchorAt = m_aroundUntil, m_aside = -m_aside;
    if (m_tick < m_aroundUntil) x = std::exchange(y, -x * m_aside) * m_aside;
    // (walls and corners hold the cursor: harder until it moves on; else the last centimetres in short pushes)
    if (std::hypot(cursor->loc.pos.x - m_cursorAt.x, cursor->loc.pos.z - m_cursorAt.z) > .005f) m_push = 0;
    else if (m_push = std::min(1.f, m_push + 1.5f / m_rate); m_push < 1) m_stuckAt = m_tick;
    m_cursorAt = cursor->loc.pos;
    if (distance < .6f && m_push < .2f && m_tick % Ticks(.1f) > 1) return false;
    const float least = .66f + .34f * m_push;
    const float full = std::max(1.5f, .25f * Flat(cursor->loc.pos, cursor->camWorld.Translation()));
    Stick(true, std::abs(x) > .03f ? Pace(x, full, least) : 0, std::abs(y) > .03f ? Pace(y, full, least) : 0);
    return false;
}

// The team in command to the place, a leg of the way at a time
bool DevPupil::SendTo(const scene::Vec3& to) {
    const auto* team = Commanded();
    if (!team || !team->leader) return false;
    auto* cursor = CMovementCursor::Get();
    if (m_tick - m_sentAt < Ticks(1) || (Moving(team) && m_tick - m_sentAt < Ticks(25))) return true;
    if (CTargetCursor::Get()->active || CameraInput().grenadeCursorActive) return Press(input::kCircle), true;
    scene::Vec3 place = to;
    std::vector<scene::Vec3> way;
    const auto from = team->leader->GetFeetPos();
    // (to the instructor's waypoint in one order: GO is locked anywhere else)
    if (!m_guided && Flat(from, to) > 18 && Pathfind(from, to, team->leader, true, &way, true)) {
        for (const auto& p : way) {
            place = p;
            if (Flat(from, p) > 12) break;
        }
    }
    // (orders that did not move the team, out of bounds or out of reach: a nearer place on the way)
    if (!m_guided && m_vain > 1 && Flat(from, to) > 6 && Pathfind(from, to, team->leader, true, &way, true)) {
        auto at = from;
        float left = 6;
        for (const auto& p : way) {
            const float l = Flat(at, p);
            place = l > left ? at + (p - at) * (left / l) : p;
            if ((left -= l) <= 0) break;
            at = p;
        }
    }
    // (a waypoint of the instructor's: his condition says when the cursor is there; it does not look again after an order,
    // so a second one is placed by eye, and one after orders in vain more exactly for a while)
    const float near = m_tick - m_sentAt > Ticks(20) ? 3.f : m_orders % 4 < 2 ? 1.5f : .3f;
    const bool placed = cursor->state == CMovementCursor::kStateActive && m_placed && Flat(cursor->loc.pos, place) < near;
    const auto finger = m_place;
    const bool there = placed || PlaceCursor(place);
    // (a cursor that comes no further, or only to and fro at a corner: as far as that, then on from there)
    const int vain = m_tick - std::max(m_sentAt, m_since);
    const bool slow = hands::Which() != hands::Kind::Pad && m_tick - m_openAt > Ticks(6);
    const bool held = (m_push >= 1 && m_tick - m_stuckAt > Ticks(2)) || slow, astray = vain > Ticks(12);
    const bool leg = !m_guided && (held || astray) && Flat(cursor->loc.pos, from) > (astray ? 2.f : 4.f) &&
                     Flat(cursor->loc.pos, place) + (astray ? 1.f : 3.f) < Flat(from, place);
    // (an order into the area that is out of bounds is refused, and the cursor there says so)
    const bool allowed = cursor->IsAtValidPos() && !cursor->NoGoAt(cursor->loc.pos, CHUDCmd::Get()->GetCurrTeam() == 3);
    if ((there || leg) && !CScriptManager::Get()->IsLocked(kActMoveCursorHold) && allowed) {
        MMI::BootLog("pupil: t=%d team %d to %.2f %.2f (from %.1f %.1f, way to %.1f %.1f)", m_tick, CHUDCmd::Get()->GetCurrTeam(),
                     cursor->loc.pos.x, cursor->loc.pos.z, from.x, from.z, to.x, to.z);
        if (!there) m_place = finger;  // (where the cursor is now, not on ahead)
        Press(input::kCross);
        m_vain = Flat(from, m_sentFrom) < .5f ? m_vain + 1 : 0, m_sentFrom = from;
        m_sentAt = m_tick, m_tries = 0, m_nearAt = -1, ++m_orders;
    } else if (!m_guided && astray && vain % Ticks(25) == 0 && !CScriptManager::Get()->IsLocked(kActButton10)) {
        Press(input::kCircle);  // (once more from the team)
    }
    return true;
}

// The training target or the enemy of the lesson that stands
bool DevPupil::TargetPlace(scene::Vec3* to) const {
    const auto* viewed = CHUDCmd::Get()->viewed;
    if (!viewed) return false;
    const auto target = LessonTarget(viewed->GetWorldPos());
    if (target) *to = *target;
    return target.has_value();
}

bool DevPupil::PressAction(int action) {
    const auto* sm = CScriptManager::Get();
    const auto* cursor = CMovementCursor::Get();
    const bool aiming = CTargetCursor::Get()->active, grenade = CameraInput().grenadeCursorActive;
    const bool moving = cursor->state != CMovementCursor::kStateOff;
    if (action != kActR1 && action != kActL1 && sm->IsLocked(action)) return false;
    scene::Vec3 target;
    switch (action) {
    case kActDPadUp: Press(input::kUp); return true;
    case kActDPadDown: Press(input::kDown); return true;
    case kActDPadLeft: Press(input::kLeft); return true;
    case kActDPadRight: Press(input::kRight); return true;
    case kActTargetPress:
        // (at the man himself: the instructor is content with a view near him)
        if (aiming && m_tick - m_aimedAt < Ticks(6) && !AimAt(m_aim)) return true;
        if (aiming) Press(input::kCross);
        else Press(input::kSquare);
        return true;
    case kActTargetRepeat:
        if (aiming) Press(input::kCross, 1.2f);
        else Press(input::kSquare);
        return true;
    case kActMoveCursorHold:
        if (moving) Press(input::kCross);
        else Stick(true, 0, 1);
        return true;
    case kActMoveCursor:
        if (moving || aiming || grenade) Press(input::kCircle);
        else Press(input::kCross);
        return true;
    case kActSwitchTeam: Press(input::kTriangle); return true;
    case kActSwitchTeamRepeat: Press(input::kTriangle, 1.2f); return true;
    case kActButton10: Press(input::kCircle); return true;
    case kActButton10Repeat: Press(input::kCircle, 1.2f); return true;
    case kActButton11: Press(input::kSquare); return true;
    case kActButton11Repeat: Press(input::kSquare, 1.2f); return true;
    case kActGrenade1:
    case kActGrenade2:
        if (!grenade) Press(input::kSquare, 1.2f);
        else if (CHUDDPad::Get()->grenadeItem != action - kActGrenade1 + 1)
            Press(action == kActGrenade1 ? input::kLeft : input::kRight);
        else if (!TargetPlace(&target) || Throw(target)) Press(input::kCross, .1f, 1);
        return true;
    case kActTargetFire:
        if (!aiming && !grenade) Press(input::kSquare, 1.2f);
        else if (!aiming || CTargetCursor::Get()->kind != 7) Press(input::kDown);
        else if (!TargetPlace(&target) || AimAt(target)) Press(input::kCross, .1f, 1);
        return true;
    case kActR2: Press(input::kR2); return true;
    case kActL2: Press(input::kL2); return true;
    case kActLeftStick: Stick(true, 0, 1); return true;
    case kActRightStick: Stick(false, 1, 0); return true;
    case kActR1:
    case kActL1: m_view = action == kActR1 ? input::kR1 : input::kL1, m_viewUntil = m_tick + Ticks(1); return true;
    default: return false;
    }
}

// An enemy or a training target must fall: the team's fire, or a grenade where the lesson teaches them
bool DevPupil::Shoot(const Goal& goal) {
    const auto* sm = CScriptManager::Get();
    // (an order already given has its time)
    if (m_tick - std::max(m_shotAt, m_since) < Ticks(goal.actor ? 25 : 7)) return true;
    int action = 0;
    if (goal.actor && !sm->IsLocked(kActTargetPress) && !sm->IsLocked(kActButton11)) {
        if (!CTargetCursor::Get()->active || CTargetCursor::Get()->kind == 7) return Press(input::kSquare), true;
        if (AimAt(goal.actor->GetWorldPos())) Press(input::kCross), m_shotAt = m_tick;
        return true;
    }
    for (int a : {kActGrenade1, kActTargetFire, kActGrenade2})
        if (!sm->IsLocked(a)) { action = a; break; }
    if (!action) return false;
    PressAction(action);
    if (m_button == input::kCross) m_shotAt = m_tick;
    return true;
}

bool DevPupil::Reach(const Goal& goal) {
    const bool aiming = CTargetCursor::Get()->active;
    switch (goal.kind) {
    case Goal::Press: return PressAction(goal.number);
    case Goal::Team:
        if (CScriptManager::Get()->IsLocked(kActSwitchTeam)) return false;
        return Press(input::kTriangle, goal.number == 3 ? 1.2f : .1f), true;
    case Goal::Cursor:
        if (aiming || CameraInput().grenadeCursorActive) return Press(input::kCircle), true;
        m_guided = true;  // (the instructor looks at the place itself)
        PlaceCursor(goal.pos);
        return true;
    case Goal::Stand: return SendTo(goal.pos);
    case Goal::Down: return Shoot(goal);
    case Goal::Aim:
        if (!aiming) return Press(input::kSquare), true;
        m_aim = goal.pos, m_aimedAt = m_tick;
        AimAt(goal.pos);
        return true;
    case Goal::Look:
        // (high up: the zoom keeps the view there; it may have been let go since the step that asked for it)
        if (m_tick - m_since > Ticks(5) && !CScriptManager::Get()->IsLocked(kActL1)) PressAction(kActL1);
        Turn(goal.pos, .9999f);
        return true;
    case Goal::SoldierView: return PressAction(kActR1);
    case Goal::Gps: return PressAction(kActR2);
    case Goal::GrenadeCursor: return PressAction(kActButton11Repeat);
    case Goal::TargetCursor:
        // (held from the movement cursor: the bounding move)
        if (CMovementCursor::Get()->state != CMovementCursor::kStateOff && !CScriptManager::Get()->IsLocked(kActMoveCursorRepeat))
            return Press(input::kCross, 1.2f), true;
        // (from the grenades to the launcher's aim)
        if (CameraInput().grenadeCursorActive) return PressAction(kActDPadDown);
        return PressAction(kActButton11);
    case Goal::Bound:
        if (aiming) Press(input::kCross);
        return true;
    case Goal::SupportCursor:
        if (!CameraInput().grenadeCursorActive) return PressAction(kActButton11Repeat);
        return PressAction(kActDPadUp);
    default: break;
    }
    return false;
}

void DevPupil::Work(const std::vector<Task>& tasks) {
    m_placed = m_guided = false;
    CScriptManager::Get()->ForEachAction([&](uint32_t crc, const CCondition&) {
        if (crc == CalcStrCRC("LessonBase::OnCursorNotAtTRWaypoint")) m_placed = m_guided = true;
        if (crc == CalcStrCRC("LessonBase::OnCursorAtTRWaypoint")) m_guided = true;
    });
    // The view of a soldier and the zoom are held while something else is done
    for (const auto& task : tasks)
        for (const auto& g : task.goals)
            if (g.kind == Goal::Press && (g.number == kActL1 || g.number == kActR1)) PressAction(g.number);
    for (const auto& task : tasks)
        for (const auto& g : task.goals) {
            if (g.kind == Goal::Press && (g.number == kActL1 || g.number == kActR1)) continue;
            char text[96];
            std::snprintf(text, sizeof text, "goal %d number %d at %.1f %.1f %.1f", int(g.kind), g.number, double(g.pos.x),
                          double(g.pos.y), double(g.pos.z));
            if (m_goal != text) m_goal = text, m_since = m_tick, m_tries = m_orders = 0, m_nearAt = -1, m_sentAt = m_shotAt = -100000;
            if (m_since == m_tick && hands::Slow() > 0) {
                m_pauseUntil = m_tick + Ticks(hands::Slow());
                return;
            }
            if (!Reach(g)) continue;
            if (m_told != task.action + text) MMI::BootLog("pupil: t=%d %s: %s", m_tick, task.action.c_str(), text);
            m_told = task.action + text;
            return;
        }
}

void DevPupil::Begin(int tick, float step) {
    m_tick = tick;
    if (step > 0) m_rate = std::round(1 / step);
    if (CMovementCursor::Get()->state == CMovementCursor::kStateOff) m_movedAt = m_openAt = m_anchorAt = m_tick;
    Rest();
}

void DevPupil::Rest() {
    m_pad = {};
    m_pad.connected = true;
    m_hasPlace = false;
}

void DevPupil::Hold(int tick, float step, const std::string& buttons, const float (&sticks)[4], bool hold) {
    static constexpr std::pair<const char*, uint16_t> names[] = {
        {"cross", input::kCross}, {"circle", input::kCircle}, {"square", input::kSquare}, {"triangle", input::kTriangle},
        {"up", input::kUp}, {"down", input::kDown}, {"left", input::kLeft}, {"right", input::kRight},
        {"l1", input::kL1}, {"r1", input::kR1}, {"l2", input::kL2}, {"r2", input::kR2}, {"l3", input::kL3}};
    Begin(tick, step);
    for (const auto& [name, bit] : names)
        if (("," + buttons + ",").find("," + std::string(name) + ",") != std::string::npos) m_pad.buttons |= bit;
    if (m_pad.buttons & input::kL1) m_pad.pressure[input::kPL1] = 255;
    if (m_pad.buttons & input::kR1) m_pad.pressure[input::kPR1] = 255;
    m_long = hold;
    Stick(true, sticks[0], sticks[1]);
    Stick(false, sticks[2], sticks[3]);
}

bool DevPupil::Walk(int tick, float step, scene::Vec3 to, bool first) {
    Begin(tick, step);
    const auto* team = Commanded();
    if (!team || !team->leader) return false;
    if (first) {
        m_since = tick, m_tries = 0, m_nearAt = -1, m_sentAt = -100000;
        return false;
    }
    to.y = team->leader->GetFeetPos().y;
    if (Flat(team->leader->GetFeetPos(), to) < 3 && !Moving(team)) return true;
    if (tick < m_holdUntil) m_pad.buttons = m_button;
    if (tick < m_pauseUntil) return false;
    m_button = 0, m_guided = m_placed = false;
    SendTo(to);
    return false;
}

bool DevPupil::Place(int tick, float step, scene::Vec3 to, bool first) {
    Begin(tick, step);
    const auto* team = Commanded();
    if (!team || !team->leader) return false;
    if (first) {
        m_since = tick, m_tries = 0, m_nearAt = -1, m_button = 0;
        return false;
    }
    if (tick < m_holdUntil) m_pad.buttons = m_button;
    if (tick < m_pauseUntil) return false;
    // (a call for support off the marked area is not taken: once more)
    const auto* cursor = CMovementCursor::Get();
    const bool refused = cursor->state != CMovementCursor::kStateOff && cursor->mode == CMovementCursor::kModeTarget;
    if (m_button == input::kCross && !refused) return m_button = 0, true;
    m_button = 0;
    to.y = team->leader->GetFeetPos().y;
    if (PlaceCursor(to) && cursor->IsAtValidPos()) Press(input::kCross);
    return false;
}

void DevPupil::Tick(int tick, float step) {
    Begin(tick, step);
    if (tick < Ticks(1) || CCinematicManager::Get()->Cineractive()) return;
    if (tick < m_holdUntil) m_pad.buttons = m_button;
    if (tick < m_viewUntil) m_pad.buttons |= m_view;
    // (these two go by how far the button is pressed)
    if (m_pad.buttons & input::kL1) m_pad.pressure[input::kPL1] = 255;
    if (m_pad.buttons & input::kR1) m_pad.pressure[input::kPR1] = 255;
    if (tick < m_pauseUntil) return;
    m_button = 0;
    const auto tasks = Tasks();
    if (!tasks.empty()) Work(tasks);
}

}  // namespace fsw::game
