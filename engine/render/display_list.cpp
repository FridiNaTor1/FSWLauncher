#include "platform/frame_profile.h"
#include "render/compact_texture.h"
#include "render/workers.h"
#include "render/mesh_batch.h"
#include "render/mesh_clip.h"
#include "render/pose_blend.h"
#include "render/quad_cutout.h"
#include "render/stereo.h"
#include "scene/shadow_volume.h"

#include <cstring>
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
#include <arm_neon.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <thread>
#include <vector>
#include <tuple>
#include <utility>

namespace fsw::render {

bool DrawState::operator==(const DrawState& o) const {
    return texture == o.texture && secondTexture == o.secondTexture && combine == o.combine &&
           texFunc == o.texFunc && texAlpha == o.texAlpha && sampler == o.sampler &&
           region[0] == o.region[0] && region[1] == o.region[1] && region[2] == o.region[2] && region[3] == o.region[3] &&
           lod == o.lod && fog == o.fog && fogColour[0] == o.fogColour[0] && fogColour[1] == o.fogColour[1] &&
           fogColour[2] == o.fogColour[2] && alphaTest == o.alphaTest && alphaRef == o.alphaRef && alphaFail == o.alphaFail &&
           blend == o.blend && depthTest == o.depthTest && depthWrite == o.depthWrite && colourMask == o.colourMask &&
           gouraud == o.gouraud && cull == o.cull && stencil == o.stencil && scissor == o.scissor && anchor == o.anchor && wide == o.wide &&
           reach == o.reach;
}

// At a level boundary, keep both poses intact but drop unused capacity
// from the previous world's largest frames.
void DisplayList::trim() {
    m_shadowRows.shrink_to_fit();
    m_shadowCorners.shrink_to_fit();
    m_vertices.shrink_to_fit();
    m_indices.shrink_to_fit();
    m_draws.shrink_to_fit();
    m_parts.shrink_to_fit();
    m_poses.shrink_to_fit();
    m_cameras.shrink_to_fit();
    m_particles.shrink_to_fit();
    m_moving.shrink_to_fit();
    m_cloth.shrink_to_fit();
    m_clothVertices.shrink_to_fit();
    m_markers.shrink_to_fit();
    m_carriedVertices.shrink_to_fit();
    m_pointedVertices.shrink_to_fit();
    m_meshUniforms.shrink_to_fit();
    m_tail.shrink_to_fit();
    m_pending.shrink_to_fit();
    m_banks.shrink_to_fit();
    m_bones.shrink_to_fit();
    m_pivots.shrink_to_fit();
    m_volumes.shrink_to_fit();
    m_volumeBones.shrink_to_fit();
    m_volumePivots.shrink_to_fit();
    m_effects.shrink_to_fit();
    m_over = true;
}

void Display::trim() {
    m_building.trim();
    m_shown.trim();
    if (trimRecorder) trimRecorder();
}

void DisplayList::deferWorld(WorldPass pass) {
    m_worldStart = m_draws.size();
    m_world = std::move(pass);
}

void DisplayList::finishWorld() {
    if (!m_world) return;
    auto pass = std::move(m_world);
    m_world = {};
    const size_t tail = m_draws.size();
    // Keep a boundary even if both sides happen to be identical sprites.
    secondStart = tail;
    pass(*this);
    secondStart = size_t(-1);
    std::rotate(m_draws.begin() + m_worldStart, m_draws.begin() + tail, m_draws.end());
    if (cinematicBorders && *cinematicBorders >= m_worldStart) *cinematicBorders += m_draws.size() - tail;
}

void DisplayList::clear() {
    m_world = {};
    cinematicBorders.reset();
    split = false;
    secondStart = overlayStart = size_t(-1);
    hudAspect = 0;
    m_shadowRows.clear();
    m_shadowCorners.clear();
    m_vertices.clear();
    m_indices.clear();
    m_draws.clear();
    m_parts.clear();
    m_boxed.clear();
    m_movingBoxes.clear();
    m_columns.clear();
    m_volumes.clear();
    m_volumeBones.clear();
    m_volumePivots.clear();
    m_volumeRoom = {};
    m_posed.clear();
    level.reset();
    m_poses.clear();
    m_cameras.clear();
    m_particles.clear();
    m_moving.clear();
    m_cloth.clear();
    m_clothVertices.clear();
    m_markers.clear();
    m_carriedVertices.clear();
    m_pointedVertices.clear();
    pointed = {};
    carrying = pointing = false;
    m_vertexCamera = m_markerCamera = 0;
    m_meshUniforms.clear();
    m_tail.clear();
    m_pending.clear();
    m_banks.clear();
    m_bones.clear();
    m_pivots.clear();
    m_effects.clear();
    m_output = FrameOutput::Remap16;
    m_over = false;
    m_stamp = {};
}

Draw& DisplayList::begin(const DrawState& state, Topology topo) {
    // consecutive primitives with the same state go into one draw
    if (!m_draws.empty() && (!m_world || m_draws.size() != m_worldStart) &&
        m_draws.size() != secondStart && m_draws.size() != overlayStart) {
        Draw& last = m_draws.back();
        if (last.kind == DrawKind::Vertices && !last.indexCount && last.topology == topo && last.state == state &&
            last.camera == m_vertexCamera)
            return last;
    }
    Draw d;
    d.state = state;
    d.topology = topo;
    d.camera = m_vertexCamera;
    d.first = uint32_t(m_vertices.size());
    m_draws.push_back(d);
    return m_draws.back();
}

// A bone's joint in the mesh: the translation of its inverse bind matrix, for an orthogonal basis
static scene::Vec3 jointOf(const scene::Mat4& bind) {
    const auto t = bind.Translation();
    return {-Dot(t, bind.Row(0)), -Dot(t, bind.Row(1)), -Dot(t, bind.Row(2))};
}

int32_t DisplayList::addBones(const float (*bones)[16], int boneCount, const float (*bind)[16]) {
    const int32_t base = int32_t(m_bones.size() / 16);
#ifndef __vita__
    if (bind) {
        m_pivots.resize(base + boneCount);
        for (int i = 0; i < boneCount; ++i) {
            const auto at = jointOf(scene::Mat4::FromFloats(bind[i]));
            m_pivots[base + i] = {at.x, at.y, at.z};
        }
    }
#else
    (void)bind;
#endif
    for (int i = 0; i < boneCount; ++i) m_bones.insert(m_bones.end(), bones[i], bones[i] + 16);
    return base;
}

uint32_t DisplayList::recordPose(PoseId id) {
    const auto index = uint32_t(uniformCount());
#ifdef __vita__
    // GXM presents the current simulation pose directly.
    (void)id;
#else
    id.pointed = pointing;
    if (id.scene && m_draws.size() < overlayStart) m_poses.push_back({id, index, viewIndex()});
#endif
    return index;
}

uint32_t DisplayList::paletteSize(uint32_t uniform) const {
    const auto at = std::ranges::lower_bound(m_poses, uniform, {}, &Pose::uniform);
    return at != m_poses.end() && at->uniform == uniform ? uint32_t(at->id.boneCount) : 0;
}

uint32_t DisplayList::addBatchUniforms(const std::shared_ptr<UniformBank>& bank, uint32_t object,
                                       int pass, unsigned base, PoseId id, uint64_t revision) {
    const auto index = recordPose(id);
    if (m_banks.empty() || m_banks.back() != bank) m_banks.push_back(bank);
    m_pending.push_back({index, uint32_t(m_banks.size() - 1), object, pass, base, revision});
    return index;
}

template<class F>
void DisplayList::visitPending(F emit) const {
    size_t index = m_meshUniforms.size();
    auto next = m_tail.begin();
    auto direct = [&] {
        const auto& u = *next++;
        emit(index++, u, u.mode[1], u.lights[2], uint64_t(0));
    };
    for (const auto& item : m_pending) {
        while (index < item.destination) direct();
        emit(index++, (*m_banks[item.bank])[item.object], item.pass, int(item.base), item.revision);
    }
    while (next != m_tail.end()) direct();
}

void DisplayList::MeshBinding::set(const MeshUniforms& u) {
    source = &u;
    // The binding, source row and GPU ring never overlap. Fixed-size
    // copies keep the two selectors inline on ARM even for deferred rows.
    std::memcpy(mode, u.mode, sizeof mode);
    std::memcpy(lights, u.lights, sizeof lights);
}

void DisplayList::MeshBinding::write(MeshUniforms& dst, bool modelClip) const {
    // The ring is uncached. Write the object once, including the final
    // two rows with the selected pass and resident transform offset.
    if (modelClip) {
        WriteClipHead(dst, *source);
        std::memcpy(dst.ambient, source->ambient, offsetof(MeshUniforms, mode) - offsetof(MeshUniforms, ambient));
    } else {
        std::memcpy(&dst, source, offsetof(MeshUniforms, mode));
    }
    std::memcpy(dst.mode, mode, sizeof mode);
    std::memcpy(dst.lights, lights, sizeof lights);
}

DisplayList::MeshBinding DisplayList::meshBinding(size_t index) const {
    MeshBinding binding;
    if (index < m_meshUniforms.size()) {
        binding.set(m_meshUniforms[index]);
        return binding;
    }
    const auto it = std::lower_bound(m_pending.begin(), m_pending.end(), index,
        [](const Pending& row, size_t target) { return row.destination < target; });
    if (it != m_pending.end() && it->destination == index) {
        binding.set((*m_banks[it->bank])[it->object]);
        binding.mode[1] = it->pass;
        binding.lights[2] = int(it->base);
    } else {
        const size_t preceding = it - m_pending.begin();
        binding.set(m_tail[index - m_meshUniforms.size() - preceding]);
    }
    return binding;
}

void DisplayList::writeMeshStream(MeshUniforms* dst, MeshBinding* bindings, uint64_t* revisions,
                                  bool modelClip) const {
    // Only the recorder writes this ring slot. Divide it by final
    // destination, including direct draws between batches. Each lane
    // walks the small list of indices but reads and writes only its
    // own uniform blocks. Keep the bank and tail immutable until join.
    const size_t count = uniformCount();
    auto copy = [&](size_t first, size_t end) {
        const auto prefix = std::min(end, m_meshUniforms.size());
        if (first < prefix) {
            if (modelClip) {
                for (size_t i = first; i < prefix; ++i) {
                    WriteClipHead(dst[i], m_meshUniforms[i]);
                    std::memcpy(dst[i].ambient, m_meshUniforms[i].ambient,
                                sizeof(MeshUniforms) - offsetof(MeshUniforms, ambient));
                }
            } else {
                std::memcpy(dst + first, m_meshUniforms.data() + first, (prefix - first) * sizeof(MeshUniforms));
            }
            if (revisions) std::fill(revisions + first, revisions + prefix, 0);
            for (size_t i = first; i < prefix; ++i) bindings[i].set(m_meshUniforms[i]);
        }
        if (end <= prefix) return;
        visitPending([&](size_t i, const MeshUniforms& u, int pass, int base, uint64_t revision) {
            if (i < first || i >= end) return;
            auto& binding = bindings[i];
            binding.set(u);
            binding.mode[1] = pass;
            binding.lights[2] = base;
            if (revisions && revision && revisions[i] == revision) {
                // The retired slot still holds the lighting, material and
                // texture matrices. Never read back from the GPU mapping.
                if (modelClip) WriteClipHead(dst[i], u);
                else std::memcpy(dst + i, &u, offsetof(MeshUniforms, ambient));
                std::memcpy(dst[i].mode, binding.mode, sizeof binding.mode);
                std::memcpy(dst[i].lights, binding.lights, sizeof binding.lights);
            } else {
                binding.write(dst[i], modelClip);
                if (revisions) revisions[i] = revision;
            }
        });
    };
    if (count < 256 || threadCount() < 3) copy(0, count);
    else parallel(2, [&](unsigned lane) {
        if (lane) copy(count / 2, count);
        else copy(0, count / 2);
    }, true);
}

void DisplayList::gatherUniforms() const {
    m_meshUniforms.reserve(uniformCount());
    visitPending([&](size_t, const MeshUniforms& source, int pass, int base, uint64_t) {
        auto& u = m_meshUniforms.emplace_back(source);
        u.mode[1] = pass;
        u.lights[2] = base;
    });
    m_tail.clear();
    m_pending.clear();
    m_banks.clear();
}

uint32_t DisplayList::addMeshUniforms(const MeshUniforms& u, PoseId id) {
    const auto index = recordPose(id);
    (m_pending.empty() ? m_meshUniforms : m_tail).push_back(u);
    return index;
}

uint16_t DisplayList::useCamera(uint32_t scene, const float (&view)[4][4], const float (&proj)[4][4],
                                uint32_t cuts) {
#ifdef __vita__
    (void)scene, (void)view, (void)proj, (void)cuts;
    return 0;
#else
    const int v = viewIndex();
    for (size_t i = m_cameras.size(); i-- > 0;) {
        const ViewCamera& c = m_cameras[i];
        if (c.scene == scene && c.view == v && c.cuts == cuts && !std::memcmp(c.viewMatrix, view, sizeof c.viewMatrix) &&
            !std::memcmp(c.proj, proj, sizeof c.proj))
            return uint16_t(i + 1);
    }
    if (m_cameras.size() >= 0xffff) return 0;
    ViewCamera& c = m_cameras.emplace_back();
    c.scene = scene;
    c.view = v;
    std::memcpy(c.viewMatrix, view, sizeof c.viewMatrix);
    std::memcpy(c.proj, proj, sizeof c.proj);
    c.cuts = cuts;
    return uint16_t(m_cameras.size());
#endif
}

void DisplayList::flatten(size_t first, uint16_t camera) {
#ifdef __vita__
    (void)first, (void)camera;
#else
    if (!camera || camera > m_cameras.size()) return;
    const auto& c = m_cameras[camera - 1u];
    const auto& p = c.proj;
    scene::Mat4 view;
    std::memcpy(view.m, c.viewMatrix, sizeof view.m);
    for (size_t i = first; i < m_draws.size(); ++i) {
        Draw& d = m_draws[i];
        if (d.kind != DrawKind::Vertices || d.camera != stereo::worldCamera) continue;
        d.camera = camera;
        for (size_t j = d.first; j < size_t(d.first) + d.count; ++j) {
            Vertex& a = m_vertices[j];
            const auto v = TransformPoint({a.x, a.y, a.z}, view);
            a.x = v.x * p[0][0] + v.z * (p[2][0] - 2048 + kFrameWidth / 2.f);
            a.y = v.y * p[1][1] + v.z * (p[2][1] - 2048 + kFrameHeight / 2.f);
            a.z = (v.z * p[2][2] + p[3][2]) / 16777216.f;
            a.w = v.z;
        }
    }
#endif
}

uint32_t newThing() {
    static std::atomic<uint32_t> last{0};
    const uint32_t n = last.fetch_add(1, std::memory_order_relaxed) + 1;
    return n ? n : newThing();
}

void DisplayList::forget(uint32_t scene, int node) {
    for (Pose& p : m_poses)
        if (p.id.scene == scene && p.id.node == node) p.id.stable = false;
    for (SkinnedVolume& v : m_volumes)
        if (v.scene == scene && v.node == node) v.node = -1;
    for (Cloth& c : m_cloth)
        if (c.id.scene == scene && c.id.node == node) c.id.node = -1;
}

void Display::forget(uint32_t scene, int node) {
    m_building.forget(scene, node);
    m_shown.forget(scene, node);
}

void DisplayList::recordParticle(uint32_t first, uint32_t count, uint32_t slot, uint32_t which) {
    if (m_draws.empty() || !m_draws.back().camera || m_draws.back().camera > m_cameras.size()) return;
    if (first > m_vertices.size() || count > m_vertices.size() - first) return;
    m_particles.push_back({first, count, slot, which, m_draws.back().camera});
}

void DisplayList::recordMoving(uint32_t first, uint32_t which, const scene::Vec3& at, uint32_t lines) {
#ifndef __vita__
    if (which && first < m_vertices.size() && !m_draws.empty() && m_draws.back().camera && m_draws.back().camera <= m_cameras.size())
        m_moving.push_back({first, uint32_t(m_vertices.size()) - first, which, m_draws.back().camera, at, lines});
#else
    (void)first, (void)which, (void)at, (void)lines;
#endif
}

void DisplayList::recordCloth(const PoseId& id, MeshBufferId geometry, std::span<const MeshVertex> vertices) {
#ifndef __vita__
    for (const Cloth& c : m_cloth)
        if (c.geometry == geometry) return;  // (for the other view)
    for (const MeshVertex& v : vertices)
        if (v.flags & 0x300) return;  // (its bones move it)
    m_cloth.push_back({id, geometry, uint32_t(m_clothVertices.size()), uint32_t(vertices.size())});
    m_clothVertices.insert(m_clothVertices.end(), vertices.begin(), vertices.end());
#else
    (void)id, (void)geometry, (void)vertices;
#endif
}

bool DisplayList::poseCloth(const Cloth& cloth, const DisplayList* previous, float fraction, std::vector<MeshVertex>& out) const {
    if (!(fraction < 1) || !previous || previous->m_over || cloth.id.node < 0) return false;
    const auto old = std::ranges::find_if(previous->m_cloth, [&](const Cloth& c) {
        return c.id.scene == cloth.id.scene && c.id.node == cloth.id.node && c.id.primitive == cloth.id.primitive;
    });
    if (old == previous->m_cloth.end() || old->count != cloth.count) return false;
    const auto now = m_clothVertices.begin() + cloth.first;
    out.assign(now, now + cloth.count);
    for (uint32_t i = 0; i < cloth.count; ++i)
        for (int k = 0; k < 3; ++k) {
            const float then = previous->m_clothVertices[old->first + i].pos[k];
            out[i].pos[k] = then + (out[i].pos[k] - then) * fraction;
        }
    return true;
}

void DisplayList::recordMarker(uint32_t first, float x, float y, float z, uint64_t key) {
#ifndef __vita__
    if (first < m_vertices.size())
        m_markers.push_back({first, uint32_t(m_vertices.size()) - first, {x, y, z}, viewIndex(), key, m_markerCamera});
#else
    (void)first, (void)x, (void)y, (void)z, (void)key;
#endif
}

void DisplayList::recordFlat(uint32_t first, uint64_t key) {
#ifndef __vita__
    if (first < m_vertices.size())
        m_markers.push_back({first, uint32_t(m_vertices.size()) - first, {}, viewIndex(), key, m_markerCamera, Marker::Flat});
#else
    (void)first, (void)key;
#endif
}

void DisplayList::recordHeading(uint32_t first, uint32_t count, float perRadian, uint64_t key) {
#ifndef __vita__
    if (first < m_vertices.size() && count && count <= m_vertices.size() - first)
        m_markers.push_back({first, count, {perRadian}, viewIndex(), key, m_markerCamera, Marker::Heading});
#else
    (void)first, (void)count, (void)perRadian, (void)key;
#endif
}

bool DisplayList::Marker::place(double (&out)[2], const float (&where)[3], const double (&eye)[4][4], const double (&proj)[4][4]) const {
    out[0] = out[1] = 0;
    if (kind == Point) return blend::Project(out, where, eye, proj);
    if (kind == Heading) out[0] = std::atan2(eye[0][2], eye[2][2]) * where[0];  // (what looks along z in its own space)
    return true;
}

// What the pictures between two ticks share, worked out for the first of them: which draw was which a tick before, and
// each transform's way from there to here.
struct DisplayList::Between {
    uint64_t now = 0, before = 0;  // the two lists' contents()
    struct Row {
        // No pose of the tick before (or a jump: a teleport, a respawn); joints missing; both are known
        enum : uint8_t { New, Broken, Moves } kind = New;
        bool plain = false;    // drawn with its camera's own projection
        uint32_t old = 0;      // the row in the previous list
        uint32_t palette = 0;  // index into `palettes` + 1
        scene::Mat4 from, to;  // in the world, when the camera is known
        blend::Motion way;
    };
    std::vector<Row> rows;  // one per pose
    struct Palette { uint32_t from, to, count; size_t first; };  // floats of the lists' joints, and their ways
    std::vector<Palette> palettes;
    std::vector<blend::Motion> joints;
};

const DisplayList::Between& DisplayList::between(const DisplayList& previous,
                                                 const std::vector<const ViewCamera*>& oldCameras) const {
    thread_local Between b;
    if (contents() && previous.contents() && b.now == contents() && b.before == previous.contents()) return b;
#ifndef __vita__
    const profile::Scope timer(profile::Pairs);
#endif
    b.now = contents(), b.before = previous.contents();
    b.rows.assign(m_poses.size(), {});
    b.palettes.clear();
    b.joints.clear();
    previous.meshUniforms();

    // The previous list's poses by what they are of. A draw whose key comes twice has no history, except the index
    // runs of one batched primitive, which all refer to the same palette.
    auto key = [](const Pose& p, const MeshUniforms& u) {
        return std::tuple{p.id.scene, p.view, p.id.node, p.id.primitive, p.id.geometry, p.id.boneCount, p.id.which,
                          u.mode[0], u.mode[1]};
    };
    using Key = decltype(key(Pose{}, MeshUniforms{}));
    struct Known { Key key; uint32_t row, uses; bool samePalette; };
    thread_local std::vector<Known> known;
    thread_local std::vector<uint32_t> table;  // index into `known` + 1, open addressing
    known.clear();
    known.reserve(previous.m_poses.size());
    const size_t mask = std::bit_ceil(previous.m_poses.size() * 2 + 1) - 1;
    table.assign(mask + 1, 0);
    auto find = [&](const Key& k) -> uint32_t& {
        const auto mix = [](uint64_t h, uint64_t v) { return (h ^ v) * 0x9e3779b97f4a7c15ull; };
        uint64_t h = std::apply([&](auto... v) { uint64_t x = 0; ((x = std::rotl(mix(x, uint64_t(v)), 29)), ...); return x; }, k);
        for (size_t i = h & mask;; i = (i + 1) & mask)
            if (!table[i] || known[table[i] - 1].key == k) return table[i];
    };
    for (const auto& p : previous.m_poses) {
        if (!p.id.stable && !p.id.which) continue;
        const auto& u = previous.m_meshUniforms[p.uniform];
        const Key k = key(p, u);
        uint32_t& at = find(k);
        if (!at) {
            known.push_back({k, p.uniform, 1, true});
            at = uint32_t(known.size());
            continue;
        }
        Known& e = known[at - 1];
        ++e.uses;
        e.samePalette &= previous.m_meshUniforms[e.row].mode[3] == u.mode[3];
        e.row = std::min(e.row, p.uniform);
    }

    // Each camera's way back to the world at both ticks
    struct Eye { bool valid = false; blend::M4 before{}, after{}; };
    thread_local std::vector<Eye> eyes;
    eyes.assign(m_cameras.size(), {});
    for (size_t i = 0; i < m_cameras.size(); ++i) {
        const ViewCamera& c = m_cameras[i];
        const ViewCamera& o = oldCameras[i] ? *oldCameras[i] : c;
        blend::M4 v0, v1;
        blend::LoadAffine(v0, o.viewMatrix), blend::LoadAffine(v1, c.viewMatrix);
        eyes[i].valid = blend::Invert(eyes[i].before, v0) && blend::Invert(eyes[i].after, v1);
    }
    // What goes on as fast as in the tick before doesn't jump: a rotor's blades, each about its own middle.
    struct Stride { Key key; double way[3]; };
    struct Strides { uint64_t end = 0; std::vector<Stride> all; };  // those of more than half a jump, up to the list `end`
    thread_local Strides strides[2];
    Strides &then = strides[strides[1].end == b.before], &now = strides[strides[1].end != b.before];
    if (!b.before || then.end != b.before) then.all.clear();
    now.end = b.now, now.all.clear();
    const auto jumps = [&](const Key& k, const double (&start)[3], const double (&end)[3]) {
        const double way[3] = {end[0] - start[0], end[1] - start[1], end[2] - start[2]}, far = blend::Distance(start, end);
        if (!(far > blend::kJumpDistance / 2)) return false;
        now.all.push_back({k, {way[0], way[1], way[2]}});
        return far > blend::kJumpDistance && std::ranges::none_of(then.all, [&](const Stride& s) {
            return s.key == k && blend::Distance(s.way, way) < far / 2;
        });
    };
    struct Posed { uint32_t from, count, palette; };
    thread_local std::vector<Posed> posed;  // the palette that starts at a joint
    posed.assign(m_bones.size() / 16, {});
    for (size_t i = 0; i < m_poses.size(); ++i) {
        const Pose& p = m_poses[i];
        Between::Row& row = b.rows[i];
        const auto& current = m_meshUniforms[p.uniform];
        const size_t camera = p.id.camera - 1u;
        const Eye* eye = camera < eyes.size() ? &eyes[camera] : nullptr;
        row.plain = eye && !std::memcmp(current.proj, m_cameras[camera].proj, sizeof current.proj);
        if (eye && !eye->valid) continue;
        if (eye) {
            blend::M4 world;
            blend::LoadAffine(world, current.modelView);
            blend::Mul(world, world, eye->after);
            row.to = blend::ToPose(world);
        }
        const uint32_t at = p.id.stable || p.id.which ? find(key(p, current)) : 0;
        if (!at) continue;
        const Known& e = known[at - 1];
        if (e.uses > 1 && (!p.id.boneCount || !e.samePalette)) continue;
        row.old = e.row;
        const auto& old = previous.m_meshUniforms[e.row];
        // Several material passes may share one palette
        const size_t from = size_t(old.mode[3]) * 16, to = size_t(current.mode[3]) * 16;
        const size_t count = size_t(p.id.boneCount) * 16;
        const bool joints = count && from <= previous.m_bones.size() && count <= previous.m_bones.size() - from &&
                            to <= m_bones.size() && count <= m_bones.size() - to;
        if (eye) {
            // a jump (a teleport, a respawn) shows the newest pose at once: skinned meshes by their first bone
            // (world space), the others by their origin
            double start[3], end[3];
            if (count) {
                if (!joints) {
                    row.kind = Between::Row::Broken;
                    continue;
                }
                const auto pivot = to / 16 < m_pivots.size() ? m_pivots[to / 16] : Pivot{};
                const scene::Vec3 joint{pivot.x, pivot.y, pivot.z};
                const auto a = TransformPoint(joint, scene::Mat4::FromFloats(&previous.m_bones[from]));
                const auto z = TransformPoint(joint, scene::Mat4::FromFloats(&m_bones[to]));
                start[0] = a.x, start[1] = a.y, start[2] = a.z;
                end[0] = z.x, end[1] = z.y, end[2] = z.z;
            } else {
                const double p0[3] = {old.modelView[3][0], old.modelView[3][1], old.modelView[3][2]};
                const double p1[3] = {current.modelView[3][0], current.modelView[3][1], current.modelView[3][2]};
                blend::Point(start, p0, eye->before);
                blend::Point(end, p1, eye->after);
            }
            // (skins by the plain rule, as the shadows they throw: poseVolumes)
            if (count ? blend::Distance(start, end) > blend::kJumpDistance : jumps(e.key, start, end)) continue;
            // Recover the world transforms first. In particular a weapon's
            // origin must follow the same camera and time as its owner's hand.
            blend::M4 world;
            blend::LoadAffine(world, old.modelView);
            blend::Mul(world, world, eye->before);
            row.from = blend::ToPose(world);
            // (what stands still differs by the rounding of two camera positions)
            if (!stereo::current || !blend::SamePlace(row.from, row.to)) row.way = blend::Prepare(row.from, row.to);
        }
        row.kind = Between::Row::Moves;
        if (!joints) continue;
        auto& done = posed[to / 16];
        if (!done.palette || done.from != from || done.count < count) {
            b.palettes.push_back({uint32_t(from), uint32_t(to), uint32_t(count), b.joints.size()});
            done = {uint32_t(from), uint32_t(count), 0};
        } else {
            row.palette = done.palette;
            continue;
        }
        row.palette = done.palette = uint32_t(b.palettes.size());
        for (size_t j = 0; j < count; j += 16) {
            const Pivot pivot = (to + j) / 16 < m_pivots.size() ? m_pivots[(to + j) / 16] : Pivot{};
            b.joints.push_back(blend::Prepare(scene::Mat4::FromFloats(&previous.m_bones[from + j]),
                                              scene::Mat4::FromFloats(&m_bones[to + j]), {pivot.x, pivot.y, pivot.z}));
        }
    }
    return b;
}

// `view`, `other`: from the world to each eye. (They turn and move, no more.)
DisplayList::Viewpoint DisplayList::viewpoint(const double (&view)[4][4], const double (&other)[4][4], const double (&proj)[4][4]) {
    Viewpoint out;
    for (int e = 0; e < 2; ++e) {
        const auto& v = e ? other : view;
        for (int k = 0; k < 3; ++k) out.eye[e][k] = float(-(v[3][0] * v[k][0] + v[3][1] * v[k][1] + v[3][2] * v[k][2]));
    }
    // The near plane lies where the depth gets to 2^24, the picture's edges are the frame's.
    const auto side = [&](int k, double size) {
        const double middle = proj[2][k] - (2048 - size / 2);
        return std::max(std::fabs(middle), std::fabs(size - middle)) / std::fabs(proj[k][k]);
    };
    const double x = side(0, kFrameWidth), y = side(1, kFrameHeight), near = proj[3][2] / (16777216. - proj[2][2]);
    out.reach = float(near * std::sqrt(1 + x * x + y * y)) + .02f;
    if (!(near > 0) || !(out.reach < 100)) out.reach = std::numeric_limits<float>::infinity();
    return out;
}

bool DisplayList::outside(uint32_t boxed) const {
    if (!boxed || boxed > m_boxed.size()) return false;
    const BoxedObject& o = m_boxed[boxed - 1];
    const PosedVolume* const volume = o.volume && o.volume <= m_posed.size() ? &m_posed[o.volume - 1u] : nullptr;
    if (volume ? !volume->sided : !o.column) return false;
    if (!o.moves || !o.camera || o.camera > m_cameras.size()) return false;
    Viewpoint at;
    if (o.camera <= m_viewpoints.size()) at = m_viewpoints[o.camera - 1u];
    else {
        const auto& c = m_cameras[o.camera - 1u];
        blend::M4 view, proj;
        blend::LoadAffine(view, c.viewMatrix), blend::Load(proj, c.proj);
        at = viewpoint(view, view, proj);
    }
    const auto& column = volume ? volume->column : m_columns[o.column - 1u];
    const auto& box = volume ? volume->box : m_movingBoxes[o.box];
    return column.clearOf(at.eye[0], at.reach, box) && column.clearOf(at.eye[1], at.reach, box);
}

// Where the cameras of the picture being made are, from writePose for poseVolumes
struct Picture {
    std::vector<blend::CameraStep> steps;  // one per camera, or none: all as their tick has them
    std::vector<const ViewCamera*> old;    // and where each was in the list before
    bool between = false;                  // what is in both lists is blended by `fraction`
    float fraction = 1;
};
static thread_local Picture picture;

void DisplayList::writePose(MeshUniforms* uniforms, float* bones, const DisplayList* previous, float fraction,
                            Vertex* vertices, uint64_t held, const uint8_t* unseen, const uint8_t* unseenDraws) const {
#ifndef __vita__
    const profile::Scope timer(profile::Placing);
#endif
    meshUniforms();
    m_viewpoints.clear();
    const auto* eye = stereo::current;
    const bool blendPose = fraction < 1 && previous && !previous->m_over && split == previous->split &&
                           (!split || splitLayout == previous->splitLayout);
    const auto& late = blend::late;
    const bool placed = late.valid && !eye;
    // (each row with a pose gets its transforms below in any case)
    const bool resident = held && held == contents() && (blendPose || eye || placed);
    if (!resident && !m_meshUniforms.empty())
        std::memcpy(uniforms, m_meshUniforms.data(), m_meshUniforms.size() * sizeof(MeshUniforms));
    if (!m_bones.empty()) std::memcpy(bones, m_bones.data(), m_bones.size() * sizeof(float));
    auto& steps = picture.steps;
    auto& oldCameras = picture.old;
    steps.clear();
    picture.between = blendPose, picture.fraction = blendPose ? fraction : 1;
    if (!blendPose) {
        if (!eye && !placed) return;
        previous = this;
        fraction = 1;
    }

    // The cameras: each matched with the previous list's camera of the same scene and view (the n-th of them, a
    // scene may draw with a changed far plane in between: the sky)
    steps.assign(m_cameras.size(), {});
    oldCameras.assign(m_cameras.size(), nullptr);
    for (size_t i = 0; i < m_cameras.size(); ++i) {
        const ViewCamera& c = m_cameras[i];
        int ordinal = 0;
        for (size_t j = 0; j < i; ++j) ordinal += m_cameras[j].scene == c.scene && m_cameras[j].view == c.view;
        for (const ViewCamera& o : previous->m_cameras) {
            if (o.scene != c.scene || o.view != c.view || ordinal-- > 0) continue;
            if (!blendPose) break;
            oldCameras[i] = &o;
            steps[i] = blend::StepCamera(o.viewMatrix, o.proj, c.viewMatrix, c.proj, o.cuts != c.cuts, fraction);
            break;
        }
    }
    if (placed) for (size_t i = 0; i < m_cameras.size(); ++i) {
        const auto& c = m_cameras[i];
        if (c.view == 2 || std::memcmp(c.viewMatrix, late.view, sizeof late.view)) continue;
        const auto* o = blendPose ? oldCameras[i] : &c;
        if (!o || o->cuts != c.cuts) continue;  // the camera cut: the newest tick as it is
        blend::PlaceCamera(steps[i], o->viewMatrix, o->proj, c.viewMatrix, c.proj, late.moved, fraction);
    }
    if (stereo::second) {
        m_eyeSteps.assign(m_cameras.size() + 1, {});
        m_rowCamera.assign(m_meshUniforms.size(), 0);
        m_surfaceCamera = 0;
    }
    if (eye) for (size_t i = 0; i < m_cameras.size(); ++i) {
        const auto& c = m_cameras[i];
        if (c.scene != stereo::anchor.scene || c.proj[2][3] != 1) continue;
        auto& s = steps[i];
        if (!s.valid) {
            s = blend::StepCamera(c.viewMatrix, c.proj, c.viewMatrix, c.proj, false, 1);
            if (!s.valid) continue;
            // (the game's camera cut: the headset's does not, and the world moves on as between any two ticks)
            if (oldCameras[i]) {
                blend::M4 old;
                blend::LoadAffine(old, oldCameras[i]->viewMatrix);
                if (!blend::Invert(s.inversePrevious, old)) oldCameras[i] = nullptr;
            }
        }
        blend::LoadAffine(s.view, eye->view.m);
        blend::Mul(s.correction, s.inverseView, s.view);
        blend::M4 other;
        std::memcpy(other, s.proj, sizeof other);
        stereo::project(s.proj, *eye, kFrameWidth, kFrameHeight);
        if (!stereo::second) continue;
        stereo::project(other, *stereo::second, kFrameWidth, kFrameHeight);
        const auto move = stereo::second->move;
        m_eyeSteps[i + 1] = stereo::eyeStep(s.proj, other, move.x, move.y, 2048 - kFrameWidth / 2, 2048 - kFrameHeight / 2);
    }
    if (!m_columns.empty() || !m_volumes.empty()) for (size_t i = 0; i < m_cameras.size(); ++i) {
        const auto& c = m_cameras[i];
        const bool world = eye && steps[i].valid && c.scene == stereo::anchor.scene && c.proj[2][3] == 1;
        blend::M4 view, proj, other;
        if (!steps[i].valid) blend::LoadAffine(view, c.viewMatrix), blend::Load(proj, c.proj);
        if (world && stereo::second) blend::LoadAffine(other, stereo::second->view.m);
        const auto& at = steps[i].valid ? steps[i].view : view;
        m_viewpoints.push_back(viewpoint(at, world && stereo::second ? other : at, steps[i].valid ? steps[i].proj : proj));
    }
    if (eye && vertices) {
        // Tags over men who walk: with them between the two ticks
        struct Way { uint32_t first, end; scene::Vec3 back; };
        thread_local std::vector<Way> ways;
        ways.clear();
        if (blendPose) for (const Marker& m : m_markers) {
            if (!m.key || m.kind != Marker::Point) continue;
            const auto old = std::ranges::find(previous->m_markers, m.key, &Marker::key);
            if (old == previous->m_markers.end()) continue;
            const scene::Vec3 back{old->at[0] - m.at[0], old->at[1] - m.at[1], old->at[2] - m.at[2]};
            const float square = Dot(back, back);
            if (square > 0 && square < float(blend::kJumpDistance * blend::kJumpDistance))
                ways.push_back({m.first, m.first + m.count, back * (1 - fraction)});
        }
        // What the player has on him: with his eyes
        if (const auto lag = stereo::anchor.lag(fraction); Dot(lag, lag) > 0)
            for (const Range& r : m_carriedVertices) ways.push_back({r.first, r.first + r.count, lag});
        // Where he points: with his hand
        if (const auto shift = pointed.shift(); Dot(shift, shift) > 0)
            for (const Range& r : m_pointedVertices) ways.push_back({r.first, r.first + r.count, shift});
        std::ranges::sort(ways, {}, &Way::first);
        // Spatial surfaces are already in metres. Match the scene's reversed depth
        // and send homogeneous vertices through clipping, including behind the eye.
        for (size_t i=0; i<steps.size(); ++i) {
            if (!steps[i].valid || m_cameras[i].scene!=stereo::anchor.scene || steps[i].proj[2][3]!=1) continue;
            const auto& p = steps[i].proj;
            m_surfaceCamera = uint16_t(i + 1);
            for (const Draw& d:m_draws) if (d.camera==stereo::worldCamera) {
                const float reach=d.state.reach;
                auto way=std::ranges::upper_bound(ways,d.first,{},&Way::end);
                for (size_t j=d.first; j<size_t(d.first)+d.count; ++j) {
                    const auto& a=m_vertices[j];
                    scene::Vec3 at{a.x,a.y,a.z};
                    while (way!=ways.end() && way->end<=j) ++way;
                    if (way!=ways.end() && way->first<=j) at=at+way->back;
                    auto v=TransformPoint(at,eye->view);
                    const float far=reach>0 && v.z>0 ? std::sqrt(Dot(v,v)) : 0;
                    auto& b=vertices[j];
                    b.x=float(v.x*p[0][0]+v.z*(p[2][0]-2048+kFrameWidth/2));
                    b.y=float(v.y*p[1][1]+v.z*(p[2][1]-2048+kFrameHeight/2));
                    b.z=float((v.z*p[2][2]+(far>reach ? far/reach : 1)*p[3][2])/16777216.);
                    b.w=v.z;
                }
            }
            break;
        }
    }
    auto stepOf = [&](uint16_t camera) -> const blend::CameraStep* {
        return camera && camera <= steps.size() ? &steps[camera - 1u] : nullptr;
    };
    // A draw of the newest tick seen through the blended camera: held where it is in the world
    auto viewThrough = [&](const blend::CameraStep& step, const ViewCamera& camera, const MeshUniforms& current,
                           MeshUniforms& out) {
        blend::M4 mv, moved;
        blend::LoadAffine(mv, current.modelView);
        blend::Mul(moved, mv, step.correction);
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) {
                if (c < 3) out.modelView[r][c] = float(moved[r][c]);
                // (a depth bias scales the projection's z element: kept as a factor)
                out.proj[r][c] = r == 2 && c == 2 && camera.proj[2][2] != 0
                                     ? float(current.proj[2][2] * (step.proj[2][2] / camera.proj[2][2]))
                                     : float(current.proj[r][c] + (step.proj[r][c] - camera.proj[r][c]));
            }
    };

