#include "game/zero_world.h"

#include <algorithm>
#include <cstring>
#include "assets/trace.h"

namespace fsw::game {

namespace {
// ZeroBaseNode::GetRoot + EnumDepthFirst<CBCollect>: the node, then its children (child, sibling), recursively
std::vector<int> DepthFirst(const scene::Scene& sc, int node) {
    int root = node;
    for (int guard = 0; sc.nodes[size_t(root)].parent >= 0 && guard < 1000000; ++guard) root = sc.nodes[size_t(root)].parent;
    std::vector<int> order, stack{root};
    while (!stack.empty()) {
        const int c = stack.back();
        stack.pop_back();
        order.push_back(c);
        std::vector<int> kids;
        for (int k = sc.nodes[size_t(c)].child; k >= 0 && kids.size() < sc.nodes.size(); k = sc.nodes[size_t(k)].sibling)
            kids.push_back(k);
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
    }
    return order;
}
}  // namespace

void ZeroWorld::Reset() {
    fingers.clear();
    m_scene.ClearNodes(), m_scene.meshes.clear(), m_scene.materials.clear(), m_scene.textures.clear();
    m_scene.lightmap = {};
    m_scene.objects.clear(), m_scene.lightingSets.clear();
    m_names.clear();
}

int ZeroWorld::Template(uint32_t crc) const {
    const auto it = m_names.find(crc);
    FSW_ASSET_TRACE("template", crc, it == m_names.end() ? ~0u : uint32_t(it->second));
    return it == m_names.end() ? -1 : it->second;
}

int ZeroWorld::NewObject(uint32_t nameCrc) {
    scene::Node n;
    n.nameCrc = nameCrc;
    m_scene.nodes.push_back(n);
    return int(m_scene.nodes.size()) - 1;
}

void ZeroWorld::Attach(int node, int parent) {
    if (parent < 0) return;
    auto& nodes = m_scene.nodes;
    nodes[size_t(node)].parent = parent;
    int c = nodes[size_t(parent)].child;
    if (c < 0) {
        nodes[size_t(parent)].child = node;
    } else {
        while (nodes[size_t(c)].sibling >= 0) c = nodes[size_t(c)].sibling;
        nodes[size_t(c)].sibling = node;
    }
    m_scene.SetLocal(node, nodes[size_t(node)].local);  // the world matrix follows the new parent
}

void ZeroWorld::Detach(int node) {
    auto& nodes = m_scene.nodes;
    const int p = nodes[size_t(node)].parent;
    if (p < 0) return;
    if (nodes[size_t(p)].child == node) {
        nodes[size_t(p)].child = nodes[size_t(node)].sibling;
    } else {
        for (int c = nodes[size_t(p)].child; c >= 0; c = nodes[size_t(c)].sibling)
            if (nodes[size_t(c)].sibling == node) {
                nodes[size_t(c)].sibling = nodes[size_t(node)].sibling;
                break;
            }
    }
    nodes[size_t(node)].parent = -1;
    nodes[size_t(node)].sibling = -1;
    m_scene.SetLocal(node, nodes[size_t(node)].local);
}

int ZeroWorld::Clone(int node) {
    scene::Node n;
    {
        const scene::Node& s = m_scene.nodes[size_t(node)];
        n.local = s.local;
        n.nameCrc = s.nameCrc;
        n.mesh = s.mesh;  // ZeroMesh::CreateClone shares; a ZeroSkinMesh clone keeps the bind matrices (per node here)
        n.flags = 0x10 | (s.flags & 6);
        std::memcpy(n.dims, s.dims, sizeof n.dims);
        n.radius = s.radius;
        n.objectTable = s.objectTable;  // (the class: CGameObject's copy keeps +0x90 / +0x92)
        n.health = s.health;
        n.maxHealth = s.maxHealth;
    }
    m_scene.nodes.push_back(n);
    const int id = int(m_scene.nodes.size()) - 1;
    std::vector<int> kids;
    for (int k = m_scene.nodes[size_t(node)].child; k >= 0; k = m_scene.nodes[size_t(k)].sibling) kids.push_back(k);
    for (int k : kids) Attach(Clone(k), id);
    return id;
}

void ZeroWorld::PostProcess(int node, int templ) {
    scene::Node& n = m_scene.nodes[size_t(node)];
    if (n.mesh >= 0 && size_t(n.mesh) < m_scene.meshes.size() && m_scene.meshes[size_t(n.mesh)].skin) {
        if (templ < 0 || m_scene.nodes[size_t(templ)].bones.empty()) {
            m_scene.BindSkin(node);  // ZeroSkinMesh::PostProcess(obj, null): the stored depth-first indices
        } else {
            // with a template: each template bone's depth-first index under the template's root, taken under ours
            const std::vector<int> theirs = DepthFirst(m_scene, templ), ours = DepthFirst(m_scene, node);
            std::vector<int> bones;
            for (int b : m_scene.nodes[size_t(templ)].bones) {
                const auto it = std::find(theirs.begin(), theirs.end(), b);
                const size_t i = size_t(it - theirs.begin());
                bones.push_back(it != theirs.end() && i < ours.size() ? ours[i] : -1);
            }
            m_scene.nodes[size_t(node)].bones = std::move(bones);
        }
    }
    int c = m_scene.nodes[size_t(node)].child;
    int t = templ >= 0 ? m_scene.nodes[size_t(templ)].child : -1;
    for (; c >= 0; c = m_scene.nodes[size_t(c)].sibling) {
        PostProcess(c, t);
        t = t >= 0 ? m_scene.nodes[size_t(t)].sibling : -1;
    }
}

int ZeroWorld::LoadMesh(int object, uint32_t crc, bool clone) {
    const int templ = Template(crc);
    if (templ < 0) return -1;
    if (object < 0) object = NewObject();
    auto& nodes = m_scene.nodes;
    if (nodes[size_t(templ)].parent < 0 && clone) {
        const int holder = NewObject();
        // the template and its siblings move under the holder (Attach + the siblings' parent)
        Attach(templ, holder);
        for (int s = nodes[size_t(templ)].sibling; s >= 0; s = nodes[size_t(s)].sibling) nodes[size_t(s)].parent = holder;
    }
    if (nodes[size_t(templ)].parent < 0) {
        Attach(templ, object);
        for (int s = nodes[size_t(templ)].sibling; s >= 0; s = nodes[size_t(s)].sibling) {
            nodes[size_t(s)].parent = object;
            m_scene.SetLocal(s, nodes[size_t(s)].local);
        }
    } else {
        const int firstNew = nodes[size_t(object)].child;  // (the original pairs from the object's first child)
        for (int s = templ; s >= 0; s = nodes[size_t(s)].sibling) Attach(Clone(s), object);
        int c = firstNew >= 0 ? firstNew : nodes[size_t(object)].child;
        for (int s = templ; s >= 0 && c >= 0; s = nodes[size_t(s)].sibling, c = nodes[size_t(c)].sibling)
            PostProcess(c, s);
    }
    std::memcpy(nodes[size_t(object)].dims, nodes[size_t(templ)].dims, sizeof nodes[size_t(object)].dims);
    nodes[size_t(object)].radius = nodes[size_t(templ)].radius;
    m_scene.SetLocal(object, nodes[size_t(object)].local);
    return object;
}

}  // namespace fsw::game
