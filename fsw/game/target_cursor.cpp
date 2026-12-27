#include "game/target_cursor.h"
#include "scene/det_math.h"

#include "game/players.h"
#include "game/kbm_input.h"

#include <algorithm>
#include <cmath>
#include "game/zero_world.h"

#include "game/ai.h"
#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "game/hud_widgets.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/point.h"
#include "render/stereo.h"
#include "interface/crc.h"

namespace fsw::game {

using scene::Vec3;

namespace {
// The HUD table's target cursor floats (THUDConfigFloat at DAT_00724f64 + offset)
float Hf(int offset) { return HUDConfig().floats[offset / 4]; }

// DetermineSideOffset's .sdata constants (0x70e8ec / 0x70e8f0 / 0x70e8f4) and s_TargetDist 0x70e5d0
constexpr float kSideRayUp = 0.0f, kSideRayAhead = 2.0f, kSideRaySide = 1.5f;
constexpr float kTargetDist = 50.0f;
constexpr float kTwoPi = 6.2831855f;

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Mul(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
using scene::Dot;
using scene::Cross;  // the VU0 outer product pair (vopmula a, b; vopmsub b, a): a x b
// ZeroVector4::Scale(1 / sqrt(x^2 + y^2 + z^2)) (no zero test, as the original)
Vec3 Normalise(const Vec3& v) { return Mul(v, 1.0f / std::sqrt(Dot(v, v))); }

// AngleNormalize 0x15cf68
void AngleNormalize(float* a) { *a = *a - std::floor(*a / kTwoPi) * kTwoPi; }

const scene::Mat4* MainCameraMatrix() {
    CCamera* c = CCameraManager::Get()->GetCamera(kCamMain);
    return c ? &c->GetWorldMatrix() : nullptr;
}
}  // namespace

scene::Vec3 SoldierEyePos(const CAISoldier* s) {
    if (!s || (!s->human && !s->body)) return {};
    // (+0x60 bit 34, a virtual soldier: its +0x16c position; none in this build's levels)
    const Vec3 head = (s->body ? s->body : s->human)->GetHeadPos();
    return {head.x, s->GetFeetPos().y + 1.9f, head.z};
}

// 0x20ba50: created on first use and Cleared
CTargetCursor* CTargetCursor::Get() {
    static CTargetCursor* c = [] {
        static CTargetCursor inst[2];
        for (auto& cursor : inst) cursor.Clear();
        return inst;
    }();
    return &c[coop::Index()];
}

void CTargetCursor::Clear() {
    rows[0] = {1, 0, 0};
    rows[1] = {0, 1, 0};
    rows[2] = {0, 0, 1};
    origin = {0, 0, 0};
    kind = 0;
    active = false;
    SetState(0);
    alpha = yaw = pitch = 0;
    trailTime = trailAngle = 0;
    ResetTrail();
    eye = {0, 0, 0};
    zoom = false;
    sideOffset = 0;
    box = CTargetBoxInfo{};
    box.dir = {1, 0, 0};
    box.corners[0] = {1, 1, -1};
    box.corners[1] = {1, 1, 1};
    box.corners[2] = {1, -1, -1};
    box.corners[3] = {1, -1, 1};
    box.cosine = 1.0f;
}

int CTargetCursor::State() const { return CameraInput().targetCursorState; }
void CTargetCursor::SetState(int s) { CameraInput().targetCursorState = s; }

void CTargetCursor::SetActiveState(bool on) {
    if (active == on) return;
    active = on;
    CameraInput().targetCursorActive = on;
    if (on) {
        kind = 0;
        SetState(1);
        DetermineSideOffset();
        UpdateMat();
        UpdateTargetBoxInfo();
        ResetTrail();
    } else {
        SetState(0);
    }
}

void CTargetCursor::DetermineSideOffset() {
    const float s = scene::det::Sin(yaw), c = scene::det::Cos(yaw);
    const Vec3 fwd{c, 0.0f, s}, side{-s, 0.0f, c};
    const Vec3 from{eye.x, eye.y + kSideRayUp, eye.z};
    Vec3 hit, normal;
    const bool l = CPhysicsManager::TraceLine(from, Add(Add(from, Mul(fwd, kSideRayAhead)), Mul(side, kSideRaySide)),
                                              &hit, &normal, false, false);
    const bool r = CPhysicsManager::TraceLine(from, Sub(Add(from, Mul(fwd, kSideRayAhead)), Mul(side, kSideRaySide)),
                                              &hit, &normal, false, false);
    if (l == r) sideOffset = 0;
    else sideOffset = l ? -1 : 1;
}

void CTargetCursor::UpdateMat() {
    const float sp = scene::det::Sin(pitch), cp = scene::det::Cos(pitch), sy = scene::det::Sin(yaw), cy = scene::det::Cos(yaw);
    const Vec3 fwd{cp * cy, sp, cp * sy};
    const Vec3 up{0, 1, 0};
    Vec3 side = Cross(fwd, up);
    // the origin moved sideways (the side vector flattened and normalised) by the side offset x table [0x104]
    Vec3 o = eye;
    {
        const float l = std::sqrt(side.x * side.x + side.z * side.z);
        const float inv = l != 0.0f ? 1.0f / l : 0.0f;
        const float k = Hf(0x104);
        if (sideOffset == -1) o = {o.x - side.x * inv * k, o.y - k * 0.0f, o.z - side.z * inv * k};
        else if (sideOffset == 1) o = {o.x + side.x * inv * k, o.y + k * 0.0f, o.z + side.z * inv * k};
    }
    const Vec3 f = Normalise(fwd);
    if (side.x == 0.0f && side.y == 0.0f && side.z == 0.0f) {
        side = Cross(fwd, Vec3{0.1f, 1.0f, 0.0f});
        if (side.x == 0.0f && side.y == 0.0f && side.z == 0.0f) side = Cross(fwd, Vec3{0.1f, 1.1f, 0.0f});
    }
    side = Normalise(side);
    rows[0] = f;
    rows[1] = Cross(side, f);
    rows[2] = side;
    origin = o;
}

float CTargetCursor::GetConeWidth() const {
    switch (kind) {
    case 0: return zoom ? Hf(0xe0) : Hf(0xdc);
    case 2: return zoom ? Hf(0xe8) : Hf(0xe4);
    case 7: return Hf(0xf4);
    default: return zoom ? Hf(0xf0) : Hf(0xec);
    }
}

void CTargetCursor::UpdateTargetBoxInfo() {
    box.pos = origin;
    box.dir = rows[0];
    const float w = GetConeWidth();
    const Vec3 sw = Mul(rows[2], w), uw = Mul(rows[1], w);
    box.corners[0] = Normalise(Add(Sub(rows[0], sw), uw));
    box.corners[1] = Normalise(Add(Add(rows[0], sw), uw));
    box.corners[2] = Normalise(Sub(Sub(rows[0], sw), uw));
    box.corners[3] = Normalise(Sub(Add(rows[0], sw), uw));
    if (const CAISoldier* v = CHUDCmd::Get()->viewed) box.viewerPos = v->GetWorldPos();
    if (const scene::Mat4* m = MainCameraMatrix()) box.cameraPos = m->Translation();
    box.cosine = 1.0f / std::sqrt(w * w + 1.0f);
}

scene::Vec3 CTargetCursor::GetTargetPos() const { return Add(box.pos, Mul(box.dir, kTargetDist)); }

void CTargetCursor::HandleAxes(float x, float y, float dt) {
    float sx = x, sy = y;
    const bool ax = DeadzoneHelper(&sx), ay = DeadzoneHelper(&sy);
    if (State() != 2 && (ax || ay)) {
        const scene::Mat4* cm = MainCameraMatrix();
        if (State() == 3 && cm) {
            const Vec3 c0 = cm->Row(0);
            if (Dot(rows[0], c0) < (zoom ? Hf(0xbc) : Hf(0xb8))) {
                yaw = Zero_atan2(c0.z, c0.x);
                pitch = Zero_atan2(c0.y, float(scene::det::Hypot(double(c0.x), double(c0.z))));
                ResetTrail();
            }
            SetState(1);
        }
        const float zf = (CCameraManager::Get()->Main()->flags >> 3) & 1 ? Hf(0x100) : 1.0f;
        const bool normal = kind != 7;
        if (ax) {
            yaw = yaw + sx * zf * (normal ? Hf(0x9c) : Hf(0xa0)) * dt;
            AngleNormalize(&yaw);
        }
        if (ay) {
            const float p = pitch + sy * zf * (normal ? Hf(0xa8) : Hf(0xac)) * dt;
            const float lo = Hf(0xb0), hi = Hf(0xb4);
            pitch = p < lo ? lo : hi < p ? hi : p;
        }
    }
    DetermineSideOffset();
    UpdateMat();
    UpdateTargetBoxInfo();
}

// A headset (game/point.h): the aim looks at the place that the hand points at, within the stick's limits.
void CTargetCursor::PointAt(const Vec3& place) {
    const Vec3 to = Sub(place, eye);
    const float flat = scene::det::Hypot(to.x, to.z);
    if (State() == 2 || flat < 1.0f) return;
    SetState(1);
    yaw = scene::det::Atan2(to.z, to.x);
    AngleNormalize(&yaw);
    pitch = std::clamp(scene::det::Atan2(to.y, flat), Hf(0xb0), Hf(0xb4));
    DetermineSideOffset();
    UpdateMat();
    UpdateTargetBoxInfo();
}

void CTargetCursor::Update(float dt) {
    const auto place = active ? point::place() : std::nullopt;
    if (place) PointAt(*place);
    // FSW.dll 0x10307db0 / 0x103073b0 / 0x103058a0: the team's, the soldier's and the M203's aim track the camera ray.
    // The PC's target cursor never nudges the camera (0x10312790).
    if (active && kbm::MouseLooks()) {
        if (const scene::Mat4* cm = MainCameraMatrix()) {
            const Vec3 f = cm->Row(0);
            yaw = scene::det::Atan2(f.z, f.x);
            pitch = scene::det::Atan2(f.y, scene::det::Hypot(f.x, f.z));
            DetermineSideOffset();
            UpdateMat();
            UpdateTargetBoxInfo();
        }
    } else if (State() == 1) {
        if (const scene::Mat4* cm = MainCameraMatrix()) {
            // the aim's and the camera's forward flattened and normalised (a zero length gives 0)
            const Vec3 a = rows[0], c0 = cm->Row(0);
            const float la = std::sqrt(a.x * a.x + a.z * a.z), ia = la == 0.0f ? 0.0f : 1.0f / la;
            const float lc = std::sqrt(c0.x * c0.x + c0.z * c0.z), ic = lc == 0.0f ? 0.0f : 1.0f / lc;
            const float ax = a.x * ia, az = a.z * ia, cx = c0.x * ic, cz = c0.z * ic;
            const float dot = ax * cx + az * cz;
            const bool right = 0.0f < ax * -cz + az * cx;
            float nx = 1.0f - dot;
            if (!right) nx = -nx;
            nx *= Hf(0xc0);
            const float ny = (a.y - c0.y) * Hf(0xc4);
            // DispatchMsg<MNudgeCamera> to the camera manager's current camera: CMainCamera::HandleMsg 0x239f58
            CCameraManager::Get()->Main()->HandleNudge(nx, ny, dt);
        }
    }
    float target = 0.0f;
    if (active && State() != 0) target = State() == 1 ? 1.0f : Hf(0xc8);
    if (place && target == 1.0f) alpha = target;
    else HUDLinearUpdate(alpha, target, Hf(0xcc), dt);
    const float step = Hf(0xfc);
    atOnce = false;
    if (alpha < 0.0001f || !(step > 0)) return;
    const Vec3 back = Add(origin, Mul(rows[0], Hf(0xd0)));
    Vec3 start;
    if (!CPhysicsManager::TraceLine(origin, back, &start, nullptr, false, false)) start = back;
    start = Add(start, Mul(rows[0], 0.1f));
    const auto sweep = [&](float angle) {
        const float w = GetConeWidth();
        const auto radial = Add(Mul(rows[1], scene::det::Cos(angle)), Mul(rows[2], scene::det::Sin(angle)));
        const auto end = Add(origin, Mul(Add(rows[0], Mul(radial, w)), Hf(0xd4)));
        Vec3 hit;
        float fraction;
        Vec3 normal;
        if (CPhysicsManager::TraceLine(start, end, &hit, &normal, &fraction)) hit = Add(hit, Mul(normal, 0.1f));
        else hit = end;
        return hit;
    };
    // A hand in a headset has the aim elsewhere from one tick to the next. What the laser drew where it was would come after it
    // for half a second: the last time round is drawn where it is now, and the rest is gone.
    if (place && (std::fabs(rows[0].x - trailDir.x) + std::fabs(rows[0].y - trailDir.y) + std::fabs(rows[0].z - trailDir.z) > 0.003f)) {
        const float turn = Hf(0xf8) * step;
        trailCount = std::min(trailCount, unsigned(kTwoPi / std::max(turn, 0.03f)));
        for (unsigned i = 0; i < trailCount; ++i) trail[(trailHead - i) & 255] = sweep(trailAngle - turn * float(i));
        trailDir = rows[0];
        atOnce = true;
    }
    trailTime += std::min(dt, 0.1f);
    while (trailTime > 0) {
        trailTime -= step;
        trailAngle = scene::det::Fmod(trailAngle + Hf(0xf8) * step, kTwoPi);
        trailHead = (trailHead + 1) & 255;
        trail[trailHead] = sweep(trailAngle);
        trailCount = std::min(256u, trailCount + 1);
        ++trailLines;
    }
}

// CHUDLaserTrail::Submit 0x1fbe00. Walk back through the sampled
// intersections. The original fades older vertices by 0.975 per sample.
void CTargetCursor::Submit(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const {
    if (trailCount < 2 || alpha < 0.0001f) return;
    std::array<scene::ImmediateVertex, 510> lines;
    size_t count = 0;
    float opacity = alpha;
    const auto colour = HUDConfig().colours[10];
    auto rgba = [colour](float a) {
        return (colour & 0xffffffu) | (uint32_t(float(colour >> 24) * std::clamp(a, 0.0f, 1.0f)) << 24);
    };
    for (unsigned i = 1; i < trailCount && opacity > 1.0f / 255; ++i) {
        const auto& a = trail[(trailHead + 1 - i) & 255];
        const auto& b = trail[(trailHead - i) & 255];
        const float next = opacity * 0.975f;
        lines[count++] = {a, rgba(opacity)};
        lines[count++] = {b, rgba(next)};
        opacity = next;
    }
    const render::MovingScope moving(list, atOnce ? 0 : uint32_t(which), {}, trailLines);
    if (count) world.Scene().RenderLineList(lines.data(), count, true, list, stats);
}

// CSoldier::GetGrenadePos (0x10bba8). Measure the wrist on the animation
// event, accumulating its parents in the instance's skeleton.
static Vec3 TossOffset(const CSoldier& actor, int slot) {
    if (!actor.tables || !actor.world) return {};
    auto* anim = actor.tables->triggers[IDLE_KNL][slot].anim;
    if (!anim) return {};
    for (const auto& ev : anim->events) {
        if (ev.id != CalcStrCRC("Grenade_Toss")) continue;
        scene::Mat4 m;
        int node = actor.world->Find(actor.node, CalcStrCRC("sld1_ct_rt_wrist_eff"));
        while (node >= 0) {
            const auto it = std::find(actor.bones.begin(), actor.bones.end(), node);
            if (it == actor.bones.end()) break;
            const size_t i = size_t(it - actor.bones.begin());
            if (!i || i >= anim->tracks.size()) break;
            const auto& track = anim->tracks[i];
            m = scene::Mul(m, scene::PoseMatrix(scene::TrackRotation(track, ev.time), scene::TrackPosition(track, ev.time)));
            node = actor.world->NodeAt(node).parent;
        }
        return m.Translation();
    }
    return {};
}

// 0x202df0
void CGrenadeCursor::Open(const CAISoldier& soldier, int selection) {
    item = selection;
    power = 0.7f;
    time = 0;
    count = 0;
    tossSlot = 4;
    meant.reset();
    offset = soldier.human ? TossOffset(*soldier.human, tossSlot) : Vec3{};
    if (const auto* m = MainCameraMatrix()) yaw = Zero_atan2(m->Row(0).z, m->Row(0).x);
    CameraInput().grenadeCursorActive = true;
    CameraInput().grenadeCursorState = 1;
}

// FSW.dll 0x10309a50: axes 1 carry raw mouse counts. The 33 ms factor on yaw is constant.
void CGrenadeCursor::HandleMouse(int dx, int dy) {
    const float zoom = CCameraManager::Get()->Main()->flags & 8 ? 0.25f : 1.0f;
    yaw += 2.0f * zoom * (float(dx) * 0.0091552455f) * 0.033f;
    AngleNormalize(&yaw);
    // 0x10309ac5 negates Y before the multiply and add at 0x10309c0e.
    power = std::clamp(power - 0.07f * zoom * (float(dy) * 0.0091552455f), 0.0f, 1.0f);
}

// The preview's steps are of .2 s, and it falls by none of them in the first: at the end of a long throw the grenade, which moves tick by tick
// (CProjectile::Update), is a metre lower and comes down that much nearer. By so much more it falls within a step.
constexpr float kArcStep = 0.2f, kArcGravity = 9.82f * 0.3f;
static float ArcSag(bool flown) { return flown ? kArcGravity * kArcStep * (kArcStep - 1.0f / 60) * 0.5f : 0.0f; }

Vec3 CGrenadeCursor::Lands(float height) const {
    Vec3 at = points[1], speed = velocity;
    for (size_t i = 2; i < points.size(); ++i) {
        const Vec3 next = at + speed * kArcStep - Vec3{0, ArcSag(meant.has_value()), 0};
        if (next.y <= height && speed.y < 0)
            return at + (next - at) * std::clamp((at.y - height) / std::max(at.y - next.y, 0.001f), 0.0f, 1.0f);
        at = next;
        speed.y -= kArcGravity * kArcStep;
    }
    return at;
}

// A headset (game/point.h): the throw that comes down at the place, in Update's own arc without its walls.
void CGrenadeCursor::PointAt(const CAISoldier& soldier, const Vec3& place) {
    if (CameraInput().grenadeCursorState == 2) return;
    CameraInput().grenadeCursorState = 1;
    meant = place;
    const Vec3 feet = soldier.GetFeetPos();
    const Vec3 to{place.x - feet.x, 0, place.z - feet.z};
    const float way = scene::det::Hypot(to.x, to.z);
    if (way < 0.5f) return;
    // (the hand lets go beside the man's middle, so the throw goes past a place that he only looks at)
    const float aside = std::clamp(offset.x / way, -0.5f, 0.5f), along = std::sqrt(1 - aside * aside);
    yaw = scene::det::Atan2(to.z, to.x) + scene::det::Atan2(aside, along);
    AngleNormalize(&yaw);
    const auto lands = [&](float p) {
        const float angle = (item == 2 ? 10 + p * 35 : 35 + p * 10) * 0.01745329252f;
        const Vec3 v = scene::Normalize(Vec3{1, scene::det::Sin(angle), 0}) * (item == 2 ? 2 + p * 7 : 3 + p * 4);
        float x = offset.z, y = feet.y + offset.y, up = v.y;
        for (size_t i = 2; i < points.size(); ++i) {
            const float next = y + up * kArcStep - ArcSag(true);
            if (next <= place.y && up < 0) return x + v.x * kArcStep * (y - place.y) / std::max(y - next, 0.001f);
            x += v.x * kArcStep;
            y = next;
            up -= kArcGravity * kArcStep;
        }
        return x;
    };
    float low = 0, high = 1;
    for (int i = 0; i < 12; ++i) {
        const float p = (low + high) * 0.5f;
        (lands(p) < way * along ? low : high) = p;
    }
    power = (low + high) * 0.5f;
}

// 0x203888. Camera nudge follows the projected endpoint even when the stick rests.
void CGrenadeCursor::HandleAxes(float x, float y, float dt) {
    const auto* m = MainCameraMatrix();
    auto& state = CameraInput().grenadeCursorState;
    if (!m || state == 2) return;
    const auto forward = m->Row(0);
    const auto flat = scene::Normalize(Vec3{forward.x, 0, forward.z});
    const bool ax = DeadzoneHelper(&x), ay = DeadzoneHelper(&y);
    if (state == 3 && (ax || ay)) {
        if (scene::det::Cos(yaw) * flat.x + scene::det::Sin(yaw) * flat.z < 0.8f) yaw = Zero_atan2(flat.z, flat.x);
        state = 1;
    }
    if (ax) {
        yaw += x * 1.5f * dt;
        AngleNormalize(&yaw);
    }
    if (ay) power = std::clamp(power + y * 0.025f * dt / 0.033f, 0.0f, 1.0f);
    if (state != 1 || count < 2) return;
    const auto aim = scene::Normalize(points[count - 1] - m->Translation());
    const float xz = scene::det::Cos(yaw), zz = scene::det::Sin(yaw);
    const float dx = 1 - (xz * flat.x + zz * flat.z);
    const float dy = std::max(-0.2f, aim.y) - forward.y;
    CCameraManager::Get()->Main()->HandleNudge((zz * flat.x > xz * flat.z ? dx : -dx) * 10, dy * 5, dt);
}

// 0x203140 and the HUD sample loop in CalcPath 0x192260.
void CGrenadeCursor::Update(const CAISoldier& soldier, float dt) {
    time += dt;
    const Vec3 dir{scene::det::Cos(yaw), 0, scene::det::Sin(yaw)};
    const Vec3 side{-dir.z, 0, dir.x};
    // DetermineSideOffset 0x203f30: a wall on the +side diagonal gives side offset -1, one on the -side
    // diagonal +1 (lean out past the corner), both or neither 0. The rays start at the world position of CHuman
    // +0x23c ("sld1_ct_cervB", GetWorldMatrixFast) raised by 0x70e8b8 (0.0), not at the cog: a kneeling
    // thrower's cog (0.6 m) meets low cover that the neck clears.
    const CHuman* human = soldier.human;
    const auto origin = human && human->world && human->effectors[0] >= 0
                            ? human->world->World(human->effectors[0]).Translation()
                            : soldier.GetWorldPos();
    const auto ahead = origin + dir * 2.0f;
    Vec3 wall, n;
    const bool plus = CPhysicsManager::TraceLine(origin, ahead + side * 2.0f, &wall, &n, false, false);
    const bool minus = CPhysicsManager::TraceLine(origin, ahead - side * 2.0f, &wall, &n, false, false);
    const int sideOffset = plus == minus ? 0 : plus ? -1 : 1;
    // SetSelectedGrenade 0x203d98, training cursor ranges for the first two items.
    const float angle = (item == 2 ? 10 + power * 35 : 35 + power * 10) * 0.01745329252f;
    const float speed = item == 2 ? 2 + power * 7 : 3 + power * 4;
    velocity = scene::Normalize(Vec3{dir.x, scene::det::Sin(angle), dir.z}) * speed;
    // CalcPath 0x192260 with GetRelativeOffset 0x192650: side -1 throws with trigger 6, +1 with 7; without a
    // side offset a toss slower than 5 m/s is the low toss (5, not a high toss) unless the call forces the
    // high one, else 4. Update calls it once unforced and again forced when the low path has fewer than 3 points.
    const auto calcPath = [&](bool forceHigh) {
        int slot = 4;
        highToss = true;
        if (sideOffset == -1) slot = 6;
        else if (sideOffset == 1) slot = 7;
        else if (Dot(velocity, velocity) < 25.0f && !forceHigh) slot = 5, highToss = false;
        if (slot != tossSlot) {
            tossSlot = slot;
            offset = soldier.human ? TossOffset(*soldier.human, slot) : Vec3{};
        }
        Vec3 preview = velocity;
        Vec3 pos = soldier.GetFeetPos() + dir * offset.z + Vec3{0, offset.y, 0} - side * offset.x;
        constexpr float step = 0.2f;
        const float sag = ArcSag(meant.has_value());
        points[0] = pos - velocity * step;
        points[1] = pos;
        count = 2;
        Vec3 hit, normal;
        // CalcPath traces the step to the hand as well: a wall before it ends the path there. (In a headset the hand is the
        // player's own, and `stops` below looks after it.) A surface met from below stops nothing (CProjectile::Update 0x193420,
        // normal.y < -.6). The port's: it begins at the man, for a strong throw's step reaches 1.4 m back, and a wall or a car
        // behind him took the whole arc away.
        const float back = step * scene::det::Hypot(velocity.x, velocity.z);
        const Vec3 man = back > offset.z ? pos - velocity * (step * std::max(offset.z, 0.0f) / back) : points[0];
        const bool wall = !meant && CPhysicsManager::TraceLine(man, pos, &hit, &normal, false, false) && normal.y >= -0.6f;
        if (wall) {
            points[1] = hit;
            return;
        }
        while (count < points.size()) {
            const Vec3 next = pos + preview * step - Vec3{0, sag, 0};
            if (CPhysicsManager::TraceLine(pos, next, &hit, &normal, false, false)) {
                const Vec3 way = hit - points[count - 1];
                if (!meant && Dot(way, way) < 0.01f) points[count - 1] = hit;  // within 10 cm: not a point of its own
                else points[count++] = hit;
                break;
            }
            points[count++] = next;
            pos = next;
            preview.y -= 9.82f * 0.3f * step;
        }
    };
    calcPath(false);
    // (a low toss that something stops on its way to a headset's place, as his own cover does, is thrown high too)
    const auto stops = [&] {
        const Vec3 off = points[count - 1] - *meant;
        return Dot(off, off) > 0.25f;
    };
    if (!highToss && (count < 3 || (meant && stops()))) calcPath(true);
}

// 0x204208. The first interval is subdivided, the others are dashed.
// Each dash uses a vertex-colour quad and a separate white line loop.
void CGrenadeCursor::Submit(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) {
    if (count < 2) return;
    auto& scene = world.Scene();
    if (material < 0) {
        scene::SceneMaterial m;
        scene::MaterialDesc desc;
        desc.b5c = 0xf0;
        m.m = scene::CreateMaterial(desc);
        m.fixedPipeline = true;
        material = scene.AddMaterial(m);
    }
    std::array<scene::ImmediateVertex, 68 * 4> fill;
    std::array<scene::ImmediateVertex, 68 * 8> lines;
    size_t n = 0;
    // In a headset it leaves the hand half a metre before the player's eyes. It begins there, not behind his head, and nearer than four metres it is drawn as broad as it looks from that far.
    const bool close = stereo::immersive();
    const auto broad = [&](const Vec3& at) { const Vec3 d = at - points[1]; return close ? std::min(1.0f, (0.4f + std::sqrt(Dot(d, d))) / 4) : 1.0f; };
    for (int i = close ? 1 : -4; i + 1 < int(count); ++i) {
        const auto a = points[std::max(0, i)], b = points[std::max(0, i) + 1];
        const Vec3 d = b - a;
        const float t = float(std::max(i, 0)) / float(count);
        const float pulse = std::min(0.5f, 2 * std::fabs(t - (scene::det::Fmod(time, 2.0f) - 0.5f)));
        const float start = i < 1 ? float(i + 5) / 6 : 0;
        const float end = i < 1 ? float(i + 6) / 6 : 1;
        const Vec3 p = a + d * (start * start), q = p + d * ((end * end - start * start) * 0.75f);
        const Vec3 side = scene::Normalize(Vec3{-d.z, 0, d.x}) * (pulse * 0.14f + 0.01f);
        const Vec3 begin = side * broad(p), finish = side * broad(q);
        const Vec3 corners[]{p - begin, p + begin, q - finish, q + finish};
        const uint32_t rgb = 0xe2000cu | (uint32_t(138 - 126 * t) << 8);
        const uint32_t colour = CameraInput().grenadeCursorState == 1 ? rgb : (rgb >> 2) & 0x3f3f3fu;
        const uint32_t outline = (uint32_t(127 - 63 * t) << 24) | 0xffffffu;
        constexpr int next[] = {1, 3, 0, 2};
        for (int j = 0; j < 4; ++j) {
            const float fade = i < 1 ? (j < 2 ? start : end) : 1.0f;
            fill[n] = {corners[j], colour | (uint32_t(255 * pulse * fade * fade) << 24)};
            lines[2 * n] = {corners[j], outline};
            lines[2 * n + 1] = {corners[next[j]], outline};
            ++n;
        }
    }
    if (!n) return;
    // (where a hand in a headset points, it is at once)
    const render::MovingScope moving(list, point::place() ? 0 : uint32_t(which), points[0]);
    scene.RenderQuadList(material, fill.data(), n, list, stats);
    scene.RenderLineList(lines.data(), n * 2, true, list, stats);
}
}  // namespace fsw::game