    auto lerp = [fraction](float a, float b) { return a + (b - a) * fraction; };
    const Between* pairs = blendPose ? &between(*previous, oldCameras) : nullptr;
    thread_local std::vector<uint8_t> moving;  // the palettes in use
    moving.assign(pairs ? pairs->palettes.size() : 0, 0);
    for (size_t i = 0; i < m_poses.size(); ++i) {
        const Pose& p = m_poses[i];
        const auto& current = m_meshUniforms[p.uniform];
        auto& out = uniforms[p.uniform];
        const blend::CameraStep* step = stepOf(p.id.camera);
        if (stereo::second) m_rowCamera[p.uniform] = p.id.camera;
        if (unseen && unseen[p.uniform]) continue;
        const bool volume = current.mode[0] == kMeshShadow;
        if (volume && resident) for (int r = 0; r < 3; ++r) out.dirAxis[r][0] = current.dirAxis[r][0];
        const bool spatial = eye && step && step->valid && m_cameras[p.id.camera - 1u].scene == stereo::anchor.scene;
        const bool seen = !step || step->valid;  // (else the camera cut: the newest tick as it is)
        const Between::Row* row = pairs && seen && !(spatial && !oldCameras[p.id.camera - 1u]) ? &pairs->rows[i] : nullptr;
        if (!row || row->kind != Between::Row::Moves) {
            if (step && seen && (!row || spatial || row->kind == Between::Row::New)) {
                viewThrough(*step, m_cameras[p.id.camera - 1u], current, out);
                if (spatial && (p.id.carried || p.id.pointed)) {
                    const auto lag = TransformVector(p.id.carried ? stereo::anchor.lag(fraction) : pointed.shift(), eye->view);
                    out.modelView[3][0] += lag.x, out.modelView[3][1] += lag.y, out.modelView[3][2] += lag.z;
                }
            } else if (resident) {
                std::memcpy(out.modelView, current.modelView, sizeof out.modelView);
                std::memcpy(out.proj, current.proj, sizeof out.proj);
            }
            continue;
        }
        if (row->palette) moving[row->palette - 1] = 1;
        const auto& old = previous->m_meshUniforms[row->old];
        if (step) {
            const scene::Mat4 world = blend::At(row->way, row->from, row->to, fraction);
            blend::M4 mv;
            blend::Load(mv, world.m);
            blend::Mul(mv, mv, step->view);
            if (volume && fraction < 1 && row->way.kind != blend::Motion::Still) {
                // Its row says from where the light comes as seen from the newest place. What turns on its way there has the
                // light from elsewhere, and a weapon that falls from a roof would throw its shadow metres beside.
                scene::Mat4 back;
                if (scene::Inverse(world, &back)) {
                    const auto light = TransformVector(TransformVector({current.dirAxis[0][0], current.dirAxis[1][0], current.dirAxis[2][0]}, row->to), back);
                    out.dirAxis[0][0] = light.x, out.dirAxis[1][0] = light.y, out.dirAxis[2][0] = light.z;
                }
            }
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 3; ++c) out.modelView[r][c] = float(mv[r][c]);
        } else {
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c) out.modelView[r][c] = lerp(old.modelView[r][c], current.modelView[r][c]);
        }
        if (spatial) {
            const auto& camera = m_cameras[p.id.camera - 1u].proj;
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    out.proj[r][c] = float(row->plain ? step->proj[r][c] : step->proj[r][c] + (current.proj[r][c] - camera[r][c]));
        } else {
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c) out.proj[r][c] = lerp(old.proj[r][c], current.proj[r][c]);
        }
    }
    for (size_t i = 0; i < moving.size(); ++i) {
        if (!moving[i]) continue;
        const auto& palette = pairs->palettes[i];
        for (size_t j = 0; j < palette.count; j += 16) {
            const auto& way = pairs->joints[palette.first + j / 16];
            if (way.kind == blend::Motion::Still) continue;
            const auto joint = blend::At(way, scene::Mat4::FromFloats(&previous->m_bones[palette.from + j]),
                                         scene::Mat4::FromFloats(&m_bones[palette.to + j]), fraction);
            std::memcpy(bones + palette.to + j, joint.m, sizeof joint.m);
        }
    }

    // The vertex draws projected on the CPU: their vertices through the blended camera (each vertex once: a
    // repeated draw shares its range)
    if (!vertices || m_cameras.empty()) return;
    if (!eye) for (const Marker& m : m_markers) {
        size_t i = m.camera - 1u;
        if (i >= m_cameras.size()) {  // not known: the one that the picture places anew
            const auto at = std::ranges::find_if(m_cameras, [&](const ViewCamera& c) {
                return placed && c.view == m.view && !std::memcmp(c.viewMatrix, late.view, sizeof late.view);
            });
            i = size_t(at - m_cameras.begin());
        }
        if (i >= m_cameras.size() || !steps[i].valid) continue;
        const auto& c = m_cameras[i];
        blend::M4 view, proj;
        blend::LoadAffine(view, c.viewMatrix), blend::Load(proj, c.proj);
        const Marker* old = nullptr;
        if (blendPose && m.key && oldCameras[i]) for (const Marker& o : previous->m_markers) {
            if (o.key != m.key || o.view != m.view || o.kind != m.kind) continue;
            old = &o;
            break;
        }
        float at[3] = {m.at[0], m.at[1], m.at[2]};
        if (old && m.kind == Marker::Point) {
            const scene::Vec3 way{m.at[0] - old->at[0], m.at[1] - old->at[1], m.at[2] - old->at[2]};
            if (Dot(way, way) < float(blend::kJumpDistance * blend::kJumpDistance))
                for (int k = 0; k < 3; ++k) at[k] = lerp(old->at[k], m.at[k]);
            else old = nullptr;
        }
        double from[2], to[2], before[2];
        if (!m.place(from, m.at, view, proj) || !m.place(to, at, steps[i].view, steps[i].proj)) continue;
        const auto way = [&](const double (&a)[2], const double (&b)[2]) {  // (once round the compass is no way)
            const float x = float(b[0] - a[0]);
            return std::pair{m.kind == Marker::Heading ? std::remainder(x, 6.2831853f * m.at[0]) : x, float(b[1] - a[1])};
        };
        const auto [dx, dy] = way(from, to);
        // How it stood beside its point then: a name keeps to whole units, a bracket grows as its man comes nearer
        const Vertex* then = nullptr;
        float backX = 0, backY = 0;
        if (old && old->count == m.count) {
            constexpr float kFar = 160;
            const auto& o = *oldCameras[i];
            blend::LoadAffine(view, o.viewMatrix), blend::Load(proj, o.proj);
            if (old->place(before, old->at, view, proj)) {
                std::tie(backX, backY) = way(from, before);
                then = &previous->m_vertices[old->first];
                const Vertex& now = m_vertices[m.first];
                if (std::fabs(then->x - now.x - backX) > kFar || std::fabs(then->y - now.y - backY) > kFar) then = nullptr;
            }
        }
        for (uint32_t j = 0; j < m.count; ++j) {
            const Vertex& now = m_vertices[m.first + j];
            float x = now.x + dx * now.w, y = now.y + dy * now.w;
            if (then) {
                x += (then[j].x - now.x - backX * now.w) * (1 - fraction);
                y += (then[j].y - now.y - backY * now.w) * (1 - fraction);
            }
            vertices[m.first + j].x = x, vertices[m.first + j].y = y;
        }
    }
    thread_local std::vector<uint8_t> done;
    struct FrameMatrix { blend::M4 m; };
    thread_local std::vector<FrameMatrix> frames;
    thread_local std::vector<uint8_t> frameValid;
    done.assign(m_vertices.size(), 0);
    frames.resize(m_cameras.size());
    frameValid.assign(m_cameras.size(), 2);  // 2: not computed yet
    auto project = [](const Vertex& source, const blend::M4& k) {
        const double x = source.x, y = source.y, z = source.z, w = source.w;
        Vertex v{};
        v.x = float(x * k[0][0] + y * k[1][0] + z * k[2][0] + w * k[3][0]);
        v.y = float(x * k[0][1] + y * k[1][1] + z * k[2][1] + w * k[3][1]);
        v.z = float(x * k[0][2] + y * k[1][2] + z * k[2][2] + w * k[3][2]);
        v.w = float(x * k[0][3] + y * k[1][3] + z * k[2][3] + w * k[3][3]);
        return v;
    };
    constexpr double frameX = 2048.0 - kFrameWidth / 2.0, frameY = 2048.0 - kFrameHeight / 2.0;
    // Bring both sets of corners into the same camera before blending.
    thread_local std::vector<FrameMatrix> oldFrames;
    thread_local std::vector<uint8_t> oldValid;
    oldFrames.resize(steps.size());
    oldValid.assign(steps.size(), 2);
    const auto move = [&](size_t c, uint32_t from, uint32_t first, uint32_t count) {
        if (oldValid[c] == 2) {
            auto step = steps[c];
            blend::Mul(step.correction, step.inversePrevious, step.view);
            oldValid[c] = blend::FrameCorrection(oldFrames[c].m, step, oldCameras[c]->proj, frameX, frameY);
            frameValid[c] = blend::FrameCorrection(frames[c].m, steps[c], m_cameras[c].proj, frameX, frameY);
        }
        if (!oldValid[c] || !frameValid[c]) return;
        for (size_t j = 0; j < count; ++j) {
            const Vertex a = project(previous->m_vertices[from + j], oldFrames[c].m);
            const Vertex b = project(m_vertices[first + j], frames[c].m);
            Vertex& v = vertices[first + j];
            v.x = lerp(a.x, b.x), v.y = lerp(a.y, b.y), v.z = lerp(a.z, b.z), v.w = lerp(a.w, b.w);
            done[first + j] = 1;
        }
    };
    // A trail whose newest `more` lines were not there before: each of its lines goes along those behind it, to here.
    const auto follow = [&](size_t c, const Moving& trail, uint32_t more) {
        constexpr uint32_t kLine = 6;
        if (frameValid[c] == 2) frameValid[c] = blend::FrameCorrection(frames[c].m, steps[c], m_cameras[c].proj, frameX, frameY);
        if (!frameValid[c] || !more || trail.count < kLine) return;
        const double back = double(std::min(more, trail.count / kLine)) * (1 - double(fraction));
        const uint32_t whole = uint32_t(back);
        const float part = float(back - whole);
        const auto corner = [&](uint32_t vertex, uint32_t lines) -> const Vertex& {
            static constexpr uint32_t kEnd[kLine] = {2, 4, 2, 4, 4, 2};  // (behind the last line there is its end)
            const uint32_t at = vertex + lines * kLine;
            return m_vertices[trail.first + (at < trail.count ? at : trail.count - kLine + kEnd[vertex % kLine])];
        };
        for (uint32_t j = 0; j < trail.count; ++j) {
            const Vertex a = project(corner(j, whole), frames[c].m), b = project(corner(j, whole + 1), frames[c].m);
            Vertex& v = vertices[trail.first + j];
            v.x = a.x + (b.x - a.x) * part, v.y = a.y + (b.y - a.y) * part;
            v.z = a.z + (b.z - a.z) * part, v.w = a.w + (b.w - a.w) * part;
            done[trail.first + j] = 1;
        }
    };
    // (another one in its slot has no history)
    if (!m_particles.empty() && !previous->m_particles.empty()) {
        thread_local std::vector<const ParticlePose*> bySlot;
        bySlot.clear();
        for (const ParticlePose& p : previous->m_particles) {
            const size_t key = size_t(p.slot) * 2 + (previous->m_cameras[p.camera-1].view == 2);
            if (bySlot.size() <= key) bySlot.resize(key + 1);
            bySlot[key] = &p;
        }
        for (const ParticlePose& p : m_particles) {
            const size_t c = p.camera - 1u;
            if (!steps[c].valid) continue;
            const size_t key = size_t(p.slot) * 2 + (m_cameras[c].view == 2);
            const auto* old = key < bySlot.size() ? bySlot[key] : nullptr;
            if (!old || old->which != p.which || old->count != p.count ||
                &previous->m_cameras[old->camera-1] != oldCameras[c]) continue;
            move(c, old->first, p.first, p.count);
        }
    }
    size_t next = 0;  // (most come in the same order again)
    if (blendPose) for (const Moving& m : m_moving) {
        const size_t c = m.camera - 1u;
        if (!steps[c].valid || !oldCameras[c]) continue;
        const auto& others = previous->m_moving;
        for (size_t k = 0; k < others.size(); ++k) {
            const size_t at = next + k < others.size() ? next + k : next + k - others.size();
            const Moving& o = others[at];
            if (o.which != m.which || &previous->m_cameras[o.camera - 1u] != oldCameras[c]) continue;
            next = at + 1;
            const auto way = m.at - o.at;
            if (m.lines) follow(c, m, m.lines - o.lines);
            else if (o.count == m.count && Dot(way, way) < float(blend::kJumpDistance * blend::kJumpDistance)) move(c, o.first, m.first, m.count);
            break;
        }
    }
    for (const Draw& d : m_draws) {
        if (d.kind != DrawKind::Vertices || !d.camera || d.camera > m_cameras.size()) continue;
        if (unseenDraws && unseenDraws[&d - m_draws.data()]) continue;
        const size_t c = d.camera - 1u;
        if (frameValid[c] == 2)
            frameValid[c] = blend::FrameCorrection(frames[c].m, steps[c], m_cameras[c].proj, frameX, frameY);
        if (!frameValid[c]) continue;
        const size_t end = std::min<size_t>(size_t(d.first) + d.count, m_vertices.size());
        for (size_t i = d.first; i < end; ++i) {
            if (done[i]) continue;
            done[i] = 1;
            // Read the list's own vertex. The mapped output is write-combined.
            const Vertex result = project(m_vertices[i], frames[c].m);
            Vertex& v = vertices[i];
            v.x = result.x, v.y = result.y, v.z = result.z, v.w = result.w;
        }
    }
}

