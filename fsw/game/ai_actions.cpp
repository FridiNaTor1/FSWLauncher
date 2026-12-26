#include "game/ai_actions.h"

#include "scene/det_math.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/ai_fire.h"
#include "game/ai_los.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/hud_cmd.h"
#include "game/cinematic.h"
#include "game/inven.h"
#include "game/objects.h"
#include "game/movement_cursor.h"
#include "script/triggers.h"
#include "script/script.h"
#include "game/orator.h"
#include "game/rules_manager.h"
#include "game/target_cursor.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/system.h"
#include "mmi/trig.h"
#include "script/script_manager.h"

namespace fsw::game {

namespace {
float Len(const scene::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
scene::Vec3 Sub(const scene::Vec3& a, const scene::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
scene::Vec3 Add(const scene::Vec3& a, const scene::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

// CalculateFacingAtEdge 0x291370. The formation axis and look direction can differ.
scene::Vec3 FacingAtEdge(const CAIFormation& formation, int slot, const scene::Vec3& offset,
                         const CAICellEdge& edge, const scene::Vec3& axis, const scene::Vec3& look,
                         bool explicitFacing) {
    const scene::Vec3 tangent = scene::Normalize(edge.v2 - edge.v1);
    const scene::Vec3 along = scene::Dot(offset, tangent) < 0.0f ? tangent * -1.0f : tangent;
    const scene::Vec3 normal{-tangent.z, 0.0f, tangent.x};
    if (formation.type == 3) {
        if (explicitFacing) return look;
        const auto point = formation.anchor + offset;
        auto* map = CAICellmap::Get();
        if (map->LineCellCollides(map->GetCell(point), point, formation.anchor, nullptr, nullptr, nullptr,
                                  false, nullptr, nullptr, true, false)) return normal;
        return axis;
    }
    if (formation.type == 6) {
        if (formation.team->GetSoldierCount(false) > 1 && slot == formation.GetRearFormationPos())
            return explicitFacing ? look : axis * -1.0f;
        if (slot == 2 || slot == 3) return normal * -1.0f;
        if (explicitFacing) return look;
        if (slot == 0) return normal;
        const bool reverse = bool(formation.flags & 1) != (slot == 4);
        return scene::Normalize(normal + (reverse ? tangent * -1.0f : tangent));
    }
    if (formation.type == 1) {
        if (explicitFacing || edge.IsLowWall()) return look;
        if (slot == 3) return axis;
        if (slot == 1 || slot == 2) return scene::Normalize(normal * 2.0f + along);
        return scene::Normalize(offset);
    }
    if (formation.type != 2) return formation.facings[slot];
    if (explicitFacing && slot != 3) return look;
    if (formation.team->GetSoldierCount(false) > 1 && slot == formation.GetRearFormationPos()) return along;
    if (slot == 0) return scene::Normalize(normal * 2.0f + along);
    if (slot == 1) return normal;
    if (slot == 2) return scene::Normalize(normal * 2.0f - along);
    return slot == 3 ? axis : scene::Normalize(offset);
}
}  // namespace

// ---- CAIAction

CAITeam::~CAITeam() {
    for (auto* action : actions) action->actor.team = nullptr;
}

CAIAction::~CAIAction() {
    if (actor.soldier) {
        // A compound action can delete a suspended child before the
        // interrupting order finishes. Drop any reference to that child.
        for (auto* action : actor.soldier->actions)
            if (action != this && !action->m_suspended.empty()) std::erase(action->m_suspended, this);
        actor.soldier->NotifyActionRemoved(this);
    } else if (actor.team) {
        std::erase(actor.team->actions, this);  // CAIActor::NotifyActionRemoved 0x28f610
    }
}

bool CAIAction::Setup(AIActorRef a, uint16_t s, uint16_t e) {
    actor = a;
    // NotifyActionAdded (slot 38). Teams use the base list directly
    // (0x24f5b8 -> 0x28f5b0), soldiers also abort their scanner.
    if (a.soldier) a.soldier->NotifyActionAdded(this);
    else if (a.team) a.team->actions.insert(a.team->actions.begin(), this);
    end = e;
    start = s;
    flags = (flags & 0xfffff805u) | 1u;
    if (s != 0) Suspend();
    return true;
}

// 0x28f028. The only caller queues an individual order after AddAction.
void CAIAction::Queue() {
    for (auto* action : actor.soldier->actions) {
        if (action == this || (action->flags & (kSuspended | kFinished))) continue;
        m_suspended.insert(m_suspended.begin(), action);
        action->Suspend();
    }
    flags |= kQueued;
}

void CAIAction::LateSetup() {
    const uint32_t f = flags;
    flags = f | kLateSetupDone;
    if ((f & (kPreserveOnCancel | kQueued)) || (!actor.soldier && !actor.team)) return;

    // CAIActor::FinishLateKillActions (slot 15, 0x28f738). A preserved
    // point order keeps running until its replacement actually starts.
    auto& actions = actor.soldier ? actor.soldier->actions : actor.team->actions;
    FinishEach(actions, [](const CAIAction& action, const void*) {
        return (action.flags & (kPreserveOnCancel | kPreserveOnLateSetup | kFinished)) == kPreserveOnCancel;
    }, nullptr);
}

void CAIAction::FinishEach(std::vector<CAIAction*>& actions, bool (*eligible)(const CAIAction&, const void*),
                           const void* context) {
    // (the original walks its linked list once; the port walks a copy and skips what a Finish took off the list)
    const std::vector<CAIAction*> walk = actions;
    for (CAIAction* action : walk) {
        if (std::find(actions.begin(), actions.end(), action) == actions.end()) continue;
        if (eligible(*action, context)) action->Finish(false);
    }
}

void CAIAction::Finish(bool) {
    // UnQueue 0x28f0f8 calls virtual Resume in list order before bit 1.
    for (auto* action : m_suspended) action->Resume();
    flags |= kFinished;
}

bool CAIAction::Update(float) {
    if (flags & kSuspended) return false;
    // 0x28f1b8. Inactivity pauses the action. Only an out actor that
    // has not surrendered gets a virtual Finish(true) here.
    if (const auto* soldier = actor.soldier) {
        if (!(soldier->actorFlags & 2)) return false;
        if (soldier->IsDeadOrKnockedOut()) {
            // IsSurrendered 0x24b450 requires training and no active ragdoll.
            if (CSettings::Get()->missionIndex < 0 || soldier->body->RagdollActive()) Finish(true);
        }
    } else if (const auto* team = actor.team) {
        // CAITeam::IsOut 0x253028 includes both buddy teams. The native
        // parent keeps the combined roster even while they are split.
        if (std::all_of(team->soldiers.begin(), team->soldiers.end(),
                        [](const CAISoldier* member) { return member->IsDeadOrKnockedOut(); }))
            Finish(true);
    }
    return !(flags & kFinished);
}

bool CAIAction::Signal(uint16_t st) {
    if (st == 0) return true;
    if (st == end) {
        if (!Finished()) Finish(true);
        return true;
    }
    if (st == start) {
        Resume();
        return true;
    }
    return false;
}

void CAIAction::DeferStart(uint16_t by, uint16_t step) {
    if (step < by) Suspend();
    start = uint16_t(by + start);
    if (end != 0) end = uint16_t(by + end);
}

// ---- CAICompoundAction / CAISequenceAction

void CAICompoundAction::AddSubAction(std::unique_ptr<CAIAction> a) {
    a->flags = (a->flags & ~0x80u) | (flags & 0x80u);
    if (flags & 0x100) a->flags |= 0x100;
    subs.insert(subs.begin(), std::move(a));
}

bool CAICompoundAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    bool done = true;
    for (size_t i = 0; i < subs.size(); ++i) {
        CAIAction* s = subs[i].get();
        if (!s->Finished()) {
            s->Update(dt);
            done = false;
        }
    }
    if ((flags & kWaitLateSetup) && !(flags & kLateSetupDone)) done = false;
    if (((cflags >> 1) & 1) && !(cflags & 1)) done = false;
    if (done) Finish(true);
    return !(flags & kFinished);
}

void CAICompoundAction::Finish(bool cancelled) {
    for (auto& s : subs)
        if (!s->Finished()) s->Finish(cancelled);
    subs.clear();
    CAIAction::Finish(cancelled);
    if (cancelled) return;
    if ((flags & kWaitLateSetup) && !(flags & kLateSetupDone)) flags |= kLateSetupDone;
    if (((cflags >> 1) & 1) && !(cflags & 1)) cflags |= 1;
}

bool CAICompoundAction::SignalAll(uint16_t st) {
    bool any = false;
    for (auto& s : subs)
        if (s->Signal(st)) any = true;
    return any;
}

void CAISequenceAction::AddSubAction(std::unique_ptr<CAIAction> a) {
    CAIAction* p = a.get();
    CAICompoundAction::AddSubAction(std::move(a));
    p->DeferStart(start, step);
}

void CAISequenceAction::DeferStart(uint16_t by, uint16_t st) {
    CAIAction::DeferStart(by, st);
    for (auto& s : subs) s->DeferStart(by, st);
}

bool CAISequenceAction::Update(float dt) {
    if (!CAICompoundAction::Update(dt)) return false;
    bool next = true;
    for (auto& sp : subs) {
        CAIAction* s = sp.get();
        if (!(s->flags & kNoStep) && !s->Finished() && s->start <= step) {
            next = false;
            if (s->flags & kSuspended) s->Resume();
        }
    }
    if ((flags & kWaitLateSetup) && !(flags & kLateSetupDone)) next = false;
    if (next) {
        ++step;
        Signal(step);
        SignalAll(step);
    }
    return !(flags & kFinished);
}

// CAISoldierGrenadeAction, 0x260898 / 0x260a20. Let the ordinary
// posture transition finish before queuing the authored trigger.
void CAISoldierGrenadeAction::LateSetup() {
    CAIAction::LateSetup();
    CAIScannerScan(*actor.soldier, direction, false, true, false, false);
    // the mortar (item 7) kneels at its own idle
    actor.soldier->SetStopPosture(item == 7 ? IDLE_KNL_MORTAR : IDLE_KNL, false, true);
}

void CAISoldierGrenadeAction::Finish(bool cancelled) {
    if (started && actor.soldier && actor.soldier->human) actor.soldier->human->pendingToss = 0;
    CAIAction::Finish(cancelled);
}

bool CAISoldierGrenadeAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) {
        LateSetup();
        return !(flags & kFinished);
    }
    auto& soldier = *actor.soldier;
    auto* human = soldier.human;
    if (!human) {
        Finish(true);
        return false;
    }
    // 0x260a20: under suppression (CRulesManager::UnderSuppression) the soldier ducks to ChooseDuckingPosture(false)
    // and waits there; the throw resumes from that posture once the suppression ends
    if (soldier.UnderSuppression()) {
        const int duck = soldier.ChooseDuckingPosture(false);
        if (human->GetIdlePosture() != duck) soldier.SetStopPosture(duck, false, true);
        return true;
    }
    if (!human->IsIdle()) return true;
    if (started) {
        Finish(true);  // 0x260a20 finishes with true once idle after the throw
        return false;
    }
    // (the port waits for the requested idle itself, so the trigger is not queued over the posture transition)
    if (!human->IsIdle(human->GetIdlePosture())) return true;
    const auto diff = soldier.GetCurrFacing() - soldier.GetStopFacing();
    if (std::fabs(diff.x) > 0.05f || std::fabs(diff.z) > 0.05f) return true;
    // CSoldier::ThrowGrenade 0x11d380 (vtable 0x264) refuses without the item in the inventory (a panicked soldier's
    // throw, CAISoldier::Panic 0x24ddf0, has no check of its own) after the "frag out" VO; the action still counts as
    // started (+0x4c bit 0) and ends once the soldier is idle
    if (!human->GetInven() || human->GetInven()->GetQuantity(item) < 1) {
        if (item == 1 && soldier.side == 0) CAIVOManager::Get()->Send({0x2c59b858u, nullptr, &soldier, nullptr, {}});
        started = true;
        return true;
    }
    if (!human->TriggerAnimation(slot)) {
        Finish(true);
        return false;
    }
    if (item == 1 && soldier.side == 0)
        CAIVOManager::Get()->Send({0x2c59b858u, nullptr, &soldier, nullptr, {}});
    human->pendingToss = item;
    human->firing = 1;  // CSoldier::ThrowGrenade 0x11d380: +0x4e4 the toss kind (1..3, never 0)
    human->tossDestination = destination;
    human->tossFromHand = fromHand;
    human->tossVelocity = velocity;
    started = true;
    return true;
}

// CAISoldierAnimAction::Setup 0x2544b0 (the custom clip kind)
bool CAISoldierAnimAction::Setup(CAISoldier& s, const char* name, const scene::Vec3* face, int fromPosture,
                                 int toPosture, bool blendIn, bool blendOut, float r) {
    if (!CAIAction::Setup({&s, nullptr}, 0, 0)) return false;
    clip = name ? name : "";
    from = fromPosture;
    to = toPosture;
    rate = r;
    bits = (bits & ~0xdu) | (blendIn ? 4u : 0u) | (blendOut ? 8u : 0u) | 0x10u;
    if (face) facing = *face;
    else bits |= 1u;  // nothing to turn to
    flags |= kWaitLateSetup;
    return true;
}

// 0x2545d8: the human's QueueCustomAnim (vtable 0x244) gives the clip's length; refused: the action ends
void CAISoldierAnimAction::LateSetup() {
    CAIAction::LateSetup();
    bool queued = false;
    duration = 0;
    if (CAISoldier* s = actor.soldier) {
        if (s->human)
            queued = s->human->QueueCustomAnim(clip.c_str(), from, to, (bits & 4) != 0, (bits & 8) != 0, &duration);
        else if (auto* civilian = dynamic_cast<CCivilian*>(s->body))
            queued = civilian->QueueCustomAnim(clip.c_str(), from, to, (bits & 4) != 0, (bits & 8) != 0, &duration);
    }
    duration *= rate;
    if (!queued) Finish(true);
}

// 0x2546a0
bool CAISoldierAnimAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    CAISoldier& s = *actor.soldier;
    if (!(bits & 1)) {
        if (!(bits & 2)) {
            bits |= 2;
            CAIScannerScan(s, facing, false, true, true, false);
        }
        const scene::Vec3 d = s.GetCurrFacing() - facing;
        if (std::fabs(d.x) > 0.05f || std::fabs(d.y) > 0.05f || std::fabs(d.z) > 0.05f) return !Finished();
        bits |= 1;
    }
    if ((bits & 0x10) && s.body && s.body->IsMoving()) return !Finished();
    if (!(flags & kLateSetupDone)) {
        LateSetup();
        if (Finished()) return false;
    }
    duration -= dt;
    if (duration <= 0.0f) Finish(true);
    return !Finished();
}

bool CAISoldierMoveAction::Setup(CAISoldier& s, const std::vector<scene::Vec3>& pts, const scene::Vec3& f, int mv,
                                 int id, CAIAction* sq, uint16_t st, uint16_t en, bool sh) {
    // (move posture 0xd: the human's slot 0x17c (the carry drop); not a HUD order posture)
    if (!CAIAction::Setup({&s, nullptr}, st, en)) return false;
    seq = sq;
    soldier = &s;
    points = pts;
    facing = f;
    move = mv;
    shortMove = sh;
    idle = id;
    wait = 0;
    // 0x260e58 also handles individual cinematic paths after MOVE_AID.
    if (s.IsCarrying() && !s.human->dropping) {
        idle = IDLE_KNL_CARRY;
        move = MOVE_CARRY;
    }
    flags |= kWaitLateSetup;
    return true;
}

void CAISoldierMoveAction::LateSetup() {
    CAIAction::LateSetup();
    if (!soldier->SetPath(points, move, idle, facing, shortMove)) Finish(true);
    // (g_bShowMoveETAs: the ETA printout)
}

bool CAISoldierMoveAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    soldier->flags98 |= 0x200;
    soldier->flags98 |= 0x10000;
    if (seq && !seq->ClearToMove(soldier)) return !(flags & kFinished);
    if (!(flags & kLateSetupDone)) {
        if (!soldier->body || !soldier->body->IsIdle()) return !(flags & kFinished);
        LateSetup();
    }
    if (flags & kFinished) return false;
    CHuman* h = soldier->body;
    if (h && h->IsIdle() && h->curWaypoint < 0) {
        if (0.0f < wait) {
            wait -= dt;
        }
        Finish(true);
    }
    return !(flags & kFinished);
}

void CAISoldierMoveAction::Finish(bool cancelled) {
    CAIAction::Finish(cancelled);
    // (not cancelled: SetStopFacing(GetCurrFacing): the current facing becomes the stop facing; the human's slot
    // 0x164 there is the tweak's reset)
    if (soldier->body) soldier->body->StopMoving();
    soldier->flags98 &= ~uint64_t(0x200);
}

// ---- CAISoldierPathAction

bool CAISoldierPathAction::Setup(float dl, CAISoldier& s, const scene::Vec3& d, const scene::Vec3& f, int mv, int id,
                                 uint16_t st, uint16_t en, bool noShort, CAIAction* sq, uint32_t b) {
    if (!CAISequenceAction::Setup({&s, nullptr}, st, en)) return false;
    soldier = &s;
    dest = d;
    facing = f;
    bits = (bits & 0xfffffc02u) | (b & 0xfcu);
    move = mv;
    idle = id;
    delay = dl;
    seq = sq;
    state = 0;
    blocked = 0;
    blockedCount = 0;
    // AddDestination 0x24f000 precedes LateSetup, even for delayed paths.
    if (s.side == 0 && s.team) s.squadDestination = dest;
    bits = (bits & ~2u) | (noShort ? 2u : 0u);
    flags |= kWaitLateSetup;
    return true;
}

void CAISoldierPathAction::LateSetup() {
    CAIAction::LateSetup();
    if (bits & 8) soldier->flags98 |= 0x100;
}

bool CAISoldierPathAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    if (state == 0) {
        if (!soldier->body || !soldier->body->IsIdle()) return !(flags & kFinished);
        if (seq && !seq->ClearToMove(soldier)) return !(flags & kFinished);
        if (0.0f < delay) {
            delay -= dt;
        } else {
            if (!(flags & kLateSetupDone)) LateSetup();
            FindPath();
            state = 1;
        }
    } else if (state == 1) {
        if (!(bits & 1)) {
            if (!CanReachNextWaypoint()) {
                blocked += dt;
                if (0.5f < blocked) {
                    if (soldier->body) soldier->body->StopMoving();
                    if (9 < ++blockedCount) {
                        Finish(true);
                        return false;
                    }
                    state = 0;
                }
            } else {
                blocked = 0;
            }
        } else {
            blocked = 0;
        }
    }
    return !(flags & kFinished);
}

void CAISoldierPathAction::Finish(bool cancelled) {
    CAICompoundAction::Finish(cancelled);
    soldier->flags98 &= ~uint64_t(0x100);
    if (soldier->side == 0 && soldier->team) soldier->squadDestination.reset();  // 0x24efa0
}

void CAISoldierPathAction::FindPath() {
    const scene::Vec3 from = soldier->GetFeetPos();
    path.clear();
    // (bit 0: the given point list (BuildFromVectorList / per point Pathfind / Tighten): not used by the move orders)
    const bool ok = Pathfind(from, dest, soldier, !(bits & 2), &path, bits & 8);
    if (!ok) {
        // CSubtitleManager::CreateError("AI: Pathfinding failure for %s")
        Finish(true);
        return;
    }
    AvoidOtherSoldiers();
    auto m = std::make_unique<CAISoldierMoveAction>();
    if (m->Setup(*soldier, path, facing, move, idle, seq, 0, 0, false)) AddSubAction(std::move(m));
}

