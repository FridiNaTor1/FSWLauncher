#pragma once

#include <cstdint>

namespace fsw::audio {

// A final output stage, after the 48 kHz simulation mix. Lower output
// rates must never change voice lifetimes, streaming or random choices.
class Output {
public:
    void process(int16_t* stereo, int frames, int quality, bool mono, bool mute) {
        // PC 0x102f9d60 and 0x102f9da0. Keep the full native mix at the
        // highest setting. The other levels use a fixed-rate converter.
        const int rate = quality == 0 ? 22050 : quality == 3 ? 48000 : 44100;
        if (rate == 48000 && !mono && !mute && phase == 0) {
            // Every frame passes unchanged: only the state the loop below
            // would leave (sample = last = the final frame, previous = the
            // one before it) for a later change of the setting.
            if (frames <= 0) return;
            for (int c = 0; c < 2; ++c) {
                previous[c] = frames >= 2 ? stereo[(frames - 2) * 2 + c] : sample[c];
                sample[c] = last[c] = stereo[(frames - 1) * 2 + c];
            }
            return;
        }
        for (int i = 0; i < frames; ++i, stereo += 2) {
            if (mono || quality == 0)
                stereo[0] = stereo[1] = int16_t((int(stereo[0]) + stereo[1]) / 2);
            phase += rate;
            if (phase >= 48000) {
                phase -= 48000;
                for (int c = 0; c < 2; ++c) {
                    previous[c] = sample[c];
                    sample[c] = stereo[c] + int((last[c] - stereo[c]) * int64_t(phase) / rate);
                }
            }
            for (int c = 0; c < 2; ++c) {
                last[c] = stereo[c];
                if (mute) stereo[c] = 0;
                else if (quality < 2) stereo[c] = int16_t(sample[c]);
                else if (quality == 2)
                    stereo[c] = int16_t(previous[c] + (sample[c] - previous[c]) * int64_t(phase) / 48000);
            }
        }
    }
private:
    int phase = 0, sample[2]{}, previous[2]{}, last[2]{};
};
}  // namespace fsw::audio
