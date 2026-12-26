#pragma once
#include "platform/gxm_display.h"
#include "platform/gxm_slim.h"
#include "render/display_list.h"

namespace fsw::gxm {

inline bool mergePcLightmaps = true;
inline bool directPcUv = true;
inline bool shortPcSky = true;
// Select the PS2 source-over equation for the imported cloud grid
// before loading fragment programs. A native PS2 sky has two draws.
inline bool gsClouds = false;

inline bool clipHeat = true;
inline bool cullFaintParticles = true;

struct Output {
    int brightness = 100;
    int tone = 0;  // 0 the frame as drawn, 1 PS2 (PCSX2 midtone fit), 2 PC (display ramp, render/display_remap.h)
    bool dither = false;
    int height = Height;
    bool halfRate = false;
};

class Renderer {
public:
    Renderer() = default;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer();
    bool init();
    bool initVolumeProgram();
    bool present(const render::DisplayList& list, Output output = {});
    // Split present at the last access to the live texture and mesh stores.
    // One matching record() must complete before the next prepare() or upload.
    bool prepare(const render::DisplayList& list);
    bool record(const render::DisplayList& list, Output output, bool onHelper);
    // The next present would not wait for the GPU (frame n waits until frame n - 2 is done).
    bool idle() const;
    // For another renderer that takes over for a while, between two frames of this one
    Display& screen() { return display; }
    // A texture into GPU memory now, between frames (render::TextureStore::uploadNow).
    bool uploadTexture(render::TextureId id);
    // Between levels: what the last one had in GPU memory goes before the next one's textures are uploaded. Waits for
    // the pictures on their way.
    void releaseDestroyed();
    // The PC bloom and visibility chains as one kernel per axis (default)
    // or pass by pass like the desktop renderer.
    // halfVertical (with halfBloom): the bloom's vertical axis also at half size, then one
    // bilinear tap per frame pixel ([vita] half_bloom_vertical, default on).
    void setSeparableEffects(bool on, bool halfBloom = false, bool halfVertical = true, bool compactBloom = true);
    // Diagnostic per-scene GPU timing (Display::setTiming).
    void setGpuTiming(bool on);
    // Every draw with the general draw.fp (the build before the
    // specialised programs), for A / B comparisons.
    void setGeneralProgram(bool on);
    // Every mesh draw with the general mesh.vp instead of the specialised
    // vertex program for its objects (A / B).
    void setGeneralMeshProgram(bool on);
    // Display-list draws that reach outside their scissor rectangle are
    // clipped on the CPU (default) instead of drawn with discard.
    void setScissorClip(bool on);
    // Half precision colour maths in the common draw programs (off by
    // default: about one level of difference in bright texels).
    void setHalfPrograms(bool on);
    void setFastPrograms(bool on);
    // A shadow volume's Increment / Decrement stencil passes as one two-sided draw
    // ([vita] two_sided_volumes: 1 default, 0 two draws as before; 2 the opposite face convention, wrong: a test).
    void setTwoSidedVolumes(int mode);
    // Opt-in: below native resolution scan out the scene size and let the
    // display scale it (no GPU upscale pass; [display] display_scaling=1).
    void setDisplayScaling(bool on);
    // GPU self-test ([vita] gpu_selftest): the synthetic table (full-screen
    // layers per program, texture format and layout) and the replay of one
    // shown frame with forced program sets. Both write to boot.log.
    bool selfTest();
    void measureFrame(const render::DisplayList& list, Output output, const char* tag);
    // Draws of the last presentation that ran a program with discard.
    unsigned discardDraws = 0;
    // Last presentation, excluding resident mesh buffers.
    unsigned streamBytes = 0, ringBytes = 0;
    // Microseconds the last presentation waited for the GPU to finish the frame before the previous one.
    unsigned long long finishWaitUs = 0;
    // Scenes and surface traffic of the last presentation, and the texels
    // its full-screen passes sampled (one per bilinear fetch).
    SceneStats scenes;
    unsigned long long texels = 0;
private:
    Display display;
    bool gpuTiming = false;
    bool displayScaling = false;
    struct State;
    State* state = nullptr;
};
}
