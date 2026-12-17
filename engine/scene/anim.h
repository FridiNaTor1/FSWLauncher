#pragma once
// Skeletal animation: Bolt3d's animation data (CAnimTrack / CAnimation / AnimationSet, the [inferred] group after
// linear/hkVector4.cpp), the quaternion blend (Interpolate 0x426650), the bone pose of CSoldier::UpdateBody 0x112ea0
// and CAnimObject::Update 0x3055b0 (bone ZeroObject local matrices from the pose), and the skinned mesh's matrices
// (ZeroSkinMesh::Render 0x42a468 / PostProcess 0x42a670).
//
// Data (level .pak, header+0xdc table of AnimationSets, 0x18 each, count +0x154; relocated by the .ptr list, then
// FUN_0016b538 calls CAnimation::PostPostLoad(0, texture block) on every animation and registers the set with
// AnimDatabaseManager):
//   AnimationSet  +0 animations (0x1c each: name CRC, then a CAnimation), +4 count, +8 id (the CRC
//                 AnimDatabaseManager::GetAnimationSet looks for), +0xc bones (0x20 each), +0x10 bone count
//   bone          +0 name CRC, +4 bind rotation (quaternion x y z w), +0x14 bind position
//   CAnimation    +0 tracks (0x14 each, one per bone), +4 count, +8 name CRC, +0xc duration (s), +0x10 events
//                 (0xc each: time (0..1), id, argument), +0x14 count
//   CAnimTrack    +0 rotation keys (4 x s16 / 32767), +4 count, +8 position keys (3 x s16 / 32767 x |scale|), +0xc
//                 count, +0x10 scale. Keys are uniform over the animation: t in 0..1 -> key t * (count - 1).
//                 PostPostLoad bases the rotation keys on the texture block when scale < 0 (GetRotation then stops
//                 in an endless loop: no shipped track does that).
#include <cstdint>
#include <vector>
#include <unordered_map>

#include "scene/scene_math.h"

namespace fsw::scene {

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

struct AnimTrack {
    std::vector<int16_t> rot;  // 4 per key
    std::vector<int16_t> pos;  // 3 per key
    float scale = 1.0f;
    int RotKeys() const { return int(rot.size() / 4); }
    int PosKeys() const { return int(pos.size() / 3); }
};

struct AnimEvent {
    float time = 0;
    uint32_t id = 0, arg = 0;
};

struct Animation {
    uint32_t nameCrc = 0;
    float duration = 0;
    std::vector<AnimTrack> tracks;
    std::vector<AnimEvent> events;
};

struct AnimBone {
    uint32_t nameCrc = 0;
    Quat rot;
    Vec3 pos;
};

struct AnimationSet {
    uint32_t id = 0;
    std::vector<Animation> anims;
    std::vector<AnimBone> bones;
    // Where simulation channels differ, keep the installed clip for drawing.
    std::unordered_map<uint32_t, Animation> visualClips{};
    const Animation* Visual(const Animation* a) const {
        if (!a) return nullptr;
        auto it = visualClips.find(a->nameCrc);
        return it == visualClips.end() ? a : &it->second;
    }
    int Find(uint32_t nameCrc) const;  // CSoldier::FindAnim's search
};

// CAnimQuaternion::Get 0x3c2728 / CAnimVector::Get 0x3c27a8 / CAnimTrack::GetRotation 0x3c2938 (slerp between the
// two keys around t: Trig_Acos + Vu0_SinCos below cos 0.999 (0x3f7fbe77), else a lerp without the sign flip;
// not renormalised) / GetPosition 0x3c2be8 (lerp, x |scale|). t is the animation's 0..1 fraction.
Quat TrackRotation(const AnimTrack& tr, float t);
Vec3 TrackPosition(const AnimTrack& tr, float t);

// Interpolate(ZeroQuaternion&, const ZeroQuaternion& a, const ZeroQuaternion& b, float t) 0x426650: slerp a -> b
// along the shorter arc (b's sign from the dot product), a lerp when 1 - |dot| < 2^-23.
Quat Interpolate(const Quat& a, const Quat& b, float t);

// CAnimObject::Update 0x3055b0: the bone's local matrix from its rotation and position
Mat4 PoseMatrix(const Quat& q, const Vec3& pos);
// ZeroQuaternion::ZeroQuaternion(const ZeroMatrix&) 0x4263d0: the rotation part of a matrix (PoseMatrix's inverse)
Quat QuatFromMatrix(const Mat4& m);

struct BonePose {
    Vec3 pos;
    Quat rot;
};

// The base layer of a human's bone pose, as CSoldier::Tick 0x1135d0 (the animation state CSoldier+0xcc: +0xc
// animation, +0x10 the blended one, +0x14 its weight, +8 time, +0x18 duration) and CSoldier::UpdateBody 0x112ea0
// evaluate it for bones 1 .. n - 1 (bone 0, the root motion, is CHuman::ApplyAnimation's): animation `a` at t, blended
// with `b` (also at t) by `blend` when > 0 (positions lerp, rotations Interpolate); while `fade` is below 1 the
// result is blended from `previous` (the pose saved when the animation changed, CSoldier+0xd4 / +0xd8) by it:
// Tick passes time / (fade-in time (+0x20) / 4), UpdateBody CSoldier+0x64c * 4. `animatedBones` (s_LODBones for a
// far soldier): bones whose entry is false take the set's bind pose instead.
// Not here: Tick's additive layers (the head / weapon aim tweaks, the overlays +0x4b4 / +0x4bc, the fade-out into the
// next animation +0x1c / +0x24, IK and the gun hand) depend on the soldier's AI state; they belong to the soldier
// runtime.
void EvaluatePose(const AnimationSet& set, const Animation& a, const Animation* b, float t, float blend,
                  const std::vector<BonePose>* previous, float fade, std::vector<BonePose>* pose,
                  const std::vector<bool>* animatedBones = nullptr);

// CSoldier's static setup (0x10bae8 FindBone by CalcStrCRC of the name in the soldier AnimationSet): s_LODBones
// 0x7a7400, the finger and toe bones (sld1_ct_{rt,lf}_{thumbA,thumbB,indexA..C,ringA..C,toes_eff_root}) that take the
// bind pose when the soldier is far. The result is EvaluatePose's `animatedBones`: false for those bones when far.
std::vector<bool> SoldierAnimatedBones(const AnimationSet& set, bool far);
// CSoldier::Tick's far test: the distance from the camera to the soldier (+0x43c) over the camera's LOD scale
// (ZeroCamera+0xbc) above 5 (the gp constant at 0x70db4c)
bool SoldierFar(const Vec3& camera, const Vec3& soldier, float lodScale);

// ZeroSkinMesh::Render: out[i] = bind[i] x the bone's world matrix (row vectors)
// ZeroSkinMesh::PostProcess (template): bind[i] = the mesh object's world x inverse(bone world) at load
Mat4 SkinBind(const Mat4& meshWorld, const Mat4& boneWorld);

}  // namespace fsw::scene
