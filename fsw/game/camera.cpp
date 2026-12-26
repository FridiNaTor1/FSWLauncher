#include "game/players.h"
#include "scene/det_math.h"

#include "game/camera.h"
#include <algorithm>
#include <cmath>

#include "game/hud_cmd.h"
#include "game/hud_widgets.h"
#include "game/kbm_input.h"
#include "game/movement_cursor.h"
#include "game/pc_options.h"
#include "game/physics.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "scene/anim.h"
#include "utility/zero_file.h"

namespace fsw::game {

namespace {
constexpr float kPi = 3.1415927f, kTwoPi = 6.2831855f;

// gp-0x4d58 (0x710d98): CalcLowerCRC("sld1_ct_thorA"), the node the main camera aims at
uint32_t TargetNodeCrc() {
    static const uint32_t c = CalcLowerCRC("sld1_ct_thorA");
    return c;
}

scene::Vec3 Position(ZeroWorld& w, int node) { return w.World(node).Translation(); }
}  // namespace

float Zero_atan2(float y, float x) {
    const float ax = std::fabs(x), ay = std::fabs(y);
    // PAL Trig_Atan2 (0x3ca8f8) returns pi/2 - 1 for a zero vector.
    // SetPath can supply this direction for a formation move.
    if (ax == 0.0f && ay == 0.0f) return 1.5707964f - 1.0f;
    float a;
    if (ay < ax) {
        a = ay / ax;
        a = a / (a * 0.28f * a + 1.0f);
    } else {
        a = ax / ay;
        a = 1.5707964f - a / (a * 0.28f * a + 1.0f);
    }
    if (x < 0.0f) return y >= 0.0f ? kPi - a : a - kPi;
    return y >= 0.0f ? a : -a;
}

float SubtractAngles(float a, float b) {
    float d = a - b;
    if (kPi < d) d = scene::det::Fmod(d + kPi, kTwoPi) - kPi;
    else if (d < -kPi) d = scene::det::Fmod(d - kPi, kTwoPi) + kPi;
    return d;
}

namespace CFCamMisc {

void RenormAng(float* a) {
    if (kPi < *a) *a = scene::det::Fmod(*a + kPi, kTwoPi) - kPi;
    else if (*a < -kPi) *a = scene::det::Fmod(*a - kPi, kTwoPi) + kPi;
}

// (VU0 micro subroutine 0xd88: sine and cosine)
scene::Vec3 CalcFrontVec(float azimuth, float inclination) {
    const float ci = scene::det::Cos(inclination), si = scene::det::Sin(inclination);
    return {ci * scene::det::Cos(azimuth), si, ci * scene::det::Sin(azimuth)};
}

scene::Vec3 SideVec(const scene::Vec3& f) {
    const scene::Vec3 s{-f.z, 0.0f, f.x};
    const float l2 = s.x * s.x + s.y * s.y + s.z * s.z;
    if (l2 < 1e-12f) return {1, 0, 0};
    const float l = std::sqrt(l2);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    return {s.x * inv, s.y * inv, s.z * inv};
}

void CalcAnglesFromLookat(const scene::Vec3& from, const scene::Vec3& to, float* azimuth, float* inclination) {
    const float dx = to.x - from.x, dz = to.z - from.z;
    *azimuth = Zero_atan2(dz, dx);
    *inclination = Zero_atan2(to.y - from.y, std::sqrt(dx * dx + dz * dz));
}

void CalcOrient(float azimuth, float inclination, scene::Mat4* m) {
    const float ci = scene::det::Cos(inclination), si = scene::det::Sin(inclination);
    const float ca = scene::det::Cos(azimuth), sa = scene::det::Sin(azimuth);
    float(&r)[4][4] = m->m;
    r[0][0] = ci * ca, r[0][1] = si, r[0][2] = ci * sa, r[0][3] = 0;
    // row 2 = row 0 x (0, 1, 0); a zero length leaves it zero (the original scales by 0 then)
    r[2][0] = -r[0][2], r[2][1] = 0, r[2][2] = r[0][0], r[2][3] = 0;
    float l = std::sqrt(r[2][0] * r[2][0] + r[2][1] * r[2][1] + r[2][2] * r[2][2]);
    float inv = l == 0.0f ? 0.0f : 1.0f / l;
    r[2][0] *= inv, r[2][1] *= inv, r[2][2] *= inv;
    // row 1 = row 2 x row 0
    r[1][0] = r[2][1] * r[0][2] - r[2][2] * r[0][1];
    r[1][1] = r[2][2] * r[0][0] - r[2][0] * r[0][2];
    r[1][2] = r[2][0] * r[0][1] - r[2][1] * r[0][0];
    r[1][3] = 0;
    l = std::sqrt(r[1][0] * r[1][0] + r[1][1] * r[1][1] + r[1][2] * r[1][2]);
    inv = l == 0.0f ? 0.0f : 1.0f / l;
    r[1][0] *= inv, r[1][1] *= inv, r[1][2] *= inv;
}

// 0x233490: row 0 = the normalised direction, row 2 = row 0 x (0, 1, 0) normalised, row 1 = row 2 x row 0 normalised.
// A direction shorter than 1e-6 is stored as it is (w 1) and nothing else changes; straight up / down leaves row 2
// unnormalised (w 1) and row 1 as it was.
void CalcOrientFromLookat(const scene::Vec3& from, const scene::Vec3& to, scene::Mat4* m) {
    float(&r)[4][4] = m->m;
    r[0][0] = to.x - from.x, r[0][1] = to.y - from.y, r[0][2] = to.z - from.z, r[0][3] = 1;
    float l2 = r[0][0] * r[0][0] + r[0][1] * r[0][1] + r[0][2] * r[0][2];
    if (l2 < 1e-12f) return;
    float inv = std::sqrt(l2) == 0.0f ? 0.0f : 1.0f / std::sqrt(l2);
    r[0][3] = 0;
    r[0][0] *= inv, r[0][1] *= inv, r[0][2] *= inv;
    const float w = r[0][3];
    r[2][0] = r[0][1] * w - r[0][2] * 1.0f;
    r[2][1] = r[0][2] * 0.0f - r[0][0] * w;
    r[2][2] = r[0][0] * 1.0f - r[0][1] * 0.0f;
    r[2][3] = 1;
    l2 = r[2][0] * r[2][0] + r[2][1] * r[2][1] + r[2][2] * r[2][2];
    if (l2 < 1e-12f) return;
    inv = std::sqrt(l2) == w ? w : 1.0f / std::sqrt(l2);
    r[2][0] *= inv, r[2][1] *= inv, r[2][2] *= inv, r[2][3] = 0;
    r[1][0] = r[2][1] * r[0][2] - r[2][2] * r[0][1];
    r[1][1] = r[2][2] * r[0][0] - r[2][0] * r[0][2];
    r[1][2] = r[2][0] * r[0][1] - r[2][1] * r[0][0];
    r[1][3] = 1;
    l2 = r[1][0] * r[1][0] + r[1][1] * r[1][1] + r[1][2] * r[1][2];
    inv = std::sqrt(l2) == 0.0f ? 0.0f : 1.0f / std::sqrt(l2);
    r[1][0] *= inv, r[1][1] *= inv, r[1][2] *= inv, r[1][3] = 0;
}

// 0x2338b0
void CalcMat(const scene::Vec3& pos, const scene::Vec3& lookat, scene::Mat4* m) {
    CalcOrientFromLookat(pos, lookat, m);
    m->m[3][0] = pos.x, m->m[3][1] = pos.y, m->m[3][2] = pos.z, m->m[3][3] = 1;
}

}  // namespace CFCamMisc

// ---- CCamAngControl
void CCamAngControl::Update(float dt) {
    CFCamMisc::RenormAng(&target);
    float v = SubtractAngles(target, lastTarget) / dt;
    if (15.0f < std::fabs(v)) v = 0.0f;
    v += factor * SubtractAngles(target, value);
    if (maxVel < std::fabs(v)) v = (v < 0.0f ? -1.0f : 1.0f) * maxVel;
    const float dv = v - vel;
    float step = maxDecel * dt;
    if (dv * vel > 0.0f || std::fabs(vel) < step) step = maxAccel * dt;
    if (std::fabs(step) < std::fabs(dv)) vel += step * (dv < 0.0f ? -1.0f : 1.0f);
    else vel = v;
    value += vel * dt;
    CFCamMisc::RenormAng(&value);
    lastTarget = target;
}

void CCamAngControl::Hold() {
    CFCamMisc::RenormAng(&target);
    value = lastTarget = target;
    vel = 0;
}

void CCamAngControl::Read(ZeroFile& f) {
    f.ReadToken("_Controller_Factor", " = %f", &factor);
    f.ReadToken("_Controller_MaxAccel", " = %f", &maxAccel);
    f.ReadToken("_Controller_MaxDecel", " = %f", &maxDecel);
    f.ReadToken("_Controller_MaxVel", " = %f", &maxVel);
}

// ---- CCameraPhysics
void CCameraPhysics::Cut() {
    ++cameraCuts;
    matrix.m[3][0] = target.x, matrix.m[3][1] = target.y, matrix.m[3][2] = target.z, matrix.m[3][3] = 1;
    velocity = {};
    azimuth.vel = 0, azimuth.value = azimuth.target, azimuth.lastTarget = azimuth.target;
    inclination.vel = 0, inclination.value = inclination.target, inclination.lastTarget = inclination.target;
}

void CCameraPhysics::CutTo(const scene::Vec3& pos, float az, float incl) {
    prevTarget = pos;
    target = prevTarget;
    azimuth.target = az;
    inclination.target = incl;
    Cut();
}

void CCameraPhysics::SetWorldMatrix(const scene::Mat4& m) {
    float az, incl;
    CFCamMisc::CalcAnglesFromLookat({0, 0, 0}, m.Row(0), &az, &incl);
    CutTo(m.Translation(), az, incl);
}

void CCameraPhysics::Read(ZeroFile& f) {
    f.ReadToken("_Factor", " = %f", &factor);
    f.ReadToken("_MaxAccel", " = %f", &maxAccel);
    f.ReadToken("_MaxDecel", " = %f", &maxDecel);
    f.ReadToken("_MaxVel", " = %f", &maxVel);
    f.ReadToken("_ExclusionZoneWidth", " = %f", &exclWidth);
    f.ReadToken("_ExclusionZoneFactor", " = %f", &exclFactor);
    f.ReadToken("_WallAvoidAngle", " = %f", &wallAngle);
    f.ReadToken("_WallAvoidLen", " = %f", &wallLen);
    f.ReadToken("_WallAvoidFactor", " = %f", &wallFactor);
    f.ReadToken("_LookatDistFactor", " = %f", &lookatDistFactor);
    f.ReadToken("_LookatMinVel", " = %f", &lookatMinVel);
    azimuth.Read(f);
    inclination.Read(f);
}

// 0x2344d8: the position follows the target with a spring (velocity = the target's own + _Factor * the distance),
// shaped by the exclusion zone, the wall avoidance and the velocity limit (unless `still`), limited in acceleration;
// the angles look from the position at the look-at point plus the autolook / tilt offsets, through the angle
// controllers, with the camera shake (two GetRandCentered of the camera generator every update)
void CCameraPhysics::Update(float dt, bool still, bool direct) {
    if (dt <= 1e-06f) return;
    if (direct) {
        matrix.m[3][0] = target.x, matrix.m[3][1] = target.y, matrix.m[3][2] = target.z;
        velocity = {};
    } else {
        Follow(dt, still);
    }
    prevTarget = target;
    const scene::Vec3 pos = matrix.Translation();
    const scene::Vec3 a = lookat - pos;
    const float dist = std::sqrt(scene::Dot(a, a));
    if (1e-06f < dist) {
        if (direct) {
            // PC Zero_atan2 0x103ebed0 is the exact atan2f. The PS2's approximation (up to 0.3 degrees off) would turn
            // the view up to a tenth faster or slower than the mouse, by the compass point it looks at.
            azimuth.target = scene::det::Atan2(a.z, a.x);
            inclination.target = scene::det::Atan2(a.y, std::sqrt(a.x * a.x + a.z * a.z));
        } else {
            CFCamMisc::CalcAnglesFromLookat(pos, lookat, &azimuth.target, &inclination.target);
        }
    }
    if (lookatDist < 1e-06f) lookatDist = 1e-06f;
    if (lookatDist2 < 1e-06f) lookatDist2 = 1e-06f;
    float off = azimuthOffset;
    if (lookatDist < dist) off *= lookatDist / dist;
    azimuth.target += off;
    off = inclinOffset;
    if (lookatDist2 < dist) off *= lookatDist2 / dist;
    inclination.target += off;
    if (direct) {
        azimuth.Hold();
        inclination.Hold();
    } else {
        azimuth.Update(dt);
        inclination.Update(dt);
    }
    ZeroRandom* r = CRandomManager::Get()->GetCameraRand();
    const float r1 = r->GetRandFloat() * 2.0f - 1.0f;
    const float r2 = r->GetRandFloat() * 2.0f - 1.0f;
    shaken[0] = shake * r1, shaken[1] = shake * r2;
    CFCamMisc::CalcOrient(azimuth.value + shaken[0], inclination.value + shaken[1], &matrix);
}

void CCameraPhysics::Follow(float dt, bool still) {
    const float inv = dt == 0.0f ? 0.0f : 1.0f / dt;
    scene::Vec3 tv = (target - prevTarget) * inv;
    if (30.0f < std::sqrt(scene::Dot(tv, tv))) tv = {};
    scene::Vec3 v = tv + (target - matrix.Translation()) * factor;
    if (!still) {
        ProcessExclusionZone(v);
        ProcessWallAvoidance(v);
        LimitVelocity(v, tv);
    }
    const scene::Vec3 dv = v - velocity;
    float step = maxDecel * dt;
    if (scene::Dot(dv, velocity) > 0.0f || step * step > scene::Dot(velocity, velocity)) step = maxAccel * dt;
    const float d2 = scene::Dot(dv, dv);
    if (d2 <= step * step) {
        velocity = v;
    } else {
        const float l = std::sqrt(d2);
        velocity = velocity + dv * ((l != 0.0f ? 1.0f / l : 0.0f) * step);
    }
    const scene::Vec3 move = velocity * dt;
    matrix.m[3][0] += move.x, matrix.m[3][1] += move.y, matrix.m[3][2] += move.z;
}

// 0x234b80: when the target lies beyond the look-at point (seen from the camera) and the wanted velocity points
// into the zone around the camera -> look-at line (wider than _ExclusionZoneWidth), push it sideways out of the zone
void CCameraPhysics::ProcessExclusionZone(scene::Vec3& v) const {
    const float hl = std::sqrt(v.x * v.x + v.z * v.z);
    if (hl < 1e-06f) return;
    const float vi = 1.0f / hl;
    const scene::Vec3 vh{v.x * vi, 0.0f, v.z * vi};
    const scene::Vec3 pos = matrix.Translation();
    const scene::Vec3 a = lookat - pos;
    float l = std::sqrt(a.x * a.x + a.z * a.z);
    if (l < 1e-06f) return;
    l = 1.0f / l;
    const scene::Vec3 u{a.x * l, 0.0f, a.z * l};  // the camera -> look-at direction, horizontal
    const scene::Vec3 b{lookat.x - target.x, 0.0f, lookat.z - target.z};
    const float bl = std::sqrt(b.x * b.x + b.z * b.z);
    if (!(scene::Dot(u, b) <= -1e-06f)) return;
    const float d = scene::Dot(vh, u);
    if (!(exclWidth < d)) return;
    const scene::Vec3 p{u.z, 0.0f, -u.x};
    const float f = (d - exclWidth) * (1.0f - exclWidth);
    const scene::Vec3 c = target - pos;
    const float cl = std::sqrt(c.x * c.x + c.z * c.z);
    if (cl < 1e-06f) return;
    const float ci = 1.0f / cl;
    const scene::Vec3 ch{c.x * ci, 0.0f, c.z * ci};
    float side = scene::Dot(ch, p);
    const float s2 = scene::Dot(vh, p);
    if (std::fabs(side) <= std::fabs(s2)) side = s2;
    const float k = (side < 0.0f ? -1.0f : 1.0f) * f * exclFactor * (bl / cl);
    v.z += p.z * k;
    v.x += p.x * k;
    v.y += p.y * k;
}

// 0x2350e0: two rays from the target, _WallAvoidLen x the camera -> target distance long, turned by +-_WallAvoidAngle;
// the difference of their free lengths steers the velocity sideways
void CCameraPhysics::ProcessWallAvoidance(scene::Vec3& v) const {
    const float v2 = scene::Dot(v, v);
    if (v2 < 1e-12f) return;
    const scene::Vec3 c = target - matrix.Translation();
    const float c2 = scene::Dot(c, c);
    if (c2 < 1e-12f) return;
    const float L = std::sqrt(c2);
    const scene::Vec3 s = c * wallLen;
    const float sn = scene::det::Sin(wallAngle), cs = scene::det::Cos(wallAngle);
    scene::Vec3 hit;
    float d1 = wallLen * L, d2 = wallLen * L;
    const scene::Vec3 e1{target.x + cs * s.x + sn * s.z, target.y + s.y, target.z + (-sn * s.x + cs * s.z)};
    if (CHavokUtils::CastRay(target, e1, nullptr, &hit, nullptr, nullptr, 3)) {
        const scene::Vec3 h = hit - target;
        d1 = std::sqrt(scene::Dot(h, h));
    }
    const scene::Vec3 e2{target.x + (cs * s.x - sn * s.z), target.y + s.y, target.z + sn * s.x + cs * s.z};
    if (CHavokUtils::CastRay(target, e2, nullptr, &hit, nullptr, nullptr, 3)) {
        const scene::Vec3 h = hit - target;
        d2 = std::sqrt(scene::Dot(h, h));
    }
    const float k = (((d2 - d1) / (wallLen * L)) / L) * wallFactor * std::sqrt(v2);
    v.x -= c.z * k;
    v.y -= c.y * k;
    v.z -= -c.x * k;
}

// 0x235500: the speed limit: _LookatDistFactor x the distance to the look-at point (at least _LookatMinVel, at most
// _MaxVel) plus the target's speed weighted by how much the velocity goes its way
void CCameraPhysics::LimitVelocity(scene::Vec3& v, const scene::Vec3& tv) const {
    const float n1 = std::sqrt(scene::Dot(v, v)), n2 = std::sqrt(scene::Dot(tv, tv));
    float lim = maxVel;
    if (1e-06f <= n1 && 1e-06f <= n2) {
        const scene::Vec3 a = lookat - matrix.Translation();
        lim = lookatDistFactor * std::sqrt(scene::Dot(a, a));
        if (lim < lookatMinVel) lim = lookatMinVel;
        if (maxVel < lim) lim = maxVel;
        lim += (scene::Dot(v, tv) / (n1 * n2) + 1.0f) * 0.5f * n2;
    }
    if (!(0.0f < lim)) {
        v = {};
        return;
    }
    const float l2 = scene::Dot(v, v);
    if (l2 <= lim * lim) return;
    const float k = (1.0f / std::sqrt(l2)) * lim;
    v = v * k;
}

// ---- CCamera
void CCamera::CutTo(const scene::Vec3& pos, const scene::Vec3& lookat) {
    ++cameraCuts;
    scene::Mat4 m;  // (a stack matrix in the original: rows CalcOrientFromLookat leaves alone are undefined there)
    CFCamMisc::CalcMat(pos, lookat, &m);
    SetWorldMatrix(m);
}

// ---- CEventCamera
CEventCamera::CEventCamera() { flags = 0; }

void CEventCamera::Update(float dt) {
    // 0x2364e8
    m_impact.Update(dt);
    if (std::fabs(m_vibeTarget - m_vibe) <= std::fabs(m_vibeRate * dt)) m_vibe = m_vibeTarget;
    else m_vibe += m_vibeRate * dt;
}

void CEventCamera::SetContinuousVibe(float level, float time) {
    if (0.01f <= time) {
        m_vibeTarget = level;
        m_vibeRate = (level - m_vibe) / time;
        return;
    }
    m_vibe = level, m_vibeRate = 0, m_vibeTarget = level;
}

// ---- CMainCamera
CMainCamera::CMainCamera() { flags |= 1; }

void CMainCamera::Read(ZeroFile& f) {
    f.ReadToken("_RefVertOffset", " = %f, %f", &refVertOffset[0], &refVertOffset[1]);
    f.ReadToken("_DefaultRadius", " = %f, %f", &defaultRadius[0], &defaultRadius[1]);
    f.ReadToken("_LookatVertOffset", " = %f, %f", &lookatVertOffset[0], &lookatVertOffset[1]);
    f.ReadToken("_TiltOffset", " = %f, %f", &tiltOffset[0], &tiltOffset[1]);
    f.ReadToken("_SideOffset", " = %f, %f", &sideOffset[0], &sideOffset[1]);
    f.ReadToken("_CollRaysPerSide", " = %d", &collRaysPerSide);
    f.ReadToken("_CollRayAngle", " = %f", &collRayAngle);
    f.ReadToken("_CollRayFactor", " = %f", &collRayFactor);
    f.ReadToken("_CollBuffer", " = %f", &collBuffer);
    f.ReadToken("_CollMinRadius", " = %f", &collMinRadius);
    f.ReadToken("_CollReturnFactor", " = %f", &collReturnFactor);
    f.ReadToken("_ALFrontDist", " = %f", &alFrontDist);
    f.ReadToken("_ALRayAngle", " = %f", &alRayAngle);
    f.ReadToken("_ALRaysPerSide", " = %d", &alRaysPerSide);
    f.ReadToken("_ALLimit", " = %f", &alLimit);
    f.ReadToken("_ALFactor", " = %f", &alFactor);
    f.ReadToken("_ALInnerAngle", " = %f", &alInnerAngle);
    f.ReadToken("_ALCutoffDist", " = %f", &alCutoffDist);
    f.ReadToken("_FrontSector", " = %f", &frontSector);
    f.ReadToken("_SideSector", " = %f", &sideSector);
    f.ReadToken("_RearSector", " = %f", &rearSector);
    f.ReadToken("_Straight", " = %f", &straight);
    f.ReadToken("_UTurn", " = %f", &uTurn);
    f.ReadToken("_TargInclinSpeed", " = %f", &targInclinSpeed);
    f.ReadToken("_NudgeAzimuthSpeed", " = %f", &nudgeAzimuthSpeed);
    f.ReadToken("_NudgeInclinSpeed", " = %f", &nudgeInclinSpeed);
    f.ReadToken("_NudgeSteadycamRatio", " = %f", &nudgeSteadycamRatio);
    f.ReadToken("_NudgeGrenOffset", " = %f", &nudgeGrenOffset);
    f.ReadToken("_AzimuthAccel", " = %f, %f", &azimuthAccel[0], &azimuthAccel[1]);
    f.ReadToken("_AzimuthResist", " = %f, %f", &azimuthResist[0], &azimuthResist[1]);
    f.ReadToken("_MaxSlideDist", " = %f", &maxSlideDist);
    f.ReadToken("_VeryCloseDist", " = %f", &veryCloseDist);
    f.ReadToken("_MinInclination", " = %f", &minInclination);
    f.ReadToken("_MaxInclination", " = %f", &maxInclination);
    f.ReadToken("_DefaultInclination", " = %f, %f", &defaultInclination[0], &defaultInclination[1]);
    f.ReadToken("_FollowCursorFactor", " = %f", &followCursorFactor);
    f.ReadToken("_FollowCursorResist", " = %f", &followCursorResist);
    f.ReadToken("_FollowCursorPanMult", " = %f", &followCursorPanMult);
    f.ReadToken("_FlybyCutDist", " = %f", &flybyCutDist);
    f.ReadToken("_CutDist", " = %f", &cutDist);  // (not in Train1's camera.ini: the rest below then reads nothing)
    f.ReadToken("_FilterFactor1", " = %f", &filterFactor1);
    f.ReadToken("_FilterFactor2", " = %f", &filterFactor2);
    physics.Read(f);
    steady.Read(f);
    running.Read(f);
    impact.Read(f);
}

void CMainCamera::SetState(int s) {
    // leaving the team state sets CHUDCmd +0x114 bit 4 (the camera flying), entering it clears the bit
    if (s != state && (s == 1 || state == 1)) {
        CHUDCmd* h = CHUDCmd::Get();
        if (state == 1) h->flags |= 0x10u;
        else h->flags &= ~0x10u;
    }
    state = s;
}

scene::Vec3 CMainCamera::NodePos(int node) const { return m_world ? Position(*m_world, node) : scene::Vec3{}; }

void CMainCamera::SetViewedObject(ZeroWorld& w, int object, bool findTarget) {
    m_world = &w;
    if (object == viewed) return;
    viewed = object;
    if (object < 0) return;
    viewedTarget = findTarget ? w.Find(object, TargetNodeCrc()) : -1;
    viewFiltered = Position(w, viewedTarget >= 0 ? viewedTarget : object);
    viewPrev = viewFiltered;
    viewVel = {};
}

void CMainCamera::SetReferenceObject(ZeroWorld& w, int object, bool findTarget) {
    m_world = &w;
    if (object == reference) return;
    reference = object;
    if (object < 0) return;
    referenceTarget = findTarget ? w.Find(object, TargetNodeCrc()) : -1;
    refFiltered = Position(w, referenceTarget >= 0 ? referenceTarget : object);
    refPrev = refFiltered;
    refVel = {};
}

// SetFollowObject changes azimuth immediately. PreUpdate then tracks the moving target.
void CMainCamera::SetFollowObject(int node, float factor) {
    follow = node;
    followFactor = factor;
    if (node >= 0) {
        const auto delta = NodePos(node) - refFiltered;
        azimuth = Zero_atan2(delta.z, delta.x);
    }
}

void CMainCamera::SetCinematicZoom(float target, float duration) {
    if (target >= 1e-06f && duration >= 1e-06f) {
        cineZoom = target;
        cineZoomRate = (target - zoom) / duration;
    } else {
        cineZoom = cineZoomRate = 0.0f;
    }
}

void CMainCamera::SetLookatOffsets(float height, float tilt) {
    if (!m_lookatOverride) {
        m_savedLookatHeight = lookatVertOffset[0];
        m_savedTilt = tiltOffset[0];
        m_lookatOverride = true;
    }
    lookatVertOffset[0] = height;
    tiltOffset[0] = tilt;
}

void CMainCamera::RestoreLookatOffsets() {
    if (!m_lookatOverride) return;
    lookatVertOffset[0] = m_savedLookatHeight;
    tiltOffset[0] = m_savedTilt;
    m_lookatOverride = false;
}

void CMainCamera::SetVerticalOffset(float target, float duration) {
    vertTarget = target;
    if (duration <= 1e-06f) {
        vertExtra = target;
        vertRate = 0.0f;
    } else {
        vertRate = (target - vertExtra) / duration;
    }
}

bool CMainCamera::Direct() const { return mouse && state == 1 && !(CHUDCmd::Get()->flags & 0x1000); }

void CMainCamera::PreUpdate(float dt) {
    time = 0;
    mouse = kbm::MouseCamera();
    if (!(1e-06f <= dt && (flags & 1) && reference >= 0 && viewed >= 0)) return;
    if (follow >= 0) {
        const scene::Vec3 f = NodePos(follow);
        const float az = Zero_atan2(f.z - refFiltered.z, f.x - refFiltered.x);
        const float k = std::clamp(followFactor * dt, 0.0f, 1.0f);
        azimuth += k * SubtractAngles(az, azimuth);
    }
    auto sample = [&](int target, int object, scene::Vec3& point, scene::Vec3& prev, scene::Vec3& vel,
                      scene::Vec3& filtered) {
        point = NodePos(target >= 0 ? target : object);
        if (1e+06f < scene::Dot(point, point)) point = NodePos(object);
        const float inv = dt == 0.0f ? 0.0f : 1.0f / dt;
        vel = (point - prev) * inv;
        if ((mouse ? 2500.0f : 100.0f) < scene::Dot(vel, vel)) {  // PC 0x10202c30: 50 m/s, PS2: 10 m/s
            vel = {};
            filtered = point;
        }
        prev = point;
    };
    sample(referenceTarget, reference, refPoint, refPrev, refVel, refFiltered);
    sample(viewedTarget, viewed, viewPoint, viewPrev, viewVel, viewFiltered);
    info.pos = refFiltered;
    info.radius = defaultRadius[size_t(view)];
    info.azimuth = azimuth;
    info.incl = inclination;
    info.vert = refVertOffset[size_t(view)] + vertExtra;
    info.autolook = 0;
    info.side = nudgeSide == 0 ? sideOffset[size_t(view)] : float(nudgeSide) * nudgeGrenOffset;
    CalcTargetInfo(info);
}

void CMainCamera::Update(float dt) {
    // the zoom: the cinematic zoom's ramp, else towards 1 (s_CameraZoom 4 with flags bit 3) at 4 * s_CameraZoom / s
    constexpr float kCameraZoom = 4.0f;  // s_CameraZoom 0x70e6b4
    if (1e-06f < cineZoom) {
        if (std::fabs(cineZoom - zoom) < std::fabs(cineZoomRate * dt)) zoom = cineZoom;
        else zoom += cineZoomRate * dt;
    } else {
        float d = ((flags >> 3) & 1 ? kCameraZoom : 1.0f) - zoom;
        const float lim = dt * 4.0f * kCameraZoom;
        if (d < -lim) d = -lim;
        if (lim < d) d = lim;
        zoom += d;
    }
    if (std::fabs(vertTarget - vertExtra) < std::fabs(vertRate * dt)) vertExtra = vertTarget;
    else vertExtra += vertRate * dt;
    time += dt;
    // the sampled points run on with their velocities; the filtered ones follow (_FilterFactor1 / 2)
    refPoint = refPoint + refVel * dt;
    float k = filterFactor1 * dt;
    if (1.0f < k) k = 1.0f;
    refFiltered = refFiltered + (refPoint - refFiltered) * k;
    viewPoint = viewPoint + viewVel * dt;
    k = filterFactor2 * dt;
    if (1.0f < k) k = 1.0f;
    viewFiltered = viewFiltered + (viewPoint - viewFiltered) * k;
    if (!(1e-06f <= dt && (flags & 1) && reference >= 0 && viewed >= 0)) return;
    switch (state) {
    case 1: UpdateMotion(dt, false); break;  // UpdateTeamState 0x238d10
    case 2: UpdatePanTowards(dt); break;
    case 3: UpdateFlyState(dt); break;
    case 4: UpdateFlyReverse(dt); break;
    case 5: UpdateRealign(dt); break;
    case 6: UpdateSlide(dt); break;
    case 7: UpdateFlyStraightAt(dt); break;
    default: break;
    }
}

void CMainCamera::UpdateAngularMotion(float dt) {
    // PC 0x10200450: behind the team the mouse has turned the camera already (HandlePcAxes), nothing runs on
    if (Direct()) {
        azimuthVel = inclVel = stick = 0;
        return;
    }
    float pan = 0.0f;
    const float resist = azimuthResist[size_t(view)];
    float r = resist;
    const CameraInputState& in = CameraInput();
    // (the PC's camera has no pull towards the movement cursor)
    if (!mouse && !in.uiOpt1 && in.movementCursorState != 0) {
        // the movement cursor pulls the camera round (_FollowCursorFactor / _FollowCursorResist)
        const float az = Zero_atan2(in.movementCursorPos.z - refFiltered.z, in.movementCursorPos.x - refFiltered.x);
        r = resist + followCursorResist;
        pan = followCursorFactor * SubtractAngles(az, azimuth) + 0.0f;
    }
    if (state == 1) {
        if (1e-06f < std::fabs(stick))
            pan += ((in.camFlags >> 3) & 1 ? -1.0f : 1.0f) * stick * azimuthAccel[size_t(view)];
    } else {
        stick = 0;
    }
    azimuthVel += (pan - r * azimuthVel) * dt;
    azimuth += azimuthVel * dt;
    CFCamMisc::RenormAng(&azimuth);
    inclVel += (0.0f - resist * inclVel) * dt;
    float incl = inclination + inclVel * dt;
    inclination = incl;
    float lo = minInclination;
    if (lo <= incl) {
        lo = incl;
        if (maxInclination < incl) lo = maxInclination;
    }
    inclination = lo;
}

void CMainCamera::UpdateSteadycam(float dt) {
    if (0.01f < defaultRadius[0] - defaultRadius[1]) {
        // (+0x1d8 / +0x1dc: the two views' radii; the steadycam strength by the distance to the look-at point)
        const scene::Vec3 d = physics.lookat - physics.matrix.Translation();
        const float lo = nudgeSteadycamRatio;
        steady.amount = std::clamp((std::sqrt(scene::Dot(d, d)) - defaultRadius[1]) * (1.0f - lo) /
                                       (defaultRadius[0] - defaultRadius[1]) + lo,
                                   lo, 1.0f);
    }
    steady.Update(dt);
}

void CMainCamera::UpdateMotion(float dt, bool still) {
    UpdateAngularMotion(dt);
    CamInfo i = info;
    inclination = i.incl;
    float k = alLimit * dt;
    if (mouse) k *= 3.030303f;  // PC 0x10200fb0
    if (1.0f < k) k = 1.0f;
    physics.azimuthOffset += (i.autolook - physics.azimuthOffset) * k;
    physics.inclinOffset = tiltOffset[size_t(view)];
    // the collision radius: in at once, out at _CollReturnFactor
    if (i.radius < radius) radius = i.radius;
    else radius += (i.radius - radius) * collReturnFactor * dt;
    i.radius = radius;
    if (still) {
        steady.amount = 0;
        steady.Update(dt);
    } else {
        UpdateSteadycam(dt);
    }
    running.Update(std::sqrt(scene::Dot(refVel, refVel)), refPoint, refFiltered, dt);
    impact.Update(dt);
    // HUDLinearUpdate 0x1fd650 (the HUD's shake value towards its target)
    if (std::fabs(hudShakeTarget - hudShake) < std::fabs(hudShakeRate * dt)) hudShake = hudShakeTarget;
    else hudShake += (hudShakeTarget < hudShake ? -1.0f : 1.0f) * std::fabs(hudShakeRate) * dt;
    const scene::Vec3 off = CalcSimpleOffset(i);
    physics.target = refFiltered + off + steady.offset + running.GetOffsetVec();
    if (!still) {
        const float side = nudgeSide == 0 ? sideOffset[size_t(view)] : float(nudgeSide) * nudgeGrenOffset;
        const scene::Vec3 sv = CFCamMisc::SideVec(CFCamMisc::CalcFrontVec(i.azimuth, i.incl));
        physics.lookat = viewFiltered + scene::Vec3{0, lookatVertOffset[size_t(view)], 0} + sv * side + steady.offset +
                         running.GetOffsetVec();
    }
    physics.shake = (running.IsOff() ? 0.0f : running.shake) + impact.level + hudShake;
    physics.Update(dt, still, Direct());
}

// HandleMsg(MNudgeCamera) 0x239f58: the azimuth and the inclination (clamped to the limits) pushed by the message's
// amounts x the nudge speeds x its time
void CMainCamera::HandleNudge(float az, float incl, float dt) {
    azimuth = azimuth + az * nudgeAzimuthSpeed * dt;
    const float v = inclination + incl * nudgeInclinSpeed * dt;
    inclination = v < minInclination ? minInclination : maxInclination < v ? maxInclination : v;
}

// FSW PC 0x101ffe50: no dead zone and no square-up; the movement cursor follows the turn as in 0x2389a0; the zoom
// halves the turn (DAT_106daca4 = 0.5, s_ZoomRotSpeed); y moves the inclination by 0.4 x y per call (no dt) in the
// team follow state, clamped to the limits. x is a displacement there too, 0.75 x x (DAT_106dc784) added by the
// frame's 0x10200450; added here, so the frame that brings the counts shows them.
void CMainCamera::HandlePcAxes(float x, float y) {
    CMovementCursor* mc = CMovementCursor::Get();
    if (x == 0.0f) {
        if (mc->state == CMovementCursor::kStateCamera) mc->SetActiveState(CMovementCursor::kStateResting, mc->GetSoldierPos());
    } else if (mc->state != CMovementCursor::kStateOff) {
        mc->SetActiveState(CMovementCursor::kStateCamera, mc->GetSoldierPos());
    }
    if (state == 1) {
        float turn, tilt;
        PcTurn(x, y, &turn, &tilt);
        azimuth += turn;
        CFCamMisc::RenormAng(&azimuth);
        const float v = inclination + tilt;
        inclination = v < minInclination ? minInclination : maxInclination < v ? maxInclination : v;
    }
}

void CMainCamera::PcTurn(float x, float y, float* turn, float* tilt) const {
    const uint32_t f = CameraInput().camFlags;
    if ((flags >> 3) & 1) x *= 0.5f;
    *turn = ((f >> 3) & 1 ? -0.75f : 0.75f) * x;
    *tilt = ((f >> 1) & 1 ? 0.4f : -0.4f) * y;
}

OrbitPose CMainCamera::Orbit() const {
    OrbitPose p;
    p.reference = refFiltered, p.viewed = viewFiltered;
    p.offset = steady.offset + running.GetOffsetVec();
    p.radius = radius, p.vertical = info.vert, p.lookHeight = lookatVertOffset[size_t(view)];
    p.side = info.side;
    p.lookSide = nudgeSide == 0 ? sideOffset[size_t(view)] : float(nudgeSide) * nudgeGrenOffset;
    p.azimuth = info.azimuth, p.inclination = info.incl;
    p.minInclination = minInclination, p.maxInclination = maxInclination;
    p.azimuthOffset = physics.azimuthOffset, p.inclOffset = physics.inclinOffset;
    p.lookatDist = physics.lookatDist, p.lookatDist2 = physics.lookatDist2;
    p.shake[0] = physics.shaken[0], p.shake[1] = physics.shaken[1];
    return p;
}

scene::Mat4 OrbitPose::Matrix() const {
    const scene::Vec3 f = CFCamMisc::CalcFrontVec(azimuth, inclination), s = CFCamMisc::SideVec(f);
    const scene::Vec3 pos = reference + offset + scene::Vec3{0, vertical, 0} - f * radius + s * side;
    const scene::Vec3 a = viewed + offset + scene::Vec3{0, lookHeight, 0} + s * lookSide - pos;
    const float dist = std::sqrt(scene::Dot(a, a));
    float az = scene::det::Atan2(a.z, a.x), incl = scene::det::Atan2(a.y, std::sqrt(a.x * a.x + a.z * a.z));
    az += azimuthOffset * (lookatDist < dist ? lookatDist / dist : 1.0f);
    incl += inclOffset * (lookatDist2 < dist ? lookatDist2 / dist : 1.0f);
    scene::Mat4 m;
    CFCamMisc::CalcOrient(az + shake[0], incl + shake[1], &m);
    m.m[3][0] = pos.x, m.m[3][1] = pos.y, m.m[3][2] = pos.z, m.m[3][3] = 1;
    return m;
}

float CMainCamera::LiveAutolook() const {
    CamInfo i = info;
    return CalcAutolook(i) ? i.autolook : 0.0f;
}

// Both switches turn the camera to the movement cursor (from the reference soldier, less the walls' autolook), look at
// it from where the camera is, and centre the pointer.
void CMainCamera::SetPcZoom(bool on) {
    flags = on ? flags | 8u : flags & ~8u;
    const CMovementCursor* mc = CMovementCursor::Get();
    if (mc->state == CMovementCursor::kStateOff || reference < 0) return;
    const scene::Vec3 ref = NodePos(referenceTarget >= 0 ? referenceTarget : reference), at = mc->loc.pos;
    azimuth = scene::det::Atan2(at.z - ref.z, at.x - ref.x) - LiveAutolook();
    CFCamMisc::RenormAng(&azimuth);
    const scene::Vec3 d = at - physics.matrix.Translation();
    const float v = scene::det::Atan2(d.y, scene::det::Hypot(d.x, d.z)) - tiltOffset[size_t(view)];
    inclination = v < minInclination ? minInclination : maxInclination < v ? maxInclination : v;
    kbm::CentrePointer();
}

void CMainCamera::HandleAxes(float x, float y, float dt) {
    CameraInputState& in = CameraInput();
    float sx = x, sy = y;
    SquareUpInput(x, y, &sx);
    const bool ax = DeadzoneHelper(&sx), ay = DeadzoneHelper(&sy);
    CMovementCursor* mc = CMovementCursor::Get();
    if (!ax) {
        if (mc->state == CMovementCursor::kStateCamera) mc->SetActiveState(CMovementCursor::kStateResting, mc->GetSoldierPos());
    } else if (mc->state != CMovementCursor::kStateOff && mc->state != CMovementCursor::kStateCamera) {
        mc->SetActiveState(CMovementCursor::kStateCamera, mc->GetSoldierPos());
    }
    if ((flags >> 3) & 1) sx *= 0.5f;  // s_ZoomRotSpeed 0x70e6b8
    stick = sx;
    if (state == 1) {
        const float inv = (in.camFlags >> 1) & 1 ? -1.0f : 1.0f;
        if (!in.targetCursorActive && !in.grenadeCursorActive && !((flags >> 3) & 1)) {
            // the stick's y sets the inclination between the default and the limits
            float t = -sy * inv, lim = maxInclination;
            if (t < 0.0f) t = -t, lim = minInclination;
            inclination = defaultInclination[size_t(view)] + (lim - defaultInclination[size_t(view)]) * t;
        } else {
            const float v = inclination - sy * inv * targInclinSpeed * dt;
            inclination = v < minInclination ? minInclination : maxInclination < v ? maxInclination : v;
        }
    }
    if (!ax && !ay) {
        if (in.targetCursorActive && in.targetCursorState == 2) in.targetCursorState = 3;
        if (in.grenadeCursorActive && in.grenadeCursorState == 2) in.grenadeCursorState = 3;
    } else {
        if (in.targetCursorActive && in.targetCursorState != 2) in.targetCursorState = 2;
        if (in.grenadeCursorActive && in.grenadeCursorState != 2) in.grenadeCursorState = 2;
    }
}

void CMainCamera::CalcTargetInfo(CamInfo& i) {
    // the autolook kept while flags bit 3 (zoomed) is set: gp-0x4d60 / gp-0x4d5c (statics of the function)
    static bool saved[2]{};
    static float autolook[2]{};
    bool& s_saved = saved[coop::Index()];
    float& s_autolook = autolook[coop::Index()];
    CalcCollision(i);
    if (!s_saved) {
        s_autolook = i.autolook;
        s_saved = true;
    }
    if (!((flags >> 3) & 1)) {
        CalcAutolook(i);
        s_autolook = i.autolook;
    } else {
        i.autolook = s_autolook;
    }
    const CameraInputState& in = CameraInput();
    if (!mouse && !in.uiOpt1 && in.movementCursorState != 0) {  // (not in the PC's 0x10202bb0)
        i.azimuth -= followCursorPanMult * i.autolook;
        CalcCollision(i);
    }
}

namespace {
// the y rotation the camera's ray fans use (rows (c, 0, -s), (0, 1, 0), (s, 0, c); ZeroMatrix::RotateVector: v * M)
scene::Vec3 RotY(const scene::Vec3& v, float s, float c) { return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c}; }
}  // namespace

