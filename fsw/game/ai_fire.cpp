#include "game/ai_fire.h"

#include "dev_switch.h"
#include "scene/det_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/ai_los.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/controller.h"
#include "mmi/system.h"

namespace fsw::game {

using scene::Vec3;

namespace {
Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Mul(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
float Clamp01(float v) { return v < 0.0f ? 0.0f : 1.0f < v ? 1.0f : v; }

// CAIScanner::GetScanVector(true) 0x2a2b08. FacingIntoWall passes
// true at 0x2474f8 and the scanning PointIsForward caller passes both
// booleans true. A head-only glance leaves the body facing unchanged.
Vec3 BodyScanVector(const CAISoldier& soldier) {
    return (soldier.scanFlags & 2u) ? soldier.scanDir : soldier.GetStopFacing();
}

// g_bCenterFire 0x70efb5 (.sdata 1): every soldier of a team fire takes the centre target point
constexpr bool kCenterFire = true;
// the weapon types LateSetup always puts into the point-fire mode (+0x14c = 3)
constexpr uint32_t kPointModeTypes[2] = {0x124b3899u, 0xcc84ca49u};

// CAIVehicle::TweakShootPos 0x253d68: the aim's height is the vehicle's GetWorldPos (the root) y
void TweakShootPos(const CVehicle& vehicle, Vec3& aim) {
    aim.y = vehicle.world->World(vehicle.node).Translation().y;
}
}  // namespace

// ---- CAISoldier's fire state

void CAISoldier::SetFireSectorCone(float cosine, const Vec3& dir) {
    if (cosine < -1.0f) {
        coneOn = false;
        return;
    }
    coneOn = true;
    coneDir = dir;
    coneCos = cosine;
    coneOrigin = GetWorldPos();
}

void CAISoldier::SetFireZone(const Vec3& dir) {
    flags98 |= 0x4000000;
    const float l = std::sqrt(dir.x * dir.x + dir.z * dir.z);
    const float inv = l == 0.0f ? 0.0f : 1.0f / l;
    const float len = CAITuning::Get()->pointfireFirezonelen;
    fireZoneVec = {dir.x * inv * len, 0.0f * len, dir.z * inv * len};
    fireZonePos = GetFeetPos();
}

Vec3 CAISoldier::GetStopFacing() const {
    // (+0x60 bit 34, a virtual soldier: its own +0x160 facing; not used in this build's levels)
    const CHuman* actorBody = human ? human : body;
    const float a = actorBody ? actorBody->requestedDir : 0.0f;
    return {scene::det::Sin(a), 0.0f, scene::det::Cos(a)};
}

// ---- CAISoldier's point fire checks

bool CAISoldier::IsAtEase() const { return IsAtEasePosture(human ? human->GetIdlePosture() : 0); }

bool CAISoldier::IsInSpecialPosture() const {
    const int p = human ? human->GetIdlePosture() : 0;
    switch (p) {
    case 0x1a: case 0x1b: case 0x1d: case 0x1e: case 0x22: case 0x23: case 0x24: case 0x25: case 0x28: case 0x26:
    case 0x29: case 0x27: case 0x17: case 0x18: case 0x19: return true;
    default: return false;
    }
}

bool CAISoldier::PointIsForward(const Vec3& p, float cosine, bool scan) const {
    const Vec3 w = GetWorldPos();
    Vec3 d{p.x - w.x, 0.0f, p.z - w.z};
    const float l = std::sqrt(d.x * d.x + 0.0f + d.z * d.z);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    d = {d.x * inv, 0.0f * inv, d.z * inv};
    // (+0x60 bit 34, a virtual soldier, takes the facing: none in this build's levels)
    const Vec3 f = scan ? BodyScanVector(*this) : GetCurrFacing();  // CAIScanner::GetScanVector / GetCurrFacing
    return cosine <= d.x * f.x + d.y * f.y + d.z * f.z;
}

bool CAISoldier::FratricideRisk(bool atEaseSafe) const {
    if (!team || !human) return false;
    if (!human->IsIdle() && !human->IsFiring()) return false;
    if (!cacheCell) return false;
    // (IsLeaning 0x24b228 / IsStretchering 0x24b328: false in this build)
    if (IsOhCrap() || IsInSpecialPosture()) return false;
    if (atEaseSafe) {
        if (IsAtEase()) return false;
        if (team->formationType == 7 && role == 3) return false;
    }
    const Vec3 own = GetWorldPos();
    for (CAISoldier* o : CAIManager::Get()->USSoldiers()) {
        if (o == this) continue;
        const Vec3 their = o->GetWorldPos();
        if (!PointIsForward(their, GetFratricideDot(own, their), true)) continue;
        if (Len(Sub(their, own)) < 4.5f && GetPostureHeight() <= o->GetPostureHeight()) return true;
    }
    return false;
}

bool CAISoldier::FacingIntoWall() const {
    if ((flags98 >> 15) & 1) return false;
    if (!cacheEdge) return false;
    Vec3 eye = SoldierEyePos(this);
    if (IsKneeling()) eye.y = 1.05f;
    const Vec3 probe = Add(eye, Mul(BodyScanVector(*this), 1.2f));
    if (HaveLOS(probe, eye, false, false)) return false;
    // (IsLeaning / IsStretchering: false in this build)
    return !IsShifting() && !IsOhCrap() && !IsInSpecialPosture();
}

float CAISoldier::ChooseShotDecayTime() const {
    const float t = CAITuning::Get()->pointfireShotdecaytime;
    if (side == 0) return t + CRandomManager::Get()->GetAIRand()->GetRandCentered() * t * 0.5f;
    return t + t;
}

void CAISoldier::TweakShootPos(Vec3& aim, const CAISoldier* shooter) const {
    if (!shooter || !shooter->human) return;
    const CWeapon* w = shooter->human->weapons[0];
    const float y = GetWorldPos().y;
    aim.y = (w && w->typeCrc == 0xb9e462c8u) ? y : (y + SoldierEyePos(this).y) * 0.5f;
}

bool IsAtEasePosture(int p) { return p == 0 || p == 2 || (19 <= p && p <= 22); }

bool IsStanding(const CAISoldier& s) {
    const int p = s.human ? s.human->GetIdlePosture() : 0;
    if (p < 2) return true;
    switch (p) {
    case 0x07: case 0x08: case 0x0c: case 0x0d: case 0x0e: case 0x10: case 0x11: case 0x12: case 0x15: case 0x16:
    case 0x18: case 0x19: case 0x1e: case 0x1f: case 0x24: case 0x25: case 0x28: return true;
    default: return false;
    }
}

int ChooseFiringPosture(CAISoldier& s, bool standingArg, bool crouch, bool special, int firing, const uint32_t* item) {
    // CSoldier::HasStationaryWeapon (vtable 0x1d4): a mounted gun's gunner keeps IDLE_GNR.
    if (s.human && s.human->HasStationaryWeapon()) return IDLE_GNR;
    bool standing = IsStanding(s);
    if (standingArg) standing = true;
    else if (crouch) standing = false;
    const CWeapon* w = s.human ? s.human->weapons[firing != 0 ? 1 : 0] : nullptr;
    // CSoldier::IsOutOfAmmo(firing) (vtable 0x1c4): no weapon for that firing or CWeapon::OutOfAmmo
    const bool outOfAmmo = !w || w->OutOfAmmo();
    if (!outOfAmmo) {
        // the item's weapon: CHuman::GetWeaponSlot(item) over +0x228..+0x230 (the port keeps slot 2, +0x230, as
        // `holstered`), else (no item or none of that type) CAISoldier::GetWeapon, the weapon in hand
        const CWeapon* g = s.human ? s.human->weapons[0] : nullptr;
        if (item && s.human) {
            const CWeapon* slots[3] = {s.human->weapons[0], s.human->weapons[1],
                                       s.human->weapons[2] ? s.human->weapons[2] : s.human->holstered};
            for (const CWeapon* w2 : slots)
                if (w2 && w2->typeCrc == *item) {
                    g = w2;
                    break;
                }
        }
        if (g && g->typeCrc == 0xb9e462c8u) return standing ? 0x1e : 0x1b;
        // (special: IsInSpecialPosture / IsOhCrap keep the current posture; no ported caller passes it)
        (void)special;
        if (s.IsProne()) return 4;
        return standing ? 1 : 3;
    }
    if (s.IsProne()) return 4;
    return standing ? 0 : 2;
}

CAITeamFireAction* GetFireActionPtr(const CAITeam* t) {
    if (!t) return nullptr;
    // the team's action list (+0x20, head first): the first whose IsFire (vtable 0x5c) gives an unfinished one
    for (auto* a : t->actions)
        if (auto* f = dynamic_cast<CAITeamFireAction*>(a); f && !f->Finished()) return f;
    return nullptr;
}

// ---- CAITeamFireAction

bool IsCornerFire(CAISoldier* s, const CTargetBoxInfo& box, bool suppress, CornerFormation* corner) {
    if (!s || suppress) return false;
    Vec3 p = box.viewerPos;
    // a team in formation 6 measures from its formation position
    if (s->team && s->team->formationType == 6) p = s->team->formationPos;
    CAICellmap::EdgeData d;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(p, nullptr, nullptr, &d) || !d.edge) return false;
    if (d.code != CAICellmap::kPosCorner) return false;
    // 0x26ff88 measures the vertex against a finite segment. Only the
    // origin is grounded here. Pitch still affects the nearest point.
    CAICellEdge segment;
    segment.v1 = {box.pos.x, 0, box.pos.z};
    segment.v2 = segment.v1 + Mul(box.dir, 10.0f);
    if (segment.Distance(d.vertex) > 5.0f) return false;
    const Vec3 forward = scene::Normalize(Vec3{box.dir.x, 0, box.dir.z});
    const Vec3 inward = d.edge->InwardNormal();
    if (!(scene::Dot(inward, forward) < CAITuning::Get()->cornerfireThreshdot)) return false;
    if (corner) {
        // Setup_CornerFormation 0x26f8f8 offsets the vertex into the cell,
        // then steps back along the wall from the selected endpoint.
        const Vec3 along = scene::Normalize(d.edge->v2 - d.edge->v1);
        // LateSetup 0x272020 casts from one unit beyond the corner.
        corner->rayOrigin = d.vertex + Vec3{0, 1.5f, 0} + along * (d.atV2 ? 1.0f : -1.0f);
        corner->edge = d.edge;
        corner->left = !d.atV2;
        corner->anchor = d.vertex + inward * CAITuning::Get()->formationEdgeselectionsnapdistance
                         + along * (d.atV2 ? -0.05f : 0.05f);
    }
    return true;
}

// ShouldCornerFire 0x271fa0. A split team keeps its original slot
// numbers, so the leader and partner are selected by membership.
CornerFormation::Assignment CornerFormation::Assign(const CAITeam& team, const CAISoldier& member) {
    if (team.hasBuddyTeams) {
        if (member.slot == 3) return Assignment::First;
        if (member.slot == 2) return Assignment::Second;
        return Assignment::Formation;
    }
    if (&member == team.leader) return Assignment::First;
    return member.ShouldEngage() ? Assignment::Second : Assignment::Formation;
}

// Setup_CornerFormation 0x26f8f8 probes the leader's fitted slot before
// handing any of the positions to the individual movement actions.
bool CornerFormation::Fit(CAITeam& team, CAIFormation& result) const {
    const auto* leader = team.leader;
    if (!edge || !leader || leader->slot >= 5) return false;
    CAITeamMoveFormationAction move;
    CAITeamMoveFormationAction::Params params;
    params.type1 = params.type = 6;
    params.sub = true;
    params.movePosture = 13;
    if (!move.Setup(team, anchor, edge, params)) return false;
    const auto destination = move.formation.anchor + move.formation.offsets[leader->slot];
    const float spacing = CAITuning::Get()->formationLineformationspacing;
    for (const auto* other : CAIManager::Get()->USSoldiers()) {
        // DestinationTaken 0x24f318 excludes only the leader's reservation.
        if (other != leader && other->squadDestination &&
            CAISoldier::CloseToPoint(destination, *other->squadDestination, spacing)) return false;
        // LocationTaken 0x24f1f0 ignores current positions on the same team.
        if (other->ActiveTeam() && other->ActiveTeam() == leader->ActiveTeam()) continue;
        if (CAISoldier::CloseToPoint(destination, other->GetFeetPos(), spacing)) return false;
    }
    // Only the remaining members get paths from the formation move.
    result = move.formation;
    for (const auto* member : team.soldiers)
        if (member->slot < 5 && Assign(team, *member) != Assignment::Formation)
            result.valid[member->slot] = false;
    return true;
}

Vec3 GenerateTargetPointFromRay(const Vec3& from, const Vec3& dir, bool* kept, bool rawY, bool characters,
                                float length) {
    Vec3 d = dir;
    if (!rawY) d.y = Clamp01(d.y);
    const Vec3 to = Add(from, Mul(d, 100.0f));
    if (kept) *kept = true;
    Vec3 hit, normal;
    float frac = 0;
    const bool hitLevel = CPhysicsManager::TraceLine(from, to, &hit, &normal, &frac);
    // `characters`: CPhysicsManager::CharactersTraceLine as well; its hit, with a zero normal, when the level was not
    // hit or is farther
    bool hitCharacter = false;
    if (characters) {
        Vec3 onChar;
        float charFrac = 0;
        int part = 0;
        hitCharacter = CPhysicsManager::CharactersTraceLine(from, to, onChar, charFrac, part) != nullptr;
        if (hitCharacter && (!hitLevel || charFrac < frac)) {
            hit = onChar;
            normal = {0, 0, 0};
        }
    }
    if (!hitLevel && !hitCharacter) return Add(from, Mul(d, length));
    bool flat = false;
    if (Len(Sub(hit, from)) < 4.0f) {
        // too close: once more 2 m higher
        const Vec3 from2{from.x, from.y + 2.0f, from.z};
        const Vec3 to2 = Add(from2, Mul(d, 100.0f));
        const Vec3 hit1 = hit, n1 = normal;
        if (!CPhysicsManager::TraceLine(from2, to2, &hit, &normal, false, false)) return to2;
        if (Len(Sub(hit, from)) < 6.0f) {
            hit = {hit1.x, from.y, hit1.z};
            normal = Mul(n1, 2.0f);
            flat = true;
            if (kept) *kept = false;
        }
    }
    Vec3 p = Add(hit, Mul(normal, 0.1f));
    if (!rawY && !flat) {
        // at least 1 m above the ground under it
        Vec3 g, gn;
        if (CPhysicsManager::TraceLine(p, Vec3{p.x, -100.0f, p.z}, &g, &gn, false, false) && p.y - g.y < 1.0f)
            p.y = p.y + (1.0f - (p.y - g.y));
    }
    return p;
}

bool CAITeamFireAction::Setup(CAITeam& t, bool suppress, uint16_t s, const CTargetBoxInfo& b, bool fromOrder) {
    bits = 0;
    if (!CAISequenceAction::Setup(AIActorRef{nullptr, &t}, s, 0)) return false;
    flags |= 0x300;
    team = &t;
    losAction = nullptr;
    bits = (bits & 0xffffff02u) | (uint32_t(suppress) << 2) | (uint32_t(fromOrder) << 4);
    timer = 0;
    bulletType = 0;  // (TBulletType argument: 0 from the orders)
    cosine = -1.5f;
    // the order's further flags: bits 10 and 16 are set by HandleMsg(MFireOrder) (+0x328 = 0x10610 in PCSX2 for a
    // fire point); their readers are the suppress / bound paths
    bits = (bits & 0xffe002ffu) | 0x200 | 0x400 | 0x10000;
    nearest = nullptr;
    for (Vec3& p : points) p = {0, 0, 0};
    box = b;
    cosine = box.cosine;
    if (suppress && t.leader) {
        // CAIFormation::SetupFromTeam 0x2963f0. Capture before GetLOS moves anyone.
        savedFormation.Setup(&t, 8, t.formationDir, t.formationDir, false, false);
        savedFormation.anchor = t.leader->GetFeetPos();
        for (int slot = 0; slot < 5; ++slot) {
            savedFormation.valid[slot] = false;
            savedFormation.facings[slot] = {1, 0, 0};
            for (const auto* member : t.soldiers) {
                if (member->slot != slot) continue;
                savedFormation.offsets[slot] = member->GetFeetPos() - savedFormation.anchor;
                savedFormation.facings[slot] = member->GetStopFacing();
                savedFormation.valid[slot] = true;
                break;
            }
        }
        bits |= 0x100;
        CAICellmap::EdgeData edge;
        CAICellmap::Get()->GetEdgeDataNearPoint(savedFormation.anchor, nullptr, nullptr, &edge);
        savedEdge = edge.edge;
    }
    team->SetSelfPreservationLockoutDeep(true);
    flags |= kWaitLateSetup;
    return true;
}

bool CAITeamFireAction::CastTargetRays(Vec3* out, Vec3* dirOut, bool) {
    // the five rays all take the aim's direction, its y kept within 0..1 (the corner directions the box carries are
    // not used: the original copies the centre into every slot)
    const Vec3 d{box.dir.x, Clamp01(box.dir.y), box.dir.z};
    *dirOut = box.dir;
    CAISoldier* leader = team->leader;
    const Vec3 from{box.pos.x, leader->GetWorldPos().y + 1.1f, box.pos.z};
    for (int i = 0; i < 5; ++i) {
        bool kept = false;
        out[i] = GenerateTargetPointFromRay(from, d, &kept, false, false, 100.0f);
        if (!kept) return false;
    }
    float best = 1e36f;
    for (CAISoldier* s : team->soldiers) {
        const float l = Len(Sub(s->GetFeetPos(), out[0]));
        if (l < best) nearest = s, best = l;
    }
    // a point more than 10 m from the nearest soldier (its feet at its eye height) is pulled in to 10 m along the ray
    for (int i = 0; i < 5; ++i) {
        Vec3 ref = (bits & 0x20) ? pos110 : nearest->GetFeetPos();
        ref.y = SoldierEyePos(nearest).y;
        if (10.0f < Len(Sub(out[i], ref))) out[i] = Add(from, Mul(d, 10.0f));
    }
    return true;
}

void CAITeamFireAction::AssignTargetPoints(const Vec3& dir, const Vec3*, int* out) const {
    // the engaging soldiers ranked by their position across the aim's major axis
    const float l = Len(dir);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    const float f[3] = {dir.x * inv, -dir.y * inv, -dir.z * inv};
    int major, minor;
    if (std::fabs(f[2]) < std::fabs(f[0])) major = 0, minor = 2;
    else major = 2, minor = 0;
    const float sign = f[major] < 0.0f ? -1.0f : 1.0f;
    float across[8] = {};
    int n = 0;
    for (CAISoldier* s : team->soldiers) {
        if (!s->ShouldEngage() || n >= 8) continue;
        const Vec3 w = s->GetWorldPos();
        const float c[3] = {w.x, w.y, w.z};
        across[n++] = c[minor] * sign;
    }
    bool taken[8] = {};
    for (int round = 0; round < 4; ++round) {
        float best = 1e36f;
        int pick = -1;
        for (int i = 0; i < n; ++i)
            if (!taken[i] && across[i] < best) best = across[i], pick = i;
        if (pick >= 0) {
            taken[pick] = true;
            out[pick] = round;
        }
    }
}

// ChooseSpecialRush 0x247180, null side and fast default. Both
// callers test proximity in XZ but the long move limit in XYZ.
static int ApproachPosture(const Vec3& feet, const Vec3& destination, const Vec3& aim) {
    if (CAISoldier::CloseToPoint(feet, destination, 3.0f)) return MOVE_RSH;
    const Vec3 travel = Sub(destination, feet);
    if (Len(travel) > CAITuning::Get()->boundMaxcrabdistance) return MOVE_RUN;
    const float angle = CCWVectorAngleDiff(travel, aim);  // CWVectorAngleDiff(aim, travel)
    if (angle < 0.52f) return MOVE_RSH;
    if (angle < 1.31f) return MOVE_RSH60;
    if (angle < 1.83f) return MOVE_RSH90;
    if (angle < 2.61f) return MOVE_RSH120;
    if (angle < 3.67f) return MOVE_RSH180;
    if (angle < 4.45f) return MOVE_RSH240;
    if (angle < 5.75f) return MOVE_RSH300;
    return MOVE_RSH;
}

int CAITeamFireAction::ChooseMovePosture(const Vec3& feet) const {
    if (IsSuppress()) return MOVE_RUN;
    if (!(bits & 0x20)) return MOVE_RSH;
    // The bound supplies its arrival box direction at +0x1c4 (bit 15).
    return ApproachPosture(feet, pos110, (bits & 0x8000) ? box.dir : Sub(points[0], feet));
}

// 0x26f8f8 and the two front children of 0x272020. The ordinary
// formation move owns only the paths left valid by Fit.
bool CAITeamFireAction::SetupCornerFormation(const CornerFormation& corner, const CAIFormation& fitted) {
    auto move = std::make_unique<CAITeamMoveFormationAction>();
    CAITeamMoveFormationAction::Params params;
    params.type1 = params.type = 6;
    params.movePosture = 13;
    params.handSignal = params.flag21 = params.deviate = false;
    if (!move->Setup(*team, corner.anchor, corner.edge, params)) return false;
    move->formation = fitted;
    move->mflags |= 0xa;  // hand signal handled by the parent, no cancel-move cue
    AddSubAction(std::move(move));
    bits |= 1;
    const auto target = GenerateTargetPointFromRay(corner.rayOrigin, box.dir, nullptr, false, false, 100);
    for (auto* member : team->soldiers) {
        if (!member->ShouldEngage() || (member->flags98 & 0x80000000u)) continue;
        const auto assignment = CornerFormation::Assign(*team, *member);
        if (assignment == CornerFormation::Assignment::Formation) continue;
        const int index = assignment == CornerFormation::Assignment::Second ? 1 : 0;
        const auto slot = fitted.anchor + fitted.offsets[3 - index];
        auto child = std::make_unique<CAISoldierCornerFireAction>();
        // 0x27285c: Setup's bit 8 = the team's suppress bit, bullet type = +0x1d0
        if (!child->Setup(*member, target, &corner, &slot, cosine, IsSuppress(), bulletType)) {
            Finish(true);
            return false;
        }
        child->second = index == 1;
        child->flags |= kNoStep;
        front[index] = child.get();
        AddSubAction(std::move(child));
    }
    return true;
}

void CAITeamFireAction::LateSetup() {
    CAIAction::LateSetup();
    team->threatArc.on = true;
    team->threatArc.cosine = cosine;
    team->threatArc.dir = box.dir;
    team->threatArc.pos = box.pos;
    team->threatPool.AssignThreats(*team, true);
    bits &= ~1u;
    CornerFormation corner;
    if ((bits & 0x10) && IsCornerFire(team->leader, box, IsSuppress(), &corner)) {
        CAIFormation fitted;
        if (!corner.Fit(*team, fitted)) bits |= 0x80000;
        else if (!SetupCornerFormation(corner, fitted)) return;
    }
    bool castFailed = false;
    bool center = kCenterFire;
    if (!(bits & 8)) {
        if (!CastTargetRays(points, &rayDir, true)) {
            if (!(bits & 1)) castFailed = true;
            else {
                bits |= 8;
                points[0] = pos;
            }
        }
    } else {
        points[0] = pos;
        rayDir = box.dir;
    }
    if (center || (bits & 8))
        for (int i = 1; i < 5; ++i) points[i] = points[0];
    int assign[8] = {};
    AssignTargetPoints(rayDir, points + 1, assign);
    // The two corner actions and rear formation already own this order.
    if ((bits & 1) && !IsSuppress()) return;
    {
        const int movePosture = ChooseMovePosture(team->leader->GetFeetPos());
        const bool open = !IsSuppress();
        auto los = std::make_unique<CAITeamGetLOSAction>();
        CAITeamGetLOSAction* l = los.get();
        if (!l->Setup(*team, points, assign, 1, open, (bits & 0x20) ? &pos110 : nullptr, open, true,
                      (bits >> 5) & 1, movePosture, cosine, (bits >> 10) & 1, (bits >> 11) & 1, (bits >> 16) & 1,
                      (bits >> 18) & 1, (bits & 0x80) ? &formation : nullptr)) {
            losAction = nullptr;
            Finish(true);
            return;
        }
        losAction = l;
        AddSubAction(std::move(los));
    }
    if (castFailed && !(bits & 1)) return;
    int k = 0;
    for (CAISoldier* s : team->soldiers) {
        if (!s->ShouldEngage() || ((s->flags98 >> 31) & 1)) continue;
        float cone = cosine;
        if (IsSuppress()) {
            s->flags98 |= uint64_t(0x20000000);
            bits &= ~0x200u;
        }
        const Vec3 target = points[1 + assign[k]];
        const Vec3 from = (bits & 0x20) ? pos110 : s->GetFeetPos();
        int coverage = 1;
        if (!(bits & 0x80004)) coverage = CRulesManager::Get()->GetCoverage(from, target, s, nullptr);
        // 0x2729cc. Both children wait for GetLOS to signal start 1.
        std::unique_ptr<CAIAction> child;
        if (coverage >= 3) {
            auto wall = std::make_unique<CAISoldierCoverFireAction>();
            if (wall->Setup(*s, target, &from, cone, bits & 0x20, bulletType, true)) {
                // 0x2729fc: the team's bit 14 is Setup's tenth argument (sp+8), the cover fire's +0x6c bit 6: Update
                // 0x25aab8 sends the soldier back to duck (state 3) instead of raising (holdFire)
                wall->holdFire = (bits & 0x4000) != 0;
                child = std::move(wall);
            }
        } else {
            auto point = std::make_unique<CAISoldierPointFireAction>();
            const int bullet = bulletType != 0 ? bulletType : IsSuppress() ? 2 : 1;
            if (point->Setup(*s, target, 1, bullet, &cone, bits)) child = std::move(point);
        }
        if (!child) {
            Finish(true);
            return;
        }
        child->flags |= kNoStep;
        AddSubAction(std::move(child));
        ++k;
    }
    // MAIFireSectorSet (the team, the box) to the script manager (CAIFireSectorSet triggers): the scripts read it
    // through GetFireActionPtr(team)->box
}

bool CAITeamFireAction::InPosition() const {
    if (losAction) return losAction->Finished();
    if (bits & 0x100000) return true;
    if (!(bits & 1) || !team) return false;
    const bool first = front[0] && front[0]->phase > CAISoldierCornerFireAction::Moving;
    const bool second = team->soldiers.size() <= 1 ||
                        (front[1] && front[1]->phase > CAISoldierCornerFireAction::Moving);
    if (!team->hasBuddyTeams) {
        for (const auto* member : team->soldiers)
            if (member != team->leader && !member->ShouldEngage()) return first || second;
    }
    return first && second;
}

// LogAttacksInFrustum 0x272db0's second loop (0x273030..0x273508): every active soldier of GetHumanTargetList outside
// the fire team (another team's root, or no team) that is not out, not on side 1, sees the box's position (HaveLOS from
// his own eye, particles on) and stands inside the sector (his GetTargetPos flat from the box against the box
// direction, over the +0x1c0 cosine). A team without buddy teams (+0x74) counts only while its pool assigned him a
// threat. While the soldier nearest the centre (+0xa8) is firing, his weapon puts one round at the friendly's eye
// (CWeapon::SetTarget, Use(1, the friendly, true, false, false), the target restored): the ammunition, the hit roll
// and the effects of a real round. Then the "friendly in the fire sector" macro events: 0xf4cc1755 for the fire team,
// 0x7047cedb for the friendly's team (GetTeam).
void CAITeamFireAction::LogFriendliesInFrustum() {
    CAITeam& fireRoot = team->MoveOwner();
    for (CAISoldier* friendly : CAIManager::Get()->GetHumanTargetList()) {
        if (!friendly || !(friendly->actorFlags & 2)) continue;
        if (CAITeam* own = friendly->ActiveTeam()) {
            if (&own->MoveOwner() == &fireRoot) continue;
            if (!own->hasBuddyTeams && !own->threatPool.GetAssignedThreat(*friendly)) continue;
        }
        if (friendly->IsDeadOrKnockedOut()) continue;
        if (!friendly->HaveLOS(box.pos, SoldierEyePos(friendly), false, true)) continue;
        if (friendly->side == 1) continue;
        auto delta = SoldierEyePos(friendly) + friendly->aimOffset - box.pos;
        delta.y = 0;
        if (!(scene::Dot(scene::Normalize(delta), box.dir) > cosine)) continue;
        if (nearest && nearest->human && nearest->human->weapons[0] && nearest->human->IsFiring())
            nearest->human->FireRoundAt(*friendly, SoldierEyePos(friendly));
        CAIVOManager::Get()->Send({0xf4cc1755u, team, nullptr, nullptr, {}});
        CAIVOManager::Get()->Send({0x7047cedbu, friendly->ActiveTeam(), nullptr, nullptr, {}});
    }
}

// 0x272db0, contacts in the team's sector, then the friendlies
void CAITeamFireAction::LogAttacksInFrustum() {
    if (team->leader) {
        for (const auto* member : team->soldiers) {
            for (const auto& contact : member->threatTracker.Contacts()) {
                auto* target = const_cast<CAISoldier*>(contact.target);
                if (!target || !(target->actorFlags & 2) || target->IsDeadOrKnockedOut()) continue;
                // (GetTargetPos(null) 0x24a938: the eye and the +0x114 aim offset)
                auto delta = SoldierEyePos(target) + target->aimOffset - box.pos;
                delta.y = 0;
                if (scene::Dot(scene::Normalize(delta), box.dir) > cosine)
                    target->threatTracker.Incoming(*target, *team->leader, 2);
            }
        }
    }
    LogFriendliesInFrustum();
}

bool CAITeamFireAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    // 0x273540 advances existing children first. A pending hand signal
    // delays LateSetup and pauses the suppression timer.
    if (team->leader && team->leader->GesticulatorBusy(true)) return !Finished();
    if (!(flags & kLateSetupDone)) {
        LateSetup();
        if (Finished()) return false;
    }
    if (IsSuppress() || bulletType == 2) {
        if (timer <= 0.0f || (timer -= dt) <= 0.0f) {
            timer = 1.0f;
            // 0x273540: only once every man stands in his place with ammunition left somewhere in the team (IsOutOfAmmoDeep
            // 0x253438, IsIdleDeep 0x252cf8: any man still running, turning or changing posture holds it back)
            const auto& men = team->soldiers;
            const bool empty = std::all_of(men.begin(), men.end(), [](const CAISoldier* s) {
                return !s->human || !s->human->weapons[0] || s->human->weapons[0]->OutOfAmmo();
            });
            const bool idle = std::all_of(men.begin(), men.end(), [](const CAISoldier* s) { return s->human && s->human->IsIdle(); });
            if (!empty && idle && InPosition()) {
                LogAttacksInFrustum();
                if (!(bits & 0x200)) {
                    for (CAISoldier* s : men) s->flags98 &= ~uint64_t(0x20000000);
                    bits |= 0x200;
                }
            }
        }
    }
    // 0x2736c4. A collective reaction ends when the pool empties.
    if ((bits & 0x20000) && team->threatPool.Contacts().empty()) {
        Finish(true);
        if (!(team->flags200 & 0x20)) team->flags200 &= ~0x10u;
    }
    return !Finished();
}

