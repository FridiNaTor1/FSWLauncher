#include "dev_switch.h"
#include "platform/frame_profile.h"
// The humans' animation runtime (C:/FSW/FSW/Objects/Soldiers/CHuman.cpp, CSoldier.cpp; SLES_531.14): the animation
// queue (CHuman::CAnim nodes), the root motion, and CSoldier's state machine (SkipIdles / ProcessIdle /
// CreateTransition) and bone pose (Tick). The arithmetic follows the original's order (the quaternion products are
// ZeroQuaternion's inlined operator*, Hamilton's product; MMI's trigonometry and VU0 sine / cosine).
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "managers/cheat_code_manager.h"
#include "game/dev_protection.h"
#include "game/ai.h"
#include "game/pc_options.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_gps.h"
#include "game/objects.h"
#include "game/idle_turn.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "game/ai_voice.h"
#include "game/scene_manager.h"
#include "game/weapon.h"
#include "sound/sound_engine.h"
#include "effects/effects_manager.h"
#include "effects/particles.h"
#include "managers/random_manager.h"
#include "interface/crc.h"
#include "zero/zero_time.h"
#include <string>
#include "main/settings.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "mmi/trig.h"
#include "script/script.h"

namespace fsw::game {

namespace {
constexpr uint32_t kHumanHiddenFlag = 2;  // ZeroObject +0x1c bit 1 (bit 33 of +0x18): the hidden bit
}

namespace {

using scene::BonePose;
using scene::Quat;
using scene::Vec3;

const ZeroCamera* gVideoCamera = nullptr;
unsigned gMissionIndex = 0xffffffffu;

constexpr float kPi = 3.1415927f;
constexpr float kHalfPi = 1.5707964f;
constexpr float kQuarterPi = 0.7853982f;
// gp constants: the default transition blend (0x70db48), the far distance (0x70db4c)
constexpr float kDefaultBlend = 2.0f;
constexpr float kFarDistance = 5.0f;
// the grab bones Tick leaves out of the aim tweak (the bone objects' names)
constexpr uint32_t kRightGrabBone = 0xd075d8fbu;  // "Right_Grab_Bone"
constexpr uint32_t kLeftGrabBone = 0x620cd494u;   // "Left_Grab_Bone"
// the weapons whose left hand target sits lower (CWeapon +0x168, Tick)
constexpr uint32_t kWeaponLowGrip1 = 0x2b2b4a49u, kWeaponLowGrip2 = 0x8dea7abau;

Quat Mul(const Quat& a, const Quat& b) {  // operator*(ZeroQuaternion, ZeroQuaternion) 0x489300
    Quat r;
    r.x = (a.w * b.x + a.x * b.w + a.y * b.z) - a.z * b.y;
    r.y = (a.w * b.y + a.y * b.w + a.z * b.x) - a.x * b.z;
    r.z = (a.w * b.z + a.z * b.w + a.x * b.y) - a.y * b.x;
    r.w = ((a.w * b.w - a.x * b.x) - a.y * b.y) - a.z * b.z;
    return r;
}
Quat Conj(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
    const float s = 1.0f - t;
    return {a.x * s + b.x * t, a.y * s + b.y * t, a.z * s + b.z * t};
}
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
float Clamp1(float v) {
    float r = v;
    if (v < -1.0f) r = -1.0f;
    if (1.0f < r) r = 1.0f;
    return r;
}
float Sin(float a) {
    float s, c;
    MMI::Vu0SinCos(a, &s, &c);
    return s;
}
float Cos(float a) {
    float s, c;
    MMI::Vu0SinCos(a, &s, &c);
    return c;
}
// FUN_00112368: acos clamped to [0, pi]
float SafeAcos(float x) {
    if (!(-1.0f < x)) return kPi;
    if (!(x < 1.0f)) return 0.0f;
    return MMI::TrigAcos(x);
}
// FUN_001123c8 / 001123f8 / 00112428: the tweak's speed limit
float TweakLimit(float d) {
    const float v = std::fabs(d) * 1.8f + 0.1f;
    return v + v;
}

// the pose of an animation's track (one bone) at fraction t, blended with anim2 by `blend` when above 0
void Sample(const HumanAnim& n, int bone, float t, Vec3* p, Quat* q) {
    const scene::AnimTrack& a = n.anim.anim->tracks[size_t(bone)];
    *p = scene::TrackPosition(a, t);
    *q = scene::TrackRotation(a, t);
    if (0.0f < n.blend) {
        const scene::AnimTrack& b = n.anim2.anim->tracks[size_t(bone)];
        const Vec3 p2 = scene::TrackPosition(b, t);
        const Quat q2 = scene::TrackRotation(b, t);
        *p = Lerp(*p, p2, n.blend);
        *q = scene::Interpolate(*q, q2, n.blend);
    }
}

// pose = pose - ref + layer (positions), pose * conj(ref) * layer (rotations): an additive layer
void AddLayer(Vec3* p, Quat* q, const Vec3& refP, const Quat& refQ, const Vec3& lp, const Quat& lq) {
    *p = (*p - refP) + lp;
    *q = Mul(Mul(*q, Conj(refQ)), lq);
}

}  // namespace

void SetVideoCamera(const ZeroCamera* cam) { gVideoCamera = cam; }
const ZeroCamera* GetVideoCamera() { return gVideoCamera; }
void SetMissionIndex(unsigned index) { gMissionIndex = index; }

// ---- CHuman

// 0x1065e0 (the parts of the state the animation uses; the LOD, ragdoll and inventory fields with their tasks)
void CHuman::Init() {
    queue.clear();
    curAngle = 0;
    curPos = {0, 0, 0};
    lastPos = {0, 0, 0};
    const size_t n = set ? set->bones.size() : 0;
    oldPose.assign(n, BonePose{{0, 0, 0}, {0, 0, 0, 1}});
    stopIdleReq = IDLE_NONE;
    idleReq = IDLE_STD;
    requestedDir = 0;
    hasRequestedDir = false;
    moveReq = MOVE_WLK;
    stopping = false;
    bodyState = 0;
    lodPos = {0, 1, 0};
    lastSpeed = 0;
    tweakSpeed = 1;
    timeScale = 1;
    customIdle = nullptr;
    alpha = 1;
    for (int& n : bodyLods) n = -1;
    for (int& n : shadowLods) n = -1;
    for (int& n : headLods) n = -1;
    for (int& n : headShadowLods) n = -1;
    for (int& n : gunLods) n = -1;
    helmet = -1;
    hasBodyLods = hasShadowLods = hasHeadLods = hasHeadShadowLods = hasHelmet = hasGunLods = false;
    lod = gunLod = 0;
}

void CHuman::ClearQueue() { queue.clear(); }

void CHuman::ClearTail() {
    if (queue.size() > 1) queue.erase(std::next(queue.begin()), queue.end());
}

void CHuman::QueueAnim(int mode, int idle, float inBlend, float outBlend, AnimRef anim, AnimRef anim2, float blend,
                       float turnScale, float moveScale) {
    if ((anim.flags & 1) && inBlend < 2.0f) inBlend = 2.0f;
    if ((anim.flags & 2) && outBlend < 2.0f) outBlend = 2.0f;
    HumanAnim n;
    n.time = 0;
    n.mode = mode;
    n.idle = idle;
    n.inBlend = inBlend;
    n.outBlend = outBlend;
    n.turnScale = turnScale;
    n.moveScale = moveScale;
    n.anim = {anim.anim, 0};
    n.anim2 = {anim2.anim, 0};
    n.blend = blend;
    n.trigger = -1;
    n.turnLeft = 0;
    n.duration = anim.anim ? anim.anim->duration : 0.0f;
    if (0.0f < blend) n.duration = n.duration * (1.0f - blend) + (anim2.anim ? anim2.anim->duration : 0.0f) * blend;
    if (n.duration * 4.0f < n.inBlend) n.inBlend = n.duration * 4.0f;
    if (n.duration * 4.0f < n.outBlend) n.outBlend = n.duration * 4.0f;
    n.lf = 0;
    n.startAngle = 0;
    n.moveAngle = 0;
    n.transLeft = {0, 0, 0};
    queue.push_back(n);
}

bool CHuman::CheckNextAnim(int mode, int idle, float inBlend, float outBlend, AnimRef anim, AnimRef anim2) const {
    if (queue.size() < 2) return false;
    const HumanAnim& n = *std::next(queue.begin());
    if (n.mode != mode || n.idle != idle || n.inBlend != inBlend || n.outBlend != outBlend) return false;
    return n.anim == anim && n.anim2 == anim2;
}

bool CHuman::IsQueuedTrigger(int trigger) const {
    for (const HumanAnim& n : queue)
        if (n.mode == HumanAnim::TRIGGER && n.trigger == trigger) return true;
    return false;
}

void CHuman::RemoveAnim() {
    if (!queue.empty()) queue.pop_front();
}

void CHuman::Turn(float a) {
    curAngle = SubtractAngles(curAngle + a, 0.0f);
    HumanAnim& h = queue.front();
    h.startAngle = SubtractAngles(h.startAngle + a, 0.0f);
    h.moveAngle = SubtractAngles(h.moveAngle + a, 0.0f);
}

bool CHuman::IsPlayingTrigger() const {
    if (queue.empty()) return false;
    const int m = queue.front().mode;
    return m == HumanAnim::TRIGGER || m == HumanAnim::CUSTOM || m == HumanAnim::CUSTOM_IDLE;
}

scene::Vec3 CHuman::PeekHeadPos() const {
    // (the port: while the ragdoll drives the bones, the synced head, CaptureRagdollState)
    if (RagdollDrivesBones() && ragdollSeen == ragdoll.Activation()) return ragdollHead;
    if (!RagdollActive() && IsIdle() && headCacheIdle == queue.front().idle) return headCache;
    return world && effectors[0] >= 0 ? world->World(effectors[0]).Translation() : curPos;
}

scene::Vec3 CHuman::GetHeadPos() {
    const auto pos = PeekHeadPos();
    if (!RagdollActive() && IsIdle()) {
        headCache = pos;
        headCacheIdle = queue.front().idle;
    } else {
        headCacheIdle = -1;
    }
    return pos;
}

bool CHuman::IsMoving() const {
    if (queue.empty()) return false;
    const int m = queue.front().mode;
    return m == HumanAnim::MOVE || m == HumanAnim::START || m == HumanAnim::STOP || m == HumanAnim::ADJUST;
}

void CHuman::ApplyAnimation(float time) {
    HumanAnim& h = queue.front();
    if (h.time == 0.0f) {
        if (0.0f < h.inBlend) {
            EvaluateVisualPose();
            oldPose = pose;
            oldVisualPose = visualPose;
        }
        if (h.mode == HumanAnim::START) {
            queue.back().moveAngle = curAngle + h.startAngle * h.turnScale;
            h.startAngle = curAngle - h.startAngle * (1.0f - h.turnScale);
        } else if (h.mode == HumanAnim::ADJUST) {
            h.startAngle = h.startAngle + curAngle;
            h.moveAngle = h.moveAngle + h.startAngle;
        } else {
            h.startAngle = curAngle;
            h.moveAngle = curAngle;
        }
        const scene::AnimTrack& r = h.anim.anim->tracks[0];
        h.transLeft = scene::TrackPosition(r, 1.0f) - scene::TrackPosition(r, 0.0f);
        if (0.0f < h.blend) {
            const scene::AnimTrack& r2 = h.anim2.anim->tracks[0];
            const Vec3 d = scene::TrackPosition(r2, 1.0f) - scene::TrackPosition(r2, 0.0f);
            const float s = 1.0f - h.blend;
            h.transLeft = {h.transLeft.x * s + d.x * h.blend, h.transLeft.y * s + d.y * h.blend,
                           h.transLeft.z * s + d.z * h.blend};
        }
    }
    // the events from the old time (inclusive) to the new (exclusive)
    {
        const float from = h.time / h.duration, to = time / h.duration;
        for (const scene::AnimEvent& e : h.anim.anim->events)
            if (from <= e.time && e.time < to) HandleEvent(e.id, e.arg);
    }
    // (the seat event of a vehicle clip resets the queue: the head is read again)
    if (queue.empty()) return;
    HumanAnim& n = queue.front();
    Vec3 p0, p1;
    Quat r0, r1;
    Sample(n, 0, n.time / n.duration, &p0, &r0);
    const float dt = time - n.time;
    n.time = time;
    Sample(n, 0, n.time / n.duration, &p1, &r1);
    // the root's turn: the heading of the z axis under r1 * conj(r0)
    const Quat d = Mul(r1, Conj(r0));
    const Quat k = Mul(Mul(d, Quat{0, 0, 1, 0}), Conj(d));
    const float yaw = Zero_atan2(k.x, k.z);
    n.turnLeft = n.turnLeft - yaw;
    curAngle = SubtractAngles(curAngle + yaw * n.turnScale, 0.0f);
    const float dx = p1.x - p0.x, dz = p1.z - p0.z;
    lastSpeed = 0.0001f < dt ? std::sqrt(dx * dx + dz * dz) / dt : 0.0f;
    const float s = Sin(n.startAngle), c = Cos(n.startAngle);
    const float wx = dx * c + dz * s, wz = -dx * s + dz * c;
    const float ms = n.moveScale;
    SetCurrPosition({curPos.x + wx * ms, curPos.y + ms * 0.0f, curPos.z + wz * ms});
    HumanAnim& t = queue.front();
    t.transLeft = {t.transLeft.x - dx, t.transLeft.y - 0.0f, t.transLeft.z - dz};
}

// 0x107b38: CHuman's events. The vehicle clips' events (keyed by the playing clip's CRC) swing the vehicle's doors
// and swap the soldier with the seated dummy; every event is also kept for the systems that are not ported yet
// (sounds, weapon parts, grenades).
void CHuman::HandleEvent(uint32_t id, uint32_t arg) {
    events.push_back({0.0f, id, arg});
    // an animation's sound ("Animation::<arg>", e.g. anm_gear_long, anm_humvee_door_open) on the human's own source
    // (GetSoundSource, vtable 0x26c), not in the first second of the mission clock
    if (id == 0xdcc321d2u) {
        auto* sound = CSoundEngine::Get();
        const char* name = InvertCRC(arg);
        if (ZeroTime::GetTime() < 1.0f || !sound->IsSetUp() || !name) return;
        const std::string cue = std::string("Animation::") + name;
        sound->PlayOn(GetSoundSource(), CalcLowerCRC(cue.c_str()));
        return;
    }
    // the feet's steps (the toe effectors' world positions) and the cog's (whose world matrix is handed over at its
    // start, the x axis row rather than the translation: as in 0x107b38) to OnStepEvent (vtable 0x284)
    if (id == 0x292e6570u || id == 0x59b11e0au || id == 0x066b694eu) {
        const int at = id == 0x292e6570u ? rtToesNode : id == 0x59b11e0au ? lfToesNode : cogNode;
        if (!world || at < 0) return;
        const auto& m = world->World(at);
        OnStepEvent(id == 0x066b694eu ? Vec3{m.m[0][0], m.m[0][1], m.m[0][2]} : m.Translation(), arg);
        return;
    }
    if (queue.empty() || !queue.front().anim.anim) return;
    const uint32_t clip = queue.front().anim.anim->nameCrc;
    constexpr uint32_t kEnterRF = 0x6ac2a4a5u, kExitRF = 0xb7f8cebbu;    // sld1_enter/exit_soldier_RF
    constexpr uint32_t kEnterRB = 0x79c6d279u, kExitRB = 0xa4fcb867u;    // .._RB
    constexpr uint32_t kEnterLB = 0x0609b59eu, kExitLB = 0xdb33df80u;    // .._LB
    constexpr uint32_t kEnterLB2 = 0x7f74c507u, kExitLB2 = 0x6548163du;  // .._LB2
    constexpr uint32_t kGuard01 = 0x5a696dceu, kGuard02 = 0xb68b0890u;  // body_guard01/02_get_in
    constexpr uint32_t kBackDoor = 0xe9d55621u;
    constexpr const char* kFront = "humvee_detailed_FL_door_sel2";
    constexpr const char* kRear = "humvee_detailed_RL_door_sel2";
    constexpr const char* kRear3 = "humvee_detailed_RL_door_sel3";
    constexpr const char* kRB = "RB_Door_Locator";
    const Vec3 up{0, 1, 0};
    switch (id) {
    case 0x67e14fe4u:  // in the seat: CSoldier::ResetIdle (vtable 0x254), the dummy shown, the script off, hidden
        SetIdlePosture(IDLE_STD);
        if (auto* soldier = dynamic_cast<CSoldier*>(this)) {
            soldier->StopMoving();
            ClearQueue();
            soldier->CreateTransition(idleReq, idleReq, 0, 0, 0, 0);
        }
        SetDummyVisible(true, clip);
        script::SetHumanActive(aiSoldier, false);
        if (world && node >= 0) world->NodeAt(node).flags |= kHumanHiddenFlag;
        return;
    case 0xb580183bu:  // out of the seat: the script on, the dummy hidden, shown
        script::SetHumanActive(aiSoldier, true);
        SetDummyVisible(false, clip);
        if (world && node >= 0) world->NodeAt(node).flags &= ~kHumanHiddenFlag;
        return;
    case 0x7aae6c6fu:  // the door opens (OpenDoor, 1.57 rad)
        switch (clip) {
        case kEnterRF: SwingDoor(kFront, up, 1.57f, 2.25f); return;
        case kExitRF: SwingDoor(kFront, up, 1.57f, 4.5f); return;
        case kEnterRB: SwingDoor(kRear, up, 1.57f, 3.75f); return;
        case kExitRB: SwingDoor(kRear, up, 1.57f, 4.5f); return;
        case kEnterLB: SwingDoor(kRear3, up, 1.57f, -7.5f); return;
        case kExitLB: SwingDoor(kRear3, up, 1.57f, -3.75f); return;
        case 0x9016f421u: case kGuard01: case 0xd5d9e915u: SwingDoor(kRB, up, 1.57f, 4.5f); return;
        case kBackDoor: SwingDoor("door_back", {0, 0, 1}, 3.0f, 4.5f); return;
        default: return;
        }
    case 0x788331adu:  // the door closes (CloseDoor, 1.57 rad)
        switch (clip) {
        case kExitLB2: SwingDoor(kRear3, up, 1.57f, 6.428571f); return;
        case kEnterLB2: SwingDoor(kRear3, up, 1.57f, 9.0f); return;
        case kEnterRB: SwingDoor(kRear, up, 1.57f, -4.5f); return;
        case kExitRB: SwingDoor(kRear, up, 1.57f, -7.5f); return;
        case kEnterRF: SwingDoor(kFront, up, 1.57f, -5.625f); return;
        case kExitRF: SwingDoor(kFront, up, 1.57f, -9.0f); return;
        case 0x82d6173cu: case 0xd5d9e915u: case kGuard02: SwingDoor(kRB, up, 1.57f, -4.5f); return;
        case kBackDoor: SwingDoor("door_back", {0, 0, 1}, 3.0f, -3.4615386f); return;
        default: return;
        }
    default: return;
    }
}

void CHuman::SwingDoor(const char* door, const Vec3& axis, float angle, float speed) {
    if (auto* prop = CPropManager::Get()->FindGenericProp(vehicle)) prop->AddDoorSwing(axis, speed, angle, CalcStrCRC(door));
}

void CHuman::SetDummyVisible(bool visible, uint32_t crc) {
    auto* prop = CPropManager::Get()->FindGenericProp(vehicle);
    if (!prop || !prop->world || prop->node < 0) return;
    const char* dummy = nullptr;
    switch (crc) {
    case 0x4ea3c1f7u:  // RF_ENTER
    case 0x6ac2a4a5u:  // sld1_enter_soldier_RF
    case 0xb7f8cebbu:  // sld1_exit_soldier_RF
        dummy = "dummy2";
        break;
    case 0x773f7c04u:  // RB_ENTER
    case 0x79c6d279u:  // sld1_enter_soldier_RB
    case 0xa4fcb867u:  // sld1_exit_soldier_RB
        dummy = "dummy3";
        break;
    case 0xd36ed1fau:  // LB_ENTER
    case 0x7f74c507u:  // sld1_enter_soldier_LB2
    case 0xdb33df80u:  // sld1_exit_soldier_LB
        dummy = "dummy4";
        break;
    default:  // LB2_ENTER, sld1_enter_soldier_LB, sld1_exit_soldier_LB2 and the rest: no dummy
        return;
    }
    const int n = prop->world->Find(prop->node, CalcStrCRC(dummy));
    if (n < 0) return;
    auto& flags = prop->world->NodeAt(n).flags;
    flags = visible ? flags & ~kHumanHiddenFlag : flags | kHumanHiddenFlag;
}

void CHuman::SetCurrPosition(const Vec3& p) {
    lastPos = curPos;
    curPos = p;
    const float s = Sin(curAngle), c = Cos(curAngle);
    scene::Mat4 m;
    m.m[0][0] = c, m.m[0][1] = 0, m.m[0][2] = -s, m.m[0][3] = 0;
    m.m[1][0] = 0, m.m[1][1] = 1, m.m[1][2] = 0, m.m[1][3] = 0;
    m.m[2][0] = s, m.m[2][1] = 0, m.m[2][2] = c, m.m[2][3] = 0;
    m.m[3][0] = curPos.x, m.m[3][1] = curPos.y, m.m[3][2] = curPos.z, m.m[3][3] = 1;
    if (world && node >= 0) world->SetLocal(node, m);
    if (queue.empty() || !queue.front().anim) {
        lodPos = {curPos.x + 0.0f, curPos.y + 1.0f, curPos.z + 0.0f};
        return;
    }
    const HumanAnim& h = queue.front();
    const float t = h.time / h.duration;
    const scene::AnimTrack& cog = h.anim.anim->tracks[1];
    const Vec3 a = scene::TrackPosition(cog, 0.0f), b = scene::TrackPosition(cog, 1.0f);
    const float u = 1.0f - t;
    const float x = a.x * u + b.x * t, y = a.y * u + b.y * t, z = a.z * u + b.z * t;
    lodPos.x = x * c + y * 0.0f + z * s + curPos.x;
    lodPos.y = x * 0.0f + y * 1.0f + z * 0.0f + curPos.y;
    lodPos.z = x * -s + y * 0.0f + z * c + curPos.z;
}

void CHuman::SetOrientation(const Vec3& dir) {
    hasRequestedDir = true;
    requestedDir = Zero_atan2(dir.x, dir.z);
}

void CHuman::SetOrientation(float a) {
    requestedDir = a;
    hasRequestedDir = true;
}

void CHuman::SetIdlePosture(int idle) {
    if (idle == IDLE_NONE) return;
    if (stopIdleReq == IDLE_NONE) {
        if (idle != idleReq) idleReq = idle;
    } else if (stopIdleReq != idle) {
        stopIdleReq = idle;
    }
}

// ---- CSoldier

void CSoldier::Init() {
    coverFire = false;
    bodyReleased = false;  // +0x650
    tables = set ? GetSoldierTables(*set) : nullptr;
    bClearTweaks = true;
    stopIdleReq = IDLE_NONE;
    hTweak = vTweak = hSpeed = vSpeed = 0;
    bHead = false;
    bTurnTweak = false;
    bTargetHead = false;
    shootAnim = nullptr, shootTime = 0;
    if (weapons[0]) weapons[0]->StopFireSound(false);
    worldBurst = {};
    hitAnim = nullptr, hitTime = 0;
    stopping = false;
    ClearQueue();
    if (tables) QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, tables->transitions[0][0][0], {}, 0, 1, 1);
    moveBlend = 0;
    targetDir = {0, 0, 0};
    transitionBlend = 0;
    idleReq = IDLE_STD;
    // The carried body, grenade, and damage state are initialized separately.
}