uint32_t DisplayList::addVolume(SkinnedVolume volume, std::span<const scene::Mat4> bones, std::span<const scene::Mat4> bind) {
    volume.view = viewIndex();
    volume.bones = uint32_t(m_volumeBones.size()), volume.boneCount = uint32_t(bones.size());
    m_volumeBones.insert(m_volumeBones.end(), bones.begin(), bones.end());
    for (size_t i = 0; i < bones.size(); ++i) m_volumePivots.push_back(i < bind.size() ? jointOf(bind[i]) : scene::Vec3{});
    m_volumeRoom.vertices += volume.geometry->vertices.size() * 2;
    m_volumeRoom.indices += volume.geometry->triangles.size() * 3;
    m_volumes.push_back(std::move(volume));
    return uint32_t(m_volumes.size());
}

void DisplayList::drawVolume(const DrawState (&pass)[2], uint32_t number, uint32_t boxed) {
    const uint32_t at = number - 1;
    const uint16_t camera = m_volumes[at].camera;
    const size_t n = m_draws.size();
    if (!boxed && n >= 2 && n != secondStart && n != overlayStart) {
        // The volumes of one light and view are one draw, whose vertices the 16-bit indices reach
        Draw &a = m_draws[n - 2], &b = m_draws[n - 1];
        size_t vertices = m_volumes[at].geometry->vertices.size() * 2;
        const auto same = [&](const Draw& d, const DrawState& state) {
            return d.kind == DrawKind::Volume && !d.boxed && d.camera == camera && d.first + d.count == at && d.state == state;
        };
        if (same(a, pass[0]) && same(b, pass[1])) {
            for (uint32_t i = a.first; i < at; ++i) vertices += m_volumes[i].geometry->vertices.size() * 2;
            if (vertices <= 65536) {
                ++a.count, ++b.count;
                return;
            }
        }
    }
    Draw d;
    d.kind = DrawKind::Volume;
    d.first = at, d.count = 1;
    d.camera = camera;
    d.boxed = boxed;
    for (const auto& state : pass) {
        d.state = state;
        m_draws.push_back(d);
    }
}

