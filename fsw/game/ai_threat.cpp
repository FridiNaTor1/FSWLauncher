#include "managers/cheat_code_manager.h"
#include "game/ai_threat.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "game/ai.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/objects.h"
#include "game/hud_cmd.h"
#include "game/hud_designators.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "game/target_cursor.h"
#include "game/weapon.h"

namespace fsw::game {
namespace {

using scene::Vec3;

constexpr float kLostRating = 1e20f;

bool IsActiveTarget(const CAISoldier& target) {
    return target.human && (target.actorFlags & 2) && !target.IsDeadOrKnockedOut();
}

bool IsActiveTarget(const CVehicle& target) {
    return !target.out && (target.actorFlags & 2) && target.world && target.node >= 0;
}

// CAISoldier::GetTargetPos 0x24a938 (vtable 0xe4), the point an observer at `from` (its world position: CAIThreat's
// constructor 0x23d928 and Update 0x23daa8) looks and aims at: the body centre (GetWorldPos) within RANGE_SHORT
// with a line of sight from it (HaveLOS 0x24ad70: not wide, particles), otherwise the eye (GetEyePos(false)) plus
// the aim offset +0x114 (CAISoldierCornerFireAction::SetTargetShift: the corner the soldier holds). `peek` reads the
// eye without touching the target's idle head cache (vehicle observers, see PeekSoldierEye).
Vec3 PeekSoldierEye(const CAISoldier& soldier);
Vec3 TargetPos(const CAISoldier& target, const Vec3& from, bool peek = false) {
    const Vec3 to = target.GetWorldPos();
    const Vec3 diff = to - from;
    if (std::sqrt(scene::Dot(diff, diff)) < CRulesManager::Get()->rangeShort && target.HaveLOS(from, to, false, true))
        return to;
    return (peek ? PeekSoldierEye(target) : SoldierEyePos(&target)) + target.aimOffset;
}

// Setup 0x240770 gives sides other than 0 and 1 a curiosity mask of 1.
// IsCuriousTo 0x24a848 tests the feet first. Evaluate 0x23dd38 then
// scores the target position against the observer's eye.
bool EvaluateCuriosity(CAIThreat& contact, const CAISoldier& observer) {
    const auto& target = *contact.target;
    if (observer.side == 0 || observer.side == 1 || target.side != 0 ||
        !observer.body || observer.IsDeadOrKnockedOut() || !IsActiveTarget(target)) return false;
    const Vec3 feet = target.GetFeetPos() - observer.GetFeetPos();
    if (scene::Dot(feet, feet) >= 25.0f) return false;
    contact.current = TargetPos(target, observer.GetWorldPos());
    const Vec3 delta = contact.current - SoldierEyePos(&observer);
    const float distanceSq = scene::Dot(delta, delta);
    if (distanceSq > 25.0f) return false;
    contact.lastKnown = contact.current;
    contact.rating = distanceSq * 1000.0f;
    return true;
}

// CAIThreat::Evaluate 0x23dd38 rejects a team member before scoring visibility.
bool Cloaked(int observerSide, const CAISoldier& target) {
    return observerSide == 1 && target.ActiveTeam() && CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::Cloak);
}

bool IsOpponent(const CAISoldier& observer, const CAISoldier& target) {
    if (!observer.human || observer.IsDeadOrKnockedOut() || !IsActiveTarget(target) ||
        Cloaked(observer.side, target)) return false;
    // Evaluate 0x23dd38: the target's IsHostileTo 0x24a640, its side in the observer's hostile mask (+0x44: the
    // side's default from CAIThreatTracker::Setup, or a behaviour's SetThreatMask)
    return target.IsHostileTo(observer);
}

struct Sight {
    float distance;
    bool close, inSight, clear;
};

Sight CheckSight(const CAISoldier& observer, Vec3 eye, Vec3 end, const Vec3* glanceDir, bool locked,
                 bool newContact) {
    const Vec3 delta = end - eye;
    const float distance = std::sqrt(scene::Dot(delta, delta));
    const CAITuning& tuning = *CAITuning::Get();
    const CRulesManager& rules = *CRulesManager::Get();
    const Vec3 flatDelta = scene::Normalize({delta.x, 0, delta.z});
    const Vec3 facing = glanceDir ? *glanceDir : (observer.side == 0 ? observer.scanDir : observer.GetCurrFacing());
    const bool close = distance < rules.rangeShort;
    const bool inSight = close || (distance <= observer.scanFov &&
                                  (locked || scene::Dot(facing, flatDelta) >= observer.fovDot.value_or(tuning.scanningFovdot)));
    const bool shotClear = close || ((inSight || !newContact) &&
                                    !CPhysicsManager::TraceLine(end, eye, nullptr, nullptr, true, false));
    return {distance, close, inSight, shotClear};
}

// Vehicle visibility is sampled separately from soldier Idle. Use the
// current head position without choosing which frame populates the
// soldier's idle cache (GetHeadPos 0x1088a0).
Vec3 PeekSoldierEye(const CAISoldier& soldier) {
    const auto head = (soldier.body ? soldier.body : soldier.human)->PeekHeadPos();
    return {head.x, soldier.GetFeetPos().y + 1.9f, head.z};
}

// CAIVehicle::GetTargetPos 0x49b520 calls GetEyePos 0x49b5b8.
bool SeeVehicle(const CAISoldier& observer, const CVehicle& vehicle, const Vec3* eye, const Vec3* direction,
                bool recent) {
    if (observer.side != 0 || !observer.human || observer.IsDeadOrKnockedOut() ||
        vehicle.side != 1 || vehicle.out || !(vehicle.actorFlags & 2) || !vehicle.world || vehicle.node < 0)
        return false;
    const Vec3 end = vehicle.world->World(vehicle.node).Translation() + Vec3{0, 2, 0};
    const auto from = eye ? *eye : PeekSoldierEye(observer);
    const auto sight = CheckSight(observer, from, end, direction, recent, true);
    return sight.inSight && sight.clear;
}

float AttackScore(const CAISoldier& actor);

bool Evaluate(CAIThreat& contact, const CAISoldier& observer, float dt, bool newContact, bool locked,
              const Vec3* glanceEye = nullptr, const Vec3* glanceDir = nullptr) {
    const CAISoldier& target = *contact.target;
    // 0x23e1a8: the observer's GetEyePos(true), its eye plus its own aim offset (+0x114)
    const Vec3 eye = glanceEye ? *glanceEye : SoldierEyePos(&observer) + observer.aimOffset;
    // the target position (+0) the constructor or Update set with GetTargetPos
    const Vec3 end = contact.current;
    const auto [distance, close, inSight, shotClear] = CheckSight(observer, eye, end, glanceDir, locked, newContact);
    const auto& tuning = *CAITuning::Get();
    const auto& rules = *CRulesManager::Get();
    // CAIThreat::Update 0x23daa8 counts the lost timer (+0x44) down to 0 before Evaluate, which drops a lost contact
    // whose time is out (rating 0) before it looks at the target again
    if (!newContact && contact.lost) {
        contact.timeLeft = std::max(0.0f, contact.timeLeft - dt);
        if (contact.timeLeft == 0) return false;
    }
    contact.directLOS = shotClear;
    if (inSight && shotClear) {
        contact.lastKnown = end;
        contact.timeLeft = 0;
        contact.lost = contact.unselectable = false;  // +0x60 &= ~3
    } else {
        // a new contact out of sight is not added unless it is the recent attacker
        if (newContact && !locked) return false;
        if (contact.lost) {
            // still lost: selectable (+0x60 bit 1 clear) only while its last known position is in view from the eye
            // (VisibleFromPos 0x23dc60; a contact found by a glance, bit 4, skips that) and the target is not in
            // the open against the observer (coverage 1); otherwise rated 1e20 at the end of the list
            if ((!contact.peeking && !contact.VisibleFromPos(eye)) || rules.GetCoverage(target, observer) == 1) {
                contact.rating = kLostRating;
                contact.unselectable = true;
                return true;
            }
            contact.unselectable = false;
        } else {
            // just lost (+0x60 |= 1): the last known position stays where it was last seen, the lost timer starts
            contact.lost = true;
            contact.timeLeft = tuning.threatTimetotracklosttarget;
        }
    }
    // The rating (+0x50, lower first; CAIThreatTracker::ChooseThreat 0x240fe8 takes the head of the sorted list),
    // the end of 0x23dd38: the whole metres, x0.1 when the observer has no cover against the target, the
    // target's cover against the observer (1 none x0.0001, 2 x2, 3 x4, 4 x8)
    const int ownCover = rules.GetCoverage(observer, target);
    const int targetCover = rules.GetCoverage(target, observer);
    constexpr float coverageWeights[] = {1.0f, 0.0001f, 2.0f, 4.0f, 8.0f};
    if (observer.cornerRating) {
        // an OPFOR at a corner (observer +0x58 bit 3, CAISoldierCornerFireAction): the corner edge's normal (+0x4c)
        // dotted with the flat direction from its own eye to the last known position, so the contacts out along the
        // normal's opposite side come first
        const Vec3 own = SoldierEyePos(&observer);
        const Vec3 flat = scene::Normalize({contact.lastKnown.x - own.x, 0, contact.lastKnown.z - own.z});
        contact.rating = scene::Dot(observer.cornerNormal, flat);
    } else {
        contact.rating = std::floor(distance);
    }
    // x100 without a direct line from the target to the eye (+0x3c; only a lost contact gets here without one)
    if (!contact.directLOS) contact.rating *= 100.0f;
    if (ownCover == 1) contact.rating *= 0.1f;
    contact.rating *= coverageWeights[std::clamp(targetCover, 0, 4)];
    // an OPFOR observer: a target on the move without its weapon raised (CHuman::IsMoving 0x108d10, not
    // CSoldier::IsSighted 0x118940) x100000, so a squad running between covers is passed over for the soldiers
    // that stand and fight (SoldiersUnderFire's courtyard OPFOR keep firing at NPCSoldier2 while the player's team
    // runs in; PCSX2: Alpha on the move rated 340 at 34 m, NPCSoldier2 in cover 136 at 17 m)
    if (observer.side == 1 && target.human && target.human->IsMoving() && !target.human->IsSighted())
        contact.rating *= 100000.0f;
    // a US observer: a target with the WLD soldier flag of +0x98 bit 23 x0.01. Another side under heavy fire
    // (CRulesManager::UnderHeavyFire 0x19d5f8, as the cover fire's) with a direct line to a fully covered target that
    // is one of its attackers (CAISoldier::HaveAttacker 0x2492c8): / (GetAttackScore 0x19cc10 cubed x1000)
    bool preferred = true;
    if (observer.side != 0 && targetCover == 4 && shotClear && observer.threatTracker.GetPressure().score >= 3) {
        const auto& attackers = observer.threatTracker.Attackers();
        if (std::any_of(attackers.begin(), attackers.end(), [&](const auto& a) { return a.source == &target; })) {
            const float score = AttackScore(target);
            contact.rating /= score * score * score * 1000.0f;
            preferred = false;
        }
    }
    if (preferred && (target.flags98 & 0x800000u)) contact.rating *= 0.01f;
    if (close) contact.rating *= 0.0001f;
    return true;
}

// CAIActor::IsHostileTo 0x28f8c0 (the vehicle's, called by Evaluate on the target): sides 2 never, else another side
bool HostileVehicle(const CAISoldier& observer, const CVehicle& vehicle) {
    return vehicle.side != 2 && observer.side != 2 && vehicle.side != observer.side;
}

// CAIThreat::Evaluate 0x23dd38 for a vehicle contact of a soldier that is not US (US soldiers keep vehicles in
// m_vehicles): the same sight and lost rules as a soldier contact at the vehicle's eye (CAIVehicle::GetTargetPos
// 0x49b520 -> GetEyePos 0x49b5b8, the root + 2 m), and the rating stays FLT_MAX (the constructor's): a vehicle comes
// after every rated soldier and leads the list only when no soldier is known (PCSX2 vehiclepal: OP_SideStreet0..2
// and the courtyard OPFOR hold the Bradley at 3.4e38 behind the squad; with Alpha knocked out be928455 cover-fires
// and ba5399e2 corner-fires 3-round bursts at VH_Bradley_01).
bool EvaluateVehicle(CAIThreat& contact, const CAISoldier& observer, float dt, bool newContact, bool locked,
                     const Vec3* glanceEye = nullptr, const Vec3* glanceDir = nullptr) {
    const CVehicle& vehicle = *contact.vehicle;
    if (!observer.human || observer.IsDeadOrKnockedOut() || !IsActiveTarget(vehicle) ||
        !HostileVehicle(observer, vehicle))
        return false;
    const Vec3 root = vehicle.world->World(vehicle.node).Translation();
    contact.current = root + Vec3{0, 2, 0};
    const Vec3 eye = glanceEye ? *glanceEye : SoldierEyePos(&observer);
    const auto sight = CheckSight(observer, eye, contact.current, glanceDir, locked, newContact);
    if (!newContact && contact.lost) {
        contact.timeLeft = std::max(0.0f, contact.timeLeft - dt);
        if (contact.timeLeft == 0) return false;
    }
    contact.directLOS = sight.clear;
    if (sight.inSight && sight.clear) {
        contact.lastKnown = contact.current;
        contact.timeLeft = 0;
        contact.lost = contact.unselectable = false;
    } else {
        if (newContact && !locked) return false;
        if (contact.lost) {
            // (the vehicle's coverage against the observer: the cover zones around its root)
            if ((!contact.peeking && !contact.VisibleFromPos(eye)) ||
                CRulesManager::Get()->GetCoverage(root, eye, nullptr, nullptr) == 1) {
                contact.rating = kLostRating;
                contact.unselectable = true;
                return true;
            }
            contact.unselectable = false;
        } else {
            contact.lost = true;
            contact.timeLeft = CAITuning::Get()->threatTimetotracklosttarget;
        }
    }
    contact.rating = FLT_MAX;
    return true;
}

CAIThreatPool* TeamPool(CAISoldier& observer) {
    return observer.ActiveTeam() ? &observer.ActiveTeam()->threatPool : nullptr;
}

int BaseAttackScore(uint32_t type) {
    switch (type) {
    case 0x215dff0fu: return 2;
    case 0xab99537cu: case 0x3d5c0e39u: case 0xe1ff9411u: return 4;
    case 0x8dea7abau: case 0x2b2b4a49u: case 0x44ee7983u: case 0x69f06a2cu:
    case 0xc6cf8dc3u: case 0xbdf93bb2u: case 0xe4e3865eu: return 1;
    default: return 5;
    }
}

// 0x19cc10, including the fractional modifier from CSoldier slot 27.
float AttackScore(const CAISoldier& actor) {
    const auto* equipped = actor.human ? actor.human->weapons[0] : nullptr;
    if (equipped && equipped->OutOfAmmo()) return 0;
    const float base = equipped ? BaseAttackScore(equipped->typeCrc) : 0;
    return actor.human ? base + actor.human->attackScoreModifier : base;
}

}  // namespace