// 0x118940: an aim pose has to be past its fade-in and outside its fade-out.
bool CSoldier::IsSighted() const {
    if (queue.empty()) return false;
    const HumanAnim& n = queue.front();
    if (n.mode == HumanAnim::CUSTOM || n.mode == HumanAnim::CUSTOM_IDLE) return coverFire;
    if (n.mode == HumanAnim::MOVE) return unsigned(moveReq - MOVE_RSH60) < 8u || moveReq == MOVE_RSH_SLOW;
    if ((n.mode != HumanAnim::IDLE && n.mode != HumanAnim::TURN) || n.idle != idleReq) return false;
    if ((n.inBlend != 0.0f && n.time < 0.25f) || (n.outBlend != 0.0f && n.time > n.duration - 0.25f)) return false;
    return n.idle == IDLE_STD_SIGHT_RPG || n.idle == IDLE_KNL_SIGHT_RPG ||
           (tables && unsigned(n.idle) < IDLE_COUNT && tables->shoot[n.idle]);
}

void CSoldier::PlayDamage() {
    if (!tables || queue.empty() || bodyState == 6) return;
    const HumanAnim& head = queue.front();
    if (head.mode == HumanAnim::START || head.mode == HumanAnim::MOVE || head.mode == HumanAnim::STOP) {
        if (unsigned(moveReq) < std::size(tables->moveHitAnims)) {
            hitAnim = tables->moveHitAnims[moveReq].anim;
            hitTime = 0.0f;
        }
        return;
    }
    const int idle = head.idle;
    if (unsigned(idle) >= IDLE_COUNT || !tables->idleHitAnims[idle]) return;
    ClearQueue();
    QueueAnim(HumanAnim::TRANSITION, idle, 1.0f, 1.0f, tables->idleHitAnims[idle], {}, 0.0f, 1.0f, 1.0f);
    CreateTransition(idle, idle, 0, 0, 0.0f, 0.0f);
}

void CSoldier::ApplyDamageState(int damageState, bool scripted) {
    if ((!scripted && (invincible || ProtectedByDeveloper(aiSoldier))) || damageState == bodyState) return;
    if (damageState == 4 || damageState == 6) {
        SoldierUnEqipCrewServe();
        ReleaseRadio();
    }
    // SetDamageState 0x119568 uses the tagged transition only in lessons.
    if ((damageState == 4 || damageState == 6) && CSettings::Get()->missionIndex < 0) {
        if (weapons[0]) weapons[0]->StopFireSound();
        worldBurst = {};
        Down();
        bodyState = damageState;
        return;
    }
    if (!tables || queue.empty()) return;
    if (damageState < 4) {
        bodyState = damageState;
        if (!IsMoving() && unsigned(idleReq) < IDLE_COUNT) CreateTransition(idleReq, idleReq, 0, 0, 0.0f, 1.0f);
        return;
    }
    const int from = queue.front().idle;
    // A moving clip can carry IDLE_NONE. Only the stationary branch
    // indexes the transition table with the current idle.
    const bool inMotion = IsMoving();
    if (!inMotion && unsigned(from) >= IDLE_COUNT) return;
    if (!tables->transitions[IDLE_STD_TAGGED][IDLE_STD_TAGGED][0]) return;
    if (weapons[0]) weapons[0]->StopFireSound();
    worldBurst = {};
    if (inMotion) {
        SetIdlePosture(IDLE_STD_TAGGED);
        StopMoving();
    } else {
        ClearQueue();
        CreateTransition(from, IDLE_STD_TAGGED, 0, 0, 0.0f, 0.0f);
    }
    bodyState = damageState;
}

// 0x11f910. All four clips start at the kneeling sighted idle.
// The transition consumes the blend when the actor starts elsewhere.
bool CSoldier::CornerFire(int slot) {
    if (bodyState >= 4 || IsMoving() || !tables || queue.empty() || unsigned(slot) >= 4) return false;
    const int from = queue.back().idle;
    const int to = tables->cornerFireIdle[slot];
    const auto clip = tables->cornerFire[slot];
    if (!clip || unsigned(from) >= IDLE_COUNT || unsigned(to) >= IDLE_COUNT) return false;
    if (from != IDLE_KNL_SIGHT) CreateTransition(from, IDLE_KNL_SIGHT, 0, 0, 0, 1);
    QueueAnim(HumanAnim::CUSTOM, to, from == IDLE_KNL_SIGHT ? 1.0f : 0.0f, 0, clip, {}, 0, 1, 1);
    CreateTransition(to, to, 0, 0, 0, 0);
    return true;
}

// 0x11dd58, for clips in the character's own animation set.
// A clip the soldier set does not hold, from the cinematics' animation lists (the scene that needs it, such as
// E_CASEVAC_AmmoOnly for sld1_casevac_restock, brings it in).
static const scene::Animation* CinematicClip(uint32_t name) {
    for (bool common : {true, false})
        for (const auto& entry : CCinematicManager::Get()->Table(common).entries)
            for (const auto& anim : entry.animations)
                if (anim.nameCrc == name) return &anim;
    return nullptr;
}

bool CSoldier::QueueCustomAnim(const char* name, int from, int to, bool blendIn, bool blendOut, float* duration) {
    if (!set || !tables || queue.empty() || IsMoving()) return false;
    const int index = set->Find(CalcStrCRC(name));
    const scene::Animation* clip = index >= 0 ? &set->anims[size_t(index)] : CinematicClip(CalcStrCRC(name));
    if (!clip) return false;
    if (duration) *duration = clip->duration;  // (the CAnimation's +0xc)
    if (from != IDLE_NONE) {
        if (unsigned(queue.back().idle) >= IDLE_COUNT || unsigned(from) >= IDLE_COUNT) return false;
        CreateTransition(queue.back().idle, from, 0, 0, 0, 0);
    }
    QueueAnim(HumanAnim::CUSTOM, from, blendIn ? 1.0f : 0.0f, blendOut ? 1.0f : 0.0f,
              {clip, 0}, {}, 0, 1, 1);
    if (unsigned(to) < IDLE_COUNT) CreateTransition(to, to, 0, 0, 0, 0);
    return true;
}

// 0x11cb70: schedule the burst from the live weapon rate, then discharge the first round immediately.
bool CSoldier::FireGun(float pause, const Vec3& aim, int burst, int firing, CAISoldier* target, bool blind,
                       const CVehicle* vehicleTarget) {
    static const bool devRounds = fsw::DevSwitch("FSW_DEV_ROUNDS") != nullptr;  // dev only: each call (firehook.py's G)
    if (devRounds && aiSoldier)
        MMI::BootLog("fire: v=%u shooter %08x burst %d firing %d target %08x blind %d bullet %d", unsigned(MMI::BOLTVBlankCount),
                     aiSoldier->name, burst, firing,
                     target ? target->name : vehicleTarget ? vehicleTarget->actorName : 0u, int(blind),
                     weapons[0] ? weapons[0]->bulletType : -1);
    this->firing = firing;
    if (firing == 1) {
        const auto* secondary = weapons[1];
        if (!secondary || secondary->ammoKind != 4 || secondary->OutOfAmmo()) return false;
        // Keep the target with its trigger so clearing the queue cancels the release.
        if (!TriggerAnimation(8, &aim)) return false;
        // PointFireAction 0x2641d8 stores the wanted point separately
        // from the direction set by FireGun, before the release animation.
        // TriggerAnimation queues the trigger and then the posture's own transition: the velocity belongs
        // to the entry that carries the target (the release event reads it there).
        if (world && secondary->muzzle >= 0)
            for (auto it = queue.rbegin(); it != queue.rend(); ++it)
                if (it->secondaryTarget) {
                    it->secondaryVelocity = scene::Normalize(aim - world->World(secondary->muzzle).Translation()) * 5;
                    break;
                }
        return true;
    }
    if (firing != 0) return false;
    CWeapon* weapon = weapons[0];
    if (!weapon) return false;
    if (weapon->ammoKind == 6) {
        // the RPG: SetTarget(5 x the unit vector from the head to the aim); an empty clip reloads (no shot this
        // time), else the fire trigger (8), whose release event (TossGrenade) launches the loaded round
        if (weapon->OutOfAmmo()) return false;
        weapon->target = scene::Normalize(aim - GetHeadPos()) * 5.0f;
        if (weapon->clip == 0) {
            bool low = false;
            if (!ReloadWeapon(weapon, &low)) weapon->clipEmpty = true;
            else if (low) weapon->lowAmmo = true;
            return false;
        }
        return TriggerAnimation(8);
    }
    if (!weapon->IsSAW() && (weapon->typeCrc == 0x124b3899u || weapon->typeCrc == 0xcc84ca49u)) {
        ZeroRandom* r = CRandomManager::Get()->GetProjectileRand();
        burst = int(r->GetRand(0x10)) + 6;
        pause = r->GetRandFloat() * 0.15f + 0.1f;
    }
    return FireWorldBurst(aim, burst, pause, aimVariance, false, target, blind, vehicleTarget);
}

bool CSoldier::FireWorldBurst(const Vec3& aim, int rounds, float pause, float variance, bool throughSmoke,
                              CAISoldier* target, bool blind, const CVehicle* vehicleTarget) {
    CWeapon* weapon = weapons[0];
    if (!physicsActive || bodyState >= 4 || !world || !weapon || weapon->node < 0 || weapon->muzzle < 0 ||
        (weapon->ammoKind != 0 && weapon->ammoKind != 5) || weapon->OutOfAmmo() || rounds < 1 || !IsSighted())
        return false;
    const scene::Mat4& gun = world->World(weapon->node);
    if (!coverFire && scene::Dot(scene::Normalize(aim - gun.Translation()), gun.Row(0)) < 0.8f) return false;
    if (weapon->IsSAW()) {
        rounds = 12;
    } else if (weapon->fireMode == 3) {
        switch (weapon->typeCrc) {
        case 0x44ee7983u:
        case 0x2b2b4a49u:
        case 0xe4e3865eu:
        case 0x8dea7abau: rounds = 15; break;
        case 0x215dff0fu: rounds = 20; break;
        }
    }
    if (weapon->typeCrc == 0x69f06a2cu || weapon->typeCrc == 0xbdf93bb2u || weapon->typeCrc == 0xc6cf8dc3u)
        rounds = 1;

    worldBurst.aim = aim;
    worldBurst.target = target;
    worldBurst.vehicle = target ? nullptr : vehicleTarget;
    worldBurst.variance = std::clamp(variance, 0.0f, 100.0f);
    worldBurst.throughSmoke = throughSmoke;
    // An explicit request during the cooldown discharges a round with the new aim without starting a new burst.
    if (coverFire) rounds = 1000;  // CSoldier::FireGun 0x11cb70
    const bool newBurst = worldBurst.roundCooldown <= 0 && worldBurst.burstCooldown <= 0 && worldBurst.roundsLeft <= 0;
    if (newBurst) {
        worldBurst.roundsLeft = rounds;
        worldBurst.pause = pause;
        worldBurst.burstCooldown = float(rounds) * weapon->GetBulletRate() + pause;
    }
    FireWorldBullet(newBurst, !blind);
    return true;
}

void CSoldier::FireRoundAt(CAISoldier& target, const Vec3& aim) {
    CWeapon* weapon = weapons[0];
    if (!world || !weapon || weapon->muzzle < 0 || (weapon->ammoKind != 0 && weapon->ammoKind != 5)) return;
    const Vec3 muzzle = world->World(weapon->muzzle).Translation();
    if (aiSoldier) weapon->TestBulletInAISpheres(muzzle, aim, target, aiSoldier, nullptr);
    weapon->UseCharacterRound(muzzle, aim, worldBurst.variance, worldBurst.throughSmoke, weapon->UsesTracers(), true,
                              target);
}

void CSoldier::FireWorldBullet(bool playEffects, bool resolveTarget) {
    CWeapon& weapon = *weapons[0];
    CAISoldier* target = worldBurst.target;
    const Vec3 muzzle = world->World(weapon.muzzle).Translation();
    if (resolveTarget && aiSoldier && target)
        weapon.TestBulletInAISpheres(muzzle, worldBurst.aim, *target, aiSoldier, nullptr);
    const bool tracers = weapon.UsesTracers();
    if (resolveTarget && target) {
        weapon.UseCharacterRound(muzzle, worldBurst.aim, worldBurst.variance, worldBurst.throughSmoke, tracers,
                                playEffects, *target);
    } else if (const CVehicle* vehicle = worldBurst.vehicle; vehicle && !target) {
        // CWeapon::Use 0x1376b0 with the vehicle as the target actor (FireBulletFX's TakeHit(0) on every emission)
        weapon.UseVehicleTargetRound(muzzle, worldBurst.aim, worldBurst.variance, worldBurst.throughSmoke, tracers,
                                     playEffects, resolveTarget, *vehicle);
    } else if (playEffects) {
        // (FireBulletLogic 0x137e28 also runs for an explicit request without a target that is not blind)
        weapon.UseWorldRound(muzzle, worldBurst.aim, worldBurst.variance, worldBurst.throughSmoke, tracers, target,
                             resolveTarget);
    } else if (weapon.UseBulletAmmo(target) != CWeapon::RoundUse::empty && resolveTarget && !target) {
        weapon.ResolveUntargetedRound(worldBurst.throughSmoke);
    }
    worldBurst.roundCooldown = weapon.GetBulletRate();
    --worldBurst.roundsLeft;
    if (bodyState < 4 && tables && IsSighted()) {
        const HumanAnim& n = queue.front();
        shootAnim = n.mode == HumanAnim::MOVE ? tables->shootRsh.anim : tables->shoot[n.idle].anim;
        shootTime = 1.0f / 30.0f;
    }
}

void CSoldier::UpdateFiring(float dt) {
    if (worldBurst.roundCooldown > 0) worldBurst.roundCooldown -= dt;
    worldBurst.burstCooldown -= dt;
    CWeapon* weapon = weapons[0];
    if (weapon) {
        // StopSound follows the burst timer, even when no rounds remain or an explicit use extended the round timer.
        if (worldBurst.burstCooldown < worldBurst.pause - 0.15f) weapon->StopFireSound();
        else weapon->UpdateFireSound();
    }
    if (worldBurst.roundsLeft <= 0) return;
    if (!IsSighted() || !weapon || weapon->muzzle < 0) {
        if (weapon) weapon->StopFireSound();
        worldBurst = {};  // FireAbort (0x11c9e8)
    } else if (worldBurst.roundCooldown <= 0 && !weapon->OutOfAmmo()) {
        // The target still affects ammo use. Only the explicit request rolls for character damage.
        FireWorldBullet(true, false);
    }
}

void CSoldier::SetTweakDirection(int point, const Vec3& dir, float speed) {
    // (the debug filter 0x70db43 / 0x70db44: off)
    if (speed != 0.0f) tweakSpeed = speed;
    const float l = Len(dir);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    targetDir = {dir.x * inv, dir.y * inv, dir.z * inv};
    bTargetHead = point == 0;
    bTurnTweak = false;
    bClearTweaks = false;
}