void DisplayList::poseVolumes(const DisplayList* previous, Vertex* vertices, uint16_t* indices, const uint8_t* unseenDraws) const {
    m_posed.assign(m_volumes.size(), {});
    if (m_volumes.empty()) return;
#ifndef __vita__
    const profile::Scope timer(profile::Casting);
#endif
    // What the pictures between two ticks share: which volume was which in the list before (-1: it wasn't in it, or somewhere
    // else, see between()), and each joint's way from there to here
    struct Work {
        int64_t old = -1;
        bool prepared = false;
        std::vector<blend::Motion> ways;
        std::vector<scene::Mat4> bones;
        std::vector<Vertex> vertices;
        std::vector<uint16_t> corners;
    };
    static std::vector<Work> work;
    static uint64_t now = 0, before = 0;
    const Picture& at = picture;  // (this thread's)
    if (work.size() < m_volumes.size()) work.resize(m_volumes.size());
    const auto jointAt = [](const DisplayList& list, const SkinnedVolume& v, const scene::Vec3& pivot) {
        return TransformPoint(pivot, list.m_volumeBones[v.bones]);
    };
    if (at.between && (!contents() || now != contents() || before != previous->contents())) {
        now = contents(), before = previous->contents();
        const auto& others = previous->m_volumes;
        size_t next = 0;
        for (size_t i = 0; i < m_volumes.size(); ++i) {
            const SkinnedVolume& v = m_volumes[i];
            work[i].old = -1, work[i].prepared = false;
            for (size_t k = 0; k < others.size() && v.node >= 0; ++k) {
                const size_t place = next + k < others.size() ? next + k : next + k - others.size();
                const SkinnedVolume& o = others[place];
                if (o.node != v.node || o.primitive != v.primitive || o.scene != v.scene || o.view != v.view ||
                    o.geometry != v.geometry || o.boneCount != v.boneCount) continue;
                next = place + 1;
                if (!v.boneCount) break;
                const scene::Vec3 way = jointAt(*this, v, m_volumePivots[v.bones]) - jointAt(*previous, o, m_volumePivots[v.bones]);
                if (!(Dot(way, way) > float(blend::kJumpDistance * blend::kJumpDistance))) work[i].old = int64_t(place);
                break;
            }
        }
    }

    const auto pose = [&](size_t i) {
        const SkinnedVolume& v = m_volumes[i];
        Work& w = work[i];
        PosedVolume& out = m_posed[i];
        const size_t camera = v.camera - 1u;
        const auto* bones = m_volumeBones.data() + v.bones;
        w.vertices.clear(), w.corners.clear();
        if (camera >= m_cameras.size()) return;
        const ViewCamera& c = m_cameras[camera];
        scene::Mat4 view, proj;
        // (no step: the camera cut, or the picture is the newest tick's)
        if (const auto* step = camera < at.steps.size() && at.steps[camera].valid ? &at.steps[camera] : nullptr) {
            view = blend::ToPose(step->view);
            for (int r = 0; r < 4; ++r)
                for (int k = 0; k < 4; ++k) proj.m[r][k] = float(step->proj[r][k]);
            if (at.between && w.old >= 0 && at.old[camera]) {
                const auto* from = previous->m_volumeBones.data() + previous->m_volumes[size_t(w.old)].bones;
                if (!std::exchange(w.prepared, true)) {
                    w.ways.clear();
                    for (size_t k = 0; k < v.boneCount; ++k) w.ways.push_back(blend::Prepare(from[k], bones[k], m_volumePivots[v.bones + k]));
                }
                w.bones.resize(v.boneCount);
                for (size_t k = 0; k < v.boneCount; ++k) w.bones[k] = blend::At(w.ways[k], from[k], bones[k], at.fraction);
                bones = w.bones.data();
            }
        } else {
            for (int r = 0; r < 4; ++r) {
                for (int k = 0; k < 3; ++k) view.m[r][k] = c.viewMatrix[r][k];
                for (int k = 0; k < 4; ++k) proj.m[r][k] = c.proj[r][k];
            }
        }
        scene::Vec3 box[2];
        if (!scene::ProjectShadowVolumeIndexed(*v.geometry, bones, v.boneCount, v.toLight, view, proj, w.vertices, w.corners,
                                               v.floor.get(), box, &out.column)) {
            w.vertices.clear(), w.corners.clear();
            return;
        }
        out.box = {{box[0].x, box[0].y, box[0].z}, {box[1].x, box[1].y, box[1].z}};
        out.sided = v.geometry->closed && out.column.slope >= 0;
    };
    // (the second pass of each is the first one's again)
    const auto each = [&](auto f) {
        for (size_t i = 0; i < m_draws.size(); ++i)
            if (const Draw& d = m_draws[i]; d.kind == DrawKind::Volume && d.state.stencil == StencilMode::Increment && !(unseenDraws && unseenDraws[i])) f(d);
    };
    static std::vector<uint32_t> wanted;
    wanted.clear();
    each([&](const Draw& d) { for (uint32_t i = 0; i < d.count; ++i) wanted.push_back(d.first + i); });
    std::atomic<size_t> next{0};
    parallel(std::min(threadCount(), unsigned(wanted.size() + 3) / 4), [&](unsigned) {
        for (size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < wanted.size();) pose(wanted[i]);
    });
    uint32_t vertex = 0, index = 0;
    each([&](const Draw& d) {
        PosedVolume& whole = m_posed[d.first];
        whole.firstVertex = vertex, whole.firstIndex = index;
        uint32_t base = 0;
        for (uint32_t i = d.first; i < d.first + d.count; ++i) {
            const Work& w = work[i];
            if (w.corners.empty()) continue;
            std::memcpy(static_cast<void*>(vertices + vertex + base), w.vertices.data(), w.vertices.size() * sizeof(Vertex));
            std::transform(w.corners.begin(), w.corners.end(), indices + index, [base](uint16_t c) { return uint16_t(base + c); });
            index += uint32_t(w.corners.size()), base += uint32_t(w.vertices.size());
        }
        whole.indexCount = index - whole.firstIndex;
        vertex += base;
    });
}

