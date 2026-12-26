#include "effects/particle_storm.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "dev_switch.h"
#include "game/players.h"
#include "main/level.h"
#include "mmi/system.h"
#include "mmi/trig.h"
#include "render/display_list.h"
#include "render/frame_layout.h"
#include "utility/ptree.h"

namespace fsw::effects {

using scene::Vec3;

namespace {
float Bits(uint32_t u) { return std::bit_cast<float>(u); }

// setDefaults 0x2bfeb0 (the PS2 build keeps the values as these words)
CParticleStorm::Settings Defaults() {
    CParticleStorm::Settings s;
    s.depthScale[0] = 0.0f, s.depthScale[1] = Bits(0x3f19999a), s.depthScale[2] = Bits(0x3f4ccccd);
    s.depthScale[3] = 1.0f;
    s.colour0[0] = Bits(0x3f09c9ca), s.colour0[1] = Bits(0x3ea5a5a6), s.colour0[2] = Bits(0x3de4e4e5);
    s.colour0[3] = 1.0f;
    s.colour1[0] = 0.0f, s.colour1[1] = 0.0f, s.colour1[2] = Bits(0x3e48c8c9), s.colour1[3] = 1.0f;
    s.depthShift = Bits(0x3df5c28f);
    s.densityScale = 0.25f;
    s.velocity[0] = Bits(0x3ee66666), s.velocity[1] = Bits(0xbe19999a), s.velocity[2] = Bits(0x3db851ec);
    s.verticalShift = 0x30;
    s.depthBounds[0] = Bits(0x3dcccccd), s.depthBounds[1] = Bits(0x3f266666);
    s.densityBounds[0] = Bits(0x3e4ccccd), s.densityBounds[1] = Bits(0x3ecccccd);
    s.depthAnimPeriod = 20.0f;
    s.densityAnimPeriod = 16.0f;
    s.animDepth = s.animDensity = false;
    return s;
}

// setDefaults / the velocity key: +0x3c = +0x48 / |+0x48| (0 for a zero vector)
void NormaliseWind(CParticleStorm::Settings& s) {
    const float len = std::sqrt(s.velocity[0] * s.velocity[0] + s.velocity[1] * s.velocity[1] +
                                s.velocity[2] * s.velocity[2]);
    const float inv = len != 0.0f ? 1.0f / len : 0.0f;
    s.wind = {s.velocity[0] * inv, s.velocity[1] * inv, s.velocity[2] * inv};
}

float Clamp1(float d) { return d > 1.0f ? 1.0f : d < -1.0f ? -1.0f : d; }

// VU0 0xd88's sine (x)
float Sin(float a) {
    float s, c;
    MMI::Vu0SinCos(a, &s, &c);
    return s;
}

// updateDensity / updateDepth: the value, or with `anim` a sine of `period` between the bounds; the time is a static
// that only runs while animated. False: a period below 0.0001 leaves the value unwritten.
bool Animate(bool anim, float fixed, float period, const float bounds[2], float step, float* time, float* out) {
    float v = fixed;
    if (anim) {
        *time += step;
        if (period < 0.0001f) return false;
        if (period < *time) *time -= period;
        v = bounds[0] + (bounds[1] - bounds[0]) * 0.5f * Sin(6.283192f / period * *time);
    }
    *out = v;
    return true;
}
}  // namespace

CParticleStorm* CParticleStorm::Get() {
    static CParticleStorm s_storm;
    return &s_storm;
}

CParticleStorm::CParticleStorm() { Reset(); }

// preInit 0x2bfe10: everything 0, setDefaults, initMaterials (1, nothing on the PS2), enable(false)
void CParticleStorm::Reset() {
    m_set = Defaults();
    NormaliseWind(m_set);
    m_noise = false;
    m_step = m_density = m_depth = 0.0f;
    m_densityTime = m_depthTime = 0.0f;
    for (View& v : m_views) v = View{};
    m_tweakZWrite = true;
    enable(false);
}

// 0x2c00d8 (init 0x2c0150: +9 = buildNoiseMap 0x2c01b8, which returns 1)
void CParticleStorm::enable(bool on) {
    if (on) {
        if (!m_noise) m_noise = true;
        m_tweakZWrite = false;  // ZeroVideo +0x5a64 = 1 (cull none, its default), +0x5a60 = 0
    }
    m_enabled = on && m_noise;  // (+8; g_ParticleStorm = +8)
}

// ProcessParticleStormInfo 0x2c1100
void CParticleStorm::ProcessInfo(config::FScope* f) {
    Settings& s = m_set;
    const auto colour = [f](float* out) {
        for (int i = 0; i < 4; ++i) out[i] = float(f->NextArgInteger()) / 255.0f;
    };
    const auto bounds = [f](float* out) {
        const float lo = f->NextArgFloat(), hi = f->NextArgFloat();
        if (lo <= hi) out[0] = lo, out[1] = hi;
    };
    switch (f->NameCrc()) {
    case 0x40939940: enable(f->NextArgInteger() != 0); break;                    // enable
    case 0x106247fc: for (float& v : s.depthScale) v = f->NextArgFloat(); break;  // depthScale
    case 0xe550123a: s.depthShift = f->NextArgFloat(); break;                     // depthShift
    case 0x718e5c9: s.depthAnimPeriod = f->NextArgFloat(); break;                 // depthAnimPeriod
    case 0xe46be6bb: bounds(s.depthBounds); break;                                // depthBounds
    case 0x18d27c50: s.animDepth = f->NextArgInteger() != 0; break;               // animDepth
    case 0xe05e0a98: s.densityScale = f->NextArgFloat(); break;                   // densityScale
    case 0x4e867075: s.densityAnimPeriod = f->NextArgFloat(); break;              // densityAnimPeriod
    case 0x519e7fb2: bounds(s.densityBounds); break;                              // densityBounds
    case 0x9a7a2903: s.animDensity = f->NextArgInteger() != 0; break;             // animDensity
    case 0x12fe424d: colour(s.colour0); break;                                    // color0
    case 0x163f5ffa: colour(s.colour1); break;                                    // color1
    case 0xeca9d80d: s.verticalShift = uint8_t(f->NextArgInteger()); break;       // verticalShift (a byte)
    case 0x7010e6e4:                                                              // velocity
        for (float& v : s.velocity) v = f->NextArgFloat();
        NormaliseWind(s);
        break;
    default: break;
    }
}

void ProcessParticleStormInfo(config::FScope* f) { CParticleStorm::Get()->ProcessInfo(f); }

// 0x2c01c0
void CParticleStorm::Update(float step) {
    m_step = step;
    Animate(m_set.animDensity, m_set.densityScale, m_set.densityAnimPeriod, m_set.densityBounds, m_step,
            &m_densityTime, &m_density);
    // updateDepth writes the animated value back into depthShift (+0x6c) as well
    if (Animate(m_set.animDepth, m_set.depthShift, m_set.depthAnimPeriod, m_set.depthBounds, m_step, &m_depthTime,
                &m_depth))
        m_set.depthShift = m_depth;
}

const CParticleStorm::View& CParticleStorm::CurrentView() const { return m_views[coop::Index()]; }
CParticleStorm::View& CParticleStorm::CurrentView() { return m_views[coop::Index()]; }

// Render 0x2c0398 up to the packets
void CParticleStorm::Advance(const scene::Mat4& camera, float step) {
    if (!m_enabled) return;
    View& w = CurrentView();
    Vec3 r = camera.Row(0);
    const float len = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
    const float inv = len != 0.0f ? 1.0f / len : 0.0f;
    r = {r.x * inv, r.y * inv, r.z * inv};
    const float turned = MMI::TrigAcos(Clamp1(r.x * w.prevRight.x + r.y * w.prevRight.y + r.z * w.prevRight.z));
    const float heading = MMI::TrigAcos(r.x);
    float delta = heading - w.prevAcos;
    const int whole = std::abs(int(delta));
    if (3.1415927f <= float(whole)) delta = w.prevAcos < heading ? -turned : heading < w.prevAcos ? turned : 0.0f;
    w.yaw += delta;
    if (6.283185f < w.yaw) w.yaw -= 6.283185f;
    else if (w.yaw < -6.283185f) w.yaw += 6.283185f;
    w.prevAcos = heading;
    const Vec3& d = m_set.wind;
    float side = Sin(MMI::TrigAcos(Clamp1(r.x * d.x + r.y * d.y + r.z * d.z)));
    if (r.z < 0.0f) side = -side;
    const float rate = (w.yaw - 1.5f) * 0.025f;
    const float frames = step * 60.0f;  // the original's per-frame amounts, scaled to this advance's time
    w.v += rate * frames;
    w.u += -(side * 0.04f) * frames;
    w.fix = (8 - (int((std::fabs(rate) + 0.005f) * 100.0f) << 1)) & 0xff;
    if (7.0f < w.u) w.u -= 7.0f;
    else if (w.u < -7.0f) w.u += 7.0f;
    if (7.0f < w.v) w.v -= 7.0f;
    else if (w.v < -7.0f) w.v += 7.0f;
    m_step = 0.0f;
    w.prevRight = r;
    // the Gouraud values from row 0's y (the view's pitch: row 0 is the camera's front), floored by verticalShift
    unsigned upper = 0xff, lower = 0;
    if (0.0f <= r.y) lower = unsigned(int(r.y * 255.0f)) & 0xff;
    else upper = (0xffu - unsigned(int(r.y * -255.0f))) & 0xff;
    const unsigned floor = m_set.verticalShift;
    if (floor > upper) upper = floor;
    if (floor > lower) lower = floor;
    w.top = uint8_t((upper >> 1) + 1);
    w.bottom = uint8_t((lower >> 1) + 1);
    // Dev only, kept apart: FSW_DEV_STORM=trace logs each step (to compare with PCSX2's 0x4fe9d0 / 0x4fe9d8 /
    // 0x70f1a0 and the singleton's +0x1c)
    static const bool trace = [] {
        const char* e = fsw::DevSwitch("FSW_DEV_STORM");
        return e && std::strcmp(e, "trace") == 0;
    }();
    if (trace)
        MMI::BootLog("storm: U %.5f V %.5f yaw %.5f r %.4f %.4f %.4f fix %d top %d bottom %d", w.u, w.v, w.yaw, r.x,
                     r.y, r.z, w.fix, w.top, w.bottom);
}

// Render's two packets as one draw. The first packet's render texture holds Cloudy2 three times over its 256 x 256
// texels modulated by g_FogColor x 128 (TFX MODULATE: t c >> 7); the second shows texels U..U+1 x V..V+1 of it over
// the frame, MODULATE by the Gouraud colour, ALPHA (Cs - 0) FIX >> 7 + Cd, alpha written (FBMSK 0). Here: Cloudy2 at
// 3 (U..U+1) x 3 (V..V+1), colour = fog x 128 x Gouraud / 128 per vertex. On wide outputs the quad covers the
// frame's wider range and the texture coordinates continue at the same scale, so the 4:3 part is the original's.
void CParticleStorm::Draw(render::DisplayList& list, const render::FrameLayout& layout, uint32_t fogColour) const {
    // Dev only, kept apart: FSW_DEV_STORM=0 leaves the quad out (g_ParticleStorm stays: as poking +8 to 0 in PCSX2)
    static const bool hidden = [] {
        const char* e = fsw::DevSwitch("FSW_DEV_STORM");
        return e && *e == '0';
    }();
    if (!m_enabled || hidden) return;
    // FindPS2Material("Cloudy2"): nothing drawn when the level has no such surface
    const XBSurfaceRef* surface = XBVideoUseSurface("Cloudy2");
    if (!surface || !surface->material.texture) return;
    const View& w = CurrentView();
    const render::FxFrame frame = render::FxFrameFor(layout);
    render::DrawState s = render::Display::defaults();
    s.texture = surface->material.texture;
    s.texFunc = render::TexFunc::Modulate;
    s.texAlpha = surface->material.texAlpha;
    s.sampler = surface->material.sampler;
    s.sampler.wrapU = s.sampler.wrapV = render::Wrap::Repeat;  // CLAMP_1 0: REPEAT
    s.lod = surface->material.lod;  // the material's TEX1 (Q 1: the level K), as the first packet samples it
    s.blend = {true, render::BlendFactor::Constant, render::BlendFactor::One, render::BlendOp::Add,
               float(w.fix) / 128.0f, true};
    s.alphaTest = render::CompareOp::Always;
    s.depthTest = render::CompareOp::Always;  // TEST_1 ZTST ALWAYS, ZBUF ZMSK: Z not written
    s.depthWrite = false;
    s.wide = true;
    // g_FogColor (R, G, B / 255) x 128 as the first packet's RGBAQ
    const int fog[3] = {int(float((fogColour >> 16) & 0xff) / 255.0f * 128.0f),
                        int(float((fogColour >> 8) & 0xff) / 255.0f * 128.0f),
                        int(float(fogColour & 0xff) / 255.0f * 128.0f)};
    const auto shade = [&fog](render::Vertex& v, uint8_t g) {
        v.r = uint8_t((fog[0] & 0xff) * g >> 7);
        v.g = uint8_t((fog[1] & 0xff) * g >> 7);
        v.b = uint8_t((fog[2] & 0xff) * g >> 7);
        v.a = 0x80;
    };
    const float fw = render::kFrameWidth, fh = render::kFrameHeight;
    const float u0 = 3.0f * (w.u + frame.x0 / fw), u1 = 3.0f * (w.u + frame.x1 / fw);
    const float v0 = 3.0f * w.v, v1 = 3.0f * (w.v + 1.0f);
    render::Vertex q[4];
    const float xs[4] = {frame.x0, frame.x0, frame.x1, frame.x1}, ys[4] = {0.0f, fh, 0.0f, fh};
    const float us[4] = {u0, u0, u1, u1}, vs[4] = {v0, v1, v0, v1};
    for (int i = 0; i < 4; ++i) {
        q[i].x = xs[i], q[i].y = ys[i], q[i].z = 0.0f;
        q[i].s = us[i], q[i].t = vs[i], q[i].q = 1.0f;
        shade(q[i], i & 1 ? w.bottom : w.top);
    }
    list.add(s, render::PrimType::TriangleStrip, q, 4);
}

void CParticleStorm::Render(const scene::Mat4& camera, uint32_t timeMs, float step, render::DisplayList* list,
                            const render::FrameLayout& layout, uint32_t fogColour) {
    View& w = CurrentView();
    if (w.lastTime != timeMs) {
        // the layer moves by the game time since this view's last advance (the first advance one 60 Hz frame, at
        // most a tenth of a second, so a resume after a pause does not jump)
        const float elapsed = w.lastTime == ~0u ? 1.0f / 60.0f
                                                : std::min(float(uint32_t(timeMs - w.lastTime)) / 1000.0f, 0.1f);
        w.lastTime = timeMs;
        if (!coop::Split() || coop::Index() == 0) Update(step);
        Advance(camera, elapsed);
    }
    if (list) Draw(*list, layout, fogColour);
}

}  // namespace fsw::effects
