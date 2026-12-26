#include "scene/opaque_order.h"

#include <cstdio>
#include <numeric>
#include <tuple>

namespace {
using fsw::render::CullMode;
using fsw::scene::OpaqueOrder;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); return false; } } while (false)

struct Range {
    uint32_t object, first, count;
    CullMode cull;
    uint32_t ordinal;
};

struct Material {
    struct Pass { uint32_t texture, secondTexture; };
    Pass pass[3];
    int count;
};

bool testOrder() {
    OpaqueOrder order;
    // Include the field limits, tied materials, mixed culling and
    // an unused layer on a single-pass draw.
    std::vector<Material> materials{
        {{{1023, 0}, {511, 0}, {}}, 3}, {{{0, 0}, {UINT32_MAX, 0}, {}}, 1},
        {{{5, 0}, {511, 0}, {}}, 2}, {{{5, 0}, {}, {}}, 3},
        {{{5, 0}, {44, 0}, {}}, 2}, {{{5, 0}, {44, 0}, {}}, 2},
        {{{5, 0}, {}, {}}, 1}, {{{6, 0}, {}, {}}, 1}
    };
    auto key = [&](const Range& r) {
        const auto& m = materials[r.object];
        return std::tuple{m.pass[0].texture, m.pass[0].secondTexture, r.cull, m.count,
                          m.count > 1 ? m.pass[1].texture : 0, r.ordinal, r.first};
    };
    for (unsigned view = 0; view < 20; ++view) {
        if (view == 4) materials[4].pass[0].texture = 0;
        if (view == 8) materials[1].pass[1].texture = 12;
        for (unsigned count : {0u, 1u, 512u, 10u + view % 5, 45u}) {
            std::vector<Range> ranges;
            for (unsigned i = 0; i < count; ++i) {
                // Three ranges per descriptor. Vary the visible pieces.
                unsigned slot = (i / 3 + view / 3) % materials.size();
                ranges.push_back({slot, (i % 3) * 60, 3 + view * 3, CullMode(i / 7 % 3), i / 3 + view});
            }
            std::vector<uint32_t> expected(count), actual(count + 2, UINT32_MAX);
            std::iota(expected.begin(), expected.end(), 0u);
            std::sort(expected.begin(), expected.end(), [&](auto a, auto b) { return key(ranges[a]) < key(ranges[b]); });
            CHECK(order.prepare(ranges, materials, std::span(actual).subspan(1, count)));
            CHECK(std::equal(expected.begin(), expected.end(), actual.begin() + 1));
            CHECK(actual.front() == UINT32_MAX && actual.back() == UINT32_MAX);
        }
    }
    return true;
}

bool testFallback() {
    OpaqueOrder order;
    std::vector<Material> materials(2, Material{{{1, 0}, {}, {}}, 1});
    std::vector<Range> ranges{{0, 0, 3, CullMode::Back, 1}, {1, 0, 6, CullMode::Back, 2}};
    std::vector<uint32_t> indices{1, 0};
    auto rejected = [&] {
        const auto saved = indices;
        return !order.prepare(ranges, materials, indices) && indices == saved;
    };
    auto& m = materials[1];
    const auto valid = m;
    m.pass[0].texture = 1024;
    CHECK(rejected());
    m = valid;
    m.pass[0].secondTexture = 1;
    CHECK(rejected());
    m = valid;
    for (int count : {-1, 0, 4}) {
        m.count = count;
        CHECK(rejected());
    }
    m.count = 2;
    m.pass[1].texture = 512;
    CHECK(rejected());
    m = valid;
    ranges[1].object = 2;
    CHECK(rejected());
    ranges[1].object = 1;
    ranges[1].cull = CullMode(3);
    CHECK(rejected());
    ranges[1].cull = CullMode::Front;
    ranges[1].ordinal = 0;
    CHECK(rejected());
    ranges[1].ordinal = 1;
    CHECK(rejected());
    ranges[1].first = 3;
    CHECK(order.prepare(ranges, materials, indices));
    ranges[0].first = 6;
    CHECK(rejected());
    ranges.clear();
    for (unsigned i = 0; i < 513; ++i) ranges.push_back({1, 0, 3, CullMode::Front, i});
    indices.resize(513);
    CHECK(rejected());
    ranges.pop_back();
    CHECK(rejected());
    return true;
}
}  // namespace

int main() {
    return testOrder() && testFallback() ? 0 : 1;
}