void CSoldier::ClearTweakDirection() {
    if (!bTurnTweak) bClearTweaks = true;
}

// Where the weapon points: the body's angle and the aim tweak (a turned head stays level).
Vec3 CSoldier::GetCurTweakDirection() const {
    const float yaw = curAngle + hTweak * kQuarterPi;
    const float pitch = bHead ? 0.0f : vTweak * kQuarterPi;
    const float level = Cos(pitch);
    return {Sin(yaw) * level, Sin(pitch), Cos(yaw) * level};
}

bool CSoldier::IsTweakCleared() const {
    return bClearTweaks && std::fabs(hTweak) < 0.01f && std::fabs(vTweak) < 0.01f;
}

// 0x11d958. A stationary weapon's gunner turns the weapon's gunner orientation instead.
void CSoldier::SetOrientation(const Vec3& dir) {
    if (HasStationaryWeapon()) {
        if (weapons[0] && weapons[0]->stationary) static_cast<CStationaryWeapon*>(weapons[0])->SetGunnerOrientation(dir);
        return;
    }
    const float l = std::sqrt(dir.x * dir.x + dir.z * dir.z);
    const float inv = l == 0.0f ? 0.0f : 1.0f / l;
    CHuman::SetOrientation(Vec3{dir.x * inv, 0.0f, dir.z * inv});
}

// 0x489430: the weapon in hand is stationary, or the crew-serve type.
bool CSoldier::HasStationaryWeapon() const {
    return weapons[0] && (weapons[0]->stationary || weapons[0]->typeCrc == 0x124b3899u);
}

// 0x11f278. The displaced weapon is kept at +0x230 and leaves the gun joint (both smoke types stay).
bool CSoldier::EquipWeapon(CWeapon* weapon) {
    if (!weapon || !world) return false;
    if (CWeapon* current = weapons[0]) {
        // the holstered weapon swaps with the one in hand; another weapon only into an empty holster
        if (weapon != holstered && holstered) return false;
        holstered = current;
        if (weapon->typeCrc != 0xb9e462c8u && current->typeCrc != 0xb9e462c8u && current->node >= 0) {
            current->StopFireSound(false);
            world->Detach(current->node);
        }
    }
    weapon->restoreParent = weapon->node >= 0 ? world->NodeAt(weapon->node).parent : -1;
    mannedWeapon = weapon->stationary || weapon->typeCrc == 0x124b3899u;
    weapons[0] = weapon;
    weapon->ChangeOwner(*world, this);
    return true;
}

// 0x11f378. The weapon goes back to its old parent; slot 0 takes the displaced weapon again.
bool CSoldier::UnEquipWeapon(CWeapon* weapon) {
    int slot = -1;
    for (int i = 0; i < 3; ++i)
        if (weapon && weapons[i] == weapon) slot = i;
    if (slot < 0 || !world) return false;
    crewServe = nullptr;
    weapon->StopFireSound();
    if (weapon->node >= 0) {
        world->Detach(weapon->node);
        if (weapon->restoreParent >= 0) {
            world->Attach(weapon->node, weapon->restoreParent);
            weapon->restoreParent = -1;
        }
    }
    weapons[slot] = nullptr;
    weapon->ChangeOwner(*world, nullptr);
    mannedWeapon = false;
    if (slot == 0 && holstered) {
        CWeapon* back = holstered;
        holstered = nullptr;
        EquipWeapon(back);
    }
    return true;
}

void CSoldier::SoldierEqipCrewServe() {
    if (crewServe && weapons[0] != crewServe) EquipWeapon(crewServe);
}

void CSoldier::SoldierUnEqipCrewServe() {
    if (crewServe && weapons[0] == crewServe) UnEquipWeapon(crewServe);
}

// 0x11e820. The weapon object (+0x118) leaves its parent for the thorax; its "spine_null" then sits on the thorax
// (the weapon's local is its world over the spine object's world, both taken before the move).
void CSoldier::PutBackWeapon(CWeapon* weapon) {
    if (!weapon || !world || weapon->node < 0) return;
    const int spine = world->Find(weapon->node, CalcStrCRC("spine_null"));
    scene::Mat4 local{};
    if (spine >= 0) {
        scene::Mat4 inverse;
        if (scene::Inverse(world->World(spine), &inverse)) local = scene::Mul(world->World(weapon->node), inverse);
    }
    weapon->StopFireSound(false);
    world->Detach(weapon->node);
    const int thorax = world->Find(node, CalcStrCRC("sld1_ct_thorA"));
    if (thorax < 0) return;
    world->Attach(weapon->node, thorax);
    world->SetLocal(weapon->node, local);
}

// 0x11f1f8
void CSoldier::SetupRPG(CWeapon* rpg) {
    const auto isRPG = [](const CWeapon* w) { return w && w->typeCrc == 0xb9e462c8u; };
    if (isRPG(weapons[0]) || isRPG(holstered)) return;
    PutBackWeapon(rpg);
    holstered = rpg;
}

CSoldier::Gear CSoldier::SaveGear() const {
    Gear g;
    g.idle = idleReq == 38 ? 2 : idleReq;
    const CWeapon* slots[3] = {weapons[0], weapons[1], holstered};
    // an RPG posture with another weapon in hand: the RPG swap is under way, saved as finished
    if (idleReq >= IDLE_KNL_RPG && idleReq < IDLE_KNL_RPG + 6 && weapons[0] && weapons[0]->typeCrc != 0xb9e462c8u) {
        slots[0] = holstered;
        slots[2] = weapons[0];
    }
    for (int i = 0; i < 3; ++i) {
        if (!slots[i]) continue;
        g.type[i] = slots[i]->stationary ? kKeepWeapon : slots[i]->typeCrc;
        g.clip[i] = slots[i]->clip;
    }
    if (inventory)
        for (int i = 0; i < 8; ++i) g.inven[i] = inventory->GetQuantity(i);
    return g;
}

void CSoldier::RestoreGear(const Gear& g) {
    if (!world) return;
    // the replaced weapon leaves the scene (vtable 0x4c: ZeroBaseNode::Detach), unless it is stationary
    const auto drop = [this](CWeapon* weapon) {
        if (!weapon || weapon->stationary) return;
        weapon->StopFireSound(false);
        if (weapon->node >= 0) {
            world->Detach(weapon->node);
            world->NodeAt(weapon->node).flags |= kHumanHiddenFlag;
        }
        weapon->ChangeOwner(*world, nullptr);
    };
    CWeapon** slots[3] = {&weapons[0], &weapons[1], &holstered};
    for (int i = 0; i < 3; ++i) {
        CWeapon*& slot = *slots[i];
        if (g.type[i] == kKeepWeapon || (slot && slot->stationary)) continue;
        if (g.type[i] != (slot ? slot->typeCrc : 0u)) {
            drop(slot);
            slot = g.type[i] ? CPropManager::Get()->CreateWeapon(*world, g.type[i]) : nullptr;
            if (!slot) continue;
            slot->ChangeOwner(*world, this);
            // the holstered weapon goes onto the back when the RPG is involved
            if (i == 2 && (slot->typeCrc == 0xb9e462c8u || (weapons[0] && weapons[0]->typeCrc == 0xb9e462c8u)))
                PutBackWeapon(slot);
        }
        if (slot) slot->clip = g.clip[i];
    }
    mannedWeapon = weapons[0] && (weapons[0]->stationary || weapons[0]->typeCrc == 0x124b3899u);
    if (inventory)
        for (int i = 0; i < 8; ++i) inventory->SetQuantity(i, g.inven[i]);
    // ClearQueue, then the idle's transition into itself (QueueAnim of s_Transitions[idle])
    if (g.idle >= 0 && g.idle < IDLE_COUNT) {
        ClearQueue();
        idleReq = g.idle;
        CreateTransition(g.idle, g.idle, 0, 0, 0, 0);
    }
}

// 0x1918c8 for the RPG master (GetGrenadeMaster(6): +0x54): its projectile object, cloned onto `parent`
int CSoldier::GrabRPGRound(int parent, int* model) const {
    const CWeapon* master = CPropManager::Get()->grenadeMaster[3];
    if (!world || !master || master->projectile < 0 || parent < 0) return -1;
    const int round = CSceneManager::Get()->AcquireClone(*world, master->projectile);
    world->NodeAt(round).flags &= ~kHumanHiddenFlag;
    world->Attach(round, parent);
    world->SetLocal(round, scene::Mat4{});
    *model = master->projectile;
    return round;
}

// `goesOn`: the next one is this one still (CSceneManager::ReturnClone)
static void DropRound(ZeroWorld* world, int& round, int& model, bool goesOn = false) {
    if (world && round >= 0) CSceneManager::Get()->ReturnClone(*world, model, round, goesOn);
    round = model = -1;
}

// 0x11e1b0. The RPG reload (FireGun's firing 0) grabs a round into the left hand; a round still held goes first.
void CSoldier::GrabGrenade() {
    if (!world) return;
    DropRound(world, held, heldModel, true);
    held = GrabRPGRound(world->Find(node, CalcStrCRC("Left_Grab_Bone")), &heldModel);
}

// 0x11e1b0 with a toss under way (+0x4e4): the item's grenade master (+0x118) onto the right hand (+0x240) at
// identity (CProjectileManager::GrabGrenade 0x1918c8: an attached projectile, fuse 0). A grenade still held from a toss
// that never came goes first: ReleaseGrenade 0x191a68 where it is, no velocity (its 5 s fuse starts)
void CSoldier::GrabHandGrenade() {
    if (!world || pendingToss < 1 || pendingToss > 3) return;
    const CWeapon* master = CPropManager::Get()->grenadeMaster[pendingToss - 1];
    if (!master || master->node < 0 || effectors[2] < 0) return;
    if (heldGrenade >= 0) {
        const auto at = world->World(heldGrenade).Translation();
        CSceneManager::Get()->ReturnClone(*world, heldGrenadeModel, heldGrenade, true);
        CAIManager::Get()->ReleaseGrenade(at, heldGrenadeItem, {}, world, -1, {}, aiSoldier);
    }
    heldGrenade = CSceneManager::Get()->AcquireClone(*world, master->node);
    world->NodeAt(heldGrenade).flags &= ~kHumanHiddenFlag;
    world->Attach(heldGrenade, effectors[2]);
    world->SetLocal(heldGrenade, scene::Mat4{});
    heldGrenadeModel = master->node;
    heldGrenadeItem = pendingToss;
    const auto at = world->World(effectors[2]).Translation();
    MMI::BootLog("CSoldier::GrabGrenade %08x item %d at %.2f %.2f %.2f v=%u", aiSoldier ? aiSoldier->name : 0u,
                 pendingToss, at.x, at.y, at.z, unsigned(MMI::BOLTVBlankCount));
}

// 0x11e128: the held round onto the weapon's muzzle (+0x110), the weapon's loaded round (+0x120)
void CSoldier::PlaceGrenade() {
    CWeapon* weapon = weapons[0];
    if (!world || held < 0 || !weapon || weapon->muzzle < 0) return;
    DropRound(world, weapon->loaded, weapon->loadedModel);
    world->Detach(held);
    world->Attach(held, weapon->muzzle);
    world->SetLocal(held, scene::Mat4{});
    weapon->loaded = held, weapon->loadedModel = heldModel;
    held = heldModel = -1;
}

// ReloadWeapon 0x11f470
bool CSoldier::ReloadWeapon(CWeapon* weapon, bool* low) {
    *low = false;
    CInven* inventory = GetInven();
    if (!weapon || !inventory) return false;
    const bool grenade = 0 < weapon->ammoKind && weapon->ammoKind < 5;
    if (aiSoldier && aiSoldier->side == 0 && !grenade)
        CAIVOManager::Get()->Send({0x858f5f8au, aiSoldier->team, aiSoldier, nullptr, {}});
    weapon->StopFireSound();  // AbortUse 0x137d80 -> StopSound
    weapon->clip = 0;
    const int reserve = inventory->GetQuantity(weapon->ammoKind);
    if (weapon->clipSize < reserve) {
        weapon->clip = weapon->clipSize;
    } else {
        weapon->clip = reserve;
        *low = true;
    }
    if (weapon->clip < 1) return false;
    const bool keep = weapon->typeCrc != 0xb9e462c8u &&
                      (!aiSoldier || !aiSoldier->team || CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::InfiniteRounds) ||
                       CCinematicManager::Get()->Cineractive());
    if (!keep) inventory->Remove(weapon->ammoKind, weapon->clip);
    if (!grenade)
        TriggerAnimation(reloadTrigger != -1 ? reloadTrigger : weapon->IsSAW() ? 11 : weapon->typeCrc == 0x215dff0fu ? 10 : 9);
    return true;
}

// CWeapon::Use 0x1376b0 (one round, no target) for the RPG: an empty clip reloads (no round taken from the new clip;
// a failed reload ends the use), else the clip loses the round; then CProjectileManager::ReleaseRPG 0x191db8 sends
// the loaded round (if any) off at 5 x the SetTarget vector (FireGun: 5 m/s along the aim), its firing cue
// (DetermineFiringSound 0x192228) at the round
void CSoldier::UseRPG() {
    CWeapon& weapon = *weapons[0];
    if (weapon.clip == 0) {
        if (!weapon.ReloadForUse()) return;
    } else {
        weapon.clip = std::max(weapon.clip - 1, 0);
    }
    if (weapon.loaded < 0 || !world) return;
    const Vec3 origin = world->World(weapon.loaded).Translation();
    const int model = weapon.loadedModel;
    DropRound(world, weapon.loaded, weapon.loadedModel, true);
    CAIManager::Get()->ReleaseRPG(origin, weapon.target * 5.0f, world, model, aiSoldier);
}

// 0x110a80: the GPS events below; weapon parts, reloads, grenades, sounds (their tasks) are recorded as CHuman's
void CSoldier::HandleEvent(uint32_t id, uint32_t arg) {
    // TossGrenade 0x11e440 exempts items 1 and 4 under bit 0x80, independently of RocketArena.
    const auto debitToss = [this](int item) {
        if ((item == 1 || item == 4) && aiSoldier && aiSoldier->team &&
            CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::InfiniteRounds))
            return;
        if (auto* inv = GetInven()) inv->Remove(item, 1);
    };
    // 0x11e330. The animation event hands the object to the level.
    if (id == 0xd556a2cau && !queue.empty() && queue.front().secondaryTarget) {
        auto& target = queue.front().secondaryTarget;
        auto* secondary = weapons[1];
        if (secondary && secondary->ammoKind == 4 && GetInven() && GetInven()->GetQuantity(4) > 0) {
            // Use 0x1376b0 goes directly to the effect after reloading an empty
            // slot. A loaded slot decrements instead. Both paths check the team exemption.
            if (secondary->clip == 0) {
                secondary->clip = 1;
                secondary->lowAmmo = GetInven()->GetQuantity(4) == 1;
            } else {
                --secondary->clip;
            }
            secondary->clipEmpty = false;
            debitToss(4);
            const auto origin = world && secondary->muzzle >= 0 ? world->World(secondary->muzzle).Translation() : Vec3{};
            CAIManager::Get()->ReleaseGrenade(origin, 4, queue.front().secondaryVelocity * 5, world,
                                               secondary->projectile, *target, aiSoldier);
            // Use 0x1376b0 plays the launch on the soldier's own sound source.
            auto* sound = CSoundEngine::Get();
            if (sound->IsSetUp() && sound->CheckCueExistance(0x2571fd27u))
                sound->PlayControlledOn(GetSoundSource(), 0x2571fd27u, -1.0f, true);
        } else if (secondary && secondary->ammoKind == 4) {
            secondary->clipEmpty = true;
        }
        target.reset();
        return;
    }
    // TossGrenade 0x11e330 with FireGun's firing 0: the RPG in hand fires (CWeapon::Use)
    if (id == 0xd556a2cau && !pendingToss && firing == 0 && weapons[0] && weapons[0]->ammoKind == 6) {
        UseRPG();
        return;
    }
    if (id == 0xd556a2cau && pendingToss) {  // Grenade_Toss
        // the grabbed grenade leaves the hand: the projectile below is the one in flight
        if (heldGrenade >= 0 && world) CSceneManager::Get()->ReturnClone(*world, heldGrenadeModel, heldGrenade, true);
        heldGrenade = heldGrenadeModel = -1;
        heldGrenadeItem = 0;
        const auto origin = tossFromHand && world && effectors[2] >= 0 ? world->World(effectors[2]).Translation()
                                                                       : tossDestination;
        CAIManager::Get()->ReleaseGrenade(origin, pendingToss, tossVelocity, world, -1, {}, aiSoldier);
        if (tossFromHand)
            MMI::BootLog("CSoldier::TossGrenade %08x item %d v=%u", aiSoldier ? aiSoldier->name : 0u, pendingToss,
                         unsigned(MMI::BOLTVBlankCount));
        debitToss(pendingToss);
        pendingToss = 0;
        return;
    }
    switch (id) {
    case 0x33416f8du:  // the holstered weapon into the hand (the RPG idles' swap transitions)
    case 0x7385a70du:
        EquipWeapon(holstered);
        return;
    case 0x4af4c923u:  // the weapon in hand onto the back
    case 0x41b300bfu:
        PutBackWeapon(weapons[0]);
        return;
    // the RPG reload's grab and place (FireGun's firing 0 with the RPG in hand); a toss (+0x4e4 set) grabs its
    // grenade into the right hand (the release itself stays with the toss state, pendingToss)
    case 0x395d990au:
        if (firing == 0 && weapons[0] && weapons[0]->ammoKind == 6) GrabGrenade();
        else if (firing != 0) GrabHandGrenade();
        return;
    case 0x14823cb5u:
        PlaceGrenade();
        return;
    case 0x654d5405u:  // SoldierReload 0x11e4e0: the reload's sound on the soldier's own source
        if (weapons[0] && weapons[0]->ShownInHands()) return;  // (his player hears what his own hands do)
        if (CSoundEngine::Get()->IsSetUp()) CSoundEngine::Get()->PlayOn(GetSoundSource(), 0x4adb0951u);
        return;
    }
    // GPS animation notifications belong to the soldier's local view.
    coop::PlayerScope view(coop::Split() && aiSoldier ? coop::Owner(UIGetTeamID(aiSoldier->team)) : coop::current);
    switch (id) {
    case 0x355b4d44u:  // GrabGPS: CHUDGPSManager::GrabGPS (the soldier's UI team takes the GPS into his hand)
        MMI::BootLog("soldier: GrabGPS v=%u", unsigned(MMI::BOLTVBlankCount));
        if (aiSoldier) CHUDGPSManager::Get()->GrabGPS(this, UIGetTeamID(aiSoldier->team));
        return;
    case 0x272a206du:  // ReleaseGPS
        MMI::BootLog("soldier: ReleaseGPS v=%u", unsigned(MMI::BOLTVBlankCount));
        if (aiSoldier) CHUDGPSManager::Get()->ReleaseGPS(this, UIGetTeamID(aiSoldier->team));
        return;
    case 0x3720e3e8u: {  // the GPS fly-in: CCameraManagerImp::BeginGPSFlyin (vtable 0xa4)
        MMI::BootLog("soldier: BeginGPSFlyin v=%u", unsigned(MMI::BOLTVBlankCount));
        CHUDCmd* h = CHUDCmd::Get();
        CCameraManager::Get()->BeginGPSFlyin(world, node, h && h->gpsSoldier && h->gpsSoldier->human == this,
                                             h && (h->flags & 0x1000));
        return;
    }
    case 0x2f63f36bu: SoldierEqipCrewServe(); return;    // sld1_stdSight_toGnr
    case 0xe2bf2560u: SoldierUnEqipCrewServe(); return;  // sld1_gnr_toStdSight
    case 0x939b71feu: GetRadio(); return;      // the handset into the hand (sld1_knl_toKnlRadio)
    case 0x6c4e5a3fu: ReleaseRadio(); return;  // back onto the radio
    case 0x8a77b2f1u:  // the GPS put away: CHUDCmd::SoldierEndGPS
        MMI::BootLog("soldier: SoldierEndGPS v=%u", unsigned(MMI::BOLTVBlankCount));
        if (CHUDCmd* h = CHUDCmd::Get()) h->SoldierEndGPS(this);
        return;
    default:
        CHuman::HandleEvent(id, arg);
    }
}