bool CAISoldierPathAction::CanReachNextWaypoint() {
    if (bits & 0x40) return true;
    CHuman* h = soldier->body;
    if (!h || h->curWaypoint < 0 || size_t(h->curWaypoint) >= h->path.size()) return true;  // (CHuman::GetWaypoint)
    scene::Vec3 wp = h->path[size_t(h->curWaypoint)].pos;
    wp.y += 0.5f;
    const scene::Vec3 feet = soldier->GetFeetPos();
    CAICell* c = CAICellmap::Get()->GetCell(feet);
    if (!c) return true;
    return !CAICellmap::Get()->LineCellCollides(c, feet, wp, nullptr, nullptr, nullptr, true, nullptr, nullptr,
                                                soldier->team != nullptr, false);
}

// ---- formations

const scene::Vec3 CAIFormationManager::kOffsets[9][5] = {
    {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}},
    {{2, 0, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 0}, {-2, 0, 0}},
    {{0, 0, -3}, {0, 0, -2}, {0, 0, -1}, {0, 0, 0}, {0, 0, -4}},
    {{0, 0, -3.5f}, {0, 0, -2.5f}, {0, 0, -1.5f}, {0, 0, -0.5f}, {0, 0, -4.5f}},
    {{-2, 0, -2}, {-1, 0, -1}, {1, 0, -1}, {0, 0, 0}, {0, 0, -3}},
    {{0, 0, -0.6f}, {-0.6f, 0, 0}, {0.6f, 0, 0}, {0, 0, 0}, {0.6f, 0, -0.6f}},
    {{0, 0, -4}, {0, 0, -3}, {-1, 0, 0}, {0, 0, 0}, {0, 0, -5}},
    {{0, 0, 0.8f}, {0, 0, -0.8f}, {0.8f, 0, 0}, {-0.8f, 0, 0}, {-0.8f, 0, -0.8f}},
    {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}},
};

scene::Vec3 CAIFormationManager::GetStandardOffset(int type, int slot, const scene::Vec3& dir, bool mirrored) {
    if (type < 0 || type > 8 || slot < 0 || slot > 4) return {};
    float x = kOffsets[type][slot].x;
    const float z = kOffsets[type][slot].z;
    if (mirrored) x = -x;
    return {dir.x * z + dir.z * x, 0.0f, dir.z * z - dir.x * x};
}

void CAIFormation::Setup(CAITeam* t, int ty, const scene::Vec3& d, const scene::Vec3& d2, bool mirrored, bool f) {
    flags = f ? 1u : 0u;
    team = t;
    type = ty;
    anchor = {};
    flags = (flags & ~2u) | (mirrored ? 2u : 0u);
    for (int i = 0; i < 5; ++i) {
        offsets[i] = CAIFormationManager::GetStandardOffset(type, i, type == 4 ? d2 : d, (flags & 1) != 0);
        facings[i] = d2;
        taken[i] = false;
        valid[i] = true;
    }
}

// 0x278ef8. A backward shuffle only follows a clear straight segment.
bool CAITeamShuffleAction::Setup(CAISoldier& member, const scene::Vec3& position, const scene::Vec3& facing,
                                 const scene::Vec3& along, int idle, CAITeamShuffleAction* previous,
                                 CAICellEdge& wall, CAICellEdge* next, uint16_t first, bool last, bool flag6) {
    if (!CAISequenceAction::Setup({&member, nullptr}, first, 0)) return false;
    dest = position;
    stopFacing = facing;
    tangent = along;
    stopPosture = idle;
    edge = &wall;
    nextEdge = next;
    predecessor = previous;
    bits = 0x24 | (last ? 8 : 0) | (flag6 ? 0x40 : 0);
    const auto delta = dest - member.GetFeetPos();
    travel = {delta.x, 0, delta.z};
    if (Len(travel) < 0.2f) {
        travel = {};
        predecessor = nullptr;
    } else {
        travel = scene::Normalize(travel);
    }
    edgeDir = scene::Normalize(wall.v2 - wall.v1);
    if (scene::Dot(edgeDir, travel) < 0) edgeDir = edgeDir * -1.0f;
    if (NeedForward()) {
        bits |= 1;
    } else {
        predecessor = nullptr;
        if (Len(delta) < 2) bits |= 2;
    }
    flags |= kWaitLateSetup;
    return true;
}

bool CAITeamShuffleAction::NeedForward() const {
    if (scene::Dot(tangent, travel) >= 0) return true;
    auto* map = CAICellmap::Get();
    const auto from = actor.soldier->GetFeetPos();
    return map->LineCellCollides(map->GetCell(from), from, dest, nullptr, nullptr, nullptr, false, nullptr,
                                 nullptr, true, false);
}

bool CAISoldierWallHugAction::Setup(CAISoldier& member, const scene::Vec3& destination,
                                     const scene::Vec3& facing, int idle, CAICellEdge* from, CAICellEdge* to,
                                     bool rush, int move, uint16_t first) {
    if (!CAICompoundAction::Setup({&member, nullptr}, first, 0)) return false;
    movePosture = move;
    dest = destination;
    stopFacing = facing;
    stopPosture = idle;
    specialRush = rush;
    startEdge = from;
    endEdge = to;
    flags |= kWaitLateSetup;
    return true;
}

// 0x269468 calls ChooseSpecialRush 0x247180 with a side and the slow
// default. Opposite directions mirror the three sideways postures.
int CAISoldierWallHugAction::ChoosePorcupineRush(bool towardV2) const {
    const auto* wall = endEdge ? endEdge : actor.soldier->cacheEdge;
    const auto along = scene::Normalize(wall->v2 - wall->v1);
    const float cosine = scene::Dot(stopFacing, along) * (towardV2 ? 1.0f : -1.0f);
    const float angle = MMI::TrigAcos(std::clamp(cosine, -1.0f, 1.0f));
    if (angle < 0.79f) return MOVE_RSH_SLOW;
    if (angle < 1.31f) return towardV2 ? MOVE_RSH300 : MOVE_RSH60;
    if (angle < 1.83f) return towardV2 ? MOVE_RSH270 : MOVE_RSH90;
    if (angle < 2.35f) return towardV2 ? MOVE_RSH240 : MOVE_RSH120;
    return MOVE_RSH180;
}

// 0x269680. The temporary list of approach points isn't passed to the
// path action. TraceWall starts at the current feet even for a non-ender.
void CAISoldierWallHugAction::LateSetup() {
    CAIAction::LateSetup();
    auto& member = *actor.soldier;
    auto* from = startEdge ? startEdge : member.cacheEdge;
    bool towardV2 = false;
    if (!CAICellmap::Get()->TraceWall(from, member.GetFeetPos(), endEdge, 1e36f, dest, &towardV2)) {
        Finish(true);
        return;
    }
    auto path = std::make_unique<CAISoldierPathAction>();
    const int move = specialRush ? ChoosePorcupineRush(towardV2) : movePosture;
    if (path->Setup(0, member, dest, stopFacing, move, stopPosture, 0, 0, false, nullptr, 0x84))
        AddSubAction(std::move(path));
    else
        Finish(true);
}

bool CAISoldierWallHugAction::Update(float dt) {
    if (!CAICompoundAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) LateSetup();
    return !Finished();
}

// 0x2795c8. InsideTrackClear (0x27a3c8) always succeeds in this build,
// so bit 2 stays set and there is no separate wait outside the wall.
void CAITeamShuffleAction::LateSetup() {
    CAIAction::LateSetup();
    auto& member = *actor.soldier;
    const auto feet = member.GetFeetPos();
    if (CAISoldier::CloseToPoint(feet, dest, 0.2f)) {
        int idle = stopPosture;
        if (!(bits & 0x20))
            idle = nextEdge && scene::Dot(tangent, nextEdge->v2 - nextEdge->v1) < 0 ? 22 : 21;
        member.SetStopPosture(idle, false, true);
        member.SetStopFacing(tangent);
        Finish(true);
        return;
    }
    auto* map = CAICellmap::Get();
    CAICellmap::EdgeData nearby;
    if (!(bits & 1)) {
        std::vector<scene::Vec3> points;
        if (map->GetEdgeDataNearPoint(feet, nullptr, nullptr, &nearby) && nearby.edge) {
            const float snap = CAITuning::Get()->formationEdgeselectionsnapdistance;
            points.push_back(nearby.edge->ClosestPoint(feet) + nearby.edge->InwardNormal() * snap);
        }
        points.push_back(dest);
        auto move = std::make_unique<CAISoldierMoveAction>();
        const bool endPose = bits & 0x20;
        if (move->Setup(member, points, endPose ? stopFacing : tangent, 1, endPose ? stopPosture : 22,
                        nullptr, 1, 0, false))
            AddSubAction(std::move(move));
        else
            Finish(true);
        return;
    }
    CAICellEdge* from = nullptr;
    if (!(bits & 8) && map->GetEdgeDataNearPoint(feet, nullptr, nullptr, &nearby)) from = nearby.edge;
    if (!map->GetEdgeDataNearPoint(dest, nullptr, nullptr, &nearby)) return;
    auto wall = std::make_unique<CAISoldierWallHugAction>();
    if (wall->Setup(member, dest, stopFacing, stopPosture, from, nextEdge, bits & 0x40))
        AddSubAction(std::move(wall));
    else
        Finish(true);
}

// 0x27a438. Once the soldier in front starts moving away, later pauses
// must not hold up this shuffle. A finished predecessor also releases it.
bool CAITeamShuffleAction::Update(float dt) {
    if (step == start && predecessor && !(bits & 0x10)) {
        const auto& ahead = *predecessor->actor.soldier;
        if (!predecessor->Finished() &&
            (scene::Dot(scene::Normalize(ahead.GetFeetPos() - actor.soldier->GetFeetPos()), edgeDir) < 0 ||
             !ahead.human || !ahead.human->IsMoving()))
            return !Finished();
        bits |= 0x10;
    }
    if (!CAISequenceAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) LateSetup();
    return !Finished();
}

// 0x278798. Each new shuffle follows the previous valid assignment,
// but its last-member flag depends on the next rank, not its validity.
bool CAITeamReformAction::Setup(CAITeam& team, const CAIFormation& initial, const scene::Vec3& destination,
                                const CAIFormation& target, CAICellEdge& edge, int priority, bool postureFlag,
                                uint16_t first, bool flag6) {
    if (!team.leader || !team.leader->cacheEdge || !CAISequenceAction::Setup({nullptr, &team}, first, 0))
        return false;
    SortSoldiers(team, initial, edge, destination);
    CAITeamShuffleAction* previous = nullptr;
    for (int rank = 0; rank < 5; ++rank) {
        auto* member = ordered[rank];
        if (!member || member->slot >= 5 || !target.valid[member->slot]) continue;
        const auto dest = target.anchor + target.offsets[member->slot];
        unsigned facing = member->slot;
        if (!member->HasExperience()) facing = (CRandomManager::Get()->GetAIRand()->GetRand() & 0xffffu) % 5;
        const int idle = member->ChooseStopPosture(target.type, &edge, priority, postureFlag, dest);
        const bool last = rank == 4 || !ordered[rank + 1];
        auto child = std::make_unique<CAITeamShuffleAction>();
        if (!child->Setup(*member, dest, target.facings[facing], tangent, idle, previous,
                          *team.leader->cacheEdge, &edge, 0, last, flag6))
            return false;
        previous = child.get();
        AddSubAction(std::move(child));
    }
    // Setup already sets bit 5 for every child. IsEnder in the shipped
    // build only sets that bit again, never clears it.
    return true;
}

// Setup 0x278798 orients the wall toward the destination before SortSoldiers 0x2784d0.
void CAITeamReformAction::SortSoldiers(const CAITeam& team, const CAIFormation& start, const CAICellEdge& edge,
                                       const scene::Vec3& destination) {
    tangent = scene::Normalize(edge.v2 - edge.v1);
    const auto travel = scene::Normalize(destination - team.leader->GetFeetPos());
    if (scene::Dot(tangent, travel) < 0) tangent = tangent * -1.0f;

    // Rank distinct projections, including vacant slots. Equal projections
    // keep the first slot, even when a later slot has a soldier.
    float limit = 1e36f;
    for (auto& member : ordered) {
        float best = -1e36f;
        uint16_t slot = 0xffff;
        for (uint16_t i = 0; i < 5; ++i) {
            const float along = scene::Dot(tangent, start.offsets[i]);
            if (along > best && along < limit) {
                best = along;
                slot = i;
            }
        }
        limit = best;
        member = nullptr;
        for (auto* soldier : team.soldiers) {
            if (soldier->slot != slot) continue;
            member = soldier;
            break;
        }
    }
}

// Only shuffles before this one in the compound action can cross its destination.
bool CAITeamReformAction::IsEnder(const CAITeamShuffleAction& candidate) const {
    const float clearance = CAITuning::Get()->formationLineformationspacing - 0.1f;
    for (const auto& child : subs) {
        if (child.get() == &candidate) break;
        const auto& other = static_cast<const CAITeamShuffleAction&>(*child);
        CAICellEdge path;
        path.v1 = other.actor.soldier->GetFeetPos();
        path.v2 = other.dest;
        if (path.Distance(candidate.dest) < clearance) return false;
    }
    return true;
}

void CAIFormation::AssignRole(const std::vector<CAISoldier*>& soldiers, std::vector<uint16_t>* slots) {
    // Assign: the given leader (slot 0) and the squad leader (slot 4) first, then Assign_Role overrides them
    slots->assign(soldiers.size(), 0);
    for (bool& b : taken) b = false;
    int squadLeader = -1;
    for (size_t i = 0; i < soldiers.size(); ++i) {
        const int role = soldiers[i]->role;
        if (role == 5) squadLeader = int(i);
        (*slots)[i] = uint16_t(role == 0 ? 0 : role - 1);
        taken[(*slots)[i] % 5] = true;
    }
    // Only a parent fire team has a first buddy team (+0x74).
    if (squadLeader < 0 || !team || !team->hasBuddyTeams) return;
    for (int slot = 3; slot >= 0; --slot) {
        if (taken[slot]) continue;
        (*slots)[squadLeader] = uint16_t(slot);
        taken[slot] = true;
        taken[4] = false;
        break;
    }
}

int CAIFormation::GetRearFormationPos() const {
    // GetTeam 0x49a968 reads the active team even during a split.
    const auto* leader = CAIManager::Get()->SquadLeader();
    if (leader && leader->ActiveTeam() == team) return 4;
    return 4 - team->GetSoldierCount(true);
}

// 0x297af8 checks all four other slots, even those without a soldier.
bool CAIFormation::DeviateOffset(int slot, const scene::Vec3& orderPos) {
    const auto* tuning = CAITuning::Get();
    const float clearance = tuning->formationLineformationspacing - 0.1f;
    const auto soldiers = CAIManager::Get()->USSoldiers();
    const scene::Vec3 steps[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto& delta : steps) {
        const auto candidate = orderPos + offsets[slot] + delta;
        bool occupied = false;
        for (int i = 0; i < 5; ++i)
            if (i != slot && CAISoldier::CloseToPoint(candidate, orderPos + offsets[i], clearance))
                occupied = true;
        if (occupied || std::any_of(soldiers.begin(), soldiers.end(), [&](const CAISoldier* soldier) {
                return CAISoldier::CloseToPoint(candidate, soldier->GetFeetPos(), clearance);
            })) continue;
        CAICellmap::EdgeData edge;
        if (!CAICellmap::Get()->GetEdgeDataNearPoint(candidate, nullptr, nullptr, &edge) ||
            edge.distance < tuning->formationEdgeselectionsnapdistance) continue;
        offsets[slot] = candidate - orderPos;
        return true;
    }
    return false;
}

bool CAIFormation::OffsetOverlaps(const scene::Vec3& o, int first, int last) const {
    const float s = CAITuning::Get()->formationLineformationspacing;
    const float lim = s * s;
    for (int i = first; i <= last; ++i) {
        if (!taken[i]) continue;
        const scene::Vec3 d = Sub(o, offsets[i]);
        if (d.x * d.x + d.y * d.y + d.z * d.z < lim - 0.001f) return true;
    }
    return false;
}

float CAIFormation::CalculateLocalFitment(const CAICellEdge* e, const scene::Vec3& p) const {
    // GetDestinationList 0x24f138 includes reservations by our own team.
    const auto soldiers = CAIManager::Get()->USSoldiers();
    std::vector<scene::Vec3> pts;
    for (const auto* s : soldiers)
        if (s->squadDestination) pts.push_back(*s->squadDestination);
    for (const auto* s : soldiers)
        if (s->team != team) pts.push_back(s->GetFeetPos());
    const scene::Vec3 v = Sub(e->v2, e->v1);
    const float n = Len(v);
    const float r = n != 0.0f ? 1.0f / n : 0.0f;
    const scene::Vec3 nrm{-(v.z * r), 0.0f, v.x * r};
    const float spacing = CAITuning::Get()->formationLineformationspacing;
    float fit = 0.0f;
    for (int guard = 0; guard < 1000; ++guard) {
        bool clear = true;
        const scene::Vec3 q{p.x + nrm.x * fit, p.y + 0.0f * fit, p.z + nrm.z * fit};
        for (const scene::Vec3& a : pts) {
            // CAISoldier::CloseToPoint 0x246d08: within the radius in x / z
            const float dx = a.x - q.x, dz = a.z - q.z;
            if (std::sqrt(dx * dx + 0.0f + dz * dz) <= spacing) {
                clear = false;
                fit += 0.1f;
            }
        }
        if (clear) break;
    }
    return fit;
}

// CAISoldier::PointReachable 0x24c088. FitToEdge and FindTarget check
// clearance and the line back to the anchor. Only FindTarget checks neighbours.
bool ReachableFromAnchor(const scene::Vec3& p, const scene::Vec3& anchor, float clearance,
                                bool onTeam, bool requireOrigin) {
    auto* map = CAICellmap::Get();
    auto* cell = map->GetCell(p);
    if (!cell || cell->IsBlocked()) return false;
    CAICellmap::EdgeData edge;
    if (map->GetEdgeDataNearPoint(p, nullptr, cell, &edge) && edge.distance < clearance) return false;
    const auto* origin = map->GetCell(anchor);
    if (origin ? origin->IsIndoor() != cell->IsIndoor() : requireOrigin) return false;
    return !map->LineCellCollides(cell, p, anchor, nullptr, nullptr, nullptr, false, nullptr, nullptr, onTeam, false);
}

