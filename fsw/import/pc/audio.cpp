#include "import/pc/audio.h"
#include "assets/overrides.h"
#include "assets/vfs.h"
#include "import/pc/files.h"
#include "import/xbox/xact.h"
#include "interface/crc.h"
#include "platform/iso9660.h"
#include "platform/sha256.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <list>
#include <mutex>
#include <thread>

namespace fsw::pc {
namespace {
uint16_t half(Bytes b, size_t i) { return b[i] | (b[i+1] << 8); }
uint32_t word(Bytes b, size_t i) { return half(b,i) | uint32_t(half(b,i+2)) << 16; }
bool fits(Bytes b, size_t i, size_t n) { return i <= b.size() && n <= b.size() - i; }
int channels(uint32_t f) { return import::xbox::WaveChannels(f); }
int rate(uint32_t f) { return import::xbox::WaveRate(f); }
size_t frames(size_t n, uint32_t f) { return import::xbox::WaveFrames(n, f); }
}  // namespace

bool decodeWave(Bytes b, uint32_t f, audio::SoundData& out) { return import::xbox::DecodeWave(b, f, out); }

bool Audio::bank(Bytes b, const std::filesystem::path& path, uint64_t length, uint64_t at) {
    import::xbox::WaveBank bank;
    if (!import::xbox::ReadWaveBank(b, length, bank)) return false;
    auto& ids = banks[bank.name];
    for (const auto& e : bank.entries) {
        const auto f = e.format, size = e.size;
        Wave wave{path, {}, uint32_t(at+bank.dataOffset+e.offset), size, f, float(frames(size,f))/rate(f)};
        if (e.loopSize && uint64_t(e.loopStart)+e.loopSize == size) wave.loopStart = frames(e.loopStart,f);
        if (path.empty()) {
            auto data = b.subspan(wave.offset, size);
            wave.data.assign(data.begin(), data.end());
        }
        ids.push_back(uint32_t(waves.size()));
        waves.push_back(std::move(wave));
    }
    return true;
}

std::shared_ptr<const audio::SoundData> Audio::sample(uint32_t id, bool loop) const {
    return wave(id, loop ? ~0u : 0);
}

void waveKey(Bytes b, uint32_t f, uint8_t key[32]) {
    Sha256 h;
    const uint8_t head[12] = {'F','S','W','X','W','B','1',0, uint8_t(f), uint8_t(f >> 8), uint8_t(f >> 16), uint8_t(f >> 24)};
    h.update(head, sizeof head);
    h.update(b.data(), b.size());
    h.digest(key);
}

namespace {
// Decoded a piece at a time, so that the Vita's reader thread lets others have its core in between: the world builder
// has the same priority there and waits for as long as this runs (60 ms for a voice line of ten seconds).
bool decodeInPieces(Bytes b, uint32_t format, audio::SoundData& out) {
    const size_t piece = ((format & 3) == 1 ? 36u * 64 : 2u * 8192) * size_t(channels(format));
    if (b.size() <= piece) return decodeWave(b, format, out);
    out = {};
    out.rate = rate(format);
    out.channels.resize(size_t(channels(format)));
    for (auto& ch : out.channels) ch.pcm.reserve(frames(b.size(), format));
    audio::SoundData part;
    for (size_t at = 0; at < b.size(); at += piece) {
        if (!decodeWave(b.subspan(at, std::min(piece, b.size() - at)), format, part)) return false;
        for (size_t ch = 0; ch < out.channels.size(); ++ch)
            out.channels[ch].pcm.insert(out.channels[ch].pcm.end(), part.channels[ch].pcm.begin(), part.channels[ch].pcm.end());
#ifdef __vita__
        std::this_thread::sleep_for(std::chrono::microseconds(100));  // (yield does nothing in its library)
#endif
    }
    return true;
}

// How a voice repeats the decoded wave: the Xbox stores the repeated part separately.
void setPasses(audio::SoundData& sound, unsigned repeats, size_t loopStart, bool xbox) {
    for (auto& ch : sound.channels) {
        if (xbox && repeats) {
            ch.loop = ch.pcm;
            ch.endRepeats = true;
        } else {
            ch.repeats = repeats;
            ch.loopStart = loopStart;
        }
    }
}
}  // namespace

// What a level keeps of the waves it plays from its own file.
struct Audio::BankCache {
    struct Entry {
        std::list<size_t>::iterator position;
        std::vector<uint8_t> bytes;
        std::list<size_t>::iterator played;
        std::shared_ptr<const audio::SoundData> sound;
        unsigned repeats = 0;
    };
    std::mutex mutex;  // the lists below; never held while reading or decoding
    // A cold effect needs a separate file open and card read. While the
    // prepared level's main block is still resident, seed the cache with its
    // small effects. Leave room for larger effects encountered during combat.
    // Only the in-pak directory is eligible, before loadFolder adds music.
    size_t remaining = 4 * 1024 * 1024;
    std::vector<Entry> entries;
    std::list<size_t> recent;
    // A burst plays the same few waves many times a second. Its voices share one decoded copy instead of allocating
    // and decoding the wave for each of them. The copy outlives its voices up to this budget, the oldest goes first.
    static constexpr size_t kSoundBytes = 4 * 1024 * 1024;
    size_t soundBytes = 0;
    std::list<size_t> sounds;

