#pragma once
// A level pak as the engine's scene: ConstructObjects' result in engine/scene form, for the viewer and the renderer
// package. The scene's nodes [0, objects) are ObjectTree::objects in the same order; its materials are ReadMaterials',
// its meshes ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH in that order, its textures the SURFACE records.
#include <string>
#include <vector>

#include "import/level.h"
#include "import/mesh.h"
#include "import/world.h"
#include "scene/scene.h"

namespace fswth::import {
// The drawable of a descriptor in the engine's mesh form. False for data the engine form cannot hold.
bool BuildPrimitive(const Geometry& geometry, fsw::scene::Primitive& out);

struct LevelScene {
    ObjectTree tree;
    std::vector<MaterialDesc> materials;

    // Fills an empty scene: textures (when asked), materials, meshes, nodes, the pak's sun and ambient light. Nothing
    // is a scene object yet.
    bool build(const WldPak& pak, fsw::scene::Scene& scene, bool withTextures, std::string* error = nullptr);
    // CGameWorld::LoadWLD 0x69f200: the level's own tiles (WRLD) and a copy of its mesh for every prop, animated prop,
    // vehicle and stationary weapon. Soldiers, civilians and everything else that needs the game stay out.
    // Returns the number of scene objects, -1 when the world names no level mesh.
    int place(const World& world, fsw::scene::Scene& scene) const;
    // LoadMesh 0x699520: copies the named mesh (the object and its siblings) below a new node; -1: no such mesh.
    int placeMesh(uint32_t nameCrc, const Matrix& matrix, fsw::scene::Scene& scene) const;
};
}  // namespace fswth::import
