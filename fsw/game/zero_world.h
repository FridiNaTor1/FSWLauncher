#pragma once
// The game's view of the Zero object tree (C:/FSW/LIBRARIES/SOURCE/ZERO, LoadPAK.cpp; SLES_531.14): the loaded
// level's object templates plus every object the game creates from them, kept as engine/scene nodes.
//
//   FUN_0016bb48 (InitLevel)    the name tree DAT_00715288 (ZeroTree<ZeroObject*, unsigned>): every {CRC,
//                               ZeroObject*} of the pak's table WldHeader+0xec (count +0x164), the templates the game
//                               loads by name (Train1: 90, e.g. "Training1", "US_ch_usdesert_01", "M4GRENADE")
//   LoadMesh 0x16c610           (object, CRC, clone): the template by name; `object` null -> a new ZeroObject. When
//                               the template has no parent yet: with `clone` it is first parked under a new empty
//                               ZeroObject (so it is never used itself); without, the template and its sibling chain
//                               are attached to `object` as they are (ZeroBaseNode::Attach + the siblings' parent).
//                               Otherwise every object of the chain is cloned (CreateClone), attached to `object`,
//                               and PostProcess(clone, template) runs pairwise over the new children (ZeroSkinMesh::
//                               PostProcess binds the clone's bones). Then the object takes the template's bounding
//                               dimensions (+0x60..+0x6c), SetCullFlags(ZERO_RENDERFLAG_CLIP), UpdateWorldMatrix.
//   ZeroBaseNode::Attach 0x427208  parent = p; appended at the end of p's child list
//   ZeroObject(const ZeroObject&) 0x428308 (CreateClone 0x4df578)  name, local matrix, bounding values, flags
//                               (+0x1c) = 0x10 | the source's bits 1 and 2, the mesh's CreateClone (a ZeroSkinMesh
//                               gets its own skin matrices; the bind matrices stay shared), the children cloned
//                               recursively (ZeroBaseNode(const ZeroBaseNode&) 0x427000) in order
//   ZeroBaseNode::PostProcess 0x4270c0 / ZeroObject::PostProcess 0x429ec0  mesh PostProcess, then the children
//                               pairwise with the template's
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "scene/scene.h"
#include "game/finger_skin.h"

namespace fsw::game {

class ZeroWorld {
public:
    // Empties the scene and the name tree. The level loader (fsw/main/mission_load.cpp) then fills Scene() with the
    // level's template nodes (nothing added as a scene object) and the name tree with AddTemplateName.
    void Reset();
    FingerSkins fingers;

    scene::Scene& Scene() { return m_scene; }
    const scene::Scene& Scene() const { return m_scene; }

    // The template a name tree entry gives (node index), -1 if none
    int Template(uint32_t crc) const;
    int TemplateCount() const { return int(m_names.size()); }
    // A name tree entry (FUN_0016bb48's ZeroTree::Insert: the first of equal keys stays)
    void AddTemplateName(uint32_t crc, int node) { m_names.emplace(crc, node); }

    // A new empty ZeroObject (identity, no mesh, not attached)
    int NewObject(uint32_t nameCrc = 0);
    void Attach(int node, int parent);
    void Detach(int node);
    int Clone(int node);
    void PostProcess(int node, int templ);
    // LoadMesh 0x16c610; `object` -1 creates one. Returns the object, -1 when the name is not in the tree.
    int LoadMesh(int object, uint32_t crc, bool clone);
    // ZeroBaseNode::Find 0x4273b0 (post order from the deepest first child), -1 if none
    int Find(int node, uint32_t crc) const { return m_scene.FindNode(node, crc); }
    void SetLocal(int node, const scene::Mat4& m) { m_scene.SetLocal(node, m); }
    const scene::Mat4& World(int node) { return m_scene.World(node); }
    scene::Node& NodeAt(int node) { return m_scene.nodes[size_t(node)]; }

private:
    scene::Scene m_scene;
    std::unordered_map<uint32_t, int> m_names;
};

}  // namespace fsw::game