const stereo::EyeStep& DisplayList::eyeStep(const Draw& d) const {
    static constexpr stereo::EyeStep same{};
    size_t camera = d.camera;
    if (d.kind == DrawKind::Mesh) camera = d.mesh.uniform < m_rowCamera.size() ? m_rowCamera[d.mesh.uniform] : 0;
    else if (camera == stereo::worldCamera) camera = m_surfaceCamera;
    return camera < m_eyeSteps.size() ? m_eyeSteps[camera] : same;
}

// How much of a mesh a file or a cut names goes into the list unseen, but never half a triangle: the PS Vita's chip would
// wait for the rest of it for ever. A mistake where the draw was made: named
static uint32_t WholeTriangles(const MeshDrawRef& ref) {
    const uint32_t rest = ref.indexCount % 3;
    if (static std::atomic<int> named = 0; rest && named.fetch_add(1, std::memory_order_relaxed) < 20)
        std::fprintf(stderr, "draw list: half a triangle left out: %u corners from %u on of mesh %u\n", unsigned(ref.indexCount),
                     unsigned(ref.firstIndex), unsigned(ref.geometry));
    return ref.indexCount - rest;
}

void DisplayList::addMeshDraw(const DrawState& state, const MeshDrawRef& ref) {
    const uint32_t corners = WholeTriangles(ref);
    if (!ref.geometry || !corners || ref.uniform >= uniformCount()) return;
    // Adjacent triangle runs may share one indexed draw. Preserve view
    // boundaries and the ordering of the two alpha-test passes.
    if (!m_draws.empty() && m_draws.size() != secondStart && m_draws.size() != overlayStart) {
        Draw& last = m_draws.back();
        auto& prev = last.mesh;
        if (last.kind == DrawKind::Mesh && prev.uniform == ref.uniform && prev.layer == ref.layer &&
            !prev.parts && !ref.parts && prev.boxed == ref.boxed && prev.geometry == ref.geometry &&
            prev.colours == ref.colours && uint64_t(prev.firstIndex) + prev.indexCount == ref.firstIndex &&
            corners <= UINT32_MAX - prev.indexCount && last.state == state &&
            PlanAlphaTest(state.alphaTest, state.alphaFail, state.depthWrite, state.colourMask & 8).passes == 1) {
            prev.indexCount += corners;
            prev.objects = std::max(prev.objects, ref.objects);
            return;
        }
    }
    Draw d;
    d.state = state;
    d.kind = DrawKind::Mesh;
    d.mesh = ref;
    d.mesh.indexCount = corners;
    m_draws.push_back(d);
}