void CHuman::OnStepEvent(const Vec3& pos, uint32_t arg) {
    if (ZeroTime::GetTime() < 1.0f) return;
    // GetHitObject 0x1a3888: CastRay (flags 3) and a shape whose user data names an object (low 16 bits not 0xffff)
    uint32_t material = 0xffffffffu;
    Vec3 hit;
    const bool found = CHavokUtils::CastRay(pos, pos - Vec3{0.0f, 1.0f, 0.0f}, &material, &hit, nullptr, nullptr, 3) &&
                       (material & 0xffffu) != 0xffffu;
    const unsigned surface = found ? (material & 0xffffu) >> 12 : 0;
    const char* ground = "_concrete";
    if (surface >= 1 && surface <= 3) ground = "_metal";
    else if (surface == 10) ground = "_tile";
    else if (surface == 12 || surface == 13) ground = "_dirt";
    const bool metal = surface >= 1 && surface <= 3;
    const char* kind = "";
    const char* particle = nullptr;
    switch (arg) {
    case 0x968c4570u: particle = metal ? nullptr : "step_dirt"; break;
    case 0xeabf0022u: kind = "_lite"; break;
    case 0xda168de1u: kind = "_scuff"; break;
    case 0x4d16a3bbu: kind = "_scuff_lite"; break;
    case 0x86e24d02u: kind = "_slide"; break;
    case 0xb4111f12u: kind = "_slide_lite"; break;
    case 0x14e99bf8u: kind = "_double"; break;
    default: break;
    }
    auto* sound = CSoundEngine::Get();
    if (sound->IsSetUp()) {
        const std::string cue = std::string(AnimationSoundPrefix()) + "_fs" + ground + kind;
        sound->PlayOn(sound->GetTemp3DSource(pos), CalcLowerCRC(cue.c_str()));
    }
    if (!particle) return;
    // ZeroSphere::VisibilityTest of the unit box's sphere at the foot against the video camera, then the effect there
    // with its winds off
    auto& fx = *effects::EffectsManager::Get();
    if (fx.visible && !fx.visible(pos, std::sqrt(3.0f))) return;
    auto* particles = effects::ParticleManager::Get();
    const uint32_t crc = CalcLowerCRC(particle);
    if (particles->FindDescriptor(crc) < 0) return;
    if (auto effect = particles->CreateEffect(crc, pos)) effect->EnableWinds(0.0f);
}

// CSoldier::GetRadio 0x11a558 and ReleaseRadio 0x11a610. Only the
// radio's owner moves the handset. The attach keeps its local matrix.
static void MoveHandset(ZeroWorld* w, int node, int radio, const char* parent) {
    if (!w || radio < 0) return;
    const int phone = w->Find(node, CalcStrID("phone"));
    const int to = w->Find(node, CalcStrID(parent));
    MMI::BootLog("soldier: handset to %s v=%u (%d -> %d)", parent, unsigned(MMI::BOLTVBlankCount), phone, to);
    if (phone < 0 || to < 0 || w->NodeAt(phone).parent == to) return;
    w->Detach(phone);
    w->Attach(phone, to);
}

void CSoldier::GetRadio() { MoveHandset(world, node, radio, "Left_Grab_Bone"); }
void CSoldier::ReleaseRadio() { MoveHandset(world, node, radio, "phone_null"); }

void CHuman::SkipQueuedIdles() {
    // idle nodes with a successor go; the successor fades in over the longer of their blends
    while (!queue.empty()) {
        HumanAnim& h = queue.front();
        if ((h.mode != HumanAnim::IDLE && h.mode != HumanAnim::CUSTOM_IDLE) || queue.size() == 1) break;
        float b = h.inBlend;
        if (b <= h.outBlend) b = h.outBlend;
        RemoveAnim();
        if (queue.front().inBlend < b) queue.front().inBlend = b;
    }
    if (customIdle && !queue.empty() && queue.front().mode == HumanAnim::CUSTOM && queue.size() == 1)
        QueueAnim(HumanAnim::CUSTOM_IDLE, IDLE_NONE, 0, 0, {customIdle, 0}, {}, 0, 1, 1);
}

// CCivilian::SetTweakDirection 0x103320. Both scan points use the same horizontal layer.
void CCivilian::SetTweakDirection(const Vec3& dir, float speed) {
    if (speed != 0) tweakSpeed = speed;
    const float length = Len(dir);
    lookDir = dir * (length == 0 ? 0.0f : 1.0f / length);
    clearLook = false;
}

// 0x1034f8 and 0x103598. The requested direction survives while the head returns to centre.
Vec3 CCivilian::GetCurTweakDirection() const {
    const float a = curAngle + lookOffset * kQuarterPi;
    return {Sin(a), 0, Cos(a)};
}

bool CCivilian::IsTweakCleared() const { return clearLook && std::fabs(lookOffset) < .01f; }

// Tick 0x100c08, after root motion. The horizontal layer is relative to its midpoint
// and is applied before both queue fades (sample calls at 0x10104c..0x10107c).
void CCivilian::EvaluateBody(float dt) {
    const auto& h = queue.front();
    const scene::Animation* layer = nullptr;
    if (h.mode == HumanAnim::IDLE || h.mode == HumanAnim::TURN || h.mode == HumanAnim::TRIGGER ||
        h.mode == HumanAnim::MOVE) {
        const float goal = clearLook ? 0 : Clamp1(SubtractAngles(Zero_atan2(lookDir.x, lookDir.z), curAngle) / kQuarterPi);
        const float delta = goal - lookOffset;
        if (std::fabs(delta) >= .001f) {
            // FUN_00100bd8 has the same speed limit as the soldier.
            lookSpeed = std::min(lookSpeed + dt * 10 * tweakSpeed, TweakLimit(delta));
            const float step = lookSpeed * dt * tweakSpeed;
            lookOffset += std::clamp(delta, -step, step);
        } else lookSpeed = 0;
        if (lookOffset != 0) {
            if (h.mode == HumanAnim::MOVE) {
                if (moveReq == 0) layer = Clip("civ_wlkRt_tweak_H");
                else if (moveReq == 1) layer = Clip("civ_runRt_tweak_H");
            } else if (h.idle == Stand) layer = Clip("civ_std_tweak_H");
        }
    } else lookOffset = 0;

    scene::EvaluatePose(*set, *h.anim.anim, h.anim2.anim, h.time / h.duration, h.blend, nullptr, 1, &pose);
    const auto* next = queue.size() > 1 ? std::next(queue.begin())->anim.anim : nullptr;
    if (oldPose.size() < pose.size()) oldPose.resize(pose.size());
    for (size_t i = 1; i < pose.size(); ++i) {
        auto& bone = pose[i];
        if (layer && i < layer->tracks.size()) {
            const auto& tr = layer->tracks[i];
            const float t = lookOffset * .5f + .5f;
            AddLayer(&bone.pos, &bone.rot, scene::TrackPosition(tr, .5f), scene::TrackRotation(tr, .5f),
                     scene::TrackPosition(tr, t), scene::TrackRotation(tr, t));
        }
        if (h.inBlend <= 0) oldPose[i] = bone;
        else if (const float f = h.time / (h.inBlend * .25f); f < 1) {
            bone.pos = Lerp(oldPose[i].pos, bone.pos, f);
            bone.rot = scene::Interpolate(oldPose[i].rot, bone.rot, f);
        }
        if (h.outBlend > 0 && next && i < next->tracks.size()) {
            const float f = (h.duration - h.time) / (h.outBlend * .25f);
            if (f < 1) {
                const auto& tr = next->tracks[i];
                bone.pos = Lerp(scene::TrackPosition(tr, 0), bone.pos, f);
                bone.rot = scene::Interpolate(scene::TrackRotation(tr, 0), bone.rot, f);
            }
        }
    }
}

void CSoldier::SkipIdles() {
    SkipQueuedIdles();
    if (queue.front().mode == HumanAnim::IDLE) ProcessIdle();
    const int m = queue.front().mode;
    if (bTurnTweak && m != HumanAnim::TURN && m != HumanAnim::START && m != HumanAnim::ADJUST) {
        bTurnTweak = false;
        bClearTweaks = true;
    }
}

void CSoldier::ProcessIdle() {
    if (3 < bodyState) return;
    const float d = hasRequestedDir ? SubtractAngles(curAngle, requestedDir) : 0.0f;
    const auto [turn, turn2, a] = SelectIdleTurn(d);
    const int from = queue.back().idle;
    if (from == idleReq && !(0.05f < std::fabs(d))) {
        hasRequestedDir = false;
        return;
    }
    CreateTransition(from, idleReq, turn, turn2, a, 1.0f);
    hasRequestedDir = false;  // (the tail existed: always)
    if (queue.size() > 1) RemoveAnim();
    if (queue.back().idle == idleReq && bClearTweaks) {
        // the new heading becomes the tweak's direction (x = sin, y = 0, z = cos)
        targetDir = {Sin(requestedDir), 0.0f, Cos(requestedDir)};
        bTurnTweak = true;
        bClearTweaks = false;
        bTargetHead = true;
    }
}

// The labels of the original are kept as comments: every queued node ends at `end`, which adds the target's idle
// (unless the tail is that idle already and no blend is left to carry). `in` (fVar8) is the next node's fade-in
// time; the paths that queue a node that takes it set it to 0, the others leave it for the idle.
void CSoldier::CreateTransition(int from, int to, int turn, int turn2, float a, float b) {
    const SoldierTables& T = *tables;
    auto Tr = [&](int f, int t, int k) -> AnimRef { return T.transitions[f][t][k]; };
    auto Tr60 = [&](int f, int t) -> AnimRef { return T.transitions60[f][t]; };
    const float tb = transitionBlend;
    auto Queue = [&](int mode, int idle, float inB, float outB, AnimRef x, AnimRef y, float w) {
        QueueAnim(mode, idle, inB, outB, x, y, w, 1.0f, 1.0f);
    };
    int f2 = 0, t2 = 0;
    float in = 0;
    for (;;) {
        // the lookup postures: the sighted / RPG-sighted idles share their unsighted transitions
        f2 = from == IDLE_KNL_SIGHT ? IDLE_KNL : from;
        t2 = to == IDLE_KNL_SIGHT ? IDLE_KNL : to;
        if (f2 == IDLE_STD_SIGHT) f2 = IDLE_STD;
        if (t2 == IDLE_STD_SIGHT) t2 = IDLE_STD;
        if (f2 == IDLE_KNL_SIGHT_RPG) f2 = IDLE_KNL_RPG;
        if (t2 == IDLE_KNL_SIGHT_RPG) t2 = IDLE_KNL_RPG;
        if (f2 == IDLE_STD_SIGHT_RPG) f2 = IDLE_STD_RPG;
        if (t2 == IDLE_STD_SIGHT_RPG) t2 = IDLE_STD_RPG;
        if (from == to || from == f2)
            in = (f2 == IDLE_KNL_RADIO || f2 == IDLE_STD_RADIO) ? 1.0f : b;
        else
            in = kDefaultBlend;
        const float outT = t2 != to ? kDefaultBlend : 0.0f;  // the fade out when the lookup posture is not the target
        if (f2 != t2) {
            if (turn != 0) goto turned;
            if (!Tr(from, t2, 0) && !Tr(f2, to, 0) && !Tr(f2, t2, 0)) goto noTurn;
            if (Tr(from, t2, 0)) {
                const AnimRef u = Tr60(from, t2);
                if (!u || tb <= 0.0f)
                    Queue(HumanAnim::TRANSITION, to, in, outT, Tr(from, t2, 0), {}, 0.0f);
                else
                    Queue(HumanAnim::TRANSITION, to, in, outT, Tr(from, t2, 0), u, tb);
            } else if (Tr(f2, to, 0)) {
                const AnimRef u = Tr60(f2, to);
                if (!u || tb <= 0.0f)
                    Queue(HumanAnim::TRANSITION, to, in, 0.0f, Tr(f2, to, 0), {}, 0.0f);
                else
                    Queue(HumanAnim::TRANSITION, to, in, 0.0f, Tr(f2, to, 0), u, tb);
            } else {
                const AnimRef u = Tr60(f2, t2);
                if (!u || tb <= 0.0f)
                    Queue(HumanAnim::TRANSITION, to, in, outT, Tr(f2, t2, 0), {}, 0.0f);
                else
                    Queue(HumanAnim::TRANSITION, to, in, outT, Tr(f2, t2, 0), u, tb);
            }
            in = 0;  // LAB_00111fa0
            goto end;
        }
    noTurn:  // LAB_001116fc
        if (turn == 0) goto other;
    turned:  // LAB_00111704: a turning transition, the two turn animations blended by a
        if (Tr(from, to, turn) && Tr(from, to, turn2)) {
            Queue(HumanAnim::TRANSITION, to, in, 0.0f, Tr(from, to, turn), Tr(from, to, turn2), a);
            in = 0;
            goto end;
        }
        if (Tr(f2, t2, turn) && Tr(f2, t2, turn2)) {
            Queue(HumanAnim::TRANSITION, to, in, outT, Tr(f2, t2, turn), Tr(f2, t2, turn2), a);
            in = 0;
            goto end;
        }
    other:  // LAB_001117e4
        if (unsigned(f2 - IDLE_KNL_RPG) < 6 && IDLE_STD_TAGGED < t2 && t2 < IDLE_GNR) {
            // the RPG idles
            if (f2 == t2) {
                if (from != to) in = 1.0f;  // LAB_00111a90
                goto end;
            }
            if (Tr(f2, t2, 0)) {
                Queue(HumanAnim::TRANSITION, to, in, outT, Tr(f2, t2, 0), {}, 0.0f);
                in = 0;
                goto end;
            }
            if (f2 == IDLE_STD_SIGHT_OC_RPG || f2 == IDLE_KNL_SIGHT_OC_RPG) {
                Queue(HumanAnim::TRANSITION, f2, in, kDefaultBlend, Tr(f2, T.parents[f2], 0), {}, 0.0f);
                CreateTransition(T.parents[f2], t2, 0, 0, 0.0f, outT);
                goto end;
            }
            if (t2 == IDLE_STD_SIGHT_OC_RPG || t2 == IDLE_KNL_SIGHT_OC_RPG) {
                CreateTransition(from, T.parents[t2], 0, 0, 0.0f, in);
                const int p = T.parents[t2];
                Queue(HumanAnim::TRANSITION, p, kDefaultBlend, 0.0f, Tr(p, t2, 0), {}, 0.0f);
                goto end;
            }
        }
        // LAB_00111988: standing / kneeling / prone
        if ((f2 == IDLE_KNL || f2 == IDLE_STD) && (t2 == IDLE_KNL || t2 == IDLE_STD)) {
            if (f2 == t2) {
                if (turn != 0) {
                    Queue(from != to ? HumanAnim::TRANSITION : HumanAnim::TURN, to, in, 0.0f, Tr(to, to, turn),
                          Tr(to, to, turn2), a);
                    in = 0;
                    goto end;
                }
                if (from != to) in = 1.0f;
                goto end;
            }
            Queue(HumanAnim::TRANSITION, to, in, outT, Tr(f2, t2, turn), Tr(f2, t2, turn2), a);
            in = 0;
            goto end;
        }
        if (f2 == IDLE_PRN && (t2 == IDLE_KNL || t2 == IDLE_STD)) {
            Queue(HumanAnim::TRANSITION, to, in, outT, Tr(IDLE_PRN, t2, turn), Tr(IDLE_PRN, t2, turn2), a);
            in = 0;
            goto end;
        }
        if ((f2 == IDLE_KNL || f2 == IDLE_STD) && t2 == IDLE_PRN) {
            Queue(HumanAnim::TRANSITION, IDLE_PRN, in, 0.0f, Tr(f2, IDLE_PRN, turn), Tr(f2, IDLE_PRN, turn2), a);
            in = 0;
            goto end;
        }
        if (f2 == IDLE_PRN && t2 == IDLE_PRN) goto end;
        if (f2 == IDLE_STD_CARRY && t2 == IDLE_STD_CARRY) {
            if (turn != 0) {
                Queue(HumanAnim::TRANSITION, IDLE_STD_CARRY, in, 0.0f, Tr(IDLE_STD_CARRY, IDLE_STD_CARRY, turn),
                      Tr(IDLE_STD_CARRY, IDLE_STD_CARRY, turn2), a);
                in = 0;
            }
            goto end;
        }
        if (from == IDLE_KNL_SIGHT_OC && t2 == IDLE_KNL && turn != 0) goto end;
        if (unsigned(from - IDLE_STD_SIGHT_OC) < 3 && t2 == IDLE_STD && turn != 0) goto end;
        if (f2 == t2) goto end;
        if (f2 < IDLE_KNL_SIGHT_SHIFT_L) break;
        // a direct transition between two special idles, else up to the source's parent and again from there
        if (IDLE_PRN < t2 && Tr(f2, t2, 0)) {
            const AnimRef u = Tr60(f2, t2);
            if (!u || tb <= 0.0f)
                Queue(HumanAnim::TRANSITION, t2, in, 0.0f, Tr(f2, t2, 0), {}, 0.0f);
            else
                Queue(HumanAnim::TRANSITION, t2, in, 0.0f, Tr(f2, t2, 0), u, tb);
            goto end;
        }
        const int p = T.parents[f2];
        if (p == -1) break;
        const AnimRef u = Tr60(f2, p);
        if (!u || tb <= 0.0f)
            Queue(HumanAnim::TRANSITION, p, in, 0.0f, Tr(f2, p, 0), {}, 0.0f);
        else
            Queue(HumanAnim::TRANSITION, p, in, 0.0f, Tr(f2, p, 0), u, tb);
        b = 0.0f;
        from = p;
    }
    // down from the target's parent
    if (IDLE_PRN < t2 && T.parents[t2] != -1) {
        CreateTransition(f2, T.parents[t2], turn, turn2, a, in);
        const int p = T.parents[t2];
        const float outT = t2 != to ? kDefaultBlend : 0.0f;
        const AnimRef u = Tr60(p, t2);
        if (!u || tb <= 0.0f)
            Queue(HumanAnim::TRANSITION, t2, queue.back().inBlend, outT, Tr(p, t2, 0), {}, 0.0f);
        else
            Queue(HumanAnim::TRANSITION, t2, queue.back().inBlend, outT, Tr(p, t2, 0), u, tb);
        in = 0;
    }
end:  // LAB_00111fa8: the target's idle
    {
        HumanAnim* last = queue.empty() ? nullptr : &queue.back();
        if (!last || last->mode != HumanAnim::IDLE || last->idle != to || in != 0.0f) {
            if (in != 0.0f && last != (queue.empty() ? nullptr : &queue.front())) {
                if (last->outBlend < in) last->outBlend = in;
                in = 0.0f;
            }
            const AnimRef u = Tr60(to, to);
            if (!u || tb <= 0.0f)
                Queue(HumanAnim::IDLE, to, in, 0.0f, Tr(to, to, 0), {}, 0.0f);
            else
                Queue(HumanAnim::IDLE, to, in, 0.0f, Tr(to, to, 0), u, tb);
        }
    }
}

