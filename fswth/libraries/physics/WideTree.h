// A tree of boxes for rays, with four boxes in each node: the processor's vector unit asks for all four at once, and a node fills two
// lines of the PS Vita's cache where the same boxes fill eight in a tree of pairs. A side is a number of cells, and it lies one cell or
// more outside the real one. So a ray goes into some boxes in vain, but never past one that it meets, whatever the last digits are.
// Who finds a leaf asks for its exact box and its triangles himself, and thus gets the same answers on every platform.
#pragma once
#include <bit>
#include <cstdint>
#include <utility>
#include <vector>

#include "engine/platform/prefetch.h"
#include "fswth/libraries/physics/Math.h"

#if defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace fswth {

// A node of a tree of pairs
struct alignas(32) hkPairNode {
    float low[3], high[3];
    int left;   // children left and left + 1; a leaf: its first thing
    int count;  // a leaf's things, 0 for an inner node
    hkAabb box() const { return {{low[0], low[1], low[2]}, {high[0], high[1], high[2]}}; }
};

class hkCellRay;

class hkWideTree {
public:
    struct alignas(32) Node {
        uint16_t side[6][4];  // low x, y, z, high x, y, z of four boxes
        int32_t way[4];       // to a node, or ~ a leaf's number
    };
    static_assert(sizeof(Node) == 64);

    // The cells for boxes that lie in this one
    void setCells(const hkAabb &all);
    // From a tree of pairs, whose leaves keep the numbers of their nodes
    void build(const std::vector<hkPairNode> &pairs);
    // From boxes, whose numbers are the leaves'
    void build(const std::vector<hkAabb> &boxes);
    void clear() { m_nodes.clear(); }
    bool empty() const { return m_nodes.empty(); }

    // A node that nothing enters; one of its four boxes
    static Node Closed();
    static void Close(Node &node, int k);
    void set(Node &node, int k, const hkAabb &box) const;

    // leaf(number, limit) for every leaf whose box the ray enters at t in 0 .. limit, more or less in the order of t. It may lower the
    // limit, and ends the search with true
    template <class Leaf>
    bool walk(const hkCellRay &ray, float limit, Leaf &&leaf) const;

    std::vector<Node> m_nodes;

private:
    friend class hkCellRay;
    struct Part;
    struct Source;
    int add(const Source &source, const Part &whole, int depth);

    static constexpr int DEPTH = 60;  // a deeper one isn't built
    float m_from[3] = {}, m_scale[3] = {}, m_reach[3] = {};
    bool m_bDeep = false;
};

// The segment from + t * dir in the cells of such a tree
class hkCellRay {
public:
    hkCellRay(const hkWideTree &tree, const hkBoxRay &ray, const hkVector4 &from, const hkVector4 &dir) {
        m_bFits = ray.plain();
        for (int i = 0; i < 3; i++) {
            const float to = from[i] + dir[i], reach = tree.m_reach[i];
            m_bFits &= from[i] > -reach && from[i] < reach && to > -reach && to < reach;
            const float way = dir[i] * tree.m_scale[i];
            // Along an axis on which it goes no way at all, every box is either entered at once or never
            const float inverse = way > 0x1p-30f || way < -0x1p-30f ? 1.0f / way : 0x1p30f;
            const float at = (from[i] - tree.m_from[i]) * tree.m_scale[i] * -inverse;
            for (int k = 0; k < 4; k++) {
                m_inverse[i][k] = inverse;
                m_at[i][k] = at;
            }
            m_near[i] = static_cast<uint8_t>(inverse > 0 ? i : i + 3);
            m_far[i] = static_cast<uint8_t>(inverse > 0 ? i + 3 : i);
        }
    }
    // Else its numbers are too large for the cells, or not numbers at all
    bool fits() const { return m_bFits; }

