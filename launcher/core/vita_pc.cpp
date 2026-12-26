// Vita prepare for a PC / Xbox level pak (notes/VITA.md "PC and Xbox levels"): the release's DXT1 / DXT5 textures
// go to the level's GXM cache as UBC1 / UBC3 blocks (no decode on the handheld), the other textures as linear
// records, and the pak itself loses the texels the cache now holds.
#include "vita.h"
#include "effects/particle_data.h"
#include "assets/overrides.h"
#include "assets/vfs.h"
#include "import/pc/pak.h"
#include "platform/texture_blocks.h"
#include "platform/vita_texture.h"
#include "render/display_list.h"
#include <algorithm>
#include <cstring>

namespace fsw::vita {
namespace {
uint32_t word(std::span<const uint8_t> data, size_t offset) {
    const auto* p = data.data() + offset;
    return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
void put(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i));
}
constexpr uint32_t kVolume = 0x10039;
// Bytes one level of a PC texture format occupies in the pak.
size_t levelBytes(int type, unsigned w, unsigned h) {
    const unsigned step = type >= 12 ? 4 : 1;
    const unsigned bytes = type == 15 ? 16 : type == 12 ? 8 : type == 6 ? 4 : 2;
    return size_t((w + step - 1) / step) * ((h + step - 1) / step) * bytes;
}
size_t textureBytes(uint32_t packed) {
    const int type = (packed >> 8) & 255, levels = (packed >> 16) & 15;
    unsigned w = 1u << ((packed >> 20) & 15), h = 1u << ((packed >> 24) & 15);
    size_t n = 0;
    for (int l = 0; l < levels; ++l, w = std::max(1u, w / 2), h = std::max(1u, h / 2)) n += levelBytes(type, w, h);
    return n;
}
// The format word of the same texture without its top `dropped` levels.
uint32_t dropLevels(uint32_t packed, unsigned dropped) {
    const unsigned levels = (packed >> 16) & 15, logW = (packed >> 20) & 15, logH = (packed >> 24) & 15;
    return (packed & 0xf000ffff) | (levels - dropped) << 16 | (logW - std::min(logW, dropped)) << 20 |
           (logH - std::min(logH, dropped)) << 24;
}
bool overridden(std::span<const uint8_t> data, uint32_t packed, bool xbox) {
    uint8_t key[32];
    assets::TextureLevels over;
    return assets::HasAssets(assets::kTextureOverride) && pc::textureKey(data, packed, xbox, key) &&
           assets::FindTextureOverride(key, int((packed >> 16) & 15), &over);
}
// CAnimation::PostPostLoad's texture-block rotation keys (import/ps2/scene_pak.cpp LoadAnimationSets): a track
// with a negative scale keeps its keys in the alpha halves of DXT5 blocks, nr slots of which every other one is
// read, 8 bytes per 16. Each entry: the main-block offset of the track's key word and the bytes the keys span.
struct KeyRange { size_t track, offset, size; };
std::vector<KeyRange> animationKeys(const pc::Pak& pak) {
    std::vector<KeyRange> out;
    const auto main = pak.main();
    auto fits = [&](size_t off, size_t n) { return off + n <= main.size(); };
    const uint32_t table = pak.tableOffset(pc::Pak::Animation), count = pak.count(pc::Pak::Animation);
    if (!fits(table, size_t(count) * 0x18)) return out;
    for (uint32_t s = 0; s < count; ++s) {
        const size_t so = table + s * 0x18;
        const size_t anims = pak.mainOffset(word(main, so)), na = word(main, so + 4);
        if (na && !fits(anims, na * 0x30)) continue;
        for (size_t a = 0; a < na; ++a) {
            const size_t co = anims + a * 0x30 + 4;
            const size_t tracks = pak.mainOffset(word(main, co)), nt = word(main, co + 4);
            if (nt && !fits(tracks, nt * 0x14)) continue;
            for (size_t t = 0; t < nt; ++t) {
                const size_t to = tracks + t * 0x14;
                float scale;
                std::memcpy(&scale, main.data() + to + 0x10, 4);
                const uint32_t nr = word(main, to + 4);
                if (scale < 0 && nr) out.push_back({to, word(main, to), size_t(nr / 2) * 16});
            }
        }
    }
    return out;
}
}  // namespace

