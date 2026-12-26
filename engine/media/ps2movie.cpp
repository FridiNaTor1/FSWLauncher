#include "media/ps2movie.h"

#include <algorithm>
#include <cmath>
#include <deque>

#include "bolt/bolt.h"
#include "media/ipustream.h"
#include "media/mpeg2video.h"
#include "media/pss.h"
#include "media/vag.h"
#include "platform/fs_util.h"

namespace fsw::media {
struct Ps2Movie::Decoder {
    // IPU: every picture stands alone
    MMI::BOLTLib* archive = nullptr;
    MMI::IPUSTREAM pictures;
    std::vector<uint32_t> whole;  // the picture, when not all of it is shown
    // PSS: the decoder hands them out a few at a time
    MMI::PssMovie pss;
    std::unique_ptr<MMI::Mpeg2VideoDecoder> video;
    std::deque<std::vector<uint32_t>> ready;
    size_t fed = 0;
    bool flushed = false;
    ~Decoder() {
        pictures.Close();
        if (archive) MMI::CloseBOLTLib(&archive);
    }
};

Ps2Movie::Ps2Movie() = default;
Ps2Movie::~Ps2Movie() = default;

bool Ps2Movie::openIpu(const std::filesystem::path& archive, uint32_t film, uint32_t track) {
    auto d = std::make_unique<Decoder>();
    if (!MMI::OpenBOLTLib(&d->archive, MMI::DefaultBOLTProcs(), fsw::pathToUtf8(archive)) || !d->pictures.Open(d->archive, film)) return false;
    width = d->pictures.Width(), height = d->pictures.Height(), m_cut = 0;
    frame = -1, frames = d->pictures.NumFrames(), fps = d->pictures.Fps();
    if (frames <= 0 || !(fps > 0 && fps <= 120)) return false;
    pixels.assign(size_t(width) * size_t(height), 0);
    MMI::AudioSampleInfo info;
    std::vector<int16_t> samples;
    int channels = 0;
    pcm.clear();
    if (MMI::ReadMemberVagInfo(d->archive, track, &info) && MMI::DecodeAudioSample(d->archive, info, &samples, &channels)) sound(samples, channels, info.rate);
    m_decoder = std::move(d);
    return true;
}

bool Ps2Movie::showRows(Rows rows, int cut, Rows before) {
    if (!m_decoder || !m_decoder->archive) return false;
    const auto inside = [&](Rows r) { return r.first >= 0 && r.count > 0 && r.first + r.count <= m_decoder->pictures.Height(); };
    if (!inside(rows) || (cut > 0 && !inside(before))) return false;
    m_rows = rows, m_before = before, m_cut = cut;
    height = cut > 0 ? std::max(rows.count, before.count) : rows.count;
    m_decoder->whole.assign(size_t(width) * size_t(m_decoder->pictures.Height()), 0);
    pixels.assign(size_t(width) * size_t(height), 0);
    return true;
}

bool Ps2Movie::openPss(const std::filesystem::path& path) {
    auto d = std::make_unique<Decoder>();
    if (!d->pss.Open(path)) return false;
    frame = -1, frames = int(d->pss.PictureCount()), fps = d->pss.FrameRate();
    m_decoder = std::move(d);
    std::vector<int16_t> samples;
    pcm.clear();
    if (m_decoder->pss.Audio().present && m_decoder->pss.DecodeAudio(&samples)) sound(samples, int(m_decoder->pss.Audio().channels), m_decoder->pss.Audio().rate);
    // Its first picture says how big they are
    width = height = 0;
    if (frames <= 0 || !next()) return m_decoder = nullptr, false;
    return rewind();
}

// To 48000 Hz stereo with a windowed sinc (the discs have 24000 and 48000)
void Ps2Movie::sound(const std::vector<int16_t>& from, int channels, uint32_t rate) {
    if (channels < 1 || channels > 2 || rate < 8000 || rate > 48000) return;
    const size_t count = from.size() / size_t(channels);
    const auto sample = [&](int64_t i, int c) { return i < 0 || size_t(i) >= count ? 0.0f : float(from[size_t(i) * size_t(channels) + size_t(c % channels)]); };
    constexpr int kReach = 12, kPhases = 48;  // 48000 / gcd with every rate the discs have
    const size_t out = size_t(uint64_t(count) * 48000 / rate);
    pcm.resize(2 * out);
    std::vector<float> kernel(size_t(kPhases) * 2 * kReach);
    for (int p = 0; p < kPhases; ++p) {
        float sum = 0;
        for (int k = 0; k < 2 * kReach; ++k) {
            const float x = float(k - kReach + 1) - float(p) / kPhases, a = 3.14159265f * x;
            const float value = x == 0 ? 1 : std::sin(a) / a * (0.5f + 0.5f * std::cos(a / kReach));
            sum += kernel[size_t(p * 2 * kReach + k)] = value;
        }
        for (int k = 0; k < 2 * kReach; ++k) kernel[size_t(p * 2 * kReach + k)] /= sum;
    }
    for (size_t i = 0; i < out; ++i) {
        const uint64_t at = uint64_t(i) * rate;
        const auto whole = int64_t(at / 48000);
        const float* k = &kernel[size_t(at % 48000 * kPhases / 48000) * 2 * kReach];
        for (int c = 0; c < 2; ++c) {
            float sum = 0;
            if (rate == 48000) sum = sample(whole, c);
            else for (int n = 0; n < 2 * kReach; ++n) sum += k[n] * sample(whole + n - kReach + 1, c);
            pcm[2 * i + size_t(c)] = int16_t(std::clamp(std::lround(sum), -32768l, 32767l));
        }
    }
}

bool Ps2Movie::next() {
    if (!m_decoder || frame + 1 >= frames) return false;
    Decoder& d = *m_decoder;
    if (d.archive) {
        auto& picture = d.whole.empty() ? pixels : d.whole;
        if (!d.pictures.DecodeFrameTo(frame + 1, reinterpret_cast<uint8_t*>(picture.data()))) return false;
        const Rows rows = frame + 1 < m_cut ? m_before : m_rows;
        if (!d.whole.empty() && rows.count == height) {
            std::copy_n(picture.begin() + ptrdiff_t(width) * rows.first, pixels.size(), pixels.begin());
        } else if (!d.whole.empty()) {
            for (int y = 0; y < height; ++y) {
                // in 256ths of a row, from the middle of one to the middle of another
                const int at = std::clamp(((2 * y + 1) * rows.count * 128) / height - 128, 0, (rows.count - 1) * 256);
                const uint32_t part = uint32_t(at & 255), *upper = &picture[size_t(rows.first + (at >> 8)) * size_t(width)];
                const uint32_t* lower = part ? upper + width : upper;
                for (int x = 0; x < width; ++x) {
                    uint32_t out = 0;
                    for (unsigned c = 0; c < 32; c += 8) out |= (((upper[x] >> c & 255) * (256 - part) + (lower[x] >> c & 255) * part + 128) >> 8) << c;
                    pixels[size_t(y) * size_t(width) + size_t(x)] = out;
                }
            }
        }
    } else {
        if (!d.video) d.video = MMI::CreateMpeg2VideoDecoder();
        const auto keep = [&](const MMI::YuvFrame& f) {
            if (!width) width = f.width, height = f.height;
            if (f.width != width || f.height != height) return;
            d.ready.emplace_back(size_t(f.width) * size_t(f.height));
            MMI::YuvFrameToRgba(f, reinterpret_cast<uint8_t*>(d.ready.back().data()));
        };
        const auto& stream = d.pss.Video();
        while (d.video && d.ready.empty() && !d.flushed) {
            const size_t some = std::min<size_t>(16 * 1024, stream.size() - d.fed);
            d.flushed = !some;
            if (!(some ? d.video->Feed(stream.data() + d.fed, some, keep) : d.video->Flush(keep))) return false;
            d.fed += some;
        }
        if (d.ready.empty()) return false;
        pixels = std::move(d.ready.front());
        d.ready.pop_front();
    }
    ++frame;
    return true;
}

bool Ps2Movie::rewind() {
    if (!m_decoder) return false;
    m_decoder->video = nullptr, m_decoder->fed = 0, m_decoder->flushed = false;
    m_decoder->ready.clear();
    frame = -1;
    return true;
}
}  // namespace fsw::media
