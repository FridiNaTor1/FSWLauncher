// The start-up film on the PS Vita, where this game's renderer isn't the one of render/gpu.h: that one takes the display over
// for as long as the film runs.
#ifdef __vita__
#include <psp2/kernel/processmgr.h>

#include <algorithm>

#include "audio/mixer.h"
#include "intro/reel.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "platform/gxm_gpu.h"
#include "platform/vita_controls.h"
#include "platform/vita_platform.h"
#include "runtime/start_film.h"
#include "ui/ui_kbm.h"
#include "ui/ui_video.h"
#include "zero/input.h"

namespace {
bool Held() { return AnyControllerButton() || ui::kbm::AnythingHeld() || fsw::vita::touches().front.count; }
constexpr const char* kInputs[16] = {"inPosition", "inNormal", "inDiffuse", "inLight", "inTangent", "", "", "", "", "", "", "", "", "", "", ""};
}  // namespace

void PlayStartFilm(fsw::gxm::Display& display) {
    const auto now = [] { return double(sceKernelGetProcessTimeWide()) * 1e-6; };
    const double begin = now();
    const auto reel = fsw::intro::TakeReel();
    if (!reel) return;
    const double decoded = now();
    display.finish();
    if (!fsw::gxmgpu::init(display, {{}, nullptr, kInputs, fsw::intro::CompiledPrograms()}) ||
        display.setScanout(fsw::gxm::Width, fsw::gxm::Height, true) < 0) {
        fsw::gxmgpu::release();
        return;
    }
    auto& device = fsw::gpu::Get();
    device.SetFollowing(false);
    unsigned pictures = 0;
    double longest = 0;
    bool stop = false;
    {
        fsw::intro::Show show(device, *reel);
        const auto draw = [&](double time) {
            fsw::gxmgpu::settle();
            show.Record(time > 0 ? time + fsw::intro::kSeenLater : 0, fsw::gxm::Width, fsw::gxm::Height);
            fsw::gxmgpu::submit();
            ++pictures;
        };
        // Black, and everything the film draws with
        draw(0);
        fsw::gxmgpu::finish();
        auto* mixer = MMI::AudioMixer();
        if (mixer) {
            mixer->ClearPcm();
            mixer->SetPcmGain(MMI::gAudioVolumes.master, MMI::gAudioVolumes.master);
        }
        const double start = now();
        MMI::BootLog("start-up film: %u stereo frames, waited %.0f ms for it, ready after %.0f ms, video memory %u KiB", unsigned(reel->Samples()),
                     (decoded - begin) * 1000, (start - begin) * 1000, unsigned(fsw::gxmgpu::videoBytes() >> 10));
        size_t queued = 0;
        double before = start;
        unsigned steps = 0;
        for (bool released = !Held(); !stop;) {
            const double time = now() - start;
            if (time >= fsw::intro::kLength) break;
            // The sound goes on by itself, a quarter of a second ahead
            const size_t end = std::min(size_t((time + 0.25) * fsw::intro::kSoundRate), reel->Samples());
            if (mixer && queued < end) mixer->QueuePcm(reel->sound.data() + 2 * queued, end - queued), queued = end;
            // Every second one of the shell's steps: its costliest pictures take the chip longer than a refresh
            if (steps % 2 == 0) draw(time);
            ++steps;
            if (!MMI::WaitVSync()) break;
            Input::Update();
            const bool any = Held();
            if (!any) released = true;
            else if (released) stop = true;
            const double after = now();
            longest = std::max(longest, after - before), before = after;
        }
        if (mixer) mixer->ClearPcm();
        const auto stats = fsw::gxmgpu::takeStats();
        const double took = now() - start, frames = std::max(stats.frames, 1u);
        MMI::BootLog("start-up film: %s after %.1f s, %u pictures (%.1f a second, longest %.1f ms); recording %.1f ms, waiting for the chip %.1f ms",
                     stop ? "stopped" : "ended", took, pictures, pictures / std::max(took, 0.1), longest * 1000, double(stats.recordUs) / 1000 / frames,
                     double(stats.waitUs) / 1000 / frames);
    }
    fsw::gxmgpu::release();
    device.Reset();
}
#endif
