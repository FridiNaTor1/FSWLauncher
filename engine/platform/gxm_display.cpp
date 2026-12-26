#include "platform/gxm_display.h"

#include "platform/vita_platform.h"
#include "platform/vita_video.h"
#include <psp2/common_dialog.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <memory>

namespace fsw::gxm {
namespace {

// Real hardware rejects values Vita3K accepts: log the failing step and SCE error code to boot.log.
int fail(int rc, int line) {
    std::fprintf(stderr, "GXM display step at gxm_display.cpp:%d failed: 0x%08x\n", line, unsigned(rc));
    return rc;
}

struct Block {
    SceUID id = -1;
    void* data = nullptr;
    bool usse = false;

    int allocate(unsigned size, bool cdram, unsigned* fragmentOffset = nullptr) {
        const unsigned align = cdram ? 256 * 1024 : 4096;
        size = (size + align - 1) & ~(align - 1);
        id = sceKernelAllocMemBlock("FSW graphics", cdram ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW
                                                          : SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, nullptr);
        if (id < 0) return fail(id, __LINE__);
        void* base = nullptr;
        int rc = sceKernelGetMemBlockBase(id, &base);
        if (rc < 0) return fail(rc, __LINE__);
        usse = fragmentOffset != nullptr;
        rc = usse ? sceGxmMapFragmentUsseMemory(base, size, fragmentOffset)
                  : sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_RW);
        if (rc >= 0) data = base;
        return rc;
    }

    ~Block() {
        if (data) {
            if (usse) sceGxmUnmapFragmentUsseMemory(data);
            else sceGxmUnmapMemory(data);
        }
        if (id >= 0) sceKernelFreeMemBlock(id);
    }
};

constexpr unsigned FrameBytes = Width * Height * 4;
static_assert(Width % SCE_GXM_TILE_SIZEX == 0 && Height % SCE_GXM_TILE_SIZEY == 0);

// What a queued flip shows: the buffer and its size. The display scales
// lower-resolution buffers to the screen itself (hardware scaling).
struct Flip {
    void* base;
    unsigned width, height, pitch;
    bool halfRate;
};
// The first refusal of a scaled buffer, reported once by the renderer.
volatile int scaledRefused = 0;

void flipCallback(const void* payload) {
    const auto& flip = *static_cast<const Flip*>(payload);
    SceDisplayFrameBuf frame{};
    frame.size = sizeof frame;
    frame.base = flip.base;
    frame.pitch = flip.pitch;
    frame.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    frame.width = flip.width;
    frame.height = flip.height;
    // The display queue invokes callbacks in order. The previous
    // wait returned at the VBlank where its buffer became visible.
    // GPU work may already have occupied the second interval.
    static bool locked = false;
    static unsigned shown;
    if (locked && vita::holdScanout(shown, unsigned(sceDisplayGetVcount())))
        sceDisplayWaitVblankStart();
    const int rc = sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
    if (rc < 0 && flip.width != Width && !scaledRefused) scaledRefused = rc;
    sceDisplayWaitVblankStart();
    if (flip.halfRate && rc >= 0) {
        const unsigned now = unsigned(sceDisplayGetVcount());
        if (locked) {
            const unsigned elapsed = now - shown;
            if (elapsed) {
                vita::scanoutIntervals[std::min(elapsed, 4u) - 1].fetch_add(1, std::memory_order_relaxed);
                const unsigned n = vita::scanoutLogged.load(std::memory_order_relaxed);
                vita::scanoutLog[n % 1024] = "0123456789abcdefghijklmnopqrstuvwxyz"[std::min(elapsed, 35u)];
                vita::scanoutLogged.store(n + 1, std::memory_order_release);
            }
        }
        shown = now;
    }
    locked = flip.halfRate && rc >= 0;
}

}  // namespace

// Three scanout buffers and two pending flips (the console's own
// guidance for overlap): the CPU can queue a frame while the GPU still
// renders the previous one and the display shows the one before.
constexpr unsigned Buffers = 3;