void CMainCamera::CalcCollision(CamInfo& i) const {
    float factor = collRayFactor < 1e-06f ? 1.0f : collRayFactor;  // (the original stores the 1 back)
    CamInfo wide = i;
    const float full = i.radius + collBuffer;
    wide.radius = full;
    const scene::Vec3 o = CalcSimpleOffset(wide);
    const scene::Vec3 from = i.pos + scene::Vec3{0, i.vert, 0};
    scene::Vec3 hit;
    float r = full;
    if (CPhysicsManager::TraceLine(from, i.pos + o, &hit, nullptr, false, true)) {
        const scene::Vec3 d = hit - from;
        r = (full - (full - std::sqrt(scene::Dot(d, d)))) - collBuffer;
        if (full <= r) r = full;
    }
    for (int side = 0; side < 2; ++side) {
        const float a = side == 0 ? -collRayAngle : collRayAngle;
        const float sn = scene::det::Sin(a), cs = scene::det::Cos(a);
        scene::Vec3 v = o;
        float k = 1.0f;
        for (int n = 0; n < collRaysPerSide; ++n) {
            v = RotY(v, sn, cs);
            if (CPhysicsManager::TraceLine(from, i.pos + v, &hit, nullptr, false, true)) {
                const scene::Vec3 d = hit - from;
                const float rr = (full - k * (full - std::sqrt(scene::Dot(d, d)))) - collBuffer;
                if (rr < r) r = rr;
            }
            k *= factor;
        }
    }
    if (r < collMinRadius) r = collMinRadius;
    if (i.radius < r) r = i.radius;
    i.radius = r;
}

