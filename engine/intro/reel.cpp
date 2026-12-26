#include "intro/reel.h"

#include <cmath>
#include <cstring>
#include <future>
#include <mutex>

#include "platform/prompt_atlas.h"
#include "platform/vita_formats.h"

#ifdef FSW_FILM_SOUND
#include <opus.h>
#endif

#include "film_change.h"
#include "film_extra0.h"
#include "film_extra1.h"
#include "film_shapes.h"
#include "film_sound.h"
#include "film_words.h"

namespace fsw::intro {
namespace {

// tools/intro/sound.py wrote it
std::vector<int16_t> DecodeSound([[maybe_unused]] const uint8_t* data, [[maybe_unused]] size_t size) {
    std::vector<int16_t> out;
#ifdef FSW_FILM_SOUND
    const auto number = [&](size_t at) { return size_t(data[at] | data[at + 1] << 8); };
    int error = 0;
    std::unique_ptr<OpusDecoder, void (*)(OpusDecoder*)> decoder(opus_decoder_create(kSoundRate, 2, &error), opus_decoder_destroy);
    if (size < 8 || std::memcmp(data, "FSWO", 4) || !decoder) return out;
    constexpr int kMost = 5760;
    const size_t skip = number(4) * 2, packets = number(6);
    size_t at = 8, made = 0;
    for (size_t i = 0; i < packets && at + 2 <= size; i++) {
        const size_t length = number(at);
        if ((at += 2) + length > size) break;
        out.resize(made + kMost * 2);
        const int samples = opus_decode(decoder.get(), data + at, opus_int32(length), out.data() + made, kMost, 0);
        if (samples < 0) break;
        made += size_t(samples) * 2, at += length;
    }
    out.resize(made);
    out.erase(out.begin(), out.begin() + std::ptrdiff_t(std::min(skip, out.size())));
    out.resize(std::min(out.size(), size_t(kLength * kSoundRate) * 2));
#endif
    return out;
}

// The PS Vita's screen has half the lines; and its graphics chip an order of its own, which would hold up the first picture
void Fit([[maybe_unused]] Pixels& p, [[maybe_unused]] bool shapes) {
#ifdef __vita__
    if (shapes) p = Smaller(p);
    std::vector<uint8_t> out(p.rgba.size());
    const unsigned w = unsigned(p.width), h = unsigned(p.height);
    const uint8_t* from = p.rgba.data();
    vita::walkSwizzled(w, h, [&](unsigned x, unsigned y, size_t place) { std::memcpy(&out[place * 4], from + (size_t(y) * w + x) * 4, 4); });
    p.rgba = std::move(out), p.swizzled = true;
#endif
}

std::shared_ptr<const Reel> Decode() {
    auto reel = std::make_shared<Reel>();
    const std::pair<const unsigned char*, size_t> files[] = {
        {film_shapes, sizeof film_shapes}, {film_extra0, sizeof film_extra0}, {film_extra1, sizeof film_extra1}, {film_words, sizeof film_words}, {film_change, sizeof film_change}};
#ifdef __vita__
    constexpr size_t kThreads = 1;                // and this one: a core is left for the game, which is loading then
#else
    constexpr size_t kThreads = std::size(files);
#endif
    std::array<std::future<bool>, kThreads> parts;
    for (size_t first = 0; first < parts.size(); first++)
        parts[first] = std::async(std::launch::async, [&, first] {
            for (size_t i = first; i < std::size(files); i += kThreads) {
                Pixels& p = reel->pictures[i];
                if (!prompts::decode(files[i].first, int(files[i].second), &p.rgba, &p.width, &p.height)) return false;
                Fit(p, true);
            }
            return true;
        });
    auto& noise = reel->pictures[kPictures - 1];
    noise = MakeNoise();
    Fit(noise, false);
    reel->sound = DecodeSound(film_sound, sizeof film_sound);
    bool all = true;
    for (auto& part : parts) all &= part.get();
    return all ? reel : nullptr;
}

std::mutex s_Lock;
std::future<std::shared_ptr<const Reel>> s_Coming;

}  // namespace

void PrepareReel() {
    const std::lock_guard lock(s_Lock);
    if (!s_Coming.valid()) s_Coming = std::async(std::launch::async, Decode);
}

std::shared_ptr<const Reel> TakeReel() {
    PrepareReel();
    const std::lock_guard lock(s_Lock);
    return s_Coming.get();
}

Show::Show(gpu::Device& device, const Reel& reel, const Quality& quality) : film_(device), ready_(film_.Load(reel.pictures, quality)) {}

void Show::Record(double time, int width, int height, const gpu::Rect& part) {
    if (last_ < 0 || std::fabs(time - shown_) > 0.05) {
        shown_ = time;
    } else {
        const double step = time - last_;
        step_ = step_ > 0 ? step_ + 0.1 * (step - step_) : step;
        shown_ += step_ + 0.05 * (time - shown_ - step_);
    }
    last_ = time;
    film_.Record(float(shown_), width, height, part);
}

}  // namespace fsw::intro
