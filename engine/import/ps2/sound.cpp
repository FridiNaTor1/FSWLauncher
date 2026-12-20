// The PS2 sound importer. See sound.h.
#include "import/ps2/sound.h"

#include <algorithm>
#include <cstring>

#include <map>
#include <mutex>
#include <string>
#include <tuple>

#include "assets/overrides.h"
#include "assets/vfs.h"
#include "platform/iso9660.h"
#include "platform/sha256.h"

namespace fsw::import::ps2 {

void DecodeVagChannel(const uint8_t* data, size_t size, audio::SoundChannel* out) {
    *out = audio::SoundChannel{};
    const size_t blocks = size / 16;
    MMI::SpuAdpcm dec;
    int16_t s[28];
    size_t end = blocks, loopBlock = blocks;
    uint8_t endFlags = 0;
    out->pcm.reserve(blocks * 28);
    for (size_t b = 0; b < blocks; ++b) {
        const uint8_t flags = dec.DecodeBlock(data + b * 16, s);
        if (flags & 4) loopBlock = b;  // the loop start: the SPU takes this block's address as the loop address
        out->pcm.insert(out->pcm.end(), s, s + 28);
        if (flags & 1) {
            end = b;
            endFlags = flags;
            break;
        }
    }
    if (end == blocks || !(endFlags & 2)) return;  // no end flag, or an end without repeat: the voice stops there
    out->endRepeats = true;
    if (loopBlock == blocks) return;  // no loop start: a looping voice has nowhere to go (stops)
    out->loopStart = loopBlock * 28;
    out->loop.reserve((end + 1 - loopBlock) * 28);
    for (size_t b = loopBlock; b <= end; ++b) {
        dec.DecodeBlock(data + b * 16, s);
        out->loop.insert(out->loop.end(), s, s + 28);
    }
}

bool ImportVagSample(const ByteReader& read, const MMI::AudioSampleInfo& info, audio::SoundData* out) {
    *out = audio::SoundData{};
    out->rate = info.rate;
    const bool stereo = info.flags & MMI::kAudioStereo;
    const uint32_t size = stereo ? info.size / 2 : info.size;
    std::vector<uint8_t> raw(size);
    for (int c = 0; c < (stereo ? 2 : 1); ++c) {
        const uint64_t offset = info.dataOffset + (c == 0 ? 0 : uint64_t(size) + 0x10);
        if (size && !read(offset, raw.data(), size)) return false;
        out->channels.emplace_back();
        auto& ch = out->channels.back();
        auto& blocks = ch.blocks;
        blocks.count = raw.size() / 16;
        size_t loop = blocks.count;
        for (size_t i = 0; i < blocks.count; ++i) {
            uint8_t flags = raw[i * 16 + 1];
            if (flags & 4) loop = i;
            if (flags & 1) {
                blocks.count = i + 1;
                ch.endRepeats = (flags & 2) != 0;
                break;
            }
        }
        ch.loopStart = std::min(loop, blocks.count) * 28;
        blocks.encoded.assign(raw.begin(), raw.begin() + blocks.count * 16);
        blocks.decode = [](const uint8_t* data, size_t i, audio::SampleBlocks::State& state, int16_t* dst) {
            MMI::SpuAdpcm decoder{state.history[0], state.history[1]};
            decoder.DecodeBlock(data + i * 16, dst);
            state = {{decoder.s1, decoder.s2}};
        };
    }
    return true;
}

bool SoundKey(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info, uint8_t key[32]) {
    if (!lib) return false;
    const bool stereo = info.flags & MMI::kAudioStereo;
    static std::mutex mutex;
    static std::map<std::tuple<std::string, uint32_t, uint32_t, uint16_t, bool>, std::string> cache;
    const auto id = std::make_tuple(lib->name, info.dataOffset, info.size, info.rate, stereo);
    {
        std::lock_guard lock(mutex);
        if (auto it = cache.find(id); it != cache.end()) {
            std::memcpy(key, it->second.data(), 32);
            return true;
        }
    }
    const uint64_t bytes = uint64_t(info.size) + (stereo && !info.interleave ? 0x10 : 0);
    if (bytes > (uint64_t(1) << 31)) return false;
    Sha256 h;
    const uint8_t head[20] = {'F', 'S', 'W', 'V', 'A', 'G', '1', 0, uint8_t(info.rate), uint8_t(info.rate >> 8),
                              uint8_t(stereo), 0, uint8_t(info.size), uint8_t(info.size >> 8), uint8_t(info.size >> 16),
                              uint8_t(info.size >> 24), uint8_t(info.interleave), uint8_t(info.interleave >> 8),
                              uint8_t(info.interleave >> 16), uint8_t(info.interleave >> 24)};
    h.update(head, sizeof head);
    std::vector<uint8_t> buf(0x10000);
    for (uint64_t done = 0; done < bytes;) {
        const size_t n = size_t(std::min<uint64_t>(buf.size(), bytes - done));
        if (!lib->file.read(info.dataOffset + done, buf.data(), n)) return false;
        h.update(buf.data(), n);
        done += n;
    }
    h.digest(key);
    std::lock_guard lock(mutex);
    cache[id] = std::string(reinterpret_cast<const char*>(key), 32);
    return true;
}

namespace {
// The override of a sample / stream as PCM at the original's rate and channel count (empty: none).
std::vector<int16_t> OverridePcm(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info, int channels) {
    if (!fsw::assets::HasAssets(fsw::assets::kSoundOverride)) return {};
    uint8_t key[32];
    fsw::assets::SoundPcm over;
    if (!SoundKey(lib, info, key) || !fsw::assets::FindSoundOverride(key, &over)) return {};
    return fsw::assets::ConvertPcm(over, info.rate ? info.rate : over.rate, channels);
}

// A replaced stream: the whole PCM in memory.
class PcmStreamSource : public audio::StreamSource {
public:
    PcmStreamSource(std::vector<int16_t> pcm, int channels) : m_pcm(std::move(pcm)), m_channels(channels) {}
    int Channels() const override { return m_channels; }
    size_t Read(int16_t* out, size_t frames) override {
        const size_t avail = (m_pcm.size() - m_pos) / size_t(m_channels);
        const size_t take = std::min(avail, frames);
        std::memcpy(out, m_pcm.data() + m_pos, take * size_t(m_channels) * sizeof(int16_t));
        m_pos += take * size_t(m_channels);
        return take;
    }
    bool Rewind() override {
        m_pos = 0;
        return true;
    }

private:
    std::vector<int16_t> m_pcm;
    int m_channels;
    size_t m_pos = 0;
};
}  // namespace

bool ImportVagSample(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info, audio::SoundData* out) {
    if (!lib) return false;
    if (!ImportVagSample([lib](uint64_t o, void* d, size_t n) { return lib->file.read(o, d, n); }, info, out))
        return false;
    const int channels = int(out->channels.size());
    std::vector<int16_t> pcm = channels ? OverridePcm(lib, info, channels) : std::vector<int16_t>{};
    if (pcm.empty()) return true;
    const size_t frames = pcm.size() / size_t(channels);
    for (int c = 0; c < channels; ++c) {
        audio::SoundChannel& ch = out->channels[size_t(c)];
        const size_t oldFrames = ch.mainFrames();
        const bool loops = ch.endRepeats && ch.loopStart < oldFrames;
        const size_t loopStart = oldFrames ? std::min(frames - 1, ch.loopStart * frames / oldFrames) : 0;
        ch.blocks = audio::SampleBlocks{};
        ch.pcm.resize(frames);
        for (size_t f = 0; f < frames; ++f) ch.pcm[f] = pcm[f * size_t(channels) + size_t(c)];
        ch.loop.clear();
        if (loops) ch.loop.assign(ch.pcm.begin() + std::ptrdiff_t(loopStart), ch.pcm.end());
        ch.loopStart = loops ? loopStart : 0;
    }
    return true;
}

VagStreamSource::VagStreamSource(ByteReader read, const MMI::AudioSampleInfo& info)
    : m_read(std::move(read)), m_info(info) {
    const bool stereo = info.flags & MMI::kAudioStereo;
    m_channels = stereo ? 2 : 1;
    m_perChannel = stereo ? info.size / 2 : info.size;
    if (stereo && info.interleave == 0) m_failed = true;  // (stereo streams are interleaved: VAGi)
}

// The next piece: one interleave block per channel (stereo), 0x800 bytes (mono).
bool VagStreamSource::Refill() {
    m_pcm.clear();
    m_pcmPos = 0;
    if (m_failed || m_consumed >= m_perChannel) return false;
    const uint64_t chunk = m_channels == 2 ? m_info.interleave - m_consumed % m_info.interleave : 0x800;
    const uint64_t n = std::min<uint64_t>(chunk, m_perChannel - m_consumed) & ~uint64_t(15);
    if (n == 0) {
        m_consumed = m_perChannel;
        return false;
    }
    int16_t s[2][28];
    m_raw.resize(size_t(n) * size_t(m_channels));
    if (m_channels == 1) {
        if (!m_read(m_info.dataOffset + m_consumed, m_raw.data(), size_t(n))) return m_failed = true, false;
    } else {
        // block k of channel c at (2k + c) * interleave
        const uint64_t k = m_consumed / m_info.interleave;
        const uint64_t left = m_info.dataOffset + 2 * k * m_info.interleave + m_consumed % m_info.interleave;
        if (!m_read(left, m_raw.data(), size_t(n)) || !m_read(left + m_info.interleave, m_raw.data() + n, size_t(n)))
            return m_failed = true, false;
    }
    m_pcm.resize(size_t(n / 16 * 28) * size_t(m_channels));
    for (uint64_t o = 0, j = 0; o < n; o += 16, j += 28)
        for (int c = 0; c < m_channels; ++c) {
            m_dec[c].DecodeBlock(m_raw.data() + size_t(c) * size_t(n) + o, s[c]);
            for (int i = 0; i < 28; ++i) m_pcm[size_t((j + uint64_t(i)) * uint64_t(m_channels)) + size_t(c)] = s[c][i];
        }
    m_consumed += n;
    return true;
}

size_t VagStreamSource::Read(int16_t* out, size_t frames) {
    size_t done = 0;
    while (done < frames) {
        if (m_pcmPos >= m_pcm.size() && !Refill()) break;
        const size_t avail = (m_pcm.size() - m_pcmPos) / size_t(m_channels);
        const size_t take = std::min(avail, frames - done);
        std::memcpy(out + done * size_t(m_channels), m_pcm.data() + m_pcmPos, take * size_t(m_channels) * sizeof(int16_t));
        m_pcmPos += take * size_t(m_channels);
        done += take;
    }
    return done;
}

bool VagStreamSource::Rewind() {
    if (m_failed) return false;
    m_consumed = 0;
    m_pcm.clear();
    m_pcmPos = 0;
    return true;
}

std::unique_ptr<audio::StreamSource> OpenVagStream(MMI::BOLTLib* lib, const MMI::AudioSampleInfo& info) {
    if (!lib) return nullptr;
    const int channels = (info.flags & MMI::kAudioStereo) ? 2 : 1;
    if (std::vector<int16_t> pcm = OverridePcm(lib, info, channels); !pcm.empty())
        return std::make_unique<PcmStreamSource>(std::move(pcm), channels);  // notes/ASSETS.md section 3
    auto file = std::make_shared<fsw::iso::ImageFile>();
    if (!file->open(lib->name)) return nullptr;
    auto src = std::make_unique<VagStreamSource>(
        [file](uint64_t o, void* d, size_t n) { return file->read(o, d, n); }, info);
    if (src->Failed()) return nullptr;
    return src;
}

}  // namespace fsw::import::ps2