void CSoldier::SetupWeapon(ZeroWorld& w, const char* name, int slot) {
    if (!name || !*name || slot < 0 || slot > 2) return;
    if (slot == 1 && CalcStrID(name) != 0x34aa3671u) return;
    CWeapon* wp = CPropManager::Get()->CreateWeapon(w, CalcStrID(name));
    if (!wp) return;
    weapons[slot] = wp;
    wp->ChangeOwner(w, this);
    wp->clip = wp->clipSize;
}

void CSoldier::Activate() {
    alpha = 0;  // CHuman::Activate 0x109010
    physicsActive = true;
    if (world) CSceneManager::Get()->SetActive(*world, node, true);
    if (aiSoldier) aiSoldier->actorFlags |= 2;  // (CAIActor +0x64 bit 1: CAISoldier::Idle runs)
}

void CCivilian::Activate() {
    alpha = 0;  // CHuman::Activate
    physicsActive = true;
    if (world) CSceneManager::Get()->SetActive(*world, node, true);
    if (aiSoldier) aiSoldier->actorFlags |= 2;
}

void CCivilian::DeActivate() {
    physicsActive = false;
    if (world) CSceneManager::Get()->SetActive(*world, node, false);
    if (aiSoldier) aiSoldier->actorFlags &= ~2u;
    alpha = 0;  // CHuman::DeActivate
}

void CSoldier::DeActivate() {
    physicsActive = false;
    ReleaseSoundSource();
    if (weapons[0]) weapons[0]->StopFireSound();
    worldBurst = {};
    if (world) CSceneManager::Get()->SetActive(*world, node, false);
    if (aiSoldier) {
        aiSoldier->actorFlags &= ~2u;
        aiSoldier->threatTracker.Clear(aiSoldier->ActiveTeam() ? &aiSoldier->ActiveTeam()->threatPool : nullptr);
    }
    // (the weapon's vtable 0x144, CAIThreatTracker::
    // RemoveFromAllAttackerLists: the AI / sound / firing tasks)
    alpha = 0;  // CHuman::DeActivate 0x109018 (then its vtable 0x254: the ragdoll task)
}

// ---- the movement (CSoldier::SetPath / UpdateMove / StopMoving)

namespace {
// .data statics: CSoldier::s_TurnAngles 0x4f4bd0 [6] (the start / stop animations' turn), s_AdjustAngles 0x4f4be8
// [4] (the adjust steps' directions), s_MoveAngles 0x4f4c00 [15] (the directional rushes' heading off the path)
constexpr float kTurnAngles[6] = {0.0f, -0x1.657186p-4f, 0x1.921fb6p+0f, -0x1.921fb6p+0f, 0x1.921fb6p+1f,
                                  -0x1.921fb6p+1f};
constexpr float kAdjustAngles[4] = {0.0f, 0x1.921fb6p+0f, -0x1.921fb6p+0f, 0x1.921fb6p+1f};
constexpr float kMoveAngles[MOVE_COUNT] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0x1.0c1524p+0f, -0x1.921fb6p+0f,
                                           -0x1.0c1524p+1f, 0x1.921fb6p+1f, 0x1.0c1524p+1f, 0x1.921fb6p+0f,
                                           0x1.0c1524p+0f, 0.0f, 0.0f, 0.0f};
constexpr float kTurnStep = 0.08726647f;  // 5 degrees: the blend of the straight start / stop

// the root's (track 0) travel over a whole animation (CAnimTrack::GetPosition at 1 and 0)
float Travel(AnimRef a) {
    const scene::AnimTrack& r = a.anim->tracks[0];
    const Vec3 d = scene::TrackPosition(r, 1.0f) - scene::TrackPosition(r, 0.0f);
    return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

}  // namespace

void SoldierTurnBin(float d, int* turn, float* f) {
    if (d <= -kQuarterPi || kQuarterPi <= d) {
        if (d < -2.3561945f) {
            *turn = 4;
            *f = -d / kPi;
        } else if (0.0f <= d) {
            if (2.3561945f < d) {
                *turn = 5;
                *f = d / kPi;
            } else {
                *turn = 3;
                *f = d / kHalfPi;
            }
        } else {
            *turn = 2;
            *f = -d / kHalfPi;
        }
    } else {
        *turn = 1;
        *f = d / kTurnStep;
    }
}

int SoldierMoveRow(int move) {
    int m = move;
    if (unsigned(move - MOVE_RSH) < 3u) m = MOVE_RSH;
    if (move == MOVE_CARRY_SLOW) m = MOVE_CARRY;
    return m;
}

bool CSoldier::SetPath(const std::vector<Vec3>& points, int move, int idle, const Vec3& dir, bool shortMove) {
    if (IsMoving()) return false;
    const SoldierTables& T = *tables;
    float total = 0.0f;
    path.clear();
    curWaypoint = -1;
    float px = curPos.x, py = curPos.y, pz = curPos.z;
    for (const Vec3& p : points) {
        lastSeg = {p.x - px, p.y - py, p.z - pz};
        lastSeg.y = 0.0f;
        const float l = std::sqrt(lastSeg.x * lastSeg.x + lastSeg.z * lastSeg.z);
        total = total + l;
        px = p.x, py = p.y, pz = p.z;
        Waypoint w;
        w.pos = p;
        const float inv = l == 0.0f ? 0.0f : 1.0f / l;
        w.dir = {lastSeg.x * inv, lastSeg.y * inv, lastSeg.z * inv};
        w.dist = total;
        path.push_back(w);
    }
    if (total < 0.05f) {
        SetIdlePosture(idle);
        SetOrientation(dir);
        path.clear();
        return false;
    }
    for (Waypoint& w : path) w.dist = total - w.dist;
    curWaypoint = 0;
    AdvanceWaypoints();
    if (curWaypoint < 0) {
        StopMoving();
        hasRequestedDir = true;
        requestedDir = moveDir;
        return true;
    }
    moving = true;
    if (shortMove)
        moveKind = 2;
    else if (2.0f <= total || move == MOVE_CARRY_SLOW || move == MOVE_CARRY || move == MOVE_WLK_TAGGED)
        moveKind = 0;
    else
        moveKind = 1;
    moveReq = move;
    stopIdleReq = idle;
    float a = Zero_atan2(dir.x, dir.z);
    moveDir = a;
    if (moveKind == 0) {
        const int from = queue.back().idle;
        int to;
        if (unsigned(moveReq - MOVE_CARRY_SLOW) < 2u) {
            to = idleReq = IDLE_STD_CARRY;
        } else if (moveReq == MOVE_WLK_TAGGED) {
            to = idleReq = IDLE_STD_TAGGED;
        } else {
            // a posture with starts of its own stays; the others go to their parent first
            if (from < 5) {
                if (from < 4) return true;
                if (T.start[from][moveReq][1][0] || T.start[from][moveReq][1][1]) return true;
            }
            idleReq = T.parents[from];
            if (idleReq == IDLE_KNL_RADIO || idleReq == IDLE_STD_RADIO) idleReq = T.parents[idleReq];
            CreateTransition(from, T.parents[from], 0, 0, 0.0f, 1.0f);
            return true;
        }
        CreateTransition(from, to, 0, 0, 0.0f, 1.0f);
        return true;
    }
    if (3 < idle) idle = T.parents[idle];
    if (idle == IDLE_STD_SIGHT) idle = IDLE_STD;
    if (idle == IDLE_KNL_SIGHT) idle = IDLE_KNL;
    idleReq = idle;
    if (moveKind == 3) {
        const Waypoint& w = path[size_t(curWaypoint)];
        a = Zero_atan2(w.pos.x - curPos.x, w.pos.z - curPos.z);
    }
    requestedDir = a;
    hasRequestedDir = true;
    ProcessIdle();
    return true;
}

// the waypoints already passed (the soldier is less than 0.05 short of the point along its direction) are left
void CHuman::AdvanceWaypoints() {
    while (curWaypoint >= 0) {
        const Waypoint& w = path[size_t(curWaypoint)];
        if (0.05f < (w.pos.x - curPos.x) * w.dir.x + (w.pos.y - curPos.y) * w.dir.y + (w.pos.z - curPos.z) * w.dir.z)
            break;
        curWaypoint = size_t(curWaypoint) + 1 < path.size() ? curWaypoint + 1 : -1;
    }
}

void CSoldier::StopMoving() {
    curWaypoint = -1;
    moving = false;
    if (!path.empty() && !stopping) {
        const SoldierTables& T = *tables;
        // the held shots (s_HoldTriggers 1, 12, 13, 14) stay, every other shot and the hit end
        if (shootAnim != T.holdTriggers[13].anim && shootAnim != T.holdTriggers[12].anim &&
            shootAnim != T.holdTriggers[14].anim && shootAnim != T.holdTriggers[1].anim)
            shootAnim = nullptr;
        hitAnim = nullptr;
        if (stopIdleReq != IDLE_NONE) idleReq = stopIdleReq;
        const int headMode = queue.front().mode;
        const int tailMode = queue.back().mode;
        if (headMode == HumanAnim::IDLE) {
            const int from = queue.front().idle;
            ClearQueue();
            CreateTransition(from, idleReq, 0, 0, 0.0f, 0.0f);
        } else if (tailMode == HumanAnim::START || tailMode == HumanAnim::MOVE || headMode == HumanAnim::START ||
                   headMode == HumanAnim::MOVE) {
            // an immediate stop: the straight stop of the move posture into the idle request
            const int m = SoldierMoveRow(moveReq);
            int from = idleReq;
            if (m == MOVE_CARRY) {
                from = IDLE_STD_CARRY;
            } else {
                if (from != IDLE_KNL && from != IDLE_STD && from != IDLE_STD_SIGHT && from != IDLE_STD_TAGGED)
                    idleReq = IDLE_KNL_SIGHT;
                if (m == MOVE_WLK_TAGGED) {
                    from = IDLE_STD;
                } else if (4 < from || (3 < from && !T.stop[from][m][1][0] && !T.stop[from][m][1][1])) {
                    from = T.parents[from];
                    if (from == IDLE_KNL_RADIO || from == IDLE_STD_RADIO) from = T.parents[from];
                }
            }
            if (m == MOVE_WLK) {
                if (from == IDLE_STD_SIGHT) from = IDLE_STD;
                if (from == IDLE_KNL_SIGHT) from = IDLE_KNL;
            } else if (m != MOVE_WLK_TAGGED) {
                if (from == IDLE_STD) from = IDLE_STD_SIGHT;
                if (from == IDLE_KNL) from = IDLE_KNL_SIGHT;
            }
            ClearQueue();
            const int turn = (m != MOVE_CARRY && m != MOVE_WLK_TAGGED) ? 1 : 0;
            QueueAnim(HumanAnim::STOP, idleReq, 1.0f, 0.0f, T.stop[from][m][turn][0], {}, 0.0f, 0.0f, 1.0f);
            CreateTransition(from, idleReq, 0, 0, 0.0f, 0.0f);
        }
        // an adjust step ends in its idle
        if (queue.front().mode == HumanAnim::ADJUST || queue.back().mode == HumanAnim::ADJUST) {
            const int from = queue.front().idle;
            ClearTail();
            CreateTransition(from, idleReq, 0, 0, 0.0f, 1.0f);
        }
    }
    stopping = false;
    stopIdleReq = IDLE_NONE;
    path.clear();
}

