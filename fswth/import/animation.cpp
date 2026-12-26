#include "import/animation.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
constexpr uint32_t kMostUnpacked = 16u << 20;

bool ReadBones(Bytes data, std::vector<fsw::scene::AnimBone>& out) {
    out.clear();
    for (size_t i = 0; i + sizeof(CAnimBone) <= data.size(); i += sizeof(CAnimBone)) {
        auto& b = out.emplace_back();
        b.nameCrc = U32(data, i);
        b.rot = {F32(data, i + 4), F32(data, i + 8), F32(data, i + 12), F32(data, i + 16)};
        b.pos = {F32(data, i + 20), F32(data, i + 24), F32(data, i + 28)};
        for (size_t k = 4; k < 32; k += 4)
            if (!std::isfinite(F32(data, i + k))) return false;
    }
    return true;
}

// `at` != null: the clips' data lies in `block` in a row from there; null: each clip has its own offset into `block`
// or, interleaved, into `physical`.
bool ReadClips(Bytes records, Bytes block, Bytes physical, size_t* at, std::vector<AnimationClip>& out, std::string* error) {
    out.clear();
    for (size_t i = 0; i + sizeof(CAnimation) <= records.size(); i += sizeof(CAnimation)) {
        CAnimation a;
        if (!ReadRecord(records.subspan(i), a)) return Fail(error, "a clip record that is cut off");
        auto& c = out.emplace_back();
        c.nameCrc = a._NameCRC;
        c.duration = a._Duration;
        c.rootTravel = a._RootTravel;
        c.rootTravelLength = a._RootTravelLen;
        c.shift = a._Flags & 15;
        c.interleaved = a._Flags & 0x10, c.compressed = a._Flags & 0x20, c.primary = a._Flags & 0x40;
        if (a._Flags & 0x80) return Fail(error, "a clip with an unknown flag");
        if (!std::isfinite(c.duration) || c.duration < 0) return Fail(error, "a clip without a length");
        if (a._PackedSize < 0 || a._UnpackedSize < 12 || uint32_t(a._UnpackedSize) > kMostUnpacked) return Fail(error, "a clip with an impossible size");
        c.packedSize = uint32_t(a._PackedSize), c.unpackedSize = uint32_t(a._UnpackedSize);
        if (at && c.interleaved) return Fail(error, "an interleaved clip inside a set's own block");
        // the last eight bytes have no gap behind them
        const uint64_t size = c.interleaved ? uint64_t((c.packedSize + 7) / 8) * 16 - (c.packedSize ? 8 : 0) : c.packedSize;
        const uint64_t start = at ? *at : a._pPacked.offset;
        const Bytes packed = c.interleaved ? physical : block;
        if (start > packed.size()) return Fail(error, "a clip outside its block");
        c.packed = Sub(packed, start, std::min<uint64_t>(size, packed.size() - start));
        if (c.packed.size() < size && !(c.interleaved && c.packed.size() + 8 > size)) return Fail(error, "a clip outside its block");
        if (at) *at += c.packedSize;
    }
    return true;
}
}  // namespace

bool AnimationSetFile::read(Bytes block, size_t* used, std::string* error) {
    *this = {};
    if (block.size() < 16) return Fail(error, "an animation set that is cut off");
    nameCrc = U32(block, 0);
    const uint64_t boneCount = U32(block, 4), clipCount = U32(block, 8);
    const uint64_t clipsAt = 16 + boneCount * sizeof(CAnimBone), dataAt = clipsAt + clipCount * sizeof(CAnimation);
    if (dataAt > block.size()) return Fail(error, "an animation set that is cut off");
    if (!ReadBones(block.subspan(16, size_t(clipsAt) - 16), bones)) return Fail(error, "a bone that is no number");
    size_t at = size_t(dataAt);
    if (!ReadClips(block.subspan(size_t(clipsAt), size_t(dataAt - clipsAt)), block, {}, &at, clips, error)) return false;
    if (used) *used = at;
    return true;
}

bool AnimationSetFile::read(const WldPak& pak, uint32_t index, std::string* error) {
    *this = {};
    const Bytes r = pak.record(ANIMATION_SET, index);
    AnimationSet set;
    if (!ReadRecord(r, set)) return Fail(error, "no such animation set");
    if (set._Data.offset) {
        if (!read(set._Data.offset < pak.sys().size() ? pak.sys().subspan(set._Data.offset) : Bytes{}, nullptr, error)) return false;
        if (nameCrc != set._Name) return Fail(error, "an animation set whose block has another name");
        return true;
    }
    nameCrc = set._Name;
    if (set._BoneCount < 0 || set._AnimCount < 0) return Fail(error, "an animation set with an impossible size");
    const Bytes boneData = pak.at(set._pBones.offset, size_t(set._BoneCount) * sizeof(CAnimBone));
    const Bytes clipData = pak.at(set._pAnimations.offset, size_t(set._AnimCount) * sizeof(CAnimation));
    if ((set._BoneCount && boneData.empty()) || (set._AnimCount && clipData.empty())) return Fail(error, "an animation set outside the system block");
    if (!ReadBones(boneData, bones)) return Fail(error, "a bone that is no number");
    return ReadClips(clipData, pak.sys(), pak.phys(), nullptr, clips, error);
}

