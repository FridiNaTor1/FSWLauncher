#pragma once
// The particle storm (C:/FSW/FSW/Effects/PS2/CParticleStorm.cpp, SLES_531.14 0x2bfd30..0x2c1670): the blowing dust
// over the whole picture in the sandstorm levels (level.sky ParticleStormInfo enable(1): Chapter4_1, Chapter4_2,
// Chapter5_1 = game chapters 7..9).
//
//   Get 0x2bfd30         the singleton (0xd0 bytes, gp-0x4c44 = 0x710eac), made on first use and never freed: the
//                        settings and the enable flag carry from level to level (a level.sky without
//                        ParticleStormInfo keeps the last one's)
//   preInit 0x2bfe10     everything 0, setDefaults, initMaterials (PS2: nothing), enable(false)
//   setDefaults 0x2bfeb0 the values below (kDefaults); the wind direction +0x3c the velocity +0x48 normalised
//   enable 0x2c00d8      true: init (+9 = buildNoiseMap, 1 on the PS2) and ZeroVideo +0x5a64 = 1, +0x5a60 = 0 (the
//                        "tweak alpha" render states UpdateTweakAlpha gives faded objects: cull none, and no Z
//                        write from now on: nothing sets +0x5a60 back); +8 = on && +9, g_ParticleStorm 0x70fd94 = +8
//                        (RenderViewport: fog density x 1.6; Render_Xbox: STENCIL::Draw alpha 0x20, not 0x3c)
//   Update 0x2c01c0      (ProcessGame, vtable +0x14, the frame step) +4 = step, updateDensity 0x2c01f8 / updateDepth
//                        0x2c02c8: the Xbox look's density / depth (animated by a sine of the period when animDensity /
//                        animDepth). The PS2 Render does not read them.
//   Render 0x2c0398      (ProcessGame, vtable +0x1c, after CFogOfWar, before CCameraGFX) with the main camera; below
//   ProcessParticleStormInfo 0x2c1100   the level.sky scope (SkyHorizon's ProcessScope), keys by CalcStrCRC
//
// Render (PS2): from the camera's world matrix row 0 (r, normalised; the view direction in this engine):
//   yaw += acos(r.x) - +0x28 (the 3.14 test on the integer part never fires), wrapped at +-2 pi; +0x28 = acos(r.x)
//   s = sin(acos(r . wind)) (VU0 0xd88), negated when r.z < 0
//   v_rate = (yaw - 1.5) 0.025;  V (0x4fe9d8) += v_rate;  U (0x4fe9d0) -= s 0.04  (each wrapped at +-7)
//   FIX = 8 - 2 (int)((|v_rate| + 0.005) 100)  (0..8: brightest when r.x is near cos 1.5)
//   top = max(verticalShift, r.y >= 0 ? 255 : 255 - (int)(-r.y 255)), bottom = max(verticalShift, r.y >= 0 ?
//   (int)(r.y 255) : 0)
//   GS: the texture "Cloudy2" (XBVideo::FindPS2Material) three times over a 256 x 256 render texture (sprite STQ
//   0..3, PSAnim 0x4fe9b0 row 0), modulated by g_FogColor x 128 (no blend); then that texture over the whole frame
//   (STQ U..U+1, V..V+1, REPEAT), Gouraud from (top >> 1) + 1 on the upper edge to (bottom >> 1) + 1 on the lower,
//   MODULATE, ALPHA (Cs - 0) FIX + Cd, Z not written.
// Port: one quad of Cloudy2 at three repeats over the frame (the render texture's tiling folded into the texture
// coordinates), the fog colour folded into the Gouraud colours, the same additive FIX. The scroll and the camera
// relation advance once per ProcessGame (the game time moved), every view keeps its own (split screen).
#include <cstdint>

#include "scene/scene_math.h"

namespace fsw::config {
class FScope;
}
namespace fsw::render {
class DisplayList;
struct FrameLayout;
}

