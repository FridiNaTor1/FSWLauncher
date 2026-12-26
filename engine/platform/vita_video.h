#pragma once
#include <atomic>
#include <cstdint>

namespace fsw::vita {
struct Size {
    int width, height;
};
constexpr Size resolution(int height) {
    switch (height) {
    case 450: return {800, 450};
    case 408: return {720, 408};
    case 368: return {640, 368};
    default: return {960, 544};
    }
}

// Only these smaller scene sizes are also valid SceDisplayFrameBuf
// resolutions. Other sizes need the GPU resolve to native scanout.
constexpr bool canScaleDisplay(Size size) {
    return (size.width == 720 && size.height == 408) || (size.width == 640 && size.height == 368);
}

// Reset the simulation schedule after a long load.
constexpr unsigned stallUs = 200000;

// A forced presentation can start more than half a tick late.
constexpr bool lateFrame(unsigned lagUs, unsigned hz) {
    return lagUs * hz > 500000;
}

// A frozen world retains the last light upload until finishWorld
// returns. Resource preparation then owns the ring index until the
// notification and uploads have completed.
enum class WorldStage { Building, Opaque, Sorted, Effects, Built, Prepared };
constexpr bool finishingWorld(WorldStage stage) {
    return stage == WorldStage::Sorted || stage == WorldStage::Effects;
}
#ifdef __vita__
// Main thread only. The builder releases the snapshot before the
// command recorder starts reading the finished list.
inline void (*joinWorld)() = nullptr;
inline std::atomic<WorldStage> worldStage{WorldStage::Building};
inline std::atomic<unsigned> scanoutIntervals[4]{};  // 1, 2, 3, 4+ VBlanks
// How many VBlanks each picture stood, in their order: a digit or letter each ("0" to "z"), the last 1,024
inline char scanoutLog[1024];
inline std::atomic<unsigned> scanoutLogged{};
// [vita] freeze_ahead: a 30 Hz view freezes and queues without joining the
// world builder (vita_submission.h); off = join, then freeze.
inline bool aheadWorld = true;
#endif

// One producer and one recorder race to hand off a second list.
// If the recorder has already left, the producer posts it normally.
// Reset only after joining the worker.
class NextView {
    std::atomic_flag arrived = ATOMIC_FLAG_INIT;
public:
    void reset() { arrived.clear(std::memory_order_relaxed); }
    bool offer() { return !arrived.test_and_set(std::memory_order_release); }
    bool take() { return arrived.test_and_set(std::memory_order_acquire); }
};

// Pin a trace to the rate in its header, including through level loads. Missions run at 30 Hz, online ones too:
// the host announces 30 for a session with a Vita and the other machine follows (fsw/network/compat.h).
constexpr int levelRate(bool shell, bool online, int traceRate) {
    (void)online;
    return traceRate ? traceRate : (shell ? 60 : 30);
}

// The locked cap still holds each picture for two hardware VBlanks.
constexpr unsigned ticksPerPicture(unsigned hz) { return hz == 30 ? 1 : 2; }

enum class ViewStart { Skip, CheckRing, Deferred, Early };
constexpr ViewStart viewStart(WorldStage stage, bool recording, bool deferWorld, unsigned lagUs,
                              unsigned previousLagUs = 0, unsigned ticksSincePost = 0, unsigned hz = 60,
                              bool ahead = false, bool queued = false) {
    // Ahead (30 Hz deferred views): a view can queue behind the running
    // build, one at a time (a tick more than half late still skips: lateFrame).
    if (ahead && deferWorld && hz == 30 && recording) return queued ? ViewStart::Skip : ViewStart::Deferred;
    if (stage == WorldStage::Prepared) return deferWorld ? ViewStart::Deferred : ViewStart::CheckRing;
    // At 30 Hz a failed poll costs an entire 33 ms. With the recorder
    // free, build the list while the GPU retires the ring. Prepare
    // still waits on its notification before reusing any storage.
    if (!recording) return deferWorld && hz == 30 ? ViewStart::Deferred : ViewStart::CheckRing;
    // When the next scheduled picture catches up by more than the remaining lag,
    // let the live view overlap effects as on an on-time tick. Keep
    // that opportunity through resource preparation. The snapshot
    // has been released at Built, but the ring still belongs to the
    // recorder. Early views never poll it and store accesses still join.
    const bool catchingUp = ticksSincePost == ticksPerPicture(hz) && previousLagUs > lagUs &&
                             previousLagUs - lagUs > lagUs;
    if (stage == WorldStage::Sorted && hz != 30) return ViewStart::Skip;
    if (deferWorld && (finishingWorld(stage) || stage == WorldStage::Built) && (!lagUs || catchingUp))
        return ViewStart::Early;
    return ViewStart::Skip;
}

// The old 50 / 25 values meant every tick / every other tick.
inline constexpr int defaultCap = 30;
constexpr int frameCap(int saved) {
    return saved == 0 || saved == 50 ? 0 : defaultCap;
}

constexpr bool due(unsigned tick, unsigned previous, int cap, unsigned hz = 60) {
    return !frameCap(cap) || tick - previous >= ticksPerPicture(hz);
}

// A flip queued for NEXTFRAME will replace the current picture at
// the following VBlank. Wait only if it would replace it after one.
constexpr bool holdScanout(unsigned shown, unsigned now) {
    return shown == now;
}
}
