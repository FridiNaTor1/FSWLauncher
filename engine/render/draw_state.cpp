#include "render/draw_state.h"
#include "render/mesh_uniforms.h"

#include <algorithm>
#include <cmath>

namespace fsw::render {

float MipLodLevel(const MipLod& l, float q) {
    const float lod = l.fixed ? l.k : std::log2(1.0f / q) * l.lScale + l.k;
    if (lod < 0.0f) return lod;
    const float c = lod < l.maxLevel ? lod : l.maxLevel;
    return l.nearestLevel ? std::floor(c) : c;
}

bool AlphaTestPasses(CompareOp test, uint32_t ref, uint32_t a) {
    switch (test) {
    case CompareOp::Never: return false;
    case CompareOp::Always: return true;
    case CompareOp::Less: return a < ref;
    case CompareOp::LessOrEqual: return a <= ref;
    case CompareOp::Equal: return a == ref;
    case CompareOp::GreaterOrEqual: return a >= ref;
    case CompareOp::Greater: return a > ref;
    default: return a != ref;
    }
}

bool AlphaTestCanFail(CompareOp test, uint32_t ref, uint32_t low) {
    switch (test) {
    case CompareOp::Always: return false;
    case CompareOp::LessOrEqual: return ref < 255;
    case CompareOp::Equal: return !(low == 255 && ref == 255);
    case CompareOp::GreaterOrEqual: return low < ref;
    case CompareOp::Greater: case CompareOp::NotEqual: return low <= ref;
    default: return true;  // Never; Less (255 fails every reference)
    }
}

bool AlphaTestCanPass(CompareOp test, uint32_t ref) {
    switch (test) {
    case CompareOp::Never: return false;
    case CompareOp::Less: return ref > 0;
    case CompareOp::Greater: return ref < 255;
    default: return true;
    }
}

uint32_t LowestPixelAlpha(bool textured, bool combine, TexFunc func, bool texAlpha, uint32_t colour, uint32_t texel) {
    if (!textured) return colour;
    if (combine) return 0;
    if (!texAlpha) return colour;
    switch (func) {
    case TexFunc::Modulate: return colour * texel / 128;
    case TexFunc::Highlight: return std::min<uint32_t>(255, colour + texel);
    default: return texel;
    }
}

uint32_t LowestMeshAlpha(std::span<const MeshUniforms> rows, int32_t layer, uint32_t vertex) {
    uint32_t low = rows.empty() ? 0 : 255;
    for (const MeshUniforms& m : rows) {
        const int32_t pass = layer ? layer : m.mode[1], flags = m.mode[2];
        const bool lightOnly = flags & kMeshLightOnly, added = (flags & kMeshAdditive) && !(flags & kMeshUnlit);
        uint32_t alpha = vertex;
        bool material = true;
        if ((flags & kMeshEnv) && pass == 1) alpha = 128, material = false;
        else if (m.mode[0] == kMeshLit) alpha = lightOnly ? 128 : added ? std::min(vertex, 128u) : vertex;
        else if (m.mode[0] == kMeshDual) alpha = lightOnly ? 128 : vertex;
        else if (m.mode[0] == kMeshLightmap) material = pass != 2;
        else return 0;  // shadow volumes: no colour
        if (material) {
            const float scale = m.material[3];
            if (!(scale > 0 && scale * 255 < 256)) return 0;  // (above, the program keeps the low eight bits)
            alpha = uint32_t(float(alpha) * scale);
        }
        low = std::min(low, alpha);
    }
    return low;
}

AlphaTestPlan PlanAlphaTest(CompareOp test, AlphaFail failMode, bool zWrite, bool writeAlpha) {
    AlphaTestPlan p;
    AlphaTestPass& full = p.pass[0];
    full.writeZ = zWrite;
    full.writeA = writeAlpha;
    if (test == CompareOp::Always) return p;  // no test: everything passes
    full.test = true;
    AlphaTestPass fail;
    fail.test = true;
    fail.invert = true;
    switch (failMode) {
    case AlphaFail::ColourOnly: fail.writeRGB = true, fail.writeA = writeAlpha, fail.writeZ = false; break;
    case AlphaFail::DepthOnly: fail.writeRGB = false, fail.writeA = false, fail.writeZ = zWrite; break;
    case AlphaFail::RgbOnly: fail.writeRGB = true, fail.writeA = false, fail.writeZ = zWrite; break;
    default: return p;  // Keep: discard
    }
    if (!fail.writeRGB && !fail.writeA && !fail.writeZ) return p;
    if (test == CompareOp::Never) {  // every pixel takes the fail path: one pass without a test
        fail.test = false;
        fail.invert = false;
        p.pass[0] = fail;
        return p;
    }
    p.passes = 2;
    p.pass[1] = fail;
    return p;
}

Rgba8 TextureFunction(TexFunc func, bool useAlpha, const Rgba8& cf, const Rgba8& ct) {
    auto mod = [](uint32_t a, uint32_t b) { return std::min<uint32_t>(0xff, (a * b) >> 7); };
    Rgba8 o;
    switch (func) {
    case TexFunc::Modulate:
        o = {mod(cf.r, ct.r), mod(cf.g, ct.g), mod(cf.b, ct.b), useAlpha ? mod(cf.a, ct.a) : cf.a};
        break;
    case TexFunc::Decal:
        o = {ct.r, ct.g, ct.b, useAlpha ? ct.a : cf.a};
        break;
    case TexFunc::Highlight:
        o = {std::min<uint32_t>(0xff, mod(cf.r, ct.r) + cf.a), std::min<uint32_t>(0xff, mod(cf.g, ct.g) + cf.a),
             std::min<uint32_t>(0xff, mod(cf.b, ct.b) + cf.a), useAlpha ? std::min<uint32_t>(0xff, ct.a + cf.a) : cf.a};
        break;
    default:
        o = {std::min<uint32_t>(0xff, mod(cf.r, ct.r) + cf.a), std::min<uint32_t>(0xff, mod(cf.g, ct.g) + cf.a),
             std::min<uint32_t>(0xff, mod(cf.b, ct.b) + cf.a), useAlpha ? ct.a : cf.a};
        break;
    }
    return o;
}

}  // namespace fsw::render
