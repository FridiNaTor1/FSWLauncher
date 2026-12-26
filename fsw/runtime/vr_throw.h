#pragma once
// Where a grenade goes that a hand in a headset throws at a place. The hand's line knows nothing of a throw: it passes where no arc does, and stops at what one
// flies over. So a place is one to mark only if the game's own arc to it ends there (CGrenadeCursor), or for the launcher the ray that its order takes, and the
// mark stands where these end. Else he is told why.
#include "game/ai.h"
#include "game/ai_fire.h"
#include "game/camera.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/target_cursor.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace fsw::xr {
using scene::Vec3;

struct Flight {
    Vec3 end;                   // where it ends
    bool cut = false;           // the place is farther than it flies: this is the farthest one on the way there
    const char* why = nullptr;  // it doesn't get there
};
constexpr float tooClose = 4;   // metres from him: the shortest arc goes a little farther
constexpr float blast = 4.5f;   // so near to where a frag goes off a lesson's target falls: half of its nine metres (a man in all nine, if it has sight of him: 0x2b79e0)
constexpr const char* closeBy = "Too close, mark farther";
constexpr const char* blocked = "Something is in the way";
constexpr const char* tooFar = "Too far, mark nearer";

// So far beside the place that he means it may end. (`guided`: beside a man or a lesson's target it still hits him.)
inline float play(const std::optional<Vec3>& place, bool guided, Vec3 eyes) { return guided ? 2.5f : .6f+.04f*(place ? length(*place-eyes) : 0); }

// The lesson's target that a throw is for: the one that the hand's line comes near, or by which the grenade comes down (`spot`). It doesn't stay there but bounces on
// for up to four metres, as with a pad, and from right behind a target that is too far off to fell it. So it goes to that one's feet.
// (`held`: the one that it was for already is held a little longer.)
inline std::optional<Vec3> aimsAt(const std::vector<Vec3>& targets, Vec3 from, Vec3 way, const std::optional<Vec3>& spot, const std::optional<Vec3>& held) {
    std::optional<Vec3> one;
    float best = 1;
    for (const auto& at : targets) {
        float off = std::acos(std::clamp(Dot(Normalize(at+Vec3{0,.5f,0}-from),way),-1.f,1.f))/.06f;
        if (spot) off = std::min(off,std::hypot(spot->x-at.x,spot->z-at.z)/blast);
        if (held && length(*held-at) < .5f) off /= 1.45f;
        if (off < best) best = off, one = at;
    }
    return one;
}

// How far along here (0..1) the grenade itself meets something, as it looks for it in flight (CProjectile::Update): thicker than the arc's line, it catches on an edge,
// and nets and ghost walls stop it that the line passes. 2: nothing.
inline float meets(Vec3 a, Vec3 b) {
    using game::CHavokManager;
    const auto& level = *CHavokManager::Get();
    constexpr float thick = .075f;  // its own .06, and what it flies above the straight line of a step
    const uint32_t filter = CHavokManager::Filter(CHavokManager::kGhostWallGroup,0);
    float part = 2;
    CHavokManager::Contact touch;
    CHavokManager::RayHit ray;
    if (level.SweepStatic(a,b,thick,&touch)) part = touch.fraction;
    if (level.CastWorld(a,b,&ray)) part = std::min(part,ray.fraction);
    // A body is met only by where one of its ticks ends, twelve in the arc's step
    CHavokManager::Nearby close;
    level.Gather({std::min(a.x,b.x)-.2f,std::min(a.y,b.y)-.2f,std::min(a.z,b.z)-.2f},{std::max(a.x,b.x)+.2f,std::max(a.y,b.y)+.2f,std::max(a.z,b.z)+.2f},&close);
    if (close.known && !close.count) return part;
    const Vec3 tick = (b-a)*(1/12.f);
    for (int i = 0; i < 12 && i < part*12; ++i)
        if (level.SweepBodies(a+tick*float(i),a+tick*float(i+1),thick,filter)) return i/12.f;
    return part;
}

