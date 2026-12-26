#pragma once
// The renderer core's Vulkan backend: replays the display's shown frame (engine/render/display_list.h) on the native
// target every display frame, between the display picture and the debug overlay.
//   - pipelines keyed by the draw's native state (render/draw_state.h: blend, write mask, depth test / write, culling,
//     topology, vertex or mesh input), created on use;
//   - vertex draws through gs.vert; mesh draws (indexed native meshes from render::Meshes(), uploaded on first use)
//     through mesh.vert, which runs the mesh shading (render/mesh_uniforms.h) with the frame's MeshUniforms and bone
//     matrices from storage buffers;
//   - the pixel pipeline in gs.frag (texture function, fog, alpha test incl. the alpha-fail second pass, region wrap);
//   - textures from render::Textures() uploaded on first use and again when their version changes (dynamic
//     textures: video frames, render textures), freed when destroyed;
//   - full-screen effects (render/fs_effects.h, DrawKind::Effect): the frame pass ends, the effect's passes run
//     through fx.vert / fx.frag on render targets at the output's resolution (and on the frame, whose whole alpha
//     byte is kept in a second attachment and whose depth they test and sample), then the frame pass goes on;
//   - the frame -> output mapping from render::ComputeFrameLayout (the one place the aspect enters), per-draw
//     scissor mapped the same way; the optional 16-bit dithered display remap in remap.frag.
// Stats of the last frame for the debug overlay and the tests.
#include <cstdint>
#include <chrono>
#include <filesystem>

namespace fsw::vkgs {

struct VideoOptions {
    int brightness = 100;
    int tone = 0;  // the colour tone of the output: 0 the frame as drawn, 1 PS2 (PCSX2 midtone fit), 2 PC (display ramp)
    int msaa = 0;  // MSAA samples of the frame (0 / 1 off, 2, 4, 8; at most what the device supports)
    int anisotropy = 1, filter = 0;
    bool fsr = false, dynamic = false;
    int target = 50, minimum = 60;
    int mipSkip = 0;
    bool ps2Picture = false;
    int internalHeight = 0;
    // QoL render scale: the scene drawn at this percentage of the chosen resolution (internalHeight, or the output's
    // without one) and scaled up at presentation; FSR 1 and dynamic resolution pick their own
    int renderScale = 100;
    // [display] fx_separable: the PC bloom / visibility blur chain (10 and 8 full-size passes) drawn as three passes
    // with one combined kernel (render/blur_kernel.h, as on the Vita); half_bloom: the bloom's mask and first axis at
    // half size. Both change the picture slightly; off by default
    bool separable = false, halfBloom = false;
};
void configure(VideoOptions options);
void setPoseFraction(float fraction);
bool dynamicResolution();
void recordRenderTime(float seconds);

bool init();      // registers the hooks with the display (no-op on a null display)
void shutdown();

struct Stats {
    uint32_t lanes = 1;
    uint32_t draws = 0, vertices = 0, pipelines = 0, textures = 0, inexactBlends = 0, alphaTestPasses2 = 0, effects = 0, textureSets = 0;
    uint32_t discardDraws = 0;  // draw passes whose pipeline can discard (an alpha test that can fail)
    uint32_t objects = 0;  // the meshes in the draws, or the parts of them that can be seen
    uint32_t hidden = 0;   // a headset's: the level's meshes left out because walls hide them (render/behind_walls.h)
    uint32_t finer = 0;    // of one eye's: those that nothing but the finer rows at the horizon hides
    float hiddenMs = 0;    // the time to find them
    uint32_t volumes = 0, volumesBehind = 0;  // shadow volumes, and those whose faces behind what is seen are counted
};
Stats lastFrameStats();
// Tools (model-view --frame32 / --depth24): Remap16 frames reach the output as the 32-bit frame itself (1), without
// RGBREMAP's 16-bit dithered conversion, or as its Z buffer (2: R = Z bits 0..7, G 8..15, B 16..23), for comparisons
// with GS memory dumps; 0 = the remap
void setRemapBypass(int mode);
// Before init(): the file that keeps the driver's compiled pipelines and the pipeline keys between runs (empty: none)
void setPipelineCache(const std::filesystem::path& file);
// After init() and the first configure(), before the game's first picture: the pipelines that the game will want
// (vk_pipeline_list.h) are made on several threads. True when all are there, false after `most`: ask again, and show a page
// meanwhile (pipelinesDone: 0..1 for its bar). From the cache file they are there in some milliseconds.
bool pipelinesReady(std::chrono::milliseconds most);
float pipelinesDone();
// Those that a picture had to wait for since then: none, when the list is complete
int latePipelines();
// Writes the pipeline cache file now when pipelines were made since it was last written (else a thread does so within ten
// seconds, which an Android app killed in the background may not reach). True when it wrote.
bool flushPipelineCache();

}  // namespace fsw::vkgs
