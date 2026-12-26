#pragma once

#include "scene/mesh_data.h"

#include <span>

namespace fsw::scene {
class Scene;
struct Mesh;

// Immutable inputs to a resident upload. Mesh and descriptor numbers are
// the importer's, so clones can share a layout without sharing a transform
// or consuming each other's lights. No node, view or GPU handles here.
class RigidLayout {
public:
    struct Piece {
        std::shared_ptr<const MeshGeometry> geometry;
        std::shared_ptr<const MeshColours> colours;
        uint32_t firstIndex;  // within this group, in original run order
    };
    struct Group {
        MeshGeometry::Bounds bounds;
        uint32_t firstPrim, firstPiece, count;
        int material;
        render::CullMode cull;
        uint8_t bucket;
    };

    // Call on the import thread before a submission starts.
    void prepare(const Scene& scene, unsigned transformLimit);
    std::span<const Group> groups(size_t mesh) const;
    std::span<const Piece> pieces(const Group& group) const {
        return std::span(m_pieces).subspan(group.firstPiece, group.count);
    }

    // Supply to MeshStore::createRigidBatch. Keep this layout alive
    // until the upload has released its borrowed spans.
    std::vector<render::RigidMeshPart> parts(const Group& group) const;
    // Check after a clone or a scripted edit. The caller still checks
    // live pass state, visibility, tint and lighting for each piece.
    bool matches(const Scene& scene, const Mesh& mesh, const Group& group) const;

private:
    std::vector<uint32_t> m_offsets;
    std::vector<Group> m_groups;
    std::vector<Piece> m_pieces;
};
}  // namespace fsw::scene