bool CMainCamera::CalcAutolook(CamInfo& i) const {
    i.autolook = 0;
    const scene::Vec3 cam = i.pos + CalcSimpleOffset(i);
    const scene::Vec3 fr = CFCamMisc::CalcFrontVec(i.azimuth, i.incl);
    scene::Vec3 f{fr.x, 0, fr.z};
    const float l = std::sqrt(f.x * f.x + f.z * f.z);
    if (1e-06f <= l) f = f * (1.0f / l);
    else f = {};
    f = f * alFrontDist;
    for (int side = 0; side < 2; ++side) {
        const float sgn = side == 0 ? -1.0f : 1.0f;
        scene::Vec3 d = RotY(f, scene::det::Sin(sgn * alInnerAngle), scene::det::Cos(sgn * alInnerAngle));
        const float sn = scene::det::Sin(sgn * alRayAngle), cs = scene::det::Cos(sgn * alRayAngle);
        for (int n = 0; n < alRaysPerSide; ++n) {
            scene::Vec3 hit;
            if (CPhysicsManager::TraceLine(cam, cam + d, &hit, nullptr, false, false)) {
                const scene::Vec3 h = hit - cam;
                float dist = std::sqrt(scene::Dot(h, h));
                if (dist < alCutoffDist) dist = alCutoffDist;
                i.autolook += sgn * alFactor * (alFrontDist - dist) * i.radius;
            }
            d = RotY(d, sn, cs);
        }
    }
    return 1e-06f < std::fabs(i.autolook);
}

