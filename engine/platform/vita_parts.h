#pragma once
// The mission's "list" time split into its parts for boot.log (real-console tests, perf2's "list parts" line).
// Wall time of each part on the main thread, inclusive of any profile scope inside it; drawn frames and undrawn
// ticks (presentation skipped) kept apart. Vita only: elsewhere FSW_VITA_PART is nothing.
#ifdef __vita__
#include "platform/vita_perfstats.h"
#include <psp2/kernel/processmgr.h>

namespace fsw::vita::parts {
enum Part { Camera, Submit, Sky, Opaque, Sorted, Effects, Hud, Overlay, EndFrame, Restore, Visibility, Occlusion,
            FogOfWar, Storm, Freeze, Capture, Bucket1, Bucket8, Bucket4, Bucket5, StencilShadows, Prepare, Accept,
            Flush, ShadowFlush, Count };
inline constexpr const char* names[Count] = {"camera", "submit", "sky", "opaque", "sorted", "effects", "hud",
                                             "overlay", "endframe", "restore", "visibility", "occlusion", "fow",
                                             "storm", "freeze", "capture", "b1", "b8", "b4", "b5", "stencil",
                                             "prepare", "accept", "flush", "shadowflush"};
// b1 / b8 / b4 / b5: the sorted part's buckets; stencil: the stencil shadows; prepare / accept / flush /
// shadowflush: RenderBucket's phases summed over every bucket (inside opaque, sorted and effects).
// the simulation tick's parts (ProcessGame and the script manager), every tick
enum TickPart { Common, Targets, Expressions, Actions, Training, Cameras, Cellmap, HudCinematic, Havok, Objects,
                Particles, Assets, PropAnimations, Cursor, Flags, Designators, Human, Bounds, Evolve, Civilian,
                PoseSetup, Fades, Vehicles, Suspension, Chassis, Ragdolls, TickCount };
inline constexpr const char* tickNames[TickCount] = {"common", "targets", "expressions", "actions", "training",
                                                     "cameras", "cellmap", "hud+cinematic", "havok", "objects",
                                                     "particles", "assets+effects", "propanims", "cursor+ui", "flags",
                                                     "compass+designators", "human", "bounds", "evolve",
                                                     "civilian", "poseSetup", "fades", "vehicles", "suspension", "chassis",
                                                     "ragdolls"};
// Per-action text tracing is separate from timings. Some missions run an action every tick.
inline bool traceScripts = false;
inline bool deferWorld;
inline int deferFrom = 0;  // [vita] defer_from (mission_handler.cpp)
inline thread_local uint64_t triangles;
inline uint64_t visible, objects;
inline uint64_t tickUs[TickCount];
inline thread_local uint64_t us[2][Count];  // [drawn][part]
inline unsigned renders[2];    // mission Render calls: undrawn, drawn
inline thread_local bool drawing;
struct Timer {
    uint64_t* slot;
    uint64_t start;
    explicit Timer(Part p) : slot(perf::detailed ? &us[drawing][p] : nullptr),
                             start(slot ? sceKernelGetProcessTimeWide() : 0) {}
    explicit Timer(TickPart p) : slot(perf::detailed ? &tickUs[p] : nullptr),
                                 start(slot ? sceKernelGetProcessTimeWide() : 0) {}
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;
    ~Timer() { if (slot) *slot += sceKernelGetProcessTimeWide() - start; }
};
}  // namespace fsw::vita::parts
#define FSW_VITA_PART(p) ::fsw::vita::parts::Timer fswVitaPart(::fsw::vita::parts::p)
#define FSW_VITA_TICK(p, ...) do { FSW_VITA_PART(p); __VA_ARGS__; } while (0)
#else
#define FSW_VITA_PART(p) ((void)0)
#define FSW_VITA_TICK(p, ...) do { __VA_ARGS__; } while (0)
#endif