bool DisplayList::joinsLast(const DrawState& state, const MeshDrawRef& ref, MeshBufferId repeatGeometry,
                            MeshBufferId repeatColours, uint32_t limit) const {
    if (m_draws.empty() || m_draws.size() == secondStart || m_draws.size() == overlayStart ||
        (m_world && m_draws.size() == m_worldStart) || ref.firstIndex || !ref.indexCount || ref.layer || ref.objects != 1)
        return false;
    const Draw& last = m_draws.back();
    const auto& prev = last.mesh;
    if (last.kind != DrawKind::Mesh || prev.layer || prev.objects >= limit || prev.firstIndex ||
        uint64_t(prev.uniform) + prev.objects != ref.uniform || !(last.state == state))
        return false;
    const bool single = prev.objects == 1 && prev.geometry == ref.geometry && prev.colours == ref.colours &&
                        prev.indexCount == ref.indexCount;
    const bool run = prev.geometry == repeatGeometry && prev.colours == repeatColours &&
                     uint64_t(prev.indexCount) == uint64_t(ref.indexCount) * prev.objects;
    if (!single && !run) return false;
    // One draw rasterises its objects one after another, as separate draws would. A second alpha-test pass or a
    // constant blend's alpha pass would run over all of them after the first instead.
    const auto& b = state.blend;
    if (b.enable && b.constant != 1.f && (b.src >= BlendFactor::Constant || b.dst >= BlendFactor::Constant))
        return false;
    return PlanAlphaTest(state.alphaTest, state.alphaFail, state.depthWrite, state.colourMask & 8).passes == 1;
}

