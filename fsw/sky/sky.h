#pragma once
// The sky (C:/FSW/FSW/Sky, SLES_531.14): the level's "level.sky" settings, the sky dome, and Draw_Sky at the start of
// every frame.
//
//   Init_Sky 0x3141e0 (mission start)   the SKY_INFO defaults (SkyInfo below), SkyFlat / SkyDome Init
//   Load_Sky 0x314cf8 ("level.sky", from GameSimWorld::LoadAll's WRLD record)  ProcessConfig with the dispatch
//       FUN_00314ad8 (by the top-level function's CalcLowerCRC): SkyInfo 0x9e368c20 (ProcessSkyInfo 0x3152e8),
//       SunInfo 0xd3f627df (ProcessSunInfo 0x315698), DomeInfo 0xe908f283 (ProcessDomeInfo 0x311768), FlatInfo
//       0xf08dc485 (ProcessFlatInfo 0x3131b0), BloomInfo 0x18b0f73f, GodRaysInfo 0xcf031082, PlanetInfo 0xab5b7825,
//       ParticleStormInfo 0xa4982fea, EnvTexture 0x6bf2e232 (strncpy 0x20); then SkyFlat::Build, SkyDome::Build
//   Build_Sky 0x314360                  the sun texture / light, the ambient render state 0x25 (no case in
//       SetPS2RenderState), SetTerrainVisibilityRange (the camera's far distance), SetTerrainFogRange / Color /
//       Density / Type (render states 0x17 / 0x18, 0x15, 0x19, 0x16), skyOriginalInfo = skyInfo
//   Draw_Sky 0x314d90 (CSceneManager::Render_Xbox's first step, gfx mode 0)  ZeroCamera::SetZoom with far 1500 (and
//       the visibility range 1500 meanwhile); Enable bit 0: SkyDome::Submit and SkyPuff::Submit; bit 2: SkyFlat::Submit
//       with the frame buffer write mask 0xffffff (RGB, not alpha); then the far distance back
//
//   SkyDome (C:/FSW/FSW/Sky/PS2/SkyDome.cpp; CSkyDomeEnvironment 0x834 bytes, one for the process: Get 0x310438
//   allocates it once, nothing resets it between levels)
//     +0 DomeSize (default 4), +4 Texture name, +0x104 Angle / 360, +0x108 IntensityScale (1.5), +0x10c..+0x114 Ambient
//     / 255 (0.2 each), +0x118 32 lights of 0x38: +4 / +8 Position (azimuth, elevation, radians), +0x10 Range, +0x14
//     Attenuation, +0x18..+0x20 the direction (sin(pi/2 - el) cos az, cos(pi/2 - el), sin(pi/2 - el) sin az),
//     +0x24 SunRelative, +0x28..+0x30 Color / 255; +0x818 Light count
//   SkyDome::Build 0x3104b8 (BuildDome below): the texture (XBVideo::UseSurface by name) with its CLUT alpha forced to
//     0xff and g_Brightness = the brightest CLUT entry; material "dome" (ZeroMaterialDesc flags 0x1208: +0x5c 0x08,
//     class 0x12 XBCustomMaterial) with the state group DAT_0072eba0 {alpha blend 0, src 2, dest 1, Z enable 1, Z
//     write 0, cull none, 0x24 0, fog 0} (texture stages: wrap U / V); the vertices, colours and g_Intensity;
//     RenderXBoxMesh converts them into a mesh at build time (here: the scene mesh of the dome)
//   SkyDome::Submit 0x3115e0: world = identity x the visibility range (1500 in Draw_Sky), at the camera's x and z
//     (y 0), ZeroObject::Render(4) (drawn at once). In the running game the dome draws with g_PS2shader_Decal (its
//     PS2 MATERIAL's shader, read in the PCSX2 rig), one layer, white layer colour.
//   SkyPuff::Submit 0x315fc8: draws skyPuffInfo's puffs; nothing in the level files configures any (FUN_00314ad8 has
//     no case for them), so the count stays 0 and it draws nothing.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "render/display_list.h"
#include "render/mesh_uniforms.h"
#include "scene/scene.h"

namespace fsw::config {
class FScope;
}