// 0x24e430, null optional position as used by AssignThreats and CoverFire.
bool HaveSafeShotAt(const CAISoldier& actor, Vec3 point, const Vec3* position) {
    const Vec3 own = position ? *position : actor.GetFeetPos();
    Vec3 eye = SoldierEyePos(&actor);
    if (position) eye = {position->x, eye.y, position->z};
    if (!actor.HaveLOS(point, eye, false, true)) return false;
    if (actor.side != 0) return true;
    const Vec3 dir = scene::Normalize({point.x - own.x, 0, point.z - own.z});
    for (const auto* other : CAIManager::Get()->USSoldiers()) {
        if (other == &actor || !other->ShouldEngage()) continue;
        const Vec3 pos = other->GetWorldPos();
        const Vec3 delta = pos - own;
        if (scene::Dot(delta, delta) >= 4.5f * 4.5f) continue;
        if (scene::Dot(dir, scene::Normalize({delta.x, 0, delta.z})) > CAISoldier::GetFratricideDot(own, pos) - 0.1f &&
            actor.GetPostureHeight() <= other->GetPostureHeight()) return false;
    }
    return true;
}

bool CAISoldier::ActivateOpponent() {
    if (!human) return false;
    if (side != 1) {
        threatTracker.Clear(TeamPool(*this));
        SetSide(1);
    }
    threatTracker.SetThreatLock(false, nullptr);
    if (!(actorFlags & 2)) human->Activate();
    return true;
}

