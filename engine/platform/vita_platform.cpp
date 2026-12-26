#include "platform/vita_platform.h"
#include "mmi/controller.h"
#include "platform/vita_audio.h"
#include "platform/vita_controls.h"
#include "platform/vita_video.h"
#include "platform/vita_perfstats.h"
#include "platform/vita_storage.h"
#include <psp2/appmgr.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/touch.h>
#include <algorithm>
#include <cstdio>
#include <thread>
#include <utility>

namespace fsw::vita {
namespace {
// As on desktop, pull the next block from the live mixer at the
// device rate. Slow frames must not interrupt already playing sounds.

std::thread device;
MixAudio callback;
std::atomic<bool> running;
std::atomic<unsigned> submitted, empty;
unsigned longestUs;

// The fourth core is the system's. Some firmware setups and plugins let
// application threads run there. Move the device thread and mixer
// there to avoid competing with the three render lanes.
// Otherwise share core 2 with the short helper jobs, away from GXM
// recording on core 1 and simulation on core 0.
constexpr int cpuMaskUser3 = 0x00080000;  // SCE_KERNEL_CPU_MASK_USER_3, not in the SDK headers
void moveToFourthCore() {
    static bool logged = false;
    const auto id = sceKernelGetThreadId();
    const int result = fourthCore ? sceKernelChangeThreadCpuAffinityMask(id, cpuMaskUser3) : -1;
    if (result < 0) sceKernelChangeThreadCpuAffinityMask(id, SCE_KERNEL_CPU_MASK_USER_2);
    if (!logged) std::fprintf(stderr, "audio thread: fourth core %s (0x%08x), affinity %x\n",
                              !fourthCore ? "disabled" : result < 0 ? "refused" : "enabled",
                              unsigned(result), unsigned(sceKernelGetThreadCpuAffinityMask(id)));
    logged = true;
}

void play(int port) {
    moveToFourthCore();
    // Above the render lanes and the simulation (default 160): a late
    // wake-up behind a lane's conversion or culling band is a gap in the output.
    if (const int rc = sceKernelChangeThreadPriority(sceKernelGetThreadId(), 96); rc < 0)
        std::fprintf(stderr, "audio thread priority refused (0x%08x)\n", unsigned(rc));
    perf::registerThread("audio");
    AudioQueue queue;
    if (!queue.ready()) {
        std::fprintf(stderr, "audio queue unavailable\n");
        running.store(false);
        sceAudioOutReleasePort(port);
        return;
    }
    std::thread mixer;
    try {
        mixer = std::thread([&] {
            moveToFourthCore();
            sceKernelChangeThreadPriority(sceKernelGetThreadId(), 112);
            perf::registerThread("mix");
            queue.produce(callback);
        });
    } catch (const std::system_error& error) {
        std::fprintf(stderr, "mixer thread unavailable: %s\n", error.what());
        running.store(false);
        sceAudioOutReleasePort(port);
        return;
    }
    uint64_t previous = 0;
    while (running.load()) {
        const auto* current = queue.next();
        if (previous && sceAudioOutGetRestSample(port) == 0) ++empty;
        const auto now = sceKernelGetProcessTimeWide();
        if (previous) longestUs = std::max(longestUs, unsigned(now - previous));
        previous = now;
        if (sceAudioOutOutput(port, current) < 0) {
            std::fprintf(stderr, "audio output failed\n");
            break;
        }
        ++submitted;
    }
    queue.close();
    mixer.join();
    running.store(false);
    sceAudioOutOutput(port, nullptr);
    sceAudioOutReleasePort(port);
}

// The tick schedule: tick n is due at base + n / rate seconds.
uint64_t base, ticks;
unsigned lag;
int rate;

uint64_t nextDeadline() { return base + (ticks + 1) * 1000000 / unsigned(rate); }

SceTouchPanelInfo panels[SCE_TOUCH_PORT_MAX_NUM];
Touches lastTouches;

// The panel's contacts in 0..1 of its active area (ui/vita_touch.h maps them; the rear only in move mode)
void readPanel(int panel, Panel& out) {
    out.count = 0;
    const auto& bounds = panels[panel];
    SceTouchData data{};
    if (sceTouchPeek(panel, &data, 1) <= 0) return;
    const float width = float(bounds.maxAaX - bounds.minAaX + 1);
    const float height = float(bounds.maxAaY - bounds.minAaY + 1);
    if (width <= 0 || height <= 0) return;
    for (unsigned i = 0; i < data.reportNum; ++i)
        out.add(data.report[i].id, std::clamp(float(data.report[i].x - bounds.minAaX) / width, 0.f, 1.f),
                std::clamp(float(data.report[i].y - bounds.minAaY) / height, 0.f, 1.f));
}
}

const Touches& touches() { return lastTouches; }

bool playing() { return running.load(); }

void start(MixAudio mix) {
    callback = mix;
    // Raise each clock to the game's setting, never lower one already above it (an overclock plugin such as
    // PSVshell may run the CPU at 494 MHz). The GPU crossbar (its memory path) defaults to 111 MHz; 166 is the
    // highest application setting.
    struct Clock {
        const char* name;
        int (*get)();
        int (*set)(int);
        int target;
    };
    const Clock clocks[] = {{"CPU", scePowerGetArmClockFrequency, scePowerSetArmClockFrequency, 444},
                            {"GPU", scePowerGetGpuClockFrequency, scePowerSetGpuClockFrequency, 222},
                            {"bus", scePowerGetBusClockFrequency, scePowerSetBusClockFrequency, 222},
                            {"xbar", scePowerGetGpuXbarClockFrequency, scePowerSetGpuXbarClockFrequency, 166}};
    for (const auto& clock : clocks) {
        const int before = clock.get();
        const int status = before < clock.target ? clock.set(clock.target) : 0;
        std::fprintf(stderr, "clock %s: %d MHz -> %d MHz (%s, status %d)\n", clock.name, before, clock.get(),
                     before < clock.target ? "raised" : "kept", status);
    }
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    for (int i = 0; i < SCE_TOUCH_PORT_MAX_NUM; ++i)
        if (sceTouchGetPanelInfo(i, &panels[i]) == 0)
            sceTouchSetSamplingState(i, SCE_TOUCH_SAMPLING_STATE_START);
    const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, AudioQueue::frames, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    std::fprintf(stderr, "audio port %d\n", port);
    if (port >= 0) {
        submitted = empty = 0;
        longestUs = 0;
        running.store(true);
        try {
            device = std::thread(play, port);
        } catch (const std::system_error& error) {
            running.store(false);
            sceAudioOutReleasePort(port);
            std::fprintf(stderr, "audio thread unavailable: %s\n", error.what());
        }
    }
    base = sceKernelGetProcessTimeWide();
    ticks = lag = 0;
    rate = MMI::VBlankRate();
}

// Each file is opened again by the first access to it after the return (vita_open_files.h). Without a return: none
static unsigned tellFiles() {
    const unsigned again = filesOpenedAgain;
    std::fprintf(stderr, "Vita files: %u opened again in %u returns, the card was ready after %u ms\n", again, returns, unsigned(cardWaitMs));
    return again;
}

// AppMgr queues ON_RESUME when the application regains the foreground.
// Poll at the common PAL boundary used by menus, loading and movies.
// The system freezes both threads during suspension. Drain the old port and
// reopen the audio port before queuing any new samples.
void resumeIfNeeded() {
    SceAppMgrSystemEvent event{};
    // A persistent foreground indication is one transition. Vita3K
    // can return ON_RESUME even when its event queue is empty.
    static bool foreground = true;
    const bool resumed = sceAppMgrReceiveSystemEvent(&event) == 0 &&
                         event.systemEvent == SCE_APPMGR_SYSTEMEVENT_ON_RESUME;
    const bool transition = resumed && !foreground;
    foreground = resumed;
    if (transition) {
        ++returns;
        std::fprintf(stderr, "Vita foreground restored\n");
        stop();
        start(callback);
    }
    static unsigned told = 0;
    if (told != filesOpenedAgain) told = tellFiles();
}

input::InputFrame poll() {
    input::InputFrame frame;
    readPanel(SCE_TOUCH_PORT_FRONT, lastTouches.front);
    readPanel(SCE_TOUCH_PORT_BACK, lastTouches.rear);
    for (int i = 0; i < input::kPorts; ++i) {
        SceCtrlData data{};
        // Positive2 reports the handheld shoulders as L1/R1. The low 16
        // bits then match the engine pad, including external pad triggers.
        if (sceCtrlPeekBufferPositive2(i ? i + 1 : 0, &data, 1) <= 0) continue;
        auto& pad = frame.pad[i];
        pad.connected = true;
        pad.buttons = uint16_t(data.buttons);
        pad.lx = data.lx;
        pad.ly = data.ly;
        pad.rx = data.rx;
        pad.ry = data.ry;
        input::SetPressuresFromButtons(pad);
    }
    return frame;
}

// Sleep until the next tick is due. A late tick does not sleep, so the
// following ones catch up (the runtime skips presentation meanwhile,
// lagUs); only 200 ms behind the schedule starts again from now: then the
// game slows down instead of running a long burst.
void wait() {
    // Anchor the new period at the last scheduled tick. Applying it
    // to all ticks since boot would stall on entry to a mission.
    if (rate != MMI::VBlankRate()) {
        base += ticks * 1000000 / unsigned(rate);
        ticks = lag = 0;
        rate = MMI::VBlankRate();
    }
    const uint64_t deadline = nextDeadline();
    ++ticks;
    const uint64_t now = sceKernelGetProcessTimeWide();
    lag = 0;
    if (now < deadline) sceKernelDelayThread(unsigned(deadline - now));
    else if (now - deadline >= stallUs) {
        base = now;
        ticks = 0;
    } else lag = unsigned(now - deadline);
}

bool isDue(unsigned within) { return rate && sceKernelGetProcessTimeWide() + within >= nextDeadline(); }

unsigned lagUs() { return lag; }

void giveUp(unsigned us) {
    base += us;
    lag -= std::min(lag, us);
}

AudioCounts audioCounts() {
    return {submitted.load(), empty.load()};
}

void stop() {
    if (device.joinable()) {
        running.store(false);
        device.join();
        std::fprintf(stderr, "Vita audio: %u submissions, %u empty port readings, longest interval %u us\n",
                     submitted.load(), empty.load(), longestUs);
        std::fprintf(stderr, "Vita streams: %u source frames, %u starved samples\n", streamFrames, starvedSamples);
        tellFiles();
    }
    for (int i = 0; i < SCE_TOUCH_PORT_MAX_NUM; ++i)
        sceTouchSetSamplingState(i, SCE_TOUCH_SAMPLING_STATE_STOP);
}

// (statvfs asks the card's driver, which doesn't answer every app)
uint64_t freeBytes() {
    uint64_t size = 0, left = 0;
    const int status = sceAppMgrGetDevInfo("ux0:", &size, &left);
    if (static bool told; !std::exchange(told, true))
        std::fprintf(stderr, "memory card: %u of %u MiB free (status 0x%x)\n", unsigned(left >> 20), unsigned(size >> 20), unsigned(status));
    return status < 0 ? ~uint64_t(0) : left;
}
}
