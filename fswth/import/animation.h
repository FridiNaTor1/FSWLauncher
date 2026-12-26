#pragma once
// Animation sets (AnimationSet, CAnimation; animation.cpp): the bones of a skeleton and its clips.
//
// A set is either one block {u32 name, bones, clips, size; CAnimBone[]; CAnimation[]; the packed clips one after the
// other} (AnimationSet::Load 0x505250; a pak's ANIMATION_SET._Data, the two sets of a .cin), or, for the three sets
// every level has, a record whose clips have pointers of their own: into the system block or, with the bit _bInterleaved,
// into the physical block, where they take eight bytes of every sixteen.
// A packed clip is a zlib stream; its keys are differences to the key before, shifted right (CAnimation::Unpack
// 0x505940). Unpacked: {i32 total, tracks, events; i32 track offsets[]; i32 event offset}, tracks {u16 rotation keys,
// u16 position keys, f32 scale, 4 x s16 per rotation, 3 x s16 per position}, events {f32 time, name, parameter}.
#include <array>
#include <span>
#include <string>
#include <vector>

#include "import/records.h"
#include "import/wld.h"
#include "scene/anim.h"

namespace fswth::import {
struct AnimationClip {
    uint32_t nameCrc = 0;
    float duration = 0;            // seconds
    Vec3 rootTravel{};
    float rootTravelLength = 0;
    bool primary = false, compressed = false, interleaved = false;
    uint8_t shift = 0;
    uint32_t unpackedSize = 0;
    Bytes packed;                  // a view into the pak / file; interleaved: up to twice the packed size
    uint32_t packedSize = 0;
};
struct AnimationSetFile {
    uint32_t nameCrc = 0;
    std::vector<fsw::scene::AnimBone> bones;
    std::vector<AnimationClip> clips;
    // A block as AnimationSet::Load takes it; `used`: its length.
    bool read(Bytes block, size_t* used = nullptr, std::string* error = nullptr);
    // ANIMATION_SET number `index` of a pak.
    bool read(const WldPak& pak, uint32_t index, std::string* error = nullptr);
};
// CAnimation::Unpack: the clip as the game reads it, exactly unpackedSize bytes, with whole keys.
bool UnpackClipData(const AnimationClip& clip, std::span<uint8_t> out, std::string* error = nullptr);
// The same as tracks (one per bone, or fewer) and events in the engine's form.
bool UnpackClip(const AnimationClip& clip, fsw::scene::Animation& out, std::string* error = nullptr);
// Every clip of a set.
bool UnpackSet(const AnimationSetFile& file, fsw::scene::AnimationSet& out, std::string* error = nullptr);
}  // namespace fswth::import