PcTexturePlan planPcTextures(const pc::Pak& pak, uint64_t budget) {
    PcTexturePlan plan;
    plan.entries.resize(pak.count(pc::Pak::Texture));
    for (uint32_t i = 0; i < plan.entries.size(); ++i) {
        auto& e = plan.entries[i];
        pc::Bytes data;
        uint32_t packed = 0;
        if (!pak.textureData(i, &data, &packed) || (packed & 0xfffff) == kVolume) continue;  // volumes stay in the pak
        const int type = (packed >> 8) & 255;
        e.packed = packed;
        if ((type == 12 || type == 15) && (packed & 255) == 0x29 && data.size() >= textureBytes(packed) &&
            !overridden(data, packed, pak.xbox())) {
            e.kind = PcTexturePlan::Blocks;
            e.bytes = textureBytes(packed);
        } else {
            render::TextureImage image;
            gxm::LinearTexture linear;
            if (!pak.decodeTexture(i, image) || !linear.pack(image)) continue;  // as InitPcTextures: no texture
            e.kind = PcTexturePlan::Linear;
            e.bytes = linear.bytes.size();
        }
        plan.total += e.bytes;
    }
    plan.full = plan.total;
    // Over the budget: the top level of the largest block texture goes first (a level per step, never the last level,
    // never below 256 texels on the longer side), so every texture keeps the largest size the budget allows.
    while (plan.total > budget) {
        PcTexturePlan::Entry* largest = nullptr;
        size_t largestTop = 0;
        for (auto& e : plan.entries) {
            if (e.kind != PcTexturePlan::Blocks) continue;
            const uint32_t now = dropLevels(e.packed, e.dropped);
            const unsigned levels = (now >> 16) & 15, w = 1u << ((now >> 20) & 15), h = 1u << ((now >> 24) & 15);
            if (levels < 2 || std::max(w, h) <= 256) continue;  // UI pictures and font atlases keep their size
            const size_t top = levelBytes((now >> 8) & 255, w, h);
            if (top > largestTop) largest = &e, largestTop = top;
        }
        if (!largest) break;
        ++largest->dropped;
        largest->bytes -= largestTop;
        plan.total -= largestTop;
        ++plan.droppedLevels;
    }
    return plan;
}

// CParticleEmitter::GetLifeTime (0x2a61f8) can keep spawning after
// the first particle dies. Preserve those emitters and any texture
// they share with a burst, notably smoke rendered across the screen.
void planParticleMips(const pc::Pak& pak, const effects::ParticleLibrary& lib, PcTexturePlan& plan) {
    auto burst = [&](const effects::ParticleDesc& d) {
        if (d.firstState < 0 || !(d.nParticles >= 1) || !(d.birthRate >= 0)) return false;
        const float span = (d.nParticles - 1) * d.birthRate;
        float lifetime = 0;
        size_t steps = 0;
        for (int i = d.firstState; i >= 0; i = lib.states[i].next) {
            if (size_t(i) >= lib.states.size() || ++steps > lib.states.size()) return false;
            const float seconds = lib.states[i].lifetime;
            if (!(seconds > 0)) return false;
            lifetime += seconds;
        }
        return lifetime > span && lifetime + span <= 1.0f;
    };
    std::vector<bool> keep(plan.entries.size());
    for (const auto& d : lib.descs) {
        if (d.geometryType != effects::ParticleGeometry::Texture || d.surface < 0) continue;
        const int i = pak.surfaceTexture(d.surface);
        if (i < 0 || size_t(i) >= plan.entries.size()) continue;
        auto& e = plan.entries[i];
        if (e.kind != PcTexturePlan::Blocks || e.dropped || e.topOnly || keep[i]) continue;
        // The disc's 32, 64 and 128 square maps correspond to mip 1
        // in the PC and Xbox chains. Never resample an image.
        const unsigned w = (e.packed >> 20) & 15, h = (e.packed >> 24) & 15;
        if (w != h || w < 6 || w > 8 || ((e.packed >> 16) & 15) < 2) continue;
        e.particleMip = burst(d);
        keep[i] = !e.particleMip;
    }
}

