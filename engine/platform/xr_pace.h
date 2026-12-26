#pragma once
// What the game asks of a headset's runtime for an even picture, all of it optional: the display's refresh rate and, on
// a headset that computes for itself, clocks that are ready before a scene gets heavy (less in the menus), and what the
// runtime tells about heat.
#include "platform/xr_preferences.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#include "dev_switch.h"

namespace fsw::xr {
struct Pace {
    bool rates = false, levels = false;  // extensions that the runtime offered
    std::vector<float> offered;          // refresh rates in Hz
    PFN_xrRequestDisplayRefreshRateFB request{};
    PFN_xrPerfSettingsSetPerformanceLevelEXT level{};
    // CPU, GPU: the highest level that is asked for (FSW_DEV_XR_LEVELS; 0: none). Without it a Quest 3S starts a heavy scene
    // at low clocks: Chapter 1's firefight had 3 % of the refreshes late, with it 0.04 %.
    int most[2] = {XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT};
    int asked[2]{};
    int askedRate = 0;  // Hz
    int heat[2]{};  // XrPerfSettingsNotificationLevelEXT of each

    template<class Runtime> void init(Runtime& r) {
        PFN_xrEnumerateDisplayRefreshRatesFB enumerate{};
        uint32_t n{};
        if (rates && r.load(enumerate,"xrEnumerateDisplayRefreshRatesFB") && r.load(request,"xrRequestDisplayRefreshRateFB") &&
            XR_SUCCEEDED(enumerate(r.session,0,&n,nullptr))) {
            offered.resize(n);
            if (XR_FAILED(enumerate(r.session,n,&n,offered.data()))) offered.clear();
        }
        std::string list;
        refreshRates.clear();
        for (float hz : offered) refreshRates.push_back(int(hz + .5f)), list += " " + std::to_string(refreshRates.back());
        log::print("OpenXR: refresh rates%s", list.empty() ? " not offered" : list.c_str());
        if (const char* v = fsw::DevSwitch("FSW_DEV_XR_LEVELS")) std::sscanf(v,"%d,%d",&most[0],&most[1]);
        if (levels && !r.load(level,"xrPerfSettingsSetPerformanceLevelEXT")) level = nullptr;
    }
    // The clocks for what a frame has to do: `cpu` the game goes on, `gpu` a world is drawn
    template<class Runtime> void work(Runtime& r, bool cpu, bool gpu) {
        for (int i = 0; level && i < 2; ++i) {
            const int want = (i ? gpu : cpu) ? most[i] : std::min(most[i],int(XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT));
            if (want == asked[i]) continue;
            asked[i] = want;
            const auto result = level(r.session,i ? XR_PERF_SETTINGS_DOMAIN_GPU_EXT : XR_PERF_SETTINGS_DOMAIN_CPU_EXT,
                                      XrPerfSettingsLevelEXT(want));
            log::print("OpenXR: %s level %d asked for (%d)",i ? "GPU" : "CPU",want,int(result));
            if (XR_FAILED(result)) level = nullptr;
        }
    }
    void notice(const XrEventDataPerfSettingsEXT& e) {
        log::print("OpenXR: %s, notice %d: %d after %d",e.domain == XR_PERF_SETTINGS_DOMAIN_GPU_EXT ? "GPU" : "CPU",
                   int(e.subDomain),int(e.toLevel),int(e.fromLevel));
        if (e.subDomain == XR_PERF_SETTINGS_SUB_DOMAIN_THERMAL_EXT) heat[e.domain == XR_PERF_SETTINGS_DOMAIN_GPU_EXT] = e.toLevel;
    }
    void changed(float from, float to) {
        log::print("OpenXR: the display changed from %.0f to %.0f Hz",double(from),double(to));
        watched = watch;
    }
    // Development: how the pictures' times go on after a request and a change
    static constexpr int watch = 180;
    int watched = 0;
    XrTime due = 0;
    void frame(const XrFrameState& f) {
        const auto step = f.predictedDisplayTime - due;
        if (watched && watched-- && due && std::llabs(step - f.predictedDisplayPeriod) * 2 > f.predictedDisplayPeriod)
            log::print("OpenXR: due %.2f ms after the last picture, period %.2f ms%s",double(step) * 1e-6,
                       double(f.predictedDisplayPeriod) * 1e-6,f.shouldRender ? "" : ", nothing to draw");
        due = f.predictedDisplayTime;
    }
    // The display's rate by the player's choice (0: the headset's own; so it stays when nothing else was asked for)
    template<class Runtime> void rate(Runtime& r, int hz) {
        static const char* const wish = std::getenv("FSW_VR_HZ");
        if (wish) hz = std::atoi(wish);
        // Development: to and fro between that and 72 Hz every so many seconds
        static const char* const swap = fsw::DevSwitch("FSW_DEV_XR_HZ_SWAP");
        static const auto start = std::chrono::steady_clock::now();
        if (swap && int(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()) / std::max(1,std::atoi(swap)) % 2) hz = 72;
        if (std::exchange(askedRate,hz) == hz || offered.empty()) return;
        float want = 0;
        for (float x : offered)
            if (std::abs(x - float(hz)) < .5f) want = x;
        if (hz && !want) return;
        const auto result = request(r.session,want);
        log::print("OpenXR: %.0f Hz asked for (%d)",double(want),int(result));
        watched = watch;
    }
};
}
