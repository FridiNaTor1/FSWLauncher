#pragma once
// PS2 importer: a level pak's 3D scene for the renderer (engine/scene/scene.h): what LoadLevel / the pak fix-up leave
// in memory as the Zero object tree, meshes, materials and surfaces, read from the pak's main block and turned into
// the engine's own forms once at load (meshes: engine/import/ps2/mesh_records.h; textures: decoded images in the
// render texture store with their sampling). Nothing of the PS2 layouts reaches the scene.
//
//   ZeroObject (0x80, table WldHeader+0xac, count +0x124; two derived kinds follow it: 0xa0 at +0xb0 / +0x128 and 0xc0
//     at +0xb4 / +0x12c, with the same leading fields): +0x04 name CRC, +0x0c parent, +0x10 child, +0x14 sibling
//     (main-block offsets), +0x18 ZeroMesh, +0x1c flags, +0x20 local matrix, +0x60 / +0x64 / +0x68 half extents,
//     +0x6c bounding radius
//   ZeroMesh: +0x0c material list, +0x10 u16 primitive count, +0x14 ZeroRenderDescriptor list, +0x1c flags
//   ZeroRenderDescriptor: +0x0c flags, +0x14 bits 17..30 lighting set, +0x1c XBRenderCookie
//   XBRenderCookie (0x30): +0x0c (0 for the VU1 packets), +0x10 vertex buffer count n, +0x24.. the vertex buffers;
//     the last is the mesh packet, with n = 2 the first is the per-instance colour stream ("STRM")
//   XBVertexBuffer (0x2c): +0x0c chain flag, +0x1c the record's offset in the texture block
//   XBMaterial (0xbc): see engine/scene/material.h; +0x28 surface count, +0x44.. XBSurface pointers (0xc0 each,
//     table WldHeader+0xa4)
//   lightmap/<level>.LM (Main 0x16e380 formats the name; ZeroSurface loads it, 0x1c bytes before the file in the
//     buffer): CLUT at file offset 0xe4 (256 x 32 bit), 512 x 512 T8H indices at 0x4e4, not pre-swizzled
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "main/pakview.h"
#include "scene/anim.h"
#include "scene/scene.h"

namespace fsw {

struct ScenePakResult {
    bool ok = false;
    std::string error;
    std::vector<uint32_t> nodeOffset;  // main-block offset of each node (index = Scene node)
    int roots = 0;
    uint32_t meshTable = 0, meshCount = 0;  // the ZeroMesh table (WldHeader+0x94, count +0x10c, 0x20 each)
    uint32_t skinTable = 0, skinCount = 0;  // the ZeroSkinMesh table (+0x98, count +0x110, 0x30 each): Scene meshes
                                            // meshCount .. meshCount + skinCount - 1
    int shadowVolumes = 0;                  // distinct shadow volume records decoded (PDMA type 2)
    int shadowCountMismatches = 0;          // their packets whose triangle count differs from what the commands emit
    // every ZeroRenderDescriptor of the ZeroMesh table: main-block offset -> (Scene mesh, primitive) (the static light
    // tree's segments point at them)
    std::unordered_map<uint32_t, std::pair<int, int>> descriptors;
};

// LoadLevel's name list (header +0x17c count, +0x180 offset): CalcStrCRC of each name, so InvertCRC knows them
void RecordPakNames(const PakView& pak);

// Builds `scene` (nodes, meshes, materials, surface textures) from `pak`. Texture creation goes to the render
// texture store; `withTextures` false skips it (tests). Every root object (no parent) is added with AddObject.
// The pak's names are recorded first (RecordPakNames: LoadLevel does it before InitLevel constructs the templates).
ScenePakResult BuildScene(const PakView& pak, scene::Scene* scene, bool withTextures, bool addRoots = true);

// The Scene mesh index of the ZeroMesh at main-block offset `off`, or -1
int SceneMeshAt(const ScenePakResult& r, uint32_t off);

// The Scene mesh index of the ZeroSkinMesh whose bind matrices (+0x28) are at main-block offset `bindOffset`: a
// runtime clone (ZeroSkinMesh's copy constructor) shares them with its template. -1 if none.
int SceneSkinAt(const ScenePakResult& r, uint32_t bindOffset, const scene::Scene& sc, const PakView& pak);

// The node index of a ZeroObject at main-block offset `off`, or -1
int SceneNodeAt(const ScenePakResult& r, uint32_t off);

// XBVideo::UseSurface for a surface no pak material references (the sky's textures): its texture in the scene's table
// (made once; true when it is there)
bool MakeSurfaceTexture(const PakView& pak, int surface, scene::Scene* scene, std::string* error);

// SkyDome::Build 0x3104b8's change to a surface's texture (XBSurface -> TEXTURE +0x48, the CLUT in memory): every
// CLUT entry's alpha becomes 0xff, which every material drawing the surface then sees; `brightness` gets the largest
// ((R + G + B) / 255) / 3 of the entries (g_Brightness). T8 has 256 entries, T4 16; the original never leaves its loop
// for other types (no CLUT): false. The surface's scene texture is decoded again with the changed CLUT.
bool MakeSurfaceClutOpaque(const PakView& pak, int surface, scene::Scene* scene, float* brightness, std::string* error);

// Loads lightmap/<name>.LM (CLUT + T8H) into scene->lightmap. `file`: its bytes.
bool LoadSceneLightmap(std::span<const uint8_t> file, scene::Scene* scene, std::string* error);

// The level's AnimationSets (header+0xdc, 0x18 each, count +0x154; scene/anim.h has the layout) as FUN_0016b538
// prepares them: rotation keys in the main block, or in the texture block for a negative track scale
// (CAnimation::PostPostLoad(0, texture block)). False (and *error) when a table does not fit.
bool LoadAnimationSets(const PakView& pak, std::vector<scene::AnimationSet>* sets, std::string* error);

}  // namespace fsw
