#include "import/collision.h"

#include <cmath>
#include <cstring>

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
// hkMoppCodeStreamer::readMoppCodeFromArchive 0x4d28a0
bool ReadMopp(Bytes data, size_t& at, MoppCode& out) {
    if (!Fits(data, at, 20)) return false;
    out.offset = {F32(data, at), F32(data, at + 4), F32(data, at + 8)};
    out.scale = F32(data, at + 12);
    const int32_t size = I32(data, at + 16);
    at += 20;
    if (size <= 0 || !Fits(data, at, size_t(size)) || !(out.scale > 0) || !std::isfinite(out.scale)) return false;
    out.code = data.subspan(at, size_t(size));
    at += size_t(size);
    return true;
}
bool ReadVertices(Bytes data, std::vector<Vec3>& out) {
    out.resize(data.size() / 12);
    if (!out.empty()) std::memcpy(out.data(), data.data(), out.size() * 12);
    for (const Vec3& v : out)
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    return true;
}
bool ReadTriangles(Bytes data, size_t vertices, std::vector<CollisionTriangle>& out) {
    out.resize(data.size() / 8);
    for (size_t i = 0; i < out.size(); ++i) {
        out[i] = {U16(data, 8 * i), U16(data, 8 * i + 2), U16(data, 8 * i + 4), U16(data, 8 * i + 6)};
        if (out[i].a >= vertices || out[i].b >= vertices || out[i].c >= vertices) return false;
    }
    return true;
}
}  // namespace

bool ReadCollisionWorld(Bytes havokData, Bytes mopp, std::array<CollisionMesh, 3>& out, std::string* error, bool trees) {
    out = {};
    if (havokData.empty() && mopp.empty()) return true;
    // (An older layout, one mesh and no tags, is still in the loader; no level of the build has it.)
    if (U32(havokData, 0) != 0x54524900 || (trees && (U32(mopp, 0) != 0x4d4f5030 || mopp.size() < 7)))
        return Fail(error, "the collision data has no tags");
    size_t at = 4, tree = 7;
    for (size_t i = 0; i < out.size(); ++i) {
        CollisionMesh& m = out[i];
        const std::string name = "collision mesh " + std::to_string(i);
        if (!Fits(havokData, at, 8)) return Fail(error, name + " is missing");
        const size_t references = U16(havokData, at), vertices = U16(havokData, at + 2), triangles = U32(havokData, at + 4);
        at += 8;
        const uint64_t size = uint64_t(references) * 4 + uint64_t(vertices) * 12 + uint64_t(triangles) * 8;
        if (!Fits(havokData, at, size)) return Fail(error, name + " does not fit");
        for (size_t k = 0; k < references; ++k) m.references.push_back(U32(havokData, at + 4 * k));
        at += 4 * references;
        if (!ReadVertices(havokData.subspan(at, 12 * vertices), m.vertices)) return Fail(error, name + " has a vertex without a place");
        at += 12 * vertices;
        if (!ReadTriangles(havokData.subspan(at, 8 * triangles), vertices, m.triangles)) return Fail(error, name + ": a triangle lacks a vertex");
        at += 8 * triangles;
        for (const CollisionTriangle& t : m.triangles)
            if (size_t(t.reference()) >= references) return Fail(error, name + ": a triangle belongs to no object");
        if (!trees) continue;
        if (mopp[4 + i] && !ReadMopp(mopp, tree, m.mopp)) return Fail(error, name + ": its tree is damaged");
        if (!m.mopp.code.empty() != !m.triangles.empty()) return Fail(error, name + ": the tree and the triangles do not belong together");
    }
    if (at != havokData.size() || (trees && tree != mopp.size())) return Fail(error, "bytes left over behind the collision meshes");
    return true;
}

bool LevelCollision::read(const WldPak& pak, std::string* error) {
    *this = {};
    const auto* mopp = pak.findFile("level.mopp");
    if (!ReadCollisionWorld(pak.havokData(), mopp ? mopp->data : Bytes{}, world, error, pak.trees())) return false;
    const auto* trees = pak.findFile("havok_temp");
    for (uint32_t i = 0; i < pak.count(HK_PR_DESCRIPTOR); ++i) {
        const std::string name = "shape " + std::to_string(i);
        HavokShape s;
        if (!ReadRecord(pak.record(HK_PR_DESCRIPTOR, i), s.record)) return Fail(error, name + " is damaged");
        const auto& r = s.record;
        if (r._etype > HavokShape::kConcave || r._etype == HavokShape::kPlane) return Fail(error, name + " has the unknown type " + std::to_string(r._etype));
        if (r._etype >= HavokShape::kHull) {
            const Bytes vertices = pak.at(r._pVertices.offset, uint64_t(uint32_t(r._nVertices)) * 12);
            if (r._nVertices <= 0 || vertices.empty() || !ReadVertices(vertices, s.vertices)) return Fail(error, name + ": its vertices are damaged");
        }
        if (r._etype == HavokShape::kHull) {
            const Bytes planes = pak.at(r._pPlaneEquations.offset, uint64_t(uint32_t(r._nPlanes)) * 16);
            if (r._nPlanes <= 0 || planes.empty()) return Fail(error, name + ": its planes are damaged");
            s.planes.resize(size_t(r._nPlanes));
            std::memcpy(s.planes.data(), planes.data(), planes.size());
        } else if (r._etype == HavokShape::kConcave) {
            const Bytes triangles = pak.at(r._pIndices.offset, uint64_t(uint32_t(r._nPolygons)) * 8);
            if (r._nPolygons <= 0 || triangles.empty() || !ReadTriangles(triangles, s.vertices.size(), s.triangles))
                return Fail(error, name + ": its triangles are damaged");
            static constexpr char kTag[] = "mopparchive";
            const Bytes archive = trees && r._moppSize > 0 ? Sub(trees->data, r._pMOPP.offset, size_t(r._moppSize)) : Bytes{};
            size_t at = sizeof kTag;
            if (pak.trees() && (archive.size() < sizeof kTag || std::memcmp(archive.data(), kTag, sizeof kTag) || !ReadMopp(archive, at, s.mopp) || at != archive.size()))
                return Fail(error, name + ": its tree is damaged");
        }
        shapes.push_back(std::move(s));
    }
    for (uint32_t i = 0; i < pak.count(HK_RB_DESCRIPTOR); ++i) {
        HavokBody b;
        if (!ReadRecord(pak.record(HK_RB_DESCRIPTOR, i), b.record)) return Fail(error, "body " + std::to_string(i) + " is damaged");
        const Bytes names = pak.at(b.record._pPrmitiveCRC.offset, uint64_t(b.record._nPrims) * 4);
        if (names.size() != size_t(b.record._nPrims) * 4) return Fail(error, "the shapes of body " + std::to_string(i) + " do not fit");
        for (uint32_t k = 0; k < b.record._nPrims; ++k) b.shapes.push_back(U32(names, 4 * size_t(k)));
        bodies.push_back(std::move(b));
    }
    for (uint32_t i = 0; i < pak.count(HK_CS_DESCRIPTOR); ++i) {
        ZeroHavokCSDescriptor c;
        if (!ReadRecord(pak.record(HK_CS_DESCRIPTOR, i), c) || c._etype > 5) return Fail(error, "constraint " + std::to_string(i) + " is damaged");
        constraints.push_back(c);
    }
    return true;
}
}  // namespace fswth::import