// CAITeamPickupAction::FindPickupPosition 0x276b58. The four
// approaches are authored relative to the body's horizontal axis.
static void FindPickupPosition(const CAISoldier& carrier, const CAISoldier& casualty,
                                scene::Vec3& destination, CSoldier::Approach& approach) {
    const auto centre = casualty.GetWorldPos();
    const auto feet = carrier.GetFeetPos();
    destination = centre;
    approach = CSoldier::Approach::North;
    if (!casualty.human) return;
    const auto delta = casualty.human->GetHeadPos() - casualty.GetFeetPos();
    const auto axis = scene::Normalize({delta.x, 0, delta.z});
    const scene::Vec3 side{-axis.z, 0, axis.x};
    auto* map = CAICellmap::Get();
    const auto* origin = map->GetCell(feet);
    float nearest = 1e36f;
    // Successful probes are prepended in the original. Visit in reverse
    // insertion order to preserve the first match at equal distances.
    using Approach = CSoldier::Approach;
    const scene::Vec3 offsets[] = {axis * 1.32771f, side * 1.1423f, axis * -1.73495f, side * -1.09474f};
    for (auto direction : {Approach::South, Approach::North, Approach::West, Approach::East}) {
        const auto p = centre + offsets[size_t(direction)];
        // PointReachable 0x24c088, final two switches clear. No path
        // sweep or reservation checks are made for these candidates.
        auto* cell = map->GetCell(p);
        if (!cell || cell->IsBlocked() || (origin && origin->IsIndoor() != cell->IsIndoor())) continue;
        CAICellmap::EdgeData edge;
        if (map->GetEdgeDataNearPoint(p, nullptr, cell, &edge) && edge.distance < 0.8f) continue;
        const float distance = Len(p - feet);
        if (distance < nearest) {
            nearest = distance;
            destination = p;
            approach = direction;
        }
    }
}

// CAITeamPickupAction::SetupFormation 0x2773f0. The pickup action
// replaces FindPickupPosition's initial facing before setting up the team.
bool CAIFormation::SetupPickup(CAITeam& squad, const CAISoldier& carrier, const CAISoldier& casualty,
                               CSoldier::Approach& approach) {
    if (!casualty.human || carrier.role < 1 || carrier.role > 4) return false;
    scene::Vec3 destination;
    FindPickupPosition(carrier, casualty, destination, approach);
    const auto centre = casualty.GetWorldPos();
    const auto inward = scene::Normalize({centre.x - destination.x, 0, centre.z - destination.z});
    Setup(&squad, 7, inward, inward, false, false);
    anchor = centre;
    // FitToBody skips the carrier but PointReachable still tests its
    // offset against every candidate for the other four slots.
    const int slot = carrier.role - 1;
    offsets[slot] = destination - anchor;
    valid[slot] = false;
    FitToTerrain();
    valid[slot] = true;
    return true;
}

// CAIFormation::PointReachable 0x295f28 requires a valid anchor cell.
static bool ReachableSlot(const scene::Vec3& p, const scene::Vec3& anchor, float clearance) {
    return ReachableFromAnchor(p, anchor, clearance, true, true);
}

// FitToTerrain 0x296c50 rotates a blocked offset clockwise in 0.05 radian steps.
// FitToBody 0x2971e0 searches expanding rings and turns one flank toward the casualty.
void CAIFormation::FitToTerrain() {
    const bool body = type == 7;
    const float spacing = CAITuning::Get()->formationLineformationspacing;
    const float clearance = CAITuning::Get()->formationEdgeselectionsnapdistance;
    for (int i = 0; i < 5; ++i) {
        if (!valid[i]) continue;
        const auto available = [&](const scene::Vec3& offset) {
            const auto p = anchor + offset;
            if (!ReachableSlot(p, anchor, clearance)) return false;
            for (int j = 0; j < 5; ++j)
                if (i != j && Len(offset - offsets[j]) < spacing - 0.05f) return false;
            if (body) return true;
            // LocationTaken 0x24f1f0 and DestinationTaken 0x24f318.
            const auto close = [&](const scene::Vec3& q) {
                auto d = q - p;
                return d.x * d.x + d.z * d.z <= spacing * spacing;
            };
            for (auto* s : CAIManager::Get()->USSoldiers()) {
                if (s->team != team && close(s->GetFeetPos())) return false;
                if (s->team == team && s->role == i + 1) continue;
                if (s->squadDestination && close(*s->squadDestination)) return false;
            }
            return true;
        };
        const auto rotate = [&](scene::Vec3 base, float step) {
            for (float angle = -step; angle > -6.2831855f; angle -= step) {
                const float c = scene::det::Cos(angle), s = scene::det::Sin(angle);
                const scene::Vec3 trial{base.x * c + base.z * s, base.y, base.z * c - base.x * s};
                if (!available(trial)) continue;
                offsets[i] = trial;
                return true;
            }
            return false;
        };
        if (!body) {
            if (available(offsets[i])) continue;
            auto base = offsets[i];
            if (Len(base) < 0.1f) base.x += spacing;
            rotate(base, 0.05f);
            continue;
        }
        if (!available(offsets[i])) {
            const auto axis = scene::Normalize(offsets[i]);
            float radius = 1;
            while (radius < 5 && !rotate(axis * radius, 0.1f)) radius += 0.2f;
            if (radius >= 5 && team && !(flags & 2))
                for (auto* s : team->soldiers)
                    if (s->slot == i) {
                        offsets[i] = s->GetFeetPos() - anchor;
                        break;
                    }
        }
        auto flat = offsets[i];
        flat.y = 0;
        facings[i] = Len(flat) > 0 ? scene::Normalize(flat) : scene::Vec3{};
        if (i == ((flags & 1) ? 2 : 3)) facings[i] = facings[i] * -1;
    }
}

// 0x2955b0. A wall too short for three intervals starts half a spacing
// before the anchor. Try each slot along the wall first, then one row back.
bool CAIFormation::FitToCoverZone(CAICellEdge& edge) {
    if (!edge.IsLowWall() || !edge.coverZone || !team) return false;
    CAICellmap::EdgeData nearest;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(anchor, nullptr, nullptr, &nearest) ||
        !nearest.edge || !nearest.edge->coverZone || !nearest.edge->coverZone->ContainsPoint(anchor)) return false;
    const auto& zone = *edge.coverZone;
    const auto along = zone.GetVector();
    const float spacing = CAITuning::Get()->formationLineformationspacing;
    const auto row = zone.GetNormal() * spacing;
    const bool compact = Len(zone.b - zone.a) < spacing * std::min(3, team->GetSoldierCount(true));
    const float interval = compact ? spacing - 0.1f : spacing;
    if (compact) anchor = anchor - along * (0.5f * spacing);
    offsets[3] = row * CalculateLocalFitment(&edge, anchor);
    taken[3] = true;
    for (int i = 4; i >= 0; --i) {
        if (i == 3) continue;
        const auto axis = compact || scene::Dot(offsets[i], along) > 0 ? along : along * -1;
        const auto overlaps = [&](const scene::Vec3& o) {
            for (int j = 3; j >= std::min(3, i + 1); --j) {
                const auto d = o - offsets[j];
                if (scene::Dot(d, d) < interval * interval - 0.001f) return true;
            }
            return false;
        };
        const auto initial = axis * (Len(offsets[i]) * interval);
        auto o = initial + row * CalculateLocalFitment(&edge, anchor + initial);
        if (!zone.ContainsPoint(anchor + o) || overlaps(o)) {
            o = initial;
            for (float step = 0; step + 0.1f <= 3; step += 0.1f) {
                const auto trial = row + axis * step;
                if (!ReachableSlot(anchor + trial, anchor, spacing * 0.5f - 0.05f)) continue;
                const auto fitted = trial + row * CalculateLocalFitment(&edge, anchor + trial);
                if (overlaps(fitted)) continue;
                o = fitted;
                break;
            }
        }
        offsets[i] = o;
        taken[i] = true;
    }
    return true;
}

bool CAIFormation::FitToEdge(CAICellEdge* e, const scene::Vec3& anchorPos, const scene::Vec3& dir, float fitment,
                             int first, int last, const scene::Vec3* requestedFacing) {
    CAICellmap* cm = CAICellmap::Get();
    const CAITuning* tu = CAITuning::Get();
    anchor = anchorPos;
    for (int i = first; i <= last; ++i) taken[i] = false;
    // Setup seeds every facing with the look direction. Keep it before fitting slot 3.
    const scene::Vec3 look = requestedFacing ? *requestedFacing : facings[3];
    const int count = last - first + 1;
    for (int placed = 0; placed < count; ++placed) {
        // the free slot with the shortest standard offset (the first of equals)
        int slot = first;
        float best = 1e36f;
        for (int k = first; k <= last; ++k) {
            const scene::Vec3 o = CAIFormationManager::GetStandardOffset(type, k, dir, false);
            const float l = Len(o);
            if (l < best && !taken[k]) best = l, slot = k;
        }
        const scene::Vec3 so = CAIFormationManager::GetStandardOffset(type, slot, dir, false);
        CAICellmap::EdgeData ed;
        if (!cm->GetEdgeDataNearPoint(anchorPos, nullptr, e->parent, &ed)) return false;
        const scene::Vec3 start = ed.closest;
        const scene::Vec3 v = Sub(e->v2, e->v1);
        const float n = Len(v);
        const float r = n != 0.0f ? 1.0f / n : 0.0f;
        const scene::Vec3 ev{v.x * r, v.y * r, v.z * r};
        const scene::Vec3 nrm{-(v.z * r), 0.0f, v.x * r};
        const bool forward = 0.0f < so.x * ev.x + so.y * ev.y + so.z * ev.z;
        const float target = Len(so) * tu->formationLineformationspacing;
        if (target == 0.0f) {
            // the anchor's slot: off the edge by the fitment (and the local fitment)
            const scene::Vec3 base{start.x + nrm.x * fitment, start.y + 0.0f * fitment, start.z + nrm.z * fitment};
            const float f = CalculateLocalFitment(e, base) + fitment;
            scene::Vec3 p{start.x + nrm.x * f, anchorPos.y, start.z + nrm.z * f};
            if (!ReachableFromAnchor(p, anchorPos, tu->formationEdgeselectionsnapdistance, true, false))
                p = anchorPos;
            offsets[slot] = {p.x - anchorPos.x, p.y - anchorPos.y, p.z - anchorPos.z};
            facings[slot] = FacingAtEdge(*this, slot, so, *e, dir, look, requestedFacing != nullptr);
            taken[slot] = true;
            continue;
        }
        // walk along the edge in FORMATION_POSSEARCHRESOLUTION steps until the slot is the spacing x |offset| away,
        // clear of the placed slots and on this wall (at most 100 steps).
        CAICellEdge* edge = e;
        scene::Vec3 origin = start;
        scene::Vec3 tangent = ev;
        scene::Vec3 normal = nrm;
        bool towardV2 = forward;
        scene::Vec3 end;
        CAICellEdge* nextEdge = nullptr;
        float turnDistance = 0.0f;
        float bevel = 0.0f;
        const auto findTurn = [&] {
            end = towardV2 ? edge->v2 : edge->v1;
            nextEdge = cm->FindSharedClosedEdge(edge->parent, edge, towardV2, nullptr);
            if (nextEdge == edge || nextEdge == e) nextEdge = nullptr;
            // The offset edges join before or after the vertex, depending on its angle.
            const float angle = nextEdge ? CAICellmap::MeasureAngle(edge, nextEdge, towardV2) : 3.1415927f;
            bevel = scene::det::Tan(angle * 0.5f - 1.5707964f) * fitment;
            turnDistance = Len(end - origin) + bevel;
        };
        findTurn();
        float along = 0.0f;
        float total = 0.0f;
        bool done = false;
        for (int step = 1; step <= 100 && !done; ++step) {
            if (turnDistance < along) {
                if (!nextEdge) break;
                total += std::fabs(bevel);
                origin = end;
                edge = nextEdge;
                const scene::Vec3 fromV1 = origin - edge->v1, fromV2 = origin - edge->v2;
                towardV2 = scene::Dot(fromV1, fromV1) < scene::Dot(fromV2, fromV2);
                tangent = scene::Normalize(edge->v2 - edge->v1);
                normal = {-tangent.z, 0.0f, tangent.x};
                along = -bevel;
                findTurn();
                continue;
            }
            const scene::Vec3 onEdge = origin + tangent * (towardV2 ? along : -along);
            const scene::Vec3 base = onEdge + normal * fitment;
            const float f = CalculateLocalFitment(edge, base) + fitment;
            const scene::Vec3 p{onEdge.x + normal.x * f, anchorPos.y, onEdge.z + normal.z * f};
            const scene::Vec3 o = p - anchorPos;
            const CAICell* cell = cm->GetCell(p);
            const CAICellEdge* nearest = cell ? cell->FindNearestEdge(p, false, nullptr, nullptr) : nullptr;
            const bool onWall = nearest && (nearest == edge || nearest->parent == edge->parent);
            if (onWall && !OffsetOverlaps(o, first, last) && !(total < target)) {
                offsets[slot] = o;
                facings[slot] = FacingAtEdge(*this, slot, o, *edge, dir, look, requestedFacing != nullptr);
                done = true;
                break;
            }
            // Truncate the distance after each step. Eight 0.1 m steps must
            // still fall short of the 0.8 m target.
            const auto advance = [tu](float distance) {
                const double next = double(distance) + double(tu->formationPossearchresolution);
                const float rounded = float(next);
                return std::fabs(double(rounded)) > std::fabs(next) ? std::nextafter(rounded, 0.0f) : rounded;
            };
            along = advance(along);
            total = advance(total);
        }
        if (!done) return false;
        taken[slot] = true;
    }
    return true;
}

void CAIFormation::FitToLanding(const CAICellEdge& edge, const scene::Vec3& position) {
    anchor = position;
    scene::Vec3 center{};
    for (const scene::Vec3& offset : offsets) center = center + (anchor + offset);
    center = center * 0.2f;

    CAICellmap& map = *CAICellmap::Get();
    CAICell* cell = map.GetCell(anchor);
    for (size_t i = 0; i < std::size(offsets); ++i) {
        const scene::Vec3 slot = anchor + offsets[i];
        facings[i] = scene::Normalize(slot - center);
        CAICellmap::EdgeData adjacent;
        if (cell && map.GetEdgeDataNearPoint(slot, nullptr, cell, &adjacent) && adjacent.edge &&
            (adjacent.edge->typeBits & 0x40) && adjacent.distance < CAITuning::Get()->scanningMindistancetoscanaway) {
            facings[i] = adjacent.edge->InwardNormal();
        }
    }
    facings[2] = facings[3] = edge.InwardNormal() * -1.0f;
}

// ---- CAITeamAvoider

void CAITeamAvoider::Setup(CAITeam* t, const scene::Vec3& tg, const CAIFormation& f, CAITeamMoveFormationAction* a) {
    team = t;
    target = tg;
    formation = f;
    clock = 0;
    routes.clear();
    // g_bFormationAvoid (0x70efb6) is 1
    for (CAISoldier* s : t->soldiers) {
        CAIRoute r;
        r.soldier = s;
        const int slot = s->slot % 5;
        r.dest = Add(formation.offsets[slot], formation.anchor);
        r.facing = formation.facings[slot];
        r.target = target;
        r.from = s->GetFeetPos();
        r.singleFile = true;  // SingleFileNeeded 0x2a31a8
        // CalculatePriority: 1000 - |the soldier's position (slot 12, its feet) - the target|; +0x98 bit 13: 0
        r.priority = 1000.0f - Len(Sub(s->GetFeetPos(), r.target));
        if ((s->flags98 >> 13) & 1) r.priority = 0;
        // InsertSorted: after the last route with a priority not below it (the head when it is higher than the head)
        size_t at = 0;
        if (!routes.empty() && !(routes[0].priority < r.priority)) {
            at = 1;
            while (at < routes.size() && !(routes[at].priority < r.priority)) ++at;
        }
        routes.insert(routes.begin() + long(at), r);
    }
    // the lead-offs: every route before this one (single file: the other route's soldier at this route's start)
    for (size_t i = 0; i < routes.size(); ++i) {
        routes[i].leadOffs.clear();
        for (size_t j = 0; j < routes.size() && routes[j].soldier != routes[i].soldier; ++j)
            routes[i].leadOffs.insert(routes[i].leadOffs.begin(), int(j));  // (sorted by an ETA of 0: each at the head)
    }
    // CalculateStallTime(route, previous, false): the longest of (lead-off ETA 0 + its route's stall + 0.5 - 0)
    for (CAIRoute& r : routes) {
        float best = -1e36f;
        for (int j : r.leadOffs) {
            float st = 0.0f + routes[size_t(j)].stall + 0.5f - 0.0f;
            if (st < 0.0f) st = 0.0f;
            if (best < st) best = st;
        }
        if (best < 0.0f) best = 0.0f;
        r.stall = best;
    }
    // (the path actions' potential obstacles (the lead-offs' slots, 0.7 m): with AdjustPathForObstacles)
    (void)a;
}

const CAIRoute* CAITeamAvoider::GetRoute(CAISoldier* s) const {
    for (const CAIRoute& r : routes)
        if (r.soldier == s) return &r;
    return nullptr;
}

bool CAITeamAvoider::ClearToMove(CAISoldier* s) const {
    const CAIRoute* r = GetRoute(s);
    return !r || !(clock < r->stall);
}

// ---- CAITeamMoveFormationAction

// Keep the UI roster intact. Each action operates on its own subgroup
// while the soldiers still identify their parent team to the HUD and scripts.
struct CAITeamMoveFormationAction::BoundGroups {
    CAITeam leading, trailing;
    CAITeam* parent = nullptr;

    ~BoundGroups() {
        if (!parent) return;
        for (auto* group : {&trailing, &leading})
            for (auto* member : group->soldiers)
                if (member->buddy == group) member->buddy = nullptr;
        parent->flags200 &= ~4u;
    }
    CAITeamFireAction* cover = nullptr;
    CAITeamFireAction* first = nullptr;
    CAITeamFireAction* second = nullptr;
    bool redirected = false;  // +0x270 bit 10
    bool suppress = false;    // +0x270 bit 5

    // 0x26b51c and 0x26b92c pass the bound formation (+0xf8),
    // step zero and type 2. Only the leading group gets bit 16.
    bool Replace(CAITeamMoveFormationAction& move, bool trailingGroup) {
        auto& slot = trailingGroup ? second : first;
        auto& group = trailingGroup ? trailing : leading;
        slot->Finish(trailingGroup);
        auto order = std::make_unique<CAITeamFireAction>();
        if (!order->Setup(group, suppress, 0, move.target.box, true)) return false;
        order->bulletType = 2;
        order->formation = move.formation;
        order->formation.team = &group;
        order->bits |= 0x80;
        if (trailingGroup) order->bits &= ~0x10000u;
        slot = order.get();
        move.AddSubAction(std::move(order));
        return true;
    }
};

CAITeamMoveFormationAction::CAITeamMoveFormationAction() = default;
CAITeamMoveFormationAction::~CAITeamMoveFormationAction() = default;

bool CAITeamMoveFormationAction::Setup(CAITeam& t, const scene::Vec3& p, CAICellEdge* e, const Params& pr) {
    mflags = (mflags & ~0x10u) | (pr.sub ? 0x10u : 0u);
    if (pr.sub) flags |= 0x80;
    if (!CAISequenceAction::Setup({nullptr, &t}, pr.start, 0)) return false;
    if (!(unsigned(t.soldiers.size() - 1) < 5u && t.leader) && !pr.sub) return false;
    bound = pr.bound;
    boundArrived = false;
    if (bound) target = pr.target;
    movePosture = pr.movePosture;
    mflags = (mflags & 0xffff8012u) | (pr.flag16 ? 1u : 0u) | (pr.handSignal ? 4u : 0u) | (pr.indoorFlag ? 0x40u : 0u) |
             (pr.flag21 ? 0x80u : 0u) | (pr.deviate ? 0x800u : 0u) | (pr.flag25 ? 0x4000u : 0u);
    priority = pr.priority;
    edge = e;
    if (!pr.facing) {
        dir = {};
        facing = {};
    } else {
        mflags |= 0x1000;
        facing = *pr.facing;
        dir = facing;
    }
    if (pr.type == 5) mflags |= 0x108;  // fixed landing direction and no cancel-move cue
    // Setup_DataAndDir
    team = &t;
    leader = t.leader;
    pos = p;
    UpdateDirDist();
    if (pr.fitted) formation = *pr.fitted;
    else if (!SetupFormations(pr.type, false)) return false;
    if (!(mflags & 0x10)) {
        flags |= kWaitLateSetup;
        t.DeltaMoveActionDepth(1);
    } else {
        Finish(true);
    }
    return true;
}

