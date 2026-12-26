#pragma once

#include <psp2/gxm.h>

namespace fsw::gxm {

inline constexpr unsigned Width = 960, Height = 544;

// Memory traffic of the scenes begun since the last takeStats(). Colour
// surfaces are loaded and stored by every scene; depth / stencil only when
// a later pass needs the values.
struct SceneStats {
    unsigned scenes = 0, depthLoads = 0, depthStores = 0;
    unsigned long long colourBytes = 0, depthBytes = 0;
    // Timing mode only: microseconds from each scene's end until the GPU
    // is idle, by target (the frame, the effect surfaces, the display).
    unsigned long long frameUs = 0, effectUs = 0, displayUs = 0;
};

// GXM memory sizes, set before Display::init ([vita] parameter_buffer_mb).
// The default parameter buffer is SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE
// (16 MiB); a larger one avoids partial renders in dense scenes.
inline unsigned parameterBufferBytes = 32u << 20;
struct RingSizes {
    unsigned vdm = 512u << 10, vertex = 4u << 20, fragment = 4u << 20, usse = 64u << 10;
};
inline RingSizes ringSizes;

// One display per process. Offscreen and display passes share the same
// immediate context. Only the last pass of a frame queues a flip.
class Display {
public:
    Display() = default;
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;
    ~Display();

    // Without `scene` there are only the scanout buffers and the context: a renderer that brings its own surfaces
    // (platform/gxm_gpu.h) draws into scanout() and calls flip().
    int init(bool scene = true);
    void shutdown();
    int resize(unsigned width, unsigned height);
    // Target 0 has the depth / stencil surface: loadDepth keeps its values
    // from the previous scene, storeDepth writes them back for a later one.
    int begin(bool offscreen, unsigned target = 0, bool loadDepth = false, bool storeDepth = true);
    // A half-size scene on effect surface 1 or 2 (its memory, rows packed)
    // with a render target of its own: the GPU visits a quarter of the
    // tiles. halfTexture() is null when there is no such target.
    int beginHalf(unsigned target);
    const SceGxmTexture* halfTexture(unsigned target) const;
    // The last scene of a frame can signal its completion. Ending the
    // display scene (begin(false)) queues the frame for scanout.
    int end(const SceGxmNotification* done = nullptr);
    // Direct mode: target 0 is the next scanout buffer itself (native
    // size only). The caller queues it with flip() after its last scene.
    int setDirect(bool on);
    // Scan out the scene at its own size or at native resolution.
    // The display scales smaller buffers to the screen.
    int setScanout(unsigned width, unsigned height, bool halfRate);
    // The display's error code for the first scaled buffer it refused, or 0.
    static int scalingRefused();
    int flip();
    // Wait for the GPU, e.g. before freeing memory a queued scene may read.
    void finish();
    SceneStats takeStats();
    // Diagnostic: wait for the GPU after every scene to time it. Removes
    // all CPU / GPU overlap, so frame rates drop.
    void setTiming(bool on);
    SceGxmContext* context() const;
    struct Scanout {
        const SceGxmColorSurface* colour;
        SceGxmSyncObject* sync;  // for every scene on it
        const SceGxmTexture* texture;
        const void* pixels;
    };
    Scanout scanout() const;     // the buffer the next flip shows
    const void* shown() const;   // the pixels of the last flip
    const SceGxmTexture* depthTexture() const;
    const SceGxmTexture* frameTexture(unsigned target = 0) const;

private:
    struct State;
    State* state = nullptr;
};

}  // namespace fsw::gxm
