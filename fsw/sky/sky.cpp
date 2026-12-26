#include "sky/sky.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "effects/particle_storm.h"
#include "game/camera.h"
#include "interface/crc.h"
#include "mmi/trig.h"
#include "zero/zero_time.h"
#include "scene/material.h"
#include "utility/ptree.h"

namespace fsw::sky {

namespace {
SkyVideo gVideo;
SkyInfo gInfo, gOriginalInfo;
DomeEnvironment gDome;
FlatEnvironment gFlat;
std::vector<std::string> gErrors;

constexpr float kHalfPi = 1.5707964f;
constexpr float kDegToRad = 0.017453292f;

uint8_t ClampByte(int v) { return uint8_t(std::clamp(v, 0, 0xff)); }
// three NextArgInteger R, G, B clamped to bytes into a ZeroColor (B | G << 8 | R << 16 | A << 24)
uint32_t ReadColour(config::FScope* f, uint8_t alpha) {
    const uint8_t r = ClampByte(f->NextArgInteger()), g = ClampByte(f->NextArgInteger()), b = ClampByte(f->NextArgInteger());
    return uint32_t(b) | uint32_t(g) << 8 | uint32_t(r) << 16 | uint32_t(alpha) << 24;
}

// the dome's static tables (FUN_00311b80): corners A (rows 0..3), B (rows 0..2), the octant centre, the four turns
// about Y (DAT_0072eaa0, 0x40 each; columns 0..2 used), the U offset per turn (DAT_006cefa0; V offsets 0)
constexpr float kS = 0.70710677f;  // 0x3f3504f3
const float kA[4][3] = {{0, kS, kS}, {kS, kS, 0}, {kS, 0, kS}, {0, kS, kS}};
const float kB[3][3] = {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}};
constexpr float kC = 0.57735026f;  // 0x3f13cd3a
const float kTurn[4][3][3] = {
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},
    {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
    {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
};
const float kUOffset[4] = {0.0f, 0.25f, 0.5f, 0.75f};

// the dome's state group DAT_0072eba0 (render state, value)
const scene::StatePair kDomeStates[] = {{0xd, 0}, {0xe, 2}, {0xf, 1}, {6, 1}, {7, 0}, {2, 1}, {0x24, 0}, {0x14, 0}};
// the flat's state groups DAT_0072ec60 (Modulate 0) and DAT_0072eca8 (Modulate set; FUN_003134b0 fills both with the
// same list): alpha blend 1, source 5, dest 6, Z enable 1, Z write 0, cull none, 0x24 0, 0x36 7 (colour write RGB)
const scene::StatePair kFlatStates[] = {{0xd, 1}, {0xe, 5}, {0xf, 6}, {6, 1}, {7, 0}, {2, 1}, {0x24, 0}, {0x36, 7}};

void LightDirection(SkyLight* l) {  // ProcessDomeInfo's Position: Vu0_SinCos of pi/2 - elevation and of the azimuth
    float sp, cp, sa, ca;
    MMI::Vu0SinCos(kHalfPi - l->elevation, &sp, &cp);
    MMI::Vu0SinCos(l->azimuth, &sa, &ca);
    l->dir[0] = sp * ca;
    l->dir[1] = cp;
    l->dir[2] = sp * sa;
}
}  // namespace

SkyInfo& Info() { return gInfo; }
DomeEnvironment& Dome() { return gDome; }
FlatEnvironment& Flat() { return gFlat; }
std::vector<std::string>& Errors() { return gErrors; }

void SetVideo(const SkyVideo& v) {
    if (v.scene != gVideo.scene) gDome.builtFor = gFlat.builtFor = nullptr;  // (a new scene: the nodes are made again)
    gVideo = v;
    if (v.scene) v.scene->drawSky = [](render::DisplayList& list, scene::RenderStats* st) { Draw_Sky(list, st); };
}

// ---- configuration

void ProcessSkyInfo(config::FScope* f) {
    SkyInfo& s = gInfo;
    switch (f->NameCrc()) {
    case 0x891da2de: s.antialiasFactor = f->NextArgFloat(); break;               // AntialiasFactor
    case 0x5cdb7340: s.heatDistort = f->NextArgFloat(); break;                   // HeatDistort
    case 0x292d9d73: s.antialias = f->NextArgInteger() != 0; break;              // Antialias
    case 0x0db892c0:                                                             // HeatUVScale
        s.heatUVScale[0] = f->NextArgFloat();
        s.heatUVScale[1] = f->NextArgFloat();
        break;
    case 0x40939940: s.enable = uint32_t(f->NextArgInteger()); break;            // Enable
    case 0x7925bf1d: s.heatDist = f->NextArgFloat(); break;                      // HeatDist
    case 0x743e5c81: s.ambientColour = ReadColour(f, 0xff); break;               // AmbientColor
    case 0x7e10c0e0: s.fogType = f->NextArgInteger(); break;                     // FogType
    case 0xbf5000ed: s.visibilityRange = f->NextArgFloat(); break;               // VisibilityRange
    case 0x9a461a9e:                                                             // HeatHeights
        for (float& h : s.heatHeights) h = f->NextArgFloat();
        break;
    case 0x98277343: s.heatSpeed = f->NextArgFloat(); break;                     // HeatSpeed
    case 0xa9d1649f: s.fogDensity = f->NextArgFloat(); break;                    // FogDensity
    case 0xe5669441: s.fogColour = ReadColour(f, 0xff); break;                   // FogColor
    case 0xcd13903f:                                                             // FogRange
        s.fogStart = f->NextArgFloat();
        s.fogEnd = f->NextArgFloat();
        break;
    case 0xf5ff94ef: s.heatShimmer = f->NextArgInteger() != 0; break;            // HeatShimmer
    default: break;
    }
}

void ProcessSunInfo(config::FScope* f) {
    SkyInfo& s = gInfo;
    switch (f->NameCrc()) {
    case 0xab6e68b5: s.sunAngle = f->NextArgFloat() * kDegToRad; break;          // Angle
    case 0x7951fc0b: s.sunTexture = std::string(f->NextArgString()).substr(0, 0x20); break;  // Texture
    case 0x8a9a74cb: s.sunAmbient = ReadColour(f, uint8_t(s.sunAmbient >> 24)); break;      // SunAmbient
    case 0xc908780f: s.sunColour = ReadColour(f, 0xff); break;                   // Color
    case 0xfe10c091:                                                             // SunPosition
        s.sunPosition[0] = f->NextArgFloat();
        s.sunPosition[1] = f->NextArgFloat();
        break;
    default: break;
    }
}

void ProcessDomeInfo(config::FScope* f) {
    DomeEnvironment& d = gDome;
    switch (f->NameCrc()) {
    case 0x7951fc0b: {  // Texture (kept when 0x100 characters or longer)
        const std::string t = f->NextArgString();
        if (t.size() < 0x100) d.texture = t;
        break;
    }
    case 0x0c11044d: d.intensityScale = f->NextArgFloat(); break;  // IntensityScale
    case 0x4488e7b1:                                               // Ambient
        d.ambient[0] = f->NextArgFloat() / 255.0f;
        d.ambient[1] = f->NextArgFloat() / 255.0f;
        d.ambient[2] = f->NextArgFloat() / 255.0f;
        break;
    case 0xab6e68b5: d.angle = f->NextArgFloat() / 360.0f; break;  // Angle
    case 0x920892b8: {                                             // Light(i) { ... }
        const uint32_t i = uint32_t(f->NextArgInteger());
        if (i >= 32) break;
        SkyLight& l = d.lights[i];
        ++d.lightCount;
        while (config::FScope* g = f->NextFunction()) {
            switch (g->NameCrc()) {
            case 0xa8bf84a4: l.sunRelative = g->NextArgInteger() != 0; break;  // SunRelative
            case 0x8d878a02:                                                   // Position(azimuth, elevation)
                l.azimuth = g->NextArgFloat() * kDegToRad;
                l.elevation = g->NextArgFloat() * kDegToRad;
                LightDirection(&l);
                break;
            case 0xe17d7c71: l.range = g->NextArgFloat(); break;               // Range
            case 0xc908780f:                                                   // Color
                l.colour[0] = g->NextArgFloat() / 255.0f;
                l.colour[1] = g->NextArgFloat() / 255.0f;
                l.colour[2] = g->NextArgFloat() / 255.0f;
                break;
            case 0x9529b5ca: l.attenuation = g->NextArgFloat(); break;         // Attenuation
            default: break;
            }
        }
        break;
    }
    case 0xae500758: d.domeSize = f->NextArgInteger(); break;  // DomeSize
    default: break;
    }
}

void ProcessFlatInfo(config::FScope* f) {
    FlatEnvironment& fl = gFlat;
    auto layer = [&]() -> FlatLayer& { return fl.layers[std::clamp(fl.textureCount - 1, 0, 1)]; };
    switch (f->NameCrc()) {
    case 0x48eb08ee:  // FadeRange
        fl.fadeRange[0] = f->NextArgFloat();
        fl.fadeRange[1] = f->NextArgFloat();
        break;
    case 0x128305a3:  // TextureSpeed (the layer of the last Texture)
        layer().speed[0] = f->NextArgFloat();
        layer().speed[1] = f->NextArgFloat();
        break;
    case 0x0501a041: fl.fadeEnable = f->NextArgInteger() != 0; break;  // FadeEnable
    case 0x13e0bd16: fl.modulate = f->NextArgInteger(); break;          // Modulate
    case 0x86010476:                                                    // Height(a [, b])
        fl.height[0] = f->NextArgFloat();
        fl.height[1] = f->ArgCount() < 2 ? fl.height[0] : f->NextArgFloat();
        break;
    case 0x7951fc0b:  // Texture: the next layer
        ++fl.textureCount;
        layer().texture = f->NextArgString();
        break;
    case 0xbf92c03a: fl.tileSize = f->NextArgFloat(); break;  // TileSize
    case 0xc908780f: {                                        // Color(R, G, B, A)
        const uint8_t r = ClampByte(f->NextArgInteger()), g = ClampByte(f->NextArgInteger()),
                      b = ClampByte(f->NextArgInteger()), a = ClampByte(f->NextArgInteger());
        gInfo.flatColour = uint32_t(b) | uint32_t(g) << 8 | uint32_t(r) << 16 | uint32_t(a) << 24;
        break;
    }
    default: break;
    }
}

void SkyScope(config::FScope* f) {
    switch (f->NameCrc()) {
    case 0x9e368c20: config::ProcessScope(f, ProcessSkyInfo); break;   // SkyInfo
    case 0xd3f627df: config::ProcessScope(f, ProcessSunInfo); break;   // SunInfo
    case 0xe908f283: config::ProcessScope(f, ProcessDomeInfo); break;  // DomeInfo
    case 0xf08dc485: config::ProcessScope(f, ProcessFlatInfo); break;  // FlatInfo
    case 0x6bf2e232: gInfo.envBitmap = std::string(f->NextArgString()).substr(0, 0x20); break;  // EnvTexture
    case 0x3898c08a: f->NextArgument(); break;  // (reads a string's CRC, keeps nothing)
    case 0xa4982fea: config::ProcessScope(f, effects::ProcessParticleStormInfo); break;  // ParticleStormInfo
    case 0x18b0f73f:  // ProcessBloomInfo 0x101e2ec0. Quality is applied at draw time for live changes.
        config::ProcessScope(f, [](config::FScope* field) {
            if (field->NameCrc() == 0x40939940) gInfo.bloom = field->NextArgInteger() != 0;
        });
        break;
    default: break;
    }
}

// ---- the dome

DomeMesh BuildDomeMesh(const DomeEnvironment& env, bool textured, bool layered) {
    DomeMesh out;
    const int n = env.domeSize;
    if (n < 0) return out;
    const int perPatch = (n + 1) * (n + 1);
    float sa, ca;
    MMI::Vu0SinCos(env.angle * -6.2831855f, &sa, &ca);
    const float scale = env.intensityScale >= 1.0f ? env.intensityScale : 1.0f;
    float sum = 0.0f;
    int count = 0;
    uint32_t base = 0;
    for (int b = 0; b < 4; ++b) {
        for (int k = 0; k < 3; ++k) {
            for (int i = 0; i <= n; ++i) {
                for (int j = 0; j <= n; ++j) {
                    // the corner weights of the vertex in its quad (A_k, B_k, A_k+1, centre)
                    float p[3];
                    const float* bk = kB[k];
                    if (i < j) {
                        const float wb = float(i), wa = float(j - i), wc = float(n - j);
                        for (int c = 0; c < 3; ++c) p[c] = bk[c] * wb + kA[k][c] * wa + kC * wc;
                    } else {
                        const float wb = float(j), wa = float(i - j), wc = float(n - i);
                        for (int c = 0; c < 3; ++c) p[c] = bk[c] * wb + kA[k + 1][c] * wa + kC * wc;
                    }
                    const float u = game::Zero_atan2(p[2], p[0]) / kHalfPi;
                    const float el = game::Zero_atan2(p[1], std::sqrt(p[0] * p[0] + p[2] * p[2]));
                    // the turn about Y, then the Angle's rotation, then normalised
                    float q[3];
                    for (int c = 0; c < 3; ++c) q[c] = p[0] * kTurn[b][0][c] + p[1] * kTurn[b][1][c] + p[2] * kTurn[b][2][c];
                    const float x = q[0] * ca + q[1] * 0.0f + q[2] * sa;
                    const float z = q[0] * -sa + q[1] * 0.0f + q[2] * ca;
                    const float y = q[0] * 0.0f + q[1] * 1.0f + q[2] * 0.0f;
                    const float len = std::sqrt(x * x + y * y + z * z);
                    const float inv = len != 0.0f ? 1.0f / len : 0.0f;
                    render::MeshVertex v;
                    v.pos[0] = x * inv, v.pos[1] = y * inv, v.pos[2] = z * inv;
                    if (textured) {
                        v.uv[0] = kUOffset[b] + u * 0.25f;
                        v.uv[1] = 0.0f + (1.0f - el / kHalfPi);
                    }
                    // the colour: the ambient plus each light within its range of the vertex's direction
                    float col[3] = {env.ambient[0], env.ambient[1], env.ambient[2]};
                    for (const SkyLight& l : env.lights) {
                        if (!(0.0f < l.range)) continue;
                        const float d0 = v.pos[0] - l.dir[0], d1 = v.pos[1] - l.dir[1], d2 = v.pos[2] - l.dir[2];
                        float d = d0 * d0 + d1 * d1 + d2 * d2;
                        d = d * (1.0f / std::sqrt(d));
                        if (d < l.range) {
                            const float w = std::pow(1.0f - d * (1.0f / l.range), l.attenuation);
                            col[0] += l.colour[0] * w, col[1] += l.colour[1] * w, col[2] += l.colour[2] * w;
                        }
                    }
                    ++count;
                    out.vertices.push_back(v);
                    const float lum = col[0] * 0.29f + col[1] * 0.65f + col[2] * 0.036f;
                    sum += lum;
                    // SkyDome::Build 0x10332db7 stores the light colour and
                    // its scaled luminance as the texture interpolation weight.
                    if (layered) {
                        auto byte = [](float x) { return uint32_t(std::clamp(x, 0.f, 1.f) * 255.f); };
                        const auto r = byte(col[0]), g = byte(col[1]), b = byte(col[2]);
                        const auto a = byte(env.intensityScale * lum);
                        out.d3dColours.push_back(a << 24 | r << 16 | g << 8 | b);
                        out.colours.push_back(a << 24 | b << 16 | g << 8 | r);
                        continue;
                    }
                    const float grey = std::clamp(scale * lum * 4.0f, 0.0f, 1.0f);
                    const uint32_t g = uint32_t(int(grey * 255.0f)) & 0xff;
                    out.d3dColours.push_back(0xff000000u | g << 16 | g << 8 | g);
                    const uint32_t m = (g << 7) / 0xff, a = (0xffu << 7) / 0xff;  // BuildMeshDma_TriList
                    out.colours.push_back(m | m << 8 | m << 16 | a << 24);
                }
            }
            for (int r = 0; r < n; ++r) {
                for (int c = 0; c < n; ++c) {
                    const uint32_t a = base + uint32_t((r + 1) * (n + 1) + c), bb = base + uint32_t(r * (n + 1) + c);
                    const uint32_t tri[6] = {a, bb, a + 1, a + 1, bb, bb + 1};
                    out.indices.insert(out.indices.end(), tri, tri + 6);
                }
            }
            base += uint32_t(perPatch);
        }
    }
    out.intensity = count ? sum / float(count) : 0.0f;
    return out;
}

FlatGrid BuildFlatGrid(const FlatEnvironment& env, uint32_t flatColour, float far, float cotHalfFov, float rightX,
                       float rightZ, float height0) {
    FlatGrid g;
    const float extent = far / cotHalfFov;
    const int nx = int(far * 0.00390625f), nz = int(extent * 0.00390625f);
    g.nx = nx, g.nz = nz;
    if (nx <= 0 || nz <= 0) return g;
    float len = rightX * rightX + rightZ * rightZ, rx = 0.0f, rz = 1.0f;
    if (0.0001f < len) {
        len = 1.0f / std::sqrt(len);
        rx = rightX * len, rz = rightZ * len;
    }
    const float stepZx = extent * rz / float(nz), stepXx = far * rx / float(nx);
    const float stepZz = extent * -rx / float(nz), stepXz = far * rz / float(nx);
    const float dh = env.height[1] - env.height[0];
    const float tile = 1.0f / env.tileSize;
    const float inv = 1.0f / float(nx);
    // the colour x 4, clamped (Color's R, G, B bytes), the alpha by the distance
    auto x4 = [](uint32_t c) { return std::min(c << 2, 0xffu); };
    const uint32_t rgb = x4(flatColour >> 16 & 0xff) << 16 | x4(flatColour >> 8 & 0xff) << 8 | x4(flatColour & 0xff);
    const float alpha = float(flatColour >> 24);
    for (int i = -nx; i <= nx; ++i) {
        for (int j = -nz; j <= nz; ++j) {
            const float r2 = float(j * j + i * i) * inv * inv;
            const uint32_t a = r2 < 1.0f ? uint32_t(int(alpha * (1.0f - r2))) & 0xff : 0u;
            render::MeshVertex v;
            v.pos[0] = float(j) * stepZx + float(i) * stepXx;
            v.pos[1] = height0 + dh * r2;
            v.pos[2] = float(j) * stepZz + float(i) * stepXz;
            v.uv[0] = v.uv[2] = tile * v.pos[0];
            v.uv[1] = v.uv[3] = tile * v.pos[2];
            g.vertices.push_back(v);
            const uint32_t d3d = a << 24 | rgb;
            g.d3dColours.push_back(d3d);
            auto m = [](uint32_t c) { return (c << 7) / 0xff; };  // BuildMeshDma_TriList
            g.colours.push_back(m(d3d >> 16 & 0xff) | m(d3d >> 8 & 0xff) << 8 | m(d3d & 0xff) << 16 | m(a) << 24);
        }
    }
    const uint32_t w = uint32_t(nz * 2 + 1);
    uint32_t a = 0;
    for (int row = 0; row < nx * 2; ++row, ++a) {
        for (int c = 0; c < nz * 2; ++c, ++a) {
            const uint32_t tri[6] = {a, a + 1, a + w, a + w + 1, a + w, a + 1};
            g.indices.insert(g.indices.end(), tri, tri + 6);
        }
    }
    return g;
}

scene::Mat4 FlatTextureMatrix(const FlatEnvironment& env, int layer, float time, float camX, float camZ) {
    const FlatLayer& l = env.layers[layer];
    const float tile = 1.0f / env.tileSize;
    const float u = std::fmod(l.offset[0] + time * tile * l.speed[0], 1.0f);
    const float v = std::fmod(l.offset[1] + time * tile * l.speed[1], 1.0f);
    scene::Mat4 m;
    m.m[3][0] = tile * camX * 0.4f + u;
    m.m[3][1] = tile * camZ * 0.4f + v;
    return m;
}

namespace {
void BuildDome() {
    DomeEnvironment& d = gDome;
    scene::Scene* sc = gVideo.scene;
    if (!sc) return;
    int surface = -1;
    if (!d.texture.empty() && gVideo.findSurface) surface = gVideo.findSurface(d.texture.c_str());
    float brightness = 0.0f;  // g_Brightness = 0, then the CLUT's brightest entry
    if (surface >= 0 && gVideo.makeClutOpaque && !gVideo.makeClutOpaque(surface, &brightness)) {
        gErrors.push_back("SkyDome::Build: " + d.texture + ": no CLUT (the original never returns for it)");
        brightness = 0.0f;
    }
    // the material "dome": flags 0x1208 (+0x5c 0x08, class 0x12), the custom state group
    scene::MaterialDesc desc;
    desc.nameCrc = CalcStrID("dome");
    desc.b5c = 0x08;
    desc.type = 0x12;
    desc.surfaceCount = surface >= 0 ? 1 : 0;
    scene::SceneMaterial sm;
    sm.m = scene::CreateMaterial(desc);
    sm.m.states = scene::EffectiveStates(0x08, kDomeStates, int(sizeof kDomeStates / sizeof kDomeStates[0]));
    sm.surfaceCount = desc.surfaceCount;
    sm.surfaces[0] = surface;
    sm.fixedPipeline = true;

    const bool layered = gVideo.layeredDome && surface >= 0;
    if (layered) sm.combine = render::TextureCombine::Dome;
    DomeMesh dm = BuildDomeMesh(d, surface >= 0, layered);
    auto geo = std::make_shared<scene::MeshGeometry>();
    geo->vertices = std::move(dm.vertices);
    geo->indices = std::move(dm.indices);
    geo->runs.push_back({0, uint32_t(geo->indices.size()), true});
    auto col = std::make_shared<scene::MeshColours>();
    col->rgba = std::move(dm.colours);
    scene::Primitive prim;
    prim.kind = scene::PrimitiveKind::Static;
    prim.geometry = geo;
    prim.colours = col;
    prim.descFlags = surface >= 0 ? 0x110u : 0x10u;
    prim.lighting = 0;

    if (d.builtFor != sc || d.node < 0 || size_t(d.node) >= sc->nodes.size()) {
        d.builtFor = sc;
        d.material = int(sc->materials.size());
        sc->materials.push_back(sm);
        d.mesh = int(sc->meshes.size());
        sc->meshes.emplace_back();
        d.node = int(sc->nodes.size());
        sc->nodes.emplace_back();
    } else {
        sc->materials[size_t(d.material)] = sm;
        sc->TablesChanged();
    }
    prim.material = d.material;
    scene::Mesh& mesh = sc->meshes[size_t(d.mesh)];
    mesh = scene::Mesh{};
    mesh.prims.push_back(prim);
    scene::Node& node = sc->nodes[size_t(d.node)];
    node = scene::Node{};
    node.mesh = d.mesh;
    // g_Intensity, g_Brightness and g_IntensityScale (+0x108): the bloom's FIX values in Render_Xbox
    sc->bloom.intensity = dm.intensity;
    sc->bloom.brightness = brightness;
    sc->bloom.intensityScale = d.intensityScale;
}

void BuildFlat() {  // SkyFlat::Build 0x312498: the layers' textures, the material "flat"
    FlatEnvironment& f = gFlat;
    for (int i = 0; i < 2; ++i)
        f.surface[i] = gVideo.findSurface && !f.layers[i].texture.empty() ? gVideo.findSurface(f.layers[i].texture.c_str()) : -1;
    for (FlatLayer& l : f.layers) l.texMatrix = scene::Mat4{};
    f.textureCount = 0;
    scene::Scene* sc = gVideo.scene;
    if (!sc) return;
    // ZeroMaterialDesc {CalcStrID("flat"), flags 0x1208, 0, 2 surfaces}; the state group by Modulate (both lists
    // are the same)
    scene::MaterialDesc desc;
    desc.nameCrc = CalcStrID("flat");
    desc.b5c = 0x08;
    desc.type = 0x12;
    desc.surfaceCount = 2;
    scene::SceneMaterial sm;
    sm.m = scene::CreateMaterial(desc);
    sm.m.states = scene::EffectiveStates(0x08, kFlatStates, int(sizeof kFlatStates / sizeof kFlatStates[0]));
    sm.surfaceCount = 2;
    sm.surfaces[0] = f.surface[0];
    sm.surfaces[1] = f.surface[1];
    if (gVideo.layeredClouds && f.surface[0] >= 0 && f.surface[1] >= 0)
        sm.combine = render::TextureCombine::Clouds;
    sm.fixedPipeline = true;
    if (f.builtFor != sc || f.material < 0 || size_t(f.material) >= sc->materials.size()) {
        f.builtFor = sc;
        f.material = int(sc->materials.size());
        sc->materials.push_back(sm);
        f.node = f.mesh = -1;
    } else {
        sc->materials[size_t(f.material)] = sm;
        sc->TablesChanged();
    }
}

// the camera object's world matrix (the inverse of the Zero view): position and right axis (world row 0)
void CameraWorld(const scene::Scene& sc, float pos[3], float right[3]) {
    const scene::Mat4& v = sc.Camera().view;
    for (int k = 0; k < 3; ++k) {
        pos[k] = -(v.m[3][0] * v.m[k][0] + v.m[3][1] * v.m[k][1] + v.m[3][2] * v.m[k][2]);
        right[k] = v.m[k][0];
    }
}

// SkyFlat::Submit 0x3127a8
void SubmitFlat(render::DisplayList& list, scene::RenderStats* st) {
    FlatEnvironment& f = gFlat;
    scene::Scene* sc = gVideo.scene;
    if (!sc || f.builtFor != sc || f.material < 0) return;
    float cam[3], right[3];
    CameraWorld(*sc, cam, right);
    const float time = ZeroTime::GetTime();
    for (int i = 0; i < 2; ++i) f.layers[i].texMatrix = FlatTextureMatrix(f, i, time, cam[0], cam[2]);
    if (!f.grid) {  // the first Submit: the grid, then RenderXBoxMesh (here: the scene mesh)
        RememberFlatView();
        FlatGrid g = BuildFlatGrid(f, gInfo.flatColour, sc->CameraFar(), f.firstProj,
                                   f.firstRightX, f.firstRightZ, f.firstHeight);
        f.grid = std::make_shared<scene::MeshGeometry>();
        f.grid->vertices = std::move(g.vertices);
        f.grid->indices = std::move(g.indices);
        f.grid->runs.push_back({0, uint32_t(f.grid->indices.size()), true});
        f.gridColours = std::make_shared<scene::MeshColours>();
        f.gridColours->rgba = std::move(g.colours);
    }
    if (f.node < 0 || size_t(f.node) >= sc->nodes.size()) {
        scene::Primitive prim;
        prim.kind = scene::PrimitiveKind::Static;
        prim.geometry = f.grid;
        prim.colours = f.gridColours;
        prim.descFlags = 0x210;
        prim.lighting = 0;
        prim.material = f.material;
        f.mesh = int(sc->meshes.size());
        sc->meshes.emplace_back();
        sc->meshes.back().prims.push_back(prim);
        f.node = int(sc->nodes.size());
        sc->nodes.emplace_back();
        sc->nodes.back().mesh = f.mesh;
    }
    // ZeroVideo::SetMatrices: identity at the camera's x and z (y 0); layer 0's texture matrix on MMI::gTextureStack,
    // layer 1's in the misc vectors (PS2_DownloadMiscVectors), then the material's render
    scene::Mat4 w;
    w.m[3][0] = cam[0], w.m[3][1] = 0.0f, w.m[3][2] = cam[2];
    sc->SetLocal(f.node, w);
    const scene::Mat4 tex[2] = {f.layers[0].texMatrix, f.layers[1].texMatrix};
    sc->RenderNow(f.node, list, st, 0x7, tex);
}

// SkyDome::Submit 0x3115e0
void SubmitDome(render::DisplayList& list, scene::RenderStats* st) {
    DomeEnvironment& d = gDome;
    scene::Scene* sc = gVideo.scene;
    if (!sc || d.builtFor != sc || d.node < 0) return;
    float cam[3], right[3];
    CameraWorld(*sc, cam, right);
    scene::Mat4 w;
    const float r = gInfo.visibilityRange;
    w.m[0][0] = r, w.m[1][1] = r, w.m[2][2] = r;
    w.m[3][0] = cam[0], w.m[3][1] = 0.0f, w.m[3][2] = cam[2], w.m[3][3] = 1.0f;
    sc->SetLocal(d.node, w);
    sc->RenderNow(d.node, list, st);
}
}  // namespace

// ---- SkyHorizon

void Init_Sky() {
    // LoadMission can reuse the previous scene address with entirely new mesh tables.
    gDome.builtFor = gFlat.builtFor = nullptr;
    gInfo = SkyInfo{};  // (SkyFlat::Init and SkyDome::Init are empty: both environments keep their values)
    gErrors.clear();
}

void Load_Sky(const char* name) {
    std::vector<std::string> errs;
    config::ProcessConfig(name, SkyScope, false, &errs);
    gErrors.insert(gErrors.end(), errs.begin(), errs.end());
    BuildFlat();
    BuildDome();
}

void Build_Sky() {
    // (the sun texture and light: SunInfo has none in the shipped levels; the ambient render state 0x25 has no case
    // in SetPS2RenderState)
    if (gVideo.setVisibilityRange) gVideo.setVisibilityRange(gInfo.visibilityRange);  // SetTerrainVisibilityRange
    if (scene::Scene* sc = gVideo.scene) {
        sc->fog.start = gInfo.fogStart;      // SetTerrainFogRange: render states 0x17 / 0x18
        sc->fog.end = gInfo.fogEnd;
        sc->fog.colour = gInfo.fogColour;    // SetTerrainFogColor: 0x15
        sc->fog.density = gInfo.fogDensity;  // SetTerrainFogDensity: 0x19
    }
    // SetTerrainFogType: render state 0x16 (no case in SetPS2RenderState)
    gOriginalInfo = gInfo;  // skyOriginalInfo = skyInfo
}

void RememberFlatView() {
    auto& f = gFlat;
    const auto* sc = gVideo.scene;
    if (f.haveFirstView || !(gInfo.enable & 4) || !sc || f.builtFor != sc || f.material < 0) return;
    float cam[3], right[3];
    CameraWorld(*sc, cam, right);
    f.firstHeight = f.height[0];
    if (gInfo.enable & 0x200) f.firstHeight += cam[1];
    f.firstRightX = right[0];
    f.firstRightZ = right[2];
    f.firstProj = sc->Camera().proj.m[2][0];
    f.haveFirstView = true;
}

void Draw_Sky(render::DisplayList& list, scene::RenderStats* st) {
    scene::Scene* sc = gVideo.scene;
    if (!sc) return;
    const float far = sc->CameraFar(), vis = gInfo.visibilityRange;
    sc->SetCameraFar(1500.0f);
    gInfo.visibilityRange = 1500.0f;
    if (gInfo.enable & 1) {
        SubmitDome(list, st);
        // SkyPuff::Submit: no puffs (nothing configures them)
    }
    if (gInfo.enable & 4) SubmitFlat(list, st);  // (SetFrameBufferWriteMask 0xffffff around it: RenderNow's RGB mask)
    sc->SetCameraFar(far);
    gInfo.visibilityRange = vis;
}

}  // namespace fsw::sky