void CAITeamFireAction::Finish(bool cancelled) {
    if (cancelled && losAction) bits |= 0x100000;
    losAction = nullptr;
    front[0] = front[1] = nullptr;
    CAICompoundAction::Finish(cancelled);
    if (!CCinematicManager::Get()->Cineractive()) team->SetSelfPreservationLockoutDeep(false);
    team->threatArc.on = false;
    team->threatArc.cosine = 0.0f;
    team->threatPool.AssignThreats(*team, false);
    if (!(bits & 0x200)) {
        for (CAISoldier* s : team->soldiers) s->flags98 &= ~uint64_t(0x20000000);
        bits |= 0x200;
    }
}

// ---- CAISoldierPointFireAction

bool CAISoldierPointFireAction::Setup(CAISoldier& s, const Vec3& t, uint16_t st, int b, const float* c,
                                      uint32_t teamBits) {
    // CAITeamFireAction::LateSetup's call (0x272ab0..0x272b34): no refire wait, the pool's threats, unlimited
    // requests; four flags come from the team action's +0x328: bit 5 (+0x110 set) -> no scan, bit 2 (suppress)
    // -> ammunition check (fire at the point with no threat: the area fire), bit 12 -> bit 15, bit 13 -> special
    PointFireArgs a;
    a.bullet = b;
    a.cone = c;
    a.pool = true;
    a.noScan = (teamBits >> 5) & 1;
    a.ammoCheck = (teamBits >> 2) & 1;
    a.bit15 = (teamBits >> 12) & 1;
    a.special = (teamBits >> 13) & 1;
    return Setup(s, t, st, a);
}