bool DisplayList::extendMeshDraw(const DrawState& state, const MeshDrawRef& ref, MeshBufferId repeatGeometry,
                                 MeshBufferId repeatColours, uint32_t limit) {
    if (!repeatGeometry || !repeatColours || !joinsLast(state, ref, repeatGeometry, repeatColours, limit)) return false;
    auto& prev = m_draws.back().mesh;
    prev.geometry = repeatGeometry;
    prev.colours = repeatColours;
    prev.indexCount += ref.indexCount;
    ++prev.objects;
    return true;
}

void DisplayList::addEffect(FxSetup setup) {
    if (setup.passes.empty()) return;
    Draw d;
    d.kind = DrawKind::Effect;
    d.effect = uint32_t(m_effects.size());
    m_effects.push_back(std::move(setup));
    m_draws.push_back(d);
}

void DisplayList::addMesh(const DrawState& state, const MeshDrawRef& ref, const MeshUniforms& u, const float (*bones)[16],
                          int boneCount) {
    const uint32_t corners = WholeTriangles(ref);
    if (!ref.geometry || !corners) return;
    Draw d;
    d.state = state;
    d.kind = DrawKind::Mesh;
    d.mesh = ref;
    d.mesh.indexCount = corners;
    d.mesh.uniform = addMeshUniforms(u);
    if (bones && boneCount > 0)
        (m_pending.empty() ? m_meshUniforms : m_tail).back().mode[3] = addBones(bones, boneCount);
    m_draws.push_back(d);
}

void DisplayList::addIndexed(const DrawState& state, const Vertex* v, size_t n, const uint16_t* indices, size_t m, uint32_t boxed) {
    if (!n || n > 65536 || m < 3) return;
    Draw d;
    d.state = state;
    d.topology = Topology::Triangles;
    d.camera = m_vertexCamera;
    d.boxed = boxed;
    d.first = uint32_t(m_vertices.size());
    d.count = uint32_t(n);
    d.firstIndex = uint32_t(m_indices.size());
    d.indexCount = uint32_t(m - m % 3);
    m_vertices.insert(m_vertices.end(), v, v + n);
    m_indices.insert(m_indices.end(), indices, indices + d.indexCount);
    m_draws.push_back(d);
}

bool DisplayList::extendIndexed(std::span<const Vertex> vertices, std::span<const uint16_t> indices) {
    if (m_draws.empty() || m_draws.size() == secondStart || m_draws.size() == overlayStart ||
        (m_world && m_draws.size() == m_worldStart) || vertices.empty() || indices.size() < 3 || indices.size() % 3)
        return false;
    Draw& d = m_draws.back();
    if (!d.indexCount || d.boxed || d.camera != m_vertexCamera || vertices.size() > 65536 - d.count ||
        d.first + d.count != m_vertices.size() || d.firstIndex + d.indexCount != m_indices.size()) return false;
    const auto base = uint16_t(d.count);
    m_vertices.insert(m_vertices.end(), vertices.begin(), vertices.end());
    const size_t first = m_indices.size();
    m_indices.resize(first + indices.size());
    auto* out = m_indices.data() + first;
    size_t k = 0;
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
    const auto offset = vdupq_n_u16(base);
    for (; k + 8 <= indices.size(); k += 8)
        vst1q_u16(out + k, vaddq_u16(vld1q_u16(indices.data() + k), offset));
#endif
    for (; k < indices.size(); ++k) out[k] = uint16_t(base + indices[k]);
    d.count += uint32_t(vertices.size());
    d.indexCount += uint32_t(indices.size());
    return true;
}

void DisplayList::addVolume(const DrawState (&pass)[2], const VolumeStream& stream,
                            std::span<const VolumeStream::Row> rows) {
    Draw d;
    d.kind = DrawKind::Volume;
    d.firstRow = uint32_t(m_shadowRows.size());
    d.first = uint32_t(m_shadowCorners.size());
    d.count = uint32_t(stream.corners.size());
    d.firstIndex = uint32_t(m_indices.size());
    d.indexCount = uint32_t(stream.indices.size());
    m_shadowRows.insert(m_shadowRows.end(), rows.begin(), rows.end());
    m_shadowCorners.insert(m_shadowCorners.end(), stream.corners.begin(), stream.corners.end());
    m_indices.insert(m_indices.end(), stream.indices.begin(), stream.indices.end());
    for (const auto& state : pass) {
        d.state = state;
        m_draws.push_back(d);
    }
}

void DisplayList::repeat(const DrawState& state) {
    if (m_draws.empty() || m_draws.back().kind != DrawKind::Vertices) return;
    Draw copy = m_draws.back();
    copy.state = state;
    m_draws.push_back(copy);
}

void DisplayList::add(const DrawState& state, PrimType type, const Vertex* v, size_t n) {
    const int primType = int(type);
    auto flat = [&](Vertex x, const Vertex& last) {  // IIP 0: the primitive takes its last vertex's colour
        if (!state.gouraud) x.r = last.r, x.g = last.g, x.b = last.b, x.a = last.a;
        return x;
    };
    auto push = [&](Draw& d, const Vertex& x) {
        m_vertices.push_back(x);
        ++d.count;
        d.quads = false;
    };
    switch (primType) {
    case 1: case 2: {  // lines, line strip
        if (n < 2) return;
        Draw& d = begin(state, Topology::Lines);
        const size_t step = primType == 1 ? 2 : 1;
        for (size_t i = 0; i + 1 < n; i += step) {
            push(d, flat(v[i], v[i + 1]));
            push(d, v[i + 1]);
        }
        return;
    }
    case 3: case 4: case 5: {  // triangles, strip, fan
        if (n < 3) return;
        // Back and front stencil passes often draw the same volume. A
        // second draw can reuse the first one's vertex range verbatim.
        if (primType == 3 && state.gouraud && state.stencil == StencilMode::Decrement &&
            !m_draws.empty() && m_draws.size() != secondStart && m_draws.size() != overlayStart) {
            const Draw& previous = m_draws.back();
            if (previous.kind == DrawKind::Vertices && !previous.indexCount && previous.topology == Topology::Triangles &&
                previous.state.stencil == StencilMode::Increment && previous.count == n &&
                !std::memcmp(m_vertices.data() + previous.first, v, n * sizeof(Vertex))) {
                Draw copy = previous;
                copy.state = state;
                m_draws.push_back(copy);
                return;
            }
        }
        Draw& d = begin(state, Topology::Triangles);
        if (primType == 3 && state.gouraud) {
            const size_t count = n - n % 3;
#ifndef __vita__
            d.quads = (!d.count || d.quads) && state.blend.enable && state.texture && WholeQuads(v, count);
#endif
            m_vertices.insert(m_vertices.end(), v, v + count);
            d.count += uint32_t(count);
        } else if (primType == 3) {
            for (size_t i = 0; i + 2 < n; i += 3) {
                push(d, flat(v[i], v[i + 2]));
                push(d, flat(v[i + 1], v[i + 2]));
                push(d, v[i + 2]);
            }
        } else {
            for (size_t i = 2; i < n; ++i) {
                const Vertex& a = primType == 4 ? v[i - 2] : v[0];
                push(d, flat(a, v[i]));
                push(d, flat(v[i - 1], v[i]));
                push(d, v[i]);
            }
        }
        return;
    }
    case 6: {  // sprite
        if (n < 2) return;
        Draw& d = begin(state, Topology::Triangles);
        for (size_t i = 0; i + 1 < n; i += 2) {
            const Vertex& a = v[i];
            const Vertex& b = v[i + 1];
            Vertex c[4];
            for (Vertex& x : c) x = b;  // colour, Z, fog of the second vertex
            c[0].x = a.x, c[0].y = a.y, c[0].s = a.s, c[0].t = a.t, c[0].q = a.q;
            c[1].x = b.x, c[1].y = a.y, c[1].s = b.s, c[1].t = a.t, c[1].q = a.q;
            c[2].x = a.x, c[2].y = b.y, c[2].s = a.s, c[2].t = b.t, c[2].q = a.q;
            c[3].x = b.x, c[3].y = b.y;
            push(d, c[0]), push(d, c[1]), push(d, c[2]);
            push(d, c[1]), push(d, c[3]), push(d, c[2]);
        }
        return;
    }
    default: return;  // points: not used by the game's 2D / effects paths
    }
}

size_t TextureStore::residentBytes() const {
    size_t bytes = 0;
    for (auto& image : m_images) {
        if (!image) continue;
        for (auto& level : image->levels) bytes += level.capacity() * sizeof(uint32_t);
#ifdef __vita__
        if (image->prepared) bytes += image->prepared->bytes.capacity();
        bytes += image->planes.capacity();
#endif
        if (image->compact)
            bytes += image->compact->bytes.capacity() + image->compact->palette.capacity() * sizeof(uint32_t);
    }
    return bytes;
}

void TextureStore::prepareUploads(bool allowMipPacking) {
    if (!m_finished) return;
    m_finished = false;
    std::vector<TextureImage*> todo;
    for (auto& image : m_images) {
        // A second import can finish before this image is drawn. If its
        // mip rows were released, the packed bytes are the only copy.
        if (!image || image->dynamic || image->levels.empty() || image->levels.front().empty()) continue;
#ifndef __vita__
        if (image->compact) continue;
#endif
#ifdef __vita__
        if (image->prepared) continue;
#endif
        if (!allowMipPacking && image->levels.size() > 1) continue;
        todo.push_back(image.get());
    }
    // Each image is packed on its own: the level's textures are split over the render threads (the first mission
    // frame waited for all of them on one: 70 ms for Chapter 4 on a desktop CPU).
    std::atomic<size_t> next{0};
    auto pack = [&] {
        for (size_t i; (i = next.fetch_add(1)) < todo.size();) {
            TextureImage& image = *todo[i];
            CompactTexture packed;
            packed.encode(image);
            if (packed.stride == 4) continue;
            image.compact = std::make_shared<CompactTexture>(std::move(packed));
            for (auto& level : image.levels) std::vector<uint32_t>().swap(level);
        }
    };
#ifdef __vita__
    pack();
#else
    std::vector<std::thread> helpers;
    for (unsigned t = 1; t < threadCount() && t < todo.size() / 8; ++t) helpers.emplace_back(pack);
    pack();
    for (auto& helper : helpers) helper.join();
#endif
#if defined(__GLIBC__)
    // Once per load, return idle pages from the large temporary import arrays.
    malloc_trim(0);
#endif
}