scene::Vec3 CMainCamera::CalcSimpleOffset(const CamInfo& i) const {
    const scene::Vec3 f = CFCamMisc::CalcFrontVec(i.azimuth, i.incl);
    const scene::Vec3 s = CFCamMisc::SideVec(f);
    return {(i.vert * 0.0f - f.x * i.radius) + s.x * i.side, (i.vert * 1.0f - f.y * i.radius) + s.y * i.side,
            (i.vert * 0.0f - f.z * i.radius) + s.z * i.side};
}

void CMainCamera::CutTo(ZeroWorld& w, int object) {
    m_world = &w;
    const scene::Vec3 cam = physics.matrix.Translation();
    const scene::Vec3 obj = Position(w, object);
    float az = Zero_atan2(obj.z - cam.z, obj.x - cam.x);
    CFCamMisc::RenormAng(&az);
    const int t = w.Find(object, TargetNodeCrc());
    CamInfo ci;
    ci.pos = Position(w, t >= 0 ? t : object);
    ci.radius = defaultRadius[size_t(view)];
    ci.azimuth = az;
    ci.incl = defaultInclination[size_t(view)];
    ci.vert = refVertOffset[size_t(view)] + vertExtra;
    ci.autolook = 0;
    ci.side = nudgeSide == 0 ? sideOffset[size_t(view)] : float(nudgeSide) * nudgeGrenOffset;
    CalcTargetInfo(ci);
    const scene::Vec3 off = CalcSimpleOffset(ci);
    SetViewedObject(w, object, true);
    SetReferenceObject(w, object, true);
    SetState(1);
    azimuth = ci.azimuth;
    inclination = ci.incl;
    physics.CutTo(ci.pos + off, ci.azimuth, ci.incl);
}