bool CAISoldierPointFireAction::Setup(CAISoldier& s, const Vec3& t, uint16_t st, const PointFireArgs& a) {
    if (!CAISequenceAction::Setup(AIActorRef{&s, nullptr}, st, 0)) return false;
    soldier = &s;
    desync = 0;
    const bool ldr = s.threatTracker.ChooseLDRThreat(s) != nullptr;
    bits = (bits & 0xfffdffffu) | (uint32_t(ldr) << 17);
    target = t;
    prevPosture = 3;
    threatActor = nullptr;
    state = 0;
    bits = (bits & ~3u) | (uint32_t(a.standing) << 1);
    delay = (bits & 0x20000) ? 0.0f : CRandomManager::Get()->GetAIRand()->GetRandFloat();
    sub = nullptr;
    bullet = a.bullet;
    bits = (bits & 0xffffff0bu) | (uint32_t(a.pointMode) << 2) | (uint32_t(a.noScan) << 4) |
           (uint32_t(a.ammoCheck) << 5) | (uint32_t(a.untilFinished) << 6) | (uint32_t(a.getLOS) << 7);
    round = CRulesManager::Get()->Round();
    refire = a.refire;
    firing = a.firing;
    bits = (bits & 0xfffe88ffu) | (uint32_t(a.bit8) << 8) | (uint32_t(a.pool) << 9) |
           (uint32_t(a.returnToStart) << 12) | (uint32_t(a.takeCover) << 13) | (uint32_t(a.fireAtPoint) << 14) |
           (uint32_t(a.special) << 16);
    shotDecay = 0;
    count = a.count;
    if (a.cone) {
        bits |= 8;
        cone = *a.cone;
    } else {
        bits &= ~8u;
        cone = 0;
    }
    bits &= ~0x800u;  // no item
    bits = (bits & ~0x8000u) | (uint32_t(a.bit15) << 15);
    if (s.IsProne()) bits &= ~0x8000u;
    flags |= kWaitLateSetup;
    cflags |= 2;
    return true;
}

void CAISoldierPointFireAction::SetPrevPosture() {
    const int p = soldier->human ? soldier->human->GetIdlePosture() : 3;
    prevPosture = IsAtEasePosture(p) ? 3 : p;
}

void CAISoldierPointFireAction::LateSetup() {
    CAIAction::LateSetup();
    feet = soldier->GetFeetPos();
    facing = soldier->GetStopFacing();
    idlePosture = soldier->human ? soldier->human->GetIdlePosture() : 0;
    if (CWeapon* w = soldier->human ? soldier->human->weapons[0] : nullptr) {
        if ((bits & 4) || w->typeCrc == kPointModeTypes[0] || w->typeCrc == kPointModeTypes[1]) w->fireMode = 3;
        savedBullet = w->bulletType;
        w->bulletType = bullet;
    }
    if (bits & 0x10) return;
    // 0x263134. The individual order waits for its own position search.
    if (bits & 0x80) {
        auto los = std::make_unique<CAISoldierGetLOSAction>();
        if (los->Setup(*soldier, target, nullptr, nullptr, 0, true, nullptr, false, false, 12,
                       bits & 8 ? cone : -1.5f, true, true, false, true, false, false)) {
            sub = los.get();
            AddSubAction(std::move(los));
            return;
        }
    }
    const Vec3 d = Sub(target, soldier->GetWorldPos());
    // CSoldier::HasStationaryWeapon: a gunner's scan also sets the stop facing.
    const bool mounted = soldier->human && soldier->human->HasStationaryWeapon();
    if (CAIScannerScan(*soldier, d, false, !((bits >> 4) & 1), mounted, firing == 1)) {
        const float half = CAITuning::Get()->scanningMaxscanangle * 0.5f;
        soldier->scanLimitLo = half;
        soldier->scanLimitHi = 6.2831855f - half;
        SetPrevPosture();
        const int p = ChooseFiringPosture(*soldier, (bits >> 1) & 1, false, (bits >> 16) & 1, firing);
        soldier->SetStopPosture(p, false, true);
        soldier->SetFireZone(d);
    } else {
        // 0x263350: Alert_Negative (0x42941681) for the soldier who cannot fire from there
        CAIVOManager::Get()->Send({0x42941681u, nullptr, soldier, nullptr, {}});
        Finish(true);
    }
}

