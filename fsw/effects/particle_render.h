#pragma once
// The particle renderers (C:/FSW/FSW/Effects/Particles/CParticleMaterial.cpp, SLES_531.14) on the engine scene:
//   CParticleTextureRenderer::Get 0x2a9800   one renderer per (texture CRC, blend mode, type): type 4 the flat
//                                            renderer, others the standard one
//   CParticleStandardTextureRenderer 0x2a9b20 the texture (XBVideo::UseSurface by the CRC) and a material made at run
//                                            time: "ParticleNormal" (blend 0) word 0x534 (+0x5c 0x34, class 5) or
//                                            "ParticleAdditive" (blend 1) 0xf34 (class 0xf); other blend modes have
//                                            none and draw nothing
//   BeginRender 0x2a9da8 / EndRender 0x2aa0a0 a PS2VertexRecord quad list (type 7) of 4 x the particles, drawn with
//                                            the material (Scene::RenderQuadList)
//   Render 0x2a9e30 (standard)               a camera-facing quad per particle: A = camera row 1 x size, B = camera
//                                            row 2 x size, turned by the particle's rotation (A' = (row1 cos - row2
//                                            sin) size, B' = (row2 cos + row1 sin) size); corners p+A+B, p+A-B, p-A+B,
//                                            p-A-B with UV (0,0) (1,0) (0,1) (1,1); one colour word per particle
//                                            (int)a << 24 | (int)r << 16 | (int)g << 8 | (int)b
//   CParticleFlatTextureRenderer::Render 0x2aa0c0  a quad in one of three planes of the effect by the rotation (its
//                                            fraction x 6 pi: below 2 pi the y-z plane, below 4 pi x-z, else x-y),
//                                            the effect's rotation applied; the same corner order
//   CParticleEffect::Render 0x2a5dc8         effects with type 2 emitters, not hidden, whose sphere is visible and
//                                            that have particles: ZeroVideo::SubmitCallback(bucket 6, depth key)
//   CParticleEffect::RenderSetup 0x2a5a78    ZeroVideo +0x124 = 0xffffffff, SetMatrices(identity); per render group
//                                            BeginRender(the group's particle count), Render per emitter, EndRender
// On a PC level the texture renderers are FSW.dll's: CParticleTextureRenderer::Get 0x101f0220 makes the texture "heat"
// (CRC 0xf123331c) a CParticleHeatTextureRenderer (0x101effa0: a screen-space distortion that samples the back buffer
// at the quads' screen positions plus a random offset; it never draws the texture itself), every other texture the
// standard renderer as on the PS2. The PS2's "heat" texture is fully transparent, the PC's an opaque 4x4: drawn with the
// standard renderer it is a hard grey square over every fire (Chapter 1's burning truck).
// The mesh renderer (CParticleStandardMeshRenderer, render type 1) draws only through RenderSolid, which nothing calls
// on the PS2: mesh particles (the CSG_* chunks) are simulated but not drawn, as in the original.
#include <map>
#include <memory>
#include <vector>

#include "effects/particles.h"
#include "scene/scene.h"

namespace fsw::effects {

class ParticleRenderer {
public:
    enum class Heat { Texture, Refraction, Hidden };
    // CParticleManager::Setup's SetTexture for every texture desc of the library: the renderers' materials in `scene`.
    void Setup(scene::Scene* scene, const ParticleLibrary& lib, Heat heat = Heat::Texture);
    void Clear();
    // CParticleManager::Render 0x2a96e8: CParticleEffect::Render of every effect (the normal list, then the physical)
    void Submit(scene::Scene& scene, const ParticleManager& pm);
    // the material of a renderer key (-1: no standard material, including refractive draws)
    int Material(const RendererKey& k) const;

    // Render of one emitter by the renderer `k` (standard or flat) into `out` (4 vertices per particle)
    static void BuildQuads(const RendererKey& k, const ParticleEmitter& em, const scene::Mat4& effectWorld,
                           const scene::Mat4& cameraWorld, std::vector<scene::ImmediateVertex>* out);
    // the colour word of a particle (CONCAT of the truncated floats)
    static uint32_t ColourWord(const Particle& p);

private:
    void RenderSetup(scene::Scene& scene, const ParticleEffect& e, render::DisplayList& list, scene::RenderStats* st);
    struct Entry {
        RendererKey key;
        int material = -1;
    };
    std::vector<Entry> m_renderers;
    Heat m_heat = Heat::Texture;
    scene::Scene* m_scene = nullptr;
};

}  // namespace fsw::effects