void CSoldier::UpdateMove(float dt) {
    AdvanceWaypoints();
    if (curWaypoint < 0) {
        StopMoving();
        return;
    }
    const SoldierTables& T = *tables;
    // the turn towards the current waypoint while moving (and in a kind 3 adjust), 6 rad/s (in a start: scaled by
    // the start's speed against the move's)
    {
        const int hm = queue.front().mode;
        if (hm == HumanAnim::START || hm == HumanAnim::MOVE || hm == HumanAnim::STOP ||
            (hm == HumanAnim::ADJUST && moveKind == 3)) {
            const Waypoint& w = path[size_t(curWaypoint)];
            const float dz = w.pos.z - curPos.z, dx = w.pos.x - curPos.x;
            if (0.01f < dx * dx + dz * dz) {
                float d = SubtractAngles(Zero_atan2(dx, dz), queue.front().moveAngle + kMoveAngles[moveReq]);
                float lim;
                if (queue.front().mode == HumanAnim::START) {
                    const int m = moveReq;
                    lim = (lastSpeed * 6.0f * dt) /
                          ((T.moveDist[m][0] + T.moveDist[m][1]) /
                           (T.move[m][0].anim->duration + T.move[m][1].anim->duration));
                } else {
                    lim = dt * 6.0f;
                }
                if (d < -lim) d = -lim;
                if (lim < d) d = lim;
                Turn(d);
            }
        }
    }
    if (moveKind == 0) {
        HumanAnim* head = &queue.front();
        if (head->mode != HumanAnim::IDLE && head->mode != HumanAnim::START && head->mode != HumanAnim::MOVE &&
            head->mode != HumanAnim::STOP)
            return;
        // what the head node still travels, and the path left
        float acc = std::sqrt(head->transLeft.x * head->transLeft.x + head->transLeft.z * head->transLeft.z);
        const Waypoint& w = path[size_t(curWaypoint)];
        const float rem = w.dist + std::sqrt((w.pos.x - curPos.x) * (w.pos.x - curPos.x) +
                                             (w.pos.z - curPos.z) * (w.pos.z - curPos.z));
        if (head->mode == HumanAnim::IDLE) {
            // ---- the start
            if (stopping) {
                StopMoving();
                return;
            }
            int idle = head->idle;
            if (moveReq == MOVE_WLK) {
                if (idle == IDLE_STD_SIGHT) idle = IDLE_STD;
                if (idle == IDLE_KNL_SIGHT) idle = IDLE_KNL;
            } else {
                if (idle == IDLE_STD) idle = IDLE_STD_SIGHT;
                if (idle == IDLE_KNL) idle = IDLE_KNL_SIGHT;
            }
            float d = 0.0f;
            if (!(unsigned(moveReq - MOVE_RSH60) < 7u))
                d = SubtractAngles(curAngle, Zero_atan2(w.pos.x - curPos.x, w.pos.z - curPos.z));
            int turn;
            float f;
            SoldierTurnBin(d, &turn, &f);
            const int m = SoldierMoveRow(moveReq);
            if (!T.start[idle][m][1][0] && !T.start[idle][m][1][1]) {
                if (m == MOVE_CARRY) {
                    idle = IDLE_STD_CARRY;
                } else if (3 < idle) {
                    idle = T.parents[idle];
                    if (moveReq == MOVE_WLK) {
                        if (idle == IDLE_STD_SIGHT) idle = IDLE_STD;
                        if (idle == IDLE_KNL_SIGHT) idle = IDLE_KNL;
                    } else {
                        if (idle == IDLE_STD) idle = IDLE_STD_SIGHT;
                        if (idle == IDLE_KNL) idle = IDLE_KNL_SIGHT;
                    }
                }
            }
            ClearTail();
            if (m == MOVE_CARRY) {
                // carrying: turn in place first, the start goes straight
                hasRequestedDir = true;
                requestedDir = SubtractAngles(curAngle, d);
                turn = 0;
                f = 0.0f;
                ProcessIdle();
            }
            const AnimRef* p = T.start[idle][m][turn];
            if (!p[0]) {
                if (!p[1] && turn == 4) {
                    p = T.start[idle][m][2];
                    turn = 2;
                    f = f + f;
                } else if (!p[1] && turn == 5) {
                    p = T.start[idle][m][3];
                    turn = 3;
                    f = f + f;
                }
            }
            const int lf = !p[0] ? 1 : 0;
            const float inB = idle != queue.front().idle ? kDefaultBlend : 1.0f;
            const float outB = MOVE_RSH < moveReq ? 1.0f : 0.0f;
            QueueAnim(HumanAnim::START, idle, inB, outB, p[lf], {}, 0.0f, f, 1.0f);
            queue.back().startAngle = kTurnAngles[turn];
            queue.back().lf = lf;
            if (!bClearTweaks) return;
            const Waypoint& w2 = path[size_t(curWaypoint)];
            const Vec3 v{w2.pos.x - curPos.x, w2.pos.y - curPos.y, w2.pos.z - curPos.z};
            const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            const float inv = l != 0.0f ? 1.0f / l : 0.0f;
            targetDir = {v.x * inv, v.y * inv, v.z * inv};
            bTurnTweak = true;
            bClearTweaks = false;
            bTargetHead = true;
            return;
        }
        if (head->mode != HumanAnim::STOP) {
            if (head->mode == HumanAnim::START) {
                moveBlend = 1.0f;
            } else {  // MOVE
                // the move's second animation fades out on (CAISoldier +0xb4)'s say away from the two heights:
                // the AI task (null here: the target stays 1)
                float target = 1.0f;
                const float lim = dt * 4.0f;
                float d = target - moveBlend;
                if (d < -lim) d = -lim;
                if (lim < d) d = lim;
                moveBlend = moveBlend + d;
            }
            // ---- the move / stop plan
            int lf = head->lf;
            const int lf0 = lf;
            const int m = SoldierMoveRow(moveReq);
            int idle = stopIdleReq == IDLE_NONE ? idleReq : stopIdleReq;
            if (m == MOVE_CARRY) {
                idle = IDLE_STD_CARRY;
            } else if (m == MOVE_WLK_TAGGED) {
                idle = IDLE_STD;
            } else if (4 < idle || (3 < idle && !T.stop[idle][m][1][0] && !T.stop[idle][m][1][1])) {
                idle = T.parents[idle];
                if (idle == IDLE_KNL_RADIO || idle == IDLE_STD_RADIO) idle = T.parents[idle];
            }
            int sidle = idle;  // the stop's posture
            if (m == MOVE_WLK) {
                if (sidle == IDLE_STD_SIGHT) sidle = IDLE_STD;
                if (sidle == IDLE_KNL_SIGHT) sidle = IDLE_KNL;
            } else if (m != MOVE_WLK_TAGGED) {
                if (sidle == IDLE_STD) sidle = IDLE_STD_SIGHT;
                if (sidle == IDLE_KNL) sidle = IDLE_KNL_SIGHT;
            }
            // the stop's turn: from the last segment's heading (the current one's when it is the last) to moveDir
            float vx, vz;
            if (size_t(curWaypoint) + 1 == path.size()) {
                vz = w.pos.z - curPos.z;
                vx = w.pos.x - curPos.x;
            } else {
                vx = lastSeg.x;
                vz = lastSeg.z;
            }
            float d = 0.0f;
            if (!(unsigned(moveReq - MOVE_WLK_TAGGED) < 10u)) d = SubtractAngles(Zero_atan2(vx, vz), moveDir);
            hasRequestedDir = true;
            requestedDir = moveDir;
            int turn;
            float f;
            SoldierTurnBin(d, &turn, &f);
            if (m == MOVE_CARRY || m == MOVE_WLK_TAGGED) {
                f = 0.0f;
                turn = 0;
            }
            const AnimRef* sp = T.stop[sidle][m][turn];
            if (!sp[0]) {
                if (turn == 4) {
                    f = f + f;
                    sp = T.stop[sidle][m][2];
                    turn = 2;
                }
                if (!sp[0] && turn == 5) {
                    f = f + f;
                    sp = T.stop[sidle][m][3];
                    turn = 3;
                }
            }
            const float stopLen[2] = {Travel(sp[0]), Travel(sp[1])};
            const AnimRef* mv = T.move[moveReq];
            const AnimRef* base = nullptr;
            if (slope != 0) {
                mv = slope == 1 ? T.moveUp[moveReq] : T.moveDown[moveReq];
                base = T.move[moveReq];
            }
            const float moveLen[2] = {Travel(mv[0]), Travel(mv[1])};
            // how many more steps before the stop lands closest to the path's end
            int steps = 0;
            for (;;) {
                const float a = (acc + stopLen[lf]) - rem;
                const float b = (acc + moveLen[lf] + stopLen[1 - lf]) - rem;
                if ((0.0f <= a || 0.0f <= b) && std::fabs(a) < std::fabs(b)) break;
                ++steps;
                acc = acc + moveLen[lf];
                lf = 1 - lf;
            }
            acc = acc + stopLen[lf];
            if (steps < 1) {
                const float outB = sidle != idle ? kDefaultBlend : 0.0f;
                if (!CheckNextAnim(HumanAnim::STOP, idle, 1.0f, outB, sp[lf0], {})) {
                    ClearTail();
                    QueueAnim(HumanAnim::STOP, idle, 1.0f, outB, sp[lf0], {}, 0.0f, f, 1.0f);
                    queue.back().lf = lf0;
                    queue.back().turnLeft = kTurnAngles[turn];
                    CreateTransition(idle, stopIdleReq == IDLE_NONE ? idleReq : stopIdleReq, 0, 0, 0.0f, 0.0f);
                }
                stopping = true;
            } else if (!base) {
                if (!CheckNextAnim(HumanAnim::MOVE, IDLE_NONE, 0.0f, 0.0f, mv[lf0], {})) {
                    ClearTail();
                    QueueAnim(HumanAnim::MOVE, IDLE_NONE, 0.0f, 0.0f, mv[lf0], {}, 0.0f, 1.0f, 1.0f);
                    queue.back().lf = 1 - lf0;
                }
                stopping = false;
            } else {
                if (!CheckNextAnim(HumanAnim::MOVE, IDLE_NONE, 0.0f, 0.0f, mv[lf0], base[lf0])) {
                    ClearTail();
                    QueueAnim(HumanAnim::MOVE, IDLE_NONE, 0.0f, 0.0f, mv[lf0], base[lf0], 1.0f, 1.0f, 1.0f);
                    queue.back().lf = 1 - lf0;
                }
                stopping = false;
            }
            if (stopIdleReq != IDLE_NONE) idleReq = stopIdleReq;
            stopIdleReq = IDLE_NONE;
        }
        // the head and the next node stretch to the path left (at most 10 times)
        if (acc <= 0.05f) return;
        float s = rem / acc;
        if (10.0f < rem / acc) s = 10.0f;
        queue.front().moveScale = s;
        if (queue.size() > 1) std::next(queue.begin())->moveScale = s;
        return;
    }
    // ---- the adjust steps (move kinds 1..3): from an idle or an adjust
    HumanAnim& head = queue.front();
    if (head.mode != HumanAnim::IDLE && head.mode != HumanAnim::ADJUST) return;
    if (head.mode == HumanAnim::ADJUST) {
        requestedDir = moveDir;
        hasRequestedDir = true;
        if (stopIdleReq != IDLE_NONE) idleReq = stopIdleReq;
        stopIdleReq = IDLE_NONE;
    }
    const float tl = std::sqrt(head.transLeft.x * head.transLeft.x + head.transLeft.z * head.transLeft.z);
    const Waypoint& w = path[size_t(curWaypoint)];
    const float vz = w.pos.z - curPos.z, vx = w.pos.x - curPos.x;
    float rem;
    if (moveKind == 3)
        rem = w.dist + std::sqrt(vx * vx + vz * vz);
    else
        rem = std::sqrt(vx * vx + vz * vz);
    float d = SubtractAngles(Zero_atan2(vx, vz), curAngle);
    int k;
    if (d < -2.3561945f || 2.3561945f < d) {
        k = 3;
        d = d + kPi;
    } else if (d < -kQuarterPi) {
        k = 2;
        d = d + kHalfPi;
    } else if (kQuarterPi < d) {
        k = 1;
        d = d - kHalfPi;
    } else {
        k = 0;
    }
    int post = head.idle;
    if (3 < post) post = T.parents[post];
    if (post == IDLE_KNL_RADIO || post == IDLE_STD_RADIO) post = T.parents[post];
    if (post == IDLE_STD_SIGHT) post = IDLE_STD;
    if (post == IDLE_KNL_SIGHT) post = IDLE_KNL;
    const AnimRef* anims = nullptr;
    const float* dists = nullptr;
    if (post == IDLE_STD) {
        anims = T.stdAdjusts[k];
        dists = T.stdAdjustDist[k];
    } else if (post == IDLE_KNL) {
        anims = T.knlAdjusts[k];
        dists = T.knlAdjustDist[k];
    }
    // The original reads its stack copy of the distances uninitialised (and the null adjust table) for the
    // postures that have no adjusts (prone and the others with neither std nor knl as their parent); here those
    // soldiers take no step and settle into their idle
    float acc = tl;
    int best = -1;
    if (anims) {
        const int n = moveKind == 2 ? 1 : 5;
        const int last = n - 1;
        int reps = 0;
        if (dists[last] < rem - tl) {
            do {
                acc = acc + dists[last];
                ++reps;
            } while (dists[last] < rem - acc);
        }
        float bestErr = head.mode != HumanAnim::IDLE ? rem - acc : 100.0f;
        for (int i = 0; i < n; ++i) {
            const float e = std::fabs(dists[i] - (rem - acc));
            if (e < bestErr) {
                bestErr = e;
                best = i;
            }
        }
        if (best != -1) acc = acc + dists[best];
        if (0 < reps) best = last;
    }
    if (best == -1) {
        if (queue.size() < 2 || std::next(queue.begin())->mode != HumanAnim::IDLE) {
            ClearTail();
            CreateTransition(queue.front().idle, idleReq, 0, 0, 0.0f, 0.0f);
        }
    } else {
        const float inB = queue.front().mode == HumanAnim::IDLE ? 1.0f : 0.0f;
        if (!CheckNextAnim(HumanAnim::ADJUST, post, inB, 0.0f, anims[best], {})) {
            ClearTail();
            QueueAnim(HumanAnim::ADJUST, post, inB, 0.0f, anims[best], {}, 0.0f, 1.0f, 1.0f);
        }
        if (moveKind == 3) {
            queue.back().startAngle = 0.0f;
            queue.back().moveAngle = 0.0f;
        } else {
            queue.back().startAngle = d;
            queue.back().moveAngle = kAdjustAngles[k];
        }
    }
    if (0.0f < acc) {
        queue.front().moveScale = rem / acc;
        if (queue.size() > 1) std::next(queue.begin())->moveScale = rem / acc;
    }
    if (!bClearTweaks) return;
    const Vec3 v{w.pos.x - curPos.x, w.pos.y - curPos.y, w.pos.z - curPos.z};
    const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    targetDir = {v.x * inv, v.y * inv, v.z * inv};
    bTurnTweak = true;
    bClearTweaks = false;
    bTargetHead = true;
}

// 0x11dac8: play a trigger for the posture at the tail of the queue. Try the
// adjacent rifle posture, its parent, and then its sighted/unsighted counterpart.
bool CSoldier::TriggerAnimation(int trigger, const Vec3* secondaryTarget) {
    if (!tables || queue.empty()) return false;
    if (trigger == 0x19) {
        if (queue.front().mode != HumanAnim::MOVE || unsigned(moveReq) >= 16u) return false;
        const AnimRef shot = tables->holdTriggers[moveReq];
        if (!shot) return false;
        shootAnim = shot.anim;
        shootTime = 0.0f;
        return true;
    }
    if (unsigned(trigger) >= 24u || IsMoving()) return false;
    const int from = queue.back().idle;
    if (unsigned(from) >= IDLE_COUNT) return false;
    int posture = from;
    const auto& triggers = tables->triggers;
    if (!triggers[posture][trigger]) {
        switch (posture) {
        case IDLE_KNL_RPG: posture = IDLE_KNL_SIGHT_RPG; break;
        case IDLE_KNL_SIGHT_RPG: posture = IDLE_KNL_RPG; break;
        case IDLE_STD_RPG: posture = IDLE_STD_SIGHT_RPG; break;
        case IDLE_STD_SIGHT_RPG: posture = IDLE_STD_RPG; break;
        default: break;
        }
        if (!triggers[posture][trigger]) {
            if (tables->parents[posture] >= 0) posture = tables->parents[posture];
            if (!triggers[posture][trigger] && posture <= IDLE_KNL_SIGHT) posture ^= 1;
        }
        if (!triggers[posture][trigger]) return false;
        CreateTransition(from, posture, 0, 0, 0.0f, kDefaultBlend);
    }
    QueueAnim(HumanAnim::TRIGGER, posture, from == posture ? 1.0f : 0.0f, 0.0f,
              triggers[posture][trigger], {}, 0.0f, 1.0f, 1.0f);
    queue.back().trigger = trigger;
    if (secondaryTarget) queue.back().secondaryTarget = *secondaryTarget;
    CreateTransition(posture, posture, 0, 0, 0.0f, 0.0f);
    return true;
}

void CSoldier::EvaluateBones(const PoseInputs& in, std::vector<BonePose>& pose, std::vector<BonePose>& oldPose) const {
    const SoldierTables& T = *tables;
    const HumanAnim& h = in.head;
    const HumanAnim* next = in.next.anim ? &in.next : nullptr;
    const scene::Animation *tweakA = in.tweakA, *tweakB = in.tweakB, *shootAnim = in.shoot, *hitAnim = in.hit;
    const float tweakT = in.tweakT, tweakBW = in.tweakBW, shootT = in.shootT, hitT = in.hitT;
    const int n = int(set->bones.size());
    if (pose.size() != size_t(n)) pose.resize(size_t(n));
    if (oldPose.size() != size_t(n)) oldPose.resize(size_t(n), BonePose{{0, 0, 0}, {0, 0, 0, 1}});
    for (int i = 1; i < n; ++i) {
        if (in.far && T.lodBones[size_t(i)]) {
            pose[size_t(i)].pos = set->bones[size_t(i)].pos;
            pose[size_t(i)].rot = set->bones[size_t(i)].rot;
            continue;
        }
        Vec3 P;
        Quat R;
        Sample(h, i, h.time / h.duration, &P, &R);
        const int bone = size_t(i) < bones.size() ? bones[size_t(i)] : -1;
        const uint32_t bname = bone >= 0 && world ? set->bones[size_t(i)].nameCrc : 0;  // (SetupBones found it by this)
        const bool grab = bone >= 0 && (bname == kRightGrabBone || bname == kLeftGrabBone);
        if (!grab) {
            if (!in.headTweak && h.mode != HumanAnim::MOVE) {
                if (tweakA) {
                    const scene::AnimTrack& ta = tweakA->tracks[size_t(i)];
                    Vec3 tp = scene::TrackPosition(ta, tweakT);
                    Quat tr = scene::TrackRotation(ta, tweakT);
                    if (tweakB) {
                        const scene::AnimTrack& tb = tweakB->tracks[size_t(i)];
                        const Vec3 bp = scene::TrackPosition(tb, tweakT);
                        const Quat br = scene::TrackRotation(tb, tweakT);
                        tp = Lerp(tp, bp, tweakBW);
                        tr = scene::Interpolate(tr, br, tweakBW);
                    }
                    Vec3 rp;
                    Quat rr;
                    Sample(h, i, 0.0f, &rp, &rr);
                    if (i == 1 && h.mode == HumanAnim::IDLE && 0.0f < h.blend) {
                        const Vec3 p2 = scene::TrackPosition(h.anim2.anim->tracks[size_t(i)], 0.0f);
                        const Vec3 p1 = scene::TrackPosition(h.anim.anim->tracks[size_t(i)], 0.0f);
                        tp.z = tp.z + (p2.z - p1.z) * h.blend;
                        tp.x = tp.x + (p2.x - p1.x) * h.blend;
                        tp.y = tp.y + (p2.y - p1.y) * h.blend;
                    }
                    AddLayer(&P, &R, rp, rr, tp, tr);
                }
            } else if (tweakA) {
                const scene::AnimTrack& ta = tweakA->tracks[size_t(i)];
                AddLayer(&P, &R, scene::TrackPosition(ta, 0.5f), scene::TrackRotation(ta, 0.5f),
                         scene::TrackPosition(ta, tweakT), scene::TrackRotation(ta, tweakT));
            }
        }
        if (shootAnim) {
            const scene::AnimTrack& o = shootAnim->tracks[size_t(i)];
            AddLayer(&P, &R, scene::TrackPosition(o, 0.0f), scene::TrackRotation(o, 0.0f),
                     scene::TrackPosition(o, shootT), scene::TrackRotation(o, shootT));
        }
        if (hitAnim) {
            const scene::AnimTrack& o = hitAnim->tracks[size_t(i)];
            AddLayer(&P, &R, scene::TrackPosition(o, 0.0f), scene::TrackRotation(o, 0.0f),
                     scene::TrackPosition(o, hitT), scene::TrackRotation(o, hitT));
        }
        // the fade in from the saved pose over a quarter of the blend time (or the saved pose follows)
        if (h.inBlend <= 0.0f) {
            oldPose[size_t(i)] = {P, R};
        } else {
            const float f = h.time / (h.inBlend * 0.25f);
            if (f < 1.0f) {
                const BonePose& o = oldPose[size_t(i)];
                const float u = 1.0f - f;
                P = {P.x * f + o.pos.x * u, P.y * f + o.pos.y * u, P.z * f + o.pos.z * u};
                R = scene::Interpolate(o.rot, R, f);
            }
        }
        // the fade out into the next node's first frame
        if (0.0f < h.outBlend && next) {
            const float f = (h.duration - h.time) / (h.outBlend * 0.25f);
            if (f < 1.0f) {
                const scene::AnimTrack& na = next->anim.anim->tracks[size_t(i)];
                Vec3 np;
                Quat nr;
                if (!next->anim2 || next->blend <= 0.0f) {
                    np = scene::TrackPosition(na, 0.0f);
                    nr = scene::TrackRotation(na, 0.0f);
                } else {
                    const scene::AnimTrack& nb = next->anim2.anim->tracks[size_t(i)];
                    const float w = next->blend;
                    const Vec3 a0 = scene::TrackPosition(na, 0.0f);
                    const Vec3 b0 = scene::TrackPosition(nb, 0.0f);
                    np = {a0.x * (1.0f - w) + b0.x * w, a0.y * (1.0f - w) + b0.y * w, a0.z * (1.0f - w) + b0.z * w};
                    nr = scene::Interpolate(scene::TrackRotation(na, 0.0f), scene::TrackRotation(nb, 0.0f), w);
                }
                const float u = 1.0f - f;
                P = {P.x * f + np.x * u, P.y * f + np.y * u, P.z * f + np.z * u};
                R = scene::Interpolate(nr, R, f);
            }
        }
        pose[size_t(i)] = {P, R};
    }

    // ---- the left arm onto the gun: "sld1_lf_wrist_IK" (a child of the gun joint) is the wrist's target; the
    // shoulder and elbow turn in the arm's plane (the law of cosines), then the shoulder turns the plane onto it
    if (T.iIK > 0 && T.iGun > 0 && T.iClav > 0 && T.iShoulder > 0 && T.iElbow > 0 && T.iWrist > 0) {
        Vec3 ik = pose[size_t(T.iIK)].pos;
        if (in.lowGrip) {
            ik.z = ik.z + -0.002f;
            ik = {ik.x + 0.0f, ik.y + -0.035f, ik.z};
        }
        const scene::Mat4 mg = scene::PoseMatrix(pose[size_t(T.iGun)].rot, pose[size_t(T.iGun)].pos);
        const Vec3 w = scene::TransformPoint(ik, mg);
        // into the clavicle's frame: conj(q) v q
        const Quat qc = pose[size_t(T.iClav)].rot;
        const Vec3 v = w - pose[size_t(T.iClav)].pos;
        const Quat tq = Mul(Mul(Conj(qc), Quat{v.x, v.y, v.z, 0.0f}), qc);
        const Vec3 target{tq.x, tq.y, tq.z};
        const scene::Mat4 ms = scene::PoseMatrix(pose[size_t(T.iShoulder)].rot, pose[size_t(T.iShoulder)].pos);
        const scene::Mat4 me = scene::PoseMatrix(pose[size_t(T.iElbow)].rot, pose[size_t(T.iElbow)].pos);
        const scene::Mat4 mes = scene::Mul(me, ms);
        const Vec3 wrist = scene::TransformPoint(pose[size_t(T.iWrist)].pos, mes);
        const Vec3 dw = target - wrist;
        if (0.001f < Len(dw)) {
            const Vec3 S = ms.Row(3), E = mes.Row(3);
            const Vec3 upper = E - S;      // shoulder -> elbow
            const Vec3 fore = wrist - E;   // elbow -> wrist
            const Vec3 reach = wrist - S;  // shoulder -> wrist
            Vec3 nrm{upper.y * fore.z - upper.z * fore.y, upper.z * fore.x - upper.x * fore.z,
                     upper.x * fore.y - upper.y * fore.x};
            {
                const float l = Len(nrm);
                const float inv = l != 0.0f ? 1.0f / l : 0.0f;
                nrm = nrm * inv;
            }
            const float pr = Dot(dw, nrm);
            const Vec3 tPlane = target - nrm * pr;  // the target in the arm's plane
            const Vec3 toT = target - S;
            Vec3 u = tPlane - S;
            {
                const float l = Len(u);
                const float inv = l != 0.0f ? 1.0f / l : 0.0f;
                u = u * inv;
            }
            const float lc = Len(reach);
            float swing = SafeAcos(Dot(reach, u) / lc);
            const float la = Len(upper), lb = Len(fore), lt = Len(toT);
            const float la2 = la * la, lb2 = lb * lb, la2x = la + la, lc2 = lc * lc;
            const float sum = la2 + lb2, den = la2x * lb;
            const float elbowNow = SafeAcos((sum - lc2) / den);
            const float elbowNew = SafeAcos((sum - lt * lt) / den);
            const float shNow = SafeAcos(((la2 + lc2) - lb2) / (la2x * lc));
            const float shNew = SafeAcos(((la2 + lt * lt) - lb2) / (la2x * lt));
            if ((reach.y * u.z - reach.z * u.y) * nrm.x + (reach.z * u.x - reach.x * u.z) * nrm.y +
                    (reach.x * u.y - reach.y * u.x) * nrm.z <
                0.0f)
                swing = -swing;
            // the plane's normal in the shoulder's frame (its matrix's rows)
            const Vec3 nl{Dot(nrm, ms.Row(0)), Dot(nrm, ms.Row(1)), Dot(nrm, ms.Row(2))};
            const float as = ((swing + shNow) - shNew) * 0.5f;
            const float ss = Sin(as), cs = Cos(as);
            Quat& rs = pose[size_t(T.iShoulder)].rot;
            rs = Mul(rs, Quat{nl.x * ss, nl.y * ss, nl.z * ss, cs});
            const float ae = (elbowNow - elbowNew) * 0.5f;
            const float se = Sin(ae), ce = Cos(ae);
            Quat& re = pose[size_t(T.iElbow)].rot;
            re = Mul(re, Quat{nl.x * se, nl.y * se, nl.z * se, ce});
            // out of the plane: the shoulder turns the reach from the in-plane target to the target
            const float off = SafeAcos(Dot(toT, u) / lt);
            if (0.0001f < std::fabs(-off)) {
                Vec3 ax{toT.y * u.z - toT.z * u.y, toT.z * u.x - toT.x * u.z, toT.x * u.y - toT.y * u.x};
                const float l = Len(ax);
                const float inv = l != 0.0f ? 1.0f / l : 0.0f;
                ax = ax * inv;
                const Vec3 al{Dot(ax, ms.Row(0)), Dot(ax, ms.Row(1)), Dot(ax, ms.Row(2))};
                const float ao = -off * 0.5f;
                const float so = Sin(ao), co = Cos(ao);
                rs = Mul(rs, Quat{al.x * so, al.y * so, al.z * so, co});
            }
        }
    }
}