// CWeapon::IsFixed 0x137cd0 (vtable 0x154): the fixed types; CStationaryWeapon::IsFixed 0x489f88 is always true
static bool WeaponIsFixed(const CWeapon& w) {
    if (w.stationary) return true;
    switch (w.typeCrc) {
    case 0x742eded2u: case 0x124b3899u: case 0xcc84ca49u: case 0xf361875du: return true;
    default: return false;
    }
}

bool CAISoldierPointFireAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) {
        delay -= dt;
        if (0.0f < delay) return !Finished();
        LateSetup();
        if (Finished()) return false;
    }
    CSoldier* human = soldier->human;
    if (bits & 0x20) {
        // IsOutOfAmmo 0x11d608 resolves the slot directly from the requested type.
        // The SetFireType retry in Update checks the same slot again.
        const CWeapon* w = human ? human->weapons[firing != 0 ? 1 : 0] : nullptr;
        if (!w || w->OutOfAmmo()) {
            Finish(true);
            return false;
        }
    }
    if (sub) {
        if (!sub->Finished()) return !Finished();
        bits = (bits & ~2u) | (uint32_t(IsStanding(*soldier)) << 1);
    }
    if ((bits & 0x40) && soldier->IsFinished(this)) {
        Finish(true);
        return false;
    }
    // the threat: the cone's (the target's direction from the soldier) or any, the soldier's own or the team pool's
    const CAIThreat* threat = nullptr;
    if (bits & 8) {
        const Vec3 d = Sub(target, soldier->GetWorldPos());
        const float l = Len(d);
        const float inv = l != 0.0f ? 1.0f / l : 0.0f;
        soldier->SetFireSectorCone(cone, Mul(d, inv));
        threat = (bits & 0x200) ? soldier->threatTracker.ChooseThreatInArcFromPool(cone, *soldier, false)
                                : soldier->threatTracker.ChooseThreatInArc(cone, *soldier);
    } else {
        threat = (bits & 0x200) ? soldier->threatTracker.ChooseThreatFromPool(*soldier) : soldier->threatTracker.ChooseThreat();
    }
    // a ducking threat behind cover (coverage 2 and more against this soldier)
    bool coveredDucker = false;
    if (threat && threat->target && threat->target->IsDucking())
        coveredDucker = 1 < CRulesManager::Get()->GetCoverage(*threat->target, *soldier);
    const CAISoldier* actor = threat ? threat->target : nullptr;
    if (actor != threatActor) {
        CAIThreatTracker::RemoveFromAllAttackerLists(*soldier);
        threatActor = actor;
    }
    const bool visible = threat && threat->Visible();

    if (state == 0) {
        soldier->scanFlags &= ~8u;  // CAIScanner::Enable
        if (!threat && !(bits & 0x4020)) {
            if (!(bits & 0x10)) {
                const int p = ChooseFiringPosture(*soldier, (bits >> 1) & 1, false, (bits >> 16) & 1, 0);
                if (!human || human->GetIdlePosture() != p) soldier->SetStopPosture(p, false, true);
            }
            if (soldier->IsSpecialRushing()) {
                soldier->ScanNone();
                return !Finished();
            }
        } else {
            // a threat (or a fire at the point / ammunition-checked fire): the desync wait, the scanner held
            desync = (bits & 0x20000) ? 0.0f : soldier->CalcDesyncTime();
            state = 1;
            // Disable 0x2a1230 calls Abort before setting bit 3. The
            // idle scan timer clears, the wait timer survives.
            soldier->ScannerAbort();
            soldier->scanFlags |= 8u;
        }
        CAIScannerScan(*soldier, Sub(target, soldier->GetWorldPos()), false, !((bits >> 4) & 1), false, false);
        return !Finished();
    }

    if (state == 1) {
        if (!soldier->FratricideRisk(false) && !soldier->FacingIntoWall()) {
            if (!(bits & 0x10) && human && !human->IsMoving()) {
                const int p = ChooseFiringPosture(*soldier, (bits >> 1) & 1, false, (bits >> 16) & 1, firing);
                if (human->GetIdlePosture() != p) soldier->SetStopPosture(p, false, true);
            }
            desync -= dt;
            if (desync < 0.0f) {
                desync = 0;
                state = 2;
            }
        } else if (bits & 0x8000) {
            Finish(true);
            return false;
        }
        return !Finished();
    }

    if (state != 2 || !human) return !Finished();
    // a soldier who may change posture waits until he is idle or shooting
    if (!(bits & 0x10) && !human->IsIdle() && !human->IsFiring()) return !Finished();
    if (!(bits & 0x20) && !threat && !(bits & 0x4000)) {
        state = 0;
        return !Finished();
    }
    // the aim: the threat's last known position, else the target point (the grenade launcher's arc: with the
    // grenades), as a direction from the soldier for the scanner
    const Vec3 aimPoint = (!threat || (bits & 0x4000)) ? target : threat->lastKnown;
    Vec3 aim = aimPoint;
    const Vec3 aimDir = Sub(aimPoint, soldier->GetWorldPos());
    CAIScannerScan(*soldier, aimDir, false, !((bits >> 4) & 1), human->HasStationaryWeapon(), false);
    const int p = ChooseFiringPosture(*soldier, (bits >> 1) & 1, false, (bits >> 16) & 1, firing);
    // (CHuman +0x4a8 set skips the posture wait; never set in the training levels)
    if ((!(bits & 0x10) || !human->IsMoving()) && human->GetIdlePosture() != p) {
        state = 1;
        return !Finished();
    }
    if (soldier->FratricideRisk(false)) {
        if (bits & 0x8000) {
            Finish(true);
            return false;
        }
        return !Finished();
    }
    float wait = refire;
    if ((bits & 0x10) || !soldier->IsAtEase()) {
        if (CRulesManager::Get()->NextRound(round, dt, *soldier, !((bits >> 4) & 1),
                                            *CRandomManager::Get()->GetAIRand())) {
            CWeapon* weapon = human->weapons[0];
            if (weapon && human->world && weapon->muzzle >= 0) {
                const Vec3 muzzle = human->world->World(weapon->muzzle).Translation();
                weapon->envDamage = (bits & 0x20) && !threat;  // SetEnvDamage
                bool clear = true;
                int burst = 1;
                if (firing == 0) {
                    if (!(bits & 0x4020) && bullet != 2) {
                        clear = threat && threat->VisibleFromPos(muzzle);
                        burst = CRulesManager::Get()->firingPointBurstsize;
                    } else {
                        clear = soldier->HaveLOS(aim, muzzle, false, true);
                        burst = CRulesManager::Get()->firingSuppressionBurstsize;
                    }
                }
                // a US soldier keeps firing at a lost or covered ducking threat only while his shot decay lasts
                bool allowed = true;
                if (soldier->side != 1 && !(bits & 0x20) && bullet != 2 && !(bits & 0x4000) && threat &&
                    !((soldier->flags98 >> 21) & 1) && (!visible || coveredDucker) && shotDecay <= 0.0f)
                    allowed = false;
                if (clear && allowed && human->IsSighted()) {  // CSoldier::ReadyToShoot (vtable 0x17c)
                    CAISoldier* targetActor = threat ? const_cast<CAISoldier*>(threat->target) : nullptr;
                    const CVehicle* targetVehicle = threat ? threat->vehicle : nullptr;
                    if (firing == 0 && targetActor) targetActor->TweakShootPos(aim, soldier);
                    else if (firing == 0 && targetVehicle) TweakShootPos(*targetVehicle, aim);
                    // SetWantedTarget 0x139cc8 takes the original order position.
                    if (firing == 1 && soldier->side == 0) aim = target;
                    human->FireGun(soldier->ChooseROF(), aim, burst, firing, targetActor, threat && !visible,
                                   targetVehicle);
                    if (firing == 1) {
                        if (soldier->side == 0)
                            CAIVOManager::Get()->Send({0x2c59b858u, nullptr, soldier, nullptr, {}});
                        Finish(true);
                        return false;
                    }
                    // bit 5 with a weapon that is not fixed (CWeapon::IsFixed 0x137cd0, CStationaryWeapon's
                    // always): the soldier's +0x100 = 1 (Idle's coverage VO waits for it to clear)
                    if ((bits & 0x20) && !WeaponIsFixed(*weapon)) soldier->ammoCheckedFire = 1;
                    if (0 < count && --count == 0) {
                        Finish(true);
                        return false;
                    }
                }
            }
        }
    }
    desync = wait;
    if (0.0f < wait) state = 1;
    if (!(bits & 0x4020) && threat && !visible) {
        state = 1;
        desync += CAITuning::Get()->pointfirePotshottime;
        return !Finished();
    }
    if ((bits & 0x400) && threat && (!visible || coveredDucker)) {
        shotDecay = soldier->ChooseShotDecayTime();
        bits &= ~0x400u;
    }
    if (0.0f < shotDecay) shotDecay -= dt;
    if (threat && visible && !coveredDucker) bits |= 0x400;
    return !Finished();
}

void CAISoldierPointFireAction::Finish(bool cancelled) {
    if (Finished()) return;
    const bool started = (flags & kLateSetupDone) != 0;
    CAICompoundAction::Finish(cancelled);
    // A pending action has not saved the weapon settings or taken control of the fire sector.
    if (!started) return;
    const float half = CAITuning::Get()->scanningMaxscanangle;  // ClearLimitArc: the full SCANNING_MAXSCANANGLE
    soldier->scanLimitLo = half;
    soldier->scanLimitHi = 6.2831855f - half;
    soldier->scanFlags &= ~8u;  // Enable
    soldier->flags98 &= ~uint64_t(0x4000000);
    if (CWeapon* w = soldier->human ? soldier->human->weapons[0] : nullptr) {
        w->fireMode = 0;
        w->bulletType = savedBullet;
        w->envDamage = false;  // SetEnvDamage(false)
    }
    if (bits & 0x20) soldier->ammoCheckedFire = 0;
    soldier->CancelFireSectorCone();
    CAIThreatTracker::RemoveFromAllAttackerLists(*soldier);
    if (bits & 0x8000) {
        soldier->UnlockReactions();
        soldier->flags98 |= uint64_t(0x10000);
    }
}

namespace {
// CRulesManager::GetCoverage 0x19e3f0 against the contact's actor (a soldier, or a vehicle contact's vehicle)
int CoverageAgainst(const CAISoldier& s, const CAIThreat& threat) {
    const auto& rules = *CRulesManager::Get();
    if (threat.target) return rules.GetCoverage(s, *threat.target);
    return threat.vehicle ? rules.GetCoverage(s, *threat.vehicle) : 1;
}

bool ShortWall(const CAICellEdge* edge) {
    return edge && (edge->typeBits & 0x40) && edge->typeParm < 1.1f;
}

bool StandingCover(const CAISoldier& s, CAICellEdge* edge) {
    if (!edge) return true;
    if (!(edge->typeBits & 0x40) || edge->typeParm <= 1.0f || edge->typeParm >= 9.9f) return false;
    if (!edge->parent) return true;
    const auto closest = edge->ClosestPoint(s.GetFeetPos());
    const float half = CAITuning::Get()->formationLineformationspacing * 0.5f;
    const bool atStart = Len(closest - edge->v1) < half;
    if (!atStart && Len(closest - edge->v2) >= half) return true;
    const auto* shared = CAICellmap::Get()->FindSharedClosedEdge(edge->parent, edge, !atStart, nullptr);
    return !ShortWall(shared) || shared->coverZone != edge->coverZone;
}

// 0x25b5f8 and 0x25bec8. Recheck the lower viewpoint while watching.
bool LowViewClear(const CAISoldier& s, const Vec3& point) {
    auto eye = SoldierEyePos(&s);
    if (s.IsKneeling()) {
        eye = s.GetFeetPos();
        eye.y = (eye.y + 1.0f) - 0.025f;
    }
    return s.HaveLOS(point, eye, false, true) && HaveSafeShotAt(s, point);
}
}  // namespace