void CAISoldier::SetSide(int faction) {
    side = faction;
    hostileSides = faction == 0 ? 2 : faction == 1 ? 1 : 0;
}

bool CAISoldier::IsHostileTo(const CAISoldier& target) const {
    return side >= 0 && side < 16 && (target.hostileSides & (1u << side)) != 0;
}

CAIThreat* CAIThreatTracker::FindThreatByActor(const CAISoldier* soldier, const CVehicle* vehicle) {
    for (CAIThreat& contact : m_contacts)
        if (soldier ? contact.target == soldier : (vehicle && contact.vehicle == vehicle && !contact.target))
            return &contact;
    return nullptr;
}

bool CAISoldier::TakesFireFrom(const CAISoldier& shooter, int bulletType, float shortRange) const {
    return TakesFireFrom(shooter.side, shooter.GetWorldPos(), bulletType, shortRange);
}

bool CAISoldier::TakesFireFrom(int sourceSide, Vec3 source, int bulletType, float shortRange) const {
    if (flags98 & (uint64_t{1} << 29)) {
        const Vec3 offset = source - GetWorldPos();
        if (std::sqrt(scene::Dot(offset, offset)) > shortRange) return false;
    }
    return (sourceSide >= 0 && sourceSide < 16 && (hostileSides & (1u << sourceSide))) ||
           (flags98 & (uint64_t{1} << 10)) != 0 || (side == 2 && sourceSide == 0 && bulletType == 2);
}

