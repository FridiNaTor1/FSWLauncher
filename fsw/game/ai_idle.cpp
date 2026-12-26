// The AI actors' idle update (C:/FSW/FSW/AI; SLES_531.14): CAIManager::Update's walk over the actors, the soldier's
// Idle with its scanner (the idle look-around that draws the AI random every few seconds per soldier) and its bored
// timer.
//
//   CAIManager::Update 0x299ed0   (CCinematicManager +0x3d skips it all) the squad's Idle (slot 6), then every actor
//                                 of the actor list (+0x4c4, head first), then the actions (+0x4cc)
//   CAISquad::Idle 0x24ee80       every team of the squad (+0x68, head first)
//   CAITeam::Idle 0x2519d0        every soldier (+0x68, head first), then the bored timer (+0xe4) counts down
//   CAISoldier::Idle 0x248470     an inactive actor (+0x64 bit 1 clear) does nothing; then CAIActor::Update (the
//                                 threat tracker), UpdateCaches, +0x108 += dt, CAIScanner::Update, the gesticulator,
//                                 the orator, Bored, ...
//   CAIScanner::Update 0x2a2430   disabled (+0x3c bit 3): nothing; ScanningAllowed false or ShouldEngage false:
//                                 Abort; LookAtCamera / LookWithCamera always 0; a soldier with an unfinished action
//                                 (and +0x98 bit 11 clear) keeps his scan; TrackCuriosity; the look object; else the
//                                 two timers: a scan (bit 0) of SCANTIME +- VARIATION / 2 (moving: half) towards one
//                                 end of the arc ChooseScanArc gives (the ends alternate, bit 2), out of doors (US
//                                 side) half the time tilted by YSCANANGLE x a random, the weapon instead of the head
//                                 GUNSCANFREQUENCY % of the time (never at ease; always while moving), then a wait of
//                                 IDLETIME +- VARIATION / 2 (moving: a quarter)
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "dev_switch.h"
#include "game/cinematic.h"
#include "game/dev_protection.h"
#include "game/ai.h"
#include "game/rules_manager.h"
#include "game/ai_actions.h"
#include "game/ai_voice.h"
#include "game/ai_cellmap.h"
#include "game/ai_fire.h"
#include "game/ai_tuning.h"
#include "game/hud_cmd.h"
#include "game/hud_dpad.h"
#include "game/movement_cursor.h"
#include "game/orator.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "game/soldier_tables.h"
#include "game/target_cursor.h"
#include "game/weapon.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/system.h"
#include "mmi/trig.h"
#include "script/script_manager.h"