TextureId TextureStore::createPrepared(TextureImage image) {
    TextureId id;
    if (!image.compact || image.compact->stride == 4) {
        id = create(image.width, image.height, std::move(image.levels));
    } else {
        // Empty mip placeholders alone cannot identify an image.
        const auto& plan = *image.compact;
        for (size_t i = 0; i < m_images.size(); ++i) {
            auto& old = m_images[i];
            if (!old || old->dynamic || !old->compact || old->width != image.width ||
                old->height != image.height || old->levels.size() != image.levels.size()) continue;
            const auto& other = *old->compact;
            if (other.stride == plan.stride && other.palette == plan.palette && other.bytes == plan.bytes)
                return retain(TextureId(i + 1));
        }
        id = insert(image.width, image.height, std::move(image.levels), false);
    }
    if (id) m_images[id - 1]->compact = std::move(image.compact);
    return id;
}

TextureId TextureStore::create(int width, int height, std::vector<std::vector<uint32_t>> levels) {
    if (width <= 0 || height <= 0 || levels.empty() || levels[0].size() < size_t(width) * size_t(height)) return 0;
    // Both scene importers and the level UI can decode the same image.
    // Compare every mip before sharing. Dynamic images always own their data.
    for (size_t i = 0; i < m_images.size(); ++i) {
        auto& image = m_images[i];
        if (image && !image->dynamic && image->width == width && image->height == height && image->levels == levels) {
            ++image->owners;
            return TextureId(i + 1);
        }
    }
    return insert(width, height, std::move(levels), false);
}

TextureId TextureStore::insert(int width, int height, std::vector<std::vector<uint32_t>> levels, bool dynamic) {
    auto img = std::make_unique<TextureImage>();
    img->dynamic = dynamic;
    img->width = width;
    img->height = height;
    img->levels = std::move(levels);
    img->version = ++m_version;
    TextureId id;
    if (!m_free.empty()) {
        id = m_free.back();
        m_free.pop_back();
        m_images[id - 1] = std::move(img);
    } else {
        m_images.push_back(std::move(img));
        id = TextureId(m_images.size());
    }
    return id;
}

#ifdef __vita__
TextureId TextureStore::createPrepared(int width, int height, unsigned levels, PreparedTexture data) {
    auto id = insert(width, height, std::vector<std::vector<uint32_t>>(levels), false);
    m_images[id - 1]->prepared = std::make_shared<PreparedTexture>(std::move(data));
    return id;
}
#endif

#ifdef __vita__
TextureId TextureStore::createPlanes(int width, int height) {
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 || ((width | height) & 15)) return 0;
    const auto id = insert(width, height, {}, true);
    const size_t luma = size_t(width) * size_t(height);
    auto& planes = m_images[id - 1]->planes;
    planes.assign(luma * 3 / 2, 0x80);
    std::fill_n(planes.begin(), luma, uint8_t(16));  // black
    return id;
}

bool TextureStore::updatePlanes(TextureId id, const uint8_t* planes) {
    if (id == 0 || id > m_images.size() || !m_images[id - 1] || !planes) return false;
    TextureImage& img = *m_images[id - 1];
    if (img.planes.empty()) return false;
    std::copy_n(planes, img.planes.size(), img.planes.begin());
    img.version = ++m_version;
    return true;
}
#endif

TextureId TextureStore::retain(TextureId id) {
    if (!get(id)) return 0;
    ++m_images[id - 1]->owners;
    return id;
}

TextureId TextureStore::createDynamic(int width, int height) {
    if (width <= 0 || height <= 0) return 0;
    std::vector<std::vector<uint32_t>> levels(1);
    levels.front().resize(size_t(width) * size_t(height), 0x80000000u);
    return insert(width, height, std::move(levels), true);
}

void TextureStore::uploaded(TextureId id) {
    if (auto* image = get(id); image && !image->dynamic) {
        m_images[id - 1]->levels.clear();
        m_images[id - 1]->compact.reset();
#ifdef __vita__
        m_images[id - 1]->prepared.reset();
#endif
    }
}

bool TextureStore::update(TextureId id, const uint32_t* rgba, int stride) {
    if (id == 0 || id > m_images.size() || !m_images[id - 1] || !rgba) return false;
    TextureImage& img = *m_images[id - 1];
    if (!img.dynamic || img.levels.empty()) return false;
    if (stride <= 0) stride = img.width;
    std::vector<uint32_t>& l0 = img.levels[0];
    for (int y = 0; y < img.height; ++y)
        std::copy(rgba + size_t(y) * size_t(stride), rgba + size_t(y) * size_t(stride) + size_t(img.width), l0.begin() + size_t(y) * size_t(img.width));
    img.levels.resize(1);
    img.version = ++m_version;
    return true;
}

uint32_t* TextureStore::texels(TextureId id) {
    if (id == 0 || id > m_images.size() || !m_images[id - 1] || !m_images[id - 1]->dynamic ||
        m_images[id - 1]->levels.empty()) return nullptr;
    return m_images[id - 1]->levels[0].data();
}

void TextureStore::touch(TextureId id) {
    if (id && id <= m_images.size() && m_images[id - 1] && m_images[id - 1]->dynamic) m_images[id - 1]->version = ++m_version;
}

void TextureStore::destroy(TextureId id) {
    if (id == 0 || id > m_images.size() || !m_images[id - 1]) return;
    if (--m_images[id - 1]->owners) return;
    m_images[id - 1].reset();
    m_free.push_back(id);
    m_destroyed.push_back(id);
}

const TextureImage* TextureStore::get(TextureId id) const {
    return (id == 0 || id > m_images.size()) ? nullptr : m_images[id - 1].get();
}

std::vector<TextureId> TextureStore::takeDestroyed() {
    std::vector<TextureId> out;
    out.swap(m_destroyed);
    return out;
}

DrawState Display::defaults() {
    DrawState s;  // the whole frame as scissor, depth test always, nothing written to depth
    return s;
}

MeshBufferId MeshStore::create(std::vector<uint8_t> vertices, uint32_t stride, std::vector<uint32_t> indices) {
    if (vertices.empty() || stride == 0) return 0;
    auto b = std::make_unique<MeshBuffer>();
    b->vertices = std::move(vertices);
    b->stride = stride;
    b->indices = std::move(indices);
    return insert(std::move(b));
}

MeshBufferId MeshStore::createRigidBatch(std::vector<RigidMeshPart> parts) {
    if (parts.empty()) return 0;
    size_t count = 0;
    for (const auto& part : parts) {
        if (part.vertices.empty() || part.indices.empty() || part.vertices.size() > shortMeshLimit - count) return 0;
        count += part.vertices.size();
        for (size_t i = 0; i < part.vertices.size(); ++i) {
#ifdef __vita__
            if (i + 4 < part.vertices.size()) __builtin_prefetch(&part.vertices[i + 4].flags);
#endif
            if (part.vertices[i].flags & 0x300) return 0;
        }
        for (auto i : part.indices)
            if (i >= part.vertices.size()) return 0;
    }
    auto b = std::make_unique<MeshBuffer>();
    b->parts = std::move(parts);
    return insert(std::move(b));
}

MeshBufferId MeshStore::insert(std::unique_ptr<MeshBuffer> b) {
    MeshBufferId id;
    if (!m_free.empty()) {
        id = m_free.back();
        m_free.pop_back();
        m_buffers[id - 1] = std::move(b);
    } else {
        m_buffers.push_back(std::move(b));
        id = MeshBufferId(m_buffers.size());
    }
    return id;
}

void MeshStore::uploaded(MeshBufferId id) {
    if (!get(id)) return;
    auto& buffer = *m_buffers[id - 1];
    std::vector<RigidMeshPart>().swap(buffer.parts);
    std::vector<uint8_t>().swap(buffer.vertices);
    std::vector<uint32_t>().swap(buffer.indices);
}

void MeshStore::destroy(MeshBufferId id) {
    if (id == 0 || id > m_buffers.size() || !m_buffers[id - 1]) return;
    m_buffers[id - 1].reset();
    m_free.push_back(id);
    m_destroyed.push_back(id);
}

const MeshBuffer* MeshStore::get(MeshBufferId id) const {
    return (id == 0 || id > m_buffers.size()) ? nullptr : m_buffers[id - 1].get();
}

std::vector<MeshBufferId> MeshStore::takeDestroyed() {
    std::vector<MeshBufferId> out;
    out.swap(m_destroyed);
    return out;
}

void Display::BeginFrame() {
    m_building.clear();
    m_inFrame = true;
}

void Display::EndFrame(FrameOutput output) {
    if (!m_inFrame) return;
    m_building.setOutput(output);
    // BeginFrame clears the recycled list. Until then it supplies the previous pose.
    std::swap(m_shown, m_building);
    m_inFrame = false;
    ++m_serial;
}

void Display::LoadImage(TextureId texture, int x, int y, int w, int h) {
    const TextureImage* img = Textures().get(texture);
    if (!img) return;
    // the texels replace the pixels: decal with the texel's alpha, nearest (a transfer copies pixels), clamped, no
    // blending, nothing written to depth
    DrawState s = defaults();
    s.texture = texture;
    s.texFunc = TexFunc::Decal;
    s.texAlpha = true;
    s.sampler.wrapU = s.sampler.wrapV = Wrap::Clamp;
    Vertex v[2];
    v[0].x = float(x), v[0].y = float(y), v[0].s = 0, v[0].t = 0;
    v[1].x = float(x + w), v[1].y = float(y + h), v[1].s = 1, v[1].t = 1;
    m_building.add(s, PrimType::Sprites, v, 2);
}

TextureStore& Textures() {
    if (acquireStores) acquireStores();
    static TextureStore store;
    return store;
}

static MeshStore& MeshStoreInstance() {
    // never destroyed: meshes owned by objects with static storage (a scene kept in a global) are released during
    // exit, possibly after a function-local store would be gone
    static MeshStore* store = new MeshStore;
    return *store;
}

MeshStore& Meshes() {
    if (acquireStores) acquireStores();
    return MeshStoreInstance();
}

MeshStore& MeshesForCreate() {
    if (acquireStores && !createMeshesUnfenced) acquireStores();
    return MeshStoreInstance();
}

Display& GetDisplay() {
    static Display d;
    return d;
}

}  // namespace fsw::render
