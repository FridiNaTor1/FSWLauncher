#include "render/compact_texture.h"
#include "render/workers.h"
#include "render/mesh_batch.h"
#include "render/mesh_clip.h"
#include "render/pose_blend.h"

#include <cstring>
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include <algorithm>
#include <atomic>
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
           gouraud == o.gouraud && cull == o.cull && stencil == o.stencil && scissor == o.scissor && anchor == o.anchor && wide == o.wide;
}

// At a level boundary, keep both poses intact but drop unused capacity
// from the previous world's largest frames.
void DisplayList::trim() {
    m_vertices.shrink_to_fit();
    m_indices.shrink_to_fit();
    m_draws.shrink_to_fit();
    m_poses.shrink_to_fit();
    m_cameras.shrink_to_fit();
    m_particles.shrink_to_fit();
    m_meshUniforms.shrink_to_fit();
    m_tail.shrink_to_fit();
    m_pending.shrink_to_fit();
    m_banks.shrink_to_fit();
    m_bones.shrink_to_fit();
    m_pivots.shrink_to_fit();
    m_effects.shrink_to_fit();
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
}

void DisplayList::clear() {
    m_world = {};
    cinematicBorders = false;
    split = false;
    secondStart = overlayStart = size_t(-1);
    hudAspect = 0;
    m_vertices.clear();
    m_indices.clear();
    m_draws.clear();
    m_poses.clear();
    m_cameras.clear();
    m_particles.clear();
    m_vertexCamera = 0;
    m_meshUniforms.clear();
    m_tail.clear();
    m_pending.clear();
    m_banks.clear();
    m_bones.clear();
    m_pivots.clear();
    m_effects.clear();
    m_output = FrameOutput::Remap16;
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

int32_t DisplayList::addBones(const float (*bones)[16], int boneCount, const float (*bind)[16]) {
    const int32_t base = int32_t(m_bones.size() / 16);
#ifndef __vita__
    if (bind) {
        m_pivots.resize(base + boneCount);
        for (int i = 0; i < boneCount; ++i) {
            // Translation of inverse bind for an orthogonal basis.
            const auto m = scene::Mat4::FromFloats(bind[i]);
            const auto t = m.Translation();
            m_pivots[base + i] = {-Dot(t, m.Row(0)), -Dot(t, m.Row(1)), -Dot(t, m.Row(2))};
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
    if (id.scene && m_draws.size() < overlayStart) m_poses.push_back({id, index, viewIndex()});
#endif
    return index;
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

uint16_t DisplayList::useCamera(const void* scene, const float (&view)[4][4], const float (&proj)[4][4],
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

void DisplayList::recordParticle(uint32_t first, uint32_t count, uint32_t slot, uint32_t sequence, float age) {
    if (m_draws.empty() || !m_draws.back().camera || m_draws.back().camera > m_cameras.size()) return;
    if (first > m_vertices.size() || count > m_vertices.size() - first) return;
    m_particles.push_back({first, count, slot, sequence, age, m_draws.back().camera});
}

void DisplayList::writePose(MeshUniforms* uniforms, float* bones, const DisplayList* previous, float fraction,
                            Vertex* vertices) const {
    meshUniforms();
    if (!m_meshUniforms.empty()) std::memcpy(uniforms, m_meshUniforms.data(), m_meshUniforms.size() * sizeof(MeshUniforms));
    if (!m_bones.empty()) std::memcpy(bones, m_bones.data(), m_bones.size() * sizeof(float));
    if (fraction >= 1 || !previous || split != previous->split || (split && splitLayout != previous->splitLayout)) return;

    // The cameras: each matched with the previous list's camera of the same scene and view (the n-th of them, a
    // scene may draw with a changed far plane in between: the sky)
    thread_local std::vector<blend::CameraStep> steps;
    steps.assign(m_cameras.size(), {});
    thread_local std::vector<const ViewCamera*> oldCameras;
    oldCameras.assign(m_cameras.size(), nullptr);
    for (size_t i = 0; i < m_cameras.size(); ++i) {
        const ViewCamera& c = m_cameras[i];
        int ordinal = 0;
        for (size_t j = 0; j < i; ++j) ordinal += m_cameras[j].scene == c.scene && m_cameras[j].view == c.view;
        for (const ViewCamera& o : previous->m_cameras) {
            if (o.scene != c.scene || o.view != c.view || ordinal-- > 0) continue;
            oldCameras[i] = &o;
            steps[i] = blend::StepCamera(o.viewMatrix, o.proj, c.viewMatrix, c.proj, o.cuts != c.cuts, fraction);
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

    auto key = [](const Pose& p, const MeshUniforms& u) {
        return std::tuple{reinterpret_cast<uintptr_t>(p.id.scene), p.view, p.id.node, p.id.primitive,
                          p.id.geometry, p.id.boneCount, u.mode[0], u.mode[1]};
    };
    using Key = decltype(key(Pose{}, MeshUniforms{}));
    // Reuse one flat index on the presentation thread. Store indices only,
    // so recycling either list cannot leave a reference to an old pose.
    using Entry = std::pair<Key, uint32_t>;
    thread_local std::vector<Entry> history;
    history.clear();
    history.reserve(previous->m_poses.size());
    previous->meshUniforms();
    for (const auto& p : previous->m_poses)
        if (p.id.stable) history.emplace_back(key(p, previous->m_meshUniforms[p.uniform]), p.uniform);
    std::sort(history.begin(), history.end());
    auto lerp = [fraction](float a, float b) { return a + (b - a) * fraction; };
    for (const auto& p : m_poses) {
        const auto& current = m_meshUniforms[p.uniform];
        auto& out = uniforms[p.uniform];
        const blend::CameraStep* step = stepOf(p.id.camera);
        if (step && !step->valid) continue;  // the camera cut: the newest tick as it is
        const auto id = key(p, current);
        const auto it = p.id.stable ? std::lower_bound(history.begin(), history.end(), Entry{id, 0}) : history.end();
        const MeshUniforms* old = it != history.end() && it->first == id ? &previous->m_meshUniforms[it->second] : nullptr;
        // One batched primitive may be split into several index runs. A
        // repeated key is unambiguous if they all refer to the same palette.
        if (old) {
            for (auto next = it + 1; next != history.end() && next->first == id; ++next) {
                if (!p.id.boneCount || previous->m_meshUniforms[next->second].mode[3] != old->mode[3]) {
                    old = nullptr;
                    break;
                }
            }
        }
        // Several material passes may share one palette. Always read the original input.
        const size_t a = old ? size_t(old->mode[3]) * 16 : 0, b = size_t(current.mode[3]) * 16;
        const size_t count = size_t(p.id.boneCount) * 16;
        const bool bonesOk = count && a <= previous->m_bones.size() && count <= previous->m_bones.size() - a &&
                             b <= m_bones.size() && count <= m_bones.size() - b;
        bool jumped = false;
        if (old && step) {
            // a jump (a teleport, a respawn) shows the newest pose at once: skinned meshes by their first bone
            // (world space), the others by their origin
            double from[3], to[3];
            if (count) {
                if (!bonesOk) continue;
                const auto pivot = b / 16 < m_pivots.size() ? m_pivots[b / 16] : Pivot{};
                const scene::Vec3 joint{pivot.x, pivot.y, pivot.z};
                const auto start = TransformPoint(joint, scene::Mat4::FromFloats(&previous->m_bones[a]));
                const auto end = TransformPoint(joint, scene::Mat4::FromFloats(&m_bones[b]));
                from[0] = start.x, from[1] = start.y, from[2] = start.z;
                to[0] = end.x, to[1] = end.y, to[2] = end.z;
            } else {
                const double p0[3] = {old->modelView[3][0], old->modelView[3][1], old->modelView[3][2]};
                const double p1[3] = {current.modelView[3][0], current.modelView[3][1], current.modelView[3][2]};
                blend::Point(from, p0, step->inversePrevious);
                blend::Point(to, p1, step->inverseView);
            }
            jumped = blend::Distance(from, to) > blend::kJumpDistance;
        }
        if (!old || jumped) {
            if (step) viewThrough(*step, m_cameras[p.id.camera - 1u], current, out);
            continue;
        }
        if (step) {
            // Recover the world transforms first. In particular a weapon's
            // origin must follow the same camera and time as its owner's hand.
            blend::M4 before, after, mv;
            blend::LoadAffine(before, old->modelView);
            blend::LoadAffine(after, current.modelView);
            blend::Mul(before, before, step->inversePrevious);
            blend::Mul(after, after, step->inverseView);
            blend::Load(mv, blend::Pose(blend::ToPose(before), blend::ToPose(after), fraction).m);
            blend::Mul(mv, mv, step->view);
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 3; ++c) out.modelView[r][c] = float(mv[r][c]);
        } else {
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c) out.modelView[r][c] = lerp(old->modelView[r][c], current.modelView[r][c]);
        }
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) out.proj[r][c] = lerp(old->proj[r][c], current.proj[r][c]);
        if (!bonesOk) continue;
        for (size_t i = 0; i < count; i += 16) {
            const size_t joint = (b + i) / 16;
            const Pivot p0 = joint < m_pivots.size() ? m_pivots[joint] : Pivot{};
            const auto bone = blend::Pose(scene::Mat4::FromFloats(&previous->m_bones[a+i]),
                                          scene::Mat4::FromFloats(&m_bones[b+i]), fraction, {p0.x, p0.y, p0.z});
            std::memcpy(bones + b + i, bone.m, sizeof bone.m);
        }
    }

    // The vertex draws projected on the CPU: their vertices through the blended camera (each vertex once: a
    // repeated draw shares its range)
    if (!vertices || m_cameras.empty()) return;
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
    // A reused pool slot (new sequence or restarted lifetime) has no history.
    if (!m_particles.empty() && !previous->m_particles.empty()) {
        thread_local std::vector<const ParticlePose*> bySlot;
        thread_local std::vector<FrameMatrix> oldFrames;
        thread_local std::vector<uint8_t> oldValid;
        bySlot.clear();
        oldFrames.resize(steps.size());
        oldValid.assign(steps.size(), 2);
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
            if (!old || old->sequence != p.sequence || old->age > p.age || old->count != p.count ||
                &previous->m_cameras[old->camera-1] != oldCameras[c]) continue;
            if (oldValid[c] == 2) {
                auto from = steps[c];
                blend::Mul(from.correction, from.inversePrevious, from.view);
                oldValid[c] = blend::FrameCorrection(oldFrames[c].m, from, oldCameras[c]->proj, frameX, frameY);
                frameValid[c] = blend::FrameCorrection(frames[c].m, steps[c], m_cameras[c].proj, frameX, frameY);
            }
            if (!oldValid[c] || !frameValid[c]) continue;
            for (size_t j = 0; j < p.count; ++j) {
                const Vertex a = project(previous->m_vertices[old->first+j], oldFrames[c].m);
                const Vertex b = project(m_vertices[p.first+j], frames[c].m);
                Vertex& v = vertices[p.first+j];
                v.x = lerp(a.x, b.x), v.y = lerp(a.y, b.y), v.z = lerp(a.z, b.z), v.w = lerp(a.w, b.w);
                done[p.first+j] = 1;
            }
        }
    }
    for (const Draw& d : m_draws) {
        if (d.kind != DrawKind::Vertices || !d.camera || d.camera > m_cameras.size()) continue;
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

void DisplayList::addMeshDraw(const DrawState& state, const MeshDrawRef& ref) {
    if (!ref.geometry || ref.indexCount == 0 || ref.uniform >= uniformCount()) return;
    // Adjacent triangle runs may share one indexed draw. Preserve view
    // boundaries and the ordering of the two alpha-test passes.
    if (!m_draws.empty() && m_draws.size() != secondStart && m_draws.size() != overlayStart) {
        Draw& last = m_draws.back();
        auto& prev = last.mesh;
        if (last.kind == DrawKind::Mesh && prev.uniform == ref.uniform && prev.layer == ref.layer &&
            prev.geometry == ref.geometry &&
            prev.colours == ref.colours && uint64_t(prev.firstIndex) + prev.indexCount == ref.firstIndex &&
            prev.indexCount % 3 == 0 && ref.indexCount <= UINT32_MAX - prev.indexCount && last.state == state &&
            PlanAlphaTest(state.alphaTest, state.alphaFail, state.depthWrite, state.colourMask & 8).passes == 1) {
            prev.indexCount += ref.indexCount;
            prev.objects = std::max(prev.objects, ref.objects);
            return;
        }
    }
    Draw d;
    d.state = state;
    d.kind = DrawKind::Mesh;
    d.mesh = ref;
    m_draws.push_back(d);
}

bool DisplayList::extendMeshDraw(const DrawState& state, const MeshDrawRef& ref, MeshBufferId repeatGeometry,
                                 MeshBufferId repeatColours, uint32_t limit) {
    if (m_draws.empty() || m_draws.size() == secondStart || m_draws.size() == overlayStart ||
        (m_world && m_draws.size() == m_worldStart) || !repeatGeometry || !repeatColours || ref.firstIndex ||
        !ref.indexCount || ref.layer || ref.objects != 1)
        return false;
    Draw& last = m_draws.back();
    auto& prev = last.mesh;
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
    if (PlanAlphaTest(state.alphaTest, state.alphaFail, state.depthWrite, state.colourMask & 8).passes != 1)
        return false;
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
    if (!ref.geometry || ref.indexCount == 0) return;
    Draw d;
    d.state = state;
    d.kind = DrawKind::Mesh;
    d.mesh = ref;
    d.mesh.uniform = addMeshUniforms(u);
    if (bones && boneCount > 0)
        (m_pending.empty() ? m_meshUniforms : m_tail).back().mode[3] = addBones(bones, boneCount);
    m_draws.push_back(d);
}

void DisplayList::addIndexed(const DrawState& state, const Vertex* v, size_t n, const uint16_t* indices, size_t m) {
    if (!n || n > 65536 || m < 3) return;
    Draw d;
    d.state = state;
    d.topology = Topology::Triangles;
    d.camera = m_vertexCamera;
    d.first = uint32_t(m_vertices.size());
    d.count = uint32_t(n);
    d.firstIndex = uint32_t(m_indices.size());
    d.indexCount = uint32_t(m - m % 3);
    m_vertices.insert(m_vertices.end(), v, v + n);
    m_indices.insert(m_indices.end(), indices, indices + d.indexCount);
    m_draws.push_back(d);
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
        if (!image || image->dynamic || image->levels.empty() || image->compact) continue;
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
    if (!img.dynamic) return false;
    if (stride <= 0) stride = img.width;
    std::vector<uint32_t>& l0 = img.levels[0];
    for (int y = 0; y < img.height; ++y)
        std::copy(rgba + size_t(y) * size_t(stride), rgba + size_t(y) * size_t(stride) + size_t(img.width), l0.begin() + size_t(y) * size_t(img.width));
    img.levels.resize(1);
    img.version = ++m_version;
    return true;
}

uint32_t* TextureStore::texels(TextureId id) {
    if (id == 0 || id > m_images.size() || !m_images[id - 1] || !m_images[id - 1]->dynamic) return nullptr;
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