// 0x23f588. Rebuild references from registered trackers after Split or Regroup.
void CAIThreatPool::Resync(const CAITeam& team) {
    m_contacts.clear();
    for (const auto* member : team.soldiers)
        if (member->ActiveTeam() == &team)
            for (const auto& contact : member->threatTracker.Contacts())
                if (contact.target) Add(contact);  // (vehicle contacts stay out of the pool)
    AssignThreats(team, false);
    m_dirty = false;
}

// 0x23f4c0. GetLOS temporarily freezes the current assignments.
void CAIThreatPool::Update(CAITeam& team) {
    // Contact changes and explicit requests from bound arrival and regroup
    // both set +0x34 bit 0. Keep either pending while GetLOS holds bit 2.
    if ((!m_dirty && !(team.flags13c & 1)) || (team.flags13c & 4)) return;
    AssignThreats(team, false);
    team.flags13c &= ~1u;
    m_dirty = false;
}

// 0x23fa60. SetArc on order setup bypasses the individual LOS checks.
void CAIThreatPool::AssignThreats(const CAITeam& team, bool force) {
    m_assignments.clear();
    if (!team.leader || team.soldiers.size() < 2 || m_contacts.empty()) return;
    const auto& arc = team.threatArc;
    auto inArc = [&](const CAIThreat& t, const CAISoldier* actor = nullptr) {
        if (!arc.on) return true;
        const Vec3 pos = actor && actor->human && actor->human->IsMoving() ? actor->GetWorldPos() : arc.pos;
        return scene::Dot(arc.dir, scene::Normalize(t.lastKnown - pos)) > arc.cosine;
    };
    for (const auto* actor : team.soldiers)
        m_assignments.push_back({actor, AttackScore(*actor)});
    std::stable_sort(m_assignments.begin(), m_assignments.end(),
                     [](const Assignment& a, const Assignment& b) { return a.score > b.score; });

    // Orient the sorting line halfway between the leader's lateral axis and
    // the line joining the two contacts farthest from the team centroid.
    const Vec3 center = team.GetCentroid();
    const CAIThreat* first = nullptr;
    const CAIThreat* second = nullptr;
    float far = -1, next = -1;
    for (const auto& entry : m_contacts) {
        const auto& t = entry.threat;
        if (!inArc(t)) continue;
        const Vec3 d = t.lastKnown - center;
        const float dist = scene::Dot(d, d);
        if (dist > far) {
            second = first;
            next = far;
            first = &t;
            far = dist;
        } else if (dist > next) {
            second = &t;
            next = dist;
        }
    }
    const Vec3 facing = team.leader->GetStopFacing();
    Vec3 axis{-facing.z, 0, facing.x};
    Vec3 start = team.leader->GetFeetPos() - axis * 50;
    start.y = 0;
    if (second) {
        auto pos = [](const CAIThreat* t) { return t->Visible() ? t->target->GetFeetPos() : t->lastKnown; };
        Vec3 span = pos(second) - pos(first);
        span.y = 0;
        span = scene::Normalize(span);
        if (scene::Dot(axis, span) < 0) span = span * -1;
        axis = (axis + span) * 0.5f;
        start = start - axis * 100;
        axis = scene::Normalize(axis);
    } else {
        start = start - axis * 1000000;
    }
    struct Ranked {
        const CAIThreat* threat;
        float distance;
        float total = 0;
    };
    std::vector<Ranked> ranked;
    for (const auto& entry : m_contacts) {
        const float along = scene::Dot(entry.threat.lastKnown - start, axis);
        ranked.push_back({&entry.threat, along * along});
    }
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const Ranked& a, const Ranked& b) { return a.distance < b.distance; });

    // First give each contact one member. Then fill scores below three,
    // remembering the last saturated contact if no other choice works.
    auto assign = [](Assignment& a, Ranked& r) {
        a.target = r.threat->target;
        r.total += a.score;
    };
    for (auto& r : ranked) {
        for (auto& a : m_assignments) {
            if (a.target || !inArc(*r.threat, a.observer)) continue;
            if (!force && !HaveSafeShotAt(*a.observer, r.threat->lastKnown)) continue;
            assign(a, r);
            break;
        }
    }
    for (auto& a : m_assignments) {
        if (a.target) continue;
        Ranked* pick = nullptr;
        const auto* h = a.observer->human;
        for (auto& r : ranked) {
            if (r.total >= 3 && &r != &ranked.back()) {
                pick = &r;
                continue;
            }
            if (!inArc(*r.threat, a.observer)) continue;
            if (force || a.observer->IsOhCrap() ||
                (h && (h->IsQueuedTrigger(9) || h->IsQueuedTrigger(10) || h->IsQueuedTrigger(11))) ||
                HaveSafeShotAt(*a.observer, r.threat->lastKnown)) {
                pick = &r;
                break;
            }
        }
        if (pick) assign(a, *pick);
    }
}

// Resolve by actor since the pool vector can be reordered or reallocated.
const CAIThreat* CAIThreatPool::GetAssignedThreat(const CAISoldier& observer) const {
    for (const auto& a : m_assignments) {
        if (a.observer != &observer || !a.target) continue;
        for (const auto& entry : m_contacts)
            if (entry.threat.target == a.target) return &entry.threat;
    }
    return nullptr;
}