bool CAISoldierCoverFireAction::Setup(CAISoldier& s, const Vec3& point, const Vec3* from,
                                      float cosine, bool moving, int bulletType, bool pool) {
    hasCone = from != nullptr;
    usePool = pool;
    if (!s.human || !s.human->weapons[0] || !CAIAction::Setup({&s, nullptr}, hasCone ? 1 : 0, 0)) return false;
    target = point;
    position = from ? *from : s.GetFeetPos();
    // 0x25a570. A moving order discovers its wall on arrival.
    movingOrder = moving;
    edge = moving ? nullptr : s.cacheEdge;
    cone = cosine;
    bullet = bulletType;
    sync = CRulesManager::Get()->SyncCount();
    flags |= kWaitLateSetup;
    return true;
}

// LowCoverFire supplies an origin but no cone, and starts at step zero.
bool CAISoldierCoverFireAction::SetupStatic(CAISoldier& s, const Vec3& point, const Vec3& origin,
                                            bool hold, bool fixedTarget, const uint32_t* withItem, int count) {
    if (!Setup(s, point)) return false;
    position = origin;
    holdFire = hold;
    fireAtPoint = fixedTarget;
    hasItem = withItem != nullptr;
    item = withItem ? *withItem : 0;
    shots = count;
    return true;
}

void CAISoldierCoverFireAction::LateSetup() {
    CAIAction::LateSetup();
    auto& s = *actor.soldier;
    auto facing = target - s.GetWorldPos();
    facing.y = 0;
    facing = scene::Normalize(facing);
    CAIScannerScan(s, facing, false, true, true, false);
    auto& weapon = *s.human->weapons[0];
    // 0x25a7e8: +0x68, else 2 with +0x6c bit 1, else 1
    weapon.bulletType = bullet ? bullet : suppressOrder ? 2 : 1;
    // ChooseReloadAnim (0x249e38), standing cover variant.
    if (weapon.IsSAW()) s.human->reloadTrigger = 11;
    else if (weapon.typeCrc == 0x0879ebbau || weapon.typeCrc == 0xb9e462c8u) s.human->reloadTrigger = 9;
    else s.human->reloadTrigger = s.side == 0 ? 12 : 13;
    s.SetFireZone(facing);
    if (movingOrder) phase = StartWindow;
    else if (s.IsUnderFire()) phase = WaitToDuck;
}

bool CAISoldierCoverFireAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    auto& s = *actor.soldier;
    auto* body = s.human;
    auto* weapon = body ? body->weapons[0] : nullptr;
    if (!weapon || s.IsDeadOrKnockedOut()) {
        Finish(true);
        return false;
    }
    if (!(flags & kLateSetupDone)) LateSetup();
    auto& rules = *CRulesManager::Get();
    const CAIThreat* threat;
    if (hasCone) {
        const auto direction = scene::Normalize(target - s.GetWorldPos());
        threat = usePool ? s.threatTracker.ChooseThreatInArcFromPool(cone, s, false, &direction)
                         : s.threatTracker.ChooseThreatInArc(cone, direction, s.GetWorldPos());
        s.SetFireSectorCone(cone, direction);
    } else {
        threat = s.threatTracker.ChooseThreat();
    }
    const auto* next = threat ? threat->target : nullptr;
    if (contact != next) {
        CAIThreatTracker::RemoveFromAllAttackerLists(s);
        contact = next;
    }
    // 0x25ae30..0x25b010. On arrival, retry if neither the cached
    // edge nor the next closed edge offers a low wall. Leave the
    // synchronization counter untouched while waiting.
    if (!inPosition && body->IsIdle() && s.CloseToPoint(position, s.GetFeetPos(), 1.0f)) {
        edge = s.cacheEdge;
        if (!edge || !edge->IsLowWall()) {
            auto* cell = CAICellmap::Get()->GetCell(s.GetFeetPos());
            auto* other = cell ? cell->FindNearestEdge(s.GetFeetPos(), false, nullptr, edge) : nullptr;
            if (!other || !other->IsLowWall()) return true;
            edge = other;
        }
        inPosition = true;
    }
    Vec3 point = threat && !suppressOrder && !fireAtPoint ? threat->lastKnown : target;
    // 0x25aab8, before the states: rushing with no contact, the scanner follows the run
    if (!threat && s.IsSpecialRushing()) s.ScanNone();
    else CAIScannerScan(s, scene::Normalize(point - s.GetWorldPos()), false, true, false, false);
    if (movingOrder) edge = s.cacheEdge;
    const bool moving = movingOrder && body->IsMoving();
    const bool synced = rules.Synced(sync);
    const auto incoming = s.threatTracker.GetPressure();
    const bool pressure = incoming.score > 0;
    const bool wasSuppressed = suppressed;
    suppressed = incoming.suppressed || (pressure && (s.flags98 & 0x200000));
    const bool heavy = s.side != 0 && incoming.score >= 3;
    const bool permitted = !(pressure && (s.flags98 & 0x100000)) && !(heavy && (s.flags98 & 0x1000000));
    // GetAttackWindow (0x19ce98) uses the under-fire row even at rest.
    // GetDuckTime and NeedToDuck only apply their modifiers under pressure.
    const auto& modifiers = heavy ? body->coverModifiers.engaged : body->coverModifiers.underFire;
    const float baseWindow = heavy ? rules.attackwindowEngaged : rules.attackwindowUnderfire;
    const float duration = permitted ? baseWindow + modifiers.attackWindow : 1.0f;
    // 0x25aab8: the contact sees most of him: down there is no use
    const int coverage = threat ? CoverageAgainst(s, *threat) : 0;
    const bool open = coverage == 1 || coverage == 2;
    switch (phase) {
    case Down:
        window -= dt;
        if (open) {
            window = 0;
            holdFire = false;
        }
        if (moving) {
            phase = StartWindow;
            break;
        }
        if (!inPosition || weapon->OutOfAmmo()) break;  // (he stays down until he is at his wall)
        if (suppressed && !wasSuppressed) phase = WaitToDuck;
        else if (window <= 0 && body->IsIdle() && !suppressed) {
            if (wasSuppressed) phase = Recover;
            else {
                if (s.ActiveTeam()) s.ActiveTeam()->flags200 |= 0x200;
                phase = holdFire || (pressure && (s.flags98 & 0x400000)) ? WaitToDuck : Wait;
            }
        }
        break;
    case WaitToDuck:
    case Recover:
        if (synced) {
            delay = s.CalcDesyncTime();
            if (phase == Recover) {
                window = 2.0f;
                if (s.ActiveTeam()) s.ActiveTeam()->flags200 &= ~0x200u;
            } else {
                const float base = heavy ? rules.ducktimeEngaged : rules.ducktimeUnderfire;
                window = pressure ? base + modifiers.duckTime : 0;
            }
            phase = Duck;
        }
        break;
    case Duck:
        delay -= dt;
        if (delay <= 0) {
            if (moving) {
                if (s.ActiveTeam()) s.ActiveTeam()->flags200 |= 0x200;
                phase = StartWindow;
                break;
            }
            // ChooseDuckingPosture (0x24a128); without an edge the plain kneeling posture.
            const bool stand = edge && StandingCover(s, edge);
            const bool special = weapon->typeCrc == 0xb9e462c8u;
            const int posture = !edge ? IDLE_KNL :
                                stand ? (special ? IDLE_STD_SIGHT_OC_RPG :
                                         suppressed ? IDLE_STD_SIGHT_PIN : IDLE_STD_SIGHT_OC)
                                      : (special ? IDLE_KNL_SIGHT_OC_RPG :
                                         suppressed ? IDLE_KNL_SIGHT_PIN : IDLE_KNL_SIGHT_OC);
            if (!s.IsDucking() || body->GetIdlePosture() != posture) {
                CAIVOManager::Get()->Send({0xfaa68e30u, s.ActiveTeam(), &s, nullptr, {}});
                if (body->GetIdlePosture() != posture) s.SetStopPosture(posture, false, true);
            } else if (body->IsIdle()) phase = Down;
        }
        break;
    case Wait:
        if (synced) {
            window = duration;
            delay = s.CalcDesyncTime();
            decayArmed = false;
            decay = 0;
            phase = Raise;
        }
        break;
    case Raise:
        delay -= dt;
        if (delay <= 0) {
            if (movingOrder && (!inPosition || moving)) {
                phase = StartWindow;
                break;
            }
            if (s.FratricideRisk(false)) {
                phase = Wait;
                break;
            }
            const bool stand = !ShortWall(edge) || !LowViewClear(s, point);
            int posture = ChooseFiringPosture(s, stand, false, false, 0, hasItem ? &item : nullptr);
            // 0x25aab8 state 2: already up with a wall in front of him: the weapon down
            if (((IsStanding(s) && posture == IDLE_STD_SIGHT) || (s.IsKneeling() && posture == IDLE_KNL_SIGHT)) &&
                s.FacingIntoWall())
                posture = posture == IDLE_STD_SIGHT ? IDLE_STD : IDLE_KNL;
            if (body->GetIdlePosture() != posture) s.SetStopPosture(posture, false, true);
            else if (weapon->OutOfAmmo() || suppressed || holdFire) phase = WaitToDuck;
            else if (body->IsSighted()) phase = StartWindow;
        }
        break;
    case StartWindow:
        window = duration;
        phase = Watch;
        body->timeScale = 1;
        refire = CRandomManager::Get()->GetAIRand()->GetRandFloat() * 0.25f;
        break;
    case Watch: {
        window -= dt;
        // (down from the next update on; this one still counts)
        if (holdFire) phase = WaitToDuck;
        // The end of the attack window before everything else. (Setup's first argument, +0x18: the least time to stay up,
        // copied to +0x1c by the state before. Every caller passes 0)
        if (inPosition && !moving && window <= 0 && !open) {
            // NeedToDuck 0x19cf40: at once when suppressed or out of ammunition
            bool duck = suppressed || weapon->OutOfAmmo();
            if (!duck && s.threatTracker.HasActiveAttacker()) {
                const float base = heavy ? rules.duckchanceEngaged : rules.duckchanceUnderfire;
                const float chance = pressure ? base + modifiers.duckChance : 0;
                duck = (pressure && (s.flags98 & 0x400000)) ||
                       CRandomManager::Get()->GetAIRand()->GetRandFloat() * 100.0f < chance;
            }
            if (duck) phase = WaitToDuck;
            else window = duration;
            break;
        }
        if (edge) {
            if ((edge->typeBits & 0x40) && edge->typeParm > 1.0f && edge->typeParm < 9.9f && !IsStanding(s)) {
                phase = Wait;
                break;
            }
            if (suppressed || weapon->OutOfAmmo()) {
                phase = WaitToDuck;
                break;
            }
            if (ShortWall(edge) && !LowViewClear(s, point)) {
                phase = Wait;
                break;
            }
        }
        // (a vehicle contact has no soldier: the threat itself, CAIThreat +0x4c is any actor)
        if ((!threat && !fireAtPoint && !suppressOrder) || s.FratricideRisk(false)) break;
        const bool hidden = threat && (!threat->Visible() ||
                                       (contact && contact->IsDucking() && rules.GetCoverage(*contact, s) >= 2));
        // 0x25aab8 state 7: a US soldier's fire at a lost or covered ducking contact lasts as long as his shot decay
        // (not with a suppressing order, a suppressive bullet type, +0x98 bit 21 or a fixed point)
        const bool allowed = fireAtPoint || s.side == 1 || suppressOrder || bullet == 2 || ((s.flags98 >> 21) & 1) ||
                             !hidden || decay > 0;
        // (not at ease, and at his wall or on a moving order: +0x6c bits 0 and 3)
        if (synced && permitted && allowed && !s.IsAtEase() && (inPosition || movingOrder) && body->IsSighted() && body->world && weapon->muzzle >= 0 &&
            s.HaveLOS(point, body->world->World(weapon->muzzle).Translation(), false, true)) {
            if (weapon->typeCrc == 0xbdf93bb2u) {
                refire -= dt;
                if (refire > 0) break;
                refire = CRandomManager::Get()->GetAIRand()->GetRandFloat() * 0.25f;
            }
            // 0x25c0b4: the target actor's TweakShootPos (vtable 0xb4), a vehicle's too
            if (contact) contact->TweakShootPos(point, &s);
            else if (threat && threat->vehicle) TweakShootPos(*threat->vehicle, point);
            // 0x25c140: the suppression burst with +0x6c bit 1 or a suppressive bullet type (+0x68 == 2)
            const int burst = !suppressOrder && bullet != 2 ? rules.firingPointBurstsize
                                                             : rules.firingSuppressionBurstsize;
            body->FireGun(s.ChooseROF(), point, burst, 0, const_cast<CAISoldier*>(contact),
                          threat && !threat->Visible(), threat ? threat->vehicle : nullptr);
            // +0x64: a counted order (LowCoverFire 0x2e0cd0) finishes after its last burst
            if (0 < shots && --shots == 0) {
                Finish(true);
                return false;
            }
        }
        if (decayArmed && hidden) {
            decay = s.ChooseShotDecayTime();
            decayArmed = false;
        }
        if (decay > 0) decay -= dt;
        if (threat && !hidden) decayArmed = true;
        break;
    }
    }
    return true;
}

