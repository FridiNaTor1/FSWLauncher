#include "platform/vk_meshes.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <utility>

namespace fsw::vkgs {
namespace {
namespace vi = vk::internal;
using namespace render;

constexpr uint32_t kVertices = 1 << 17, kIndices = 1 << 19;  // in one buffer, unless a single mesh has more
constexpr VkDeviceSize kStaging = 1 << 20;                   // kept for the small uploads of a mission
constexpr MeshBufferId kLeaving = UINT32_MAX;                // Place::colours until no frame reads them

bool make(VkBuffer* buffer, VkDeviceMemory* memory, VkDeviceSize size, VkBufferUsageFlags usage, bool host) {
    const VkDevice device = vi::context()->device;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    if (vkCreateBuffer(device, &bi, nullptr, buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, *buffer, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                                                                 : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX && !host) ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, 0);
    if (ai.memoryTypeIndex != UINT32_MAX && vkAllocateMemory(device, &ai, nullptr, memory) == VK_SUCCESS) {
        vkBindBufferMemory(device, *buffer, *memory, 0);
        return true;
    }
    vkDestroyBuffer(device, *buffer, nullptr);
    *buffer = VK_NULL_HANDLE;
    return false;
}

// The vertex buffers' last use as a source of their own copies: what was written is read, then written, then drawn
void barrier(VkCommandBuffer cmd, VkAccessFlags to, VkPipelineStageFlags stage) {
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = to;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, stage, 0, 1, &b, 0, nullptr, 0, nullptr);
}
}  // namespace

void DeviceMeshes::free(Chunk& c) {
    const VkDevice device = vi::context()->device;
    if (c.buffer) vkDestroyBuffer(device, c.buffer, nullptr);
    if (c.colours) vkDestroyBuffer(device, c.colours, nullptr);
    if (c.memory) vkFreeMemory(device, c.memory, nullptr);
    if (c.colourMemory) vkFreeMemory(device, c.colourMemory, nullptr);
    c = {};
}

void DeviceMeshes::free(Staging& s) {
    const VkDevice device = vi::context()->device;
    if (s.buffer) vkDestroyBuffer(device, s.buffer, nullptr);
    if (s.memory) vkFreeMemory(device, s.memory, nullptr);
    s = {};
}

void DeviceMeshes::release() {
    for (Chunk& c : m_chunks) free(c);
    for (Slot& s : m_slots) free(s.staging), s = {};
    m_chunks.clear();
    m_meshes.clear();
    m_seen = 0;
}

void DeviceMeshes::bindVertices(VkCommandBuffer cmd, uint32_t chunk) const {
    const VkBuffer buffers[2] = {m_chunks[chunk].buffer, m_chunks[chunk].colours};
    const VkDeviceSize offsets[2] = {0, 0};
    vkCmdBindVertexBuffers(cmd, 0, 2, buffers, offsets);
}

void DeviceMeshes::bindVertices(VkCommandBuffer cmd, const Spot& mesh, VkBuffer vertices, VkDeviceSize offset) const {
    const VkBuffer buffers[2] = {vertices, m_chunks[mesh.chunk].colours};
    const VkDeviceSize offsets[2] = {offset, VkDeviceSize(mesh.firstVertex) * 4};
    vkCmdBindVertexBuffers(cmd, 0, 2, buffers, offsets);
}

