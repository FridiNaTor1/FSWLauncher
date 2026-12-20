#include "import/pc/audio.h"
#include "assets/overrides.h"
#include "assets/vfs.h"
#include "import/pc/files.h"
#include "interface/crc.h"
#include "platform/iso9660.h"
#include "platform/sha256.h"
#include <algorithm>
#include <cstring>
#include <list>
#include <mutex>

namespace fsw::pc {
namespace {
uint16_t half(Bytes b, size_t i) { return b[i] | (b[i+1] << 8); }
uint32_t word(Bytes b, size_t i) { return half(b,i) | uint32_t(half(b,i+2)) << 16; }
bool fits(Bytes b, size_t i, size_t n) { return i <= b.size() && n <= b.size() - i; }
std::string name(Bytes b, size_t i, size_t n) {
    if (!fits(b, i, n)) return {};
    auto p = reinterpret_cast<const char*>(b.data()+i);
    return {p, std::find(p, p+n, '\0')};
}

int channels(uint32_t f) { return (f >> 2) & 7; }
int rate(uint32_t f) { return (f >> 5) & 0x3ffffff; }
size_t frames(size_t n, uint32_t f) {
    const int c = channels(f);
    if ((c != 1 && c != 2) || !rate(f) || rate(f) > 65535) return 0;
    if ((f & 3) == 1 && !(n % (36*c))) return n / (36*c) * 64;
    if (!(f & 3) && (f >> 31) && !(n % (2*c))) return n / (2*c);
    return 0;
}

// Xbox IMA blocks have one header per channel followed by alternating
// four-byte groups. The predictor is frame zero, the last nibble is padding.
int nibble(int code, int& index, int predictor) {
    static constexpr int step[] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,
        80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,
        876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,
        5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,
        27086,29794,32767};
    static constexpr int change[] = {-1,-1,-1,-1,2,4,6,8};
    const int s = step[index];
    int diff = s >> 3;
    if (code & 1) diff += s >> 2;
    if (code & 2) diff += s >> 1;
    if (code & 4) diff += s;
    index = std::clamp(index + change[code & 7], 0, 88);
    return std::clamp(predictor + (code & 8 ? -diff : diff), -32768, 32767);
}
}  // namespace

bool decodeWave(Bytes b, uint32_t f, audio::SoundData& out) {
    const size_t n = frames(b.size(), f);
    if (!n) return false;
    out = {};
    out.rate = rate(f);
    const int count = channels(f);
    out.channels.resize(count);
    for (int ch = 0; ch < count; ++ch) {
        auto& pcm = out.channels[ch].pcm;
        pcm.reserve(n);
        if (!(f & 3)) {
            for (size_t i = 0; i < n; ++i) pcm.push_back(int16_t(half(b, 2*(i*count+ch))));
            continue;
        }
        for (size_t i = 0; i < b.size(); i += 36*count) {
            int pred = int16_t(half(b, i+4*ch));
            int index = b[i+4*ch+2];
            if (index > 88) return false;
            pcm.push_back(int16_t(pred));
            for (int k = 0; k < 63; ++k) {
                const int byte = b[i + 4*((1+k/8)*count+ch) + k%8/2];
                pred = nibble((byte >> (4*(k%2))) & 15, index, pred);
                pcm.push_back(int16_t(pred));
            }
        }
    }
    return true;
}