void CAIThreatPool::Add(const CAIThreat& threat) {
    m_dirty = true;
    for (Contact& entry : m_contacts) {
        if (entry.threat.target != threat.target) continue;
        ++entry.references;
        return;
    }
    const auto it = std::upper_bound(m_contacts.begin(), m_contacts.end(), threat.rating,
                                     [](float rating, const Contact& entry) { return rating < entry.threat.rating; });
    m_contacts.insert(it, {threat, 1});
}

void CAIThreatPool::Refresh(const CAIThreat& threat) {
    for (Contact& entry : m_contacts) {
        if (entry.threat.target != threat.target) continue;
        const float rating = std::min(entry.threat.rating, threat.rating);
        const bool ratingChanged = rating != entry.threat.rating;
        entry.threat = threat;
        entry.threat.rating = rating;
        if (ratingChanged) {
            m_dirty = true;
            std::stable_sort(m_contacts.begin(), m_contacts.end(),
                             [](const Contact& a, const Contact& b) { return a.threat.rating < b.threat.rating; });
        }
        return;
    }
}

void CAIThreatPool::Remove(const CAISoldier* target) {
    for (auto it = m_contacts.begin(); it != m_contacts.end(); ++it) {
        if (it->threat.target != target) continue;
        m_dirty = true;
        if (--it->references == 0) m_contacts.erase(it);
        return;
    }
}

bool CAIThreatTracker::Knows(const CAISoldier& target) const {
    return std::any_of(m_contacts.begin(), m_contacts.end(),
                       [&target](const CAIThreat& contact) { return contact.target == &target; });
}

void CAIThreatTracker::Add(CAIThreat threat, CAIThreatPool* pool) {
    const auto it = std::upper_bound(m_contacts.begin(), m_contacts.end(), threat.rating,
                                     [](float rating, const CAIThreat& entry) { return rating < entry.rating; });
    m_contacts.insert(it, threat);
    if (pool) pool->Add(threat);
}

// CAISoldier::LogBullet 0x24bce0 and CHUDCmd::HandleMsg 0x1f4e38 (DispatchMsg<MBulletDetected>).
// The one-second facing exemption is independent of the scripted threat lock.
void CAIThreatTracker::Incoming(CAISoldier& observer, const CAISoldier& source, int type, float scale,
                                scene::Vec3 point) {
    Incoming(observer, {&source, type, point}, scale);
}

int CAIThreatTracker::Attacker::Side() const {
    return source ? source->side : vehicle->side;
}

void CAIThreatTracker::Incoming(CAISoldier& observer, Attacker event, float scale) {
    const int side = event.Side();
    // the source's IsHostileTo (vtable 0x3c) the observer: AddToBulletList 0x249398 (an entry of the same actor
    // takes the new point, type and scale and starts again: age 0)
    const bool hostile = side >= 0 && side < 16 && (observer.hostileSides & (1u << side));
    if (hostile) {
        auto it = std::find_if(m_attackers.begin(), m_attackers.end(), [&](const Attacker& a) {
            return a.source == event.source && a.vehicle == event.vehicle;
        });
        event.dropped = false;
        if (it == m_attackers.end()) m_attackers.push_back(event);
        else *it = event;
    }
    // a US soldier not muted (+0x98 bit 12) raises the micro event BulletDetected
    if (observer.side == 0 && !(observer.flags98 & 0x1000))
        CAIVOManager::Get()->MicroEvent(0x998a5163u, nullptr, &observer);
    const auto root = event.source ? event.source->GetWorldPos()
                                   : event.vehicle->world->World(event.vehicle->node).Translation();
    if (observer.TakesFireFrom(side, root, event.type, CRulesManager::Get()->rangeShort)) {
        m_recent = event.source ? &event.source->threatTracker : &event.vehicle->threatTracker;
        m_recentTime = 1;
        observer.AddStress(CAITuning::Get()->stressBulletdetected * scale);
    }
    // with self preservation allowed: +0x98 bit 5, which SelfPreservation 0x249538 reads and clears (it marks the
    // contact's +0x60 bit 2, which nothing reads); a round within 1.5 m of the feet then asks IsBusy of the soldier
    // and of his team, and drops the answers
    if (CAIManager::Get()->allowSelfPreservation && hostile) observer.flags98 |= 0x20;
    // DispatchMsg<MBulletDetected> to the HUD (CHUDCmd::HandleMsg 0x1f4e38), every local view's
    if (observer.team) coop::ForEachView([&] { CHUDCmd::Get()->HandleBulletDetected(observer, root); });
}

void CAIThreatTracker::PruneAttackers(const CAISoldier& observer) {
    std::erase_if(m_attackers, [&](const Attacker& a) {
        if (a.dropped) return true;
        const auto& known = a.source ? a.source->threatTracker.Contacts() : a.vehicle->threatTracker.Contacts();
        const auto it = std::find_if(known.begin(), known.end(), [&](const CAIThreat& t) {
            return t.target == &observer;
        });
        return it == known.end() || !it->Visible();
    });
}

// 0x240ee8, when an action changes contacts or finishes.
// RemoveFromBulletList 0x249328 marks the entries (age FLT_MAX); Idle drops them.
void CAIThreatTracker::RemoveFromAllAttackerLists(const CAISoldier& source) {
    for (auto* actor : CAIManager::Get()->GetHumanTargetList())
        for (auto& a : actor->threatTracker.m_attackers)
            if (a.source == &source) a.dropped = true;
}

