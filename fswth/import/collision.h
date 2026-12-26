#pragma once
// A level's collision for the physics: the static world and the shapes of props, vehicles and ragdolls.
//
// Static world (CHavokManager::SetupMopps, fsw/physics/chavokmanager.cpp): up to three meshes. WldHeader's HavokData
// has "\0IRT", then for each mesh {u16 references, u16 vertices, u32 triangles, CRC[], Vec3[], triangles of 8 bytes}
// (all zero when the level has none); "level.mopp" "0POM", three bytes that say which meshes have a tree, then their
// trees {Vec3 offset, f32 scale, i32 size, code} (hkMoppCode).
// Shapes: HK_RB_DESCRIPTOR (a body: its shapes by CRC), HK_PR_DESCRIPTOR (a shape), HK_CS_DESCRIPTOR (a constraint).
// A concave shape's tree is in the temp file "havok_temp" at _pMOPP: "mopparchive\0", then one tree as above.
#include <array>
#include <string>
#include <vector>

#include "import/records.h"
#include "import/wld.h"

namespace fswth::import {
struct MoppCode {
    Vec3 offset{};
    float scale = 0;
    Bytes code;  // views the pak
};
struct CollisionTriangle {
    uint16_t a, b, c;
    uint16_t info;  // static world: bits 0..11 the reference, 12..15 the surface; shapes: as stored
    int reference() const { return info & 0xfff; }
};
struct CollisionMesh {
    std::vector<uint32_t> references;  // names of the objects the triangles belong to
    std::vector<Vec3> vertices;
    std::vector<CollisionTriangle> triangles;
    MoppCode mopp;  // empty: the original does not use the mesh, or a prepared level, which has no trees
};
struct HavokShape {
    enum Type { kBox, kSphere, kPlane, kHull, kConcave };  // FSWHK_PrimitiveTypes
    ZeroHavokPRDescriptor record;
    std::vector<Vec3> vertices;
    std::vector<Vec4> planes;                  // hull
    std::vector<CollisionTriangle> triangles;  // concave
    MoppCode mopp;
};
struct HavokBody {
    ZeroHavokRBDescriptor record;
    std::vector<uint32_t> shapes;  // CRCs of HavokShape::record._nameCRC
};
struct LevelCollision {
    enum Mesh { kStandard, kGhost, kCamera };
    std::array<CollisionMesh, 3> world;
    std::vector<HavokShape> shapes;
    std::vector<HavokBody> bodies;
    // Types (FSWHK_ConstraintTypes): 0 hinge, 1 point, 2 ragdoll, 3 powered hinge, 4 powered ragdoll, 5 ragdoll ex.
    std::vector<ZeroHavokCSDescriptor> constraints;
    bool read(const WldPak& pak, std::string* error = nullptr);
};
// The two halves on their own. `trees` false: without `mopp`, as in a prepared level.
bool ReadCollisionWorld(Bytes havokData, Bytes mopp, std::array<CollisionMesh, 3>& out, std::string* error = nullptr,
                        bool trees = true);
}  // namespace fswth::import