namespace {
// FUN_002370c0: v's horizontal part normalised (false, and zero, below a length of 1e-06)
bool FlatNormal(const scene::Vec3& v, scene::Vec3* out) {
    *out = {v.x, 0.0f, v.z};
    const float len = std::sqrt(v.x * v.x + v.z * v.z);
    if (len < 1e-06f) {
        *out = {};
        return false;
    }
    *out = *out * (1.0f / len);
    return true;
}
// the flyby table 0x4fe8f0: the TFlyby for [CalcSector][CalcTurn]
constexpr int kFlybyTable[6][4] = {{0, 0, 0, 0}, {1, 0, 2, 3}, {1, 2, 2, 3},
                                   {1, 3, 2, 3}, {1, 3, 2, 2}, {1, 3, 2, 0}};
}  // namespace

int CMainCamera::CalcSector(const scene::Vec3& pos, const scene::Vec3& fwd, const scene::Vec3& dest) const {
    scene::Vec3 v, d;
    if (!FlatNormal(dest - pos, &v) || !FlatNormal(fwd, &d)) return 0;
    const float dot = scene::Dot(d, v);
    if (frontSector < dot) return 0;
    if (dot < rearSector) return 3;
    const float s = scene::Dot(scene::Vec3{-d.z, 0.0f, d.x}, v);
    if (0.0f < s) return sideSector < dot ? 1 : 2;
    return sideSector < dot ? 5 : 4;
}

