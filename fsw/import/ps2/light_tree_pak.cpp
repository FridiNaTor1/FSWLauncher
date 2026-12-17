#include "import/ps2/light_tree_pak.h"

#include <cstring>

namespace fsw {

bool DecodeLightTree(const uint8_t* data, size_t size, const std::function<bool(uint32_t, int*, int*)>& primAt,
                     game::LevelLightTree* out, std::string* error, bool packed) {
    *out = game::LevelLightTree{};
    size_t p = 0;
    auto fail = [&](const char* what) {
        if (error) *error = std::string("level.ltr: ") + what;
        *out = game::LevelLightTree{};
        return false;
    };
    auto u32 = [&](uint32_t* v) {
        if (p + 4 > size) return false;
        std::memcpy(v, data + p, 4);
        p += 4;
        return true;
    };
    auto f32 = [&](float* v) {
        uint32_t u;
        if (!u32(&u)) return false;
        std::memcpy(v, &u, 4);
        return true;
    };
    auto s16 = [&](int* v) {
        if (p + 2 > size) return false;
        int16_t s;
        std::memcpy(&s, data + p, 2);
        p += 2;
        *v = s;
        return true;
    };
    uint32_t magic = 0, count = 0;
    if (!u32(&magic) || magic != 0x3254474cu) return fail("not an LGT2 file");
    if (packed) {
        // PC LGT2 has a 16-bit count and a single flag byte after each descriptor.
        int n;
        if (!s16(&n) || n < 0 || size_t(n) > (size - p) / 29) return fail("packed segment table past the end");
        count = uint32_t(n);
    } else if (!u32(&count) || count > (size - p) / 32) return fail("segment table past the end");
    out->segments.resize(count);
    for (game::LevelLightTree::Segment& g : out->segments) {
        uint32_t desc = 0, skip = 0;
        u32(&desc);
        if (packed) ++p;
        else u32(&skip);
        f32(&g.min.x), f32(&g.max.x), f32(&g.min.y), f32(&g.max.y), f32(&g.min.z), f32(&g.max.z);
        if (desc && !primAt(desc, &g.mesh, &g.prim)) g.mesh = g.prim = -1;
    }
    int nodes = 0;
    if (!s16(&nodes) || nodes < 0) return fail("node count");
    out->nodes.resize(size_t(nodes));
    for (game::LevelLightTree::Node& n : out->nodes) {
        uint32_t flags = 0;
        if (!u32(&flags) || !f32(&n.split)) return fail("node past the end");
        n.leaf = (flags & 4) != 0;
        n.axisX = (flags & 1) != 0;
        if (!n.leaf) {
            if (!s16(&n.child[0]) || !s16(&n.child[1])) return fail("node past the end");
            if (n.child[0] >= nodes || n.child[1] >= nodes) return fail("child index");
            continue;
        }
        const uint32_t k = flags >> 3 & 0xfffff;
        n.segments.resize(k);
        for (int& s : n.segments) {
            if (!s16(&s)) return fail("leaf past the end");
            if (s < 0 || uint32_t(s) >= count) return fail("segment index");
        }
    }
    return true;
}

}  // namespace fsw