bool writePcTextures(const pc::Pak& pak, const PcTexturePlan& plan, std::ostream& out,
                     const std::function<bool()>& progress) {
    static constexpr char padding[64]{};
    for (uint32_t i = 0; i < plan.entries.size(); ++i) {
        if (progress && !progress()) return false;
        const auto& e = plan.entries[i];
        if (e.kind == PcTexturePlan::None) continue;
        render::TextureImage image;
        if (e.kind == PcTexturePlan::Linear || e.kind == PcTexturePlan::SunMask) {
            if (!pak.decodeTexture(i, image)) return false;
            if (e.kind == PcTexturePlan::SunMask && !sunMask(image, pak.lighting.data() + 4)) return false;
            if (!writeTexture(out, i, image)) return false;
            continue;
        }
        pc::Bytes data;
        uint32_t packed = 0;
        if (!pak.textureData(i, &data, &packed)) return false;
        int type = (packed >> 8) & 255;
        unsigned w = 1u << ((packed >> 20) & 15), h = 1u << ((packed >> 24) & 15);
        size_t skip = 0;
        for (unsigned l = 0; l < e.dropped; ++l, w = std::max(1u, w / 2), h = std::max(1u, h / 2))
            skip += levelBytes(type, w, h);
        uint32_t stored = dropLevels(packed, e.dropped);
        if (e.topOnly) stored = (stored & ~0xf0000u) | 0x10000u;
        auto levels = data.subspan(skip, textureBytes(stored));
        // the lowest alpha in GS units, from the same decode the desktop runs
        if (!pc::decodeImage(levels, stored, image, false)) return false;
        unsigned low = 128;
        for (const auto& level : image.levels)
            for (uint32_t c : level) low = std::min(low, unsigned(c >> 24));
        // Only 255 maps to the opaque value 128 in decodeImage.
        // Check all retained levels. The source bytes, including
        // any interleaved rotation keys, stay intact for stripPcPak.
        std::vector<uint8_t> opaque;
        if (type == 15 && low == 128) {
            opaque.resize(levels.size() / 2);
            if (!fsw::textures::encodeOpaqueDxt1(levels, opaque)) return false;
            levels = opaque;
            type = 12;
            stored = (stored & ~0xff00u) | (12u << 8);
        }
        Texture info;
        info.index = i;
        info.width = w;
        info.height = h;
        info.levels = (stored >> 16) & 15;
        info.format = type == 12 ? Texture::Ubc1 : Texture::Ubc3;
        info.bits = type == 12 ? 4 : 8;
        info.minAlpha = low + 1;
        info.packed = stored;
        info.dropped = e.dropped;
        info.particleMip = e.particleMip;
        const size_t size = info.bytes();
        std::vector<uint8_t> swizzled;
        if (!orderBlocks(info, levels, swizzled, true)) return false;
        out.write(reinterpret_cast<const char*>(&info), sizeof info);
        out.write(reinterpret_cast<const char*>(swizzled.data()), std::streamsize(size));
        if (!out.write(padding, std::streamsize((64 - size % 64) % 64))) return false;
    }
    return bool(out);
}

// FindDescriptor (0x2a80e8) and MuzzleEffects start from the first
// matching name. Only discard a second complete graph. A valid first
// graph cannot reach it even through a chained emitter or a state list.
bool hasRepeatedParticleGraph(const pc::Pak& pak) {
    using pc::Pak;
    if (pak.xbox()) return false;
    const uint32_t descs = pak.count(Pak::ParticleDescriptor), states = pak.count(Pak::ParticleState);
    if (!descs || !states || (descs & 1) || (states & 1)) return false;
    auto link = [&](Pak::Type type, uint32_t a, uint32_t b) {
        if (!a || !b) return a == b;
        const int first = pak.indexOf(type, a), second = pak.indexOf(type, b);
        const auto half = pak.count(type) / 2;
        return first >= 0 && uint32_t(first) < half && second >= 0 && uint32_t(second) == half + uint32_t(first);
    };
    for (auto type : {Pak::ParticleState, Pak::ParticleDescriptor}) {
        const bool desc = type == Pak::ParticleDescriptor;
        const auto half = pak.count(type) / 2;
        for (uint32_t i = 0; i < half; ++i) {
            const auto a = pak.record(type, i), b = pak.record(type, i + half);
            // PC Setup (0x101ecc90) has two atlas layouts. The port
            // resolves the geometry CRC, ignoring the rectangle at +a0.
            if (a.size() != (desc ? 188u : 116u) || b.size() != a.size() ||
                std::memcmp(a.data(), b.data(), desc ? 0xa0 : 0x70) != 0) return false;
            const size_t last = a.size() - 4;
            if (!link(Pak::ParticleState, word(a, last), word(b, last))) return false;
            if (desc && (!link(type, word(a, last - 8), word(b, last - 8)) ||
                         !link(type, word(a, last - 4), word(b, last - 4)))) return false;
        }
    }
    return true;
}