// CalcDirAtPos 0x24fc60 uses the queried vertex even when an order
// supplies its own edge. CalcDirAtLoc 0x24fd70 dispatches on the position
// code. ValidateFacings passes the same vector for both outputs.
static void CalcDirAtLoc(const CAITeam& team, const scene::Vec3& pos, const CAICellmap::EdgeData& near,
                         CAICellEdge* edge, int code, scene::Vec3& facing, scene::Vec3& dir) {
    if (edge && (code == CAICellmap::kPosCorner || code == CAICellmap::kPosDoor)) {
        // 0x24fdf8 faces toward the nearest endpoint, 0x2500d8 away.
        const auto tangent = scene::Normalize(edge->v2 - edge->v1);
        const auto delta = near.vertex - edge->v1;
        const bool atFirst = std::abs(delta.x) <= 0.01f && std::abs(delta.y) <= 0.01f && std::abs(delta.z) <= 0.01f;
        facing = atFirst == (code == CAICellmap::kPosCorner) ? tangent * -1.0f : tangent;
    } else if (edge && code == CAICellmap::kPosStairs) {
        facing = edge->InwardNormal() * -1.0f;
    } else if (edge && (code == CAICellmap::kPosWall || code == CAICellmap::kPosWallBit5)) {
        facing = edge->InwardNormal();
        if (edge->IsLowWall()) {
            facing = facing * -1.0f;
            auto delta = team.leader ? pos - team.leader->GetFeetPos() : scene::Vec3{};
            delta.y = 0;
            dir = scene::Normalize(delta);
            return;
        }
    } else if (code == CAICellmap::kPosOpen && team.leader) {
        auto delta = pos - team.leader->GetFeetPos();
        delta.y = 0;
        facing = scene::Normalize(delta);
    }
    dir = facing;
}

void CAITeamMoveFormationAction::UpdateDirDist() {
    const scene::Vec3 lp = team->leader ? team->leader->GetFeetPos() : pos;
    dist = Len(Sub(lp, pos));
    scene::Vec3 calculated{};
    CAICellmap::EdgeData near;
    if (CAICellmap::Get()->GetEdgeDataNearPoint(pos, nullptr, nullptr, &near)) {
        posCode = (mflags & 0x100) ? CAICellmap::kPosStairs : near.code;
        CalcDirAtLoc(*team, pos, near, edge ? edge : near.edge, posCode, facing, calculated);
    }
    if (!(mflags & 0x1000)) dir = calculated;
    dir2 = facing;
}

// CAITeam::ValidateFacings 0x250f30. The only caller excludes types
// 5..8, so the type 7 rear slot exception cannot be reached here.
static void ValidateFacings(CAITeam& team) {
    for (auto* member : team.soldiers) {
        if (member->IsBusy()) continue;
        const auto pos = member->GetWorldPos();
        const auto stop = member->GetStopFacing();
        CAICellmap::EdgeData near;
        if (!CAICellmap::Get()->GetEdgeDataNearPoint(pos, nullptr, nullptr, &near)) continue;
        auto* edge = near.edge;
        if (!edge || edge->IsLowWall() || (edge->typeBits & 0x20) ||
            near.distance >= CAITuning::Get()->scanningMindistancetoscanaway ||
            scene::Dot(stop, edge->InwardNormal()) >= -0.2f) continue;

        auto corrected = scene::Normalize(edge->v2 - edge->v1);
        if (scene::Dot(corrected, stop) < 0) corrected = corrected * -1.0f;
        CalcDirAtLoc(team, pos, near, edge, near.code, corrected, corrected);
        member->SetStopFacing(corrected);
    }
}

bool CAITeamMoveFormationAction::SetupFormations(int ty, bool b) {
    if (!(mflags & 0x10)) team->formationType = 0;
    bool closer = false;
    if ((ty == 2 || ty == 6) && edge) closer = Len(pos - edge->v1) < Len(pos - edge->v2);
    formation.Setup(team, ty, facing, dir, (mflags >> 14) & 1, closer || b);
    formation.anchor = pos;
    switch (ty) {
    case 1:
        if (edge && formation.FitToCoverZone(*edge)) pos = formation.anchor;
        else if (edge && !FitFormationToEdge()) return false;
        break;
    case 2:
    case 3:
        // FitToCorner 0x2969e8 runs the edge search with column or offset column slots.
        if (edge) FitFormationToEdge();
        break;
    case 4:
    case 7:
        formation.FitToTerrain();
        break;
    case 5:
        if (edge) formation.FitToLanding(*edge, pos);
        break;
    case 6:
        if (edge) {
            // FitToCornerFire 0x296948 preserves the two front offsets.
            const auto second = formation.offsets[2], first = formation.offsets[3];
            FitFormationToEdge();
            formation.offsets[2] = second;
            formation.offsets[3] = first;
        }
        break;
    default:
        break;
    }
    return true;
}

bool CAITeamMoveFormationAction::FitFormationToEdge() {
    return formation.FitToEdge(edge, pos, facing, CAITuning::Get()->formationEdgeselectionsnapdistance, 0, 4,
                               mflags & 0x1000 ? &dir : nullptr);
}

// CAISoldierPeekAction (0x2622d8, 0x262830, 0x262a90). The leader waits
// for his own path, independently of the other three soldiers.
class CAISoldierPeekAction final : public CAIAction {
public:
    scene::Vec3 destination;
    bool first = false;
    float remaining = 0;

    bool Update(float dt) override {
        if (!CAIAction::Update(dt)) return false;
        auto* s = actor.soldier;
        if (!s || !s->human || !s->team || s->IsDeadOrKnockedOut()) {
            Finish(true);
            return false;
        }
        if (!(flags & kLateSetupDone)) {
            for (auto* a : s->actions)
                if (a != this && !a->Finished() && !(a->flags & kNoStep)) return true;
            LateSetup();
            CAICellmap::EdgeData ed;
            if (!(s->team->flags200 & 0x100) ||
                !CAICellmap::Get()->GetEdgeDataNearPoint(destination, nullptr, nullptr, &ed) || !ed.edge) {
                Finish(true);
                return false;
            }
            first = Len(destination - ed.edge->v1) < Len(destination - ed.edge->v2);
            return true;
        }
        if (!started) {
            if (s->human->IsMoving()) return true;
            started = true;
            const int trigger = first ? 22 : 21;
            if (s->human->TriggerAnimation(trigger)) {
                for (const auto& anim : s->human->queue)
                    if (anim.trigger == trigger) remaining = anim.duration * 0.5f;  // 0x262a20
            }
            return true;
        }
        if (remaining > 0) {
            remaining -= dt;
            return true;
        }
        // GlanceAroundCorner 0x262368. Offset the eye along the edge and
        // look across it. New contacts follow the ordinary sighting path.
        if (auto* edge = s->cacheEdge) {
            const auto tangent = scene::Normalize(edge->v2 - edge->v1);
            const auto eye = SoldierEyePos(s) + tangent * (first ? -1.0f : 1.0f);
            const scene::Vec3 direction{tangent.z, 0, -tangent.x};
            s->threatTracker.GlanceFromPos(*s, CAIManager::Get()->GetHumanTargetList(), eye, direction);
            if (!s->threatTracker.ChooseThreat())
                CAIVOManager::Get()->Send({0xa6e2cc2au, s->team, s, nullptr, {}});
        }
        Finish(true);
        return false;
    }

private:
    bool started = false;
};

// CAITeam::SetScanPermission 0x253600. Only bit 11 bypasses the
// scanner's unfinished-action check. All other scan rules still apply.
static void SetScanPermission(CAISoldier& soldier, bool enabled) {
    constexpr uint64_t mask = 1ull << 11;
    soldier.flags98 = (soldier.flags98 & ~mask) | (enabled ? mask : 0);
}

// CAITeamBoundAction::LateSetup 0x269e00, non-suppressing order.
bool CAITeamMoveFormationAction::SetupBoundGroups() {
    if (team->flags200 & 4) return false;
    groups = std::make_unique<BoundGroups>();
    auto& g = *groups;
    g.leading.side = g.trailing.side = team->side;
    g.leading.leader = leader;
    std::vector<uint16_t> slots;
    formation.AssignRole(team->soldiers, &slots);
    for (size_t i = 0; i < team->soldiers.size(); ++i) {
        auto* member = team->soldiers[i];
        member->slot = slots[i];
        auto& group = team->BoundsWithLeader(*member) ? g.leading : g.trailing;
        group.soldiers.push_back(member);
    }
    if (g.trailing.soldiers.empty()) return false;
    // Split 0x251528 prepends the leader then roles 3, 2, 1 and 5.
    g.parent = team;
    team->flags200 |= 4;
    for (auto* group : {&g.trailing, &g.leading}) {
        group->buddyParent = team;
        group->flags200 = 0x289 | (team->flags200 & 0x100);  // CAIBuddyTeam::Setup 0x245580
        auto order = [this](const CAISoldier* s) {
            return s == leader ? 4 : s->role == 5 ? 0 : s->role;
        };
        std::stable_sort(group->soldiers.begin(), group->soldiers.end(),
                         [&](auto* a, auto* b) { return order(a) < order(b); });
        if (group == &g.trailing) {
            group->leader = group->soldiers.back();
            // With a carrier in a three-member team, role 2 still leads.
            if (team->soldiers.size() != 2)
                for (auto* member : group->soldiers)
                    if (member->role == 2) group->leader = member;
        }
        for (auto* member : group->soldiers) member->buddy = group;
        group->threatPool.Resync(*group);
    }
    team->threatPool.Resync(*team);
    auto add = [&](CAITeam& group, uint16_t phase) -> CAITeamFireAction* {
        auto fire = std::make_unique<CAITeamFireAction>();
        if (!fire->Setup(group, false, phase, phase == 3 ? target.box : arrival, phase != 5)) return nullptr;
        fire->bulletType = 2;
        if (phase != 3) {
            // Setup 0x271828 replaces both origins when given a position and a box.
            fire->box.pos = fire->box.viewerPos = fire->pos110 = pos + scene::Vec3{0, 1, 0};
            fire->formation = formation;
            fire->formation.team = &group;
            fire->bits = (fire->bits & ~0x10400u) | 0x80a0;
        }
        auto* child = fire.get();
        AddSubAction(std::move(fire));
        return child;
    };
    g.cover = add(g.trailing, 3);
    g.first = add(g.leading, 4);
    g.second = add(g.trailing, 5);
    return g.cover && g.first && g.second;
}

bool CAITeamMoveFormationAction::IsMovingBound() const {
    return bound && !Finished() && IsMove();
}

// 0x26b3a0. The initial non-suppressing split has no separate
// trailing movement child (+0xe8). Its arrival test is +0xf4.
bool CAITeamMoveFormationAction::SetNewArrivalTeamFireOrder(const CTargetBoxInfo& box, bool suppress) {
    if (!groups || !groups->first || !groups->first->InPosition() ||
        (groups->second && groups->second->InPosition())) return false;
    groups->suppress = suppress;
    target.box = box;  // +0x1a0. Keep the original translated copy at +0x204.
    if (!groups->Replace(*this, false)) {
        Finish(true);
        return false;
    }
    groups->redirected = true;
    return true;
}

// 0x26b610. The group can be in position while still engaging.
bool CAITeamMoveFormationAction::UpdateBoundGroups(float dt) {
    // 0x26b610 runs the sequence before LateSetup. Bit 5 holds step
    // zero for the setup tick. An ordinary move (0x2762b8) differs.
    if (!CAISequenceAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) LateSetup();
    if (Finished() || !groups) return false;
    auto& g = *groups;
    if (step == start + 3 && g.cover->InPosition()) {
        SignalAll(++step);
    } else if (step == start + 4 && g.first->InPosition()) {
        for (auto* member : g.leading.soldiers) SetScanPermission(*member, false);
        g.cover->Finish(true);
        SignalAll(++step);
        team->SetMoveActionDepth(0);
    } else if (!boundArrived && !g.suppress && g.second->InPosition()) {
        // Suppression waits for +0xe8 instead. It stays null for an
        // order redirected during an ordinary split.
        boundArrived = true;
        team->SetMoveActionDepth(0);
        g.leading.flags13c |= 1;
        g.trailing.flags13c |= 1;
        if (g.redirected && !(g.first->bits & 1) && !g.Replace(*this, true)) {
            Finish(true);
            return false;
        }
    }
    return true;
}

void CAITeamMoveFormationAction::LateSetup() {
    CAIAction::LateSetup();
    mflags &= ~2u;
    if (dist < CAITuning::Get()->moveformationMindistforhandsignal) mflags &= ~4u;
    // Setup_HandSignal: g_AIUseHandSignals (0x70efac) is 1: nothing
    // CAITeamBoundAction::LateSetup 0x269e00, before Split.
    if (bound) {
        // +0x1a0 and +0x204 share the cone. Move its origin relative to
        // the midpoint of the leader and the team, before splitting.
        auto& box = target.box;
        box.viewerPos = (team->GetCentroid() + leader->GetFeetPos()) * 0.5f;
        arrival = box;
        arrival.viewerPos = pos;
        arrival.pos = (box.pos - box.viewerPos) + pos;
        if (const auto* contact = leader->threatTracker.ChooseThreatInArc(box.cosine, box.dir, box.pos))
            arrival.dir = scene::Normalize(contact->lastKnown - arrival.pos);
        for (auto* member : team->soldiers) SetScanPermission(*member, true);
        // SetupAction_NeedBound 0x29bdb8 always returns false through
        // its suppression out parameter, including Cross repeat orders.
        if (!SetupBoundGroups()) Finish(true);
        return;
    }
    if (!SetupMovement()) {
        Finish(true);
        return;
    }
    if ((mflags & 0x80) && leader && !leader->threatTracker.ChooseThreat() && posCode == CAICellmap::kPosCorner) {
        auto peek = std::make_unique<CAISoldierPeekAction>();
        peek->Setup({leader, nullptr}, 0, 0);
        peek->flags |= kNoStep;
        peek->destination = formation.anchor + formation.offsets[leader->slot % 5];
        AddSubAction(std::move(peek));
    }
}

bool CAITeamMoveFormationAction::SetupMovement() {
    // CAIFormation::Assign(pos, the leader's world position, the team's soldiers, the leader, slots, reform 3)
    std::vector<uint16_t> slots;
    formation.AssignRole(team->soldiers, &slots);
    for (size_t i = 0; i < team->soldiers.size(); ++i) team->soldiers[i]->slot = slots[i];
    // (g_AIPostureSync (0x70efbb) is 0: no CAITeam::SyncForMove)
    for (CAISoldier* s : team->soldiers) {
        const int slot = s->slot % 5;
        if (!formation.valid[slot]) continue;
        // SetupMovement rolls half experience independently for the offset and facing.
        if ((mflags & 0x800) && !s->HasExperience()) formation.DeviateOffset(slot, pos);
        scene::Vec3 dest = Add(formation.anchor, formation.offsets[slot]);
        int fslot = slot;
        if ((mflags & 0x800) && !s->HasExperience())
            fslot = (CRandomManager::Get()->GetAIRand()->GetRand() & 0xffffu) % 5;
        const scene::Vec3 f = formation.facings[fslot];
        const int stop = s->ChooseStopPosture(formation.type, edge, priority, (mflags >> 6) & 1, dest);
        auto pa = std::make_unique<CAISoldierPathAction>();
        const uint32_t bits = ((mflags >> 10) & 1) ? 0x8u : 0u;  // (+0x1d4 bit 10 -> the path action's bit 3)
        if (pa->Setup(0.0f, *s, dest, f, s->IsCarrying() ? MOVE_CARRY : movePosture,
                      s->IsCarrying() ? IDLE_KNL_CARRY : stop, 0, 0, (mflags >> 9) & 1, this, bits)) {
            pathActions.insert(pathActions.begin(), pa.get());
            AddSubAction(std::move(pa));
        }
    }
    return true;
}

CAISoldierPathAction* CAITeamMoveFormationAction::GetPathAction(CAISoldier* s) {
    for (CAISoldierPathAction* p : pathActions)
        if (p->soldier == s) return p;
    return nullptr;
}

bool CAITeamMoveFormationAction::Update(float dt) {
    if (bound) return UpdateBoundGroups(dt);
    if (flags & kSuspended) return !(flags & kFinished);
    if (!(flags & kLateSetupDone)) LateSetup();
    if (flags & kFinished) return false;
    bool run = true;
    if (step == start) {
        if (!(mflags & 0x20)) {
            mflags |= 0x20;
            avoider.Setup(team, pos, formation, this);
        }
        const CAISoldier* squadLeader = CAIManager::Get()->SquadLeader();
        if ((squadLeader && squadLeader->GesticulatorBusy(true)) || (leader && leader->GesticulatorBusy(true))) {
            run = false;
        } else if ((mflags & 6) == 4) {
            mflags |= 2;
            run = false;
        } else if (!(mflags & 0x20)) {
            run = false;
        }
    }
    if (run) {
        if (!CAISequenceAction::Update(dt)) return false;
        UpdateDirDist();
        avoider.Update(dt);
        // (CReplayManager +0x14b; the viewed soldier of this team finished: DeltaMoveActionDepth(-1), bit 13)
        coop::PlayerScope owner(coop::Split() ? coop::Owner(UIGetTeamID(team)) : coop::current);
        CHUDCmd* h = CHUDCmd::Get();
        CAISoldier* v = h->viewed;
        if (!(mflags & 0x2000) && v && v->team == team) {
            bool busy = false;
            for (CAISoldierPathAction* p : pathActions)
                if (p->soldier == v && !p->Finished()) busy = true;
            if (!busy) {
                team->DeltaMoveActionDepth(-1);
                mflags |= 0x2000;
            }
        }
    }
    return !(flags & kFinished);
}

void CAITeamMoveFormationAction::Finish(bool cancelled) {
    if (Finished()) return;
    // 0x2760b0 dispatches Command_CancelMove before the path actions stop the soldiers.
    // Finish(false) interrupts a move. Normal compound completion calls Finish(true).
    if (!bound && !cancelled && !(mflags & 0x18))
        CAIVOManager::Get()->Dispatch({0x35810275u, team, nullptr, nullptr, {}});
    CAICompoundAction::Finish(cancelled);
    const bool regroup = groups && groups->parent;
    groups.reset();
    if (regroup) {
        // Regroup 0x251740 calls ResetFormationPositions 0x24f9e0.
        for (auto* member : team->soldiers) member->slot = uint16_t(member->role - 1);
        team->threatPool.Resync(*team);
        if (!team->soldiers.empty()) team->flags13c |= 1;  // Bound Finish 0x26b1e8
    }
    pathActions.clear();
    // CAITeamBoundAction::Finish 0x26b1e8, including interrupted moves.
    if (bound)
        for (auto* member : team->soldiers) SetScanPermission(*member, false);
    if (mflags & 0x10) return;
    team->formationType = formation.type;
    team->formationPos = pos;
    team->formationDir = facing;
    if (bound) {
        // 0x26b350 queues the cue after compound cleanup. Neither bound
        // arrival nor Finish dispatches the formation move completion.
        if (!cancelled) CAIVOManager::Get()->Send({0x35810275u, team, nullptr, nullptr, {}});
        team->DeltaMoveActionDepth(-1);
        if (!CCinematicManager::Get()->Cineractive()) team->SetSelfPreservationLockoutDeep(false);
        team->SetMoveActionDepth(0);
        return;
    }
    if (formation.type < 5 || formation.type > 8) ValidateFacings(*team);  // 0x276208
    if (!(mflags & 0x2000)) team->DeltaMoveActionDepth(-1);
    script::CScriptManager::Get()->NotifyMoveActionDone(team->crc, formation.type, pos, facing);
}