// 0x19c9e0 and 0x24b350. NeedToDuck only tests the score against zero.
bool CAIThreatTracker::HasActiveAttacker() const {
    for (const auto& attacker : m_attackers) {
        auto* source = attacker.source;
        // a vehicle actor (no soldier) not out counts
        if (!source) {
            if (attacker.vehicle && !attacker.vehicle->out) return true;
            continue;
        }
        const auto* body = source->human;
        if (!body || source->IsDeadOrKnockedOut() || source->IsDucking() || !body->IsFiring()) continue;
        if (!body->IsQueuedTrigger(9) && !body->IsQueuedTrigger(10) && !body->IsQueuedTrigger(11)) return true;
    }
    return false;
}

// GetDefendScore 0x19cb18 and UnderSuppression 0x19d6c0 are
// independent. A suppressing contact need not reach the heavy threshold.
CAIThreatTracker::Pressure CAIThreatTracker::GetPressure() const {
    Pressure pressure;
    for (const auto& a : m_attackers) {
        if (!a.source) {
            // a vehicle actor not out: GetAttackScore of its weapon (CAIVehicle::GetWeapon, CVehicle +0x250)
            if (!a.vehicle || a.vehicle->out) continue;
            pressure.hasAttacker = true;
            pressure.suppressed |= a.type == 2;
            if (const uint32_t item = a.vehicle->EffectItem()) pressure.score += float(BaseAttackScore(item));
            continue;
        }
        if (!a.source->human || a.source->IsDeadOrKnockedOut()) continue;
        const auto* equipped = a.source->human->weapons[0];
        if (!equipped || equipped->OutOfAmmo()) continue;
        pressure.hasAttacker = true;
        pressure.suppressed |= a.type == 2;
        pressure.score += AttackScore(*a.source);
    }
    return pressure;
}

int CAIThreatTracker::FireStatus() const {
    const auto p = GetPressure();
    return p.suppressed ? 3 : p.score >= 3 ? 2 : p.score > 0 ? 1 : 0;
}

void CAIThreatTracker::Search(CAISoldier& observer, const std::vector<CAISoldier*>& candidates) {
    SearchFrom(observer, candidates, nullptr, nullptr);
}

// 0x2408d0. The virtual eye is scoped to this search. Teammates still use their own eyes.
void CAIThreatTracker::GlanceFromPos(CAISoldier& observer, const std::vector<CAISoldier*>& candidates,
                                     const scene::Vec3& eye, const scene::Vec3& direction) {
    SearchFrom(observer, candidates, &eye, &direction);
}

// CAIThreat::VisibleFromPos 0x23dc60 traces toward the vehicle eye without particles.
void CAIThreatTracker::Update(const CVehicle& observer, const Vec3& eye, bool discover) {
    if (observer.out || !(observer.actorFlags & 2)) {
        m_contacts.clear();
        return;
    }
    if (!discover && m_contacts.empty()) return;
    // Evaluate calls the target's IsHostileTo. Against a vehicle even
    // a soldier (0x24a640) delegates to CAIActor (0x28f8c0).
    const auto hostile = [&](int side) {
        return side != 2 && observer.side != 2 && side != observer.side;
    };
    const Vec3 own = observer.world && observer.node >= 0 ? observer.world->World(observer.node).Translation() : eye;
    auto evaluate = [&](CAIThreat& contact) {
        Vec3 point;
        if (contact.vehicle) {
            const auto& target = *contact.vehicle;
            if ((m_orderTarget && m_orderTarget != target.actorName) || !IsActiveTarget(target) ||
                !hostile(target.side)) return false;
            // GetTargetPos 0x49b520 delegates to GetEyePos 0x49b5b8.
            point = target.world->World(target.node).Translation() + Vec3{0, 2, 0};
        } else {
            const auto* target = contact.target;
            if ((m_orderTarget && m_orderTarget != target->name) || !IsActiveTarget(*target) ||
                !hostile(target->side) || Cloaked(observer.side, *target)) return false;
            // CAIThreat::Update 0x23daa8 / the constructor 0x23d928: the target's GetTargetPos (CAISoldier 0x24a938)
            // from the observer's GetWorldPos (CAIVehicle 0x49b570: the vehicle's origin), so the body centre up
            // close and otherwise the eye plus the corner aim offset +0x114
            point = TargetPos(*target, own, true);
        }
        const auto diff = point - eye;
        const float distanceSq = scene::Dot(diff, diff);
        if (distanceSq > 10000.f * 10000.f || // GetFOVDistance 0x49b650
            CPhysicsManager::TraceLine(point, eye, nullptr, nullptr, false, false)) return false;
        contact.current = contact.lastKnown = point;
        contact.directLOS = true;
        // Evaluate 0x23dd38 skips soldier coverage for vehicle observers
        // and rounds the distance down to a multiple of ten. InsertSorted
        // 0x499028 leaves earlier contacts ahead within the same band.
        const float distance = std::sqrt(distanceSq);
        contact.rating = std::floor(distance / 10.f) * 10.f;
        return contact.rating != 0;
    };
    // Tracker Update 0x240950 gates discovery only. Update 0x23daa8
    // re-evaluates known contacts even on another actor's turn.
    std::erase_if(m_contacts, [&](CAIThreat& contact) { return !evaluate(contact); });
    std::stable_sort(m_contacts.begin(), m_contacts.end(),
                     [](const CAIThreat& a, const CAIThreat& b) { return a.rating < b.rating; });
    if (!discover) return;
    // Update 0x240b88 calls Spot (0x23ed10) on acquisition. A script
    // can consume Detected while the contact remains in the tracker.
    for (const auto* target : CAIManager::Get()->GetHumanTargetList()) {
        if (Knows(*target)) continue;
        CAIThreat contact{target, {}, {}};
        if (!evaluate(contact)) continue;
        Add(contact, nullptr);
        target->human->detected = true;
    }
    // GetTargetList 0x29dd38 visits vehicles after humans.
    for (auto* vehicle : CAIManager::Get()->GetVehicleTargetList()) {
        if (vehicle == &observer || std::any_of(m_contacts.begin(), m_contacts.end(),
                [vehicle](const CAIThreat& c) { return c.vehicle == vehicle; })) continue;
        CAIThreat contact{};
        contact.vehicle = vehicle;
        if (!evaluate(contact)) continue;
        Add(contact, nullptr);
        vehicle->detected = true;
    }
}

