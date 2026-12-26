#include "render/mesh_cull.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fsw::render {
std::vector<MeshPiece> MeshPieces(const MeshBuffer& mesh) {
    std::vector<MeshPiece> out;
    if (mesh.stride != sizeof(MeshVertex)) return out;
    const size_t vertices = mesh.vertices.size() / mesh.stride;
    for (size_t i = 0; i + 3 <= mesh.indices.size(); i += 3) {
        const uint32_t* tri = &mesh.indices[i];
        if (tri[0] >= vertices || tri[1] >= vertices || tri[2] >= vertices) return {};
        MeshVertex v[3];
        for (int k = 0; k < 3; ++k) std::memcpy(&v[k], mesh.vertices.data() + size_t(tri[k]) * mesh.stride, sizeof(MeshVertex));
        if (out.empty() || out.back().count >= kMeshPieceIndices) {
            MeshPiece p;
            p.first = uint32_t(i);
            std::copy(v[0].pos, v[0].pos + 3, p.lo);
            std::copy(v[0].pos, v[0].pos + 3, p.hi);
            out.push_back(p);
        }
        MeshPiece& p = out.back();
        p.count += 3;
        for (const MeshVertex& a : v)
            for (int k = 0; k < 3; ++k) p.lo[k] = std::min(p.lo[k], a.pos[k]), p.hi[k] = std::max(p.hi[k], a.pos[k]);
    }
    return out;
}

namespace {
// The clip planes of one transform as inequalities a.p + d >= 0 in model space: the near plane, then the four sides of
// each eye
struct Planes {
    float n[9][3], d[9], size[9];
    float extrude[3];
    bool shadow, both;

    bool set(const MeshUniforms& u, const float map[4], const stereo::EyeStep* right) {
        if (u.mode[2] & kMeshSkinned) return false;
        // Row vectors, as mesh.vert: clip = (p * modelView) * proj
        float m[4][4];
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) {
                float sum = r == 3 ? u.proj[3][c] : 0;
                for (int k = 0; k < 3; ++k) sum += u.modelView[r][k] * u.proj[k][c];
                m[r][c] = sum;
            }
        const auto plane = [&](int i, float x, float y, float z, float w, float one = 0) {
            const auto at = [&](int r) { return m[r][0] * x + m[r][1] * y + m[r][2] * z + m[r][3] * w; };
            size[i] = std::abs(m[3][0] * x) + std::abs(m[3][1] * y) + std::abs(m[3][2] * z) + std::abs(m[3][3] * w) +
                      std::abs(one);
            for (int r = 0; r < 3; ++r) n[i][r] = at(r);
            d[i] = at(3) + one;
        };
        plane(0, 0, 0, -1.f / 16777216.f, 1);  // reversed depth: z <= w is the near plane
        both = right != nullptr;
        for (int i = 0; i < 2; ++i) {
            // -w <= a x + b w + c <= w, x (or y) before the frame's offset
            const auto sides = [&](int first, float a, float b, float c) {
                plane(first, i ? 0 : a, i ? a : 0, 0, 1 + b, c);
                plane(first + 1, i ? 0 : -a, i ? -a : 0, 0, 1 - b, -c);
            };
            const float offset = map[2 + i] - u.frame[i] * map[i];
            sides(1 + 2 * i, map[i], offset, 0);
            // (eye_step.h on the frame coordinate x - offset w, then the mapping)
            if (both)
                sides(5 + 2 * i, right->scale[i] * map[i],
                      map[2 + i] + (right->lean[i] - right->scale[i] * u.frame[i]) * map[i], right->shift[i] * map[i]);
        }
        shadow = u.mode[0] == kMeshShadow;  // vertices can move along the light
        for (int k = 0; k < 3; ++k) extrude[k] = shadow ? u.dirAxis[k][0] * -u.material[0] : 0;
        return true;
    }
    bool visible(const MeshPiece& p) const {
        return inside(p, 0, 1) && (inside(p, 1, 5) || (both && inside(p, 5, 9)));
    }
    bool inside(const MeshPiece& p, int from, int to) const {
        for (int i = from; i < to; ++i) {
            float reach = d[i], scale = size[i];
            for (int k = 0; k < 3; ++k) {
                const float a = n[i][k] * p.lo[k], b = n[i][k] * p.hi[k];
                reach += std::max(a, b);
                scale += std::max(std::abs(a), std::abs(b));
            }
            if (shadow) {
                const float move = n[i][0] * extrude[0] + n[i][1] * extrude[1] + n[i][2] * extrude[2];
                reach += std::max(0.f, move);
                scale += std::abs(move);
            }
            // The margin covers the rounding of the shader's own order of operations. NaN stays visible.
            if (reach < scale * -1e-5f) return false;
        }
        return true;
    }
};
}  // namespace

bool VisibleSpans(std::span<const MeshPiece> pieces, uint32_t first, uint32_t count, const MeshUniforms& uniforms,
                  const float map[4], MeshSpans& out, const stereo::EyeStep* right) {
    out.clear();
    const uint32_t end = first + count;
    Planes planes;
    if (pieces.empty() || end > pieces.back().first + pieces.back().count || !planes.set(uniforms, map, right)) return false;
    auto piece = std::upper_bound(pieces.begin(), pieces.end(), first,
                                  [](uint32_t at, const MeshPiece& p) { return at < p.first; });
    for (--piece; piece != pieces.end() && piece->first < end; ++piece) {
        if (!planes.visible(*piece)) continue;
        const uint32_t from = std::max(piece->first, first), to = std::min(piece->first + piece->count, end);
        if (!out.empty() && out.back().first + out.back().second == from) out.back().second = to - out.back().first;
        else out.push_back({from, to - from});
    }
    return true;
}
}  // namespace fsw::render
