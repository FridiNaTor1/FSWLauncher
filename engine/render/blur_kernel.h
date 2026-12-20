#pragma once
// Separable form of the PC bloom / visibility blur chain (fs_effects.cpp PcFilter): the first blur is [1 2 1]/4 on
// each axis, every further one [1 0 1]/2, so the chain is one kernel per axis. Adjacent taps share a bilinear fetch:
// the centre tap and up to four symmetric pairs (offset[1], offset[2] = +o, -o ...). Used by the Vita's GXM renderer
// and, as an option, by the Vulkan one; the PS2 picture keeps its own passes.
#include <cmath>
#include <vector>

namespace fsw::render {

struct BlurKernel {
    float offset[9]{}, weight[9]{};
    unsigned taps = 0;
    float gain = 1;
    static BlurKernel make(int blurs, float passGain) {
        BlurKernel k;
        if (blurs < 1 || blurs > 8) return k;
        std::vector<double> w{.25, .5, .25};
        for (int i = 1; i < blurs; ++i) {
            std::vector<double> next(w.size() + 2);
            for (size_t j = 0; j < w.size(); ++j) {
                next[j] += .5 * w[j];
                next[j + 2] += .5 * w[j];
            }
            w = std::move(next);
        }
        const int radius = int(w.size() / 2);
        k.offset[0] = 0;
        k.weight[0] = float(w[radius]);
        k.taps = 1;
        for (int a = 1; a <= radius; a += 2) {
            const double nearW = w[radius + a], farW = a + 1 <= radius ? w[radius + a + 1] : 0;
            const float o = float(a + farW / (nearW + farW));
            for (int sign : {1, -1}) {
                k.offset[k.taps] = sign * o;
                k.weight[k.taps++] = float(nearW + farW);
            }
        }
        k.gain = float(std::pow(double(passGain), blurs));
        return k;
    }
    // A blur from half size to half size samples at texel centres.
    // Each original offset reaches half as many texels. Distribute each
    // linear read over its neighbours, then pair those texels again.
    // Return offsets in frame pixels, just like make().
    BlurKernel halfSize() const {
        BlurKernel k;
        k.gain = gain;
        if (!taps) return k;
        float w[5] = {weight[0]};
        for (unsigned i = 1; i < taps; i += 2) {
            const float x = offset[i] * .5f;
            const unsigned a = unsigned(x);
            const float t = x - a;
            w[a] += weight[i] * (1 - t) * (a ? 1 : 2);
            if (a < 4) w[a + 1] += weight[i] * t;
        }
        k.weight[0] = w[0];
        k.taps = 1;
        for (unsigned i : {1u, 3u}) {
            const float sum = w[i] + w[i + 1];
            if (sum == 0) continue;
            const float x = 2 * (i + w[i + 1] / sum);
            for (int sign : {1, -1}) {
                k.offset[k.taps] = sign * x;
                k.weight[k.taps++] = sum;
            }
        }
        return k;
    }
};

} // namespace fsw::render