namespace fsw::sky {

// SKY_INFO (skyInfo 0x72f1d8.., the Init_Sky defaults)
struct SkyInfo {
    uint32_t fogColour = 0xff645037;  // ZeroColor (B, G, R, A bytes): FogColor(R, G, B)
    float fogStart = 50.0f, fogEnd = 200.0f;  // FogRange
    float fogDensity = 0.03f;
    int fogType = 1;
    float visibilityRange = 500.0f;
    bool heatShimmer = true;
    float heatDistort = 5.0f, heatSpeed = 0.3f, heatUVScale[2] = {1.5f, 0.5f}, heatDist = 26.0f;
    float heatHeights[4] = {0.0f, 0.3f, 0.5f, 2.0f};
    bool bloom = true;  // PAL skies without BloomInfo leave the quality setting in control
    bool antialias = true;
    float antialiasFactor = 0.15f;
    float sunAngle = 3.14159274f;     // SunInfo Angle (radians)
    uint32_t sunColour = 0xff808080;  // SunInfo Color
    uint32_t sunAmbient = 0;          // SunInfo SunAmbient
    float sunPosition[2] = {0, 0};    // SunInfo SunPosition
    uint32_t ambientColour = 0xff1e1e1e;  // AmbientColor
    uint32_t flatColour = 0xff808080;     // FlatInfo Color (R, G, B, A)
    std::string sunTexture;               // SunInfo Texture
    std::string envBitmap;                // EnvTexture
    uint32_t enable = 1;                  // Enable (DAT_0072f25c): bit 0 dome, bit 2 flat, bit 9 flat follows the camera height
};

struct SkyLight {  // _SkyLight_t (0x38)
    float azimuth = 0, elevation = 0;  // +4, +8
    float range = 0, attenuation = 0;  // +0x10, +0x14
    float dir[3] = {0, 0, 0};          // +0x18..
    bool sunRelative = false;          // +0x24
    float colour[3] = {0, 0, 0};       // +0x28..
};

struct DomeEnvironment {  // CSkyDomeEnvironment
    int domeSize = 4;
    std::string texture;
    float angle = 0;  // turns
    float intensityScale = 1.5f;
    float ambient[3] = {0.2f, 0.2f, 0.2f};
    SkyLight lights[32];
    int lightCount = 0;
    // the built dome in the scene (+0x81c object, +0x820 mesh, +0x830 material)
    scene::Scene* builtFor = nullptr;
    int node = -1, mesh = -1, material = -1;
};

struct FlatLayer {  // CSkyFlatEnvironment +0x10 + i * 0x150
    std::string texture;      // +0 (0x100 bytes)
    float offset[2] = {0, 0}; // +0x100 (nothing in ProcessFlatInfo sets it)
    float speed[2] = {0, 0};  // +0x108 TextureSpeed
    scene::Mat4 texMatrix;    // +0x110 (SkyFlat::Submit: the layer's scroll)
};
struct FlatEnvironment {  // CSkyFlatEnvironment (ProcessFlatInfo)
    FlatLayer layers[2];
    int textureCount = 0;     // gp-0x657c: the Texture() calls so far (Build resets it)
    float height[2] = {0, 0}; // +0x2bc / +0x2c0
    int modulate = 0;         // +0x2c4
    float tileSize = 0;       // +0x2c8
    bool fadeEnable = false;  // +0x2cc
    float fadeRange[2] = {0, 0};  // +0x2d0 / +0x2d4
    int surface[2] = {-1, -1};    // +0x2b0.. the layers' textures (SkyFlat::Build)
    // +0x2e4: the grid (ZeroRenderDescriptor, flags 0x210) the first SkyFlat::Submit makes; nothing ever releases it,
    // so it stays as that first frame made it (its camera's height and axes) for the rest of the process
    // SkyFlat samples its axes and height once, even if presentation is capped.
    bool haveFirstView = false;
    float firstRightX = 0, firstRightZ = 0, firstHeight = 0, firstProj = 0;
    std::shared_ptr<scene::MeshGeometry> grid;
    std::shared_ptr<scene::MeshColours> gridColours;
    // +0 the material "flat" (SkyFlat::Build) and the grid's scene node
    scene::Scene* builtFor = nullptr;
    int node = -1, mesh = -1, material = -1;
};

// The dome's geometry as SkyDome::Build makes it (12 patches of (DomeSize + 1)^2 vertices: four turns of the three
// quads of an octant, each split along its diagonal; triangles (a, b, a + 1), (a + 1, b, b + 1) per cell), its
// colours (grey from the lights: clamp(max(IntensityScale, 1) x 4 x (0.29 R + 0.65 G + 0.036 B)), alpha 0xff) as the
// mesh program reads them ((c << 7) / 255, BuildMeshDma_TriList), and g_Intensity (the average luminance).
struct DomeMesh {
    std::vector<render::MeshVertex> vertices;
    std::vector<uint32_t> colours;  // R | G << 8 | B << 16 | A << 24, 0x80 = 1.0
    std::vector<uint32_t> d3dColours;  // the colours as Build writes them (0xffYYYYYY, 255 = 1.0)
    std::vector<uint32_t> indices;
    float intensity = 0;
};
DomeMesh BuildDomeMesh(const DomeEnvironment& env, bool textured, bool layered = false);

// SkyFlat::Submit's grid (made once): (2 nz + 1) x (2 nx + 1) vertices, nx = (int)(far / 256), nz = (int)(far /
// cot(fov / 2) / 256) (the extent at the far distance across the view), along the camera's right axis (rightX, rightZ:
// its world row 0 in the XZ plane) and the perpendicular; height h0 + (h1 - h0) r^2 with r^2 = (i^2 + j^2) / nx^2;
// both layers' UVs the position's (x, z) / TileSize; the colour Color x 4 (clamped) with the alpha A x (1 - r^2)
// inside r^2 < 1 and 0 outside; triangles (a, a + 1, a + w), (a + w + 1, a + w, a + 1) per cell, w = 2 nz + 1.
struct FlatGrid {
    std::vector<render::MeshVertex> vertices;
    std::vector<uint32_t> colours;     // as the mesh program reads them (BuildMeshDma_TriList: (c << 7) / 255)
    std::vector<uint32_t> d3dColours;  // as Submit writes them (A << 24 | R << 16 | G << 8 | B)
    std::vector<uint32_t> indices;
    int nx = 0, nz = 0;
};
FlatGrid BuildFlatGrid(const FlatEnvironment& env, uint32_t flatColour, float far, float cotHalfFov, float rightX,
                       float rightZ, float height0);
// The layer's texture matrix of one frame: identity with the translation (x 0.4 / TileSize + fmod(offset0 + t speed0 /
// TileSize, 1), z 0.4 / TileSize + fmod(offset1 + t speed1 / TileSize, 1)) (camera x, z; t = ZeroTime::GetTime)
scene::Mat4 FlatTextureMatrix(const FlatEnvironment& env, int layer, float time, float camX, float camZ);

// What the sky needs of the video side (ZeroVideo::s_pVideo): the scene it draws into, the level's surfaces by name
// (XBVideo::UseSurface: the scene texture index, -1 if none) and SkyDome::Build's CLUT change (the importer's).
struct SkyVideo {
    scene::Scene* scene = nullptr;
    bool layeredDome = false;
    bool layeredClouds = false;
    std::function<int(const char*)> findSurface;
    std::function<bool(int surface, float* brightness)> makeClutOpaque;
    // SetTerrainVisibilityRange: ZeroCamera::SetZoom of the video camera with this far distance (the rest kept)
    std::function<void(float)> setVisibilityRange;
};
// Sets the video side and installs Draw_Sky as the scene's drawSky step.
void SetVideo(const SkyVideo& v);

SkyInfo& Info();
DomeEnvironment& Dome();
FlatEnvironment& Flat();
std::vector<std::string>& Errors();  // configuration errors (ProcessConfig's reports)

void Init_Sky();
void Load_Sky(const char* name);
void Build_Sky();
void RememberFlatView();
void Draw_Sky(render::DisplayList& list, scene::RenderStats* st);

// the configuration handlers (exposed for tests)
void ProcessSkyInfo(config::FScope* f);
void ProcessSunInfo(config::FScope* f);
void ProcessDomeInfo(config::FScope* f);
void ProcessFlatInfo(config::FScope* f);
void SkyScope(config::FScope* f);  // FUN_00314ad8

}  // namespace fsw::sky
