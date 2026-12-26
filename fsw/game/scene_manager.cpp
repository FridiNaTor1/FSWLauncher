#include "game/scene_manager.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

#include "game/physics.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "mmi/trig.h"

namespace fsw::game {

namespace {
// g_ForceSunLight 0x4fda58: two object names that always get flag 0x20
constexpr uint32_t kForceSunLight[2] = {0x90b723e4u, 0x170887c3u};
// DAT_0070e104: FLT_MAX, the position of objects added with flag 4
constexpr float kNoPosition = std::numeric_limits<float>::max();
bool PrefixNoCase(const char* s, const char* prefix, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
        if (lower(s[i]) != lower(prefix[i])) return false;
        if (!s[i]) return false;
    }
    return true;
}
float Bits(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
}  // namespace

CSceneManager* CSceneManager::Get() {
    static CSceneManager s;
    return &s;
}

namespace {
uint32_t sLightGeneration = 1;  // changes whenever the lights are deleted wholesale (Reset, the manager's end)
}  // namespace

uint32_t CSceneManager::LightGeneration() { return sLightGeneration; }

CSceneManager::~CSceneManager() {
    ++sLightGeneration;
    for (CSceneLight* l : m_lights) delete l;
}

void CSceneManager::Reset() {
    ++sLightGeneration;
    for (CSceneLight* l : m_lights) delete l;
    m_lights.clear();
    m_blocks.clear();
    m_detail.clear();
    m_freeClones.clear();
    m_list.clear(), m_dynamic.clear(), m_lod.clear();
    m_worldRoot = -1;
    m_tree = CLightTree();
    m_setIndex = 0;
    m_world = nullptr;
    occlusionColour = 0xff000000;
    allLods = farLods = false;
    sunColour = sunDirection = ambient = scene::Vec3{};
}

void CSceneManager::Setup(ZeroWorld& w) {
    // XBVideo::SetAmbient(0x3dca03c5 x 3), SetSun(+0x70, (0x3f06975b, 0xbf300a68, 0x3f002edc))
    ambient = {Bits(0x3dca03c5u), Bits(0x3dca03c5u), Bits(0x3dca03c5u)};
    sunColour = {Bits(0x3ee518b1u), Bits(0x3ee6b50bu), Bits(0x3ece7ba2u)};
    sunDirection = {Bits(0x3f06975bu), Bits(0xbf300a68u), Bits(0x3f002edcu)};
    scene::Scene& sc = w.Scene();
    sc.ambient = ambient;
    sc.sunDirection = sunDirection;
    sc.renderFlags = 0xffff;
}

// SetupLighting 0x16b780 -> CreateLight types 4 and 2
void CSceneManager::SetupLighting(ZeroWorld& w, const scene::Vec3& amb, const scene::Vec3& sun, const scene::Vec3& dir) {
    ambient = amb;
    const scene::Vec3 n = scene::Normalize(dir);
    sunColour = sun * 0.7f;
    sunDirection = n;
    scene::Scene& sc = w.Scene();
    sc.ambient = amb;
    sc.sunDirection = n;
    sc.sun2xColour = sun * 2.0f;  // g_PS2sun2xColor (VU0 vmulbc by 2.0)
    // the default lighting sets: XBVideo::SetAmbient / SetSun write sets 0 and 1 (video+0x1e0 + i * 0x24, +0x14)
    // (video+0x1e0: 0x200 sets)
    if (sc.lightingSets.size() < 0x200) sc.lightingSets.resize(0x200);
    sc.lightingSets[0].count = 0;
    sc.lightingSets[0].sun = amb;
    sc.lightingSets[1].count = 0;
    sc.lightingSets[1].sun = sunColour;
    sc.TrackPrimitiveLights();
}

void CSceneManager::AddSceneObject(ZeroWorld& w, int node, uint32_t flags) {
    const uint32_t name = w.NodeAt(node).nameCrc;
    if (name == kForceSunLight[0] || name == kForceSunLight[1]) flags |= 0x20;
    LitObject o;
    o.node = node;
    o.flags = flags & ~0x700u;
    o.lighting = 0;
    if (!(flags & 4)) o.position = w.World(node).Translation();
    else o.position = {kNoPosition, kNoPosition, kNoPosition};
    // (ScanForShadowVolumes: the stencil shadow pass is a renderer gap; CreateBound for flag 2: occlusion bounds)
    m_list.insert(m_list.begin(), o);
}

// 0x1a7ab8 marks the LitObject removed (+0x40 bit 10) and drops it from this frame's list; the port erases it.
bool CSceneManager::RemoveObject(ZeroWorld& w, int node) {
    if (!std::erase_if(m_list, [node](const LitObject& o) { return o.node == node; })) return false;
    m_dynamic.clear();
    SyncScene(w);
    return true;
}

// CProjectile::~CProjectile 0x192c50 removes its scene entry. ZeroWorld
// keeps stable node indices, so reuse that clone on the next matching toss.
int CSceneManager::AcquireClone(ZeroWorld& w, int model) {
    auto& list = m_freeClones[model];
    if (list.empty()) {
        const int node = w.Clone(model);
        w.PostProcess(node, model);
        return node;
    }
    const int node = list.back();
    list.pop_back();
    return node;
}

void CSceneManager::ReleaseClone(ZeroWorld& w, int model, int node) {
    if (!std::erase_if(m_list, [node](const LitObject& o) { return o.node == node; })) return;
    m_dynamic.clear();
    w.NodeAt(node).flags |= 2;
    m_freeClones[model].push_back(node);
    w.Scene().Forget(node);
    SyncScene(w);
}

void CSceneManager::ReturnClone(ZeroWorld& w, int model, int node, bool goesOn) {
    w.Detach(node);
    w.NodeAt(node).flags |= 2;
    m_freeClones[model].push_back(node);
    if (!goesOn) w.Scene().Forget(node);
}

bool CSceneManager::InitBlock(ZeroWorld& w, const char* name, float f) {
    const size_t n = std::strlen(name);
    for (const LitObject& o : m_list) {
        const char* s = InvertStrID(w.NodeAt(o.node).nameCrc);
        if (!s || !PrefixNoCase(s, name, n) || s[n] != '|') continue;
        const auto it = m_lod.find(o.node);
        if (it == m_lod.end()) return false;  // not a CLODObject
        it->second.range = f;
        if (it->second.block >= 0) m_blocks[size_t(it->second.block)].range = f;
        return true;
    }
    return false;
}

float CSceneManager::BlockValue(int node) const {
    const auto it = m_lod.find(node);
    return it == m_lod.end() ? 0.0f : it->second.range;
}

// PC FindLODObject 0x10045b60 matches the final component. Keep the
// alternate under its original parent for transforms, submit it separately.
void CSceneManager::CollectDetail(ZeroWorld& w, int root) {
    auto component = [&](int node) {
        const char* name = InvertStrID(w.NodeAt(node).nameCrc);
        if (!name) return "";
        const char* sep = std::strrchr(name, '|');
        return sep ? sep + 1 : name;
    };
    auto visit = [&](auto&& self, int node, int block, int owner) -> void {
        const char* name = component(node);
        if (owner >= 0 && PrefixNoCase(name, "LOD_", 4)) {
            w.NodeAt(m_detail[size_t(owner)]).distantNode = node;
            w.NodeAt(node).distantOnly = true;
            return;
        }
        if (node == block || PrefixNoCase(name, "prp_", 4)) {
            owner = int(m_detail.size());
            m_detail.push_back(node);
        }
        for (int c = w.NodeAt(node).child; c >= 0; c = w.NodeAt(c).sibling) self(self, c, block, owner);
    };
    for (int c = w.NodeAt(root).child; c >= 0; c = w.NodeAt(c).sibling)
        if (auto it = m_lod.find(c); it != m_lod.end()) {
            const size_t first = m_detail.size();
            visit(visit, c, c, -1);
            it->second.block = int(m_blocks.size());
            m_blocks.push_back({c, first, m_detail.size(), it->second.range});
        }
}

// CLODObject::Update 0x10045bd0. Depth is along camera X, not radial.
// The constructor's DAT_106d9c50 is 45 m before block overrides.
void CSceneManager::UpdateDetail(ZeroWorld& w, const scene::Mat4& camera, float zoom, bool high) const {
    const auto& objects = w.Scene().objects;
    for (const auto& block : m_blocks) {
        // Only submission consumes detailAlpha. A culled block discards
        // its entire subtree. Recompute it on the first visible tick.
        if (size_t(block.object) < objects.size() && objects[block.object].node == block.root &&
            !objects[block.object].visible) continue;
        const float range = (block.range > 0 ? block.range : 45.f) * zoom * (high ? 1.f : .5f);
        for (size_t i = block.first; i < block.end; ++i) {
            const int node = m_detail[i];
            auto& n = w.NodeAt(node);
            if (node == block.root && n.distantNode < 0) continue;
            const float depth = scene::Dot(camera.Row(0), w.World(node).Translation() - camera.Translation());
            const float delta = depth - n.radius - range;
            n.detailAlpha = depth < -n.radius ? 0.f : std::clamp(1.f - delta * .1f, 0.f, 1.f);
        }
    }
}

void CSceneManager::SetActive(ZeroWorld& w, int node, bool active) {
    for (size_t i = 0; i < m_list.size(); ++i) {
        LitObject& o = m_list[i];
        if (o.node != node) continue;
        o.flags = active ? o.flags & ~1u : o.flags | 1u;
        // UpdateObjects tests this bit before culling. Keep its render copy
        // current between SyncScene calls, even when the cinematic forces
        // full alpha after a seat event has deactivated the soldier.
        auto& objects = w.Scene().objects;
        if (i < objects.size() && objects[i].node == node) objects[i].active = active;
        return;
    }
}

void CSceneManager::SyncScene(ZeroWorld& w) {
    scene::Scene& sc = w.Scene();
    sc.objects.clear();
    for (auto& block : m_blocks) block.object = -1;
    for (const LitObject& o : m_list) {
        const int index = sc.AddObject(o.node, o.lighting);
        const auto it = m_lod.find(o.node);
        if (it != m_lod.end() && it->second.block >= 0) m_blocks[size_t(it->second.block)].object = index;
        sc.objects.back().active = !(o.flags & 1);  // (UpdateObjects: flag 0x401 skipped)
        sc.objects.back().alwaysVisible = (o.flags & 0x10) != 0;  // (UpdateObjects: no sphere test)
    }
}

// ---- lights

bool CSceneLight::Update(ZeroWorld* w, float dt) {
    if (object >= 0 && w) {
        const scene::Mat4& m = w->World(object);
        pos = scene::TransformVector(place, m) + m.Translation();
    } else if (setPos) {
        pos = place;
        setPos = false;
    }
    if (0.0f < life) {
        const float q = time / life;
        radius = (1.0f - q * q) * maxRadius;
        if (radius < 0.01f) radius = 0.01f;
    } else if (setRadius) {
        radius = maxRadius;
        setRadius = false;
    }
    time += dt;
    if (anim == 1) AnimFire();
    else if (anim == 2) AnimBroken();
    if (life <= 0.0f) return 1 < refs;
    return time < life || 1 < refs;
}

// 0x1a24c8: s1 = sin(t x 4.712394); s2 = cos(2 t (s1 + 1) x 0.5 x 0.5 x 0.8 x r + 0.5) (r: the effects stream);
// s3 = sin(t x 7.5 x 3.141596); k = s2 x 0.4 + 0.53 + s3 x 0.07: colour = c1 x (1 - k) + c2 x k
void CSceneLight::AnimFire() {
    float s1, c;
    MMI::Vu0SinCos(time * 4.712394f, &s1, &c);
    const float r = CRandomManager::Get()->GetEffectsRand()->GetRandFloat();
    float s, c2v;
    MMI::Vu0SinCos((time + time) * ((s1 + 1.0f) * 0.5f * 0.5f * 0.8f * r + 0.5f), &s, &c2v);
    float s3;
    MMI::Vu0SinCos(time * 7.5f * 3.141596f, &s3, &c);
    const float k = c2v * 0.4f + 0.53000003f + s3 * 0.07f, j = 1.0f - k;
    for (int i = 0; i < 4; ++i) colour[i] = c1[i] * j + c2[i] * k;
}

// 0x1a2420: one effects random; above 0.97 the second colour, else the first
void CSceneLight::AnimBroken() {
    const float r = CRandomManager::Get()->GetEffectsRand()->GetRandFloat();
    const float* c = 0.97f < r ? c2 : c1;
    for (int i = 0; i < 4; ++i) colour[i] = c[i];
}

bool CLightTree::CollectSphere(const scene::Vec3& c, float r, std::vector<std::pair<int, int>>* prims) const {
    if (!Loaded()) return false;
    return Collect(0, c, r, prims);
}

bool CLightTree::Collect(int node, const scene::Vec3& c, float r, std::vector<std::pair<int, int>>* prims) const {
    if (node < 0 || size_t(node) >= m_tree->nodes.size()) return false;
    const LevelLightTree::Node& n = m_tree->nodes[size_t(node)];
    if (!n.leaf) {
        const float v = n.axisX ? c.x : c.z;
        bool any = false;
        if (v - r < n.split) any = Collect(n.child[0], c, r, prims);
        if (n.split < v + r) any = Collect(n.child[1], c, r, prims) || any;
        return any;
    }
    for (int si : n.segments) {
        if (si < 0 || size_t(si) >= m_tree->segments.size()) continue;
        const LevelLightTree::Segment& g = m_tree->segments[size_t(si)];
        if (g.mesh < 0) continue;
        // (the descriptor's bit 31 marks it collected until CLightTree::CollectSphere clears the marks again)
        const std::pair<int, int> key{g.mesh, g.prim};
        bool seen = false;
        for (const auto& p : *prims) seen = seen || p == key;
        if (seen) continue;
        if (c.x - r <= g.max.x && g.min.x <= c.x + r && c.z - r <= g.max.z && g.min.z <= c.z + r &&
            c.y - r <= g.max.y && g.min.y <= c.y + r)
            prims->push_back(key);
    }
    return !n.segments.empty();
}

CSceneLight* CSceneManager::CreateLight(const float colour[4], int object, const scene::Vec3& pos, float radius,
                                        float life) {
    CSceneLight* l = new CSceneLight;
    l->place = pos;
    l->maxRadius = radius;
    l->object = object;
    l->life = life;
    for (int i = 0; i < 4; ++i) l->colour[i] = l->c1[i] = colour[i];
    l->Update(object >= 0 ? m_world : nullptr, 0.0f);
    m_lights.push_back(l);
    return l;
}

CSceneLight* CSceneManager::CreateDynamicLight(const float colour[4], const scene::Vec3& pos, float radius, float life) {
    CSceneLight* l = CreateLight(colour, -1, pos, radius, life);
    l->tree = l->objects = true;
    return l;
}

CSceneLight* CSceneManager::CreateStaticLight(const float colour[4], const scene::Vec3& pos, float radius) {
    CSceneLight* l = CreateLight(colour, -1, pos, radius, -1.0f);
    l->tree = false, l->objects = true;
    return l;
}

CSceneLight* CSceneManager::CreateAnimLight(int anim, const float c1[4], const float c2[4], const scene::Vec3& pos,
                                            float radius, float life) {
    CSceneLight* l = CreateDynamicLight(c1, pos, radius, life);
    for (int i = 0; i < 4; ++i) l->c1[i] = c1[i], l->c2[i] = c2[i];
    l->anim = anim;
    return l;
}

void CSceneManager::Release(CSceneLight* l) {
    if (l && --l->refs < 1) delete l;
}

void CSceneManager::Restart(CSceneLight* l, const scene::Vec3& pos) {
    if (!l) return;
    l->place = pos;
    l->time = 0.0f;
    l->setPos = true;
}

int CSceneManager::SubmitLighting(ZeroWorld& w) {
    std::vector<scene::LightingSet>& sets = w.Scene().lightingSets;
    if (sets.size() < 0x200) sets.resize(0x200);
    if (++m_setIndex == 0x200) m_setIndex = 0;
    sets[size_t(m_setIndex)].count = 0;
    return m_setIndex;
}

void CSceneManager::UpdateLighting(ZeroWorld& w, float dt) {
    m_world = &w;
    UpdateObjects(w, dt);
    UpdateLights(w, dt);
}

void CSceneManager::AgeLights(ZeroWorld& w, float dt) {
    m_world = &w;
    m_sunRest *= 1.0f - dt * 0.8f;
    for (size_t i = 0; i < m_lights.size();) {
        CSceneLight* l = m_lights[i];
        if (l->Update(&w, dt)) {
            ++i;
            continue;
        }
        m_lights.erase(m_lights.begin() + std::ptrdiff_t(i));
        Release(l);
    }
}

void CSceneManager::UpdateObjects(ZeroWorld& w, float dt) {
    scene::Scene& sc = w.Scene();
    m_dynamic.clear();
    if (sc.objects.size() != m_list.size()) return;
    const float rest = std::exchange(m_sunRest, 1.0f);
    for (size_t i = 0; i < m_list.size(); ++i) {
        LitObject& o = m_list[i];
        const scene::SceneObject& so = sc.objects[i];
        if (o.flags & 0x401) continue;
        if (w.NodeAt(o.node).flags & 2) {  // hidden
            o.flags &= ~0x900u;
            continue;
        }
        const uint32_t was = o.flags;
        o.flags &= ~0x900u;
        // (culled: only the objects whose shadow is visible go on with 0x800, IsShadowsVisible; the scene does not
        // draw shadows of culled objects, so they stay out here)
        if (!so.visible) continue;
        o.flags |= 0x100;
        if ((o.flags & 0x104) != 0x104 || (o.flags & 0x20)) {
            o.sun = sunColour;
            o.lighting = 1;
            if ((o.flags & 0x104) != 0x104) continue;
            m_dynamic.push_back(int(i));
            continue;
        }
        const scene::Vec3 at = w.World(o.node).Translation();
        const scene::Vec3 d = o.position - at;
        if (0.01f < d.x * d.x + d.y * d.y + d.z * d.z) {
            const scene::Vec3 from{at.x + 0.0f, at.y + 1.5f, at.z + 0.0f};
            const scene::Vec3 to = from + sunDirection * -40.0f;
            if (CHavokUtils::CastRay(from, to, nullptr, nullptr, nullptr, nullptr, 1)) o.flags |= 0x200;
            else o.flags &= ~0x200u;
            o.position = at;
        }
        const bool shadow = (o.flags & 0x200) != 0;
        const scene::Vec3 target = shadow ? ambient : sunColour;
        uint16_t set = 3;
        if (!(was & 0x100)) {
            o.sun = target;
            set = shadow ? 0 : 1;
        } else {
            float k = dt * 0.8f, j = 1.0f - k;
            if (rest != 1.0f) j *= rest, k = 1.0f - j;
            o.sun = o.sun * j + target * k;
            if (shadow) {
                if (o.sun.x - 0.001f < ambient.x && o.sun.y - 0.001f < ambient.y && o.sun.z - 0.001f < ambient.z) {
                    o.sun = ambient;
                    set = 0;
                }
            } else if (sunColour.x < o.sun.x + 0.001f && !(o.sun.y + 0.001f <= sunColour.y) &&
                       sunColour.z < o.sun.z + 0.001f) {
                o.sun = sunColour;
                set = 1;
            }
        }
        o.lighting = set;
        m_dynamic.push_back(int(i));
    }
    for (size_t i = 0; i < m_list.size(); ++i) {
        sc.objects[i].lighting = m_list[i].lighting;
        sc.objects[i].sunColour = m_list[i].sun;
    }
}

void CSceneManager::UpdateLights(ZeroWorld& w, float dt) {
    scene::Scene& sc = w.Scene();
    std::vector<scene::LightingSet>& sets = sc.lightingSets;
    if (sets.size() < 0x200) sets.resize(0x200);
    m_setIndex = 2;
    SubmitLighting(w);  // SubmitDefaultLighting (the defaults were just emptied)
    const bool inList = sc.objects.size() == m_list.size();
    for (int i : m_dynamic) {
        LitObject& o = m_list[size_t(i)];
        if (o.lighting != 3) continue;
        const int s = SubmitLighting(w);
        sets[size_t(s)].sun = o.sun;
        o.lighting = uint16_t(s);
        if (inList) sc.objects[size_t(i)].lighting = o.lighting;
    }
    auto addLight = [&sets](int s, const CSceneLight* l) {
        scene::LightingSet& ls = sets[size_t(s)];
        if (ls.count == 4) return;
        ls.pointPos[ls.count] = l->pos;
        ls.pointColour[ls.count] = {l->colour[0], l->colour[1], l->colour[2]};
        ++ls.count;
    };
    auto& prims = m_litPrims;
    for (size_t li = 0; li < m_lights.size();) {
        CSceneLight* l = m_lights[li];
        if (!l->Update(&w, dt)) {
            m_lights.erase(m_lights.begin() + std::ptrdiff_t(li));
            Release(l);
            continue;
        }
        ++li;
        if (l->radius <= 0.1f) continue;
        if (l->tree) {
            prims.clear();
            if (m_tree.CollectSphere(l->pos, l->radius, &prims)) {
                for (const auto& [mi, pi] : prims) {
                    if (mi < 0 || size_t(mi) >= sc.meshes.size() || pi < 0 || size_t(pi) >= sc.meshes[size_t(mi)].prims.size())
                        continue;
                    scene::Primitive& p = sc.meshes[size_t(mi)].prims[size_t(pi)];
                    if (p.lighting <= 1) {
                        if (m_setIndex >= 0x1ff) continue;
                        const int s = SubmitLighting(w);
                        sc.SetPrimitiveLight(size_t(mi), size_t(pi), uint16_t(s));
                        sets[size_t(s)].sun = sunColour;  // (video+0x108)
                    }
                    addLight(p.lighting, l);
                }
            }
        }
        if (l->objects) {
            for (int i : m_dynamic) {
                LitObject& o = m_list[size_t(i)];
                const scene::Node& n = w.NodeAt(o.node);
                if ((n.flags & (2 | 9)) || (inList && !sc.objects[size_t(i)].visible)) continue;
                if (m_setIndex >= 0x1ff) continue;
                const scene::Vec3 d = w.World(o.node).Translation() - l->pos;
                const float rr = n.radius + l->radius;
                if (!(d.x * d.x + d.y * d.y + d.z * d.z <= rr * rr)) continue;
                if (o.lighting < 2) {
                    const int s = SubmitLighting(w);
                    o.lighting = uint16_t(s);
                    sets[size_t(s)].sun = o.sun;
                    if (inList) sc.objects[size_t(i)].lighting = o.lighting;
                }
                addLight(o.lighting, l);
            }
        }
    }
}

}  // namespace fsw::game
