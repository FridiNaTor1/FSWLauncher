#include "runtime/start_film.h"

#include <algorithm>
#include <chrono>

#include "audio/mixer.h"
#include "intro/guest.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "platform/tick_rate.h"
#include "platform/window.h"
#include "render/draw2d.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "ui/ui_video.h"
#include "zero/input.h"

namespace {
bool Held() { return AnyControllerButton() || ui::kbm::AnythingHeld(); }
}  // namespace

void PlayStartFilm() {
    using Clock = std::chrono::steady_clock;
    // (a tap skips it, no buttons over it, as with the other films)
    struct TouchMovie {
        TouchMovie() { ui::touch::SetFullScreenMovie(true); }
        ~TouchMovie() { ui::touch::SetFullScreenMovie(false); }
    } touchMovie;
    const auto begin = Clock::now();
    const auto reel = fsw::intro::TakeReel();
    if (!reel) return;
    const int rate = MMI::VBlankRate();
    size_t ticks = 0;                          // of the film: the sound follows them, the picture both
    Clock::time_point tickAt = begin;
    const bool shown = fsw::window::handle() != nullptr;  // else every run is the same
    size_t pictures = 0;
    {
        fsw::intro::Guest film(*reel, [&] {
            ++pictures;
            const double since = shown && ticks ? std::chrono::duration<double>(Clock::now() - tickAt).count() : 0;
            return double(ticks) / rate + std::min(since, 1.0 / rate);
        });
        if (!film.IsReady()) {
            MMI::BootLog("start-up film: not on this display");
            return;
        }
        auto* mixer = MMI::AudioMixer();
        if (mixer) {
            mixer->ClearPcm();
            mixer->SetPcmGain(MMI::gAudioVolumes.master, MMI::gAudioVolumes.master);
        }
        // The first picture is black and makes everything the film draws with
        bool stop = !MMI::WaitVSync();
        MMI::BootLog("start-up film: %zu stereo frames, ready after %d ms", reel->Samples(),
                     int(std::chrono::duration<double, std::milli>(Clock::now() - begin).count()));
        const size_t last = size_t(fsw::intro::kLength * float(rate));
        size_t queued = 0;
        for (bool released = !Held(); !stop && ticks < last;) {
            const size_t end = std::min((ticks + 2) * size_t(fsw::audio::Mixer::kOutputRate) / size_t(rate), reel->Samples());
            if (mixer && queued < end) mixer->QueuePcm(reel->sound.data() + 2 * queued, end - queued), queued = end;
            tickAt = Clock::now(), ++ticks;
            if (!MMI::WaitVSync()) break;
            Input::Update();
            const bool any = Held();
            if (!any) released = true;
            else if (released) stop = true;
        }
        if (mixer) mixer->ClearPcm();
        MMI::BootLog("start-up film: %s after %zu VBlanks, %zu pictures", stop ? "stopped" : "ended", ticks, pictures);
    }
    // Nothing of what was on the display before comes back
    auto& display = fsw::render::GetDisplay();
    display.BeginFrame();
    display.EndFrame();
}
