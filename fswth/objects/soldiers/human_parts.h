#pragma once
// What soldiers and civilians do the same way: the pose of a bone out of the animations, turns, ways, the parts of a body
#include <cmath>
#include <iterator>
#include <type_traits>

#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/character/CCharPhys.h"

namespace fswth {

// The turn of the start and stop animations for an angle, and how much of it
inline CHuman::TTurn TurnFor(float angle, float &scale) {
    if (angle > -0.7853982f && angle < 0.7853982f) {
        scale = angle * 11.459156f;
        return CHuman::TURN_0;
    }
    if (angle < -2.3561945f) {
        scale = angle * -0.31830987f;
        return CHuman::TURN_180L;
    }
    if (angle < 0.0f) {
        scale = angle * -0.63661975f;
        return CHuman::TURN_90L;
    }
    if (angle > 2.3561945f) {
        scale = angle * 0.31830987f;
        return CHuman::TURN_180R;
    }
    scale = angle * 0.63661975f;
    return CHuman::TURN_90R;
}

inline const CAnimTrack *TrackOf(CAnimation *anim, int bone) {
    g_AnimCache.UnpackAnim(anim);
    return anim->Get(bone);
}

inline ZeroVector3 Mix(const ZeroVector3 &a, const ZeroVector3 &b, float t) {
    const float rest = 1.0f - t;
    return ZeroVector3(a.x * rest + b.x * t, a.y * rest + b.y * t, a.z * rest + b.z * t);
}

struct BonePose {
    ZeroVector3 pos;
    ZeroQuaternion rot;
};

inline BonePose GetPose(CAnimation *anim, const AnimationSet &set, int bone, float time) {
    const CAnimTrack *track = TrackOf(anim, bone);
    const CAnimBone &def = set._pBones[bone];
    return {track->GetPosition(time, &def._DefPos), track->GetRotation(time, &def._DefRot)};
}

inline BonePose Mix(const BonePose &a, const BonePose &b, float t) {
    return {Mix(a.pos, b.pos, t), Interpolate(a.rot, b.rot, t)};
}

// Adds what leads from one pose to another
inline void AddLayer(BonePose &pose, const BonePose &from, const BonePose &to) {
    pose.pos = pose.pos - from.pos + to.pos;
    pose.rot = pose.rot * from.rot.GetConjugate() * to.rot;
}

// Leaves the points of the way that he is past
inline void SkipWaypoints(CHuman &human) {
    while (auto *node = human._CurWaypoint.ptr) {
        const CHuman::CWaypoint &waypoint = node->info;
        const ZeroVector3 &pos = human._CurPos;
        if (waypoint._Normal.z * (waypoint._Pos.z - pos.z) + waypoint._Normal.y * (waypoint._Pos.y - pos.y) +
                        waypoint._Normal.x * (waypoint._Pos.x - pos.x) > 0.05f)
            return;
        human._CurWaypoint.ptr = node->next;
    }
}

// A way as waypoints with the distance from the start to each; its whole length
inline float SetWaypoints(CHuman &human, const ZeroList<ZeroVector3> &path) {
    human._Path.RemoveAll();
    float distance = 0.0f;
    ZeroVector3 pos = human._CurPos;
    for (auto *node = path.first; node; node = node->next) {
        human._EndDir = ZeroVector3(node->info.x - pos.x, 0.0f, node->info.z - pos.z);
        const float length = std::sqrt(human._EndDir.z * human._EndDir.z + human._EndDir.x * human._EndDir.x);
        distance = length + distance;
        const float scale = length != 0.0f ? 1.0f / length : 0.0f;
        pos = node->info;
        CHuman::CWaypoint waypoint;
        waypoint._Pos = pos;
        waypoint._Normal = ZeroVector3(human._EndDir.x * scale, human._EndDir.y * scale, human._EndDir.z * scale);
        waypoint._Distance = distance;
        human._Path.Append(waypoint);
    }
    return distance;
}

// The nodes and the volumes for hits of a body
inline void FindHumanParts(CHuman &man) {
    const auto Bone = [&man](CRC name) { return static_cast<ZeroObject *>(man.Find(name)); };
    man._pCog = Bone(CRC("sld1_ct_cog"));
    man._pCtGround = Bone(CRC("sld1_ct_ground"));
    man._pCtHead = Bone(CRC("sld1_ct_cervB"));
    man._pCtRightHand = Bone(CRC("sld1_ct_rt_wrist_eff"));
    man._pCtLeftHand = Bone(CRC("sld1_ct_lf_wrist_eff"));
    man._pCtNeck = Bone(CRC("sld1_ct_cervA"));
    man._pCtRightFoot = Bone(CRC("sld1_ct_rt_toes_eff_root"));
    man._pCtLeftFoot = Bone(CRC("sld1_ct_lf_toes_eff_root"));
    man._pCtLeftGrabBone = Bone(CRC("Left_Grab_Bone"));
    man._pCtRightGrabBone = Bone(CRC("Right_Grab_Bone"));
    static constexpr struct {
        CRC name;
        float radius;
        CRC from, to;
    } aLimbs[] = {
            {CRC("Bound"), 0.0f, CRC("sld1_ct_cervB"), CRC("sld1_ct_cog")},
            {CRC("leftCalf"), 0.1f, CRC("sld1_ct_lf_knee"), CRC("sld1_ct_lf_ankle_eff_root")},
            {CRC("rightCalf"), 0.1f, CRC("sld1_ct_rt_knee"), CRC("sld1_ct_rt_ankle_eff_root")},
            {CRC("leftThigh"), 0.15f, CRC("sld1_ct_lf_femur_root"), CRC("sld1_ct_lf_knee")},
            {CRC("rightThigh"), 0.15f, CRC("sld1_ct_rt_femur_root"), CRC("sld1_ct_rt_knee")},
            {CRC("torso"), 0.35f, CRC("sld1_ct_cervA"), CRC("sld1_ct_cog")},
            {CRC("lwLeftArm"), 0.1f, CRC("sld1_ct_lf_ulna"), CRC("sld1_ct_lf_wrist_eff")},
            {CRC("lwRightArm"), 0.1f, CRC("sld1_ct_rt_ulna"), CRC("sld1_ct_rt_wrist_eff")},
            {CRC("upLeftArm"), 0.1f, CRC("sld1_ct_lf_clav"), CRC("sld1_ct_lf_ulna")},
            {CRC("upRightArm"), 0.1f, CRC("sld1_ct_rt_clav"), CRC("sld1_ct_rt_ulna")},
            {CRC("head"), 0.2f, CRC("sld1_ct_cervB"), CRC("sld1_ct_cervA")},
    };
    static_assert(std::size(aLimbs) == std::extent_v<decltype(CHuman::_collBones)>);
    for (size_t i = 0; i < std::size(aLimbs); i++) {
        man._collBones[i].cylinderRadius = i ? aLimbs[i].radius : man._pPhysics->_cylinderRadius;
        man._collBones[i].locObj[0] = Bone(aLimbs[i].from);
        man._collBones[i].locObj[1] = Bone(aLimbs[i].to);
        man._collBones[i].name = aLimbs[i].name;
    }
}

}  // namespace fswth
