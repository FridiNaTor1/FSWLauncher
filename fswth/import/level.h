#pragma once
// The materials and the object hierarchy of a level pak in plain form: what ConstructObjects 0x699f60 turns into
// XBMaterials, ZeroObjects, CGameObjects, CLODObjects, CVoxelObjects and CWindows.
#include <array>
#include <string>
#include <vector>

#include "import/records.h"
#include "import/wld.h"

namespace fswth::import {
struct MaterialDesc {
    uint32_t nameCrc = 0;
    // AttribData
    uint8_t flags = 0;        // MaterialFlags: bits 0..1 lighting (0 none, 1 real time, 2 vertex colour, 3 lightmap)
    uint8_t type = 0;         // MaterialTypes
    uint8_t data = 0;         // MaterialData
    uint8_t arg = 0;
    uint32_t attribFlags = 0; // AttribFlag
    uint32_t diffuse = 0xffffffff;  // ZeroColor, 0xAARRGGBB
    std::array<int, 8> textures{};  // SURFACE index, -1: none. The lightmap is the last one.
    int textureCount = 0;
    int normalMap() const;    // its place in `textures`, -1: none (after the base, detail and gloss, before the lightmap)
    bool isWater() const { return type == 0x20; }  // (its normal map is its waves)
    bool scrolling = false;   // SCROLLING_MATERIAL: XBScrollingMaterial's three words
    uint32_t scrollFlags = 0, scrollDiffuseDetail = 0, scrollSpecBump = 0;
    bool operator==(const MaterialDesc&) const = default;
};
// MATERIAL, then SCROLLING_MATERIAL records: the index Mesh::Primitive::material uses.
bool ReadMaterials(const WldPak& pak, std::vector<MaterialDesc>& out, std::string* error = nullptr);

struct Object {
    enum Flags : uint32_t {
        kHidden = 2,
        kExtents = 0x40,            // ZeroObject::FLAG_PALETTE_EXTENTS
        kLevelTile = 0x200,         // a scene object of its own
        kStaticProp = 0x400,
        kDynamicOccluder = 0x2000,
        kRubble = 0x4000,           // cubby rubble locator
        kSkyDome = 0x40000,
        kWaterReflection = 0x80000,
        kOwn = 0x80000000,          // this copy's own part of a common model (canonical.h)
    };
    TObjType type = ZERO_OBJECT;
    uint32_t offset = 0;      // of the record: how other records point here
    uint32_t nameCrc = 0;
    int parent = -1, child = -1, sibling = -1;
    Matrix local{};
    Vec4 size{};              // ZeroSphere: half extents, radius
    Vec3 centre{};            // and offset
    int mesh = -1;            // ZERO_MESH, then ZERO_SKIN_MESH, then ZERO_PALETTE_MESH
    uint32_t cullFlags = 0, flags = 0;
    // CGameObject and the classes on it
    int16_t health = 0, maxHealth = 0, originalHealth = 0;
    uint16_t damage = 0;
    uint32_t meshCrc = 0;
    // CLODObject
    uint16_t lodFlags = 0;
    int16_t lodDistance = 0;
    int lodObject = -1;
};
struct ObjectTree {
    std::vector<Object> objects;  // by table (ZERO_OBJECT, CGAME_OBJECT, CLOD_OBJECT, CVOXEL_OBJECT, CWINDOWS)
    struct Named { uint32_t nameCrc; int object; };
    int badMatrices = 0;          // hidden objects without a usable matrix (the identity here)
    std::vector<Named> meshes;    // NAMED_MESH: LoadMesh attaches the object and its siblings
    int find(uint32_t offset) const;  // the object at a record offset, -1
    int findMesh(uint32_t nameCrc) const;
    // Checks that every link stays inside the tables and that no object is reached twice.
    bool read(const WldPak& pak, std::string* error = nullptr);
private:
    std::vector<std::pair<uint32_t, int>> m_byOffset;
};
}  // namespace fswth::import