struct Display::State {
    Block vdm, vertex, fragment, usse, surfaces;
    alignas(16) unsigned char host[SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE];
    SceGxmContext* ctx = nullptr;
    SceGxmRenderTarget* target = nullptr;
    // A render target covering exactly the scene size when it is below
    // native, so the GPU bins and draws only the tiles of that surface.
    SceGxmRenderTarget* sized = nullptr;
    unsigned sizedWidth = 0, sizedHeight = 0;
    // Half the scene size, on the memory of the two effect surfaces.
    SceGxmRenderTarget* half = nullptr;
    SceGxmColorSurface halfColour[2]{};
    SceGxmTexture halfMap[2]{};
    // The scanout buffers' current size and pitch (display scaling).
    unsigned outWidth = Width, outHeight = Height, outPitch = Width;
    bool halfRate = false;
    SceGxmSyncObject* sync[Buffers]{};
    SceGxmColorSurface colour[Buffers + 3]{};
    SceGxmDepthStencilSurface depth{};
    SceGxmTexture texture[3]{}, depthMap{}, scanout[Buffers]{};
    std::unique_ptr<Block> scene;
    unsigned sceneWidth = 0, sceneHeight = 0;
    unsigned back = 0, previous = Buffers - 1;
    bool active = false, offscreen = false, timing = false, direct = false;
    unsigned current = 0;
    SceneStats stats;

    void* pixels(unsigned index) const {
        return static_cast<unsigned char*>(surfaces.data) + index * FrameBytes;
    }