int CMainCamera::CalcTurn(const scene::Vec3& from, const scene::Vec3& to) const {
    scene::Vec3 a, b;
    if (!FlatNormal(from, &a) || !FlatNormal(to, &b)) return 0;
    const float dot = scene::Dot(a, b);
    if (straight < dot) return 0;
    if (dot < uTurn) return 2;
    return scene::Dot(scene::Vec3{-a.z, 0.0f, a.x}, b) <= 0.0f ? 3 : 1;
}

int CMainCamera::PickFlyby(const scene::Vec3& pos, const scene::Vec3& fwd, const scene::Vec3& dest,
                           const scene::Vec3& facing) const {
    const float dx = dest.x - pos.x, dz = dest.z - pos.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    if (dist < 1.0f) return 0;
    const int sector = CalcSector(pos, fwd, dest);
    if (dist <= maxSlideDist && !CPhysicsManager::TraceLine(pos, dest, nullptr, nullptr, false, false))
        return kFlybyTable[sector][CalcTurn(fwd, facing)];
    return sector == 0 ? 0 : 2;
}

float CMainCamera::GetAzimuthFrom(int object) const {
    if (object < 0 || !m_world) return 0.0f;
    const scene::Mat4 m = m_world->World(object);
    float a = Zero_atan2(m.m[0][2], m.m[0][0]) + 1.5707964f;
    CFCamMisc::RenormAng(&a);
    return a;
}

bool CMainCamera::IsTargetObscured(float dist) const {
    const scene::Vec3 pos = physics.matrix.Translation();
    const scene::Vec3 d = physics.target - pos;
    const float len2 = scene::Dot(d, d);
    if (len2 < 1e-12f) return false;
    scene::Vec3 end = physics.target;
    if (dist * dist <= len2) end = pos + d * (1.0f / std::sqrt(len2)) * dist;
    return CPhysicsManager::TraceLine(pos, end, nullptr, nullptr, false, false);
}

bool CMainCamera::CutPastObstruction() {
    const scene::Vec3 pos = physics.matrix.Translation();
    scene::Vec3 hit, n;
    if (!CPhysicsManager::TraceLine(physics.lookat, pos, &hit, &n, false, false)) {
        // the look-at point sees the camera: the position target comes back in front of what is between them
        if (!CPhysicsManager::TraceLine(physics.target, pos, &hit, &n, false, false)) return false;
        physics.target = hit + n * 0.1f;
    } else {
        const scene::Vec3 dh = hit - pos;
        if (scene::Dot(dh, dh) < 1.0f && 0.1f < scene::Dot(n, physics.matrix.Row(0))) {
            // a wall right at the camera, facing along the view: the camera stands off it and loses the velocity
            // into it
            physics.matrix.m[3][0] = hit.x + n.x * 0.1f;
            physics.matrix.m[3][1] = hit.y + n.y * 0.1f;
            physics.matrix.m[3][2] = hit.z + n.z * 0.1f;
            physics.matrix.m[3][3] = 1.0f;
            physics.velocity = physics.velocity - n * scene::Dot(physics.velocity, n);
            return false;
        }
        const scene::Vec3 p = hit + n * 0.1f;
        if (!CPhysicsManager::TraceLine(physics.target, p, &hit, &n, false, false)) physics.target = p;
        else physics.target = hit + n * 0.1f;
    }
    physics.Cut();
    return true;
}

namespace {
bool Arrived(const CCameraPhysics& p, float dist2) {
    const scene::Vec3 d = p.matrix.Translation() - p.target;
    return scene::Dot(d, d) < dist2;
}
}  // namespace

void CMainCamera::UpdatePanTowards(float dt) {
    UpdateMotion(dt, false);
    if (!(std::fabs(SubtractAngles(physics.azimuth.value, physics.azimuth.target)) < 0.06f)) return;
    if (viewed >= 0) {
        const scene::Vec3 d = NodePos(viewed) - physics.matrix.Translation();
        if (cutDist * cutDist < scene::Dot(d, d)) {
            CutTo(*m_world, viewed);
            return;
        }
    }
    SetReferenceObject(*m_world, viewed, true);
    SetState(3);
}

void CMainCamera::UpdateFlyState(float dt) {
    azimuth = GetAzimuthFrom(reference);
    UpdateMotion(dt, false);
    if (IsTargetObscured(flybyCutDist) && CutPastObstruction()) SetState(7);
    else if (Arrived(physics, 0.010000001f)) SetState(1);
}

void CMainCamera::UpdateFlyReverse(float dt) {
    azimuth = GetAzimuthFrom(reference);
    UpdateMotion(dt, false);
    if (IsTargetObscured(1.0f)) {
        physics.Cut();
    } else if (!Arrived(physics, 0.010000001f)) {
        return;
    }
    SetViewedObject(*m_world, reference, true);
    SetState(5);
}

void CMainCamera::UpdateRealign(float dt) {
    UpdateMotion(dt, false);
    if (std::fabs(SubtractAngles(physics.azimuth.value, physics.azimuth.target)) < 0.06f) {
        SetReferenceObject(*m_world, viewed, true);
        SetState(1);
    }
}

void CMainCamera::UpdateSlide(float dt) {
    // the look-at point slides with the camera: the camera position less the offset, at the look-at height
    const scene::Vec3 off = CalcSimpleOffset(info);
    physics.lookat = physics.matrix.Translation() - off + scene::Vec3{0, lookatVertOffset[size_t(view)], 0};
    UpdateMotion(dt, true);
    if (IsTargetObscured(flybyCutDist) && CutPastObstruction()) {
        SetState(7);
        SetViewedObject(*m_world, reference, true);
    } else if (Arrived(physics, 0.1f * 0.1f)) {  // (gp-0x6e58: 0.1)
        SetState(1);
    }
}

void CMainCamera::UpdateFlyStraightAt(float dt) {
    UpdateMotion(dt, false);
    if (Arrived(physics, 0.010000001f)) SetState(1);
}