void CSoldier::EvaluateVisualPose() {
    if (!visualDue) return;
    visualDue = false;
    PoseInputs& in = visualInputs;
    for (const scene::Animation** clip : {&in.head.anim.anim, &in.head.anim2.anim, &in.next.anim.anim,
                                          &in.next.anim2.anim, &in.tweakA, &in.tweakB, &in.shoot, &in.hit})
        *clip = set->Visual(*clip);
    EvaluateBones(in, visualPose, oldVisualPose);
}

void CHuman::PrepareDrawing() {
    if (animHead) animHead->PrepareDrawing();
}

// The update has put the simulation's pose into the bones and measured the box around it (UpdateBound), and the scene
// culls the human by that box. One who hangs on another object is drawn with that object.
bool CHuman::OutOfView(scene::Scene& sc) const {
    if (node < 0 || sc.nodes[size_t(node)].parent >= 0) return false;
    scene::SceneObject own;
    own.node = node;
    return !sc.ObjectVisible(own);
}

void CSoldier::PrepareDrawing() {
    EvaluateVisualPose();
    CHuman::PrepareDrawing();
}

void CHuman::EvaluateDrawing() {
    if (animHead) animHead->EvaluateDrawing();
}

void CSoldier::EvaluateDrawing() {
    EvaluateVisualPose();
    CHuman::EvaluateDrawing();
}

void CSoldier::Tick(float dtIn) {
    fsw::profile::Scope timer(fsw::profile::Soldier);
    if (!tables || queue.empty()) return;
    const SoldierTables& T = *tables;
    const float dt = dtIn * timeScale;
    SkipIdles();
    {
        HumanAnim* h = &queue.front();
        const float nt = h->time + dt;
        if (h->mode == HumanAnim::MOVE && h->anim2) h->blend = moveBlend;
        const float dur = h->duration;
        if (nt < dur) {
            ApplyAnimation(nt);
        } else {
            ApplyAnimation(dur);
            h = &queue.front();
            if (h->mode != HumanAnim::DEATH) {
                if (h->mode == HumanAnim::IDLE || h->mode == HumanAnim::CUSTOM_IDLE) {
                    h->inBlend = 0;
                    h->outBlend = 0;
                    h->time = 0;
                } else {
                    RemoveAnim();
                    SkipIdles();
                }
                h = &queue.front();
                if (h->mode == HumanAnim::MOVE && h->anim2) h->blend = moveBlend;
                ApplyAnimation(nt - dur);
            }
        }
    }
    if (carried && carried->carrier == this) carried->UpdateBody(dt);
    HumanAnim& h = queue.front();

    // ---- the aim tweak's targets: the target direction's heading and pitch against the soldier's, +-45 degrees
    float th = 0, tv = 0;
    if (!bClearTweaks) {
        th = Clamp1(SubtractAngles(Zero_atan2(targetDir.x, targetDir.z), curAngle) / kQuarterPi);
        tv = Clamp1(MMI::TrigAsin(targetDir.y) / kQuarterPi);
    }
    const scene::Animation* tweakA = nullptr;  // piVar10
    const scene::Animation* tweakB = nullptr;  // piStack_c0 (blended into A by tweakBW)
    float tweakBW = 0, tweakT = 0;
    const int mode = h.mode;
    if (mode == HumanAnim::TRIGGER || mode == HumanAnim::TURN || mode == HumanAnim::IDLE || mode == HumanAnim::MOVE ||
        mode == HumanAnim::START || mode == HumanAnim::STOP || mode == HumanAnim::ADJUST) {
        float gh = 0, gv = 0;
        if (bHead == bTargetHead) gh = th, gv = tv;
        if (std::fabs(hTweak - gh) < 0.01f && std::fabs(vTweak - gv) < 0.01f && bHead != bTargetHead) {
            bHead = bTargetHead;
            hSpeed = 0;
            vSpeed = 0;
        }
        if (0.001f <= std::fabs(hTweak - gh)) {
            float d = gh - hTweak;
            const float lim = TweakLimit(d);
            hSpeed = hSpeed + dt * 10.0f * tweakSpeed;
            if (lim < hSpeed) hSpeed = lim;
            const float step = hSpeed * dt * tweakSpeed;
            if (d < -step) d = -step;
            if (step < d) d = step;
            hTweak = hTweak + d;
        } else {
            hSpeed = 0;
        }
        if (0.001f <= std::fabs(vTweak - gv)) {
            float d = gv - vTweak;
            const float lim = TweakLimit(d);
            vSpeed = vSpeed + dt * 10.0f * tweakSpeed;
            if (lim < vSpeed) vSpeed = lim;
            const float step = vSpeed * dt * tweakSpeed;
            if (d < -step) d = -step;
            if (step < d) d = step;
            vTweak = vTweak + d;
        } else {
            vSpeed = 0;
        }
        const bool moveV = h.mode == HumanAnim::MOVE && T.moveWeaponTweaksV[moveReq][0][0];
        if (h.mode == HumanAnim::TRIGGER || (h.mode == HumanAnim::MOVE && !T.moveWeaponTweaksV[moveReq][0][0]) ||
            h.mode == HumanAnim::START || h.mode == HumanAnim::STOP) {
            vTweak = 0;
            vSpeed = 0;
        }
        if (moveV) h.blend = 0;
        if (!bHead) {
            if (hTweak != 0.0f || vTweak != 0.0f) {
                tweakT = hTweak * 0.5f + 0.5f;
                if (h.mode == HumanAnim::MOVE) {
                    tweakA = T.moveWeaponTweaks[moveReq].anim;
                    if (vTweak != 0.0f && T.moveWeaponTweaksV[moveReq][0][0]) {
                        h.anim2 = {vTweak < 0.0f ? T.moveWeaponTweaksV[moveReq][0][1 - h.lf].anim
                                                 : T.moveWeaponTweaksV[moveReq][1][1 - h.lf].anim,
                                   0};
                        h.blend = std::fabs(vTweak);
                    }
                } else if (h.mode != HumanAnim::START && h.mode != HumanAnim::STOP && h.mode != HumanAnim::ADJUST &&
                           h.idle != IDLE_NONE) {
                    tweakBW = vTweak;
                    if (tweakBW < 0.0f) {
                        tweakBW = -tweakBW;
                        tweakB = T.weaponTweaks[h.idle][2].anim;
                    } else {
                        tweakB = T.weaponTweaks[h.idle][0].anim;
                    }
                    tweakA = T.weaponTweaks[h.idle][1].anim;
                }
            }
        } else if (hTweak != 0.0f) {
            tweakT = hTweak * 0.5f + 0.5f;
            if (h.mode == HumanAnim::MOVE || h.mode == HumanAnim::START || h.mode == HumanAnim::STOP)
                tweakA = T.moveHeadTweaks[moveReq].anim;
            else if (h.idle != IDLE_NONE)
                tweakA = T.headTweaks[h.idle].anim;
        }
    }
    if (!tweakA && !tweakB) hSpeed = vTweak = hTweak = vSpeed = 0;
    const float shootT = shootAnim ? shootTime / shootAnim->duration : 0.0f;
    const float hitT = hitAnim ? hitTime / hitAnim->duration : 0.0f;

    bool far = false;
    if (gVideoCamera) {
        const Vec3 cam = gVideoCamera->local.Translation();
        const float x = cam.x - lodPos.x, y = cam.y - lodPos.y, z = cam.z - lodPos.z;
        far = kFarDistance < std::sqrt(x * x + y * y + z * z) / gVideoCamera->zoom;
    }

    // ---- the bones (1 .. n - 1; bone 0 is the root motion)
    PoseInputs in;
    in.head = h;
    if (queue.size() > 1) in.next = *std::next(queue.begin());
    in.tweakA = tweakA, in.tweakB = tweakB, in.shoot = shootAnim, in.hit = hitAnim;
    in.tweakT = tweakT, in.tweakBW = tweakBW, in.shootT = shootT, in.hitT = hitT;
    in.far = far, in.headTweak = bHead;
    in.lowGrip = weapons[0] && (weapons[0]->typeCrc == kWeaponLowGrip1 || weapons[0]->typeCrc == kWeaponLowGrip2);
    EvaluateBones(in, pose, oldPose);
    // The installed clips' pose shares the queue clock, the tweak weights and the overlays' timing. Only a picture reads
    // it, or a fade, which starts from it (ApplyAnimation). So one that nobody asked for gives way to the next.
    if (!set->visualClips.empty()) {
        visualInputs = in;
        visualDue = true;
    }

    // ---- the overlays' time
    if (shootAnim) {
        shootTime = shootTime + dt;
        if (shootAnim->duration <= shootTime) shootAnim = nullptr;
    }
    if (hitAnim) {
        hitTime = hitTime + dt;
        if (hitAnim->duration <= hitTime) hitAnim = nullptr;
    }
    // (IsIdle -> ReleaseParts: the weapon parts a reload holds, the weapon task)
    UpdateMove(dt);
}


// ---- the LOD objects, the alpha, the bound (C:/FSW/FSW/Objects/Soldiers/CHuman.cpp)

namespace {

constexpr uint32_t kHiddenFlag = 2;  // ZeroObject +0x1c bit 1 (bit 33 of the +0x18 doubleword)
constexpr float kNearAlpha = 0.2f;   // gp-0x7fc4 (0x70db2c): the alpha near the camera, the least a rising alpha takes

// the hidden bit of a LOD object (none: nothing). UpdateHuman also brings a hidden object's world matrix up to date
// before it shows it (ZeroObject::UpdateWorldMatrix): the port's world matrices are computed when asked for.
void ShowNode(ZeroWorld& w, int n) {
    if (n >= 0) w.NodeAt(n).flags &= ~kHiddenFlag;
}
void HideNode(ZeroWorld& w, int n) {
    if (n >= 0) w.NodeAt(n).flags |= kHiddenFlag;
}

// clamp<float> 0x487ba8: below lo lo, above hi hi
float ClampF(float v, float lo, float hi) { return lo <= v ? (v <= hi ? v : hi) : lo; }

// ZeroPointRayDistance 0x423298: the point of the segment a..b closest to p
Vec3 PointSegmentClosest(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const float dd = d.x * d.x + d.y * d.y + d.z * d.z;
    const float t = d.x * (p.x - a.x) + d.y * (p.y - a.y) + d.z * (p.z - a.z);
    if (t < 0.0f) return a;
    if (dd < t) return b;
    const float f = t / dd;
    return {a.x + d.x * f, a.y + d.y * f, a.z + d.z * f};
}

}  // namespace

bool CHuman::s_noTransparencies = false;

float HumanAlphaStep(float alpha, float target, float dt) {
    if (target < alpha)
        alpha = ClampF(alpha - (dt + dt), target, 1.0f);
    else if (alpha < target)
        alpha = ClampF(alpha + dt + dt, kNearAlpha, target);
    if (alpha < 0.0001f) return 0.0f;
    return 1.0f < alpha ? 1.0f : alpha;
}

void CHuman::SetupHeadsAndWeaponLods(ZeroWorld& w) {
    headLods[0] = w.Find(node, CalcStrID("us01_lod1_head"));
    headLods[1] = w.Find(node, CalcStrID("us01_lod2_head"));
    headLods[2] = w.Find(node, CalcStrID("us01_lod3_head"));
    if (headLods[0] >= 0 || headLods[1] >= 0 || headLods[2] >= 0) hasHeadLods = true;
    headShadowLods[0] = w.Find(node, CalcStrID("lod1_head_shadow"));
    headShadowLods[1] = w.Find(node, CalcStrID("lod2_head_shadow"));
    headShadowLods[2] = w.Find(node, CalcStrID("lod3_head_shadow"));
    if (headShadowLods[0] >= 0 || headShadowLods[1] >= 0 || headShadowLods[2] >= 0) {
        hasHeadShadowLods = true;
        if (headShadowLods[1] < 0) headShadowLods[1] = headShadowLods[0];
        if (headShadowLods[2] < 0) headShadowLods[2] = headShadowLods[1];
    }
    if (headShadowLods[0] < 0) headShadowLods[0] = w.Find(node, CalcStrID("head_shadow"));
    helmet = w.Find(node, CalcStrID("us01_lod1_helmet"));
    if (helmet >= 0) hasHelmet = true;
    gunLods[0] = w.Find(node, CalcStrID("gun_lod1"));
    gunLods[1] = w.Find(node, CalcStrID("gun_lod2"));
    if (gunLods[0] >= 0 && gunLods[1] >= 0) hasGunLods = true;
}

void CHuman::UpdateHead(float dt) {
    if (bodyState > 3) dt = 0;
    if (animHead) animHead->Update(dt, alpha < 1.0f);
}

void CHuman::UpdateAlpha(float dt) {
    // 0x109288 checks GetTeam (+0x124) before proximity or visibility flags.
    if (aiSoldier && aiSoldier->side == 0 && aiSoldier->ActiveTeam() &&
        CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::Cloak)) {
        alpha = 0.2f;
        return;
    }
    ZeroWorld& w = *world;
    float target = (w.NodeAt(node).flags & kHiddenFlag) ? 0.0f : CalcCameraProximity();
    if (s_noTransparencies) {
        target = 1.0f;
        alpha = 1.0f;
    }
    alpha = HumanAlphaStep(alpha, target, dt);
    if (alpha == 0.0f)
        w.NodeAt(node).flags |= kHiddenFlag;
    else
        w.NodeAt(node).flags &= ~kHiddenFlag;
}

float CHuman::CalcCameraProximity() const {
    ZeroWorld& w = *world;
    // the active camera's world matrix (CCameraManagerImp::GetWorldMatrix(GetActiveCamID()))
    CCameraManager* cm = CCameraManager::Get();
    const CCamera* c = cm->GetCamera(cm->Active());
    if (!c) return 1.0f;
    const Vec3 cam = c->GetWorldMatrix().Translation();
    const Vec3 pos = w.World(node).Translation();
    const scene::Node& n = w.NodeAt(node);
    const Vec3 d{cam.x - pos.x, cam.y - pos.y, cam.z - pos.z};
    if (n.radius < std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z)) return 1.0f;
    float p = 1.0f;
    for (const CollBone& b : collBones) {
        if (b.a < 0 || b.b < 0) continue;
        const Vec3 q = PointSegmentClosest(cam, w.World(b.a).Translation(), w.World(b.b).Translation());
        const Vec3 e{cam.x - q.x, cam.y - q.y, cam.z - q.z};
        const float e2 = e.x * e.x + e.y * e.y + e.z * e.z;
        const float v = (e2 * (1.0f / std::sqrt(e2))) / (b.radius * 3.0f);
        if (v < p) p = v;
    }
    if (p < 1.0f) p = kNearAlpha;
    return p;
}

// 0x30f410 (the bone ends are the world matrices' translations; the original caches them once per frame)
bool CHuman::TraceLine(const Vec3& from, const Vec3& to, Vec3& hit, float& fraction, const CollBone** bone) const {
    ZeroWorld& w = *world;
    auto ends = [&](const CollBone& b, Vec3& p, Vec3& q) {
        if (b.a < 0 || b.b < 0) return false;
        p = w.World(b.a).Translation();
        q = w.World(b.b).Translation();
        return true;
    };
    Vec3 p, q, onBone, onRay;
    if (!ends(collBones[0], p, q)) return false;
    ZeroRayRayDistance(p, q, from, to, onBone, onRay);
    const Vec3 gap0 = onBone - onRay;
    // (+0x110 of the CCFSoldierPhysics: the same 0.3 as entry 0's radius)
    if (!(std::sqrt(scene::Dot(gap0, gap0)) < collBones[0].radius)) return false;
    bool found = false;
    float nearest = std::numeric_limits<float>::max();  // DAT_0070f528
    const Vec3 seg = to - from;
    const float segLen = std::sqrt(scene::Dot(seg, seg));
    for (int i = 1; i < 11; ++i) {
        const CollBone& b = collBones[i];
        if (!ends(b, p, q)) continue;
        ZeroRayRayDistance(p, q, from, to, onBone, onRay);
        const Vec3 gap = onBone - onRay;
        if (!(std::sqrt(scene::Dot(gap, gap)) < b.radius)) continue;
        // (the original measures from the point on the bone, not the one on the ray)
        const Vec3 along = onBone - from;
        const float f = std::sqrt(scene::Dot(along, along)) / segLen;
        if (!(f < nearest)) continue;
        hit = from + seg * f;
        nearest = f;
        found = true;
        if (bone) *bone = &b;
    }
    if (found) fraction = nearest;
    return found;
}

void CHuman::UpdateBound() {
    ZeroWorld& w = *world;
    const scene::Mat4& m = w.World(node);
    const Vec3 o = m.Translation();
    float ex = 0, ey = 0, ez = 0;
    for (int e : effectors) {
        if (e < 0) continue;
        const Vec3 p = w.World(e).Translation();
        const Vec3 v{p.x - o.x, p.y - o.y, p.z - o.z};
        // ZeroMatrix::UnrotateVector: the vector in the human's axes
        const float lx = v.x * m.m[0][0] + v.y * m.m[0][1] + v.z * m.m[0][2];
        const float ly = v.x * m.m[1][0] + v.y * m.m[1][1] + v.z * m.m[1][2];
        const float lz = v.x * m.m[2][0] + v.y * m.m[2][1] + v.z * m.m[2][2];
        ex = std::max(ex, std::fabs(lx + lx));
        ey = std::max(ey, std::fabs(ly * 1.1f));
        ez = std::max(ez, std::fabs(lz * 1.3f));
    }
    scene::Node& n = w.NodeAt(node);
    n.dims[0] = ex, n.dims[1] = ey, n.dims[2] = ez;
    n.radius = std::sqrt(ex * ex + ey * ey + ez * ez);
}

