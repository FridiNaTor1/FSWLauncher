#include "main/motion_patch.h"
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>
#ifdef __vita__
#include "main/vita_patches.h"
#else
#include <zlib.h>
#endif

namespace fsw {
bool ApplyMotion(std::string_view bytes, scene::AnimationSet& set,
                 const std::vector<scene::Animation*>& cinema) {
    static_assert(std::endian::native == std::endian::little);
    if (bytes.size() < 8 || !bytes.starts_with("FSM1")) return false;
    uint32_t size;
    std::memcpy(&size, bytes.data() + 4, 4);
    if (!size || size > 16 << 20) return false;
    std::vector<unsigned char> raw(size);
#ifdef __vita__
    if (!InflateVitaPatch(bytes.substr(8), {reinterpret_cast<char*>(raw.data()), raw.size()})) return false;
#else
    uLongf length = size;
    if (uncompress(raw.data(), &length, reinterpret_cast<const Bytef*>(bytes.data() + 8),
                   bytes.size() - 8) != Z_OK || length != size) return false;

#endif
    std::unordered_multimap<uint32_t, scene::Animation*> clips;
    std::unordered_map<uint32_t, size_t> bones;
    for (auto& a : set.anims) clips.emplace(a.nameCrc, &a);
    for (auto* a : cinema) clips.emplace(a->nameCrc, a);
    for (size_t i = 0; i < set.bones.size(); ++i) bones.emplace(set.bones[i].nameCrc, i);
    size_t offset = 0;
    auto read = [&](auto& value) {
        if (sizeof(value) > size - offset) return false;
        std::memcpy(&value, raw.data() + offset, sizeof(value));
        offset += sizeof(value);
        return true;
    };
    auto keys = [&](std::vector<int16_t>& out, size_t count) {
        if (count > (size - offset) / 2) return false;
        out.resize(count);
        if (count) std::memcpy(out.data(), raw.data() + offset, count * 2);
        offset += count * 2;
        return true;
    };
    while (offset < size) {
        uint32_t clip, bone;
        uint16_t pos, rot;
        if (!read(clip) || !read(bone) || !read(pos) || !read(rot)) return false;
        const auto b = bones.find(bone);
        if (b == bones.end()) return false;
        scene::AnimTrack replacement;
        if (pos != UINT16_MAX && (!read(replacement.scale) || !std::isfinite(replacement.scale) ||
                                  !keys(replacement.pos, pos * 3))) return false;
        if (rot != UINT16_MAX && !keys(replacement.rot, rot * 4)) return false;
        // A clip may be present in several cinematics in the same mission.
        const auto [first, last] = clips.equal_range(clip);
        for (auto a = first; a != last; ++a) {
            if (b->second >= a->second->tracks.size()) return false;
            auto& track = a->second->tracks[b->second];
            const bool moved = pos != UINT16_MAX &&
                (track.pos != replacement.pos || std::abs(track.scale) != replacement.scale);
            const bool turned = rot != UINT16_MAX && track.rot != replacement.rot;
            if (moved || turned) set.visualClips.try_emplace(clip, *a->second);
            if (pos != UINT16_MAX) {
                track.scale = replacement.scale;
                track.pos = replacement.pos;
            }
            if (rot != UINT16_MAX) track.rot = replacement.rot;
        }
    }
    return true;
}
}