void CMainCamera::SwitchViewTo(ZeroWorld& w, int object, int flyby) {
    m_world = &w;
    const scene::Vec3 camPos = physics.matrix.Translation();
    const scene::Vec3 camFwd = physics.matrix.Row(0);
    const float az = GetAzimuthFrom(object);
    const int t = w.Find(object, TargetNodeCrc());
    const scene::Vec3 tpos = Position(w, t >= 0 ? t : object);
    // where the camera would stand behind the soldier at an azimuth (the CCamInfo, CalcTargetInfo, the simple offset)
    auto standAt = [&](float azimuthIn) {
        CamInfo ci;
        ci.pos = tpos;
        ci.radius = defaultRadius[size_t(view)];
        ci.azimuth = azimuthIn;
        ci.incl = defaultInclination[size_t(view)];
        ci.vert = refVertOffset[size_t(view)] + vertExtra;
        ci.autolook = 0;
        ci.side = nudgeSide == 0 ? sideOffset[size_t(view)] : float(nudgeSide) * nudgeGrenOffset;
        CalcTargetInfo(ci);
        return ci.pos + CalcSimpleOffset(ci);
    };
    const scene::Vec3 dest = standAt(az);
    const scene::Vec3 r0 = w.World(object).Row(0);
    const scene::Vec3 facing{-r0.z, 0.0f, r0.x};
    bool picked = false;
    if (flyby == 4) {
        int f = 4;
        const float dx = tpos.x - camPos.x, dz = tpos.z - camPos.z;
        if (std::sqrt(dx * dx + dz * dz) < veryCloseDist &&
            !CPhysicsManager::TraceLine(camPos, standAt(azimuth), nullptr, nullptr, false, false))
            f = 1;  // very close with a clear line: a slide at the current azimuth
        if (f != 4) {
            flyby = f;
        } else {
            picked = true;
            flyby = PickFlyby(camPos, camFwd, dest, facing);
        }
    }
    inclination = defaultInclination[size_t(view)];
    const scene::Vec3 d = Position(w, object) - camPos;
    if (cutDist * cutDist < scene::Dot(d, d) && flyby != 2) {
        CutTo(w, object);
        return;
    }
    switch (flyby) {
    case 1:
        SetViewedObject(w, object, true);
        SetReferenceObject(w, object, true);
        if (picked) azimuth = az;
        SetState(6);
        break;
    case 2:
        SetViewedObject(w, object, true);
        SetState(2);
        break;
    case 3:
        SetReferenceObject(w, object, true);
        azimuth = az;
        SetState(4);
        break;
    default:  // 0 and the rest: the fly
        SetViewedObject(w, object, true);
        SetReferenceObject(w, object, true);
        SetState(3);
        break;
    }
}

// ---- the effects
void CSteadyCamFX::Update(float dt) {
    timer -= dt;
    if (timer < 0.0f) {
        ZeroRandom* r = CRandomManager::Get()->GetCameraRand();
        const float x = r->GetRandFloat() * 2.0f - 1.0f, y = r->GetRandFloat() * 2.0f - 1.0f,
                    z = r->GetRandFloat() * 2.0f - 1.0f;  // ZeroRandom::GetRandVec: three GetRandCentered
        target = scene::Vec3{x, y, z} * mag;
        timer += (maxT - minT) * CRandomManager::Get()->GetCameraRand()->GetRandFloat() + minT;
        if (timer < 0.0f) timer = 0;
    }
    vel.x += ((target.x * amount - vel.x * resist) - offset.x) * dt;
    vel.y += ((target.y * amount - vel.y * resist) - offset.y) * dt;
    vel.z += ((target.z * amount - vel.z * resist) - offset.z) * dt;
    offset = offset + vel * dt;
}

void CSteadyCamFX::Read(ZeroFile& f) {
    f.ReadToken("_Steady_Mag", " = %f", &mag);
    f.ReadToken("_Steady_Resist", " = %f", &resist);
    f.ReadToken("_Steady_MinT", " = %f", &minT);
    f.ReadToken("_Steady_MaxT", " = %f", &maxT);
}

void CRunningCamFX::Update(float speedIn, const scene::Vec3& raw, const scene::Vec3& filtered, float dt) {
    constexpr float kRate = 20.0f;  // (the .sdata float at 0x70ecac)
    if (dt < 0.0001f) return;
    if (10.0f < speedIn) speedIn = 0.0f;
    speed = speed * 0.2f + speedIn * 0.8f;
    if (threshold < speed) {
        if (state != 1) state = 1, offsetY = 0;
    } else if (state == 1) {
        state = 2;
    }
    if (state == 0) {
        level = speed = offsetY = 0;
        return;
    }
    level += (state == 2 ? -kRate : kRate) * amplitude * dt;
    if (level > 1.0f) level = 1.0f;
    else if (level <= 0.0f) {
        level = 0, state = 0, offsetY = 0;
        return;
    }
    offsetY = level * (raw.y - filtered.y);
}

void CRunningCamFX::Read(ZeroFile& f) {
    f.ReadToken("_RunFX_Threshold", " = %f", &threshold);
    f.ReadToken("_RunFX_Amplitude", " = %f", &amplitude);
    f.ReadToken("_RunFX_Frequency", " = %f", &frequency);
    f.ReadToken("_RunFX_ShakeMagnitude", " = %f", &shake);
}

void CImpactCamFX::Update(float dt) {
    if (duration < 1e-06f) {
        level = 0;
        return;
    }
    level -= (magnitude / duration) * dt;
    if (level < 0.0f) level = 0;
}

void CImpactCamFX::Begin(float scale) {
    if (level < scale * magnitude) level = scale * magnitude;
}

void CImpactCamFX::Read(ZeroFile& f) {
    f.ReadToken("_ImpactFX_Magnitude", " = %f\n", &magnitude);
    f.ReadToken("_ImpactFX_Duration", " = %f\n", &duration);
}

CameraInputState& CameraInput() {
    static CameraInputState s[2];
    return s[coop::Index()];
}

bool DeadzoneHelper(float* v) {
    float f = *v;
    if (0.5f < std::fabs(f)) {
        f -= (0.0f <= f ? 1.0f : -1.0f) * 0.5f;
        *v = f + f;
        return true;
    }
    *v = 0.0f;
    return false;
}

void SquareUpInput(float x, float y, float* out) {
    const float x2 = x * x, y2 = y * y;
    if (x2 < 1e-06f || y2 < 1e-06f) {
        *out = x;
        return;
    }
    if (y2 < x2) *out = (x < 0.0f ? -1.0f : 1.0f) * std::sqrt(x2 + y2);
    else *out = (x * (y < 0.0f ? -1.0f : 1.0f) * std::sqrt(x2 + y2)) / y;
    *out = *out < -1.0f ? -1.0f : 1.0f < *out ? 1.0f : *out;
}

// ---- ZeroCamera
void ZeroCamera::SetZoom(float fovIn, float nearIn, float farIn, float zoomIn) {
    float z = std::fabs(zoomIn) < 0.25f ? 0.25f : std::fabs(zoomIn);
    if (8.0f < z) z = 8.0f;
    float f = std::fabs(fovIn) < 0.0001f ? 0.0001f : std::fabs(fovIn);
    if (3.138451f < f) f = 3.138451f;
    fov = f, farZ = std::fabs(farIn), nearZ = std::fabs(nearIn), zoom = z;
}

void ZeroCamera::SetZoom(float zoomIn) {
    float z = std::fabs(zoomIn) < 0.25f ? 0.25f : std::fabs(zoomIn);
    if (8.0f < z) z = 8.0f;
    zoom = z;
}

scene::ZeroCameraView ZeroCamera::View(float farPlane) const {
    scene::ZeroCameraView v;
    // SetFrustum
    const float cot = scene::det::Cos(fov * 0.5f) / scene::det::Sin(fov * 0.5f);
    const float a4 = cot * zoom, a8 = a4 * 1.3333334f;  // GetAspectRatio: 0x3faaaaab
    const float ac = farPlane / (farPlane - nearZ), b0 = -nearZ * ac;
    for (auto& r : v.proj.m)
        for (float& x : r) x = 0;
    v.proj.m[0][2] = ac, v.proj.m[0][3] = 1, v.proj.m[1][1] = a8, v.proj.m[2][0] = a4, v.proj.m[3][2] = b0;
    // UpdatePosition: the view = the inverse of the world matrix (identity when singular)
    if (!scene::Inverse(local, &v.view)) v.view = scene::Mat4();
    v.halfW = halfW, v.halfH = halfH, v.nearZ = nearZ, v.farZ = farZ;
    v.zoomX = viewZoomX, v.zoomY = viewZoomY;
    return v;
}

// ---- CBlendCam
void CBlendCam::SwapAxes(const scene::Mat4& in, bool swap, scene::Mat4* out) {
    if (!swap) {
        *out = in;
        return;
    }
    scene::Mat4 r = in;
    for (int i = 0; i < 3; ++i) r.m[0][i] = -in.m[2][i], r.m[2][i] = in.m[0][i];
    r.m[0][3] = r.m[1][3] = r.m[2][3] = 0.0f;
    r.m[3][3] = 1.0f;
    *out = r;
}

void CBlendCam::SetWorldMatrix(const scene::Mat4& m) {
    m_cur = m_out = m;
    // CSteadyCamFX::Reset 0x23d758: the offset cleared, the next target after a random time
    m_steady.offset = scene::Vec3{};
    m_steady.timer = (m_steady.maxT - m_steady.minT) * CRandomManager::Get()->GetCameraRand()->GetRandFloat() +
                     m_steady.minT;
}

void CBlendCam::BeginBlend(const scene::Mat4& from, ZeroWorld* w, int object, float rate, float cap, bool swap) {
    SetWorldMatrix(from);
    m_fixedTarget.reset();
    m_swap = swap;
    m_world = w;
    m_object = object;
    m_rate = rate, m_cap = cap, m_t = 0.0f;
}

void CBlendCam::BeginBlend(const scene::Mat4& from, const scene::Mat4& target, float rate, float cap) {
    BeginBlend(from, nullptr, -1, rate, cap, false);
    m_fixedTarget = target;
}

void CBlendCam::BeginZoom(float from, float to, float time) {
    m_zoom = from, m_zoomTo = to;
    if (time <= 1e-06f) {
        m_zoom = to;
        return;
    }
    m_zoomRate = (to - from) / time;
}