// A treated or put down casualty back with his team (TreatAction 0x267d78 state 4, CASEVAC Update 0x26c878 state 3):
// within 15 m (horizontal) of the team root's leader CAIManager::AddSoldier, else the "go back" line 0x7188db0c and
// +0x98 bit 32 (Idle 0x248470 retries the join). The CASEVAC action's own rejoin also needs the root's +0x200 bit 2
// clear.
static void ReturnToTeam(CAISoldier& patient, CAITeam* lineTeam, bool rootFlag) {
    auto* team = patient.team;
    if (!team || !team->leader || team->leader == &patient) return;
    const auto delta = patient.GetWorldPos() - team->leader->GetWorldPos();
    if ((!rootFlag || !(team->flags200 & 4)) && delta.x * delta.x + delta.z * delta.z < 225) {
        CAIManager::Get()->Rejoin(patient);
        return;
    }
    CAIVOManager::Get()->Send({0x7188db0cu, lineTeam, &patient, nullptr, {}});
    patient.flags98 |= 1ull << 32;
}

// CAISoldier::Secure 0x24bf40 / AidedUnsecure: +0x98 bit 7 marks a casualty someone is looking after (no pickup
// cursor, no second medic). The request for state 5 is ignored by CSoldier::SetDamageState 0x119568.
static void Secure(CAISoldier& s) { s.flags98 |= 0x80; }
static void AidedUnsecure(CAISoldier& s) { s.flags98 &= ~uint64_t(0x80); }
// IsKOd 0x49aa40: the damage states 4 and 5
static bool IsKOd(const CAISoldier& s) { return s.body && s.body->bodyState == 4; }

// CAISoldierTreatAction (100 bytes; Setup 0x2678e0, FindAidPosition 0x267b90, Update 0x267d78): the station's medic
// walks to the casualty, the paired aid clips play, the patient returns to his team and the medic walks back.
class CAISoldierTreatAction final : public CAISequenceAction {
    CAISoldier* patient = nullptr;  // +0x2c
    int state = 0;                  // +0x30
    scene::Vec3 home, homeFacing;   // +0x50, +0x44
    scene::Vec3 aid, aidFacing;     // +0x38.., the aid position and facing
    bool ko = false;                // +0x5c
    bool line = false;              // +0x5d (the "patched up" line still to come)
    float timer = 0;                // +0x60

    bool Walk(const scene::Vec3& pos, const scene::Vec3& dir) {
        auto path = std::make_unique<CAISoldierPathAction>();
        auto& medic = *actor.soldier;
        const auto delta = pos - medic.GetFeetPos();
        if (!path->Setup(0, medic, pos, dir, scene::Dot(delta, delta) > 6.25f, 0, 0, 0, false, nullptr, 0))
            return false;
        AddSubAction(std::move(path));
        return true;
    }

public:
    bool Setup(CAISoldier& medic, CAISoldier& target) {
        if (!medic.body || !target.body || !target.body->world || !CAISequenceAction::Setup({&medic, nullptr}, 0, 0))
            return false;
        patient = &target;
        ko = IsKOd(target);
        home = medic.GetFeetPos();
        homeFacing = medic.GetStopFacing();
        // FindAidPosition 0x267b90 (the casualty's matrix: the medic kneels at his side). The walking wounded's
        // CAISoldier::FindTarget(1.14) approach is not reached: the CASEVAC action only hands over knocked out
        // casualties (Update 0x26c878 drop state 1).
        const auto pose = target.body->world->World(target.body->node);
        aid = scene::TransformPoint({-.724f, 0, .499f}, pose);
        aidFacing = scene::TransformVector({.88f, 0, -.474f}, pose);
        if (ko) Secure(target);
        cflags |= 2;
        return true;
    }

    bool Update(float dt) override {
        if (!CAISequenceAction::Update(dt)) return false;
        auto& medic = *actor.soldier;
        if (medic.IsDeadOrKnockedOut()) {
            Finish(true);
            return false;
        }
        auto* voice = CAIVOManager::Get();
        switch (state) {
        case 0:
            state = 1;
            [[fallthrough]];
        case 1:
            if (!Walk(aid, aidFacing)) {
                Finish(true);
                return false;
            }
            state = 3;
            break;
        case 3: {
            if (!medic.IsFinished(this)) break;
            voice->Send({0x1bc6d11du, nullptr, &medic, patient, {}});
            // 0x267d78, knocked-out patient. Unlike Chapter 1's scripted aid, both endpoints stand.
            if (auto* civ = dynamic_cast<CCivilian*>(medic.body))
                civ->QueueCustomAnim("civ_std_aid", CCivilian::Stand, CCivilian::Stand, true, true);
            medic.SetStopPosture(IDLE_STD, false, true);
            // SetDamageState(0) with sld1_aided_toStd, then MAICASEVAC {the patient's team, the patient}
            patient->human->Revive();
            patient->SetStopPosture(IDLE_STD, false, true);
            script::CScriptManager::Get()->SoldierRevived(patient);
            script::CScriptManager::Get()->NotifyCasevac(patient->team, patient);
            CHUDCmd::HandleCasevac(patient->team, patient);
            timer = 0;
            line = true;
            state = 4;
            break;
        }
        case 4:
            if (line) {
                if (timer >= 6.3f) {
                    voice->Send({0x00661ce7u, nullptr, patient, nullptr, {}});
                    line = false;
                } else {
                    timer += dt;
                }
            }
            if (!medic.body->IsIdle() || !patient->body->IsIdle()) break;
            if (ko && patient->team) ReturnToTeam(*patient, nullptr, false);
            // 0x268450: the treated casualty takes his weapon back from the ground
            if (ko && patient->human) patient->human->GrabWeapon();
            state = 5;
            [[fallthrough]];
        case 5:
            if (!Walk(home, homeFacing)) {
                Finish(true);
                return false;
            }
            state = 6;
            break;
        case 6:
            if (medic.IsFinished(this)) Finish(true);
            break;
        }
        return !Finished();
    }
};

// CAITeamCASEVACAction 0x26ba10.
bool CAITeamCASEVACAction::Setup(CAITeam& team, const scene::Vec3& position, CAICellEdge* orderEdge, int travel,
                                 int id, bool live) {
    if (!team.leader || !CAISequenceAction::Setup({nullptr, &team}, 0, 0)) return false;
    preview = live;
    if (preview) flags |= kBackground;
    stationId = id;
    cancelled = false;
    busy = 0;
    carrying = CarryingWounded();
    pos = position;
    edge = orderEdge;
    if (!preview) {
        const auto* station = CMovementCursor::GetCasevac(id);
        canRefill = station && station->CanRefillTeam(UIGetTeamID(&team));
        refillState = canRefill ? 0 : 5;
        posture = travel;
        resupplier = nullptr;
        cinematic = false;
        dropState = 2;
    }
    if (!SetupFormation(preview)) return false;
    if (!preview) {
        team.DeltaMoveActionDepth(1);
        cflags |= 2;
    } else {
        Finish(true);
    }
    return true;
}

// 0x26bda0
bool CAITeamCASEVACAction::CarryingWounded() const {
    return std::any_of(actor.team->soldiers.begin(), actor.team->soldiers.end(),
                       [](const CAISoldier* s) { return s->IsCarrying(); });
}

// 0x26bdf8: carrying, the highest role first (the team leader keeps watch otherwise), else the lowest
CAISoldier* CAITeamCASEVACAction::ChooseResupplier() const {
    for (int i = 0; i < 4; ++i) {
        const int role = carrying ? 4 - i : 1 + i;
        for (auto* s : actor.team->soldiers)
            if (s->role == role && !s->IsCarrying() && !s->IsDeadOrKnockedOut()) return s;
    }
    return nullptr;
}

// CAISoldier::PointReachable 0x24c088 as FindReachablePoint calls it (no line test, the taken points and the other
// standing humans checked): a free cell, the nearest edge at least `clearance` away, indoors like the soldier's own
// cell, nothing within FORMATION_LINEFORMATIONSPACING.
static bool PointReachable(const CAISoldier& s, const scene::Vec3& p, float clearance,
                           const std::vector<scene::Vec3>& used) {
    auto* map = CAICellmap::Get();
    auto* cell = map->GetCell(p);
    if (!cell || cell->IsBlocked()) return false;
    CAICellmap::EdgeData edge;
    if (map->GetEdgeDataNearPoint(p, nullptr, cell, &edge) && edge.distance < clearance) return false;
    if (const auto* own = map->GetCell(s.GetFeetPos()); own && own->IsIndoor() != cell->IsIndoor()) return false;
    const float spacing = CAITuning::Get()->formationLineformationspacing;
    for (const auto& u : used)
        if (CAISoldier::CloseToPoint(p, u, spacing)) return false;
    for (const auto* other : CAIManager::Get()->GetHumanTargetList())
        if (other != &s && !other->IsDeadOrKnockedOut() && CAISoldier::CloseToPoint(p, other->GetWorldPos(), spacing))
            return false;
    return true;
}

// CAISoldier::FindReachablePoint 0x24c930: the point itself, else rings `step` apart out to `radius`, `step` apart
// along each ring, starting behind (-pi).
static bool FindReachablePoint(const CAISoldier& s, scene::Vec3& p, float radius, float step,
                               const std::vector<scene::Vec3>& used) {
    if (PointReachable(s, p, .8f, used)) return true;
    for (float r = step; r <= radius + 1e-4f; r += step) {
        for (float a = -3.14159265f; a < 3.14159265f; a += step / r) {
            const scene::Vec3 q{p.x + scene::det::Sin(a) * r, p.y, p.z + scene::det::Cos(a) * r};
            if (PointReachable(s, q, .8f, used)) {
                p = q;
                return true;
            }
        }
    }
    return false;
}

// 0x26bed8: a line across the approach, 0.9 m apart and centred on the order point (1.2 m in from each end); a
// carrier stands 0.75 m further in with room for the casualty beside him.
bool CAITeamCASEVACAction::SetupFormation(bool live) {
    auto& team = *actor.team;
    auto dir = pos - team.leader->GetFeetPos();
    dir.y = 0;
    if (scene::Dot(dir, dir) == 0) dir = {0, 0, 1};
    dir = scene::Normalize(dir);
    const scene::Vec3 across{dir.z, 0, -dir.x};
    formation.Setup(&team, 8, dir, dir, live, false);
    formation.anchor = pos;
    const float n = float(team.soldiers.size());
    auto p = pos - across * ((n * .5f - .5f) * 1.2f);
    std::vector<scene::Vec3> used;
    // the list order is the team's (head first)
    for (auto* s : team.soldiers) {
        auto point = p;
        if (!s->IsCarrying()) {
            if (!FindReachablePoint(*s, point, 2.0f, .4f, used)) return false;
        } else {
            // FindReachablePoints keeps the carrier's point and the casualty's (P + B 0.724 - dir 0.499) together;
            // the port tests the carrier's point and the casualty's from it.
            point = point + dir * .75f;
            const auto body = point + across * .724f - dir * .499f;
            if (!PointReachable(*s, body, .4f, used) && !FindReachablePoint(*s, point, 2.0f, .4f, used))
                return false;
        }
        used.push_back(point);
        const int slot = s->slot % 5;
        formation.offsets[slot] = point - pos;
        formation.facings[slot] = dir;
        formation.taken[slot] = formation.valid[slot] = true;
        p = p + across * .9f;
    }
    return true;
}

// HandleMsg(MAISoldierDied) 0x26c6e0
void CAITeamCASEVACAction::SoldierDied(const CAISoldier& s) {
    if (Finished() || s.side != 0 || s.team != actor.team) return;
    if (&s == resupplier) {
        // the station prop's door_back back to its matrix from before the restock
        if (auto* station = CMovementCursor::GetCasevac(stationId); station && doorBackSaved && station->prop &&
            station->prop->world && station->prop->node >= 0) {
            auto* prop = station->prop;
            if (const int door = prop->world->Find(prop->node, CalcStrCRC("door_back")); door >= 0)
                prop->world->SetLocal(door, doorBack);
        }
        refillState = 5;
    }
    Finish(false);
}

// 0x26c800: a cancel waits for the soldiers busy at the station (the next Update ends it)
void CAITeamCASEVACAction::Finish(bool completed) {
    if (Finished()) return;
    if (!completed) {
        cancelled = true;
        if (busy) return;
    }
    CAICompoundAction::Finish(completed);
    if (preview) return;
    if (cinematic) {
        CCinematicManager::Get()->Continue();
        cinematic = false;
    }
    if (resupplier) resupplier->flags98 &= ~uint64_t(0x80004000u), resupplier->UnlockReactions();
    if (carrier) carrier->flags98 &= ~uint64_t(0x80004000u), carrier->UnlockReactions();
    actor.team->DeltaMoveActionDepth(-1);
}

void CAITeamCASEVACAction::UpdateRefill(float dt) {
    auto* station = CMovementCursor::GetCasevac(stationId);
    const int ui = UIGetTeamID(actor.team);
    auto walk = [&](const scene::Vec3& to, const scene::Vec3& dir) {
        auto path = std::make_unique<CAISoldierPathAction>();
        const auto delta = to - resupplier->GetFeetPos();
        if (!path->Setup(0, *resupplier, to, dir, Len(delta) > 2.5f, 0, 0, 0, false, nullptr, 0)) {
            Finish(true);
            return false;
        }
        AddSubAction(std::move(path));
        return true;
    };
    switch (refillState) {
    case 0: {
        if (!resupplier) break;
        auto* prop = station->prop;
        const int locator = prop && prop->world ? prop->world->Find(prop->node, CalcStrCRC("Restocking_locator")) : -1;
        if (locator < 0) {
            if (prop || station->autoRefill) station->RefillTeam(ui);
            refillState = 5;
            break;
        }
        const auto& m = prop->world->World(locator);
        target = m.Translation();
        target.y = 0;
        const auto ahead = scene::TransformVector({0, 0, 1}, m);  // (-m02, 0, m00)
        facing = scene::Normalize(scene::Vec3{ahead.x, 0, ahead.z});
        home = resupplier->GetFeetPos();
        home.y = 0;
        homeFacing = scene::Normalize(home - target);
        refillState = 1;
        [[fallthrough]];
    }
    case 1:
        if (walk(target, facing)) refillState = 2;
        break;
    case 2: {
        if (!resupplier->IsFinished(this)) break;
        ++busy;
        resupplier->flags98 |= 0x80024000u;
        const bool clip = resupplier->human &&
                          resupplier->human->QueueCustomAnim("sld1_casevac_restock", IDLE_STD, IDLE_STD, false, false);
        resupplier->SetStopPosture(IDLE_STD, false, true);
        // 0x26d0..: the restocker's vehicle (CHuman +0x160) is the station prop, so the clip's door events
        // (CHuman::HandleEvent 0x107b38, door_back) swing its back door; door_back's matrix is kept for a death
        if (CProp* prop = station->prop; prop && prop->world && prop->node >= 0) {
            if (resupplier->human) resupplier->human->vehicle = prop->world->NodeAt(prop->node).nameCrc;
            if (const int door = prop->world->Find(prop->node, CalcStrCRC("door_back")); door >= 0) {
                doorBack = prop->world->NodeAt(door).local;
                doorBackSaved = true;
            }
        }
        quantity = station->GetRefillQuantity(ui, 0);
        MMI::BootLog("CAITeamCASEVACAction: %08x restocks %d rounds%s%s at %.2f %.2f", resupplier->name, quantity,
                     clip ? "" : " (no restock clip)", doorBackSaved ? ", door_back" : "", resupplier->GetFeetPos().x,
                     resupplier->GetFeetPos().z);
        refillState = 3;
        break;
    }
    case 3:
        station->RefillTeam(ui, 0, int(float(quantity) * dt / 5.0f));
        if (!resupplier->body->IsIdle()) break;
        resupplier->flags98 &= ~uint64_t(0x80004000u);
        resupplier->UnlockReactions();
        station->RefillTeam(ui);
        MMI::BootLog("CAITeamCASEVACAction: restocked, team rounds %d",
                     CInvenManager::Get()->GetTeamInven(ui)->GetQuantity(0));
        --busy;
        if (cancelled) {
            refillState = 5;
            break;
        }
        if (walk(home, homeFacing)) refillState = 4;
        break;
    case 4:
        if (resupplier->IsFinished(this)) refillState = 5;
        break;
    }
}

// Update's drop machine (+0x21c): each carrier lays his casualty down; a knocked out one with a team goes to the
// medic's list, anyone else (the dead, a rescued driver) to the list MAICASEVAC reports at the end.
void CAITeamCASEVACAction::UpdateDrop() {
    auto next = [&] {
        if (carriers.empty()) {
            carrier = nullptr;
            dropState = 2;
        } else {
            carrier = carriers.front();
            carriers.erase(carriers.begin());
            dropState = 0;
        }
    };
    if (dropState == 0) {
        if (!carrier->IsFinished()) return;
        carrier->flags98 |= 0x80024000u;
        auto* h = carrier->human;
        if (!h || !h->carried) {
            carrier->flags98 &= ~uint64_t(0x80004000u);
            carrier->UnlockReactions();
            next();
            return;
        }
        // sld1_carryKnl_toCarrySecure (from the carry idle 0x17), sld1_carrySecure_toStd_S
        if (!h->Deliver()) return;
        casualty = h->carried->aiSoldier;  // +0x228
        h->dropping = true;
        CAIVOManager::Get()->Send({0x317d6b35u, actor.team, casualty, nullptr, {}});
        const auto facingNow = carrier->GetCurrFacing();
        carrier->SetStopPosture(IDLE_STD, false, false);
        carrier->SetStopFacing(facingNow);
        dropState = 1;
    } else if (dropState == 1) {
        auto* h = carrier->human;
        if (!h->IsIdle()) return;
        if (casualty && casualty->team && IsKOd(*casualty)) {
            AidedUnsecure(*casualty);
            treat.insert(treat.begin(), casualty);
        } else if (casualty) {
            dead.insert(dead.begin(), casualty);
        }
        // SetCarriedBody(null)
        if (h->carried) h->carried->carrier = nullptr;
        h->carried = nullptr;
        h->dropping = false;
        carrier->flags98 &= ~uint64_t(0x80004000u);
        carrier->UnlockReactions();
        casualty = nullptr;
        next();
    }
}

