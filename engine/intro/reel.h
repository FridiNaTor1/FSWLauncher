#pragma once
// What the start-up film needs besides its code, and the film while it runs. Both games show it with these: Ten Hammers in its
// own pictures, the first game in place of its renderer (guest.h).
#include <memory>

#include "intro/film.h"

namespace fsw::intro {

inline constexpr int kSoundRate = 48000;
// A picture is seen so much later than the sound of its moment is heard; it is drawn for a moment further on by that. On the
// PS Vita about 40 ms (the chip's work, and the refresh it waits for) against 15 (the sound port's buffers).
#ifdef __vita__
inline constexpr double kSeenLater = 0.025;
#else
inline constexpr double kSeenLater = 0;
#endif

struct Reel {
    std::array<Pixels, kPictures> pictures;
    std::vector<int16_t> sound;               // two channels; empty: this program has no Opus
    size_t Samples() const { return sound.size() / 2; }
};
// Decoded on a thread of its own from the first call on, which comes early in a program's start; Take waits for it. The next
// Take begins anew: nothing is kept.
void PrepareReel();
std::shared_ptr<const Reel> TakeReel();       // null: a picture is missing

class Show {
public:
    Show(gpu::Device& device, const Reel& reel, const Quality& quality = kQuality);
    bool IsReady() const { return ready_; }
    // The picture for `time`, the film's by the game's clock. That one is read whenever a picture happens to begin; what is
    // shown goes on evenly.
    void Record(double time, int width, int height, const gpu::Rect& part = {});
    void Release() { film_.Release(); }

private:
    Film film_;
    bool ready_;
    double last_ = -1, step_ = 0, shown_ = 0;
};

}  // namespace fsw::intro
