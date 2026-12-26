#pragma once
// Dynamic resolution: the share of the display's resolution that keeps the GPU's time below a frame of the target rate.
#include <algorithm>

namespace fsw {
struct DynamicScale {
    int percent = 100;
    void Begin(int from) { percent = from, seconds_ = 0, samples_ = 0; }
    void Record(float seconds, int targetFps, int minimum) {
        seconds_ += seconds;
        if (++samples_ < 30) return;
        const float load = seconds_ * float(targetFps) / float(samples_);
        percent = std::clamp(percent + (load > 1 ? -5 : load < 0.85f ? 5 : 0), minimum, 100);
        seconds_ = 0, samples_ = 0;
    }

private:
    float seconds_ = 0;
    int samples_ = 0;
};
}  // namespace fsw