// `place`: what he means, or the arc goes where the cursor has it now.
inline Flight flight(const game::CGrenadeCursor& cursor, const game::CAISoldier& thrower, const std::optional<Vec3>& place, bool guided, Vec3 eyes) {
    using namespace game;
    auto arc = cursor;
    float play = xr::play(place,guided,eyes);
    // Which movement of the arm it takes, and so where the grenade leaves the hand, comes out of the arc itself. At a corner it may be another one each time.
    // (from the start each time: the same place, the same answer)
    bool steady = true;
    const auto to = [&](Vec3 at) {
        auto& state = CameraInput().grenadeCursorState;
        const int was = std::exchange(state,1);
        arc.tossSlot = -1, arc.offset = {};
        for (int i = 0, slot = 0; i < 5 && slot != arc.tossSlot; ++i) {
            slot = arc.tossSlot;
            arc.PointAt(thrower,at);
            arc.Update(thrower,0);
            steady = slot == arc.tossSlot;
        }
        state = was;
        return arc.points[arc.count-1];
    };
    Flight out;
    if (place) out.end = to(*place);
    else arc.Update(thrower,0), out.end = arc.points[arc.count-1];
    out.cut = place && arc.power > .999f;
    Vec3 wants = out.cut ? arc.Lands(place->y) : place.value_or(out.end);
    // The throw will be aimed at the mark: beside a corner or over a parapet that may be another arc.
    if (place && length(out.end-wants) > .1f && length(out.end-wants) <= play) wants = std::exchange(out.end,to(out.end)), play = .5f;
    // Men stop it too, the squad's own from its eighth metre on.
    float flown = 0;
    for (size_t i = 1; i+1 < arc.count; ++i) {
        const Vec3 a = arc.points[i], b = arc.points[i+1];
        flown += length(b-a);
        const float part = meets(a,b);
        Vec3 hit;
        float along = 2;
        int bone;
        const auto* man = flown > 4 ? CPhysicsManager::CharactersTraceLine(a,b,hit,along,bone) : nullptr;
        if (man && along < part && (flown >= 8 || (man->aiSoldier && man->aiSoldier->side))) {
            out.end = hit;
            // (at an enemy it falls down)
            if (Vec3 floor; CPhysicsManager::TraceLine(hit,hit-Vec3{0,3,0},&floor,nullptr,false,false)) out.end = floor;
            if (!man->aiSoldier || !thrower.IsHostileTo(*man->aiSoldier)) return out.why = blocked, out;
            break;
        }
        if (part > 1) continue;
        if (const Vec3 at = a+(b-a)*part; length(at-out.end) > .3f) out.end = at;
        break;
    }
    // (without a place: at a wall it doesn't stay)
    if (!place && !CPhysicsManager::TraceLine(out.end+Vec3{0,.1f,0},out.end-Vec3{0,.7f,0},nullptr,nullptr,false,false)) out.why = blocked;
    else if (!steady || length(out.end-wants) > play) out.why = blocked;
    else if (std::hypot(out.end.x-eyes.x,out.end.z-eyes.z) < tooClose) out.why = place ? closeBy : blocked;
    // (a man behind the farthest place whom it reaches from there is not too far)
    if (guided && place && length(out.end-*place) < blast) out.cut = false;
    return out;
}

// The launcher's round flies straight to what the ray of its order meets, a man as well (CHUDGrenadeState::HandleButton).
inline Flight flight(const game::CTargetCursor& cursor, const game::CAISoldier& shooter, const std::optional<Vec3>& place, bool guided, Vec3 eyes) {
    using namespace game;
    const auto to = [&](Vec3 at) {
        Flight out;
        // (from beside the corner that it looks past)
        const Vec3 from = cursor.box.pos, way = Normalize(at-cursor.eye);
        out.end = GenerateTargetPointFromRay(from,way,nullptr,true,true,100);
        Vec3 hit;
        float part;
        int bone;
        const auto* man = CPhysicsManager::CharactersTraceLine(from,out.end+way*.2f,hit,part,bone);
        if (man && (!man->aiSoldier || !shooter.IsHostileTo(*man->aiSoldier))) out.why = blocked;
        else if (!man && place && length(out.end-at) > play(at,guided,eyes)) out.why = blocked;
        else if (std::hypot(out.end.x-eyes.x,out.end.z-eyes.z) < tooClose) out.why = closeBy;
        return out;
    };
    auto out = to(place.value_or(cursor.GetTargetPos()));
    // A lesson's target whose middle is hidden: over what stands before it, or under
    if (guided && place)
        for (const float up : {.5f,-.5f})
            if (out.why)
                if (const auto other = to(*place+Vec3{0,up,0}); !other.why) out = other;
    return out;
}
}