std::vector<uint8_t> stripPcPak(std::span<const uint8_t> file, const pc::Pak& pak, const PcTexturePlan& plan) {
    const auto block = pak.textures();
    const size_t blockStart = size_t(block.data() - file.data());
    // The texel ranges the cache holds, sorted; nothing else in the block may lie in them.
    // Textures holding animation keys keep their texels in the pak too (the cache still draws them).
    const auto keys = animationKeys(pak);
    std::vector<bool> kept(plan.entries.size());
    std::vector<std::pair<size_t, size_t>> cut;
    for (uint32_t i = 0; i < plan.entries.size(); ++i) {
        if (plan.entries[i].kind == PcTexturePlan::None) continue;
        auto t = pak.record(pc::Pak::Texture, i);
        const size_t offset = word(t, 4), size = textureBytes(word(t, 12));
        if (offset + size > block.size()) return {};
        kept[i] = std::any_of(keys.begin(), keys.end(),
                              [&](const KeyRange& k) { return k.offset < offset + size && offset < k.offset + k.size; });
        if (!kept[i]) cut.emplace_back(offset, offset + size);
    }
    std::sort(cut.begin(), cut.end());
    std::vector<std::pair<size_t, size_t>> merged;
    for (auto r : cut) {
        if (!merged.empty() && r.first <= merged.back().second) merged.back().second = std::max(merged.back().second, r.second);
        else merged.push_back(r);
    }
    // An offset outside every cut range moves down by the bytes cut before it.
    auto remap = [&](size_t offset, size_t size, size_t* out) {
        size_t removed = 0;
        for (auto [a, b] : merged) {
            if (offset + size <= a) break;
            if (offset < b) return false;  // overlaps texels that leave the pak
            removed += b - a;
        }
        *out = offset - removed;
        return true;
    };
    std::vector<uint8_t> result(file.begin(), file.begin() + blockStart);
    auto patch = [&](pc::Bytes record, size_t at, uint32_t value) {
        put(result.data() + size_t(record.data() - file.data()) + at, value);
    };
    for (uint32_t i = 0; i < pak.count(pc::Pak::VertexBuffer); ++i) {
        auto vb = pak.record(pc::Pak::VertexBuffer, i);
        size_t moved;
        if (vb.size() < 36 || !remap(word(vb, 32), word(vb, 20), &moved)) return {};
        patch(vb, 32, uint32_t(moved));
    }
    for (uint32_t i = 0; i < pak.count(pc::Pak::Texture); ++i) {
        auto t = pak.record(pc::Pak::Texture, i);
        if (t.size() != 20) return {};
        if (plan.entries[i].kind != PcTexturePlan::None && !kept[i]) {
            patch(t, 4, ~0u);  // in the cache (textureData fails, textureSize still answers)
            continue;
        }
        size_t moved;
        const uint32_t packed = word(t, 12);
        const size_t size = (packed & 0xfffff) == kVolume
            ? (size_t(1) << ((packed >> 20) & 15)) * (size_t(1) << ((packed >> 24) & 15)) * (size_t(1) << (packed >> 28))
            : kept[i] ? textureBytes(packed) : 0;
        if (word(t, 4) >= block.size()) continue;  // already unusable
        if (!remap(word(t, 4), size, &moved)) return {};
        patch(t, 4, uint32_t(moved));
    }
    const auto main = pak.main();
    for (const auto& k : keys) {
        size_t moved;
        if (!remap(k.offset, k.size, &moved)) return {};
        put(result.data() + size_t(main.data() - file.data()) + k.track, uint32_t(moved));
    }
    size_t at = 0;
    for (auto [a, b] : merged) {
        result.insert(result.end(), block.begin() + at, block.begin() + a);
        at = b;
    }
    result.insert(result.end(), block.begin() + at, block.end());
    const size_t newSize = result.size() - blockStart;
    result.insert(result.end(), file.begin() + blockStart + block.size(), file.end());
    // the texture block size in the header's tail (pc::Pak::load)
    const size_t types = 31 - size_t(pak.xbox());
    put(result.data() + 12 + 12 * types, uint32_t(newSize));
    // Change only the counts. Keep the first graph's addresses,
    // all other main-block offsets and the original export stride.
    if (hasRepeatedParticleGraph(pak)) {
        for (auto type : {pc::Pak::ParticleState, pc::Pak::ParticleDescriptor})
            put(result.data() + 12 + 4 * (2 * types + type), pak.count(type) / 2);
    }
    return result;
}
}  // namespace fsw::vita