void CAISoldierCoverFireAction::Finish(bool cancelled) {
    if (Finished()) return;
    CAIAction::Finish(cancelled);
    auto& s = *actor.soldier;
    if (auto* w = s.human ? s.human->weapons[0] : nullptr) {
        w->fireMode = 0;
        w->bulletType = 1;
    }
    if (s.human) s.human->reloadTrigger = -1;
    s.flags98 &= ~uint64_t(0x4000000);
    CAIThreatTracker::RemoveFromAllAttackerLists(s);
    s.CancelFireSectorCone();
    if (s.ActiveTeam()) s.ActiveTeam()->flags200 |= 0x200;
}

// CAISoldierCornerFireAction::LateSetup 0x257540 and the no-contact
// branch of MoveIntoFiringPosition 0x256538.
CornerFirePosition CornerFirePosition::FromEdge(const CAICellEdge& edge, Vec3 vertex, Vec3 origin,
                                                 Vec3 target, bool standing) {
    vertex.y = 0;
    Vec3 along = scene::Normalize(edge.v2 - edge.v1);
    along.y = 0;
    const Vec3 delta = vertex - edge.v2;
    if (std::fabs(delta.x) <= 0.1f && std::fabs(delta.y) <= 0.1f && std::fabs(delta.z) <= 0.1f)
        along = along * -1.0f;
    const Vec3 normal = edge.InwardNormal();
    const Vec3 diagonal = scene::Normalize(along - normal) * 2.0f;
    origin.y = 0;
    Vec3 destination = vertex + normal * 0.5f;
    if (standing) destination = destination + normal;
    target.y = 0;
    return {along, origin - diagonal, origin + diagonal, destination, scene::Normalize(target - destination)};
}

// ChooseCornerPos 0x258780. TestRayLine2D (0x15cff8) casts from the
// grounded contact through the corner. Only the finite diagonal counts.
bool CornerFirePosition::IntersectContact(Vec3 contact, Vec3 vertex, const Vec3& origin, const Vec3& feet) {
    contact.y = vertex.y = 0;
    const Vec3 ray = scene::Normalize(vertex - contact);
    const Vec3 span = scanEnd - scanStart;
    const Vec3 offset = contact - scanStart;
    const float side = span.x * offset.z - span.z * offset.x;
    const float slope = span.x * ray.z - span.z * ray.x;
    if (std::signbit(side) == std::signbit(slope)) return false;
    float distance = 0;
    if (std::fabs(slope) > 0.001f) {
        distance = -side / slope;
        const float alongSpan = scene::Dot(offset + ray * distance, span);
        if (alongSpan < 0 || alongSpan > scene::Dot(span, span)) return false;
    } else if (std::fabs(side) > 0.001f) {
        return false;
    }
    destination = contact + ray * distance;
    destination.y = feet.y;
    facing = scene::Normalize({contact.x - origin.x, 0, contact.z - origin.z});
    return true;
}

// Explicit point, standing slot from UseCover (0x255718).
bool CAISoldierCornerFireAction::Setup(CAISoldier& s, const Vec3& point, const CornerFormation* corner,
                                       const Vec3* slot, float cone, bool suppress, int bulletType) {
    if (!s.human || !s.human->weapons[0]) return false;
    origin = slot ? *slot : s.GetFeetPos();
    cosine = cone;
    suppressOrder = suppress;
    bullet = bulletType;
    if (corner) {
        orderEdge = corner->edge;
        left = corner->left;
    } else {
        CAICellmap::EdgeData d;
        // 0x255718 distinguishes a cell with no edge from a failed
        // lookup. The latter gets another lookup during LateSetup.
        if (CAICellmap::Get()->GetEdgeDataNearPoint(origin, nullptr, nullptr, &d)) {
            if (!d.edge) return false;
            left = !d.atV2;
        }
    }
    if (!CAICompoundAction::Setup({&s, nullptr}, 0, 0)) return false;
    round = CRulesManager::Get()->Round();  // +0xd0
    lastContact = target = point;
    waitUpdates = 5;
    delay = 2 * s.CalcDesyncTime();
    flags |= kWaitLateSetup;
    cflags |= 2;
    return true;
}

// 0x255bd0. The animation's root motion assumes the corner slot's
// radius, wall distance and orientation. Other starts use a path.
static bool CanUseCornerFireAnimation(const CAISoldier& s, const Vec3& vertex, const CAICellEdge& edge,
                                      const Vec3& target) {
    if (s.side != 0 || !s.cacheEdge || !s.human->IsIdle()) return false;
    const Vec3 delta = s.GetFeetPos() - vertex;
    const float radius = std::sqrt(delta.x * delta.x + delta.z * delta.z);
    if (std::fabs(radius - (s.role == 3 ? 1.3f : 0.64f)) > 0.01f || std::fabs(s.cacheEdgeDist - 0.5f) > 0.01f)
        return false;
    const float facing = scene::Dot(s.GetCurrFacing(), s.cacheEdge->InwardNormal());
    if (std::fabs(facing - (s.role == 3 ? 0.894f : 0.0f)) > 0.01f) return false;
    const Vec3 aim = scene::Normalize({target.x - vertex.x, 0, target.z - vertex.z});
    return scene::Dot(aim, edge.InwardNormal()) <= -0.9f &&
           !s.threatTracker.ChooseThreatInArcFromPool(-1.5f, s, !s.ActiveTeam());
}

// ChooseCornerPos 0x258780. Only the second member intersects the
// diagonal. A successful intersection becomes the next facing origin.
bool CAISoldierCornerFireAction::ChooseCornerPos(const CAICellEdge& edge, const Vec3& contact) {
    lastContact = contact;
    if (!second) {
        position.destination = origin;
        position.facing = scene::Normalize({contact.x - origin.x, 0, contact.z - origin.z});
        return true;
    }
    const auto& s = *actor.soldier;
    const auto feet = s.GetFeetPos();
    const auto vertex = left ? edge.v1 : edge.v2;
    if (!position.IntersectContact(contact, vertex, origin, feet)) return false;
    if (!ReachableFromAnchor(position.destination, feet, 0.5f, s.ActiveTeam() != nullptr, false))
        position.destination = vertex + edge.InwardNormal() * 0.5f + position.along * 1.2f;
    origin = position.destination;
    return true;
}

void CAISoldierCornerFireAction::LateSetup() {
    CAIAction::LateSetup();
    auto& s = *actor.soldier;
    // 0x257540: the soldier's cover radius (+0x104) while the order runs (Finish clears it)
    s.coverRadius = CRulesManager::Get()->coverProtectionDepth + CRulesManager::Get()->coverProtectionDepth;
    CAICellmap::EdgeData d;
    if (orderEdge) {
        d.edge = orderEdge;
        d.vertex = left ? orderEdge->v1 : orderEdge->v2;
    } else if (!CAICellmap::Get()->GetEdgeDataNearPoint(origin, nullptr, nullptr, &d) || !d.edge) {
        Finish(false);
        return;
    }
    cornerEdge = d.edge;
    cornerVertex = {d.vertex.x, 0.0f, d.vertex.z};
    // 0x257a60: OPFOR rate their contacts along the corner edge's normal while they hold it (CAIThreat::Evaluate)
    s.cornerRating = s.side != 0;
    const Vec3 edgeDelta = d.edge->v2 - d.edge->v1;
    const float edgeLen = std::sqrt(scene::Dot(edgeDelta, edgeDelta));
    const float inv = edgeLen != 0 ? 1.0f / edgeLen : 0.0f;
    s.cornerNormal = {edgeDelta.z * inv, -0.0f, -edgeDelta.x * inv};
    auto& weapon = *s.human->weapons[0];
    // 0x257540: +0xc0, else 2 with +0xec bit 8, else 1
    weapon.bulletType = bullet ? bullet : suppressOrder ? 2 : 1;
    // ChooseReloadAnim(false, true, left), 0x249e38.
    if (weapon.IsSAW()) s.human->reloadTrigger = left ? 17 : 20;
    else if (weapon.typeCrc == 0x0879ebbau || weapon.typeCrc == 0xb9e462c8u) s.human->reloadTrigger = 9;
    else s.human->reloadTrigger = (s.side == 0 ? 18 : 19) - (left ? 3 : 0);
    position = CornerFirePosition::FromEdge(*d.edge, d.vertex, origin, target, second);
    // 0x257a60..: an OPFOR soldier (side 1) holds the corner from ComputeBasicPosition 0x2563b0's point, not from
    // where its order put it: the origin snapped to its cell edge (CAIManager::SnapPoint 0x29be18, the point its own
    // leader position), the second member then along the edge by the corner formation's slot 2 offset (type 6,
    // facing back along the edge) times FORMATION_LINEFORMATIONSPACING; the diagonal is laid through that point
    if (s.side == 1) {
        const Vec3 offset = CAIFormationManager::GetStandardOffset(6, 2, position.along * -1.0f, left);
        Vec3 snapped = origin;
        CAICellmap::EdgeData e;
        if (CAICellmap::Get()->GetEdgeDataNearPoint(snapped, &snapped, nullptr, &e) &&
            e.code != CAICellmap::kPosNoOrder && e.code != CAICellmap::kPosOpen)
            CAIManager::Get()->SnapSelectionPoint(&snapped, &e.edge, e.closest, e.code, &e.vertex, &snapped, nullptr,
                                                  nullptr);
        origin = snapped;
        if (second) origin = origin + position.along * (Len(offset) * CAITuning::Get()->formationLineformationspacing);
        position = CornerFirePosition::FromEdge(*d.edge, d.vertex, origin, target, second);
    }
    const float half = CAITuning::Get()->scanningMaxscanangle * 0.5f;
    s.scanLimitLo = half;
    s.scanLimitHi = 6.2831855f - half;
    // MoveIntoFiringPosition 0x256538 uses the slot flag (+0xec bit 0)
    // for both animation and path arrivals. The first member kneels, and has clips of his own.
    const int arrival = second ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT;
    if (CanUseCornerFireAnimation(s, d.vertex, *d.edge, target) && s.human->CornerFire((second ? 2 : 0) + left)) {
        position.destination = origin;
        CAIScannerScan(s, s.cacheEdge->InwardNormal() * -1.0f, false, true, true, false);
        s.SetStopPosture(arrival, false, true);
        position.facing = s.GetStopFacing();
        s.flags98 |= 0x8000;
        return;
    }
    auto path = std::make_unique<CAISoldierPathAction>();
    const auto feet = s.GetFeetPos();
    const Vec3 sector = scene::Normalize(target - origin);
    const auto* contact =
        s.threatTracker.ChooseThreatInArcFromPool(cosine, s, s.side != 0 || !s.ActiveTeam(), &sector, &origin);
    // MoveIntoFiringPosition 0x256538: without a contact (or a ray through the corner) the corner's own slot becomes
    // the origin (+0x58) too
    if (!contact || !ChooseCornerPos(*d.edge, contact->lastKnown)) origin = position.destination;
    const int move = ApproachPosture(feet, position.destination, target - feet);
    if (!path->Setup(0, s, position.destination, position.facing, move, arrival, 0, 0, false, nullptr, 0)) {
        Finish(true);
        return;
    }
    AddSubAction(std::move(path));
    s.flags98 |= 0x8200;
    // 0x25736c uses the full distance here, unlike the posture test.
    if (s.ShouldEngage() && Len(position.destination - feet) > 3.0f) {
        PointFireArgs args;
        args.standing = true;
        args.noScan = true;
        auto point = std::make_unique<CAISoldierPointFireAction>();
        if (point->Setup(s, target, 0, args)) AddSubAction(std::move(point));
    }
}

