// Animation sets: a made-up set in both layouts, damaged ones, every clip of the real paks.
#include <cmath>
#include <random>
#include <set>
#include <string>

#include "import/animation.h"
#include "test_pak.h"

using namespace fswth::test;

namespace {
void PutF(Buffer& b, size_t at, float v) { Put(b, at, std::bit_cast<uint32_t>(v)); }
void Put16(Buffer& b, size_t at, int v) {
    if (b.size() < at + 2) b.resize(at + 2);
    b[at] = uint8_t(v), b[at + 1] = uint8_t(v >> 8);
}
// One track: three rotation keys whose x is 0, 8, 16 (before the shift by one), two positions, one event.
Buffer Clip() {
    Buffer b;
    Put(b, 4, 1), Put(b, 8, 1), Put(b, 12, 20), Put(b, 16, 20 + 8 + 24 + 12);
    Put16(b, 20, 3), Put16(b, 22, 2), PutF(b, 24, 2.f);
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 4; ++i) Put16(b, 28 + 8 * size_t(k) + 2 * size_t(i), k ? (i ? 0 : 8) : (i == 3 ? 16383 : 0));
    for (int k = 0; k < 2; ++k)
        for (int i = 0; i < 3; ++i) Put16(b, 52 + 6 * size_t(k) + 2 * size_t(i), k ? -100 : 50);
    PutF(b, 64, .5f), Put(b, 68, 77), Put(b, 72, 78);
    Put(b, 0, uint32_t(b.size()));
    return b;
}
Buffer Record(uint32_t name, uint8_t flags, uint32_t packed, uint32_t unpacked, uint32_t at) {
    Buffer r;
    Put(r, 40, 0);
    Put(r, 0, name), PutF(r, 4, 1.5f), PutF(r, 8, 3.f), PutF(r, 20, 3.f);
    r[24] = 255, r[25] = flags;
    Put(r, 28, packed), Put(r, 32, at), Put(r, 36, unpacked);
    return r;
}
Buffer Bone(uint32_t name) {
    Buffer r;
    Put(r, 28, 0);
    Put(r, 0, name), PutF(r, 16, 1.f), PutF(r, 20, 4.f);
    return r;
}
void Append(Buffer& to, const Buffer& b) { to.insert(to.end(), b.begin(), b.end()); }

void CheckClip(const AnimationSetFile& file) {
    fsw::scene::AnimationSet set;
    std::string error;
    const bool good = UnpackSet(file, set, &error);
    CHECK(good);
    if (!good) return void(std::cerr << error << "\n");
    CHECK(set.bones.size() == 1 && set.bones[0].nameCrc == 5 && set.bones[0].rot.w == 1 && set.bones[0].pos.x == 4);
    CHECK(set.anims.size() == 1 && set.anims[0].nameCrc == 6 && set.anims[0].duration == 1.5f);
    const auto& t = set.anims[0].tracks.at(0);
    CHECK((t.rot == std::vector<int16_t>{0, 0, 0, 32766, 16, 0, 0, 32766, 32, 0, 0, 32766}));
    CHECK((t.pos == std::vector<int16_t>{100, 100, 100, -100, -100, -100}) && t.scale == 2);
    CHECK(set.anims[0].events.size() == 1 && set.anims[0].events[0].id == 77 && set.anims[0].events[0].time == .5f);
}
}  // namespace

void AnimationRules() {
    const Buffer clip = Clip(), packed = Zip(clip);
    Buffer block;
    Put(block, 0, 9), Put(block, 4, 1), Put(block, 8, 1), Put(block, 12, 0);
    Append(block, Bone(5));
    Append(block, Record(6, 0x21, uint32_t(packed.size()), uint32_t(clip.size()), 0));
    Append(block, packed);
    AnimationSetFile file;
    std::string error;
    size_t used = 0;
    CHECK(file.read(block, &used, &error) && used == block.size() && file.nameCrc == 9);
    CHECK(file.clips.size() == 1 && file.clips[0].rootTravel.x == 3 && !file.clips[0].primary);
    CheckClip(file);
    for (size_t n = 0; n < block.size(); ++n) CHECK(!file.read(Bytes(block).first(n)));

    // the same in a pak's physical block, every other eight bytes
    TestPak t;
    t.sys.resize(0x500);
    t.table(ANIMATION_SET, 24, 0x400, 1);
    const Buffer bone = Bone(5), record = Record(6, 0x71, uint32_t(packed.size()), uint32_t(clip.size()), 0x18);
    std::copy(bone.begin(), bone.end(), t.sys.begin() + 0x420);
    std::copy(record.begin(), record.end(), t.sys.begin() + 0x440);
    Put(t.sys, 0x400, 9), Put(t.sys, 0x404, 1), Put(t.sys, 0x408, 0x420), Put(t.sys, 0x40c, 1), Put(t.sys, 0x410, 0x440);
    t.phys.assign(0x20 + packed.size() * 2 + 16, 0xee);
    for (size_t i = 0; i < packed.size(); ++i) t.phys[0x18 + i / 8 * 16 + i % 8] = packed[i];
    WldPak pak;
    CHECK(pak.load(t.file(false), &error) && file.read(pak, 0, &error) && file.clips[0].primary && file.clips[0].interleaved);
    CheckClip(file);

    std::mt19937 random(5);
    fsw::scene::AnimationSet set;
    for (int round = 0; round < 20000; ++round) {
        Buffer bad = round & 1 ? clip : block;
        for (int k = 0; k < 1 + round % 3; ++k) bad[random() % bad.size()] = uint8_t(random());
        if (round & 1) {  // damage below the zlib stream
            AnimationClip c;
            c.packed = bad, c.packedSize = c.unpackedSize = uint32_t(bad.size());
            fsw::scene::Animation a;
            (void)UnpackClip(c, a);
        } else if (file.read(bad)) {
            (void)UnpackSet(file, set);
        }
    }
}

void AnimationData(const std::string& name, const WldPak& pak) {
    size_t clips = 0, keys = 0, events = 0, odd = 0;
    std::string error;
    std::set<uint32_t> bones;
    for (uint32_t i = 0; i < pak.count(ANIMATION_SET); ++i) {
        AnimationSetFile file;
        fsw::scene::AnimationSet set;
        if (!file.read(pak, i, &error) || !UnpackSet(file, set, &error)) {
            ++failures, std::cerr << name << ": animation set " << i << ": " << error << "\n";
            continue;
        }
        for (const auto& a : set.anims) {
            ++clips, events += a.events.size();
            if (a.tracks.size() != set.bones.size()) ++failures, std::cerr << name << ": a clip with another number of tracks than bones\n";
            for (const auto& t : a.tracks)
                for (size_t k = 0; k + 3 < t.rot.size(); k += 4) {
                    double l = 0;
                    for (size_t c = 0; c < 4; ++c) l += double(t.rot[k + c]) * t.rot[k + c] / (32767. * 32767.);
                    ++keys, odd += std::fabs(l - 1) > .02;
                }
        }
    }
    std::cout << name << ": " << pak.count(ANIMATION_SET) << " animation sets, " << clips << " clips, " << keys << " rotation keys (" << odd
              << " not of length 1), " << events << " events\n";
    if (odd * 1000 > keys) ++failures, std::cerr << name << ": rotations are not of length 1\n";
}