void CHuman::UpdateHuman(float dt, bool update) {
    ZeroWorld& w = *world;
    if (update) ApplyPose(w);  // CAnimObject::Update
    UpdateHead(dt);
    UpdateAlpha(dt);
    const bool shadowMission = gMissionIndex - 8u < 3u;
    float far0 = 3.0f, far1 = 6.0f, gunFar = 2.0f;
    if (lod < 2) far1 = 6.5f;
    if (lod < 1) far0 = 3.5f;
    if (gunLod < 1) gunFar = 2.5f;
    // (a cinematic running (CCinematicManager +0x40, !IsDone): the cinematics task; none here)
    const CSceneManager* sm = CSceneManager::Get();
    if (sm->farLods) far0 = 3e6f, far1 = 6e6f, gunFar = 2e6f;
    // QoL options (game/pc_options.h): Character detail Highest = these far distances always; the PC's Low
    // (CSettings +0x260 == 0) and Shadows Low (+0x25c == 1) below
    const PcOptions& opt = Options();
    if (opt.characterDetail == CharacterDetail::Highest) far0 = 3e6f, far1 = 6e6f, gunFar = 2e6f;
    const bool lowShadows = shadowMission || opt.shadows == ShadowDetail::Low;
    if (hasBodyLods) {
        if (!sm->allLods) {
            float dist = 0;
            if (gVideoCamera) {
                const Vec3 cam = gVideoCamera->local.Translation();
                const float x = cam.x - lodPos.x, y = cam.y - lodPos.y, z = cam.z - lodPos.z;
                dist = std::sqrt(x * x + y * y + z * z) / gVideoCamera->zoom;
            }
            if (opt.characterDetail == CharacterDetail::Low) dist = 1e30f;  // (the PC's Low: the far LODs)
            if (dist < far0) {
                lod = 0;
                ShowNode(w, bodyLods[0]), HideNode(w, bodyLods[1]), HideNode(w, bodyLods[2]);
                if (hasShadowLods) ShowNode(w, shadowLods[0]), HideNode(w, shadowLods[1]);
                if (hasHeadLods) ShowNode(w, headLods[0]), HideNode(w, headLods[1]), HideNode(w, headLods[2]);
                if (hasHeadShadowLods)
                    HideNode(w, headShadowLods[1]), HideNode(w, headShadowLods[2]), ShowNode(w, headShadowLods[0]);
                if (hasHelmet) ShowNode(w, helmet);
            } else if (dist < far1) {
                lod = 1;
                // no second body LOD: the first stays
                const bool keep = bodyLods[0] >= 0 && bodyLods[1] < 0 && bodyLods[2] >= 0;
                if (keep)
                    ShowNode(w, bodyLods[0]), HideNode(w, bodyLods[2]);
                else
                    HideNode(w, bodyLods[0]), ShowNode(w, bodyLods[1]), HideNode(w, bodyLods[2]);
                if (hasShadowLods) HideNode(w, shadowLods[0]), ShowNode(w, shadowLods[1]);
                if (hasHeadLods) {
                    if (keep)
                        ShowNode(w, headLods[0]), HideNode(w, headLods[2]);
                    else
                        HideNode(w, headLods[0]), ShowNode(w, headLods[1]), HideNode(w, headLods[2]);
                }
                if (hasHeadShadowLods) {
                    if (keep)
                        HideNode(w, headShadowLods[2]), ShowNode(w, headShadowLods[0]);
                    else
                        HideNode(w, headShadowLods[0]), HideNode(w, headShadowLods[2]), ShowNode(w, headShadowLods[1]);
                }
                if (hasHelmet) HideNode(w, helmet);
            } else {
                lod = 2;
                HideNode(w, bodyLods[0]), HideNode(w, bodyLods[1]), ShowNode(w, bodyLods[2]);
                if (hasShadowLods) HideNode(w, shadowLods[0]), ShowNode(w, shadowLods[1]);
                if (hasHeadLods) HideNode(w, headLods[0]), HideNode(w, headLods[1]), ShowNode(w, headLods[2]);
                if (hasHeadShadowLods)
                    HideNode(w, headShadowLods[0]), HideNode(w, headShadowLods[1]), ShowNode(w, headShadowLods[2]);
                if (hasHelmet) HideNode(w, helmet);
            }
            if (hasGunLods) {
                if (dist < gunFar)
                    gunLod = 0, ShowNode(w, gunLods[0]), HideNode(w, gunLods[1]);
                else
                    gunLod = 1, HideNode(w, gunLods[0]), ShowNode(w, gunLods[1]);
            }
            if (hasShadowLods && lowShadows) HideNode(w, shadowLods[0]), ShowNode(w, shadowLods[1]);
            if (hasHeadShadowLods && lowShadows)
                HideNode(w, headShadowLods[0]), HideNode(w, headShadowLods[1]), ShowNode(w, headShadowLods[2]);
            // the original then shows the second gun LOD whatever the distance (0x10a128: outside the mission test
            // above; +0x1ac keeps the distance's choice): the far gun is the one drawn (mout1 states: gun_lod1
            // hidden at every gun LOD)
            if (hasGunLods) HideNode(w, gunLods[0]), ShowNode(w, gunLods[1]);
        } else {
            ShowNode(w, bodyLods[0]), ShowNode(w, bodyLods[1]), ShowNode(w, bodyLods[2]);
            if (hasShadowLods) ShowNode(w, shadowLods[0]), ShowNode(w, shadowLods[1]);
            if (hasHeadLods) ShowNode(w, headLods[0]), ShowNode(w, headLods[1]), ShowNode(w, headLods[2]);
            if (hasHeadShadowLods) ShowNode(w, headShadowLods[0]), ShowNode(w, headShadowLods[1]);
            if (hasHelmet) ShowNode(w, helmet);
        }
    }
    if (AISide() != 0 && gMissionIndex == 10) {
        HideNode(w, headShadowLods[0]), HideNode(w, headShadowLods[1]), HideNode(w, headShadowLods[2]);
        HideNode(w, shadowLods[0]), HideNode(w, shadowLods[1]);
        if (hasGunLods) HideNode(w, gunLods[0]), ShowNode(w, gunLods[1]);
    }
}


// ---- CAnimHead (C:/FSW/FSW/Objects/Soldiers/CHuman.cpp: the head's own animation)

namespace {

// InitTables 0x104e60 (from the first head's set; FindBone / FindAnim 0x104df0 / 0x104d80 by CalcStrCRC): the bone
// types (s_BoneTypes: 1 mouth, 2 expression, 3 eyes, 4 lids, else 0: the base pose), s_EyeBones (the eyes, the lids),
// s_Animations (the visemes MM OO FF TT SH EE EH AH OH, basepose twice, happy angry scared left / right spock), the
// eye tweaks up / down and the blink. The original builds them once per program run (gp-0x7fd8); a level is a new
// run there (the reboot between levels), the port builds them for the first head of a level (SetHeadTablesDirty).
struct HeadTables {
    const scene::AnimationSet* set = nullptr;
    std::vector<int> boneTypes;
    int eyeBones[4] = {-1, -1, -1, -1};
    const scene::Animation* anims[16] = {};
    const scene::Animation *eyeUp = nullptr, *eyeDown = nullptr, *blink = nullptr;
    bool complete = false;  // each of these clips is there and moves every bone
};
HeadTables gHead;

void InitHeadTables(const scene::AnimationSet& set) {
    HeadTables& T = gHead;
    T = HeadTables{};
    T.set = &set;
    T.boneTypes.assign(set.bones.size(), 0);
    auto bone = [&](const char* name) {
        const uint32_t c = CalcStrCRC(name);
        for (size_t i = 0; i < set.bones.size(); ++i)
            if (set.bones[i].nameCrc == c) return int(i);
        return -1;
    };
    auto type = [&](const char* name, int t) {
        const int b = bone(name);
        if (b >= 0) T.boneTypes[size_t(b)] = t;
        return b;
    };
    auto anim = [&](const char* name) -> const scene::Animation* {
        const int i = set.Find(CalcStrCRC(name));
        return i >= 0 ? &set.anims[size_t(i)] : nullptr;
    };
    for (const char* n : {"sld1_ct_jaw_E3", "sld1_ct_lipLow_lf", "sld1_ct_lipLow_rt", "sld1_ct_lipUp_lf", "sld1_ct_lipUp_rt"})
        type(n, 1);
    for (const char* n : {"sld1_ct_brow_lf", "sld1_ct_brow_rt", "sld1_ct_cheek_lf", "sld1_ct_cheek_rt"}) type(n, 2);
    T.eyeBones[0] = type("sld1_ct_eye_lf", 3);
    T.eyeBones[1] = type("sld1_ct_eye_rt", 3);
    T.eyeBones[2] = type("sld1_ct_lid_lf", 4);
    T.eyeBones[3] = type("sld1_ct_lid_rt", 4);
    static const char* const kAnims[16] = {
        "sld1_head_MM", "sld1_head_OO", "sld1_head_FF", "sld1_head_TT", "sld1_head_SH", "sld1_head_EE",
        "sld1_head_EH", "sld1_head_AH", "sld1_head_OH", "sld1_head_basepose", "sld1_head_basepose", "sld1_head_happy",
        "sld1_head_angry", "sld1_head_scared", "sld1_head_left_spock", "sld1_head_right_spock"};
    for (int i = 0; i < 16; ++i) T.anims[i] = anim(kAnims[i]);
    T.eyeUp = anim("sld1_head_eyes_tweakUP");
    T.eyeDown = anim("sld1_head_eyes_tweakDOWN");
    T.blink = anim("sld1_head_eyelid_tweak");
    T.complete = true;
    auto moves = [&](const scene::Animation* a) { return a && a->tracks.size() >= set.bones.size(); };
    for (const auto* a : T.anims) T.complete = T.complete && moves(a);
    for (const auto* a : {T.eyeUp, T.eyeDown, T.blink}) T.complete = T.complete && moves(a);
}

// the lip data (LoadLipData 0x105158: "<language>.lip" copied into the level's buffer): s32 count, count records of
// 0xc (u16 id, u16 length in 1/100 s, u16 mouth keys, u16 expression keys, u32 offset into the keyframes), then the
// keyframes (4 bytes: s8 the s_Animations index (-1 ends a list), s8 the animation's time in 1/100, s16 the key's
// time in 1/100 s): the mouth keys, the expression keys, then the subtitle text
std::vector<uint8_t> gLip;
int gLipLanguage = 0;
bool gLipXbox = false;
uint32_t Rd16(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8); }
uint32_t Rd32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }

int LipCount() { return gLip.size() >= 4 ? int(Rd32(gLip.data())) : 0; }
const uint8_t* LipRecord(int i) { return gLip.data() + 4 + size_t(i) * 0xc; }
const uint8_t* LipKeys() { return gLip.data() + 4 + size_t(LipCount()) * 0xc; }

}  // namespace

void SetHeadTablesDirty() { gHead = {}; }

int SubtitleLanguage() { return gLipLanguage; }
bool SubtitlesXbox() { return gLipXbox; }

void LoadLipData(const uint8_t* data, size_t size, int language, bool xbox) {
    gLipLanguage = language, gLipXbox = xbox;
    gLip = std::vector<uint8_t>(data, data + size);
    if (size < 4 || size < 4 + size_t(LipCount()) * 0xc) gLip.clear();
}

// 0x106000. The UTF-16 string follows both key lists within a lip record.
std::u16string GetSubtitleText(int soundIndex) {
    return SubtitleFromLip(gLip.data(),gLip.size(),soundIndex);
}

std::u16string SubtitleFromLip(const uint8_t* data,size_t size,int soundIndex) {
    if (!data || size<4) return {};
    size_t count=Rd32(data);
    if (count>(size-4)/12) return {};
    size_t base=4+12*count;
    for (size_t i=0;i<count;++i) {
        auto record=data+4+12*i;
        if (Rd16(record)!=uint32_t(soundIndex)) continue;
        size_t start=Rd32(record+8);
        size_t keys=4*(Rd16(record+4)+Rd16(record+6));
        if (start>size-base || keys>size-base-start) return {};
        size_t offset=base+start+keys;
        size_t end=size;
        if (i+1<count) {
            size_t next=Rd32(record+20);
            if (next>start && next<size-base) end=base+next;
        }
        std::u16string text;
        for (; offset + 2 <= end; offset += 2) {
            const auto c = char16_t(Rd16(data + offset));
            if (!c) return text;
            text.push_back(c);
        }
        break;
    }
    return {};
}

HeadKey EvalHeadKeys(const uint8_t* k, int cs) {
    HeadKey r;
    if (int8_t(k[0]) == -1) return r;
    const uint8_t* p = k;
    int w;
    auto s16 = [](const uint8_t* q) { return int(int16_t(uint16_t(q[0] | q[1] << 8))); };
    if (int8_t(p[4]) == -1) {
        w = int8_t(p[1]);
    } else {
        int t0 = s16(p + 2);
        for (;;) {
            if (t0 <= cs && cs <= s16(p + 6)) {
                w = int8_t(p[1]);
                goto found;
            }
            if (int8_t(p[8]) == -1) break;
            t0 = s16(p + 6);
            p += 4;
        }
        w = int8_t(p[5]);
        p += 4;
    }
found:
    r.a = int8_t(p[0]);
    r.ta = r.tb = float(w) / 100.0f;
    if (int8_t(p[4]) != -1) {
        const int t0 = s16(p + 2), t1 = s16(p + 6);
        if (t0 < t1) {
            r.b = int8_t(p[4]);
            r.tb = float(int(int8_t(p[5]))) / 100.0f;
            r.blend = float(cs - t0) / float(t1 - t0);
        }
    }
    return r;
}

int CAnimHead::LipRecordId() const {
    return lipAnim >= 0 && lipAnim < LipCount() ? int(Rd16(LipRecord(lipAnim))) : -1;
}

// CAnimHead::PlayAnimation 0x105f88: the lip record with this id restarts the lip time; returns its length in seconds.
float CAnimHead::PlayAnimation(int id) {
    for (int i = 0; i < LipCount(); ++i) {
        const uint8_t* r = LipRecord(i);
        if (Rd16(r) == uint32_t(id)) {
            lipTime = 0;
            lipAnim = i;
            return float(Rd16(r + 2)) / 100.0f;
        }
    }
    return 0.0f;
}

void CAnimHead::Update(float dt, bool hideEyes) {
    if (!set) return;
    if (gHead.set != set) InitHeadTables(*set);
    // A bone that a clip leaves out keeps its last pose, so then no update may be passed over.
    if (due && !gHead.complete) PrepareDrawing();
    lipDrawn = -1;
    if (lipAnim >= 0) {
        lipTime = lipTime + dt;
        const int cs = int(lipTime * 100.0f);
        if (cs < int(Rd16(LipRecord(lipAnim) + 2)))
            lipDrawn = lipAnim, lipTick = cs;
        else
            lipAnim = -1;
    }
    blinkTimer = blinkTimer - dt;
    float bt = 0.0f;
    if (blinkTimer < -0.12f)
        blinkTimer = CRandomManager::Get()->GetEffectsRand()->GetRandFloat() * 7.0f + 1.0f;
    else if (blinkTimer < -0.07f)
        bt = (blinkTimer + 0.12f) / 0.049999997f;
    else if (blinkTimer < -0.05f)
        bt = 1.0f;
    else if (blinkTimer < 0.0f)
        bt = -blinkTimer / 0.05f;
    lids = bt;
    eyesHidden = hideEyes;
    due = true;
}

void CAnimHead::EvaluateDrawing() {
    if (!due || gHead.set != set) return;
    due = false;
    evaluated = true;
    const HeadTables& T = gHead;
    auto anim = [&](int i) { return i >= 0 && i < 16 ? T.anims[i] : nullptr; };
    HeadKey mouth, expr;
    if (lipDrawn >= 0 && lipDrawn < LipCount()) {
        const uint8_t* r = LipRecord(lipDrawn);
        const uint8_t* k = LipKeys() + Rd32(r + 8);
        mouth = EvalHeadKeys(k, lipTick);
        expr = EvalHeadKeys(k + size_t(Rd16(r + 4)) * 4, lipTick);
    }
    const float bt = lids;
    constexpr float kEyeLook = 0.5f;  // the eyes' blend between the up / down tweaks (fixed in this build)
    const int n = int(set->bones.size());
    if (pose.size() != size_t(n)) pose.resize(size_t(n));
    auto sample = [&](const scene::Animation* a, int i, float t, BonePose* p) {
        if (!a || size_t(i) >= a->tracks.size()) return false;
        p->pos = scene::TrackPosition(a->tracks[size_t(i)], t);
        p->rot = scene::TrackRotation(a->tracks[size_t(i)], t);
        return true;
    };
    auto blendIn = [&](BonePose* p, const BonePose& q, float b) {
        const float u = 1.0f - b;
        p->pos = {p->pos.x * u + q.pos.x * b, p->pos.y * u + q.pos.y * b, p->pos.z * u + q.pos.z * b};
        p->rot = scene::Interpolate(p->rot, q.rot, b);
    };
    for (int i = 0; i < n; ++i) {
        const int type = size_t(i) < T.boneTypes.size() ? T.boneTypes[size_t(i)] : 0;
        BonePose p = pose[size_t(i)], q;
        const HeadKey* key = (type == 1 && anim(mouth.a)) ? &mouth : (type == 2 && anim(expr.a)) ? &expr : nullptr;
        if (key) {
            sample(anim(key->a), i, key->ta, &p);
            if (anim(key->b) && sample(anim(key->b), i, key->tb, &q)) blendIn(&p, q, key->blend);
        } else if (type == 3) {
            sample(T.eyeUp, i, 0.5f, &p);
            sample(T.eyeDown, i, 0.5f, &q);
            const float u = 1.0f - kEyeLook;
            p.pos = {p.pos.x * u + q.pos.x * kEyeLook, p.pos.y * u + q.pos.y * kEyeLook, p.pos.z * u + q.pos.z * kEyeLook};
            p.rot = scene::Interpolate(p.rot, q.rot, 0.5f);
        } else if (type == 4) {
            sample(T.blink, i, bt, &p);
        } else {
            sample(T.anims[10], i, 0.0f, &p);
        }
        pose[size_t(i)] = p;
    }
    // drawn transparent (alpha below 1): the eyes and lids far below
    if (eyesHidden)
        for (int b : T.eyeBones)
            if (b >= 0 && b < n) pose[size_t(b)].pos.y = -1000000.0f;
}

void CAnimHead::PrepareDrawing() {
    if (due && gHead.set != set) InitHeadTables(*set);
    EvaluateDrawing();
    if (!std::exchange(evaluated, false)) return;
    // (Scene::ApplyPose leaves out bone 0, and those that have not moved)
    if (!pose.empty() && !bones.empty() && bones[0] >= 0) {
        const scene::Mat4 root = scene::PoseMatrix(pose[0].rot, pose[0].pos);
        if (std::memcmp(&world->NodeAt(bones[0]).local, &root, sizeof root)) world->SetLocal(bones[0], root);
    }
    world->Scene().ApplyPose(bones, pose);
}

}  // namespace fsw::game