// Update 0x258e90.
bool CAISoldierCornerFireAction::Update(float dt) {
    if (!CAICompoundAction::Update(dt)) return false;
    if (waitUpdates > 0) {
        --waitUpdates;
        return true;
    }
    auto& s = *actor.soldier;
    auto* body = s.human;
    if (!body || !body->weapons[0] || s.IsDeadOrKnockedOut()) {
        Finish(true);
        return false;
    }
    if (recheckDelay > 0 && !body->IsMoving()) recheckDelay -= dt;
    // 0x259540: idle and not moving within 0.3 m of the origin sets +0xec bits 2 and 12 (the target shift below)
    const bool atOrigin = body->IsIdle() && !(s.flags98 & 0x200) && s.CloseToPoint(origin, s.GetFeetPos(), 0.3f);
    if (atOrigin) targetShift = true;
    if (!(flags & kLateSetupDone)) {
        if (!orderEdge && !ready && !atOrigin) return true;
        ready = true;
    }
    // 0x258ffc / 0x259014 force discovery before the setup delay.
    // GetPartner 0x255b28 searches only the current team's own list.
    const auto candidates = CAIManager::Get()->GetHumanTargetList();
    s.threatTracker.Search(s, candidates);
    if (auto* team = s.ActiveTeam()) {
        auto* partner = team->leader;
        if (!second) {
            const auto& members = team->soldiers;
            const auto it = std::find_if(members.begin(), members.end(),
                                         [](const CAISoldier* member) { return member->role == 3; });
            partner = it == members.end() ? nullptr : *it;
        }
        if (partner) partner->threatTracker.Search(*partner, candidates);
    }
    if (!(flags & kLateSetupDone)) {
        delay -= dt;
        if (delay > 0 || !body->IsIdle()) return true;
        LateSetup();
        if (Finished()) return false;
    }
    if (targetShift && cornerEdge) SetTargetShift();  // 0x259098
    const auto& rules = *CRulesManager::Get();
    // 0x259098..0x2591a8: the contact in the sector from the held point (+0x58) towards the order's target
    const Vec3 sector = scene::Normalize(target - origin);
    const auto* threat =
        s.threatTracker.ChooseThreatInArcFromPool(cosine, s, s.side != 0 || !s.ActiveTeam(), &sector, &origin);
    s.SetFireSectorCone(cosine, sector);
    CAISoldier* contact = threat ? const_cast<CAISoldier*>(threat->target) : nullptr;
    const CVehicle* vehicle = threat ? threat->vehicle : nullptr;
    if (contact != lastActor || vehicle != lastVehicle) {
        lastActor = contact;
        lastVehicle = vehicle;
        CAIThreatTracker::RemoveFromAllAttackerLists(s);
    }
    // 0x259148: the contact a ducking soldier in cover (coverage 2 and more against this one)
    const bool coveredDucker = contact && contact->IsDucking() && rules.GetCoverage(*contact, s) > 1;
    const bool visible = threat && threat->Visible();
    // (before 0x25932c) a corner fires with the rounds (NextRound 0x19c750, staggered), not with the cover's SYNC_TIME
    const bool roundDue = rules.NextRound(round, dt, s, true, *CRandomManager::Get()->GetAIRand());
    const auto pressure = s.threatTracker.GetPressure();
    const bool wasSuppressed = suppressed;
    suppressed = s.UnderSuppression();
    const bool heavy = s.side != 0 && pressure.score >= 3;
    const auto& mods = heavy ? body->coverModifiers.engaged : body->coverModifiers.underFire;
    // HasShootPermission 0x24e318 and GetAttackWindow 0x19ce98
    const bool permitted = !(pressure.score && (s.flags98 & 0x100000)) && !(heavy && (s.flags98 & 0x1000000));
    const float attackWindow =
        permitted ? (heavy ? rules.attackwindowEngaged : rules.attackwindowUnderfire) + mods.attackWindow : 1.0f;
    // A queued corner clip still has its leading idle until SkipIdles runs.
    const bool idle = body->IsIdle() && (!subs.empty() || body->queue.size() == 1);
    // 0x25932c. Paired orders (+0xec bit 6) compare each axis of
    // the last contact after arrival. The timer also applies on a miss.
    if (phase > Moving && orderEdge && threat && recheckDelay <= 0 && body->IsIdle() &&
        !(s.flags98 & 0x200) && body->curWaypoint < 0) {
        const float tolerance = threat->target && threat->target->name == CalcStrCRC("truck_dude") ? 0.5f : 0.01f;
        const auto delta = threat->lastKnown - lastContact;
        if (std::fabs(delta.x) > tolerance || std::fabs(delta.y) > tolerance || std::fabs(delta.z) > tolerance) {
            if (ChooseCornerPos(*orderEdge, threat->lastKnown)) {
                if (second) s.SetPath({position.destination}, MOVE_RSH, body->GetIdlePosture(), position.facing, false);
                else s.SetStopFacing(position.facing);
            }
            recheckDelay = 1.0f;
        }
    }
    switch (phase) {
    case Approach:
    case Moving:
        if (!idle) phase = Moving;
        else if (s.CloseToPoint(position.destination, s.GetFeetPos(), 0.35f)) {
            // AddSubAction prepends the temporary point order to the path.
            if (subs.size() == 2 && !subs.front()->Finished()) subs.front()->Finish(true);
            if (phase == Moving) phase = Approach;
            else phase = s.IsUnderFire() ? BeginDuck : BeginWatch;
        } else if (subs.empty() || subs.back()->Finished()) {
            Finish(true);
            return false;
        }
        break;
    case Recover:
    case BeginDuck:
        if (s.side == 0 && IsStanding(s)) delay = 2 * s.CalcDesyncTime();
        if (phase == Recover) window = 2.0f;
        else window = pressure.score ? (heavy ? rules.ducktimeEngaged : rules.ducktimeUnderfire) + mods.duckTime : 0;
        shotDecay = 0;
        phase = Duck;
        break;
    case Duck:
        delay -= dt;
        if (delay <= 0) {
            CAIVOManager::Get()->Send({0xfaa68e30u, s.ActiveTeam(), &s, nullptr, {}});
            const int pinned = second ? (left ? IDLE_STD_SIGHT_PIN_L : IDLE_STD_SIGHT_PIN_R) : IDLE_KNL_SIGHT_PIN;
            const int duck = second ? (left ? IDLE_STD_SIGHT_OC_L : IDLE_STD_SIGHT_OC_R)
                                    : (left ? IDLE_KNL_SIGHT_OC_L : IDLE_KNL_SIGHT_OC_R);
            const int posture = suppressed ? pinned : duck;
            if (body->GetIdlePosture() != posture) s.SetStopPosture(posture, false, true);
            else if (idle) phase = Down;
        }
        break;
    case Down:
        window -= dt;
        if (body->weapons[0]->OutOfAmmo()) break;
        if (suppressed && !wasSuppressed) phase = BeginDuck;
        else if (!suppressed && window <= 0 && idle) {
            // State 2: two seconds more once the suppression ends; down again with +0x98 bit 22; up to watch a
            // contact in sight, out from the corner for any other
            if (wasSuppressed) phase = Recover;
            else if (s.flags98 & 0x400000) phase = BeginDuck;
            else phase = visible ? BeginWatch : BeginRaise;
        }
        break;
    case BeginRaise:
    case BeginWatch:
        if (s.side == 0 && IsStanding(s)) delay = CRandomManager::Get()->GetAIRand()->GetRandFloat() * 0.5f;
        window = attackWindow;
        decayArmed = false;
        if (phase == BeginRaise) {
            shotDecay = 0;
            phase = Raise;
            break;
        }
        if (cornerEdge) {
            // the soldier's cover point (+0xc4) moves half a metre along the corner edge (towards v1; towards v2 on
            // the left side)
            const Vec3 run = cornerEdge->v2 - cornerEdge->v1;
            const float length = std::sqrt(scene::Dot(run, run));
            const Vec3 offset = run * (length != 0.0f ? 1.0f / length : 0.0f) * -0.5f;
            s.coverOffset = left ? offset * -1.0f : offset;
        }
        phase = Watch;
        break;
    case Raise:
        delay -= dt;
        if (delay <= 0) {
            const int posture = second ? (left ? IDLE_STD_SIGHT_SHIFT_L : IDLE_STD_SIGHT_SHIFT_R)
                                       : (left ? IDLE_KNL_SIGHT_SHIFT_L : IDLE_KNL_SIGHT_SHIFT_R);
            if (body->GetIdlePosture() != posture) {
                s.SetStopPosture(posture, false, true);
                break;
            }
            // 0x259908: ready to shoot (ReadyToShoot 0x11daa0) wins over the way down
            if (suppressed || body->weapons[0]->OutOfAmmo()) phase = BeginDuck;
            if (body->IsSighted()) phase = BeginWatch;
        }
        break;
    case Watch: {
        // (Setup's seventh argument, +0x34: the least time to hold the corner, copied to +0x38 on the way here. Every
        // caller passes 0)
        delay -= dt;
        if (delay > 0) break;
        window -= dt;
        auto& weapon = *body->weapons[0];
        if (suppressed || weapon.OutOfAmmo()) {
            phase = BeginDuck;
            break;
        }
        // 0x259d78..0x259df8: a suppressing order (+0xec bit 8) keeps firing through the attack window (no
        // NeedToDuck / GetAttackWindow round); only UnderSuppression and the empty weapon above send it down
        if (window <= 0 && !suppressOrder) {
            if (s.threatTracker.HasActiveAttacker()) {
                const float base = heavy ? rules.duckchanceEngaged : rules.duckchanceUnderfire;
                const float chance = pressure.score ? base + mods.duckChance : 0;
                if ((pressure.score && (s.flags98 & 0x400000)) ||
                    CRandomManager::Get()->GetAIRand()->GetRandFloat() * 100.0f < chance) {
                    phase = BeginDuck;
                    break;
                }
            }
            window = attackWindow;
            break;
        }
        if (s.FratricideRisk(false)) break;
        const bool shifted = unsigned(body->GetIdlePosture() - IDLE_KNL_SIGHT_SHIFT_L) <= 3u;
        if (!shifted) s.SetStopPosture(IsStanding(s) ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT, false, true);
        Vec3 point = threat ? threat->lastKnown : target;
        Vec3 aim;
        if (!threat && s.IsSpecialRushing()) {
            s.ScanNone();
            aim = s.GetCurrFacing();
        } else {
            aim = scene::Normalize(point - s.GetWorldPos());
            CAIScannerScan(s, aim, false, !shifted, false, false);
        }
        const bool lostSight = threat && (!visible || coveredDucker);
        // 0x25a0b0: a US soldier keeps firing at a lost or covered ducking contact only while his shot decay lasts
        // (not with a suppressing order, a suppressive bullet type or +0x98 bit 21)
        const bool allowed = s.side == 1 || suppressOrder || bullet == 2 || !threat ||
                             ((s.flags98 >> 21) & 1) || !lostSight || shotDecay > 0;
        if (allowed && roundDue && permitted && targetShift && !s.IsAtEase() && body->world && weapon.muzzle >= 0) {
            // 0x25a150..0x25a1c8: a suppressing order fires wherever the muzzle has a line to the point (HaveLOS,
            // vtable 0xa4), otherwise the contact must be visible from the muzzle
            const Vec3 muzzle = body->world->World(weapon.muzzle).Translation();
            if ((suppressOrder && s.HaveLOS(point, muzzle, false, true)) ||
                (threat && threat->VisibleFromPos(muzzle))) {
                // 0x25a234: the round is lost while the weapon does not point there yet
                const Vec3 off = body->GetCurTweakDirection() - aim;
                if (!(std::fabs(off.x) <= 0.05f && std::fabs(off.y) <= 0.05f && std::fabs(off.z) <= 0.05f)) break;
                if (contact) contact->TweakShootPos(point, &s);
                else if (vehicle) TweakShootPos(*vehicle, point);
                // 0x25a33c: the suppression burst with +0xec bit 8 or a suppressive bullet type (+0xc0 == 2), else
                // the point burst
                const int burst =
                    !suppressOrder && bullet != 2 ? rules.firingPointBurstsize : rules.firingSuppressionBurstsize;
                body->FireGun(s.ChooseROF(), point, burst, 0, contact, threat && !visible, vehicle);
            } else if (!shifted) {
                phase = BeginRaise;  // 0x25a51c: the wall is in the muzzle's way: out from the corner
                break;
            }
        }
        // 0x25a3d0: losing sight after having it starts the decay
        if (decayArmed && lostSight) {
            shotDecay = s.ChooseShotDecayTime();
            decayArmed = false;
        }
        if (shotDecay > 0) shotDecay -= dt;
        if (threat && !lostSight) decayArmed = true;
        // 0x25a4d0: no contact, or none with a line from the eye: out from the corner, once
        if ((!threat || !s.HaveLOS(threat->lastKnown, SoldierEyePos(&s), false, true)) && !shifted) phase = BeginRaise;
        break;
    }
    }
    return !Finished();
}