void DeviceMeshes::bindIndices(VkCommandBuffer cmd, uint32_t chunk) const {
    vkCmdBindIndexBuffer(cmd, m_chunks[chunk].buffer, 0, m_chunks[chunk].stride == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
}

bool DeviceMeshes::take(uint32_t stride, bool index, uint32_t count, Range& out) {
    Chunk* unused = nullptr;
    for (Chunk& c : m_chunks) {
        if (!c.buffer) unused = &c;
        if (!c.buffer || c.stride != stride || c.index != index) continue;
        const uint32_t first = c.space.take(count);
        if (first == RangeAllocator::kNone) continue;
        out = {uint32_t(&c - m_chunks.data()), first, count};
        return true;
    }
    Chunk c;
    c.index = index;
    c.stride = stride;
    const uint32_t size = std::max(count, index ? kIndices : kVertices);
    constexpr VkBufferUsageFlags copied = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (!make(&c.buffer, &c.memory, VkDeviceSize(size) * stride,
              copied | (index ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : VK_BUFFER_USAGE_VERTEX_BUFFER_BIT), false) ||
        (!index && !make(&c.colours, &c.colourMemory, VkDeviceSize(size) * 4, copied | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, false))) {
        free(c);
        return false;
    }
    c.space = RangeAllocator(size);
    if (!unused) unused = &m_chunks.emplace_back();
    *unused = std::move(c);
    out = {uint32_t(unused - m_chunks.data()), unused->space.take(count), count};
    return true;
}

void DeviceMeshes::retire(MeshBufferId id, Slot& slot) {
    if (id >= m_meshes.size()) return;
    Mesh& m = m_meshes[id];
    if (m.use.geometry) m.more.push_back(m.use);
    for (const Use& u : m.more) {
        Place& p = m_meshes[u.geometry].places[u.place];
        p.colours = kLeaving;
        slot.places.push_back({u, p.serial});
    }
    for (const Place& p : m.places) {
        if (p.colours && p.colours != kLeaving) {
            Mesh& c = m_meshes[p.colours];
            std::erase_if(c.more, [&](const Use& u) { return u.geometry == id; });
            if (c.use.geometry == id) {
                c.use = c.more.empty() ? Use{} : c.more.back();
                if (!c.more.empty()) c.more.pop_back();
            }
            if (!c.use.geometry) {
                c.alone = p.at;
                continue;
            }
        }
        slot.ranges.push_back(p.at);
    }
    for (const Range& r : {m.indices, m.alone})
        if (r.count) slot.ranges.push_back(r);
    m = {};
}

void DeviceMeshes::upload(VkCommandBuffer cmd, const DisplayList& list, uint32_t slot, bool pieces) {
    Slot& mine = m_slots[slot];
    for (const Range& r : mine.ranges) m_chunks[r.chunk].space.give(r.first, r.count);
    mine.ranges.clear();
    for (const auto& [use, serial] : mine.places) {
        auto& places = m_meshes[use.geometry].places;
        if (use.place < places.size() && places[use.place].serial == serial) places[use.place].colours = 0;
    }
    mine.places.clear();
    // One empty buffer of a kind is enough between two levels
    for (Chunk& c : m_chunks) {
        if (!c.buffer || !c.space.empty()) continue;
        const bool another = std::any_of(m_chunks.begin(), m_chunks.end(), [&](const Chunk& o) {
            return &o != &c && o.buffer && o.stride == c.stride && o.index == c.index;
        });
        if (another) free(c);
    }
    MeshStore& store = Meshes();
    for (MeshBufferId id : store.takeDestroyed()) retire(id, mine);
    const uint64_t contents = list.contents();
    const bool seen = contents && contents == m_seen;
    m_seen = contents;
    if (seen) return;

    std::vector<Use> todo;  // (geometry, colours)
    const auto want = [&](MeshBufferId geometry, MeshBufferId colours) {
        if (!geometry || !colours || find(geometry, colours)) return;
        if (std::max(geometry, colours) >= m_meshes.size()) m_meshes.resize(size_t(std::max(geometry, colours)) + 1);
        todo.push_back({geometry, colours});
    };
    uint32_t last = 0;
    for (const Draw& d : list.draws()) {
        if (d.kind != DrawKind::Mesh) continue;
        if (!d.mesh.parts) want(d.mesh.geometry, d.mesh.colours);
        else if (std::exchange(last, d.mesh.parts) != d.mesh.parts)  // (the passes of a material)
            for (const MeshPart& p : std::span(list.meshParts()).subspan(d.mesh.parts - 1, d.mesh.objects)) want(p.geometry, p.colours);
    }
    if (todo.empty()) {
        if (mine.staging.size > kStaging) free(mine.staging);
        return;
    }

    struct FromHost { const uint8_t* data; uint32_t step, bytes, count; const uint32_t* wide; VkBuffer to; VkDeviceSize at; };
    struct OnDevice { VkBuffer from, to; VkBufferCopy copy; };
    std::vector<FromHost> host;
    std::vector<OnDevice> device;
    std::vector<MeshBufferId> done;
    VkDeviceSize total = 0;
    const auto add = [&](const FromHost& h) {
        host.push_back(h);
        total += (VkDeviceSize(h.bytes) * h.count + 15) & ~VkDeviceSize(15);
    };
    for (const auto& [geometry, colours] : todo) {
        if (find(geometry, colours)) continue;  // (twice in the list)
        Mesh &m = m_meshes[geometry], &c = m_meshes[colours];
        const MeshBuffer *mb = store.get(geometry), *mc = store.get(colours);
        if (!mb || !mc || (mc->vertices.empty() && !c.use.geometry && !c.alone.count)) continue;
        if (m.places.empty()) {
            if (mb->indices.empty() || mb->vertices.empty() || mb->vertices.size() % mb->stride) continue;
            m.vertices = uint32_t(mb->vertices.size() / mb->stride);
            // Rigid meshes never read the last 12 bytes (bones and weights). The two unused attributes stay within the
            // shorter stride.
            m.rigid = mb->stride == sizeof(MeshVertex);
            for (size_t i = 0; m.rigid && i < mb->vertices.size(); i += mb->stride) {
                uint32_t flags;
                std::memcpy(&flags, mb->vertices.data() + i + offsetof(MeshVertex, flags), 4);
                if (flags & 0x300) m.rigid = false;
            }
            m.stride = m.rigid ? uint32_t(offsetof(MeshVertex, bones)) : mb->stride;
            const auto indices = uint32_t(mb->indices.size());
            const bool narrow = *std::max_element(mb->indices.begin(), mb->indices.end()) <= UINT16_MAX;
            if (!m.indices.count) {
                if (!take(narrow ? 2 : 4, true, indices, m.indices)) continue;
                const Chunk& chunk = m_chunks[m.indices.chunk];
                add({nullptr, 0, chunk.stride, indices, mb->indices.data(), chunk.buffer, VkDeviceSize(m.indices.first) * chunk.stride});
                if (pieces && m.rigid) m.pieces = MeshPieces(*mb);
            }
        }
        auto place = std::find_if(m.places.begin(), m.places.end(), [](const Place& p) { return !p.colours; });
        if (place == m.places.end()) {
            Place p;
            if (!take(m.stride, false, m.vertices, p.at)) continue;
            p.serial = ++m_serial;
            const Chunk& to = m_chunks[p.at.chunk];
            const VkDeviceSize at = VkDeviceSize(p.at.first) * m.stride;
            if (!mb->vertices.empty()) {
                add({mb->vertices.data(), mb->stride, m.stride, m.vertices, nullptr, to.buffer, at});
            } else {
                const Range& home = m.places.front().at;
                device.push_back({m_chunks[home.chunk].buffer, to.buffer,
                                  {VkDeviceSize(home.first) * m.stride, at, VkDeviceSize(m.vertices) * m.stride}});
            }
            place = m.places.insert(m.places.end(), p);
        }
        const VkBuffer to = m_chunks[place->at.chunk].colours;
        const VkDeviceSize at = VkDeviceSize(place->at.first) * 4;
        if (!mc->vertices.empty()) {
            const auto count = uint32_t(std::min<size_t>(mc->vertices.size() / 4, m.vertices));
            add({mc->vertices.data(), 4, 4, count, nullptr, to, at});
            c.minAlpha = 255;
            for (size_t i = 3; i < mc->vertices.size(); i += 4) c.minAlpha = std::min(c.minAlpha, mc->vertices[i]);
        } else {
            const Range& from = c.use.geometry ? m_meshes[c.use.geometry].places[c.use.place].at : c.alone;
            device.push_back({m_chunks[from.chunk].colours, to,
                              {VkDeviceSize(from.first) * 4, at, VkDeviceSize(std::min(from.count, m.vertices)) * 4}});
        }
        if (c.alone.count) mine.ranges.push_back(std::exchange(c.alone, {}));
        place->colours = colours;
        const Use use{geometry, uint32_t(place - m.places.begin())};
        if (!c.use.geometry) c.use = use;
        else c.more.push_back(use);
        done.push_back(geometry), done.push_back(colours);
    }

    if (mine.staging.size < total) {
        free(mine.staging);
        Staging& s = mine.staging;
        const VkDeviceSize size = std::max(total, kStaging);
        void* mapped = nullptr;
        if (!make(&s.buffer, &s.memory, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true) ||
            vkMapMemory(vi::context()->device, s.memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) {
            free(s);
            for (MeshBufferId id : done) retire(id, mine);  // (nothing was copied: another time)
            return;
        }
        s.mapped = static_cast<uint8_t*>(mapped);
        s.size = size;
    }
    std::map<VkBuffer, std::vector<VkBufferCopy>> copies;
    VkDeviceSize off = 0;
    for (const FromHost& h : host) {
        uint8_t* to = mine.staging.mapped + off;
        const VkDeviceSize size = VkDeviceSize(h.bytes) * h.count;
        if (h.wide && h.bytes == 2) {
            auto* out = reinterpret_cast<uint16_t*>(to);
            for (uint32_t i = 0; i < h.count; ++i) out[i] = uint16_t(h.wide[i]);
        } else if (h.wide) std::memcpy(to, h.wide, size_t(size));
        else if (h.step == h.bytes) std::memcpy(to, h.data, size_t(size));
        else for (uint32_t i = 0; i < h.count; ++i) std::memcpy(to + size_t(i) * h.bytes, h.data + size_t(i) * h.step, h.bytes);
        copies[h.to].push_back({off, h.at, size});
        off += (size + 15) & ~VkDeviceSize(15);
    }
    for (const auto& [buffer, regions] : copies)
        vkCmdCopyBuffer(cmd, mine.staging.buffer, buffer, uint32_t(regions.size()), regions.data());
    if (!device.empty()) {
        barrier(cmd, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        for (const auto& [from, to, copy] : device) vkCmdCopyBuffer(cmd, from, to, 1, &copy);
    }
    barrier(cmd, VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT);
    for (MeshBufferId id : done) store.uploaded(id);
}
}  // namespace fsw::vkgs