bool UnpackClipData(const AnimationClip& clip, std::span<uint8_t> out, std::string* error) {
    if (out.size() != clip.unpackedSize || out.size() < 12) return Fail(error, "a clip with an impossible size");
    std::vector<uint8_t> joined;
    Bytes packed = clip.packed;
    if (clip.interleaved) {  // eight bytes of every sixteen
        joined.resize(clip.packedSize);
        for (size_t i = 0; i < joined.size(); i += 8) {
            const size_t n = std::min<size_t>(8, joined.size() - i);
            if (i * 2 + n > packed.size()) return Fail(error, "a clip that is cut off");
            std::memcpy(&joined[i], &packed[i * 2], n);
        }
        packed = joined;
    }
    if (packed.size() != clip.packedSize) return Fail(error, "a clip that is cut off");
    if (!clip.compressed) {
        if (packed.size() > out.size() + 3) return Fail(error, "a clip larger than it says");
        packed = packed.first(std::min(packed.size(), out.size()));  // (a prepared level's end on a multiple of 4)
        std::fill(std::copy(packed.begin(), packed.end(), out.begin()), out.end(), uint8_t(0));
        return true;
    }
    if (!Inflate(packed, out)) return Fail(error, "a clip whose packed data is damaged");
    const uint64_t tracks = U32(out, 4);
    if (12 + tracks * 4 > out.size()) return Fail(error, "a clip with too many tracks");
    // The keys are differences to the key before, without their last bits
    auto sum = [&](size_t at, size_t keys, size_t parts) {
        for (size_t i = 0; i < keys * parts; ++i) {
            const size_t k = at + 2 * i;
            const uint16_t before = i < parts ? 0 : U16(out, k - 2 * parts), v = uint16_t(U16(out, k) + before);
            std::memcpy(&out[k], &v, 2);
        }
        for (size_t i = 0; i < keys * parts; ++i) {
            const uint16_t v = uint16_t(U16(out, at + 2 * i) << clip.shift);
            std::memcpy(&out[at + 2 * i], &v, 2);
        }
    };
    for (size_t t = 0; t < tracks; ++t) {
        const size_t at = U32(out, 12 + 4 * t);
        if (!Fits(out, at, 8)) return Fail(error, "a track outside its clip");
        const size_t rotations = U16(out, at), positions = U16(out, at + 2);
        if (!Fits(out, at, 8 + rotations * 8 + positions * 6)) return Fail(error, "a track outside its clip");
        sum(at + 8, rotations, 4);
        sum(at + 8 + rotations * 8, positions, 3);
    }
    return true;
}

bool UnpackClip(const AnimationClip& clip, fsw::scene::Animation& out, std::string* error) {
    out = {};
    out.nameCrc = clip.nameCrc;
    out.duration = clip.duration;
    std::vector<uint8_t> joined, data(clip.unpackedSize);
    Bytes packed = clip.packed;
    if (clip.interleaved) {
        for (size_t at = 0; joined.size() < clip.packedSize && at < packed.size(); at += 16) {
            const size_t n = std::min({size_t(8), size_t(clip.packedSize) - joined.size(), size_t(packed.size() - at)});
            joined.insert(joined.end(), packed.begin() + ptrdiff_t(at), packed.begin() + ptrdiff_t(at + n));
        }
        packed = joined;
    }
    if (packed.size() != clip.packedSize) return Fail(error, "a clip that is cut off");
    if (clip.compressed) {
        if (!Inflate(packed, data)) return Fail(error, "a clip whose packed data is damaged");
    } else {
        data.assign(packed.begin(), packed.end());
    }
    const Bytes b = data;
    const uint64_t tracks = U32(b, 4), events = U32(b, 8);
    if (12 + tracks * 4 + 4 > b.size()) return Fail(error, "a clip with too many tracks");
    out.tracks.resize(size_t(tracks));
    for (size_t t = 0; t < tracks; ++t) {
        const uint64_t at = U32(b, 12 + 4 * t);
        const size_t rotations = U16(b, size_t(at)), positions = U16(b, size_t(at + 2));
        if (!Fits(b, at, 8 + rotations * 8 + positions * 6)) return Fail(error, "a track outside its clip");
        auto& track = out.tracks[t];
        track.scale = F32(b, size_t(at) + 4);
        if (!std::isfinite(track.scale)) return Fail(error, "a track with a scale that is no number");
        auto keys = [&](std::vector<int16_t>& to, size_t from, size_t count, size_t parts) {
            to.resize(count * parts);
            for (size_t i = 0; i < to.size(); ++i) to[i] = I16(b, from + 2 * i);
            if (!clip.compressed) return;
            // the running sum in 16 bits, then the shift
            for (size_t i = parts; i < to.size(); ++i) to[i] = int16_t(uint16_t(to[i]) + uint16_t(to[i - parts]));
            for (auto& v : to) v = int16_t(uint16_t(v) << clip.shift);
        };
        keys(track.rot, size_t(at) + 8, rotations, 4);
        keys(track.pos, size_t(at) + 8 + rotations * 8, positions, 3);
    }
    const uint64_t eventAt = U32(b, 12 + 4 * size_t(tracks));
    if (events && !Fits(b, eventAt, events * 12)) return Fail(error, "events outside their clip");
    for (size_t e = 0; e < events; ++e) {
        const size_t at = size_t(eventAt) + 12 * e;
        out.events.push_back({F32(b, at), U32(b, at + 4), U32(b, at + 8)});
        if (!std::isfinite(out.events.back().time)) return Fail(error, "an event without a time");
    }
    return true;
}

bool UnpackSet(const AnimationSetFile& file, fsw::scene::AnimationSet& out, std::string* error) {
    out = {};
    out.id = file.nameCrc;
    out.bones = file.bones;
    out.anims.resize(file.clips.size());
    for (size_t i = 0; i < file.clips.size(); ++i)
        if (!UnpackClip(file.clips[i], out.anims[i], error)) return false;
    return true;
}
}  // namespace fswth::import
