#include "import/triangle_tree.h"

#include <algorithm>
#include <cfloat>
#include <cstring>

namespace fswth::import {
TriangleTree::Box::Box() : low{FLT_MAX, FLT_MAX, FLT_MAX}, high{-FLT_MAX, -FLT_MAX, -FLT_MAX} {}

void TriangleTree::Box::include(const float (&p)[3]) {
    for (int i = 0; i < 3; i++) {
        if (p[i] < low[i]) low[i] = p[i];
        if (p[i] > high[i]) high[i] = p[i];
    }
}
void TriangleTree::Box::include(const Box& b) { include(b.low), include(b.high); }

void TriangleTree::build(const float* vertices, const uint16_t* triangles, size_t count) {
    nodes.clear(), order.clear();
    if (!count) return;
    std::vector<Box> boxes(count);
    for (size_t i = 0; i < count; i++) {
        for (int c = 0; c < 3; c++) {
            const float* v = vertices + 3 * size_t(triangles[4 * i + size_t(c)]);
            boxes[i].include({v[0], v[1], v[2]});
        }
        order.push_back(uint32_t(i));
    }
    nodes.reserve(count);
    nodes.emplace_back();
    split(0, 0, int32_t(count), boxes);
}

void TriangleTree::split(int32_t node, int32_t first, int32_t count, const std::vector<Box>& boxes) {
    Box box, centers;
    for (int i = first; i < first + count; i++) {
        const Box& b = boxes[order[size_t(i)]];
        box.include(b);
        centers.include({(b.low[0] + b.high[0]) * 0.5f, (b.low[1] + b.high[1]) * 0.5f, (b.low[2] + b.high[2]) * 0.5f});
    }
    nodes[size_t(node)] = {box, first, count};
    const float span[3] = {centers.high[0] - centers.low[0], centers.high[1] - centers.low[1], centers.high[2] - centers.low[2]};
    const int axis = span[0] >= span[1] && span[0] >= span[2] ? 0 : span[1] >= span[2] ? 1 : 2;
    if (count <= 4 || !(span[axis] > 0)) return;
    // The cheapest of 15 cuts by the surface of the halves
    constexpr int kBins = 16;
    Box bins[kBins];
    int counts[kBins] = {};
    const float scale = kBins * 0.9999f / span[axis];
    const auto bin = [&](uint32_t t) {
        const float c = (boxes[t].low[axis] + boxes[t].high[axis]) * 0.5f;
        return std::clamp(static_cast<int>((c - centers.low[axis]) * scale), 0, kBins - 1);
    };
    for (int i = first; i < first + count; i++) {
        const int b = bin(order[size_t(i)]);
        bins[b].include(boxes[order[size_t(i)]]);
        counts[b]++;
    }
    const auto area = [](const Box& b) {
        const float x = b.high[0] - b.low[0], y = b.high[1] - b.low[1], z = b.high[2] - b.low[2];
        return x * y + y * z + z * x;
    };
    float right[kBins] = {}, best = FLT_MAX;
    Box sum;
    int n = 0, cut = -1;
    for (int i = kBins - 1; i > 0; i--) {
        if (counts[i]) sum.include(bins[i]);
        n += counts[i];
        right[i] = n ? area(sum) * static_cast<float>(n) : FLT_MAX;
    }
    sum = Box();
    n = 0;
    for (int i = 0; i + 1 < kBins; i++) {
        if (counts[i]) sum.include(bins[i]);
        n += counts[i];
        if (n == 0 || n == count) continue;
        const float cost = area(sum) * static_cast<float>(n) + right[i + 1];
        if (cost < best) best = cost, cut = i;
    }
    if (cut < 0) return;
    const auto mid = std::stable_partition(order.begin() + first, order.begin() + first + count, [&](uint32_t t) { return bin(t) <= cut; });
    const int left = static_cast<int>(mid - order.begin()) - first;
    if (left == 0 || left == count) return;
    const auto children = static_cast<int32_t>(nodes.size());
    nodes.emplace_back(), nodes.emplace_back();
    nodes[size_t(node)].left = children;
    nodes[size_t(node)].count = 0;
    split(children, first, left, boxes);
    split(children + 1, first + left, count - left, boxes);
}

bool TriangleTree::fits(size_t triangles) const {
    if (order.size() != triangles || nodes.empty() != !triangles) return false;
    for (uint32_t t : order) if (t >= triangles) return false;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const Node& n = nodes[i];
        // children come after their parent, so that nothing goes round in circles
        if (n.count ? n.count < 0 || n.left < 0 || size_t(n.left) + size_t(n.count) > triangles : n.left <= int64_t(i) || size_t(n.left) + 1 >= nodes.size()) return false;
    }
    return true;
}

namespace {
struct Head { char tag[4]; uint32_t builder; struct { uint32_t nodes, triangles; } mesh[3]; };
constexpr char kTag[] = {'F', 'S', 'W', 'T'};
}  // namespace

std::vector<uint8_t> PackTrees(const LevelTrees& trees) {
    Head h{{kTag[0], kTag[1], kTag[2], kTag[3]}, TriangleTree::kBuilder, {}};
    std::vector<uint8_t> out(sizeof h);
    const auto add = [&](const void* data, size_t size) { out.insert(out.end(), static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size); };
    for (size_t i = 0; i < trees.size(); ++i) {
        const auto& t = trees[i];
        h.mesh[i] = {uint32_t(t.nodes.size()), uint32_t(t.order.size())};
        if (t.nodes.empty()) continue;
        add(t.nodes.data(), t.nodes.size() * sizeof t.nodes[0]);
        add(t.order.data(), t.order.size() * sizeof t.order[0]);
    }
    std::memcpy(out.data(), &h, sizeof h);
    return out;
}

bool ReadTrees(fsw::import::xbox::Bytes data, LevelTrees& out) {
    out = {};
    Head h;
    if (data.size() < sizeof h) return false;
    std::memcpy(&h, data.data(), sizeof h);
    if (std::memcmp(h.tag, kTag, sizeof kTag) || h.builder != TriangleTree::kBuilder) return false;
    size_t at = sizeof h;
    for (size_t i = 0; i < out.size(); ++i) {
        auto& t = out[i];
        const uint64_t nodes = uint64_t(h.mesh[i].nodes) * sizeof t.nodes[0], order = uint64_t(h.mesh[i].triangles) * 4;
        if (nodes + order > data.size() - at) return out = {}, false;
        if (!nodes) continue;
        t.nodes.resize(h.mesh[i].nodes), t.order.resize(h.mesh[i].triangles);
        std::memcpy(t.nodes.data(), &data[at], size_t(nodes));
        if (order) std::memcpy(t.order.data(), &data[at + size_t(nodes)], size_t(order));
        at += size_t(nodes + order);
        if (!t.fits(h.mesh[i].triangles)) return out = {}, false;
    }
    return true;
}
}  // namespace fswth::import