// Update 0x26c878
bool CAITeamCASEVACAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    auto* station = CMovementCursor::GetCasevac(stationId);
    if (!station) {
        Finish(true);
        return false;
    }
    auto& team = *actor.team;
    auto* voice = CAIVOManager::Get();
    // the soldiers waiting in the station
    for (auto* s : team.soldiers)
        if (s->body && s->body->IsIdle() && s != carrier && s != resupplier &&
            CMovementCursor::FindCasevac(s->GetFeetPos()) == station && (!carrying || s->role != 4))
            voice->Send({0x1fae2462u, &team, s, nullptr, {}});
    UpdateRefill(dt);
    if (Finished()) return false;
    switch (state) {
    case 0: {
        auto move = std::make_unique<CAITeamMoveFormationAction>();
        CAITeamMoveFormationAction::Params params;
        params.movePosture = posture;
        params.fitted = &formation;
        if (!move->Setup(team, pos, edge, params)) {
            Finish(true);
            return false;
        }
        AddSubAction(std::move(move));
        state = 1;
        break;
    }
    case 1: {
        // CAIActor::IsFinished(team, this): the move and every soldier's own actions done
        if (std::any_of(subs.begin(), subs.end(), [](const auto& a) { return !a->Finished(); }) ||
            std::any_of(team.soldiers.begin(), team.soldiers.end(),
                        [this](const CAISoldier* s) { return !s->IsFinished(this); }))
            break;
        CAISoldier* first = nullptr;
        for (int role = 1; role < 5 && !first; ++role)
            for (auto* s : team.soldiers)
                if (s->role == role) {
                    first = s;
                    break;
                }
        if (!CCinematicManager::Get()->StartCinematic(first, CalcStrCRC("E_CASEVAC_AmmoOnly"), false, false,
                                                      nullptr, 1.0f, false, false))
            break;
        cinematic = true;
        if (canRefill && (resupplier = ChooseResupplier())) refillState = 0;
        MMI::BootLog("CAITeamCASEVACAction: team %08x at station %d: resupplier %08x, medic %s, carrying %d",
                     team.crc, stationId, resupplier ? resupplier->name : 0u, station->medic ? "yes" : "no",
                     int(carrying));
        if (station->medic || station->autoHeal)
            for (auto* s : team.soldiers)
                if (s->human && s->human->bodyState != 0) s->human->ApplyDamageState(0);
        state = 4;
        if (station->medic) {
            treat.clear();
            dead.clear();
            carriers.clear();
            for (auto* s : team.soldiers)
                if (s->IsCarrying()) carriers.insert(carriers.begin(), s);
            if (!carriers.empty()) {
                state = 2;
                ++busy;
                carrier = carriers.front();
                carriers.erase(carriers.begin());
                dropState = 0;
            }
        }
        break;
    }
    case 2:
        if (dropState != 2) break;
        if (canRefill && !resupplier && (resupplier = ChooseResupplier())) refillState = 0;
        state = 3;
        break;
    case 3: {
        auto* medic = station->medic;
        if (treat.empty()) {
            if (medic && medic->IsBusy()) break;
            --busy;
            state = 4;
            break;
        }
        auto* patient = treat.front();
        if (!medic) {
            treat.erase(treat.begin());
            if (patient->human && patient->human->bodyState != 6) {
                // 0x26d6d0: GrabWeapon(GetWeapon(0)) before SetDamageState(0)
                patient->human->GrabWeapon(patient->human->weapons[0]);
                patient->human->Revive();
                script::CScriptManager::Get()->SoldierRevived(patient);
                patient->SetStopPosture(IDLE_STD, false, true);
                if (patient->team) ReturnToTeam(*patient, &team, true);
            }
            break;
        }
        if (medic->IsBusy()) break;
        auto treatAction = std::make_unique<CAISoldierTreatAction>();
        if (!treatAction->Setup(*medic, *patient)) break;
        voice->Send({0x0ec8c1f2u, &team, patient, nullptr, {}});
        treat.erase(treat.begin());
        CAIManager::Get()->AddAction(std::move(treatAction), true);
        break;
    }
    default:
        break;
    }
    if (state <= 3 && dropState != 2) UpdateDrop();
    if (refillState == 5 && state == 4) {
        if (resupplier || carrying) {
            voice->Send({0xc2d0cd62u, &team, team.leader, nullptr, {}});
            for (auto* s : dead) {
                script::CScriptManager::Get()->NotifyCasevac(s->team, s);
                CHUDCmd::HandleCasevac(s->team, s);  // (the message's other handler)
            }
        }
        Finish(true);
    }
    return !Finished();
}

void CAIManager::UpdateTreatment() {
    for (auto* s : std::vector<CAISoldier*>(m_unteamed)) {
        if (!(s->flags98 & (1ull << 32)) || !s->team || !s->team->leader || s->IsDeadOrKnockedOut()) continue;
        auto delta = s->GetWorldPos() - s->team->leader->GetWorldPos();
        if ((s->team->flags200 & 4) || delta.x * delta.x + delta.z * delta.z > 225) continue;
        s->flags98 &= ~(1ull << 32);
        Rejoin(*s);
        CAIVOManager::Get()->Send({0xa0181894u, s->team, s, nullptr, {}});
    }
}

// MAISoldierDied (SetDamageState 0x24ab70, states 4..6) to the CASEVAC actions' handler
void CAIManager::NotifySoldierDied(CAISoldier& soldier) {
    for (const auto& action : m_actions)
        if (auto* casevac = dynamic_cast<CAITeamCASEVACAction*>(action.get())) casevac->SoldierDied(soldier);
}

// CAITeamPickupAction 0x276500. Keep the chosen carrier through the
// approach. An interrupted move must not leave a pending lift on the team.
// Setup refuses a casualty another action already secured (+0x98 bit 7) and secures this one.
bool CAITeamPickupAction::Setup(CAITeam& squad, CAISoldier& wounded) {
    if (wounded.flags98 & 0x80) return false;
    carrier = squad.ChooseCarrier(false);
    if (!carrier || !wounded.human || wounded.human->carrier || !wounded.IsDeadOrKnockedOut()) return false;
    if (!CAISequenceAction::Setup({nullptr, &squad}, 0, 0)) return false;
    casualty = &wounded;
    carrier->flags98 |= 0x20000;
    squad.DeltaMoveActionDepth(1);
    Secure(wounded);
    flags |= kWaitLateSetup;
    cflags |= 2;  // remain active after the move finishes
    return true;
}

void CAITeamPickupAction::LateSetup() {
    CAIAction::LateSetup();
    if (!formation.SetupPickup(*actor.team, *carrier, *casualty, approach)) {
        CAIVOManager::Get()->Send({0x42941681u, actor.team, nullptr, nullptr, {}});
        Finish(true);
        return;
    }
    carrier->flags98 |= 0xc000;
    CAIVOManager::Get()->Send({0x5d8e2787u, actor.team, nullptr, nullptr, {}});
}

// Update 0x277ba0. The ordinary movement child uses the fitted slots.
// Only the carrier has to arrive before the paired animation starts.
bool CAITeamPickupAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    if (carrier->IsDeadOrKnockedOut() || !casualty->IsDeadOrKnockedOut() ||
        (phase < Lift && (carrier->IsCarrying() || casualty->human->carrier))) {
        Finish(true);
        return false;
    }
    if (!(flags & kLateSetupDone)) LateSetup();
    if (Finished()) return false;
    switch (phase) {
    case Prepare:
        phase = Move;
        break;
    case Move: {
        auto move = std::make_unique<CAITeamMoveFormationAction>();
        CAITeamMoveFormationAction::Params params;
        params.fitted = &formation;
        params.deviate = false;
        params.flag21 = false;
        if (!move->Setup(*actor.team, formation.anchor, nullptr, params)) {
            Finish(true);
            return false;
        }
        AddSubAction(std::move(move));
        phase = Arrive;
        break;
    }
    case Arrive: {
        if (!carrier->IsFinished()) break;
        const auto dest = formation.anchor + formation.offsets[carrier->slot % 5];
        if (!CAISoldier::CloseToPoint(carrier->GetFeetPos(), dest, 0.2f)) {
            Finish(true);
            return false;
        }
        // (the port: and for the casualty's synced pose, CRagdoll::cosmetic: the lift starts from it)
        if (casualty->human->RagdollDrivesBones() && !casualty->human->ragdoll.HasSyncedPose()) break;
        // The lift waits for E_SoldierAid (a scene still playing: the next frame)
        if (!CCinematicManager::Get()->StartCinematic(carrier, CalcStrCRC("E_SoldierAid"), false, false, casualty,
                                                      1.0f, false, false, true, {.skipTeamLock = true}))
            break;
        cinematic = true;
        if (!carrier->human->PickUp(*casualty->human, approach)) {
            Finish(true);
            return false;
        }
        carrier->flags98 |= 0x80000000u;
        carrier->SetStopPosture(IDLE_KNL_CARRY, false, true);
        CAIVOManager::Get()->Send({0x13aa77b9u, actor.team, carrier, casualty, {}});
        // Update 0x277ba0: with the lift (state 4, after MPickedUpMessage) the carrier's +0x98 bit 35 goes off:
        // no carrying micro event in CAISoldier::Idle until this action's Finish sets it again
        carrier->flags98 &= ~(1ull << 35);
        phase = Lift;
        break;
    }
    case Lift:
        elapsed += dt;
        if (elapsed > 11.0f) {
            CAIVOManager::Get()->Send({0x51ac5eacu, actor.team, nullptr, casualty, {}});
            phase = WaitIdle;
        }
        break;
    case WaitIdle:
        if (carrier->human->IsIdle()) Finish(true);
        break;
    }
    return !Finished();
}

// Finish 0x276a00. A cancel (Cancel button, KillTeamActions) once the carrier holds the body (+0x98 bit 31,
// from the lift on) is refused: the action stays alive and the lift plays out. Before that the casualty is
// released (Unsecure; the port's body keeps its damage state, see Secure). The HUD's cancel has no deny line
// then: the team is not atomic, CHUDTeamState::ProcessCancel sends the cancel order and this refusal keeps the
// pickup. The port's own early exits before the lift (no line-up, the carrier not at his mark: the original
// waits there) release the casualty as well, so he can be picked up again.
void CAITeamPickupAction::Finish(bool completed) {
    if (Finished()) return;
    CAICompoundAction::Finish(completed);
    if (!completed && (carrier->flags98 & 0x80000000u)) {
        flags &= ~kFinished;
        cflags &= ~1u;  // (+0x20 bit 0, set by the compound's cancel: keep the sequence alive)
        return;
    }
    if (phase < Lift && casualty) AidedUnsecure(*casualty);
    carrier->flags98 &= ~uint64_t(0x8000c000u);
    carrier->UnlockReactions();
    actor.team->DeltaMoveActionDepth(-1);
    if (cinematic) CCinematicManager::Get()->Continue();
    // Finish 0x276a00, its last store: every finish that is not refused (completed or cancelled, lifted or not)
    // sets the carrier's +0x98 bit 35 (CAISoldier::Setup's initial value): CAISoldier::Idle plays micro event
    // 0xb3108d2e while he carries
    carrier->flags98 |= 1ull << 35;
}

// Setup 0x26efa8 and Setup_MoveToStairs 0x26e8f8. A normal order
// ends at the entry landing. Only the climb order queues the crossing.
bool CAITeamClimbStairsAction::Setup(CAITeam& team, CAICellEdge& entry, int posture, int priority, bool climb) {
    scene::Vec3 anchor;
    if (!team.leader || !entry.FindStairLanding(false, &anchor)) return false;
    if (!CAISequenceAction::Setup({nullptr, &team}, 0, 0)) return false;
    nearEdge = &entry;
    params.type1 = params.type = 5;
    params.indoorFlag = true;
    params.movePosture = posture;
    params.priority = priority;
    auto approach = std::make_unique<CAITeamMoveFormationAction>();
    if (!approach->Setup(team, anchor, nearEdge, params)) return false;
    AddSubAction(std::move(approach));
    if (climb) flags |= kWaitLateSetup | kAtomic;
    return true;
}

// 0x26ec48. The second move stays suspended until the approach finishes.
void CAITeamClimbStairsAction::LateSetup() {
    CAIAction::LateSetup();
    scene::Vec3 anchor;
    auto* farEdge = nearEdge->FindStairLanding(true, &anchor);
    if (!farEdge) return;
    const float from = CAICellmap::Get()->GetPlane(nearEdge);
    for (auto* member : actor.team->soldiers)
        if (member->body) member->body->SetStairsInfo(anchor.y < from ? 2 : 1, from, anchor.y);
    params.start = 1;
    params.bound = true;
    auto crossing = std::make_unique<CAITeamMoveFormationAction>();
    if (crossing->Setup(*actor.team, anchor, farEdge, params)) AddSubAction(std::move(crossing));
}

bool CAITeamClimbStairsAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    if ((flags & kWaitLateSetup) && !(flags & kLateSetupDone)) LateSetup();
    return !Finished();
}

void CAITeamClimbStairsAction::Finish(bool completed) {
    if (Finished()) return;
    CAICompoundAction::Finish(completed);
    for (auto* member : actor.team->soldiers)
        if (member->body) member->body->SetStairsInfo(0, 0, 0);
}

// CalculateFormationTarget 0x27a7f0. Lines use the member closest to
// the group centre. At a corner or door the order is the reference.
scene::Vec3 CAITeamStackAction::CalculateFormationTarget() const {
    scene::Vec3 reference = pos;
    if (formation.type != 2 && formation.type != 3) {
        reference = {};
        for (auto* member : actor.team->soldiers) reference = reference + member->GetWorldPos();
        reference = reference * (1.0f / float(actor.team->soldiers.size()));
    }
    scene::Vec3 closest = {};
    float best = 1e36f;
    for (auto* member : actor.team->soldiers) {
        const auto diff = member->GetWorldPos() - reference;
        const float distance = scene::Dot(diff, diff);
        if (distance < best) {
            best = distance;
            closest = member->GetWorldPos();
        }
    }
    return closest;
}

// Setup 0x27b4d0 after the temporary formation move has fitted the slots.
bool CAITeamStackAction::Setup(CAITeamMoveFormationAction& fitted, int code, int priorityIn, bool allowRush) {
    auto& team = *fitted.team;
    if (!team.leader || team.soldiers.empty() || !fitted.edge ||
        !CAISequenceAction::Setup({nullptr, &team}, 0, 0)) return false;
    formation = fitted.formation;
    edge = fitted.edge;
    pos = fitted.pos;
    facing = fitted.facing;
    priority = priorityIn;
    handSignal = Len(pos - team.leader->GetWorldPos()) >= CAITuning::Get()->moveformationMindistforhandsignal;
    CAICellmap::EdgeData near;
    auto* map = CAICellmap::Get();
    const bool rush = allowRush && formation.type != 3 &&
                      map->GetEdgeDataNearPoint(team.leader->GetFeetPos(), nullptr, nullptr, &near) && near.edge;
    for (auto* member : team.soldiers)
        if (team.side == 0 && member->slot < 5 && formation.valid[member->slot])
            member->squadDestination = formation.anchor + formation.offsets[member->slot];

    // Setup_Reform 0x27ac38 passes the fitted formation twice.
    auto reform = std::make_unique<CAITeamReformAction>();
    if (map->GetEdgeDataNearPoint(CalculateFormationTarget(), nullptr, nullptr, &near) &&
        reform->Setup(team, formation, pos, formation, *edge, priority, edge->IsIndoor(), 1, rush)) {
        AddSubAction(std::move(reform));
        cflags |= 2;
    } else {
        SetupPull(fitted.movePosture, rush);
    }
    if (rush) {
        PointFireArgs args;
        args.standing = args.noScan = args.untilFinished = true;
        for (auto* member : team.soldiers) {
            if (!member->ShouldEngage()) continue;
            auto companion = std::make_unique<CAISoldierPointFireAction>();
            if (!companion->Setup(*member, {}, 0, args)) continue;
            companion->flags |= kNoStep;
            AddSubAction(std::move(companion));
        }
    }
    team.formationType = 0;
    if (code == CAICellmap::kPosCorner && !team.leader->threatTracker.ChooseThreat()) {
        auto peek = std::make_unique<CAISoldierPeekAction>();
        peek->Setup({team.leader, nullptr}, 0, 0);
        peek->flags |= kNoStep;
        peek->destination = formation.anchor + formation.offsets[team.leader->slot % 5];
        AddSubAction(std::move(peek));
    }
    team.DeltaMoveActionDepth(1);
    return true;
}

// Setup_Pull 0x27b0d8. The nearest member's position is read and
// discarded. All occupied slots get their own wall path at step 2.
void CAITeamStackAction::SetupPull(int move, bool rush) {
    for (unsigned slot = 0; slot < 5; ++slot) {
        if (!formation.valid[slot]) continue;
        for (auto* member : actor.team->soldiers) {
            if (member->slot != slot) continue;
            if (!member->HasExperience()) formation.DeviateOffset(slot, pos);
            const auto dest = formation.anchor + formation.offsets[slot];
            unsigned face = slot;
            if (!member->HasExperience()) face = (CRandomManager::Get()->GetAIRand()->GetRand() & 0xffffu) % 5;
            const int idle = member->ChooseStopPosture(formation.type, edge, priority, edge->IsIndoor(), dest);
            // 0x27b24c. Only the fallback pull reaches this point, with +0x1ac bit 5 clear.
            for (auto* teammate : actor.team->soldiers) SetScanPermission(*teammate, true);
            auto wall = std::make_unique<CAISoldierWallHugAction>();
            if (!wall->Setup(*member, dest, formation.facings[face], idle, nullptr, edge, rush, move, 2))
                return;
            AddSubAction(std::move(wall));
            break;
        }
    }
}

void CAITeamStackAction::MidSetup() {
    CAICompoundAction::MidSetup();
    for (auto* member : actor.team->soldiers) {
        if (!member->human) continue;
        const int idle = member->human->GetIdlePosture();
        if (idle != 21 && idle != 22) continue;
        unsigned face = member->slot % 5;
        if (!member->HasExperience()) face = (CRandomManager::Get()->GetAIRand()->GetRand() & 0xffffu) % 5;
        const int stop = member->ChooseStopPosture(formation.type, edge, priority, edge->IsIndoor(), member->GetFeetPos());
        member->SetStopPosture(stop, false, true);
        member->SetStopFacing(formation.facings[face]);
    }
}

bool CAITeamStackAction::Update(float dt) {
    if (Finished() || (flags & kSuspended)) return false;
    if (step == start) {
        const auto* squad = CAIManager::Get()->SquadLeader();
        if ((squad && squad->GesticulatorBusy(true)) || actor.team->leader->GesticulatorBusy(true)) return true;
        if (handSignal) {
            handSignal = false;
            return true;
        }
        avoider.Setup(actor.team, pos, formation, nullptr);
        SignalAll(++step);
        return true;
    }
    if (!CAISequenceAction::Update(dt)) return false;
    if (step == start + 2 && (cflags & 3) == 2) {
        MidSetup();
        SignalAll(step);
    }
    avoider.Update(dt);
    return !Finished();
}

void CAITeamStackAction::Finish(bool completed) {
    if (Finished()) return;
    CAICompoundAction::Finish(completed);
    auto& team = *actor.team;
    team.formationPos = pos;
    team.formationDir = facing;
    team.formationType = formation.type;
    for (auto* member : team.soldiers) {
        SetScanPermission(*member, false);
        // A cancelled shuffle or a member already in its slot may
        // never have created a path to release this reservation.
        if (team.side == 0) member->squadDestination.reset();
    }
    if (!completed) CAIVOManager::Get()->Send({0x35810275u, &team, nullptr, nullptr, {}});
    team.DeltaMoveActionDepth(-1);
    if (completed) script::CScriptManager::Get()->NotifyMoveActionDone(team.crc, formation.type, pos, facing);
}