bool Audio::bank(Bytes b, const std::filesystem::path& path, uint64_t length, uint64_t at) {
    if (b.size() < 80 || word(b,0) != 0x444e4257 || word(b,4) != 3 || word(b,8) != 40) return false;
    const auto count = word(b,44), base = word(b,32), dir = word(b,16);
    if (!count || count > 65536 || !fits(b,dir,24*count) || uint64_t(base)+word(b,36) > length) return false;
    auto& ids = banks[name(b,48,16)];
    for (unsigned j = 0; j < count; ++j) {
        const size_t i = dir + 24*j;
        const auto f = word(b,i+4), off = word(b,i+8), size = word(b,i+12);
        if (uint64_t(off)+size > word(b,36) || !frames(size,f)) return false;
        Wave wave{path, {}, uint32_t(at+base+off), size, f, float(frames(size,f))/rate(f)};
        if (word(b,i+20) && uint64_t(word(b,i+16))+word(b,i+20) == size)
            wave.loopStart = frames(word(b,i+16),f);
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

// The prepared level leaves its wave banks on the memory card. An
// ImageFile reads a 64 KiB block even for a small effect. Retain
// recently used encoded bytes within a fixed budget. This directory
// ends at the last in-pak wave, before loadFolder adds music.
struct Audio::BankCache {
    struct Entry {
        std::list<size_t>::iterator position;
        std::vector<uint8_t> bytes;
    };
    std::mutex mutex;
    size_t remaining = 1024 * 1024;
    std::vector<Entry> entries;
    std::list<size_t> recent;
    explicit BankCache(size_t count) : entries(count) {}
};

bool Audio::encoded(size_t index, std::vector<uint8_t>& bytes, uint32_t& format) const {
    if (index >= waves.size()) return false;
    const auto& wave = waves[index];
    format = wave.format;
    if (wave.path.empty()) {
        bytes = wave.data;
        return true;
    }
    auto read = [&] {
        iso::ImageFile file;
        bytes.resize(wave.size);
        return file.open(wave.path) && file.read(wave.offset, bytes.data(), wave.size, false);
    };
    if (!cache || index >= cache->entries.size() || wave.size >= kStreamBytes) return read();
    std::lock_guard lock(cache->mutex);
    auto& entry = cache->entries[index];
    auto& recent = cache->recent;
    if (!entry.bytes.empty()) {
        recent.splice(recent.begin(), recent, entry.position);
        bytes = entry.bytes;
        return true;
    }
    if (!read()) return false;
    while (cache->remaining < wave.size && !recent.empty()) {
        auto& victim = cache->entries[recent.back()];
        cache->remaining += victim.bytes.size();
        std::vector<uint8_t>().swap(victim.bytes);
        recent.pop_back();
    }
    if (wave.size <= cache->remaining) {
        recent.push_front(index);
        entry.position = recent.begin();
        entry.bytes = bytes;
        cache->remaining -= wave.size;
    }
    return true;
}

std::shared_ptr<const audio::SoundData> Audio::wave(uint32_t id, unsigned repeats) const {
    if (id-First >= waves.size()) return {};
    const auto& wave = waves[id-First];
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
    for (auto& ch : result->channels) {
        if (xbox && repeats) {
            ch.loop = ch.pcm;
            ch.endRepeats = true;
        } else {
            ch.repeats = repeats;
            ch.loopStart = loopStart;
        }
    }
    return result;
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
    if (b.size() < 56 || word(b,0) != 0x4b424453 || half(b,4) != 11) return false;
    const auto count = half(b,30), sounds = half(b,28), refs = half(b,34);
    if (!fits(b,56,20*(count+sounds)) || !fits(b,word(b,8),16*refs) ||
        (!hashes.empty() && hashes.size() != size_t(count)*4)) return false;
    const auto prefix = name(b,40,16);
    soundBanks.insert(CalcLowerCRC(prefix.c_str()));
    const unsigned category = prefix == "Speech" ? 0x20 : prefix == "Music" ? 0x10 :
                              prefix == "Menu" || prefix == "mapZoom" ? 0x40 : 8;
    std::vector<const std::vector<uint32_t>*> groups;
    for (unsigned j = 0; j < refs; ++j) {
        auto it = banks.find(name(b,word(b,8)+16*j,16));
        groups.push_back(it == banks.end() ? nullptr : &it->second);
    }
    // Cue, compact sound and play-event lists share the selector at 0x102f9f00.
    std::unordered_map<size_t, std::shared_ptr<xact::Choices>> lists;
    auto choices = [&](size_t off, xact::Choices& out, auto resolve) {
        if (!fits(b,off,4)) return false;
        const unsigned header = word(b,off), n = header & 0x1fff;
        if (!fits(b,off+4,8*n)) return false;
        out.mode = (header >> 13) & 15;
        out.previous = (header >> 17) & 0x1fff;
        out.pinned = header & 0x40000000;
        for (unsigned i = 0; i < n; ++i) {
            const size_t p = off+4+i*8;
            const auto index = resolve(word(b,p));
            out.entries.push_back({index,half(b,p+4),half(b,p+6)});
        }
        return true;
    };
    auto waveIndex = [&](uint32_t ref) -> unsigned {
        unsigned group = ref >> 16, wave = ref & 65535;
        if (group >= groups.size() || !groups[group] || wave >= groups[group]->size()) return 0;
        return First + (*groups[group])[wave];
    };
    auto waveList = [&](uint32_t ref, bool variation) {
        if (variation && lists.count(ref)) return lists.at(ref);
        auto list = std::make_shared<xact::Choices>();
        if (variation) {
            if (choices(ref,*list,waveIndex)) lists.emplace(ref,list);
        } else list->entries.push_back({waveIndex(ref),0,9999});
        return list;
    };
    for (unsigned i = 0; i < count; ++i) {
        const size_t pos = 56+20*i;
        auto key = word(b,pos+4);
        if (key >= b.size()) return false;
        const auto full = prefix+"::"+name(b,key,std::min<size_t>(256,b.size()-key));
        const auto crc = hashes.empty() ? CalcLowerCRC(full.c_str()) : word(hashes,4*i);
        auto& cue = cues[crc];
        cue.crc = crc;
        xact::Cue compiled;
        auto sound = [&](unsigned j) -> unsigned {
            if (j >= sounds) return ~0u;
            const size_t s = 56+20*(count+j);
            mma::Variant var;
            var.atten = int16_t(half(b,s+4));
            var.flags = category;
            if (b[s+11] & 1) {
                var.flags |= 4;
                const size_t desc = size_t(word(b,16))+40*half(b,s+12);
                if (fits(b,desc,24)) {
                    float dist[4];
                    std::memcpy(dist,b.data()+desc+8,sizeof dist);
                    if (dist[0] >= 0 && dist[1] > dist[0] && dist[1] <= 100000) {
                        var.dist0 = int(dist[0]);
                        var.dist1 = int(dist[1]);
                        if (dist[3] >= 0 && dist[3] < 1000) var.value = int(dist[3]*4096);
                    }
                }
            }
            xact::Sound program;
            program.volume = std::max(-6400, -16 * int(half(b,s+4) & 511));
            program.boost = b[s+11] & 2;
            program.pitch = int16_t(half(b,s+6));
            auto play = [&](xact::Event& event, uint32_t ref, bool variation, unsigned track) {
                event.waves = waveList(ref,variation);
                for (auto entry : event.waves->entries) {
                    if (!entry.index) continue;
                    mma::Sample sample;
                    sample.member = entry.index;
                    // CAIOrator::Update 0x100c9730 passes the selected SDBK
                    // sound index to both head animation and subtitle lookup.
                    sample.soundIndex = uint16_t(j);
                    sample.track = uint8_t(track);
                    sample.loops = uint8_t(std::min(event.repeats,255u));
                    sample.flags = event.repeats ? mma::kLoop : 0;
                    sample.length = waves[entry.index-First].seconds;
                    var.samples.push_back(sample);
                }
            };
            const size_t start = word(b,s);
            // SDBK v11, 0x102e5900: compact variations use the same
            // selector and wave references on Xbox and PC. Only full
            // track events have the Xbox-specific packed opcode below.
            const auto flags = b[s+11];
            if (flags & (8 | 16)) {
                program.tracks.resize(1);
                play(program.tracks.front().emplace_back(),uint32_t(start),!(flags & 8),0);
            } else if (fits(b,start,4*b[s+8])) {
                unsigned track = 0;
                for (unsigned k = 0; k < b[s+8] && track < 32; ++k) {
                    auto& events = program.tracks.emplace_back();
                    const auto descriptor = word(b,start+4*k);
                    size_t p = descriptor >> 8;
                    const size_t before = var.samples.size();
                    for (unsigned e = 0; e < (descriptor & 255) && fits(b,p,8); ++e) {
                        const auto len = b[p+4], options = b[p+5];
                        if (!fits(b,p+8,len)) break;
                        auto range = [&](size_t off) -> xact::Range {
                            return {int16_t(half(b,p+off)),int16_t(half(b,p+off+2))};
                        };
                        xact::Event ev;
                        ev.time = word(b,p) >> 8;
                        const int type = xbox ? b[p] & 31 : b[p];
                        if (type <= 1 && len >= 4) {
                            ev.repeats = half(b,p+6);
                            if (type == 1 && len >= 12) {
                                ev.kind = xact::Event::PlayVariation;
                                ev.pitch = range(12);
                                ev.volume = range(16);
                            }
                            play(ev,word(b,p+8),options & 4,track);
                        } else if (type == 3) ev.kind = xact::Event::Stop;
                        else if ((type == 4 || type == 5) && len >= 8) {
                            ev.kind = type == 4 ? xact::Event::Pitch : xact::Event::Volume;
                            (type == 4 ? ev.pitch : ev.volume) = range(8);
                            ev.relative = options & 16;
                            ev.ramp = options & 32;
                            ev.duration = word(b,p+12) >> 8;
                        } else if (type == 12) {
                            ev.kind = xact::Event::Loop;
                            ev.repeats = half(b,p+6);
                        } else if (type == 16 && len >= 32) {
                            ev.kind = xact::Event::Sends;
                            for (size_t q = p+8; q < p+40; q += 4)
                                if (half(b,q) < 6) ev.sends[half(b,q)] = int16_t(half(b,q+2));
                        } else {
                            // Unhandled opcodes still advance the event clock
                            // and can mark the timed end of a loop.
                            ev.kind = xact::Event::Marker;
                        }
                        events.push_back(std::move(ev));
                        p += 8+len;
                    }
                    if (var.samples.size() != before) ++track;
                }
            }
            if (var.samples.empty()) return ~0u;
            const auto index = unsigned(cue.variants.size());
            cue.variants.push_back(std::move(var));
            compiled.sounds.push_back(std::move(program));
            return index;
        };
        const auto index = half(b,pos+2);
        if (index == 65535) {
            const auto transition = word(b,pos+16);
            if ((transition & 0x7ffffff) != 0x7ffffff) compiled.variable = transition >> 27;
            choices(word(b,pos+8),compiled.choices,sound);
        } else compiled.choices.entries.push_back({sound(index),0,9999});
        if (cue.variants.empty()) cues.erase(crc);
        else {
            // The catalogue keeps all recordings. The PC hash lookup
            // (0x102e3940) uses the first matching row's selector only.
            auto [it,inserted] = programs.try_emplace(crc,std::move(compiled));
            if (!inserted) for (auto& alternate : compiled.sounds)
                it->second.sounds.push_back(std::move(alternate));
        }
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
    if (!from.empty()) cache = std::make_shared<BankCache>(waves.size());
    if (!loadFolder()) return false;
    for (unsigned i = 0; i < pak.count(Pak::SoundBank); ++i) {
        auto rec = pak.record(Pak::SoundBank,i);
        if (rec.size() < 20 || word(rec,4) > 65535) return false;
        auto hashes = pak.resolve(word(rec,12),4*word(rec,4));
        if (hashes.empty() || !soundBank(pak.resolve(word(rec,16),word(rec,8)),hashes)) return false;
    }
    return true;
}

bool Audio::loadShared() {
    const bool wasXbox = xbox;  // (the last level's: the shell's on every install that has the shared banks)
    *this = {};
    xbox = wasXbox;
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
