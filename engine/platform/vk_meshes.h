#pragma once
// The MeshStore's buffers on the device. They lie together in a few large ones, so the objects of one state are drawn one
// after the other without a change of buffers, each by its own range and uniform row (DisplayList::meshParts), and an object
// that comes into the picture or changes its level of detail costs no more than the upload of its own vertices.
#include <cstdint>
#include <span>
#include <vector>

#include "platform/vk_internal.h"
#include "render/display_list.h"
#include "render/mesh_cull.h"
#include "render/range_allocator.h"

namespace fsw::vkgs {
class DeviceMeshes {
public:
    struct Range { uint32_t chunk = 0, first = 0, count = 0; };
    // A mesh beside a colour stream
    struct Spot {
        const std::vector<render::MeshPiece>* pieces = nullptr;  // empty unless asked for in upload()
        Range indices;
        uint32_t chunk = 0;  // of the vertices and colours
        int32_t firstVertex = 0;
        bool rigid = false;  // no bones: a vertex ends before them
        uint8_t minAlpha = 0;  // the colours' lowest
        explicit operator bool() const { return pieces; }
    };

    // Copies there what the list draws and the device does not have yet. `slot`: the frame slot being recorded; the last
    // frame of it and every earlier one have finished. `pieces`: with what VisibleSpans needs.
    void upload(VkCommandBuffer cmd, const render::DisplayList& list, uint32_t slot, bool pieces);
    Spot find(render::MeshBufferId geometry, render::MeshBufferId colours) const {
        if (geometry >= m_meshes.size() || colours >= m_meshes.size() || !geometry) return {};
        const Mesh &m = m_meshes[geometry], &c = m_meshes[colours];
        const Use* use = c.use.geometry == geometry ? &c.use : nullptr;
        for (size_t i = 0; !use && i < c.more.size(); ++i)
            if (c.more[i].geometry == geometry) use = &c.more[i];
        if (!use) return {};
        const Range& at = m.places[use->place].at;
        return {&m.pieces, m.indices, at.chunk, int32_t(at.first), m.rigid, c.minAlpha};
    }
    bool rigid(render::MeshBufferId geometry) const { return geometry < m_meshes.size() && m_meshes[geometry].rigid; }
    void bindVertices(VkCommandBuffer cmd, uint32_t chunk) const;
    // Its colours, and from `offset` on in `vertices` its vertices for one picture (cloth): both count from 0 then
    void bindVertices(VkCommandBuffer cmd, const Spot& mesh, VkBuffer vertices, VkDeviceSize offset) const;
    void bindIndices(VkCommandBuffer cmd, uint32_t chunk) const;
    void release();  // everything; the device is idle

private:
    struct Chunk {
        bool index = false;
        uint32_t stride = 0;
        render::RangeAllocator space;
        VkBuffer buffer = VK_NULL_HANDLE, colours = VK_NULL_HANDLE;  // of the vertices: their colours at the same places
        VkDeviceMemory memory = VK_NULL_HANDLE, colourMemory = VK_NULL_HANDLE;
    };
    // A copy of a mesh's vertices for one colour stream. The first one stays as long as the mesh: later ones are made from it.
    struct Place {
        Range at;
        render::MeshBufferId colours = 0;  // 0: free for another stream
        uint32_t serial = 0;
    };
    struct Use { render::MeshBufferId geometry = 0; uint32_t place = 0; };
    // By MeshBufferId: a mesh, or a colour stream
    struct Mesh {
        bool rigid = false;
        uint8_t minAlpha = 0;
        uint32_t stride = 0, vertices = 0;
        Range indices;
        std::vector<render::MeshPiece> pieces;
        std::vector<Place> places;
        Use use;  // a colour stream belongs to one mesh, as a rule
        std::vector<Use> more;
        Range alone;  // the stream whose mesh has gone (cloth has a new one every tick)
    };
    struct Staging {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        uint8_t* mapped = nullptr;
        VkDeviceSize size = 0;
    };
    // Given back while this slot was recorded: a frame may still read it
    struct Slot {
        std::vector<Range> ranges;
        struct Left { Use use; uint32_t serial; };
        std::vector<Left> places;
        Staging staging;
    };
    std::vector<Chunk> m_chunks;
    std::vector<Mesh> m_meshes;
    Slot m_slots[vk::internal::kMaxFramesInFlight];
    uint32_t m_serial = 0;
    uint64_t m_seen = 0;  // DisplayList::contents() of the last list

    bool take(uint32_t stride, bool index, uint32_t count, Range& out);
    void retire(render::MeshBufferId id, Slot& slot);
    void free(Chunk& c);
    static void free(Staging& s);
};
}  // namespace fsw::vkgs