namespace fsw::effects {

class CParticleStorm {
public:
    struct Settings {
        float depthScale[4] = {0.0f, 0.6f, 0.8f, 1.0f};  // +0x54 depthScale
        float depthBounds[2] = {0.1f, 0.65f};            // +0x64 / +0x68 depthBounds (min <= max)
        float depthShift = 0.12f;                        // +0x6c depthShift
        float depthAnimPeriod = 20.0f;                   // +0x70 depthAnimPeriod
        float densityBounds[2] = {0.2f, 0.4f};           // +0x84 / +0x88 densityBounds
        float densityScale = 0.25f;                      // +0x8c densityScale
        float densityAnimPeriod = 16.0f;                 // +0x90 densityAnimPeriod
        float colour0[4] = {137 / 255.0f, 82 / 255.0f, 28 / 255.0f, 1.0f};  // +0x94 color0 / 255
        float colour1[4] = {0.0f, 0.0f, 50 / 255.0f, 1.0f};               // +0xa4 color1 / 255
        float velocity[3] = {0.45f, -0.15f, 0.09f};      // +0x48 velocity
        scene::Vec3 wind = {};                           // +0x3c the velocity normalised
        uint8_t verticalShift = 0x30;                    // +0xb4 verticalShift (the Gouraud colours' floor)
        bool animDepth = false, animDensity = false;     // +0xb5 / +0xb6
    };
    // One view's Render state (the original's members / statics for its one camera)
    struct View {
        scene::Vec3 prevRight = {};  // +0x1c
        float prevAcos = 0.0f;       // +0x28
        float yaw = 0.0f;            // gp-0x6950 (0x70f1a0)
        float u = 0.0f, v = 0.0f;    // 0x4fe9d0 / 0x4fe9d8
        int fix = 0;                 // the last frame's ALPHA FIX
        uint8_t top = 0x80, bottom = 0x80;  // the last frame's Gouraud values (GS: 0x80 = 1.0)
        uint32_t lastTime = ~0u;     // the game time (ms) the view last advanced at
    };

    static CParticleStorm* Get();
    // preInit's state (tests; the game never resets it)
    void Reset();

    // ProcessParticleStormInfo: one field of the ParticleStormInfo scope
    void ProcessInfo(config::FScope* f);
    void enable(bool on);
    bool Enabled() const { return m_enabled; }
    // ZeroVideo +0x5a60: the Z write UpdateTweakAlpha gives faded objects (false once a storm level was played)
    bool TweakZWrite() const { return m_tweakZWrite; }

    // Update: the Xbox look's density and depth
    void Update(float step);
    float Density() const { return m_density; }
    float Depth() const { return m_depth; }

    // Render's per-frame part: the camera relation, the scroll and the blend (camera: the world matrix)
    // `step`: the seconds this advance covers. The original moves the layer a fixed amount per frame; the port moves
    // it by time at the rate it has at 60 frames a second (the NTSC frame rate the per-frame amounts were made for),
    // so the speed no longer depends on the frame or tick rate. 1/60 s gives the original's per-frame amounts.
    void Advance(const scene::Mat4& camera, float step = 1.0f / 60.0f);
    // Render's drawing: the quad over the view's frame (nothing while disabled or without Cloudy2); `fogColour`
    // 0xRRGGBB (g_FogColor)
    void Draw(render::DisplayList& list, const render::FrameLayout& layout, uint32_t fogColour) const;
    // ProcessGame's calls as DrawMission makes them: when the game time moved since this view's last frame, Update
    // (the first view only) and Advance; then Draw into `list` (null: no picture this frame)
    void Render(const scene::Mat4& camera, uint32_t timeMs, float step, render::DisplayList* list,
                const render::FrameLayout& layout, uint32_t fogColour);

    const Settings& Config() const { return m_set; }
    const View& CurrentView() const;
    View& CurrentView();

private:
    CParticleStorm();
    Settings m_set;
    bool m_enabled = false, m_noise = false;  // +8, +9
    bool m_tweakZWrite = true;                // ZeroVideo +0x5a60 (1 from ZeroVideo's constructor)
    float m_step = 0.0f;                      // +4
    float m_density = 0.0f, m_depth = 0.0f;   // +0x80, +0x7c
    float m_densityTime = 0.0f, m_depthTime = 0.0f;  // gp-0x695c / gp-0x6958
    View m_views[2];
};

// SkyHorizon's ParticleStormInfo scope
void ProcessParticleStormInfo(config::FScope* f);

}  // namespace fsw::effects