void CAIThreatTracker::SearchFrom(CAISoldier& observer, const std::vector<CAISoldier*>& candidates,
                                  const scene::Vec3* eye, const scene::Vec3* direction) {
    CAIThreatPool* pool = TeamPool(observer);
    // GetTargetList 0x29dd38 also includes vehicles.
    if (!m_lockEnabled && observer.side == 0) {
        for (auto* vehicle : CAIManager::Get()->GetVehicleTargetList())
            if (std::find(m_vehicles.begin(), m_vehicles.end(), vehicle) == m_vehicles.end() &&
                SeeVehicle(observer, *vehicle, eye, direction, m_recent == &vehicle->threatTracker)) {
                vehicle->detected = true;
                m_vehicles.push_back(vehicle);
            }
    }
    for (const CAISoldier* target : candidates) {
        if (!Accepts(target)) continue;
        CAIThreat contact{target, {}, {}};
        if (EvaluateCuriosity(contact, observer)) {
            if (std::none_of(m_curiosities.begin(), m_curiosities.end(),
                             [target](const CAIThreat& c) { return c.target == target; }))
                m_curiosities.push_back(contact);
            continue;
        }
        if (!IsOpponent(observer, *target) || Knows(*target)) continue;
        const bool recent = m_recent == &target->threatTracker;
        // (Update 0x240950 with its glance flag marks the contacts a glance finds)
        contact.peeking = eye != nullptr;
        // the constructor 0x23d928: current and last known = GetTargetPos from the observer's world position
        contact.current = contact.lastKnown = TargetPos(*target, observer.GetWorldPos());
        if (!Evaluate(contact, observer, 0, true, m_locked == target || recent, eye, direction)) continue;
        // Update 0x240a94: a new contact who is the recent shooter (+0x14 while +0x18 runs) raises the macro event
        // 0xd8bbb974 for the observer (GetSoldierPtr) and his team (GetTeam) before it is added
        if (recent) CAIVOManager::Get()->Send({0xd8bbb974u, observer.team, &observer, nullptr, {}});
        Add(contact, pool);
        // ShareThreat (0x241580) suppresses the voice event if another team member knows this contact.
        const bool teamAware = observer.ActiveTeam() &&
            std::any_of(observer.ActiveTeam()->soldiers.begin(), observer.ActiveTeam()->soldiers.end(),
                        [&](const CAISoldier* teammate) {
                            return teammate != &observer && teammate->threatTracker.Knows(*target);
                        });
        if (!teamAware) {
            target->human->detected = true; // CAIThreat::Spot 0x23ed10
            CAIVOManager::Get()->SendSighting(observer, *target, contact.lastKnown);
        }
        if (!observer.ActiveTeam()) continue;
        for (CAISoldier* teammate : observer.ActiveTeam()->soldiers) {
            CAIThreatTracker& tracker = teammate->threatTracker;
            if (teammate == &observer || !(teammate->actorFlags & 2) || teammate->experience == 0 ||
                !IsOpponent(*teammate, *target) ||
                !tracker.Accepts(target) || tracker.Knows(*target)) continue;
            CAIThreat report = contact;
            report.shared = true;
            report.peeking = false;
            Evaluate(report, *teammate, 0, false, tracker.m_locked == target);
            tracker.Add(report, pool);
        }
    }
    // GetTargetList 0x29dd38 visits the vehicles after the humans (no team pool, no sharing, no sighting VO)
    if (observer.side != 0 && !m_lockEnabled) {
        for (auto* vehicle : CAIManager::Get()->GetVehicleTargetList()) {
            if (std::any_of(m_contacts.begin(), m_contacts.end(),
                            [vehicle](const CAIThreat& c) { return c.vehicle == vehicle; }))
                continue;
            CAIThreat contact{};
            contact.vehicle = vehicle;
            contact.peeking = eye != nullptr;
            const bool recentVehicle = m_recent == &vehicle->threatTracker;
            if (!EvaluateVehicle(contact, observer, 0, true, recentVehicle, eye, direction)) continue;
            if (recentVehicle) CAIVOManager::Get()->Send({0xd8bbb974u, observer.team, &observer, nullptr, {}});
            Add(contact, nullptr);
            vehicle->detected = true;
        }
    }
}

void CAIThreatTracker::Update(CAISoldier& observer, float dt) {
    CAIThreatPool* pool = TeamPool(observer);
    if (m_recent && (m_recentTime -= dt) <= 0) m_recent = nullptr;
    std::erase_if(m_vehicles, [&](const CVehicle* vehicle) {
        return m_lockEnabled || !SeeVehicle(observer, *vehicle, nullptr, nullptr, m_recent == &vehicle->threatTracker);
    });
    std::erase_if(m_curiosities, [&](CAIThreat& c) {
        return !Accepts(c.target) || !EvaluateCuriosity(c, observer);
    });
    for (auto it = m_contacts.begin(); it != m_contacts.end();) {
        CAIThreat& contact = *it;
        if (contact.vehicle) {
            if (m_lockEnabled || !EvaluateVehicle(contact, observer, dt, false,
                                                  m_recent == &contact.vehicle->threatTracker))
                it = m_contacts.erase(it);
            else
                ++it;
            continue;
        }
        const CAISoldier* target = contact.target;
        // CAIThreat::Update 0x23daa8: current = GetTargetPos from the observer's world position; with the observer
        // within 5 m of the last known position, it follows the target
        if (target) {
            const Vec3 own = observer.GetWorldPos();
            contact.current = TargetPos(*target, own);
            const Vec3 near = own - contact.lastKnown;
            if (std::sqrt(scene::Dot(near, near)) < 5.0f) contact.lastKnown = contact.current;
        }
        if (Accepts(target) && IsOpponent(observer, *target) &&
            Evaluate(contact, observer, dt, false, m_locked == target || m_recent == &target->threatTracker)) {
            if (pool) pool->Refresh(contact);
            ++it;
        } else {
            if (pool) pool->Remove(target);
            it = m_contacts.erase(it);
        }
    }
    std::stable_sort(m_contacts.begin(), m_contacts.end(),
                     [](const CAIThreat& a, const CAIThreat& b) { return a.rating < b.rating; });
}

