#include "effects/particle_render.h"

#include <array>
#include <cmath>

#include "mmi/trig.h"
#include "zero/random.h"

namespace fsw::effects {

using scene::ImmediateVertex;
using scene::Mat4;
using scene::Vec3;

namespace {
constexpr uint32_t kHeatTexture = 0xf123331c;  // CalcStrCRC("heat")

// FSW.dll 0x101effa0 fills 128 pairs once. Use a private generator so drawing PC art never moves a game stream.
const auto& HeatOffsets() {
    static const auto table = [] {
        ZeroRandom rand;
        std::array<std::array<float, 2>, 128> offsets;
        // PC ZeroRandom::GetRandFloat (0x103e7d80) uses the entire 32-bit result.
        for (auto& pair : offsets)
            for (float& f : pair) f = float(rand.GetRand()) * 0x1p-32f * 0.02f - 0.01f;
        return offsets;
    }();
    return table;
}

// Render 0x101eec20 ignores rotation. The four edges stay fixed, only the centre sample moves.
void HeatFans(const ParticleEmitter& em, const Mat4& cam, std::vector<ImmediateVertex>& out) {
    const auto& table = HeatOffsets();
    em.ForEach([&](const Particle& p) {
        const auto& jitter = table[p.index & 127];
        const Vec3 a = cam.Row(1) * p.size, b = cam.Row(2) * p.size;
        out.push_back({p.pos + a + b});
        out.push_back({p.pos + a - b});
        out.push_back({p.pos - a - b});
        out.push_back({p.pos - a + b});
        out.push_back({p.pos, 0xffffffffu, jitter[0] * p.colour[3] / 255.f, jitter[1] * p.colour[3] / 255.f});
    });
}
}  // namespace

void ParticleRenderer::Setup(scene::Scene* scene, const ParticleLibrary& lib, Heat heat) {
    m_renderers.clear();
    m_scene = scene;
    m_heat = heat;
    if (!scene) return;
    for (const ParticleDesc& d : lib.descs) {
        if (d.geometry == 0 || d.geometryType != ParticleGeometry::Texture) continue;
        const RendererKey k = ParticleManager::KeyOf(d);
        bool known = false;
        for (const Entry& e : m_renderers) known = known || e.key == k;
        if (known) continue;
        Entry e;
        e.key = k;
        if (heat != Heat::Texture && k.geometry == kHeatTexture) {
            m_renderers.push_back(e);
            continue;
        }
        // the standard renderer's constructor: UseSurface(CRC) and, for blend 0 / 1, XBVideo::CreateMaterial with
        // {CalcStrID("ParticleNormal" / "ParticleAdditive"), 0x534 / 0xf34, 0, 1 surface}
        if (k.blend == 0 || k.blend == 1) {
            scene::SceneMaterial sm;
            scene::MaterialDesc md;
            md.b5c = 0x34;
            md.type = k.blend == 0 ? 0x05 : 0x0f;
            md.colour = 0xffffffffu;  // ZeroMaterial's constructor (+0x54..+0x57 0xff)
            md.surfaceCount = 1;
            md.textured = d.surface >= 0;
            sm.m = scene::CreateMaterial(md);
            sm.surfaces[0] = d.surface;
            sm.surfaceCount = 1;
            sm.particle = true;
            e.material = scene->AddMaterial(sm);
        }
        m_renderers.push_back(e);
    }
}

void ParticleRenderer::Clear() {
    m_renderers.clear();
    m_scene = nullptr;
    m_heat = Heat::Texture;
}

int ParticleRenderer::Material(const RendererKey& k) const {
    for (const Entry& e : m_renderers)
        if (e.key == k) return e.material;
    return -1;
}

uint32_t ParticleRenderer::ColourWord(const Particle& p) {
    const uint32_t r = uint32_t(int(p.colour[0])), g = uint32_t(int(p.colour[1])), b = uint32_t(int(p.colour[2])),
                   a = uint32_t(int(p.colour[3]));
    return (a & 0xff) << 24 | (r & 0xff) << 16 | (g & 0xff) << 8 | (b & 0xff);
}

namespace {
void Corners(const Vec3& p, const Vec3& a, const Vec3& b, uint32_t colour, std::vector<ImmediateVertex>* out) {
    // p+A+B (0,0), p+A-B (1,0), p-A+B (0,1), p-A-B (1,1)
    out->push_back({{p.x + a.x + b.x, p.y + a.y + b.y, p.z + a.z + b.z}, colour, 0.0f, 0.0f});
    out->push_back({{p.x + a.x - b.x, p.y + a.y - b.y, p.z + a.z - b.z}, colour, 1.0f, 0.0f});
    out->push_back({{p.x - a.x + b.x, p.y - a.y + b.y, p.z - a.z + b.z}, colour, 0.0f, 1.0f});
    out->push_back({{p.x - a.x - b.x, p.y - a.y - b.y, p.z - a.z - b.z}, colour, 1.0f, 1.0f});
}
}  // namespace

void ParticleRenderer::BuildQuads(const RendererKey& k, const ParticleEmitter& em, const Mat4& effectWorld,
                                  const Mat4& cam, std::vector<ImmediateVertex>* out) {
    if (em.alive == 0) return;
    if (k.type != 4) {
        // CParticleStandardTextureRenderer::Render 0x2a9e30
        const Vec3 r1 = cam.Row(1), r2 = cam.Row(2);
        em.ForEach([&](const Particle& p) {
            const float sz = p.size;
            Vec3 a, b;
            if (p.rotation == 0.0f) {
                a = r1 * sz;
                b = r2 * sz;
            } else {
                float s, c;
                MMI::Vu0SinCos(p.rotation, &s, &c);
                const Vec3 nr2{0.0f - r2.x, 0.0f - r2.y, 0.0f - r2.z};
                const Vec3 aa{nr2.x * s + r1.x * c, nr2.y * s + r1.y * c, nr2.z * s + r1.z * c};
                const Vec3 bb{r2.x * c + r1.x * s, r2.y * c + r1.y * s, r2.z * c + r1.z * s};
                a = aa * sz;
                b = bb * sz;
            }
            Corners(p.pos, a, b, ColourWord(p), out);
        });
        return;
    }
    // CParticleFlatTextureRenderer::Render 0x2aa0c0
    em.ForEach([&](const Particle& p) {
        float f = std::fmod(p.rotation, 1.0f);
        while (f < 0.0f) f = f + 1.0f;
        f = f * 18.849556f;
        const float sz = p.size;
        Vec3 x, y;  // the quad's two half axes in effect space (x first: v0 = p + x + y)
        float s, c;
        if (f < 6.2831855f) {
            MMI::Vu0SinCos(f, &s, &c);
            x = {0.0f, s * sz, c * sz};
            y = {-sz, 0.0f, 0.0f};
        } else if (f < 12.566371f) {
            MMI::Vu0SinCos(f - 6.2831855f, &s, &c);
            x = {s * sz, 0.0f, c * sz};
            y = {0.0f, sz, 0.0f};
        } else {
            MMI::Vu0SinCos(f - 12.566371f, &s, &c);
            x = {c * sz, s * sz, 0.0f};
            y = {0.0f, 0.0f, sz};
        }
        Corners(p.pos, scene::TransformVector(x, effectWorld), scene::TransformVector(y, effectWorld), ColourWord(p),
                out);
    });
}

// 0x2a5a78
void ParticleRenderer::RenderSetup(scene::Scene& scene, const ParticleEffect& e, render::DisplayList& list,
                                   scene::RenderStats* st) {
    const Mat4 world = e.World();
    Mat4 cam;  // the video camera's world matrix (ZeroVideo +0xd0)
    scene::Inverse(scene.Camera().view, &cam);
    const auto& rl = e.RenderList();
    size_t at = 0;
    std::vector<ImmediateVertex> quads;
    for (const ParticleEffect::RenderGroup& g : e.Groups()) {
        int n = 0;
        for (int i = 0; i < g.count && at + size_t(i) < rl.size(); ++i) n += rl[at + size_t(i)]->alive;
        const int material = Material(g.renderer);
#ifndef __vita__
        const size_t first = list.vertices().size();
#endif
        // BeginRender: nothing for no particles or no material
        if (n && m_heat == Heat::Refraction && g.renderer.geometry == kHeatTexture && scene.pcProps) {
            quads.clear();
            for (int i = 0; i < g.count && at + size_t(i) < rl.size(); ++i)
                HeatFans(*rl[at + size_t(i)], cam, quads);
            scene.RenderRefraction(quads.data(), quads.size(), list, st);
        } else if (n != 0 && material >= 0) {
            quads.clear();
            for (int i = 0; i < g.count && at + size_t(i) < rl.size(); ++i)
                BuildQuads(g.renderer, *rl[at + size_t(i)], world, cam, &quads);
            scene.RenderQuadList(material, quads.data(), quads.size(), list, st, 0xffffffffu);
        }
#ifndef __vita__
        // The projected quad is six vertices, a refraction fan five indexed
        // vertices. A material can merge with the preceding draw.
        const size_t added = list.vertices().size() - first;
        if (n && (added == size_t(n) * 6 || added == size_t(n) * 5)) {
            const uint32_t stride = uint32_t(added / n);
            uint32_t vertex = uint32_t(first);
            const auto& pool = ParticlePool::Get();
            for (int i = 0; i < g.count && at + size_t(i) < rl.size(); ++i)
                rl[at + size_t(i)]->ForEach([&](const Particle& p) {
                    list.recordParticle(vertex, stride, uint32_t(&p - &pool[0]), p.which);
                    vertex += stride;
                });
        }
#endif
        at += size_t(g.count);
    }
}

// 0x2a96e8 -> 0x2a5dc8
void ParticleRenderer::Submit(scene::Scene& scene, const ParticleManager& pm) {
    auto one = [&](const std::shared_ptr<ParticleEffect>& e) {
        if (e->RenderList().empty() || e->hidden) return;
        const Mat4 world = e->World();
        // 0x2a5e18 calls ZeroSphere::VisibilityTest with the effect's world matrix.
        if (!scene.BoxVisible(world, {e->bounds[0], e->bounds[1], e->bounds[2]})) return;
        const Vec3 pos = world.Translation();
        if (e->TotalRenderParticles() == 0) return;
        std::shared_ptr<const ParticleEffect> keep = e;
        scene.SubmitCallback(6, scene.DepthKey(pos, true), [this, &scene, keep](render::DisplayList& l, scene::RenderStats* s) {
            RenderSetup(scene, *keep, l, s);
        });
    };
    for (const auto& e : pm.Effects()) one(e);
    for (const auto& e : pm.PhysicalEffects()) one(e);
}

}  // namespace fsw::effects