// CAISoldierTakeCoverAction (0x48 bytes): the cover search of the player's Take Cover order (hold Circle), the
// self-preservation reaction and the fire order's approach.
namespace {
using scene::Vec3;

// IsFiringPosition 0x265cf8. A tall wall only permits firing near an endpoint.
bool IsFiringPosition(const CAISoldier& soldier, const Vec3& pos, const Vec3& target, const CAICellEdge& edge) {
    if (!edge.IsLowWall() && Len(pos - edge.v1) > 0.8f && Len(pos - edge.v2) > 0.8f) return false;
    return HaveSafeShotAt(soldier, target, &pos);
}

// AnyoneCloseTo 0x265c20: another US soldier's feet (GetUSSoldierList 1, 0) near the point.
bool AnyoneCloseTo(const Vec3& point, const CAISoldier* except, float radius) {
    for (const auto* other : CAIManager::Get()->USSoldiers())
        if (other != except && CAISoldier::CloseToPoint(other->GetFeetPos(), point, radius)) return true;
    return false;
}

// CoverPosAvailable 0x265ab0 without a reservation list checks each
// teammate's current waypoint (GetWaypoint 0x108828).
std::vector<Vec3> TeamWaypoints(const CAISoldier& s) {
    std::vector<Vec3> occupied;
    if (auto* team = s.ActiveTeam()) {
        for (const auto* member : team->soldiers) {
            if (member == &s || !member->body) continue;
            const auto& body = *member->body;
            const auto index = size_t(body.curWaypoint);
            occupied.push_back(index < body.path.size() ? body.path[index].pos : body.curPos);
        }
    }
    return occupied;
}

// FindCover 0x2668d0 with FindCoverPos 0x265f10. Only a chosen, visible
// threat (or a fire target) starts the search.
bool FindCover(CAISoldier& soldier, const Vec3& centre, float radius, const std::vector<Vec3>& occupied,
               Vec3& destination, Vec3& facing, const Vec3* target = nullptr, bool lowOnly = false,
               const CAICellEdge** selected = nullptr) {
    const auto* threat = target ? nullptr : soldier.threatTracker.ChooseThreat();
    if (!target && (!threat || !threat->Visible())) return false;
    const Vec3 current = target ? *target : threat->current;
    const Vec3 origin = soldier.GetWorldPos();
    const auto* rules = CRulesManager::Get();
    const auto* tuning = CAITuning::Get();
    const float spacing = tuning->formationLineformationspacing;
    if (spacing <= 0.0f || radius <= 0.0f) return false;
    std::vector<CAICellEdge*> edges;
    if (!CAICellmap::Get()->IntersectCircle(centre, radius, &edges, nullptr)) return false;
    // EvaluateCover 0x265570, TCoverType 0. Sort by distance to the nearer endpoint.
    struct Candidate { float distance; const CAICellEdge* edge; };
    std::vector<Candidate> candidates;
    auto distance2 = [&](const Vec3& p) { return scene::Dot(p - origin, p - origin); };
    for (const auto* e : edges) {
        if (!(e->typeBits & 0x40) || (soldier.cacheCell && soldier.cacheCell->IsIndoor() != e->IsIndoor())) continue;
        if (lowOnly && !e->IsLowWall() && !(e->typeBits & 0x20)) continue;
        if (scene::Dot(current - e->v1, e->InwardNormal()) > 0) continue;
        const float d = std::min(distance2(e->v1), distance2(e->v2));
        if (d > 0) candidates.push_back({d, e});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.distance < b.distance;
    });
    // Start half a slot in from the near end.
    for (const auto& candidate : candidates) {
        const auto& edge = *candidate.edge;
        Vec3 start = edge.v1, end = edge.v2;
        if (distance2(end) <= distance2(start)) std::swap(start, end);
        const Vec3 step = scene::Normalize(end - start) * spacing;
        const float inset = soldier.side == 1 && edge.IsLowWall() ? 0.9f : 0.0f;
        Vec3 pos = start + step * (0.5f + inset) + edge.InwardNormal() * tuning->formationEdgeselectionsnapdistance;
        for (float left = Len(end - start) - spacing * 0.5f - inset; left > 0; left -= spacing, pos = pos + step) {
            if (Len(pos - centre) > radius) continue;
            if (target) {
                if (!IsFiringPosition(soldier, pos, current, edge)) continue;
                // A corner already taken by another soldier.
                if (!edge.IsLowWall() && AnyoneCloseTo(start, &soldier, 1.0f)) continue;
            }
            if (std::any_of(occupied.begin(), occupied.end(), [&](const Vec3& p) {
                    return CAISoldier::CloseToPoint(pos, p, spacing - 0.1f);
                })) continue;
            if (rules->GetCoverage(pos, target ? *target : threat->lastKnown, &soldier, nullptr) < 3) continue;
            // Every other rated contact (not a curiosity, +0x60 bit 1 clear) must be covered too.
            const auto& contacts = soldier.threatTracker.Contacts();
            if (std::any_of(contacts.begin(), contacts.end(), [&](const CAIThreat& other) {
                    return other.rating > 0 && !other.unselectable &&
                           rules->GetCoverage(pos, other.lastKnown, &soldier, nullptr) < 3;
                })) continue;
            destination = pos;
            facing = scene::Normalize(Vec3{current.x - pos.x, 0, current.z - pos.z});
            if (selected) *selected = &edge;
            return true;
        }
    }
    return false;
}

Vec3 FacingToward(const Vec3& from, const Vec3& to) {
    return scene::Normalize(Vec3{to.x - from.x, 0, to.z - from.z});
}

// The arguments of Setup 0x266c08 its callers use (the query flag and the
// cover type stay 0 here; target / firing belong to the fire order's form).
struct TakeCoverArgs {
    float radius = 0;                             // +0x38
    const Vec3* centre = nullptr;                 // null: GetWorldPos
    const std::vector<Vec3>* reserved = nullptr;  // null: the teammates' waypoints
    bool noSearch = false;                        // also forced when there is no threat
    bool sightPosture = false;                    // stand-sight on an edge that is not cover
    bool allowProne = false;                      // the fallback goes prone when there is room
    const Vec3* destination = nullptr;            // the fallback's point (null: centre, else the feet)
    const Vec3* facing = nullptr;                 // null: GetStopFacing
};

class CAISoldierTakeCoverAction : public CAICompoundAction {
public:
    float delay = 0;                    // +0x3c
    float radius = 0;                   // +0x38
    Vec3 dest;                          // +0x28
    const CAICellEdge* edge = nullptr;  // +0x34
    bool prone = false;                 // +0x44 bit 0
    bool proneDone = false;             // +0x44 bit 1
    bool move = true;                   // +0x44 bit 2

    // Setup 0x266c08. Stay in cover already near the centre, else search
    // the circle, else go to the fallback point (prone when allowed).
    bool Setup(CAISoldier& s, const TakeCoverArgs& a) {
        if (!CAICompoundAction::Setup({&s, nullptr}, 0, 0)) return false;
        radius = a.radius;
        prone = proneDone = false;
        move = true;
        edge = nullptr;
        const Vec3 centre = a.centre ? *a.centre : s.GetWorldPos();
        delay = CRandomManager::Get()->GetAIRand()->GetRandFloat() * 1.5f;
        auto* rules = CRulesManager::Get();
        const bool search = !a.noSearch && s.threatTracker.ChooseThreat();
        CCoverZone* zone = nullptr;
        const int coverage = rules->GetTotalCoverage(s, nullptr, CAIManager::Get()->AllSoldiers(), &zone);
        if (coverage >= 3 && zone) edge = zone->GetEdge(s.GetWorldPos());
        bool found = false;
        if (coverage >= 3 && Len(s.GetWorldPos() - centre) < radius) {
            dest = s.GetFeetPos();
            move = false;
            found = true;
        } else if (search) {
            const auto waypoints = a.reserved ? std::vector<Vec3>{} : TeamWaypoints(s);
            const CAICellEdge* chosen = nullptr;
            Vec3 unused;
            found = FindCover(s, centre, radius, a.reserved ? *a.reserved : waypoints, dest, unused, nullptr, false,
                              &chosen);
            if (found) edge = chosen;
        }
        if (!found) {
            dest = a.destination ? *a.destination : a.centre ? *a.centre : s.GetFeetPos();
            if (a.allowProne) {
                Vec3 facing = a.facing ? *a.facing : s.GetStopFacing();
                if (const auto* threat = s.threatTracker.ChooseThreat())
                    facing = FacingToward(s.GetFeetPos(), threat->current);
                prone = s.HaveRoomForProne(facing);
            }
            move = a.destination || a.centre;
        }
        Vec3 facing = a.facing ? *a.facing : s.GetStopFacing();
        if (const auto* threat = s.threatTracker.ChooseThreat()) facing = FacingToward(dest, threat->current);
        // An edge that is not cover (no cover bit and height) and not bit 5.
        const bool exposedEdge = edge && !edge->IsLowWall() && !(edge->typeBits & 0x20);
        if (move) {
            const int posture = exposedEdge && a.sightPosture ? IDLE_STD_SIGHT : prone ? IDLE_PRN : IDLE_KNL_SIGHT;
            auto path = std::make_unique<CAISoldierPathAction>();
            if (!path->Setup(0, s, dest, facing, 1, posture, 0, 0, false, nullptr, 0)) return false;
            AddSubAction(std::move(path));
        } else if (!s.IsProne()) {
            s.SetStopFacing(facing);
        }
        return true;
    }

    // Update 0x2677d0. A prone fallback without a move waits for the body to be idle.
    bool Update(float dt) override {
        if (!(flags & kLateSetupDone)) LateSetup();
        if (delay > 0) {
            delay -= dt;
            if (delay >= 0) return !Finished();
            delay = 0;
        }
        if (prone && !move) {
            if (proneDone) return !Finished();
            auto& s = *actor.soldier;
            if (s.human && !s.human->IsIdle()) return !Finished();
            proneDone = true;
            if (s.HaveRoomForProne(s.GetStopFacing())) s.SetStopPosture(IDLE_PRN, false, true);
        }
        return CAICompoundAction::Update(dt);
    }
};
}  // namespace

// CAISoldier::SelfPreservation 0x249538: the tuning's search distance
// around the soldier, no reservation list, prone allowed.
void CAISoldier::TakeCover() {
    auto cover = std::make_unique<CAISoldierTakeCoverAction>();
    TakeCoverArgs args;
    args.radius = CAITuning::Get()->takecoverSearchdistance;
    args.allowProne = true;
    if (!cover->Setup(*this, args)) return;
    CAIManager::Get()->AddAction(std::move(cover), true);
}

// The entrance and exit use different ends of the posture transition.
// Finish 0x2653c0 also queues the exit when interrupted during phase nine.
static void ProjectileCover(CAISoldier& s, bool enter) {
    static constexpr const char* idle[] = {"sld1_prnCov_idle", "sld1_knlCov_idle", "sld1_stdCov_idle"};
    static constexpr const char* start[] = {"sld1_prn_toPrn_Cov", "sld1_knl_toKnlCov", "sld1_std_toStdCov"};
    static constexpr const char* stop[] = {"sld1_prnCov_toPrn", "sld1_knlCov_toKnl", "sld1_stdCov_toStd"};
    static constexpr int posture[] = {IDLE_PRN, IDLE_KNL, IDLE_STD};
    auto& body = *s.human;
    const int h = s.GetPostureHeight();
    if (enter) {
        if (!body.set || s.IsCarrying()) return;
        const int clip = body.set->Find(CalcStrCRC(idle[h]));
        if (clip >= 0 && body.QueueCustomAnim(start[h], posture[h], IDLE_NONE, false, false))
            body.customIdle = &body.set->anims[clip];
    } else {
        body.QueueCustomAnim(stop[h], IDLE_NONE, posture[h], false, false);
        body.customIdle = nullptr;
    }
}

// CAISoldierSelfPreservationAction 0x264698 / 0x264760. The sequence
// updates existing children before evaluating the next reaction phase.
bool CAISoldierSelfPreservationAction::Setup(CAISoldier& s) {
    if (!s.human || !CAISequenceAction::Setup({&s, nullptr}, 0, 0)) return false;
    delay = CRandomManager::Get()->GetAIRand()->GetRandFloat() * 0.5f;
    if (s.incomingProjectile) flags |= kAtomic;
    flags |= kWaitLateSetup;
    cflags |= 2;
    return true;
}

void CAISoldierSelfPreservationAction::Finish(bool cancelled) {
    if (Finished()) return;
    auto& s = *actor.soldier;
    if (phase == Sheltering && s.human) ProjectileCover(s, false);
    CAICompoundAction::Finish(cancelled);
    if (!cancelled && s.ActiveTeam()) s.ActiveTeam()->flags200 |= 0x10;
    if (s.human && unsigned(s.human->GetIdlePosture() - IDLE_KNL_SIGHT_PIN) < 4 &&
        !s.threatTracker.ChooseThreat()) s.SetStopPosture(IDLE_KNL, false, true);
}

// IsSelfPreservingDeep 0x252e08 and IsBusyAtomic 0x252a80.
// The native roster also contains the soldiers assigned to buddy teams.
// Idle members do not prevent the handoff. A busy one needs a live
// reaction (GetSelfPreservationPtr 0x247940), even during its delay.
static bool CanReactTogether(const CAITeam& team) {
    const auto* manager = CAIManager::Get();
    if (!team.leader || manager->HasAtomicTeamAction(team)) return false;
    for (const auto* member : team.soldiers) {
        if (member->buddy && manager->HasAtomicTeamAction(*member->buddy)) return false;
        bool reacting = false;
        for (const auto* action : member->actions) {
            if (action->flags & CAIAction::kAtomic) return false;
            if (!action->Finished() && dynamic_cast<const CAISoldierSelfPreservationAction*>(action))
                reacting = true;
        }
        if (!reacting && member->IsBusy()) return false;
    }
    return true;
}

bool CAISoldierSelfPreservationAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    auto& s = *actor.soldier;
    const auto* contact = s.threatTracker.ChooseThreat();
    if (!s.human || s.IsDeadOrKnockedOut() || (!contact && phase > Wait && phase < Duck)) {
        Finish(true);
        return false;
    }
    delay -= dt;
    if (delay > 0) return true;
    auto* rules = CRulesManager::Get();
    auto* manager = CAIManager::Get();
    if (phase == Wait) {
        CAIAction::LateSetup();
        unobserved = contact && !s.IsUnderFire() && !contact->target->threatTracker.Knows(s) &&
                     rules->GetCoverage(*contact->target, s) < 2;
        phase = s.incomingProjectile ? Duck : Choose;
        return true;
    }
    if (phase == Duck) {
        ProjectileCover(s, true);
        phase = Sheltering;
        return true;
    }
    if (phase == Sheltering) {
        if (manager->FindProjectile(s.incomingProjectile)) return true;
        if (recovery == 0) {
            recovery = 1 + CRandomManager::Get()->GetAIRand()->GetRandCentered();
            s.incomingProjectile = 0;
        }
        if ((recovery -= dt) > 0) return true;
        ProjectileCover(s, false);
        phase = Recover;
    }
    if (phase == Recover) {
        if (s.human->IsIdle()) Finish(true);
        return !Finished();
    }
    if (unobserved && (s.IsUnderFire() || contact->target->threatTracker.Knows(s))) {
        Finish(true);
        return false;
    }
    const auto target = contact->lastKnown;
    if (auto* team = s.ActiveTeam(); team && CanReactTogether(*team)) {
        if (manager->HaveQueuedFireAction(*team)) {
            manager->UseQueuedFireAction(*team, true);
            return !Finished();
        }
        // 0x2649a0. Copy the selected contact before cancelling the old
        // orders. Setup 0x271828 takes a point and no target box.
        if (manager->KillTeamActions(team, this, true)) {
            CTargetBoxInfo box{};
            box.pos = box.viewerPos = team->leader->GetWorldPos();
            box.dir = team->leader->GetStopFacing();
            auto fire = std::make_unique<CAITeamFireAction>();
            if (fire->Setup(*team, false, 0, box, false)) {
                fire->pos = target;
                fire->bits = 0x37a08;
                manager->AddAction(std::move(fire), true);
                Finish(true);
                return false;
            }
        }
    }
    switch (phase) {
    case Wait: case Duck: case Sheltering: case Recover: break;
    case Choose: {
        if (s.IsProne() || (s.ActiveTeam() && manager->HaveQueuedFireAction(*s.ActiveTeam()))) {
            phase = Engage;
        } else if (unobserved || (s.ActiveTeam() && (s.ActiveTeam()->flags200 & 8))) {
            phase = Reposition;
        } else {
            // 0x264b80: radius 0, no search, prone allowed.
            auto cover = std::make_unique<CAISoldierTakeCoverAction>();
            TakeCoverArgs args;
            args.noSearch = args.allowProne = true;
            cover->Setup(s, args);
            AddSubAction(std::move(cover));
            CAIVOManager::Get()->Send({0xea3cc1abu, nullptr, &s, nullptr, {}});
            phase = TakingCover;
        }
        break;
    }
    case TakingCover:
        if (subs.front()->Finished()) phase = Reposition;
        break;
    case Reposition: {
        phase = Engage;
        if (!subs.empty()) break;
        auto los = std::make_unique<CAISoldierGetLOSAction>();
        if (los->Setup(s, target, nullptr, nullptr, 0, true, nullptr, false, false, 12,
                       -1.5f, false, false, false, true, false, false)) {
            AddSubAction(std::move(los));
            phase = Moving;
        }
        break;
    }
    case Moving:
        if (subs.front()->Finished()) phase = Engage;
        break;
    case Pinned:
        if (HaveSafeShotAt(s, target) || s.IsProne()) phase = Engage;
        else if (s.human->GetIdlePosture() != IDLE_KNL_SIGHT_PIN)
            s.SetStopPosture(IDLE_KNL_SIGHT_PIN, false, true);
        break;
    case Engage: {
        if (!s.ShouldEngage()) break;
        if (s.cacheEdge && s.cacheEdge->IsLowWall() && rules->GetCoverage(s, *contact->target) >= 3) {
            auto wall = std::make_unique<CAISoldierCoverFireAction>();
            if (!wall->Setup(s, target)) {
                Finish(true);
                return false;
            }
            wall->start = 1;
            wall->Suspend();
            AddSubAction(std::move(wall));
        } else {
            if (!HaveSafeShotAt(s, target) && !s.IsProne() &&
                rules->GetTotalCoverage(s, nullptr, manager->AllSoldiers()) == 1) {
                phase = Pinned;
                break;
            }
            auto point = std::make_unique<CAISoldierPointFireAction>();
            PointFireArgs args;
            args.pool = true;
            if (!point->Setup(s, target, 1, args)) {
                Finish(true);
                return false;
            }
            AddSubAction(std::move(point));
        }
        phase = Watch;
        break;
    }
    case Watch:
        if (!HaveSafeShotAt(s, target) && !s.IsProne()) {
            subs.front()->Finish(true);
            phase = Pinned;
        }
        break;
    }
    return true;
}

// MSoldierFireOrder 0x29ebf0 sets both the cover search and point LOS bits.
bool CAISoldierFireAction::Setup(CAISoldier& s, const Vec3& point, float cosine, bool useLauncher) {
    if (!s.human || !CAISequenceAction::Setup({&s, nullptr}, 0, 0)) return false;
    const bool engage = s.ShouldEngage();
    CAIVOManager::Get()->Send({engage ? 0x5d8e2787u : 0x42941681u, nullptr, &s, nullptr, {}});
    if (!engage) return false;
    destination = point;
    cone = cosine;
    launcher = useLauncher;
    flags |= kWaitLateSetup;
    return true;
}

