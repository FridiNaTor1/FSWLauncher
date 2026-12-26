#include "import/level.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
constexpr TObjType kObjectTables[] = {ZERO_OBJECT, CGAME_OBJECT, CLOD_OBJECT, CVOXEL_OBJECT, CWINDOWS};
constexpr TObjType kMeshTables[] = {ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH};
}  // namespace

bool ReadMaterials(const WldPak& pak, std::vector<MaterialDesc>& out, std::string* error) {
    out.clear();
    for (TObjType type : {MATERIAL, SCROLLING_MATERIAL})
        for (uint32_t i = 0; i < pak.count(type); ++i) {
            const Bytes r = pak.record(type, i);
            auto& m = out.emplace_back();
            m.nameCrc = U32(r, 0xc);
            m.diffuse = U32(r, 0x90);
            m.flags = r[0x98], m.type = r[0x99], m.data = r[0x9a], m.arg = r[0x9b];
            m.attribFlags = U32(r, 0x9c);
            m.textureCount = I32(r, 0xa4);
            if (m.textureCount < 0 || m.textureCount > 8) return Fail(error, "a material with an impossible number of textures");
            m.textures.fill(-1);
            for (int k = 0; k < m.textureCount; ++k) {
                const uint32_t at = U32(r, 0x50 + 4 * size_t(k));
                m.textures[size_t(k)] = pak.indexOf(SURFACE, at);
                if (at && m.textures[size_t(k)] < 0) return Fail(error, "a material with a texture that is no surface");
            }
            if (type == SCROLLING_MATERIAL) {
                m.scrolling = true;
                m.scrollFlags = U32(r, 0x11c), m.scrollDiffuseDetail = U32(r, 0x120), m.scrollSpecBump = U32(r, 0x124);
            }
        }
    return true;
}

int MaterialDesc::normalMap() const {
    const bool lightmap = (flags & 3) == 3, environment = type == 0x11 || attribFlags & 0x10000;
    return attribFlags & 0x80 ? textureCount - 1 - lightmap - environment : -1;
}

int ObjectTree::find(uint32_t offset) const {
    const auto it = std::lower_bound(m_byOffset.begin(), m_byOffset.end(), std::pair<uint32_t, int>(offset, 0));
    return it != m_byOffset.end() && it->first == offset ? it->second : -1;
}
int ObjectTree::findMesh(uint32_t nameCrc) const {
    for (const auto& m : meshes)
        if (m.nameCrc == nameCrc) return m.object;
    return -1;
}

bool ObjectTree::read(const WldPak& pak, std::string* error) {
    objects.clear();
    meshes.clear();
    badMatrices = 0;
    m_byOffset.clear();
    for (TObjType type : kObjectTables)
        for (uint32_t i = 0; i < pak.count(type); ++i) m_byOffset.emplace_back(pak.table(type) + i * pak.stride(type), int(m_byOffset.size()));
    std::sort(m_byOffset.begin(), m_byOffset.end());
    for (size_t i = 1; i < m_byOffset.size(); ++i)
        if (m_byOffset[i].first == m_byOffset[i - 1].first) return Fail(error, "object tables that overlap");
    bool good = true;
    auto link = [&](uint32_t at) {
        const int object = at ? find(at) : -1;
        good &= !at || object >= 0;
        return object;
    };
    for (TObjType type : kObjectTables)
        for (uint32_t i = 0; i < pak.count(type); ++i) {
            const Bytes r = pak.record(type, i);
            auto& o = objects.emplace_back();
            o.type = type;
            o.offset = pak.table(type) + i * pak.stride(type);
            o.nameCrc = U32(r, 0xc);
            o.parent = link(U32(r, 0x10)), o.child = link(U32(r, 0x14)), o.sibling = link(U32(r, 0x18));
            std::memcpy(&o.local, r.data() + 0x20, sizeof o.local);
            std::memcpy(&o.size, r.data() + 0x60, sizeof o.size);
            std::memcpy(&o.centre, r.data() + 0x70, sizeof o.centre);
            o.flags = U32(r, 0xc8);
            // SR_suburbanridealong has one hidden level root whose matrix was never filled in.
            bool number = true;
            for (const auto& row : o.local.m)
                for (float v : row) number &= std::isfinite(v);
            if (!number) {
                good &= (o.flags & Object::kHidden) != 0;
                o.local = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
                ++badMatrices;
            }
            if (const uint32_t mesh = U32(r, 0xc0)) {
                int base = 0;
                for (TObjType t : kMeshTables) {
                    if (const int index = pak.indexOf(t, mesh); index >= 0) o.mesh = base + index;
                    base += int(pak.count(t));
                }
                good &= o.mesh >= 0;
            }
            o.cullFlags = U32(r, 0xc4);
            if (type != ZERO_OBJECT) {
                o.health = I16(r, 0xe0), o.maxHealth = I16(r, 0xe2), o.originalHealth = I16(r, 0xe4);
                o.damage = U16(r, 0xe6);
                o.meshCrc = U32(r, 0xe8);
            }
            if (type == CLOD_OBJECT) {
                o.lodFlags = U16(r, 0xf0);
                o.lodDistance = I16(r, 0xf2);
                o.lodObject = link(U32(r, 0xf4));
            }
        }
    if (!good) return Fail(error, "an object with a link to no object or mesh, or a matrix that is no number");
    // Walk every root's children and siblings: each object once, with the parent it names.
    std::vector<uint8_t> seen(objects.size());
    for (size_t root = 0; root < objects.size(); ++root) {
        if (objects[root].parent >= 0) continue;
        std::vector<int> stack;
        if (seen[root]++) return Fail(error, "an object with two places in the hierarchy");
        if (objects[root].child >= 0) stack.push_back(objects[root].child);
        while (!stack.empty()) {
            const int n = stack.back();
            stack.pop_back();
            const auto& o = objects[size_t(n)];
            if (seen[size_t(n)]++ || o.parent < 0) return Fail(error, "an object with two places in the hierarchy");
            if (o.child >= 0) stack.push_back(o.child);
            if (o.sibling >= 0) stack.push_back(o.sibling);
        }
    }
    if (std::find(seen.begin(), seen.end(), 0) != seen.end()) return Fail(error, "an object below no root");
    for (uint32_t i = 0; i < pak.count(NAMED_MESH); ++i) {
        const Bytes r = pak.record(NAMED_MESH, i);
        const int object = find(U32(r, 4));
        if (object < 0) return Fail(error, "a named mesh that is no object");
        // the siblings of a root are followed too: they must end
        size_t steps = 0;
        for (int n = object; n >= 0; n = objects[size_t(n)].sibling)
            if (++steps > objects.size()) return Fail(error, "a ring of siblings");
        meshes.push_back({U32(r, 0), object});
    }
    return true;
}
}  // namespace fswth::import