void CAIThreatTracker::RemoveContact(CAISoldier& observer, const CAISoldier& target) {
    if (std::erase_if(m_contacts, [&](const CAIThreat& contact) { return contact.target == &target; }))
        if (auto* pool = TeamPool(observer)) pool->Remove(&target);
}

void CAIThreatTracker::Clear(CAIThreatPool* pool) {
    if (pool) {
        for (const CAIThreat& contact : m_contacts)
            pool->Remove(contact.target);
    }
    m_recent = nullptr;
    m_recentTime = 0;
    m_curiosities.clear();
    m_vehicles.clear();
    m_attackers.clear();
    m_contacts.clear();
}

// 0x2414e8. Only a curiosity at the head of the rated list can win.
const CAIThreat* CAIThreatTracker::ChooseCuriosity() const {
    if (m_curiosities.empty()) return nullptr;
    const auto best = std::min_element(m_curiosities.begin(), m_curiosities.end(),
                                       [](const CAIThreat& a, const CAIThreat& b) { return a.rating < b.rating; });
    if (!m_contacts.empty() && m_contacts.front().rating <= best->rating) return nullptr;
    return &*best;
}

// 0x240fe8 reads only the rated head. The tracker update handles deactivation
// and order changes. Queries between updates see the same cached flags.
const CAIThreat* CAIThreatTracker::ChooseThreat() const {
    if (m_contacts.empty() || m_contacts.front().unselectable || ChooseCuriosity()) return nullptr;
    return &m_contacts.front();
}

// 0x241028 walks past glance-only entries (bit 4), curiosities (stored
// separately here) and unselectable contacts (bit 1). Lost alone is bit 0.
const CAIThreat* CAIThreatTracker::ChooseThreatNoPeeking() const {
    for (const auto& contact : m_contacts)
        if (!contact.peeking && !contact.unselectable) return &contact;
    return nullptr;
}

// 0x2412a8 with a direction and an origin: the contact's current position (+0), not the last known one (+0x18)
const CAIThreat* CAIThreatTracker::ChooseThreatInArc(float cosine, const Vec3& dir, const Vec3& origin) const {
    for (const CAIThreat& contact : m_contacts) {
        if (!contact.unselectable && scene::Dot(dir, scene::Normalize(contact.current - origin)) > cosine)
            return &contact;
    }
    return nullptr;
}

}  // namespace fsw::game

namespace fsw::game {

bool CAIThreat::VisibleFromPos(const Vec3& from) const {
    // (the observer is a soldier: the trace's soldier flag set)
    return !CPhysicsManager::TraceLine(lastKnown, from, nullptr, nullptr, true, false);
}

const CAIThreat* CAIThreatTracker::ChooseThreatInArc(float cosine, const CAISoldier& observer) const {
    const Vec3 own = observer.GetWorldPos();
    for (const CAIThreat& contact : m_contacts) {
        if (contact.unselectable) continue;
        // (0x2412a8: PointIsForward (vtable 0x9c) and WithinShortRange from GetWorldPos (0x54), both on +0)
        if (observer.PointIsForward(contact.current, cosine, false) ||
            CAISoldier::CloseToPoint(own, contact.current, CRulesManager::Get()->rangeShort))
            return &contact;
    }
    return nullptr;
}

// 0x2410a8, WithinShortRange on the tracker's first choice.
const CAIThreat* CAIThreatTracker::ChooseLDRThreat(const CAISoldier& observer) const {
    const auto* first = ChooseThreat();
    return first && CAISoldier::CloseToPoint(first->lastKnown, SoldierEyePos(&observer), CRulesManager::Get()->rangeShort)
        ? first : nullptr;
}

const CAIThreat* CAIThreatTracker::AssignedContact(const CAISoldier& observer) const {
    if (const auto* close = ChooseLDRThreat(observer)) return close;
    if (!observer.ActiveTeam()) return nullptr;
    const auto* assigned = observer.ActiveTeam()->threatPool.GetAssignedThreat(observer);
    // (0x240f78 / 0x241150: the pool's assignment as it is, FindThreatByActor's own contact first; no
    // IsActiveTarget test: the pool drops dead or inactive targets in its own update)
    if (!assigned || !assigned->target) return nullptr;
    for (const auto& contact : m_contacts)
        if (contact.target == assigned->target) return &contact;
    return assigned;
}

const CAIThreat* CAIThreatTracker::ChooseThreatFromPool(const CAISoldier& observer) const {
    if (const auto* contact = AssignedContact(observer)) return contact;
    return ChooseThreat();
}

const CAIThreat* CAIThreatTracker::ChooseThreatInArcFromPool(float cosine, const CAISoldier& observer,
                                                             bool fallback, const Vec3* direction,
                                                             const Vec3* origin) const {
    if (const auto* contact = AssignedContact(observer)) return contact;
    if (observer.ActiveTeam() && observer.ActiveTeam()->GetSoldierCount(false) < 2) fallback = true;
    if (!fallback) return nullptr;
    return direction ? ChooseThreatInArc(cosine, *direction, origin ? *origin : observer.GetWorldPos())
                     : ChooseThreatInArc(cosine, observer);
}

}  // namespace fsw::game
