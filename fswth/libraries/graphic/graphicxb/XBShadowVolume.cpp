// Whether a shadow volume has a hole. The original draws a volume's back faces, which count up, and then its front faces,
// which count down, because the console's counter stops at 0. If there is no hole, each point's sum is 0 or more after both,
// in whatever order they come: both sides then go in one draw (XBVideo::RenderShadowItem).
#include <algorithm>
#include <array>
#include <cstring>

#include "engine/scene/shadow_volume.h"
#include "fswth/libraries/graphic/graphicxb/XBIndexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"

namespace fswth {

namespace {

struct Attribute {
    int offset = -1, size = 0;
};

using Three = std::array<unsigned char, 12>;

// Three numbers as they lie there: bytes and shorts without the fourth beside them, floats without a second zero
Three CopyThree(const unsigned char *vertex, const Attribute &from) {
    Three out{};
    if (from.size == 12) {
        float v[3];
        std::memcpy(v, vertex + from.offset, sizeof v);
        for (float &f : v)
            f += 0.0f;
        std::memcpy(out.data(), v, sizeof v);
    } else {
        std::memcpy(out.data(), vertex + from.offset, static_cast<size_t>(from.size / 4 * 3));
    }
    return out;
}

// A place with two weights and three bones; where a weight is 0 its bone doesn't matter
struct Point {
    Three place;
    unsigned char weights[2], bones[3];
};
static_assert(sizeof(Point) == 17);

bool FindHoles(const XBRenderCookie &Cookie, const ZeroRenderDescriptor &Owner) {
    if (Owner.primitive != ZERO_PRIMITIVE_TRIANGLELIST || Cookie._nStreams != 1 || Cookie._pVB[0]->IsDynamic())
        return true;
    Attribute at[16];
    int end = 0;
    import::ForEachAttribute(Cookie._ZeroFmt[0], Cookie._UVMap[0], [&](int input, fsw::gpu::Attribute, int size) {
        if (input < 16)
            at[input] = {end, size};
        end += size;
    });
    const bool skin = (Cookie._ZeroFmt[0] & ZERO_FORMAT_SHADOW) != 0;
    const uint32_t stride = Cookie._Stride[0], count = static_cast<uint32_t>(Owner.vertexCount);
    if (at[0].offset < 0 || at[1].offset < 0 || stride < static_cast<uint32_t>(end) || Cookie._pVB[0]->GetSize() < stride * count)
        return true;

    using fsw::scene::NumberOf;
    std::vector<fsw::scene::SidedCorner> vertices;  // the side: the normal, or the triangle. By it the sun moves a corner or not
    vertices.reserve(count);
    const auto *vertex = static_cast<const unsigned char *>(Cookie._pVB[0]->GetData());
    for (uint32_t i = 0; i < count; i++, vertex += stride) {
        if (!skin) {
            vertices.emplace_back(NumberOf(CopyThree(vertex, at[0])), NumberOf(CopyThree(vertex, at[1])));
            continue;
        }
        // The vertex' own corner and the two after it, as shaders/zero_shadow.vert reads them
        static constexpr struct {
            int place, weights, first, bones;
        } CORNERS[3] = {{0, 12, 0, 13}, {4, 12, 2, 15}, {5, 14, 0, 1}};
        std::array<uint64_t, 3> t;
        for (int corner = 0; corner < 3; corner++) {
            const auto &c = CORNERS[corner];
            const unsigned char *weights = vertex + at[c.weights].offset + c.first, *bones = vertex + at[c.bones].offset;
            Point point{CopyThree(vertex, at[c.place]), {weights[0], weights[1]}, {}};
            const int weight[3] = {weights[0], weights[1], 255 - weights[0] - weights[1]};
            for (int bone = 0; bone < 3; bone++)
                point.bones[bone] = weight[bone] ? bones[bone] : 0;
            t[static_cast<size_t>(corner)] = NumberOf(point);
        }
        // The same triangle, whichever of its corners is the vertex
        const std::array<uint64_t, 3> second{t[1], t[2], t[0]}, third{t[2], t[0], t[1]};
        vertices.emplace_back(t[0], NumberOf(std::min({t, second, third})));
    }
    const auto *index = Cookie._pIB ? static_cast<const uint16_t *>(Cookie._pIB->GetData()) : nullptr;
    const uint32_t corners = index ? static_cast<uint32_t>(Cookie._pIB->GetCount()) : count;
    fsw::scene::Seams seams;
    for (uint32_t i = 0; i + 3 <= corners; i += 3) {
        uint32_t t[3] = {i, i + 1, i + 2};
        for (uint32_t &corner : t)
            if (index && (corner = index[corner]) >= count)
                return true;
        seams.add(vertices[t[0]], vertices[t[1]], vertices[t[2]]);
    }
    return corners % 3 || !seams.closed();
}

}  // namespace

bool XBRenderCookie::IsClosed(const ZeroRenderDescriptor &Owner) {
    if (_nClosed < 0)
        _nClosed = !FindHoles(*this, Owner);
    return _nClosed != 0;
}

}  // namespace fswth