    BankCache(const std::vector<Wave>& waves, Bytes pak) : entries(waves.size()) {
        for (size_t i = 0; i < waves.size(); ++i) {
            const auto& w = waves[i];
            if (w.size <= 32 * 1024 && w.size <= remaining && fits(pak, w.offset, w.size))
                remember(i, pak.subspan(w.offset, w.size));
        }
    }

    bool recall(size_t index, std::vector<uint8_t>& bytes) {
        std::lock_guard lock(mutex);
        auto& entry = entries[index];
        if (entry.bytes.empty()) return false;
        recent.splice(recent.begin(), recent, entry.position);
        bytes = entry.bytes;
        return true;
    }
    void remember(size_t index, Bytes data) {
        std::lock_guard lock(mutex);
        if (!entries[index].bytes.empty()) return;
        while (remaining < data.size() && !recent.empty()) {
            auto& victim = entries[recent.back()];
            remaining += victim.bytes.size();
            std::vector<uint8_t>().swap(victim.bytes);
            recent.pop_back();
        }
        if (data.size() <= remaining) {
            recent.push_front(index);
            auto& entry = entries[index];
            entry.position = recent.begin();
            entry.bytes.assign(data.begin(), data.end());
            remaining -= data.size();
        }
    }

    std::shared_ptr<const audio::SoundData> find(size_t index, unsigned repeats) {
        std::lock_guard lock(mutex);
        auto& entry = entries[index];
        if (!entry.sound || entry.repeats != repeats) return {};
        sounds.splice(sounds.begin(), sounds, entry.played);
        return entry.sound;
    }
    void keep(size_t index, unsigned repeats, const std::shared_ptr<const audio::SoundData>& sound) {
        const size_t size = sound->Bytes();
        if (size > kSoundBytes / 4) return;
        std::lock_guard lock(mutex);
        auto& entry = entries[index];
        if (entry.sound) forget(index);
        while (soundBytes + size > kSoundBytes) forget(sounds.back());
        sounds.push_front(index);
        entry.played = sounds.begin();
        entry.sound = sound;
        entry.repeats = repeats;
        soundBytes += size;
    }
    void forget(size_t index) {
        auto& entry = entries[index];
        soundBytes -= entry.sound->Bytes();
        sounds.erase(entry.played);
        entry.sound.reset();
    }
};

bool Audio::encoded(size_t index, std::vector<uint8_t>& bytes, uint32_t& format) const {
    if (index >= waves.size()) return false;
    const auto& wave = waves[index];
    format = wave.format;
    if (wave.path.empty()) {
        bytes = wave.data;
        return true;
    }
    return read(cache.get(), index, wave, bytes);
}

// The encoded bytes of a wave that is in a file, from the level's cache or the file.
bool Audio::read(BankCache* cache, size_t index, const Wave& wave, std::vector<uint8_t>& bytes) {
    const bool cached = cache && index < cache->entries.size() && wave.size < kStreamBytes;
    if (cached && cache->recall(index, bytes)) return true;
    iso::ImageFile file;
    bytes.resize(wave.size);
    if (!file.open(wave.path) || !file.read(wave.offset, bytes.data(), wave.size, false)) return false;
    if (cached) cache->remember(index, bytes);
    return true;
}

std::shared_ptr<const audio::SoundData> Audio::wave(uint32_t id, unsigned repeats) const {
    if (id-First >= waves.size()) return {};
    const auto& wave = waves[id-First];
    // (a replacement from the owner's assets is converted each time)
    const bool shared = cache && id - First < cache->entries.size() && !assets::HasAssets(assets::kSoundOverride);
    if (shared)
        if (auto sound = cache->find(id - First, repeats)) return sound;
    std::vector<uint8_t> data;
    uint32_t format;
    if (!wave.path.empty() && !encoded(id - First, data, format)) return {};
    const Bytes bytes = data.empty() ? Bytes(wave.data) : Bytes(data);
    auto result = std::make_shared<audio::SoundData>();
    size_t loopStart = wave.loopStart;
    uint8_t key[32];
    assets::SoundPcm over;
    if (assets::HasAssets(assets::kSoundOverride) && (waveKey(bytes, wave.format, key), assets::FindSoundOverride(key, &over))) {
        // the owner's replacement at the wave's own rate and channel count
        const int count = channels(wave.format);
        const auto pcm = assets::ConvertPcm(over, rate(wave.format), count);
        if (count < 1 || pcm.empty()) return {};
        result->rate = rate(wave.format);
        result->channels.resize(count);
        for (int ch = 0; ch < count; ++ch)
            for (size_t i = ch; i < pcm.size(); i += count) result->channels[ch].pcm.push_back(pcm[i]);
        if (loopStart >= result->channels[0].pcm.size()) loopStart = 0;
    } else if (!decodeWave(bytes, wave.format, *result)) return {};
    setPasses(*result, repeats, loopStart, xbox);
    if (shared) cache->keep(id - First, repeats, result);
    return result;
}

// A wave on its way from the card. It holds all it needs: the level can be gone when the reader thread gets to it.
class Audio::Loader final : public audio::SoundLoader {
public:
    Loader(std::shared_ptr<BankCache> cache, size_t index, const Wave& wave, unsigned repeats, bool xbox)
        : m_cache(std::move(cache)), m_index(index),
          m_wave{wave.path, {}, wave.offset, wave.size, wave.format, wave.seconds, wave.loopStart}, m_repeats(repeats),
          m_xbox(xbox) {}
    std::shared_ptr<const audio::SoundData> Load() override {
        const bool shared = m_cache && m_index < m_cache->entries.size();
        if (shared)  // (another voice's loader was faster)
            if (auto sound = m_cache->find(m_index, m_repeats)) return sound;
        std::vector<uint8_t> bytes;
        auto result = std::make_shared<audio::SoundData>();
        if (!read(m_cache.get(), m_index, m_wave, bytes) || !decodeInPieces(bytes, m_wave.format, *result)) return {};
        setPasses(*result, m_repeats, m_wave.loopStart, m_xbox);
        if (shared) m_cache->keep(m_index, m_repeats, result);
        return result;
    }

private:
    std::shared_ptr<BankCache> m_cache;
    size_t m_index;
    Wave m_wave;
    unsigned m_repeats;
    bool m_xbox;
};

Audio::Request Audio::request(uint32_t id, unsigned repeats) const {
    if (id - First >= waves.size() || assets::HasAssets(assets::kSoundOverride)) return {};
    const auto& wave = waves[id - First];
    if (wave.path.empty() || !frames(wave.size, wave.format)) return {};
    if (cache && id - First < cache->entries.size())
        if (auto sound = cache->find(id - First, repeats)) return {std::move(sound), {}};
    return {{}, std::make_shared<Loader>(cache, id - First, wave, repeats, xbox)};
}

namespace {
// Xbox IMA or PCM blocks read from the wave bank file a few at a time (decodeWave per chunk: every IMA block starts
// with its own predictor), the passes as Audio::wave gives them.
class WaveStream final : public audio::StreamSource {
public:
    // (Xbox waves: Audio::wave's repeat is the voice's loop part, which a one-shot voice never plays)
    WaveStream(std::filesystem::path path, uint32_t offset, uint32_t size, uint32_t format, size_t loopStart,
               unsigned repeats, bool xbox)
        : m_offset(offset), m_size(size), m_format(format), m_loopStart(xbox ? 0 : loopStart), m_repeats(xbox ? 0 : repeats) {
        m_open = m_file.open(path);
        m_channels = channels(format);
        m_blockBytes = (format & 3) == 1 ? 36u * m_channels : 2u * m_channels * 512;
        m_blockFrames = (format & 3) == 1 ? 64 : 512;
        m_total = frames(size, format);
    }
    bool ok() const { return m_open && m_total; }
    int Channels() const override { return m_channels; }
    size_t Read(int16_t* out, size_t count) override {
        size_t done = 0;
        while (done < count) {
            if (m_at >= m_total) {
                if (!m_repeats) break;
                if (m_repeats != ~0u) --m_repeats;
                seek(m_loopStart);
                if (m_at >= m_total) break;
            }
            if (m_pcmAt >= m_pcmFrames && !fill()) break;
            const size_t n = std::min({count - done, m_pcmFrames - m_pcmAt, m_total - m_at});
            for (size_t i = 0; i < n; ++i)
                for (int ch = 0; ch < m_channels; ++ch)
                    out[(done + i) * m_channels + ch] = m_decoded.channels[size_t(ch)].pcm[m_pcmAt + i];
            done += n;
            m_pcmAt += n;
            m_at += n;
        }
        return done;
    }
    bool Rewind() override {
        seek(0);
        return true;
    }

private:
    static constexpr size_t kChunkBlocks = 32;
    void seek(size_t frame) {
        m_block = frame / m_blockFrames;
        m_pcmFrames = m_pcmAt = 0;
        m_skip = frame % m_blockFrames;
        m_at = frame;
    }
    bool fill() {
        const uint64_t start = uint64_t(m_block) * m_blockBytes;
        if (start >= m_size) return false;
        const size_t bytes = size_t(std::min<uint64_t>(m_size - start, uint64_t(kChunkBlocks) * m_blockBytes));
        m_chunk.resize(bytes);
        if (!m_file.read(m_offset + start, m_chunk.data(), bytes) || !decodeWave(m_chunk, m_format, m_decoded))
            return false;
        m_block += bytes / m_blockBytes;
        m_pcmFrames = m_decoded.channels[0].pcm.size();
        m_pcmAt = std::min(m_skip, m_pcmFrames);
        m_skip = 0;
        return m_pcmAt < m_pcmFrames;
    }
    iso::ImageFile m_file;
    bool m_open = false;
    uint32_t m_offset, m_size, m_format;
    size_t m_loopStart;
    unsigned m_repeats;
    int m_channels = 1;
    size_t m_blockBytes = 36, m_blockFrames = 64, m_total = 0;
    size_t m_block = 0, m_at = 0, m_skip = 0, m_pcmAt = 0, m_pcmFrames = 0;
    std::vector<uint8_t> m_chunk;
    audio::SoundData m_decoded;
};
}  // namespace

bool Audio::streamed(uint32_t id) const {
    if (id - First >= waves.size()) return false;
    const auto& wave = waves[id - First];
    return !wave.path.empty() && wave.size >= kStreamBytes && !assets::HasAssets(assets::kSoundOverride);
}
int Audio::waveRate(uint32_t id) const { return id - First < waves.size() ? rate(waves[id - First].format) : 0; }
int Audio::waveChannels(uint32_t id) const { return id - First < waves.size() ? channels(waves[id - First].format) : 0; }

std::unique_ptr<audio::StreamSource> Audio::stream(uint32_t id, unsigned repeats) const {
    if (!streamed(id)) return {};
    const auto& wave = waves[id - First];
    auto source = std::make_unique<WaveStream>(wave.path, wave.offset, wave.size, wave.format, wave.loopStart, repeats, xbox);
    if (!source->ok()) return {};
    return source;
}

bool Audio::soundBank(Bytes b, Bytes hashes) {
    import::xbox::SoundBank bank;
    if (!import::xbox::ReadSoundBankNames(b, bank)) return false;
    std::vector<const std::vector<uint32_t>*> groups;
    for (const auto& name : bank.waveBanks) {
        auto it = banks.find(name);
        groups.push_back(it == banks.end() ? nullptr : &it->second);
    }
    const import::xbox::SoundBankOptions options{hashes, xbox, [&](unsigned group, unsigned wave) -> uint32_t {
        return groups[group] && wave < groups[group]->size() ? First + (*groups[group])[wave] : 0;
    }};
    if (!import::xbox::ReadSoundBank(b, options, bank)) return false;
    const auto& prefix = bank.name;
    soundBanks.insert(CalcLowerCRC(prefix.c_str()));
    const unsigned category = prefix == "Speech" ? 0x20 : prefix == "Music" ? 0x10 :
                              prefix == "Menu" || prefix == "mapZoom" ? 0x40 : 8;
    for (auto& row : bank.cues) {
        if (row.sounds.empty()) continue;
        auto& cue = cues[row.crc];
        cue.crc = row.crc;
        for (const auto& sound : row.sounds) {
            mma::Variant var;
            var.atten = sound.attenuation;
            var.flags = category;
            if (sound.flags & 1) var.flags |= 4;
            const float* dist = sound.distance;
            if (sound.hasDistance && dist[0] >= 0 && dist[1] > dist[0] && dist[1] <= 100000) {
                var.dist0 = int(dist[0]);
                var.dist1 = int(dist[1]);
                if (dist[3] >= 0 && dist[3] < 1000) var.value = int(dist[3]*4096);
            }
            for (const auto& play : sound.plays) {
                mma::Sample sample;
                sample.member = play.wave;
                // CAIOrator::Update 0x100c9730 passes the selected SDBK
                // sound index to both head animation and subtitle lookup.
                sample.soundIndex = sound.index;
                sample.track = play.track;
                sample.loops = uint8_t(std::min(play.repeats,255u));
                sample.flags = play.repeats ? mma::kLoop : 0;
                sample.length = waves[play.wave-First].seconds;
                var.samples.push_back(sample);
            }
            cue.variants.push_back(std::move(var));
        }
        // The catalogue keeps all recordings. The PC hash lookup
        // (0x102e3940) uses the first matching row's selector only.
        auto [it,inserted] = programs.try_emplace(row.crc,std::move(row.program));
        if (!inserted) for (auto& alternate : row.program.sounds)
            it->second.sounds.push_back(std::move(alternate));
    }
    return true;
}

bool Audio::load(const Pak& pak, const std::filesystem::path& source) {
    *this = {};
    xbox = pak.xbox();
    std::filesystem::path from;
    if (iso::ImageFile file; !source.empty() && file.open(source) && file.size() >= pak.file().size()) from = source;
    for (const auto& fs : pak.fileSystems()) for (const auto& file : fs) {
        auto b = file.data;
        const uint64_t at = from.empty() ? 0 : uint64_t(b.data() - pak.file().data());
        if (b.size() >= 4 && word(b,0) == 0x444e4257 && !bank(b,from,b.size(),at)) return false;
    }
    if (!from.empty()) cache = std::make_shared<BankCache>(waves, pak.file());
    if (!loadFolder()) return false;
    for (unsigned i = 0; i < pak.count(Pak::SoundBank); ++i) {
        auto rec = pak.record(Pak::SoundBank,i);
        if (rec.size() < 20 || word(rec,4) > 65535) return false;
        auto hashes = pak.resolve(word(rec,12),4*word(rec,4));
        if (hashes.empty() || !soundBank(pak.resolve(word(rec,16),word(rec,8)),hashes)) return false;
    }
    return true;
}

void Audio::release() {
    const bool wasXbox = xbox;
    *this = {};
    xbox = wasXbox;
}

bool Audio::loadShared() {
    release();  // (xbox stays the last level's: the shell's on every install that has the shared banks)
    return loadFolder();
}

bool Audio::loadFolder() {
    const auto folder = filePath("Audio");
    if (folder.empty()) return false;
    for (const auto& name : assets::List(folder)) {
        const auto path = folder / name;
        std::error_code ec;
        if (path.extension() != ".xwb" || std::filesystem::is_symlink(path, ec)) continue;
        iso::ImageFile file;
        if (!file.open(path) || file.size() < 80 || file.size() > 0xffffffffu) return false;
        std::vector<uint8_t> dir(80);
        if (!file.read(0,dir.data(),dir.size()) || word(dir,44) > 65536) return false;
        dir.resize(80+24*word(dir,44));
        if (!file.read(0,dir.data(),dir.size()) || !bank(dir,path,file.size())) return false;
    }
    return soundBank(readFile("Audio/mapZoom.xsb"),{});
}

const mma::Cue* Audio::find(uint32_t crc) const {
    auto it = cues.find(crc);
    return it == cues.end() ? nullptr : &it->second;
}
xact::Cue* Audio::program(uint32_t crc) {
    auto it = programs.find(crc);
    return it == programs.end() ? nullptr : &it->second;
}
Audio& levelAudio() {
    static Audio data;
    return data;
}
}  // namespace fsw::pc
