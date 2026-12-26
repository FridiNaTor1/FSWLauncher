#include "fswth/libraries/physics/WideTree.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "fswth/import/triangle_tree.h"

namespace fswth {

namespace {
float Surface(const hkAabb &b) {
    const hkVector4 d = b.m_max - b.m_min;
    return d.x * d.y + d.y * d.z + d.z * d.x;
}
}  // namespace

// What a wide tree is made from: a tree of pairs, and the boxes of what its leaves hold if each gets a place of its own
struct hkWideTree::Source {
    const std::vector<hkPairNode> &pairs;
    const std::vector<hkAabb> *pBoxes = nullptr;
    const std::vector<uint32_t> *pOrder = nullptr;

    hkAabb boxOf(int first, int count) const {
        hkAabb box;
        for (int i = first; i < first + count; i++)
            box.include((*pBoxes)[(*pOrder)[static_cast<size_t>(i)]]);
        return box;
    }
};

// One of the pairs' nodes, or `count` things of one
struct hkWideTree::Part {
    int node = -1, first = 0, count = 0;
    hkAabb box;

    static Part Of(const Source &source, int node) {
        const hkPairNode &n = source.pairs[static_cast<size_t>(node)];
        Part part;
        part.box = n.box();
        if (n.count && source.pBoxes)
            part.first = n.left, part.count = n.count;
        else
            part.node = node;
        return part;
    }
    bool isWhole(const Source &source) const { return node >= 0 ? source.pairs[static_cast<size_t>(node)].count != 0 : count == 1; }
    std::pair<Part, Part> parted(const Source &source) const {
        if (node >= 0) {
            const int left = source.pairs[static_cast<size_t>(node)].left;
            return {Of(source, left), Of(source, left + 1)};
        }
        Part a = *this, b = *this;
        a.count = count / 2;
        b.first += a.count;
        b.count -= a.count;
        a.box = source.boxOf(a.first, a.count);
        b.box = source.boxOf(b.first, b.count);
        return {a, b};
    }
};

void hkWideTree::setCells(const hkAabb &all) {
    float most = 0;
    for (int i = 0; i < 3; i++)
        most = std::max({most, std::fabs(all.m_min[i]), std::fabs(all.m_max[i])});
    for (int i = 0; i < 3; i++) {
        // Not so fine that the last digits of the numbers count beside a cell
        const float cell = std::max({(all.m_max[i] - all.m_min[i]) / 65520.0f, most * 0x1p-17f, 0x1p-10f});
        m_scale[i] = 1.0f / cell;
        m_from[i] = all.m_min[i] - 4.0f * cell;
        m_reach[i] = cell * 0x1p18f;
    }
}

hkWideTree::Node hkWideTree::Closed() {
    Node node;
    for (int k = 0; k < 4; k++)
        Close(node, k);
    return node;
}

void hkWideTree::Close(Node &node, int k) {
    for (int i = 0; i < 3; i++) {
        node.side[i][k] = 65535;
        node.side[i + 3][k] = 0;
    }
    node.way[k] = 0;
}

void hkWideTree::set(Node &node, int k, const hkAabb &box) const {
    for (int i = 0; i < 3; i++) {
        const auto cells = [&](float f) { return static_cast<int>(std::clamp((f - m_from[i]) * m_scale[i], 0.0f, 65535.0f)); };
        node.side[i][k] = static_cast<uint16_t>(std::max(cells(box.m_min[i]) - 1, 0));
        node.side[i + 3][k] = static_cast<uint16_t>(std::min(cells(box.m_max[i]) + 2, 65535));
    }
}

int hkWideTree::add(const Source &source, const Part &whole, int depth) {
    m_bDeep |= depth > DEPTH;
    if (m_bDeep)
        return 0;
    // The largest one is parted until there are four
    Part parts[4] = {whole};
    int n = 1;
    while (n < 4) {
        int largest = -1;
        for (int k = 0; k < n; k++)
            if (!parts[k].isWhole(source) && (largest < 0 || Surface(parts[k].box) > Surface(parts[largest].box)))
                largest = k;
        if (largest < 0)
            break;
        std::tie(parts[largest], parts[n]) = parts[largest].parted(source);
        n++;
    }
    const size_t at = m_nodes.size();
    m_nodes.push_back(Closed());
    for (int k = 0; k < n; k++) {
        set(m_nodes[at], k, parts[k].box);
        const Part &p = parts[k];
        const int way = !p.isWhole(source) ? add(source, p, depth + 1)
                : ~(p.node >= 0 ? p.node : static_cast<int>((*source.pOrder)[static_cast<size_t>(p.first)]));
        m_nodes[at].way[k] = way;
    }
    return static_cast<int>(at);
}

void hkWideTree::build(const std::vector<hkPairNode> &pairs) {
    m_nodes.clear();
    m_bDeep = false;
    if (pairs.empty() || pairs[0].count)
        return;
    const Source source{pairs};
    add(source, Part::Of(source, 0), 0);
    if (m_bDeep)
        m_nodes.clear();
    m_nodes.shrink_to_fit();
}

void hkWideTree::build(const std::vector<hkAabb> &boxes) {
    m_nodes.clear();
    m_bDeep = false;
    if (boxes.empty() || boxes.size() > 32767)
        return;
    // The builder of the meshes' trees takes each for a triangle from corner to corner
    std::vector<float> corners;
    std::vector<uint16_t> triangles;
    for (const hkAabb &b : boxes) {
        const auto low = static_cast<uint16_t>(corners.size() / 3), high = static_cast<uint16_t>(low + 1);
        triangles.insert(triangles.end(), {low, high, low, uint16_t(0)});
        corners.insert(corners.end(), {b.m_min.x, b.m_min.y, b.m_min.z, b.m_max.x, b.m_max.y, b.m_max.z});
    }
    import::TriangleTree tree;
    tree.build(corners.data(), triangles.data(), boxes.size());
    std::vector<hkPairNode> pairs;
    pairs.reserve(tree.nodes.size());
    for (const import::TriangleTree::Node &n : tree.nodes)
        pairs.push_back({{n.box.low[0], n.box.low[1], n.box.low[2]}, {n.box.high[0], n.box.high[1], n.box.high[2]}, n.left, n.count});
    const Source source{pairs, &boxes, &tree.order};
    add(source, Part::Of(source, 0), 0);
    if (m_bDeep)
        m_nodes.clear();
}

}  // namespace fswth