// SetTargetShift 0x258300: the soldier's aim offset (+0x114) from its eye (GetEyePos(false)) to the corner at eye
// height: the vertex (+0x74) back by half the edge direction (+0x64, pointing from the vertex along the edge) and out
// by 0.1 along (-dz, 0, dx) of the edge's unit v1 -> v2. (The GetIdlePosture call before the store has no effect.)
void CAISoldierCornerFireAction::SetTargetShift() {
    auto& s = *actor.soldier;
    const Vec3 eye = SoldierEyePos(&s);
    const Vec3 along = position.along;
    Vec3 point{cornerVertex.x + along.x * -0.5f, eye.y + along.y * -0.5f, cornerVertex.z + along.z * -0.5f};
    const Vec3 edge = scene::Normalize(cornerEdge->v2 - cornerEdge->v1);
    const Vec3 out{-edge.z * 0.1f, 0.0f * 0.1f, edge.x * 0.1f};
    point = point + out;
    s.aimOffset = point - SoldierEyePos(&s);
}

void CAISoldierCornerFireAction::Finish(bool cancelled) {
    if (Finished()) return;
    CAICompoundAction::Finish(cancelled);
    auto& s = *actor.soldier;
    if (s.human) {
        if (auto* weapon = s.human->weapons[0]) {
            weapon->fireMode = 0;
            weapon->bulletType = 1;
        }
        s.human->reloadTrigger = -1;
    }
    const float full = CAITuning::Get()->scanningMaxscanangle;
    s.scanLimitLo = full;
    s.scanLimitHi = 6.2831855f - full;
    s.flags98 &= ~uint64_t(0x8200);
    s.cornerRating = false;  // 0x258670 +0x58 &= ~8
    s.coverRadius = 0;       // +0x104
    s.CancelFireSectorCone();
    CAIThreatTracker::RemoveFromAllAttackerLists(s);
    s.coverOffset = {};      // +0xc4
    s.aimOffset = {};        // +0x114
}

bool CAISoldierEquipStationaryAction::Setup(CAISoldier& s, uint32_t weaponName, bool walkTo) {
    if (!CAICompoundAction::Setup({&s, nullptr}, 0, 0)) return false;
    weapon = CPropManager::Get()->FindStationaryWeapon(weaponName);
    walk = walkTo;
    if (!weapon || !s.human) return false;
    flags |= kWaitLateSetup;
    return true;
}

void CAISoldierEquipStationaryAction::LateSetup() {
    CAIAction::LateSetup();
    auto& s = *actor.soldier;
    const Vec3 position = weapon->GetGunnerPosition();
    const Vec3 orientation = weapon->GetGunnerOrientation();
    s.human->crewServe = weapon;
    if (!walk) {
        if (s.human->world) s.human->SetInitialPosition(*s.human->world, position);
        s.human->SetOrientation(orientation);
        s.human->SetIdlePosture(IDLE_GNR);
        return;
    }
    auto path = std::make_unique<CAISoldierPathAction>();
    if (path->Setup(0, s, position, orientation, 1, IDLE_GNR, 0, 0, false, nullptr, 0)) AddSubAction(std::move(path));
}

bool CAISoldierEquipStationaryAction::Update(float dt) {
    if (!(flags & kLateSetupDone)) LateSetup();
    if (!CAICompoundAction::Update(dt)) return false;
    return !Finished();
}

bool CAISoldierUseCoverAction::Setup(CAISoldier& s, const Vec3& point, bool fixedTarget) {
    if (!s.human || !CAISequenceAction::Setup({&s, nullptr}, 0, 0)) return false;
    target = point;
    bits = 0x65;  // point mode, skip relocation, first selection, explicit point
    if (fixedTarget) bits |= 0x80;  // CStatic path or locator
    flags |= kWaitLateSetup;
    cflags |= 2;
    return true;
}

void CAISoldierUseCoverAction::LateSetup() {
    CAIAction::LateSetup();
    auto& s = *actor.soldier;
    if (auto* w = s.human->weapons[0]) w->fireMode = 3;
    s.flags98 |= 0x8000;
}

bool CAISoldierUseCoverAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    auto& s = *actor.soldier;
    if (!s.human || s.IsDeadOrKnockedOut()) {
        Finish(true);
        return false;
    }
    if (!(flags & kLateSetupDone)) LateSetup();
    if (state == 0) {
        if (s.human->IsIdle()) state = 3;
    } else {
        const auto* contact = s.threatTracker.ChooseThreat();
        const Vec3 point = contact ? contact->lastKnown : target;
        const int coverage = CRulesManager::Get()->GetCoverage(s.GetFeetPos(), point, &s, nullptr);
        const bool covered = coverage >= 2;
        static const bool devRounds = fsw::DevSwitch("FSW_DEV_ROUNDS") != nullptr;  // dev only (firehook.py --cover's C)
        if (devRounds)
            MMI::BootLog("cover: v=%u soldier %08x coverage %d feet %.2f %.2f target %.2f %.2f",
                         unsigned(MMI::BOLTVBlankCount), s.name, coverage, s.GetFeetPos().x, s.GetFeetPos().z, point.x,
                         point.z);
        if ((bits & 0x10) && covered != bool(bits & 8) && !subs.empty() && !subs.front()->Finished())
            subs.front()->Finish(true);
        if (covered) bits |= 0x18;
        else bits &= ~8u;
        if (subs.empty() || subs.front()->Finished()) {
            subs.clear();
            if (!covered && (bits & 0x30)) {
                auto child = std::make_unique<CAISoldierPointFireAction>();
                if (!child->Setup(s, point, 0, PointFireArgs{})) {
                    state = 0;
                    return CAISequenceAction::Update(dt);
                }
                AddSubAction(std::move(child));
            } else {
                CAICellmap::EdgeData edge;
                CAICellmap::Get()->GetEdgeDataNearPoint(s.GetFeetPos(), nullptr, nullptr, &edge);
                // 0x268a68: with no edge near the feet the low-wall test fails and the corner fire child is used.
                std::unique_ptr<CAIAction> child;
                if (edge.edge && (edge.edge->IsLowWall() || (edge.edge->typeBits & 0x20))) {
                    auto wall = std::make_unique<CAISoldierCoverFireAction>();
                    if (wall->SetupStatic(s, point, s.GetFeetPos(), false, bits & 0x80)) child = std::move(wall);
                } else {
                    auto corner = std::make_unique<CAISoldierCornerFireAction>();
                    if (corner->Setup(s, point)) child = std::move(corner);
                }
                if (!child) {
                    state = 0;
                    return CAISequenceAction::Update(dt);
                }
                AddSubAction(std::move(child));
            }
            s.flags98 |= 0x8000;
            bits &= ~0x20u;
        }
    }
    return CAISequenceAction::Update(dt);
}

void CAISoldierUseCoverAction::Finish(bool cancelled) {
    if (Finished()) return;
    CAICompoundAction::Finish(cancelled);
    auto& s = *actor.soldier;
    if (s.human && s.human->weapons[0]) s.human->weapons[0]->fireMode = 0;
    s.flags98 &= ~uint64_t(0x8000);
}

// CAITeam::Idle 0x251c70, IsBusyDeepPF 0x252c20. A finished action
// may still be on the actor list until the next manager update.
void CAIManager::UseQueuedFireAction(const CAITeam& team, bool reacting) {
    if (!HaveQueuedFireAction(team)) return;
    // A collective reaction consumes the queued order even while individual
    // reactions are running. The ordinary idle pass waits for them.
    if (!reacting) {
        const auto busy = [](const CAIAction& action) {
            return !action.Finished() && !(action.flags & CAIAction::kBackground);
        };
        for (const auto* action : team.actions)
            if (busy(*action)) return;
        for (const auto* member : team.soldiers)
            if (member->buddy)
                for (const auto* action : member->buddy->actions)
                    if (busy(*action)) return;
        for (const auto* member : team.soldiers)
            for (const auto* action : member->actions)
                if (busy(*action)) return;
    }
    auto order = *m_queuedFire;
    // +0x580 bit 0 at 0x2996f8 bypasses the same queue test as
    // MFireOrder::busy at 0x29e238, even if a move is still active.
    order.busy = true;
    m_queuedFire.reset();
    HandleFireOrder(order);
}

// ---- CAIManager::HandleMsg(MFireOrder)

// HandleMsg(MFireOrder) 0x29e3a0: every taken order (queued behind a move, given to a bound, or a new team fire
// action) ends with the team leader's line, 0x7f865fdc for suppressing fire and 0x97f38bc7 for a fire point, then
// the acknowledgement 0x5d8e2787.
static void SendFireOrderLines(CAITeam& team, bool suppress) {
    auto* voice = CAIVOManager::Get();
    voice->Send({suppress ? 0x7f865fdcu : 0x97f38bc7u, &team, nullptr, nullptr, {}});
    voice->Send({0x5d8e2787u, &team, nullptr, nullptr, {}});
}

void CAIManager::HandleFireOrder(const MFireOrder& m) {
    CAITeam* t = GetTeamFromUI(m.team);
    if (!t || !t->leader) return;
    auto* voice = CAIVOManager::Get();
    if (m.type == 1 && ((t->leader->flags98 >> 21) & 1)) {
        voice->Send({0x42941681u, t, nullptr, nullptr, {}});  // the refusal
        return;
    }
    bool corner = false;
    if (!GetFireActionPtr(t)) corner = IsCornerFire(t->leader, m.box, m.type == 1);
    if (!corner) {
        // 0x29e038 allows a corner order through this check.
        if (!(t->flags200 & 0x200) || IsUnderSuppressionDeep(*t)) {
            voice->Send({0xd57a32a8u, t, nullptr, nullptr, {}});
            return;
        }
    }
    m_queuedFire.reset();
    // GetBoundActionPtr 0x252ec0 selects the first live bound.
    CAITeamMoveFormationAction* bound = nullptr;
    for (auto* action : t->actions) {
        auto* move = dynamic_cast<CAITeamMoveFormationAction*>(action);
        if (move && move->bound && !move->Finished()) {
            bound = move;
            break;
        }
    }
    // 0x29e238. IsBusy 0x28f9d0 and IsMoving 0x253208 need not
    // match the same action. Only the latter excludes finished orders.
    if (!m.busy) {
        const bool busy = std::any_of(t->actions.begin(), t->actions.end(), [](const auto* action) {
            return !(action->flags & CAIAction::kBackground);
        });
        if (busy && std::any_of(t->actions.begin(), t->actions.end(), [bound](const auto* action) {
                return !action->Finished() && action->IsMove() && action != bound;
            })) {
            m_queuedFire = m;
            SendFireOrderLines(*t, m.type == 1);
            return;
        }
    }
    if (bound && bound->SetNewArrivalTeamFireOrder(m.box, m.type == 1)) {
        SendFireOrderLines(*t, m.type == 1);
        return;
    }
    if (!KillTeamActions(t)) return;  // 0x29e038, no replacement on refusal
    auto a = std::make_unique<CAITeamFireAction>();
    const bool ok = a->Setup(*t, m.type == 1, 0, m.box, true);
    AddAction(std::move(a), ok);
    if (!(t->flags200 & 0x20)) t->flags200 &= ~0x10u;
    SendFireOrderLines(*t, m.type == 1);
}

}  // namespace fsw::game