    int initScanout(unsigned w, unsigned h, unsigned pitch) {
        for (unsigned i = 0; i < Buffers; ++i) {
            int rc = sceGxmColorSurfaceInit(&colour[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                    SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                    SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w, h, pitch, pixels(i));
            if (rc < 0) return fail(rc, __LINE__);
            rc = pitch == w ? sceGxmTextureInitLinear(&scanout[i], pixels(i), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, 1)
                            : sceGxmTextureInitLinearStrided(&scanout[i], pixels(i), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h,
                                                             pitch * 4);
            if (rc < 0) return fail(rc, __LINE__);
            sceGxmTextureSetUAddrMode(&scanout[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&scanout[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
        }
        outWidth = w;
        outHeight = h;
        outPitch = pitch;
        return 0;
    }

    int create(bool withScene) {
        SceGxmContextParams p{};
        p.hostMem = host;
        p.hostMemSize = sizeof host;
        // The rings hold what the GPU has not read yet. With one frame in
        // flight they need two frames of commands, or sceGxmDraw waits for
        // the GPU: VDM commands (128 KiB default) and default uniform
        // buffers for up to ~2,000 draws and their alpha passes per frame.
        p.vdmRingBufferMemSize = ringSizes.vdm;
        p.vertexRingBufferMemSize = ringSizes.vertex;
        p.fragmentRingBufferMemSize = ringSizes.fragment;
        p.fragmentUsseRingBufferMemSize = ringSizes.usse;
        int rc = vdm.allocate(p.vdmRingBufferMemSize, false);
        if (rc < 0) return fail(rc, __LINE__);
        rc = vertex.allocate(p.vertexRingBufferMemSize, false);
        if (rc < 0) return fail(rc, __LINE__);
        rc = fragment.allocate(p.fragmentRingBufferMemSize, false);
        if (rc < 0) return fail(rc, __LINE__);
        rc = usse.allocate(p.fragmentUsseRingBufferMemSize, false, &p.fragmentUsseRingBufferOffset);
        if (rc < 0) return fail(rc, __LINE__);
        p.vdmRingBufferMem = vdm.data;
        p.vertexRingBufferMem = vertex.data;
        p.fragmentRingBufferMem = fragment.data;
        p.fragmentUsseRingBufferMem = usse.data;
        rc = sceGxmCreateContext(&p, &ctx);
        if (rc < 0) return fail(rc, __LINE__);
        SceGxmRenderTargetParams rt{};
        rt.width = Width;
        rt.height = Height;
        // A sizing hint in [1, SCE_GXM_MAX_SCENES_PER_RENDERTARGET] (8 on hardware; Vita3K accepted 64 and the real
        // console failed GXM initialisation). More scenes per frame than this still work.
        rt.scenesPerFrame = 8;
        rt.driverMemBlock = -1;
        rc = sceGxmCreateRenderTarget(&rt, &target);
        if (rc < 0) return fail(rc, __LINE__);
        rc = surfaces.allocate(FrameBytes * Buffers, true);
        if (rc < 0) return fail(rc, __LINE__);
        std::memset(surfaces.data, 0, FrameBytes * Buffers);
        for (auto& s : sync) {
            rc = sceGxmSyncObjectCreate(&s);
            if (rc < 0) return fail(rc, __LINE__);
        }
        rc = initScanout(Width, Height, Width);
        if (rc < 0 || !withScene) return rc;
        return resize(Width, Height);
    }

    // Keep scanout native. Allocate a fresh set before retiring the old
    // surfaces so a live change cannot alias the previous colour/depth
    // textures with a different pitch. Only depth needs full tile padding.
    int resize(unsigned w, unsigned h) {
        if (sceneWidth == w && sceneHeight == h) return 0;
        if (!w || !h || w > Width || h > Height || w % 8) return SCE_GXM_ERROR_INVALID_VALUE;
        constexpr unsigned tile = SCE_GXM_TILE_SIZEX;
        const unsigned stride = (w + tile - 1) / tile * tile;
        constexpr unsigned rows = SCE_GXM_TILE_SIZEY;
        const unsigned padded = (h + rows - 1) / rows * rows;
        const unsigned bytes = w * h * 4;
        SceGxmRenderTarget* nextTarget = nullptr;
        if (w != Width || h != Height) {
            SceGxmRenderTargetParams rt{};
            rt.width = w;
            rt.height = h;
            rt.scenesPerFrame = 8;
            rt.driverMemBlock = -1;
            int rc = sceGxmCreateRenderTarget(&rt, &nextTarget);
            if (rc < 0) return fail(rc, __LINE__);
        }
        auto next = std::make_unique<Block>();
        int rc = next->allocate(3 * bytes + stride * padded * 4, true);
        if (rc < 0) {
            if (nextTarget) sceGxmDestroyRenderTarget(nextTarget);
            return fail(rc, __LINE__);
        }
        auto surface = [&](unsigned i) { return static_cast<unsigned char*>(next->data) + i * bytes; };
        std::memset(next->data, 0, 3 * bytes + stride * padded * 4);
        rc = sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                           SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, stride, surface(3), nullptr);
        if (rc < 0) return fail(rc, __LINE__);
        rc = sceGxmTextureInitTiled(&depthMap, surface(3), SCE_GXM_TEXTURE_FORMAT_X8U24_SD, w, h, 1);
        if (rc < 0) return fail(rc, __LINE__);
        sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth, 0.f);
        sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth, 0);
        for (unsigned i = 0; i < 3; ++i) {
            rc = sceGxmColorSurfaceInit(&colour[i + Buffers], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                    SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                    SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w, h, w, surface(i));
            if (rc < 0) return fail(rc, __LINE__);
            rc = sceGxmTextureInitLinear(&texture[i], surface(i), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, 1);
            if (rc < 0) return fail(rc, __LINE__);
            sceGxmTextureSetUAddrMode(&texture[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&texture[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
        }
        SceGxmRenderTarget* nextHalf = nullptr;
        if (w % 16 == 0 && h % 2 == 0) {
            SceGxmRenderTargetParams rt{};
            rt.width = w / 2;
            rt.height = h / 2;
            rt.scenesPerFrame = 8;
            rt.driverMemBlock = -1;
            rc = sceGxmCreateRenderTarget(&rt, &nextHalf);
            for (unsigned i = 0; i < 2 && rc >= 0; ++i) {
                rc = sceGxmColorSurfaceInit(&halfColour[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                        SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w / 2, h / 2, w / 2, surface(i + 1));
                if (rc >= 0)
                    rc = sceGxmTextureInitLinear(&halfMap[i], surface(i + 1), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                                 w / 2, h / 2, 1);
                sceGxmTextureSetUAddrMode(&halfMap[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
                sceGxmTextureSetVAddrMode(&halfMap[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
            }
            if (rc < 0) {  // the effects then use a quarter of the full surfaces
                fail(rc, __LINE__);
                if (nextHalf) sceGxmDestroyRenderTarget(nextHalf);
                nextHalf = nullptr;
            }
        }
        // Queued scenes may still read the old surfaces.
        if (scene) sceGxmFinish(ctx);
        if (half) sceGxmDestroyRenderTarget(half);
        half = nextHalf;
        if (sized) sceGxmDestroyRenderTarget(sized);
        sized = nextTarget;
        sizedWidth = nextTarget ? w : 0;
        sizedHeight = nextTarget ? h : 0;
        scene = std::move(next);
        sceneWidth = w;
        sceneHeight = h;
        return 0;
    }

    ~State() {
        if (active) sceGxmEndScene(ctx, nullptr, nullptr);
        if (ctx) sceGxmFinish(ctx);
        sceGxmDisplayQueueFinish();
        if (ctx) sceGxmDestroyContext(ctx);
        for (auto s : sync) if (s) sceGxmSyncObjectDestroy(s);
        if (half) sceGxmDestroyRenderTarget(half);
        if (sized) sceGxmDestroyRenderTarget(sized);
        if (target) sceGxmDestroyRenderTarget(target);
    }
};

Display::~Display() { shutdown(); }

int Display::init(bool scene) {
    if (state) return 0;
    // The parameter buffer holds every scene's binned geometry (transformed
    // vertices and per-tile lists) until its tiles are drawn. A scene that
    // runs out flushes all tiles mid-scene (a partial render: every tile's
    // colour and depth stored and loaded again), and the next frame's
    // binning overlaps the current one's rendering. Fall back to the
    // default size when the system refuses a larger one.
    SceKernelFreeMemorySizeInfo before{};
    before.size = sizeof before;
    const int beforeStatus = sceKernelGetFreeMemorySize(&before);
    unsigned pb = std::max<unsigned>(parameterBufferBytes, SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE);
    pb = (pb + 0x3ffff) & ~0x3ffffu;
    SceGxmInitializeParams init{SCE_GXM_INITIALIZE_FLAG_DEFAULT, Buffers - 1, flipCallback, sizeof(Flip), pb};
    int rc = sceGxmInitialize(&init);
    if (rc < 0 && pb != SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE) {
        std::fprintf(stderr, "GXM parameter buffer of %u MiB refused (0x%08x), using %u MiB\n", pb >> 20, unsigned(rc),
                     unsigned(SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE) >> 20);
        init.parameterBufferSize = pb = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
        rc = sceGxmInitialize(&init);
    }
    if (rc < 0) return fail(rc, __LINE__);
    SceKernelFreeMemorySizeInfo after{};
    after.size = sizeof after;
    const int afterStatus = sceKernelGetFreeMemorySize(&after);
    std::fprintf(stderr, "GXM parameter buffer %u MiB, rings vdm %u KiB vertex %u KiB fragment %u KiB usse %u KiB; "
                 "free user %u -> %u KiB, cdram %u -> %u KiB (status %d %d)\n", pb >> 20, ringSizes.vdm >> 10,
                 ringSizes.vertex >> 10, ringSizes.fragment >> 10, ringSizes.usse >> 10, unsigned(before.size_user >> 10),
                 unsigned(after.size_user >> 10), unsigned(before.size_cdram >> 10), unsigned(after.size_cdram >> 10),
                 beforeStatus, afterStatus);
    state = new (std::nothrow) State{};
    if (!state) {
        sceGxmTerminate();
        return SCE_GXM_ERROR_OUT_OF_MEMORY;
    }
    rc = state->create(scene);
    if (rc < 0) shutdown();
    return rc;
}

void Display::shutdown() {
    if (!state) return;
    delete state;
    state = nullptr;
    sceGxmTerminate();
}

SceGxmContext* Display::context() const { return state ? state->ctx : nullptr; }
const SceGxmTexture* Display::depthTexture() const { return state ? &state->depthMap : nullptr; }
const SceGxmTexture* Display::frameTexture(unsigned target) const {
    if (!state || target > 2) return nullptr;
    return state->direct && !target ? &state->scanout[state->back] : &state->texture[target];
}

Display::Scanout Display::scanout() const {
    if (!state) return {};
    return {&state->colour[state->back], state->sync[state->back], &state->scanout[state->back], state->pixels(state->back)};
}
const void* Display::shown() const { return state ? state->pixels(state->previous) : nullptr; }

int Display::setDirect(bool on) {
    if (!state || state->active) return SCE_GXM_ERROR_INVALID_VALUE;
    if (on && (state->sceneWidth != state->outWidth || state->sceneHeight != state->outHeight))
        return SCE_GXM_ERROR_INVALID_VALUE;
    state->direct = on;
    return 0;
}

int Display::setScanout(unsigned width, unsigned height, bool halfRate) {
    if (!state || state->active || !width || !height || width > Width || height > Height)
        return SCE_GXM_ERROR_INVALID_VALUE;
    auto& s = *state;
    s.halfRate = halfRate;
    if (width == s.outWidth && height == s.outHeight) return 0;
    // A scanout size other than the scene size has no render target here.
    if ((width != Width || height != Height) && (width != s.sceneWidth || height != s.sceneHeight))
        return SCE_GXM_ERROR_INVALID_VALUE;
    // The display needs a pitch in multiples of 64 pixels (720 -> 768).
    // Queued flips carry their own size; a buffer is redrawn only after
    // the display released it (its sync object).
    return s.initScanout(width, height, (width + 63) & ~63u);
}

int Display::scalingRefused() { return scaledRefused; }

int Display::resize(unsigned width, unsigned height) {
    if (!state || state->active) return SCE_GXM_ERROR_INVALID_VALUE;
    return state->resize(width, height);
}

int Display::begin(bool offscreen, unsigned target, bool loadDepth, bool storeDepth) {
    if (!state || state->active || target > 2) return SCE_GXM_ERROR_INVALID_VALUE;
    auto& s = *state;
    const bool depth = offscreen && !target;
    // In direct mode the frame is the scanout buffer: wait until the
    // display has released it, like the final pass would.
    const bool scanout = !offscreen || (depth && s.direct);
    sceGxmDepthStencilSurfaceSetForceLoadMode(&s.depth, loadDepth ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED
                                                                  : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(&s.depth, storeDepth ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED
                                                                    : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    const bool small = offscreen ? s.sceneWidth != Width || s.sceneHeight != Height
                                 : s.outWidth != Width || s.outHeight != Height;
    int rc = sceGxmBeginScene(s.ctx, 0, small ? s.sized : s.target, nullptr, nullptr, scanout ? s.sync[s.back] : nullptr,
                              &s.colour[scanout ? s.back : Buffers + target], depth ? &s.depth : nullptr);
    if (rc >= 0) {
        s.active = true;
        s.offscreen = offscreen;
        s.current = target;
        const unsigned long long pixels = offscreen ? s.sceneWidth * s.sceneHeight : s.outWidth * s.outHeight;
        ++s.stats.scenes;
        s.stats.colourBytes += 2 * 4 * pixels;
        if (depth) {
            s.stats.depthLoads += loadDepth;
            s.stats.depthStores += storeDepth;
            s.stats.depthBytes += 4 * pixels * (unsigned(loadDepth) + unsigned(storeDepth));
        }
    }
    return rc;
}

const SceGxmTexture* Display::halfTexture(unsigned target) const {
    return state && state->half && (target == 1 || target == 2) ? &state->halfMap[target - 1] : nullptr;
}

int Display::beginHalf(unsigned target) {
    if (!halfTexture(target) || state->active) return SCE_GXM_ERROR_INVALID_VALUE;
    auto& s = *state;
    const int rc = sceGxmBeginScene(s.ctx, 0, s.half, nullptr, nullptr, nullptr, &s.halfColour[target - 1], nullptr);
    if (rc >= 0) {
        s.active = s.offscreen = true;
        s.current = target;
        ++s.stats.scenes;
        s.stats.colourBytes += 2 * 4 * (s.sceneWidth / 2) * (s.sceneHeight / 2);
    }
    return rc;
}

void Display::setTiming(bool on) {
    if (state) state->timing = on;
}

void Display::finish() {
    if (state) sceGxmFinish(state->ctx);
}

SceneStats Display::takeStats() {
    if (!state) return {};
    auto stats = state->stats;
    state->stats = {};
    return stats;
}

int Display::end(const SceGxmNotification* done) {
    if (!state || !state->active) return SCE_GXM_ERROR_NOT_WITHIN_SCENE;
    auto& s = *state;
    int rc = sceGxmEndScene(s.ctx, nullptr, done);
    if (rc < 0) return fail(rc, __LINE__);
    s.active = false;
    if (s.timing) {
        const auto start = sceKernelGetProcessTimeWide();
        sceGxmFinish(s.ctx);
        const auto us = sceKernelGetProcessTimeWide() - start;
        (!s.offscreen ? s.stats.displayUs : s.current ? s.stats.effectUs : s.stats.frameUs) += us;
    }
    return s.offscreen ? rc : flip();
}

int Display::flip() {
    if (!state || state->active) return SCE_GXM_ERROR_INVALID_VALUE;
    auto& s = *state;
    if (vita::keyboardActive) {
        SceCommonDialogUpdateParam dialog{};
        auto& target = dialog.renderTarget;
        target.colorSurfaceData = s.pixels(s.back);
        target.surfaceType = SCE_GXM_COLOR_SURFACE_LINEAR;
        target.colorFormat = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
        target.width = s.outWidth;
        target.strideInPixels = s.outPitch;
        target.height = s.outHeight;
        dialog.displaySyncObject = s.sync[s.back];
        sceCommonDialogUpdate(&dialog);
    }
    int rc = sceGxmPadHeartbeat(&s.colour[s.back], s.sync[s.back]);
    if (rc < 0) return fail(rc, __LINE__);
    const Flip data{s.pixels(s.back), s.outWidth, s.outHeight, s.outPitch, s.halfRate};
    rc = sceGxmDisplayQueueAddEntry(s.sync[s.previous], s.sync[s.back], &data);
    if (rc >= 0) {
        s.previous = s.back;
        s.back = (s.back + 1) % Buffers;
    }
    return rc;
}

}  // namespace fsw::gxm
