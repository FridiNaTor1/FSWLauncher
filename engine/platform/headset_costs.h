#pragma once
// What the frames of a headset session cost, as percentiles (vk_display.cpp writes one line every five seconds, or one
// per renderer variant after a held picture: runtime/main.cpp FSW_DEV_HOLD).
//   interval: from one frame's predicted display time to the next; a longer step than one display period means that
//             the headset showed the previous frame again (late)
//   cpu:      the presentation thread's work for the frame, the game's tick included, every wait left out
//   record:   of that, building and submitting the commands
//   gpu:      all views of the frame, by the passes' timestamps
//   eyes:     how many of the frames were drawn at less than the full size, and at which (eye_scale.h)
//   clock:    the GPU's, where its driver tells (a headset changes it with the load and with its power supply, so only
//             time x clock compares two renderers)
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "dev_switch.h"

namespace fsw::vk {

// Renderer variants under measurement (FSW_DEV_AB; FSW_DEV_SWITCHES: one for the whole run): 0 in every normal run
inline const uint32_t devStart = [] {
    const char* v = fsw::DevSwitch("FSW_DEV_SWITCHES");
    return v ? uint32_t(std::strtoul(v, nullptr, 0)) : 0;
}();
inline uint32_t devSwitches = devStart;

// MHz, 0: unknown
inline double gpuClock() {
    double hz = 0;
#ifdef __ANDROID__
    if (std::FILE* f = std::fopen("/sys/class/kgsl/kgsl-3d0/gpuclk", "r")) {
        if (std::fscanf(f, "%lf", &hz) != 1) hz = 0;
        std::fclose(f);
    }
#endif
    return hz * 1e-6;
}

struct HeadsetCosts {
    static constexpr int passes = 5;
    std::vector<float> interval, cpu, record, gpu;
    double pass[passes]{};  // upload, scene, effect, remap, output: sums over the frames in `gpu`
    unsigned late = 0;
    double cycles = 0;  // of the GPU: ms x MHz, summed over `gpu`
    std::map<int, unsigned> eyes;  // frames in `gpu` by the eyes' size, per cent

    void clear() {
        for (auto* v : {&interval, &cpu, &record, &gpu}) v->clear();
        for (double& p : pass) p = 0;
        late = 0;
        cycles = 0;
        eyes.clear();
    }
    // One frame that the headset shows `stepMs` after the one before (0: the first)
    void frame(double stepMs, double periodMs, double cpuMs, double recordMs) {
        if (stepMs > 0) {
            interval.push_back(float(stepMs));
            if (periodMs > 0) late += unsigned(std::max(0l, std::lround(stepMs / periodMs) - 1));
        }
        cpu.push_back(float(cpuMs));
        record.push_back(float(recordMs));
    }
    static double mean(const std::vector<float>& v) {
        double sum = 0;
        for (float x : v) sum += x;
        return v.empty() ? 0 : sum / double(v.size());
    }
    // The value that `share` of the frames stay within (sorts)
    static float percentile(std::vector<float>& v, double share) {
        if (v.empty()) return 0;
        std::sort(v.begin(), v.end());
        return v[std::min(v.size() - 1, size_t(std::ceil(double(v.size()) * share)) - (share > 0 ? 1 : 0))];
    }
    // For a table (headset_log.h): the display's Hz, pictures a second, refreshes that showed the last picture once more, of how many, the
    // longest time between two pictures; the work's mean, 99 % and longest, of it the recording; the GPU's mean, 99 % and longest; the
    // eyes' mean and least size in per cent
    std::string row(double periodMs) {
        const double step = mean(interval);
        const float most = interval.empty() ? 0 : *std::max_element(interval.begin(), interval.end());
        const double recorded = mean(record), worked = mean(cpu), drawn = mean(gpu);
        const float work = percentile(cpu, .99), picture = percentile(gpu, .99);  // (sorted from here on)
        double size = 0;
        unsigned sized = 0;
        for (const auto& [percent, frames] : eyes) size += double(percent) * frames, sized += frames;
        char s[256];
        std::snprintf(s, sizeof s, "%.0f,%.1f,%u,%zu,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.0f,%d", periodMs > 0 ? 1000 / periodMs : 0,
                      step > 0 ? 1000 / step : 0, late, interval.size() + late, double(most), worked, double(work), cpu.empty() ? 0. : double(cpu.back()),
                      recorded, drawn, double(picture), gpu.empty() ? 0. : double(gpu.back()), sized ? size / sized : 100, sized ? eyes.begin()->first : 100);
        return s;
    }
    std::string text(double periodMs) {
        const auto four = [](std::vector<float>& v) {
            char s[64];
            const float a = percentile(v, .5), b = percentile(v, .95), c = percentile(v, .99);
            std::snprintf(s, sizeof s, "%.1f/%.1f/%.1f/%.1f", a, b, c, v.empty() ? 0.f : v.back());
            return std::string(s);
        };
        const double step = mean(interval), n = std::max<double>(1, double(gpu.size()));
        const double recorded = mean(record), worked = mean(cpu), drawn = mean(gpu);
        char s[560], clock[64] = "";
        if (cycles > 0 && drawn > 0) std::snprintf(clock, sizeof clock, ", GPU clock %.0f MHz", cycles / n / drawn);
        std::string sizes;
        for (const auto& [size, frames] : eyes) {
            char part[48];
            std::snprintf(part, sizeof part, "%s%d %% %.1f", sizes.empty() ? ", eyes at " : ", ", size, 100. * frames / n);
            if (size < 100) sizes += part;
        }
        std::snprintf(s, sizeof s,
                      "%.1f fps of %.0f Hz, %u late of %zu, frame %s, CPU %.2f (%s) record %.2f, GPU %.2f (%s) "
                      "upload %.2f scene %.2f fx %.2f remap %.2f output %.2f ms (mean, p50/p95/p99/max)%s",
                      step > 0 ? 1000 / step : 0, periodMs > 0 ? 1000 / periodMs : 0, late, interval.size() + late,
                      four(interval).c_str(), worked, four(cpu).c_str(), recorded, drawn, four(gpu).c_str(), pass[0] / n,
                      pass[1] / n, pass[2] / n, pass[3] / n, pass[4] / n, clock);
        return s + sizes;
    }
};

}  // namespace fsw::vk