    // The bits of those of the four boxes that are entered at t in 0 .. limit, and where
    unsigned enters(const hkWideTree::Node &node, float limit, float (&t)[4]) const {
#if defined(__ARM_NEON)
        const auto side = [&](unsigned number, int i) {
            return vmlaq_f32(vld1q_f32(m_at[i]), vcvtq_f32_u32(vmovl_u16(vld1_u16(node.side[number]))), vld1q_f32(m_inverse[i]));
        };
        const float32x4_t in = vmaxq_f32(vmaxq_f32(side(m_near[0], 0), side(m_near[1], 1)), vmaxq_f32(side(m_near[2], 2), vdupq_n_f32(0)));
        const float32x4_t out = vminq_f32(vminq_f32(side(m_far[0], 0), side(m_far[1], 1)), vminq_f32(side(m_far[2], 2), vdupq_n_f32(limit)));
        vst1q_f32(t, in);
#if defined(__arm__)
        // (the compiler makes four comparisons on the other unit of a <= b, since it thinks of the smallest numbers as well)
        uint32x4_t is;
        __asm__("vcge.f32 %q0, %q2, %q1" : "=w"(is) : "w"(in), "w"(out));
#else
        const uint32x4_t is = vcleq_f32(in, out);
#endif
        const uint64_t bits = vget_lane_u64(vreinterpret_u64_u16(vmovn_u32(is)), 0);
        const uint32_t two = static_cast<uint32_t>(bits), others = static_cast<uint32_t>(bits >> 32);
        return (two & 1) | (two >> 30 & 2) | (others & 1) << 2 | (others >> 28 & 8);
#elif defined(__SSE2__)
        const auto side = [&](unsigned number, int i) {
            const __m128i cells = _mm_unpacklo_epi16(_mm_loadl_epi64(reinterpret_cast<const __m128i *>(node.side[number])), _mm_setzero_si128());
            return _mm_add_ps(_mm_load_ps(m_at[i]), _mm_mul_ps(_mm_cvtepi32_ps(cells), _mm_load_ps(m_inverse[i])));
        };
        const __m128 in = _mm_max_ps(_mm_max_ps(side(m_near[0], 0), side(m_near[1], 1)), _mm_max_ps(side(m_near[2], 2), _mm_setzero_ps()));
        const __m128 out = _mm_min_ps(_mm_min_ps(side(m_far[0], 0), side(m_far[1], 1)), _mm_min_ps(side(m_far[2], 2), _mm_set1_ps(limit)));
        _mm_storeu_ps(t, in);
        return static_cast<unsigned>(_mm_movemask_ps(_mm_cmple_ps(in, out)));
#else
        unsigned entered = 0;
        for (int k = 0; k < 4; k++) {
            float in = 0, out = limit;
            for (int i = 0; i < 3; i++) {
                const float a = m_at[i][k] + static_cast<float>(node.side[m_near[i]][k]) * m_inverse[i][k];
                const float b = m_at[i][k] + static_cast<float>(node.side[m_far[i]][k]) * m_inverse[i][k];
                in = a > in ? a : in;
                out = b < out ? b : out;
            }
            t[k] = in;
            entered |= static_cast<unsigned>(in <= out) << k;
        }
        return entered;
#endif
    }

private:
    alignas(16) float m_at[3][4], m_inverse[3][4];
    uint8_t m_near[3], m_far[3];  // which side of a box comes first
    bool m_bFits;
};

template <class Leaf>
bool hkWideTree::walk(const hkCellRay &ray, float limit, Leaf &&leaf) const {
    if (m_nodes.empty())
        return false;
    struct Later {
        int32_t way;
        float t;
    };
    Later later[DEPTH * 3 + 4];
    int waiting = 0;
    for (int32_t way = 0;;) {
        if (way < 0) {
            if (leaf(static_cast<int>(~way), limit))
                return true;
        } else {
            const Node &node = m_nodes[static_cast<size_t>(way)];
            alignas(16) float t[4];
            if (unsigned in = ray.enters(node, limit, t)) {
                // The nearest one is next, the others wait, the nearest of them on top
                const int k = std::countr_zero(in), first = waiting;
                Later next{node.way[k], t[k]};
                while (in &= in - 1) {
                    const int other = std::countr_zero(in);
                    Later one{node.way[other], t[other]};
                    if (one.t < next.t)
                        std::swap(one, next);
                    int at = waiting++;
                    for (; at > first && later[at - 1].t < one.t; at--)
                        later[at] = later[at - 1];
                    later[at] = one;
                }
                way = next.way;
                if (way >= 0)
                    fsw::PrefetchAll(&m_nodes[static_cast<size_t>(way)]);
                continue;
            }
        }
        do {
            if (!waiting)
                return false;
        } while (later[--waiting].t > limit);
        way = later[waiting].way;
    }
}

}  // namespace fswth