// 0x25ca98. Step zero owns the approach. A usable edge replaces the
// point action's LOS search, including when the soldier is already there.
void CAISoldierFireAction::LateSetup() {
    CAIAction::LateSetup();
    auto& s = *actor.soldier;
    auto cover = std::make_unique<CAISoldierTakeCoverAction>();
    cover->CAICompoundAction::Setup({&s, nullptr}, 0, 0);
    cover->delay = CRandomManager::Get()->GetAIRand()->GetRandFloat() * 1.5f;
    Vec3 pos = s.GetFeetPos();
    CCoverZone* zone = nullptr;
    const CAICellEdge* edge = nullptr;
    if (CRulesManager::Get()->GetCoverage(pos, destination, &s, &zone) >= 3 && zone) edge = zone->GetEdge(pos);
    if (edge && IsFiringPosition(s, pos, destination, *edge)) {
        if (!s.IsProne()) s.SetStopFacing(scene::Normalize({destination.x - pos.x, 0, destination.z - pos.z}));
    } else {
        edge = nullptr;
        Vec3 facing;
        if (FindCover(s, s.GetFeetPos(), 5.0f, TeamWaypoints(s), pos, facing, &destination, launcher, &edge)) {
            auto path = std::make_unique<CAISoldierPathAction>();
            if (path->Setup(0, s, pos, facing, 1, IDLE_KNL_SIGHT, 0, 0, false, nullptr, 0))
                cover->AddSubAction(std::move(path));
            else edge = nullptr;
        }
    }
    if (edge) AddSubAction(std::move(cover));
    std::unique_ptr<CAIAction> child;
    if (edge && !launcher) {
        if (edge->IsLowWall()) {
            auto wall = std::make_unique<CAISoldierCoverFireAction>();
            if (wall->Setup(s, destination, &pos, cone)) child = std::move(wall);
        } else {
            auto corner = std::make_unique<CAISoldierCornerFireAction>();
            if (corner->Setup(s, destination, nullptr, &pos, cone)) {
                corner->start = 1;
                corner->Suspend();
                child = std::move(corner);
            }
        }
    } else {
        PointFireArgs args;
        args.cone = &cone;
        args.standing = args.ammoCheck = launcher;
        args.firing = launcher ? 1 : 0;
        args.untilFinished = args.returnToStart = true;
        args.getLOS = !edge;
        auto point = std::make_unique<CAISoldierPointFireAction>();
        if (point->Setup(s, destination, 1, args)) child = std::move(point);
    }
    if (child) AddSubAction(std::move(child));
    else Finish(true);
}

// 0x25d0c0
bool CAISoldierFireAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) LateSetup();
    return !Finished();
}

// CAITeamTakeCoverAction::Setup 0x27bf88. Leader first: the tuning's search distance around the centre (the leader's
// feet without one); everyone after searches half that around the leader's chosen point (read back even from a
// failed setup). A member with no cover in reach (or no visible threat) goes to his fallback point (his feet, or with
// a centre his formation slot around it) and lies down there if there is room, else kneels. The squad's feet and each
// chosen point are reserved. With `query` (the fallback) the members do not search (the soldier setup's no-search
// argument) and a member without experience and without a chosen threat is left out.
bool CAITeamTakeCoverAction::Setup(CAITeam& team, bool query, const Vec3* centrePoint) {
    if (!team.leader || !CAICompoundAction::Setup({nullptr, &team}, 0, 0)) return false;
    team.flags200 |= 0x40;
    std::vector<Vec3> reserved;
    for (auto* s : CAIManager::Get()->USSoldiers())
        if (s->team) reserved.push_back(s->GetFeetPos());
    const Vec3 leaderFeet = team.leader->GetFeetPos();
    Vec3 centre = centrePoint ? *centrePoint : leaderFeet;
    // the formation's direction: from the centre to the leader (GetStopFacing when they meet); the members face it
    // only when it is a real direction (the plain form never: centre = the leader's feet)
    Vec3 facing = scene::Normalize(leaderFeet - centre);
    const bool hasFacing = Len(facing) >= 0.1f;
    if (!hasFacing) facing = team.leader->GetStopFacing();
    // CAIFormation::SetupAndFitToPoint 0x2965c0 with TPosCode 2 (open ground: ChooseFormationType 0x298590 gives 4)
    // and no cache: Setup, then FitToTerrain 0x296c50 around the point. Only the centre form reads the slots.
    const auto fit = [&](const Vec3& dir, const Vec3& at) {
        formation.Setup(&team, 4, dir, dir, false, false);
        formation.anchor = at;
        formation.FitToTerrain();
    };
    if (centrePoint) fit(facing, centre);
    float radius = CAITuning::Get()->takecoverSearchdistance;
    bool first = true;
    auto assign = [&](CAISoldier* soldier) {
        // g_AIThreatSharing (1 in this build) and HasExperience, or not a query, or a chosen threat. HasExperience
        // comes first in every form (an experience-1 soldier draws an AI random number there).
        if (!soldier->HasExperience() && query && !soldier->threatTracker.ChooseThreat()) return;
        auto action = std::make_unique<CAISoldierTakeCoverAction>();
        Vec3 fallback = soldier->GetFeetPos();
        if (centrePoint && soldier->slot < 5) fallback = formation.offsets[soldier->slot] + centre;
        TakeCoverArgs args;
        args.radius = first ? radius : radius * 0.5f;
        args.centre = &centre;
        args.reserved = &reserved;
        args.noSearch = query;
        args.allowProne = true;
        args.destination = &fallback;
        args.facing = hasFacing ? &facing : nullptr;
        const bool ok = action->Setup(*soldier, args);
        const Vec3 chosen = action->dest;  // 0x27c61c reads it back even from a failed setup
        if (ok) {
            reserved.push_back(chosen);
            AddSubAction(std::move(action));
        }
        if (first) {
            first = false;
            centre = chosen;
            // the formation refitted around the leader's point, facing (flat) from it to the leader
            if (centrePoint) {
                Vec3 dir = scene::Normalize(Vec3{leaderFeet.x - chosen.x, 0, leaderFeet.z - chosen.z});
                if (Len(dir) < 0.1f) dir = team.leader->GetStopFacing();
                fit(dir, chosen);
            }
        }
    };
    assign(team.leader);
    for (auto* soldier : team.soldiers)
        if (soldier != team.leader) assign(soldier);
    return true;
}

// CAISoldier::PointReachable 0x24c088 as FindFallbackPos calls it (from the leader's feet, the indoor check, the
// line test, no reservation list, the other humans checked): a free cell FORMATION_EDGESELECTIONSNAPDISTANCE off the
// nearest edge, indoors like the start, a clear line from the start, no standing human within
// FORMATION_LINEFORMATIONSPACING.
static bool FallbackPointReachable(const CAISoldier& leader, const Vec3& p, const Vec3& from) {
    const auto* tuning = CAITuning::Get();
    if (!ReachableFromAnchor(p, from, tuning->formationEdgeselectionsnapdistance, leader.team != nullptr, false))
        return false;
    for (const auto* other : CAIManager::Get()->GetHumanTargetList())
        if (other != &leader && !other->IsDeadOrKnockedOut() &&
            CAISoldier::CloseToPoint(p, other->GetWorldPos(), tuning->formationLineformationspacing))
            return false;
    return true;
}

bool CAITeamFallbackAction::Setup(CAITeam& t, const Vec3& dir) {
    if (!CAISequenceAction::Setup({nullptr, &t}, 0, 0)) return false;
    team = &t;
    direction = dir;
    flags |= kWaitLateSetup;
    return true;
}

// 0x26f558: the leader's feet plus the direction scaled from FALLBACK_DIST down in 0.1 steps until the point is
// reachable; at 0.5 it gives up. The macro events: 0x5d8e2787 (a point found), 0x42941681 (none).
bool CAITeamFallbackAction::FindFallbackPos(Vec3& out) const {
    const Vec3 feet = team->leader->GetFeetPos();
    float scale = CAITuning::Get()->fallbackDist;
    for (;;) {
        const Vec3 candidate = feet + direction * scale;
        scale -= 0.1f;
        if (scale <= 0.5f) {
            CAIVOManager::Get()->Send({0x42941681u, team, nullptr, nullptr, {}});
            return false;
        }
        if (FallbackPointReachable(*team->leader, candidate, feet)) {
            out = candidate;
            break;
        }
    }
    CAIVOManager::Get()->Send({0x5d8e2787u, team, nullptr, nullptr, {}});
    return true;
}

void CAITeamFallbackAction::LateSetup() {
    CAIAction::LateSetup();
    if (!team->leader || !FindFallbackPos(pos)) return;
    auto cover = std::make_unique<CAITeamTakeCoverAction>();
    if (!cover->Setup(*team, true, &pos)) {
        Finish(true);
        return;
    }
    AddSubAction(std::move(cover));
}

bool CAITeamFallbackAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    if (!(flags & kLateSetupDone)) LateSetup();
    return !Finished();
}

// CAISoldier::FindTarget 0x24c380. Search a forward arc first, then
// the whole ring. PointReachable 0x24c088 checks both predicted and current positions.
Vec3 CAISoldier::FindTarget(const Vec3& origin, float radius, std::span<const Vec3> predicted) const {
    const auto* tuning = CAITuning::Get();
    const auto others = CAIManager::Get()->USSoldiers();
    auto reachable = [&](const Vec3& p) {
        if (!ReachableFromAnchor(p, origin, tuning->formationEdgeselectionsnapdistance, team != nullptr, false))
            return false;
        for (const auto& reserved : predicted)
            if (CloseToPoint(p, reserved, tuning->formationLineformationspacing)) return false;
        for (const auto* other : others)
            if (other != this && !other->IsDeadOrKnockedOut() &&
                CAISoldier::CloseToPoint(p, other->GetWorldPos(), tuning->formationLineformationspacing))
                return false;
        return true;
    };
    const auto direction = scene::Normalize(GetFeetPos() - origin);
    for (float extra = 0; extra < 1; extra += 0.25f) {
        const auto d = direction * (radius + extra);
        for (bool arc : {true, false}) {
            const float end = arc ? 0.7853982f : 6.2831855f;
            for (float a = arc ? -end : 0.0f; a < end; a += 0.05f) {
                const float c = scene::det::Cos(a), s = scene::det::Sin(a);
                const auto p = origin + Vec3{d.x * c + d.z * s, d.y, d.z * c - d.x * s};
                if (reachable(p)) return p;
            }
        }
    }
    return origin;
}

void CAIFormation::MakeRegrouping(float radius) {
    anchor = team->leader->GetFeetPos();
    for (const auto* member : team->soldiers) {
        const int slot = member->slot;
        if (slot >= 5) continue;
        const auto feet = member->GetFeetPos();
        if (CAISoldier::CloseToPoint(feet, anchor, radius)) {
            offsets[slot] = feet - anchor;
            facings[slot] = member->GetStopFacing();
        } else {
            offsets[slot] = member->FindTarget(anchor, 1) - anchor;
        }
    }
}

// 0x274b88. Indoor cells inhibit regrouping at order time.
bool CAITeamHaltAction::Setup(AIActorRef ref, uint16_t first, uint16_t last) {
    if (!ref.team || !ref.team->leader) return false;
    // GetHaltActionPtr 0x252fb0 must run before registering this halt.
    if (const auto* fire = GetFireActionPtr(ref.team); fire && fire->IsSuppress()) {
        for (const auto* action : ref.team->actions)
            if (!action->Finished() && dynamic_cast<const CAITeamHaltAction*>(action)) return false;
    }
    if (!CAISequenceAction::Setup(ref, first, last) || CAIManager::Get()->HasAtomicTeamAction(*ref.team))
        return false;
    const auto* cell = ref.team->leader->cacheCell;
    m_regrouped = cell && cell->IsIndoor();
    // IsFiringDeep 0x2532d0 tests the bodies in both buddy teams.
    for (const auto* member : ref.team->soldiers) {
        if (!member->human || !member->human->IsFiring()) continue;
        CAIVOManager::Get()->Send({0xedebe2aau, ref.team, nullptr, nullptr, {}});
        break;
    }
    return true;
}

// CAIFormation::Refit 0x2962b8. ExtractLiveFormationData 0x2998b8
// packs occupied positions in slot order, keeping the saved facings.
static std::unique_ptr<CAIAction> RestoreFormation(CAITeamFireAction& fire) {
    auto& team = *fire.team;
    if (fire.bits & 0x100) {
        auto& formation = fire.savedFormation;
        const auto preview = CAIManager::Get()->PreviewFormation(&team, formation.anchor, nullptr, true);
        int count = 0;
        for (size_t i = 0; i < preview.positions.size(); ++i) {
            if (!preview.occupied[i]) continue;
            formation.offsets[count] = preview.positions[i] - formation.anchor;
            formation.valid[count++] = true;
        }
        for (int i = count; i < 5; ++i) {
            formation.offsets[i] = {};
            formation.valid[i] = false;
        }
        auto move = std::make_unique<CAITeamMoveFormationAction>();
        CAITeamMoveFormationAction::Params params;
        params.type = formation.type;
        params.handSignal = false;
        if (count && move->Setup(team, formation.anchor, fire.savedEdge, params)) {
            move->formation = formation;
            return move;
        }
    }
    auto cover = std::make_unique<CAITeamTakeCoverAction>();
    if (!cover->Setup(team)) return nullptr;
    return cover;
}

bool CAITeamHaltAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    CAITeam* team = actor.team;
    const auto* orator = CAIOratorManager::Get()->Find(team->leader);
    if (orator && orator->Busy(std::numeric_limits<float>::max())) return true;
    if (!m_stopped) {
        auto* fire = GetFireActionPtr(team);
        if (!CAIManager::Get()->KillTeamActions(team, this, false, false)) return true;
        team->SetMoveActionDepth(0);
        CAIVOManager::Get()->Send({0x5d8e2787u, team, nullptr, nullptr, {}});
        m_stopped = true;
        // KillTeamActions finishes the order. The manager retains it until cleanup.
        if (fire && fire->IsSuppress()) {
            auto child = RestoreFormation(*fire);
            if (!child) {
                Finish(true);
                return false;
            }
            AddSubAction(std::move(child));
            m_regrouped = true;
        }
    }
    m_elapsed += dt;
    if (m_elapsed < CRulesManager::Get()->syncTime) {
        for (CAISoldier* soldier : team->soldiers) {
            if (soldier->CalcDesyncTime() < m_elapsed && (soldier->IsShifting() || soldier->IsOhCrap()))
                soldier->SetStopPosture(IsStanding(*soldier) ? 1 : 3, false, true);
        }
        return true;
    }
    if (!m_regrouped) {
        auto* leader = team->leader;
        if (!leader || !leader->human || leader->IsDeadOrKnockedOut()) {
            Finish(true);
            return false;
        }
        if (!leader->human->IsIdle()) return true;
        m_regrouped = true;
        CAITeamMoveFormationAction::Params params;
        params.handSignal = params.flag21 = params.deviate = false;
        auto move = std::make_unique<CAITeamMoveFormationAction>();
        if (move->Setup(*team, leader->GetFeetPos(), leader->cacheEdge, params)) {
            const auto facing = leader->GetStopFacing();
            move->formation.Setup(team, 4, facing, facing, false, false);
            move->formation.MakeRegrouping(6.0f);
            move->mflags |= 8;
            AddSubAction(std::move(move));
        }
    }
    return CAISequenceAction::Update(dt);
}

// ---- CAITeamTurnAction

bool CAITeamTurnAction::Setup(CAITeam& t, const scene::Vec3& d, uint16_t s) {
    if (!CAIAction::Setup(AIActorRef{nullptr, &t}, s, 0)) return false;
    team = &t;
    for (float& f : delays) f = CRandomManager::Get()->GetAIRand()->GetRandFloat();
    dir = d;
    return true;
}

bool CAITeamTurnAction::Update(float dt) {
    if (!CAIAction::Update(dt)) return false;
    bool waiting = false;
    for (uint16_t slot = 0; slot < 5; ++slot) {
        delays[slot] -= dt;
        if (0.0f < delays[slot]) {
            waiting = true;
            continue;
        }
        // CAITeam::FindSoldierByFormationPos 0x251e28: the first of the list (head first) in the slot; the scan
        // repeats every tick until the last delay runs out
        for (CAISoldier* sd : team->soldiers) {
            if (sd->slot != slot) continue;
            CAIScannerScan(*sd, dir, false, false);
            break;
        }
    }
    if (!waiting) Finish(true);
    return !Finished();
}

// ---- CAIScanner

bool CAIScannerScan(CAISoldier& s, const scene::Vec3& in, bool head, bool stopAtWall) {
    return CAIScannerScan(s, in, head, false, true, stopAtWall);
}

bool CAIScannerScan(CAISoldier& s, const scene::Vec3& in, bool head, bool keepArc, bool setStop, bool stopAtWall) {
    // Callers without a direction use CAISoldier::ScanNone (also the original path with 0x70efaf off).
    const scene::Vec3 old = s.scanDir;
    const float l = Len(in);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    s.scanDir = {in.x * inv, in.y * inv, in.z * inv};
    // (the caches (+0xb4..): CAISoldier::Idle's UpdateCaches earlier in the tick)
    if (const CAICellEdge* e = s.cacheEdge) {
        // a high wall (not the low-wall heights), not bits 9 / 5, under 1 m off it, more than 1.5 m from its ends,
        // the soldier's +0x98 bit 15 clear
        if (!e->IsLowWall() && !((e->typeBits >> 9) & 1) && !((e->typeBits >> 5) & 1) && s.cacheEdgeDist < 1.0f &&
            1.5f < s.cacheVertexDist && !((s.flags98 >> 15) & 1)) {
            if (stopAtWall) return false;
            e->FacingInto(&s.scanDir);
        }
    }
    if (setStop) {
        s.SetStopFacing(in);
        if (s.IsProne()) {
            const bool same = std::fabs(old.x - s.scanDir.x) <= 0.01f && std::fabs(old.y - s.scanDir.y) <= 0.01f &&
                              std::fabs(old.z - s.scanDir.z) <= 0.01f;
            if (!same) s.SetStopPosture(3, false, true);
        }
    } else if (keepArc) {
        // the scan direction flattened against the stop facing: outside the SCANNING_MAXSCANANGLE cone (prone: the
        // PRONEFIRE_FRONTARCDOT cone, and the soldier kneels) the soldier turns to it
        scene::Vec3 f{s.scanDir.x, 0.0f, s.scanDir.z};
        const float fl = std::sqrt(f.x * f.x + f.z * f.z);
        const float fi = fl != 0.0f ? 1.0f / fl : 0.0f;
        f = {f.x * fi, 0.0f * fi, f.z * fi};
        const scene::Vec3 stop = s.GetStopFacing();
        const float dot = stop.x * f.x + stop.y * f.y + stop.z * f.z;
        if (!s.IsProne()) {
            if (dot < CAITuning::Get()->maxScanAngleCos) s.SetStopFacing(f);
        } else if (dot < CAITuning::Get()->pronefireFrontarcdot) {
            s.SetStopFacing(f);
            s.SetStopPosture(3, false, true);
        }
    }
    if (head) s.scanFlags &= ~2u;
    else s.scanFlags |= 2u;
    if (s.human) s.human->SetTweakDirection(head ? 0 : 1, s.scanDir, 1.0f);
    else if (auto* civ = dynamic_cast<CCivilian*>(s.body)) civ->SetTweakDirection(s.scanDir, 1.0f);
    return true;
}

}  // namespace fsw::game