namespace fsw::game {

using scene::Vec3;

namespace {

constexpr float k2Pi = 6.2831855f;

// dev only (tools/pcsx2/randhook.py's counterpart): FSW_DEV_AIDRAWS=1 logs each idle draw as "aidraw <update> <site>
// h<soldier index in creation order>"
void DevDraw(const CAISoldier* s, const char* site) {
    static const bool on = [] {
        const char* e = fsw::DevSwitch("FSW_DEV_AIDRAWS");
        return e && *e == '1';
    }();
    if (!on) return;
    int i = 0;
    for (CAISoldier* o : CAIManager::Get()->AllSoldiers()) {
        if (o == s) break;
        ++i;
    }
    MMI::BootLog("aidraw %d %s h%d %08x", CAIManager::Get()->updates, site, i, s->name);
}

// CAISoldier::_bGlobalScanPermission (1; the script's AllowScanning would clear it: not used by the training)
bool g_bGlobalScanPermission = true;

// CSoldier::IsPlayingTrigger 0x118b10 (vtable 0x15c): CHuman::IsPlayingTrigger, or the shoot overlay (+0x4b4) is one
// of s_HoldTriggers 1, 12, 13, 14
bool IsPlayingTriggerS(const CSoldier& h) {
    if (h.IsPlayingTrigger()) return true;
    if (!h.tables || !h.shootAnim) return false;
    for (int i : {13, 12, 14, 1})
        if (h.shootAnim == h.tables->holdTriggers[i].anim) return true;
    return false;
}

}  // namespace

// ---- the soldier's action list (CAIActor +0x20)

CAISoldier::~CAISoldier() {
    for (CAIAction* a : actions) a->actor.soldier = nullptr;
}

void CAISoldier::NotifyActionAdded(CAIAction* a) {
    ScannerAbort();
    for (const CAIAction* o : actions)
        if (o == a) return;
    actions.insert(actions.begin(), a);  // (CAIActor::NotifyActionAdded: at the list's head)
}

void CAISoldier::NotifyActionRemoved(CAIAction* a) {
    flags98 &= ~uint64_t(4);
    for (size_t i = 0; i < actions.size(); ++i)
        if (actions[i] == a) {
            actions.erase(actions.begin() + long(i));
            break;
        }
}

bool CAISoldier::IsFinished(const CAIAction* except) const {
    for (const CAIAction* a : actions)
        if (a != except && !a->Finished()) return false;
    return true;
}

bool CAISoldier::IsBusy() const {
    return std::any_of(actions.begin(), actions.end(), [](const CAIAction* action) {
        return !(action->flags & CAIAction::kBackground);
    });
}

// CAIActor::KillActions 0x28f7c0. Only requests with the third argument
// set leave bit-8 actions for FinishLateKillActions.
void CAIAction::CancelActions(std::vector<CAIAction*>& actions, const CAIAction* except, bool preserve) {
    struct Request {
        const CAIAction* except;
        bool preserve;
    } request{except, preserve};
    FinishEach(actions, [](const CAIAction& action, const void* context) {
        const auto& r = *static_cast<const Request*>(context);
        return &action != r.except && !action.Finished() && !(r.preserve && (action.flags & kPreserveOnCancel));
    }, &request);
}

bool CAISoldier::KillActions(bool respectAtomic, const CAIAction* except, bool preserve) {
    if (respectAtomic && std::any_of(actions.begin(), actions.end(), [](const CAIAction* action) {
            return (action->flags & CAIAction::kAtomic) != 0;
        }))
        return false;

    CAIAction::CancelActions(actions, except, preserve);
    script::CScriptManager::Get()->NotifyActionsKilled(name);
    gestures.clear();
    gestureState = GestureState::Idle;
    if (auto* orator = CAIOratorManager::Get()->Find(this)) orator->Flush(0.0f);
    return true;
}

Vec3 CAISoldier::GetCurrFacing() const {
    // (+0x60 bit 34, a virtual soldier (SetVirtual): its +0x160; no virtual soldiers here)
    float s = 0, c = 1;
    MMI::Vu0SinCos(body ? body->curAngle : 0.0f, &s, &c);
    return {s, 0.0f, c};
}

// 0x298bc8: the move action also waits for gestures queued behind an oration while the soldier is able to move.
bool CAISoldier::GesticulatorBusy(bool withQueue) const {
    if (IsDeadOrKnockedOut()) return false;
    if (gestureState != GestureState::Idle) return true;
    const CAIOrator* orator = withQueue ? CAIOratorManager::Get()->Find(this) : nullptr;
    return orator && orator->HandsignalInQueue();
}

// 0x298680: AddAnimation advances a newly filled queue to its first state immediately.
void CAISoldier::AddGesture(int trigger) {
    gestures.push_back(trigger);
    UpdateGesture();
}

// 0x298700: the horizontal sector picks the direction of the point animation.
void CAISoldier::PointToPoint(const scene::Vec3& destination) {
    const scene::Vec3 delta = destination - GetFeetPos();
    if (std::sqrt(scene::Dot(delta, delta)) < CAITuning::Get()->moveformationMindistforhandsignal ||
        IsUnderFire() || IsShifting()) return;
    const float angle = CCWVectorAngleDiff(GetCurrFacing(), {delta.x, 0, delta.z});
    if (angle < 0.7853982f || 5.4977875f < angle) AddGesture(0);
    else if (0.7853982f < angle && angle < 2.3561945f) AddGesture(2);
    else if (2.3561945f < angle && angle < 3.926991f) AddGesture(3);
    else AddGesture(1);
}

void CAISoldier::UpdateGesture() {
    if (!human || gestures.empty()) return;
    switch (gestureState) {
    case GestureState::Idle:
        gestureState = GestureState::Queued;
        return;
    case GestureState::Queued:
        if (human->IsPlayingTrigger()) return;
        if (!IsProne() && human->TriggerAnimation(gestures.front())) {
            gestureState = GestureState::AwaitingAnimation;
            return;
        }
        break;
    case GestureState::AwaitingAnimation:
        if (human->IsPlayingTrigger()) gestureState = GestureState::Playing;
        return;
    case GestureState::Playing:
        if (human->IsPlayingTrigger() || (!human->IsMoving() && !human->IsIdle(human->GetIdlePosture())))
            return;
        break;
    }
    gestures.pop_front();
    gestureState = GestureState::Idle;
}

// ---- CAIScanner (+0x1c4; C:/FSW/FSW/AI/AIScanner.cpp)

void CAISoldier::ScannerSetup() {
    scanWait = 0, scanTimer = 0;
    scanFlags = 1;
    const CAITuning* t = CAITuning::Get();
    scanArcLo = scanArcHi = 0;
    scanLimitLo = 0;
    scanFov = t->scanningFovdistance;
    scanFacing = GetCurrFacing();
    scanDir = scanFacing;
    scanLookObject = -1;
    // ClearLimitArc 0x2a1d40
    scanLimitLo = t->scanningMaxscanangle;
    scanLimitHi = k2Pi - t->scanningMaxscanangle;
}

bool CAISoldier::ScanningAllowed() const {
    if (!g_bGlobalScanPermission) return false;
    if (IsSquadLeader()) return true;
    const bool busyBody = body && (body->IsMoving() || (human && IsPlayingTriggerS(*human)));
    // moving or playing a trigger: a US soldier only while he holds his weapon at the sight
    if (busyBody && side == 0 && !(human && human->IsSighted())) return false;
    return !GesticulatorBusy(false);
}

bool CAISoldier::IsSpecialRushing() const {
    if (!body || !body->IsMoving()) return false;
    const int move = body->moveReq;
    return (move >= MOVE_RSH60 && move <= MOVE_RSH240) || move == MOVE_RSH300;
}

// CAIScanner::Scan with no direction: the tweak cleared (CSoldier vtable 0x144, twice), the direction = the facing
void CAISoldier::ScanNone() {
    if (human) {
        human->ClearTweakDirection();
        human->ClearTweakDirection();
    } else if (auto* civ = dynamic_cast<CCivilian*>(body)) civ->ClearTweakDirection();
    scanDir = GetCurrFacing();
}

void CAISoldier::ScannerAbort() {
    scanTimer = 0;
    ScanNone();
}

float CAISoldier::CalculateAngularWidth(const CAISoldier& o, bool left) const {
    if (cachePos.x == o.cachePos.x && cachePos.y == o.cachePos.y && cachePos.z == o.cachePos.z) return 0.0f;
    const Vec3 d = cachePos - o.cachePos;
    const CAITuning* t = CAITuning::Get();
    const float w = left ? t->scanningLeftsoldiertanwidth : t->scanningRightsoldiertanwidth;
    return scene::TrigAtan(w / std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
}

bool CAISoldier::ChooseScanArc(float* lo, float* hi) {
    const CAITuning* t = CAITuning::Get();
    if (!team) {
        *lo = t->scanningMaxscanangle;
        *hi = k2Pi - t->scanningMaxscanangle;
        return true;
    }
    const Vec3 stop = GetStopFacing();
    float a0 = scanLimitLo, a1 = scanLimitHi;
    if (cacheEdgeDist < t->scanningMindistancetoscanaway && cacheEdge) {
        // a wall close by: the arc reaches round to it
        Vec3 e = cacheEdge->v2 - cacheEdge->v1;
        const float l = std::sqrt(e.x * e.x + e.y * e.y + e.z * e.z);
        const float inv = l != 0.0f ? 1.0f / l : 0.0f;
        e = {e.x * inv, e.y * inv, e.z * inv};
        const float dot = stop.x * e.x + stop.y * e.y + stop.z * e.z;
        float a = CCWVectorAngleDiff(stop, e);
        if (0.0f < dot && 3.1415927f < a) a = 0.0f;
        float b = a + 3.1415927f;
        if (k2Pi < b) b = k2Pi;
        if (a < a0) a0 = a;
        if (a1 < b) a1 = b;
    }
    // the teammates: the arc keeps off them by their angular widths
    for (CAISoldier* o : team->soldiers) {
        if (o == this) continue;
        Vec3 d = o->GetWorldPos() - GetWorldPos();
        if (d.x == 0.0f && d.z == 0.0f) return false;
        const float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const float inv = l == 0.0f ? 0.0f : 1.0f / l;
        d = {d.x * inv, d.y * inv, d.z * inv};
        const float a = CCWVectorAngleDiff(stop, d);
        const float left = a - CalculateAngularWidth(*o, true);
        const float right = CalculateAngularWidth(*o, false);
        if (left < a0) a0 = left;
        if (a1 < a + right) a1 = a + right;
    }
    if (a0 < 0.0f) a0 = 0.0f;
    if (k2Pi < a1) a1 = k2Pi;
    *lo = a0;
    *hi = -(k2Pi - a1);
    if (*lo == 0.0f && *hi == 0.0f) return false;
    // wide enough: the facing turned by both ends at most 0.75 (cosine) apart
    const Vec3 f = GetCurrFacing();
    float s0, c0, s1, c1;
    MMI::Vu0SinCos(*lo, &s0, &c0);
    MMI::Vu0SinCos(*hi, &s1, &c1);
    const float d = (f.x * c0 + f.z * s0) * (f.x * c1 + f.z * s1) + f.y * f.y +
                    (-f.x * s0 + f.z * c0) * (-f.x * s1 + f.z * c1);
    return d <= 0.75f;
}

void CAISoldier::ScannerUpdate(float dt) {
    if (scanFlags & 8) return;
    if (!ScanningAllowed()) return ScannerAbort();
    // (LookAtCamera / LookWithCamera: always 0 in this build)
    if (!ShouldEngage()) return ScannerAbort();
    if (!IsFinished() && !((flags98 >> 11) & 1)) return;
    // TrackCuriosity 0x2a1998 branches to the head scan at 0x2a26c8
    // without advancing either of the idle timers.
    if (const auto* contact = threatTracker.ChooseCuriosity()) {
        CAIScannerScan(*this, contact->lastKnown - SoldierEyePos(this), true, false, false, false);
        return;
    }
    // 0x2a2430. TRACK follows the live root after curiosity, before either timer.
    if (scanLookObject >= 0 && body && body->world) {
        const auto target = body->world->World(scanLookObject).Translation();
        CAIScannerScan(*this, target - SoldierEyePos(this), !(scanFlags & 0x40),
                       (scanFlags & 0x10) != 0, (scanFlags & 0x20) != 0, false);
        return;
    }
    ZeroRandom* r = CRandomManager::Get()->GetAIRand();
    const CAITuning* t = CAITuning::Get();
    if (scanFlags & 1) {
        scanTimer -= dt;
        if (scanTimer <= 0.0f) {
            // the scan is over: the wait
            scanTimer = 0;
            scanFlags &= ~1u;
            DevDraw(this, "end");
            const float f = r->GetRandFloat();
            scanWait = (t->scanningIdletime + f * t->scanningIdletimeVariation) - t->scanningIdletimeVariation * 0.5f;
            if (body && body->IsMoving()) scanWait *= 0.25f;
            return;
        }
        // scanning: the scan direction again, by the weapon or the head (bit 1)
        CAIScannerScan(*this, scanDir, !((scanFlags >> 1) & 1), false, false, false);
        return;
    }
    scanWait -= dt;
    if (!(scanWait <= 0.0f)) return ScanNone();  // waiting: no scan direction
    scanWait = 0;
    scanFlags |= 1;
    DevDraw(this, "start");
    const float f = r->GetRandFloat();
    scanTimer = (t->scanningScantime + f * t->scanningScantimeVariation) - t->scanningScantimeVariation * 0.5f;
    if (body && body->IsMoving()) scanTimer *= 0.5f;
    if (!ChooseScanArc(&scanArcLo, &scanArcHi)) {
        scanWait = dt;
        scanFlags &= ~1u;
        return;
    }
    Vec3 base = GetStopFacing();
    if (body && body->IsMoving()) base = GetCurrFacing();
    const float a = (scanFlags & 4) ? scanArcLo : scanArcHi;
    scanFlags ^= 4u;
    float s, c;
    MMI::Vu0SinCos(a, &s, &c);
    scanDir = {base.x * c + base.z * s, base.y, -base.x * s + base.z * c};
    // out of doors (US side): half the time the scan tilts up or down by YSCANANGLE x a random
    if (side == 0 && cacheCell && !cacheCell->IsIndoor() && r->GetRandFloat() < 0.5f) {
        float ts, tc;
        MMI::Vu0SinCos(t->scanningYscanangle * r->GetRandFloat(), &ts, &tc);
        scanDir.y += ts / tc;
    }
    const int32_t roll = int32_t(r->GetRand());
    const bool gun = uint32_t(roll % 100000) < uint32_t(uint16_t(t->scanningGunscanfrequency)) * 1000u;
    scanFlags = (scanFlags & ~2u) | (gun ? 2u : 0u);
    if (IsAtEasePosture(body ? body->GetIdlePosture() : 0)) scanFlags &= ~2u;
    if (body && body->IsMoving()) scanFlags |= 2u;
}

// ---- CAISoldier::Idle 0x248470

// 0x2462b8: a shot can request a downed state, which Idle applies after the AI and orator updates.
void CAISoldier::QueueTrainingDamageState(int damageState) {
    if (CSettings::Get()->missionIndex >= 0) QueueDamageState(damageState);
}

void CAISoldier::QueueDamageState(int damageState, CAISoldier* source, int cause, bool scripted) {
    if (scripted ? !body : !human || human->invincible || ProtectedByDeveloper(this)) return;
    if (body->bodyState == damageState ||
        pendingDamageTime > 0 || damageState < 1 || damageState > 6 || damageState == 5)
        return;
    if (damageState >= 4) {
        pendingSource = source;
        pendingCause = cause;
        pendingScripted = scripted;
        pendingDamageState = damageState;
        pendingDamageTime = 0.00001f;
    } else {
        human->ApplyDamageState(damageState);
        if (human->bodyState != damageState) return;
        constexpr uint32_t injury[] = {0, 0x978f4671, 0xb4642eca, 0x562fdeba};
        CAIVOManager::Get()->Send({injury[damageState], team, this, nullptr, {}});
        if (damageState == 3) {
            KillActions();
            SetStopPosture(2, false, true);
        }
        coop::ForEachView([&] { CHUDCmd::Get()->DisplayIncapacitated(this); });
        // 0x246b98..0x246bc8: a wounded OPFOR soldier relieves both US fire teams (AddStressDeep on Alpha and Bravo
        // with STRESS_ENEMYDOWN, negative in ai.ini)
        if (side == 1) {
            auto* manager = CAIManager::Get();
            for (const uint32_t crc : {0x61404271u, 0x65815fc6u})
                if (CAITeam* us = manager->GetTeamByCRC(crc))
                    for (auto* member : us->soldiers) member->AddStress(CAITuning::Get()->stressEnemydown);
        }
        if (team)
            for (auto* member : team->soldiers) member->AddStress(CAITuning::Get()->stressTeaminjury);
    }
}

// CProjectileManager::FindByID 0x191eb8. A release can move the vector.
const CProjectile* CAIManager::FindProjectile(unsigned id) const {
    if (id)
        for (const auto& p : m_released)
            if (p.id == id) return &p;
    return nullptr;
}

// CAISoldier::DetectProjectiles 0x247c90. Stress precedes the distance
// check. Only the warning for a dangerous object interrupts orders.
void CAIManager::DetectProjectiles(CAISoldier& s) {
    auto* voice = CAIVOManager::Get();
    const auto* tracked = FindProjectile(s.incomingProjectile);
    for (auto it = m_released.rbegin(); it != m_released.rend(); ++it) {
        const auto& p = *it;
        const bool friendly = p.owner && !s.TakesFireFrom(*p.owner, 1, CRulesManager::Get()->rangeShort);
        if (friendly && p.remaining > 2) continue;
        s.AddStress(CAITuning::Get()->stressExplosion);
        voice->MicroEvent(0xfea41b2cu, nullptr, &s);
        const auto delta = s.GetWorldPos() - p.position;
        if (scene::Dot(delta, delta) >= (friendly ? 49.f : 100.f)) continue;
        if (p.item == 7 || p.item == 8) {
            voice->Send({p.item == 7 ? 0xb90f6a24u : 0x1583b186u, nullptr, &s, nullptr, {}});
        } else if (p.item != 2 || s.side == 1) {
            voice->Send({0xbc2759b0u, s.team, s.team ? nullptr : &s, nullptr, {}});
        }
        if (p.item == 2 || p.item == 7) continue;
        if (!CCinematicManager::Get()->Cineractive() && (!tracked || p.remaining > tracked->remaining)) {
            tracked = &p;
            s.incomingProjectile = p.id;
        }
        if (!allowSelfPreservation || s.side != 0 || (s.flags98 & 0x200)) continue;
        const bool atomic = std::any_of(s.actions.begin(), s.actions.end(), [](auto* action) {
            return action->flags & CAIAction::kAtomic;
        });
        if (s.team && !HasAtomicTeamAction(*s.team)) {
            KillTeamActions(s.team);
            if (!(s.team->flags200 & 0x20)) s.team->flags200 &= ~0x10u;
        }
        if (!atomic) {
            s.KillActions(true, nullptr, false);
            if (s.team && !(s.team->flags200 & 0x20)) s.team->flags200 &= ~0x10u;
        }
    }
}

// CAISoldier::SelfPreservation 0x249538, teamed branch.
static bool CanReactFromCover(const CAISoldier& soldier, const CAIThreat* contact) {
    const auto* rules = CRulesManager::Get();
    if ((soldier.ActiveTeam()->flags200 & 0x10) &&
        rules->GetTotalCoverage(soldier, nullptr, CAIManager::Get()->AllSoldiers()) != 1) return false;
    CCoverZone* zone = nullptr;
    if (!contact || rules->GetCoverage(soldier, *contact->target, &zone) <= 2 || !zone) return true;
    const auto* edge = zone->GetEdge(soldier.GetFeetPos());
    return edge && edge->IsLowWall();
}

// CAIActor::LateSetupDone 0x28f8f0. The list holds everything the team is the actor of, a bound's fire orders to its halves
// too: between such an order and the men's own actions they are not free to react.
static bool TeamSetupDone(const CAITeam& team) {
    constexpr auto mask = CAIAction::kBackground | CAIAction::kWaitLateSetup | CAIAction::kFinished | CAIAction::kLateSetupDone;
    return std::none_of(team.actions.begin(), team.actions.end(),
                        [](const CAIAction* a) { return (a->flags & mask) == CAIAction::kWaitLateSetup; });
}

// 0x24d3f0. Panic is enabled in all five PAL lesson states.
void CAISoldier::AddStress(float delta) {
    if (side == 0) stress = std::clamp(stress + delta, 0.0f, 100.0f);
}

void CAISoldier::Idle(float dt) {
    if (!((actorFlags >> 1) & 1)) return;
    // Idle 0x248470, first block: a US soldier lying wounded (damage state 3, not KO'd) feeds StillWounded, a
    // knocked-out one not yet secured (+0x98 bit 7) StillIncapacitated, on every AI update and before the casualty's
    // early return. VOAI.csv's Alert_StillWounded / Alert_StillIncapacitated buckets (300, no decay) turn them into
    // the casualty's own StillWounded / StillIncapacitated lines (*Soldier): the downed soldier's moans.
    if (side == 0 && body) {
        const bool kod = body->bodyState == 4 || body->bodyState == 5;  // IsKOd 0x49aa40
        if (!kod ? body->bodyState == 3 : !(flags98 & 0x80))
            CAIVOManager::Get()->MicroEvent(kod ? 0xb2c491d8u : 0xa1f488c3u, nullptr, this);
    }
    if (human && IsDeadOrKnockedOut()) {
        // Idle 0x248470. A surrendered soldier has no active physics body.
        // Keep the elapsed time through pickup and release.
        if (!human->ragdoll.motion.empty()) {
            outTime += dt;
            if (outTime > 2 && side == 0 && !script::CScriptManager::Get()->aidDisabled)
                human->ragdoll.SetCarryPose();
        }
        threatTracker.Clear(ActiveTeam() ? &ActiveTeam()->threatPool : nullptr);
        if (CAIOrator* orator = CAIOratorManager::Get()->Find(this)) orator->Update(dt);
        return;
    }
    // (The side 0 VO for knocked out and cineractive soldiers.)
    threatTracker.Update(*this, dt);
    UpdateCaches();
    idleTime += dt;
    ScannerUpdate(dt);
    UpdateGesture();
    if (CAIOrator* orator = CAIOratorManager::Get()->Find(this)) orator->Update(dt);
    if (pendingDamageTime > 0 && (pendingDamageTime -= dt) <= 0) {
        const int damageState = pendingDamageState;
        pendingDamageState = 0;
        if (human) human->ApplyDamageState(damageState, pendingScripted);
        else if (auto* civilian = dynamic_cast<CCivilian*>(body)) civilian->Down();
        if (body && body->bodyState == damageState && damageState >= 4) {
            outTime = 0;
            // SetDamageState 0x2462b8 calls slot 14 (false, null, true)
            // before CAIOrator::Die. Release the current action so the
            // delayed tagged walk can pass its busy check.
            auto* voice = CAIVOManager::Get();
            if (damageState == 4) voice->Send({0x3eef3c37u, team, this, nullptr, {}});
            KillActions(false);
            if (team)
                for (auto* member : team->soldiers) member->AddStress(CAITuning::Get()->stressTeamdeath);
            CAIManager::Get()->NotifySoldierDied(*this);  // MAISoldierDied {soldier, side}
            CAIManager::Get()->RemoveCasualty(*this);
            if (auto* orator = CAIOratorManager::Get()->Find(this)) orator->ctrl.reset();
            script::CScriptManager::Get()->SoldierDied(this);
            coop::ForEachView([&] { CHUDCmd::Get()->DisplayIncapacitated(this); });
            voice->Send({0x5e156fb4u, team, this, nullptr, {}});  // Alert_Death
            if (side == 0) {
                auto* enemy = pendingSource && pendingSource->side != 0 ? pendingSource : nullptr;
                voice->Send({0x40310b81u, team, this, enemy, {}});
                if (role == 4) voice->Send({0xd2671a2fu, team, this, pendingSource, {}});
            } else if (side == 1 || side == 2) {
                // 0x2469ec / 0x246ae8: Alert_EnemyDown (OPFOR) / Alert_CivilianDown (side 2) for the source's
                // soldier (GetSoldierPtr) and his team (GetTeam)
                voice->Send({side == 1 ? 0xd43a92e6u : 0xc602ff21u, pendingSource ? pendingSource->team : nullptr,
                             pendingSource, nullptr, {}});
            }
            if (pendingCause == 1 || pendingCause == 2)
                voice->Send({pendingCause == 1 ? 0x1629444du : 0x1c946f47u, team, this, pendingSource, {}});
        }
        return;
    }
    AddStress(-CAITuning::Get()->stressDecay * dt);
    // 0x248774..0x2487a4, in the original's order: IsPanicked 0x24d458 -> Panic, Bored, Mourn; then the team timer
    // (+0x190; the rejoin of +0x98 bit 32 is CAIManager::UpdateTreatment here)
    if (IsPanicked()) Panic();
    Bored(dt);
    Mourn(dt);
    if (team) timeWithTeam += dt;
    auto* manager = CAIManager::Get();
    if (human) manager->DetectProjectiles(*this);
    // Idle 0x248a2c / 0x248adc. Only the soldier granted resource 3 reports pressure.
    if (side == 0 && manager->VoiceTurn(this) && threatTracker.HasActiveAttacker()) {
        const float score = threatTracker.GetPressure().score;
        if (score > 0) CAIVOManager::Get()->MicroEvent(score >= 3 ? 0xf3653d46u : 0xd9aff874u, nullptr, this);
    }
    if (side == 1) UpdateHUDSector();  // 0x248b04
    // 0x248b20..0x248b7c: the soldier granted resource 1 (+0x1b0; CAISoldier::Setup registers every soldier for
    // resources 1..4 in turn, so the cursor of list 1 walks the soldiers as list 3's does: VoiceTurn), of any side,
    // fully covered from every opponent that sees him (GetTotalCoverage 1), standing still and not in an
    // ammunition-checked point fire (+0x100), raises the macro event 0xb4b6dc9b (no team)
    if (body && manager->VoiceTurn(this) &&
        CRulesManager::Get()->GetTotalCoverage(*this, nullptr, manager->AllSoldiers()) == 1 && ammoCheckedFire != 1 &&
        !body->IsMoving())
        CAIVOManager::Get()->Send({0xb4b6dc9bu, nullptr, this, nullptr, {}});
    // 0x248b80..0x248d80, on every update (the buckets' cooldowns pace it): a soldier whose weapon in hand is out of
    // ammunition raises 0x458c10f0; otherwise a member of Alpha, Bravo or the third team raises Alert_AmmoLow
    // (0x704d85ee) while the D-pad's ammunition count for his team is below 20
    if (human) {
        const CWeapon* weapon = human->weapons[0];
        if (weapon && weapon->OutOfAmmo()) {
            CAIVOManager::Get()->Send({0x458c10f0u, team, this, nullptr, {}});
        } else if (team) {
            const int panel = team->crc == 0x61404271u ? 1 : team->crc == 0x65815fc6u ? 2 : team->crc == 0x68c2791fu ? 3 : 0;
            if (panel && CHUDDPad::Get()->GetAmmoCount(panel) < 20)
                CAIVOManager::Get()->Send({0x704d85eeu, team, this, nullptr, {}});
        }
    }
    IdleAttackers();
    IdleAtEase();
    // (+0x17c counts down to 0 here; only the constructor writes it (0) and only the dead HashState reads it.
    // TacticalReload 0x249510 only calls IsBusy (vtable 0xec) and drops the result. A US soldier's SetHidden(false)
    // (vtable 0x84) clears the human's hidden bit unless +0x60 bit 35: nothing in this build hides a soldier.)
    SelfPreservation();
    // 0x249240: carrying a casualty with +0x98 bit 35 the micro event 0xb3108d2e, on every Idle (the VO bucket
    // paces it). Setup 0x245b28 sets the bit; CAITeamPickupAction clears it at the lift (Update 0x277ba0) and sets it
    // again in Finish 0x276a00, so a carrier is quiet from the lift until his pickup action ends
    if (IsCarrying() && (flags98 & 0x800000000ull))
        CAIVOManager::Get()->MicroEvent(0xb3108d2eu, nullptr, this);
}

// The attackers block of CAISoldier::Idle 0x248470 (0x248dd0..0x248f80): with a chosen threat or standing still, the
// list is pruned (PruneAttackers). CRulesManager +0x30 is 1 (the constructor's; nothing changes it): the age limit is
// 1e20, the summed scale +0x2c4 is not reset or added up and the entries do not age (the +0x30 == 0 branches).
void CAISoldier::IdleAttackers() {
    if (threatTracker.ChooseThreat() || !body || !body->IsMoving()) threatTracker.PruneAttackers(*this);
}

// CAITeamFireAction::Finish 0x272cd0 and CAITeamBoundAction::Finish 0x26b1e8 leave the lock to a scene that runs
// (CCinematicManager +0x50). The single man's actions don't ask in the original (CAISoldierPointFireAction::Finish
// 0x263438, CAITeamPickupAction::Finish 0x276a00, CAITeamCASEVACAction::Update 0x26c878): his return fire, ended by the
// scene, opened the lock the scene had just set, he fired back once more, and a row that waits for him never came to
// its end (Chapter 4, the tank at the gate; Chapter 7, the end). The original hangs there as well, 2 of 7 times in
// PCSX2: a difference on purpose. Only for the teams whose lock the scene's end opens again; the others
// would keep it.
void CAISoldier::UnlockReactions() {
    if (!CCinematicManager::Get()->HoldsReactions(team)) flags98 &= ~uint64_t(0x20000);
}

// CAISoldier::SelfPreservation 0x249538: +0x98 bit 5 (LogBullet's) is read and cleared; an opponent within
// RANGE_SHORT (the full 3D distance, CAIRSPManager::IsAnyEnemyWithinRadius) makes the tracker look (Update(0, true,
// false)); then, with self preservation allowed, a US soldier not on an indoor edge, not locked out (+0x98 bit 17)
// and whose team has set up: not busy sets +0x98 bit 16, which the team's KillActions clears (a soldier busy since
// keeps it). With a contact (not a glance) or an incoming projectile, a soldier without a team takes cover
// (CAISoldierTakeCoverAction, TAKECOVER_SEARCHDISTANCE); one in a team, unless his team's +0x200 bit 4 asks for full
// cover he does not have, or his cover from the contact is partial or better (GetCoverage > 2) on an edge that is not
// a low wall, reacts with a CAISoldierSelfPreservationAction once his own actions are finished.
void CAISoldier::SelfPreservation() {
    flags98 &= ~uint64_t(0x20);  // (with the contact's +0x60 bit 2 below: nothing reads either)
    auto* manager = CAIManager::Get();
    const float range = CRulesManager::Get()->rangeShort;
    if (body && manager->IsAnyEnemyWithinRadius(*this, range * range))
        threatTracker.Search(*this, manager->GetHumanTargetList());
    if (!manager->allowSelfPreservation || side != 0 || !human) return;
    if (cacheEdge && cacheEdge->IsIndoor()) return;
    if (flags98 & 0x20000) return;
    // (GetTeam 0x49a968 is the half of the team during a bound: CAITeam::AddSoldier 0x24fb90 sets it)
    if (ActiveTeam() && !TeamSetupDone(*ActiveTeam())) return;
    if (!IsBusy()) flags98 |= 0x10000;
    if (!(flags98 & 0x10000)) return;
    // (Port guard, kept from the Lesson 2 GPS fix 85cd4dd9: the leader holding the GPS (IDLE_KNL_GPS requested)
    // does not react, so the map stays open until the player closes it as in PCSX2.)
    if (human->idleReq == IDLE_KNL_GPS) return;
    const auto* contact = threatTracker.ChooseThreatNoPeeking();
    if (!contact && !incomingProjectile) return;
    if (!team) {
        TakeCover();
        return;
    }
    if (!CanReactFromCover(*this, contact)) return;
    if (!IsFinished()) return;
    auto reaction = std::make_unique<CAISoldierSelfPreservationAction>();
    if (reaction->Setup(*this)) CAIManager::Get()->AddAction(std::move(reaction), true);
}

// CAISoldier::Mourn 0x24d480: every other active soldier of the CAIRSPManager list (registration order) within
// DEADNOTICERADIUSSQ of this one (GetWorldPos, the full 3D distance) that is not out but has been out for 5 s or more
// (+0x1a8, reset when he goes down: only a soldier back on his feet) makes this soldier say: an OPFOR 0x33323fb2, a
// US one (not carried, not inside a CASEVAC box) 0x7dd8fa71 (0xcec225b5 when knocked out: never, he is not out),
// a civilian 0x1708a56a. The test reads IsOut (vtable 0x114) the way round the disassembly has it (0x24d540 bnel
// v0: an out soldier is skipped).
void CAISoldier::Mourn(float) {
    if (!body) return;
    const float radiusSq = CAITuning::Get()->deadnoticeradiussq;
    const scene::Vec3 own = GetWorldPos();
    for (CAISoldier* other : CAIManager::Get()->AllSoldiers()) {
        if (other == this || !other->body || !(other->actorFlags & 2) || other->IsDeadOrKnockedOut()) continue;
        const scene::Vec3 d = own - other->GetWorldPos();
        if (!(scene::Dot(d, d) <= radiusSq) || other->outTime < 5.0f) continue;
        uint32_t event = 0x1708a56au;
        if (other->side == 1) {
            event = 0x33323fb2u;
        } else if (other->side == 0) {
            if (other->IsCarried() || CMovementCursor::FindCasevac(other->GetFeetPos())) continue;
            event = 0x7dd8fa71u;
        }
        CAIVOManager::Get()->Send({event, nullptr, this, nullptr, {}});
    }
}

// The at-ease block of CAISoldier::Idle 0x248470 (after Bored, which sets +0x98 bit 30 while fidgeting): an idle US
// soldier with nothing special going on (not syncing with his team (+0xe4 +0x200 bit 1), not moving (+0x98 bit 9),
// shifting, ducking, passing (postures 0x13..0x16), aiding (0x21) or in a special posture; leaning and stretchering
// are always false in this build) who has finished setting up (+0x98 bit 18) and holds no emplaced weapon or trigger
// animation lowers his weapon when he is sighted with +0x98 bit 14, risks fratricide, faces a wall or fidgets, or
// otherwise only when both his weapons (TFiring 0 and 1) are out of ammo
void CAISoldier::IdleAtEase() {
    if (!human || !body || side != 0) return;
    if (team && (team->flags200 & 2)) return;  // IsSyncing 0x247920
    if (!body->IsIdle() || (flags98 & 0x200)) return;
    const int p = body->GetIdlePosture();
    const bool passing = unsigned(p - 0x13) < 4u;  // IsPassing 0x24b2e0
    if (IsShifting() || IsOhCrap() || passing || p == 0x21 || IsInSpecialPosture()) return;
    if (!((flags98 >> 18) & 1)) return;
    if (human->HasStationaryWeapon() || IsPlayingTriggerS(*human)) return;  // vtable 0x1d4, 0x15c
    // CSoldier::IsOutOfAmmo 0x11d608 (vtable 0x1c4): no weapon in the slot, or CWeapon::OutOfAmmo
    const auto outOfAmmo = [&](int slot) { return !human->weapons[slot] || human->weapons[slot]->OutOfAmmo(); };
    if ((!human->IsSighted() || !(flags98 & 0x4000)) && !FratricideRisk(true) && !FacingIntoWall() &&
        (!IsFinished() || !(flags98 & 0x40000000))) {
        if (!outOfAmmo(0) || !outOfAmmo(1)) return;
    }
    AtEase(true);
}

// CAISoldier::AtEase 0x2477e0. At ease: a standing soldier drops to the at-ease stand (posture 0), a kneeling one
// to the at-ease kneel (2); a prone one stays. Engaging (ShouldEngage, not shifting): +0x98 bit 30 is cleared and a
// standing soldier raises to the ready stand (1), a kneeling one to the ready kneel (3)
void CAISoldier::AtEase(bool ease) {
    const int p = body ? body->GetIdlePosture() : 0;
    if (ease) {
        if (IsProne()) return;
        if (IsStanding(*this)) {
            if (p != 0) SetStopPosture(0, true, true);
        } else if (p != 2) {
            SetStopPosture(2, true, true);
        }
        return;
    }
    if (!ShouldEngage() || IsShifting()) return;
    flags98 &= ~uint64_t(0x40000000);
    if (IsStanding(*this)) {
        if (p != 1) SetStopPosture(1, false, true);
    } else if (IsKneeling() && p != 3) {
        SetStopPosture(3, false, true);
    }
}

// CAISoldier::Panic 0x24ddf0: a panicked soldier who is not busy and stands idle acts on his own, at
// STRESS_PANICACTIONCHANCE percent per update, against the threat he would choose: a third of the time he lobs a
// fragmentation grenade toward it (no release point, the velocity 6 m/s horizontally toward the threat and 3 m/s
// up), a third he takes cover (as SelfPreservation's TakeCover) and a third he fires suppressive bursts at its last
// known position (standing, point mode, the ammunition check, a GetLOS first)
void CAISoldier::Panic() {
    if (!human || IsBusy() || !human->IsIdle()) return;
    ZeroRandom* r = CRandomManager::Get()->GetAIRand();
    if (CAITuning::Get()->stressPanicactionchance < r->GetRandFloat() * 100.0f) return;
    const CAIThreat* contact = threatTracker.ChooseThreat();
    if (!contact) return;
    const scene::Vec3 target = contact->lastKnown;
    const scene::Vec3 pos = GetFeetPos();
    const float dx = target.x - pos.x, dz = target.z - pos.z;
    const float length = std::sqrt(dx * dx + dz * dz);
    const float inverse = length != 0.0f ? 1.0f / length : 0.0f;
    const float choice = r->GetRandFloat();
    if (choice < 0.33f) {
        auto grenade = std::make_unique<CAISoldierGrenadeAction>();
        grenade->velocity = {dx * inverse * 6.0f, 3.0f, dz * inverse * 6.0f};
        grenade->item = 1;
        grenade->slot = 4;  // TUISideOffset 0
        grenade->fromHand = true;
        // LateSetup 0x260898 scans along the velocity, normalised
        const scene::Vec3& v = grenade->velocity;
        const float vl = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        grenade->direction = {v.x / vl, v.y / vl, v.z / vl};
        if (grenade->Setup({this, nullptr}, 0, 0)) CAIManager::Get()->AddAction(std::move(grenade), true);
    } else if (choice < 0.67f) {
        TakeCover();
    } else {
        auto point = std::make_unique<CAISoldierPointFireAction>();
        PointFireArgs args;
        args.standing = args.pointMode = true;
        args.bullet = 2;
        args.ammoCheck = args.getLOS = true;
        if (point->Setup(*this, target, 0, args)) CAIManager::Get()->AddAction(std::move(point), true);
    }
}

// CAISoldier::Bored 0x24d720 (+0x98 bit 34: CAISoldier::Setup sets it; CCinematicManager::SetCineractiveMode clears it
// for the cinematic's actors while it runs): a US soldier standing still counts his bored timer (+0x194) down (three
// times as fast standing); when it, and the team's (+0xe4), have run out he draws a new one and, idle with nothing to
// do, fidgets: a standing soldier kneels (SetStopPosture 2), a kneeling or prone one plays one of the "sld1_*" bored
// animations half the time; then the "bored" VO and the team's timer
void CAISoldier::Bored(float dt) {
    const uint64_t f = flags98;
    flags98 &= ~uint64_t(0x40000000);
    if (side != 0 || !((f >> 34) & 1)) return;
    const bool moving = body && body->IsMoving();
    if (!moving && 0.0f < boredTime) {
        boredTime -= dt;
        if (IsStanding(*this)) boredTime -= dt + dt;
        if (0.0f < boredTime) return;
    }
    if (team && 0.0f < team->boredTimer) return;
    const CAITuning* t = CAITuning::Get();
    ZeroRandom* r = CRandomManager::Get()->GetAIRand();
    DevDraw(this, "bored");
    boredTime = t->boredTime + r->GetRandFloat() * t->boredTime;
    if (moving) return;
    if (!body || IsUnderFire() || threatTracker.ChooseThreat() || !body->IsIdle()) return;
    if (CAIOratorManager::Get()->For(this)->Busy(3.4028235e38f) || IsBusy()) return;
    if (team)
        for (const auto* a : team->actions)
            if (!(a->flags & CAIAction::kBackground)) return;
    // (CReplayManager +0x14b, a replay playing: never) the movement cursor out: only a standing soldier. Each machine
    // of an online game has its own cursor: there it is not read, so both draw the same idles below.
    if (!coop::Lockstep() && CMovementCursor::Get()->state != CMovementCursor::kStateOff && !IsStanding(*this))
        return;
    flags98 |= 0x40000000;
    const int p = body->GetIdlePosture();
    if (!(unsigned(p - 2) < 2u || p == 0 || p == 1 || p == 0x18 || p == 4)) return;
    if (!IsStanding(*this)) {
        if (r->GetRandFloat() < 0.5f) return;
        // 0x6cb240 and 0x6cb2c0, 64 bytes per entry. The kneeling draw
        // uses DIVU by three, not ZeroRandom::GetRand(3).
        static constexpr const char* prone[] = {"sld1_prn_scan", "sld1_prn_wipeFace"};
        static constexpr const char* kneeling[] = {"sld1_knl_rubNeck", "sld1_knl_rubNose", "sld1_knl_wipeShoulder"};
        const uint32_t draw = r->GetRand();
        if (human) human->QueueCustomAnim(IsProne() ? prone[draw & 1] : kneeling[draw % 3], p, p, true, true);
    } else {
        SetStopPosture(2, false, true);
    }
    if (stress == 0 && (!team || std::none_of(team->soldiers.begin(), team->soldiers.end(),
                                             [](const auto* s) { return s->IsUnderFire(); })))
        CAIVOManager::Get()->Send({0x27c50a9du, nullptr, this, nullptr, {}});  // Conv_Idle
    if (team) team->boredTimer = t->boredTime * 0.5f + r->GetRandCentered() * t->boredTime * 0.25f;
}

// ---- CAITeam::Idle 0x2519d0

void CAITeam::Idle(float dt) {
    const std::vector<CAISoldier*> list = soldiers;  // (the next soldier is taken before each Idle)
    for (CAISoldier* s : list) s->Idle(dt);
    for (auto* s : list)
        if (s->buddy && s == s->buddy->leader) s->buddy->threatPool.Update(*s->buddy);
    threatPool.Update(*this);
    CAIManager::Get()->UseQueuedFireAction(*this);
    if (0.0f < boredTimer) boredTimer -= dt;
    radioDistant = false;
    if (coop::Lockstep()) {
        // The viewed team is this machine's own, and the radio path draws the shared random streams differently
        // from the positional one (a second sample pick after the lead-in): both machines of an online game take
        // a fire team as distant when it is 30 m from every other fire team instead.
        if (side != 0 || GetSoldierCount(false) <= 1) return;
        bool others = false, near = false;
        for (int ui = 1; ui <= 3; ++ui) {
            const CAITeam* other = CAIManager::Get()->GetTeamFromUI(ui);
            if (!other || other == this || other->GetSoldierCount(false) <= 0) continue;
            others = true;
            const Vec3 offset = GetCentroid() - other->GetCentroid();
            if (!(offset.x * offset.x + offset.z * offset.z > 30.0f * 30.0f)) near = true;
        }
        radioDistant = others && !near;
        return;
    }
    const auto* viewed = CHUDCmd::Get()->viewed;
    const CAITeam* current = viewed ? viewed->team : nullptr;
    if (side == 0 && GetSoldierCount(false) > 1 && current && current != this && current->GetSoldierCount(false) > 0) {
        const Vec3 offset = GetCentroid() - current->GetCentroid();
        radioDistant = offset.x * offset.x + offset.z * offset.z > 30.0f * 30.0f;
    }
}

scene::Vec3 CAITeam::GetCentroid() const {
    Vec3 center;
    if (soldiers.empty()) return center;
    for (const CAISoldier* soldier : soldiers)
        center = center + soldier->GetFeetPos();
    return center * (1.0f / float(soldiers.size()));
}

}  // namespace fsw::game