void CBlendCam::Update(float dt) {
    // CSteadyCamFX (amount 0: only its camera random draws, 4 per expiry; in the mout1_start state draws 7..10 after
    // ResetSeeds(0x12345678) are this camera's target and timer) and CImpactCamFX, every sub-step, viewed or not
    m_steady.Update(dt);
    m_impact.Update(dt);
    HUDLinearUpdate(m_lin, m_linTo, m_linRate, dt);
    if (!(flags & 2)) return;
    const scene::Mat4* target = m_fixedTarget ? &*m_fixedTarget : nullptr;
    if (!target && m_world && m_object >= 0) target = &m_world->World(m_object);
    if (!target) return;
    m_t += m_rate * dt;
    if (m_cap < m_t) {
        m_t = m_cap;
        SwapAxes(*target, m_swap, &m_cur);
    } else if (1e-06f < m_t) {
        const float f = m_t * dt;
        if (f < 0.999999f) {
            scene::Mat4 to;
            SwapAxes(*target, m_swap, &to);
            scene::Quat q = scene::Interpolate(QuatFromMatrix(m_cur), QuatFromMatrix(to), f);
            const float n = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            q.x *= n, q.y *= n, q.z *= n, q.w *= n;
            const float g = 1.0f - f;
            const scene::Vec3 p = m_cur.Translation() * g + target->Translation() * f;
            m_cur = scene::PoseMatrix(q, p);
        } else {
            SwapAxes(*target, m_swap, &m_cur);
        }
    }
    const float step = std::fabs(m_zoomRate * dt);
    if (1e-06f < step) {
        if (std::fabs(m_zoomTo - m_zoom) < step) m_zoom = m_zoomTo;
        else m_zoom += m_zoomRate * dt;
    }
    m_out = m_cur;
    m_out.m[3][0] += m_steady.offset.x;
    m_out.m[3][1] += m_steady.offset.y;
    m_out.m[3][2] += m_steady.offset.z;
}

// ---- CCameraManager
CCameraManager* CCameraManager::Get() {
    static CCameraManager m[2];
    return &m[coop::Index()];
}

void CBlendCam::LinearVibe(float level, float time) { HUDLinearSetup(m_lin, level, m_linTo, m_linRate, time); }

void CCameraManager::Reset() {
    m_main = CMainCamera();
    m_event = CEventCamera();
    m_blend = CBlendCam();
    m_slots.fill(&m_dummy);
    m_slots[kCamMain] = &m_main;  // the constructors' RegisterCamera
    m_slots[kCamEvent] = &m_event;
    m_slots[kCamBlend] = &m_blend;
    m_active = m_viewed = m_input = -1;
    m_stack.fill(-1);
    m_stackCount = 0;
    m_rest = 0;
    m_prev = m_curr = scene::Mat4();
    m_shaking = false;
}

bool CCameraManager::Setup(ZeroFile* ini) {
    // (the AI manager's message group: AI task)
    if (ini && ini->IsOpen())
        for (CCamera* c : m_slots) c->Read(*ini);  // ReadINI: the same file goes from slot to slot
    SetActiveCamera(kCamMain);
    return true;
}

void CCameraManager::SetActiveCamera(int id) {
    if (id < 0 || id >= kCamCount || m_active == id) return;
    if (m_active >= 0) m_slots[size_t(m_active)]->flags &= ~2u;
    m_active = id;
    m_slots[size_t(id)]->flags |= 2u;
    m_input = id;                // SetInputCapture
    if ((id < 3 || id > 5) && m_viewed != id) {  // SetViewedCamera unless the remapped id is 3..5
        m_viewed = id;
        ++cameraCuts;
    }
}

void CCameraManager::BeginGPSFlyin(ZeroWorld* w, int humanNode, bool isGpsSoldier, bool hudFlag1000) {
    if (!w || humanNode < 0 || hudFlag1000 || !isGpsSoldier) return;
    const int bone = w->Find(humanNode, CalcStrID("Right_Grab_Bone"));
    if (bone < 0 || m_active < 0) return;
    // (GetCamera(10)'s BlendCamCast: the blend camera itself)
    m_blend.BeginBlend(m_slots[size_t(m_active)]->GetWorldMatrix(), w, bone, 12.0f, 25.0f, true);
    m_blend.BeginZoom(1.0f, 2.0f, 2.0f);
    SetActiveCamera(kCamBlend);
    m_flyin = true;
}

// 0x231b58. Consecutive fixed shots blend from the viewed camera's current pose.
void CCameraManager::BlendCamMoveTo(const scene::Vec3& position, const scene::Vec3& lookAt, float rate,
                                    float zoom, float zoomTime, bool checkObstruction) {
    const scene::Mat4 mainPose = m_main.GetWorldMatrix();
    scene::Vec3 hit;
    if (checkObstruction &&
        CHavokUtils::CastRay(position, mainPose.Translation(), nullptr, &hit, nullptr, nullptr, 3)) {
        const scene::Vec3 start = hit + scene::Normalize(position - hit) * 0.05f;
        scene::Mat4 pose = mainPose;
        pose.m[3][0] = start.x;
        pose.m[3][1] = start.y;
        pose.m[3][2] = start.z;
        m_blend.SetWorldMatrix(pose);
        SetActiveCamera(kCamBlend);
    }

    const scene::Mat4 from = m_viewed >= 0 ? m_slots[size_t(m_viewed)]->GetWorldMatrix() : mainPose;
    scene::Mat4 target;
    CFCamMisc::CalcMat(position, lookAt, &target);
    m_blend.BeginBlend(from, target, rate, 50.0f);
    if (zoom > 1e-06f) m_blend.BeginZoom(m_blend.GetZoom(), zoom, zoomTime);
    SetActiveCamera(kCamBlend);
    m_flyin = false;
}

void CCameraManager::BlendCamBackToMain() {
    if (m_active != kCamBlend) return;
    SetActiveCamera(kCamMain);
    m_main.SetWorldMatrix(m_blend.GetWorldMatrix());
}

void CCameraManager::PushActiveCamera() {
    if (m_stackCount < 7) m_stack[size_t(m_stackCount)] = m_active;
    ++m_stackCount;
}

int CCameraManager::PopActiveCamera() {
    if (m_stackCount <= 0) return -1;
    const int i = --m_stackCount;
    if (i >= 7) return -1;  // (the original reads past its 7 slots here; nothing pushes that deep)
    const int id = m_stack[size_t(i)];
    m_stack[size_t(i)] = -1;
    if (id >= 0) SetActiveCamera(id);
    return id;
}

void CCameraManager::SimUpdate(float dt) {
    for (CCamera* c : m_slots) c->PreUpdate(dt);
    // (CFCamMisc::s_Timescale = 1)
    float rest = dt + m_rest, step = rest;
    while (0.001f < (step = rest)) {
        if (step < 0.01f) rest = 0.0f;
        else rest = step - 0.01f, step = 0.01f;
        for (CCamera* c : m_slots) c->Update(step);
    }
    for (CCamera* c : m_slots) c->PostUpdate();
    m_rest = step;
    m_prev = m_curr;
    if (m_viewed >= 0) m_curr = m_slots[size_t(m_viewed)]->GetWorldMatrix();
    // VisUpdate 0x232298: with the viewed slot's vibration level above 1e-6, a yaw (about y) and then a roll (about z)
    // of level x GetRandCentered() each (camera randoms; half angles level x r / 2 through the VU sin / cos), the
    // rotation = matrix rotation x yaw x roll; the position stays.
    m_shaking = false;
    const float level = m_viewed >= 0 ? m_slots[size_t(m_viewed)]->GetVibrationLevel() : 0.0f;
    if (1e-6f < std::fabs(level)) {
        auto* rand = CRandomManager::Get()->GetCameraRand();
        const float yaw = level * rand->GetRandCentered() * 0.5f;
        const float roll = level * rand->GetRandCentered() * 0.5f;
        const scene::Quat a{0, scene::det::Sin(yaw), 0, scene::det::Cos(yaw)}, b{0, 0, scene::det::Sin(roll), scene::det::Cos(roll)};
        m_shake = {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
                   a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
        m_shaking = true;
    }
}

scene::Mat4 CCameraManager::VisualMatrix() const {
    if (m_shaking) {  // the vibration of this game frame, sampled once in SimUpdate
        const scene::Quat q = scene::QuatFromMatrix(m_curr), &r = m_shake;
        const scene::Quat shaken{q.w * r.x + q.x * r.w + q.y * r.z - q.z * r.y, q.w * r.y + q.y * r.w + q.z * r.x - q.x * r.z,
                                 q.w * r.z + q.z * r.w + q.x * r.y - q.y * r.x, q.w * r.w - q.x * r.x - q.y * r.y - q.z * r.z};
        return scene::PoseMatrix(shaken, m_curr.Translation());
    }
    return m_curr;
}

void CCameraManager::VisUpdate(ZeroCamera* cam) {
    if (!cam || m_viewed < 0) return;
    cam->local = VisualMatrix();
    cam->SetZoom(m_slots[size_t(m_viewed)]->GetZoom());
    // QoL (game/pc_options.h, Field of view): the PS2's overscan scales or the PC's none, and a wider camera above
    // the PC's view. The picture, the culling, the picking and the designators all take it from here.
    Options().Projection(&cam->fov, &cam->viewZoomX, &cam->viewZoomY);
}

}  // namespace fsw::game
