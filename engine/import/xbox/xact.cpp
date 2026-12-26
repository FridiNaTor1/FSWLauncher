#include "import/xbox/xact.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <unordered_map>

#include "interface/crc.h"

namespace fsw::import::xbox {
namespace {
std::string Name(Bytes b, size_t at, size_t size) {
    if (!Fits(b, at, size)) return {};
    const auto* p = reinterpret_cast<const char*>(b.data() + at);
    return {p, std::find(p, p + size, '\0')};
}

// Xbox IMA blocks have one header per channel followed by alternating four-byte groups. The predictor is frame zero,
// the last nibble is padding.
int Nibble(int code, int& index, int predictor) {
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

size_t WaveFrames(size_t size, uint32_t format) {
    const size_t channels = size_t(WaveChannels(format));
    if ((channels != 1 && channels != 2) || !WaveRate(format) || WaveRate(format) > 65535) return 0;
    if ((format & 3) == 1 && !(size % (36 * channels))) return size / (36 * channels) * 64;
    if (!(format & 3) && (format >> 31) && !(size % (2 * channels))) return size / (2 * channels);
    return 0;
}

bool DecodeWave(Bytes b, uint32_t format, audio::SoundData& out) {
    const size_t n = WaveFrames(b.size(), format);
    if (!n) return false;
    out = {};
    out.rate = WaveRate(format);
    const int count = WaveChannels(format);
    out.channels.resize(size_t(count));
    // The PC gun effects are already mono 16-bit samples. Wave offsets need not be aligned, so copy the bytes.
    if (!(format & 3) && count == 1 && std::endian::native == std::endian::little) {
        auto& pcm = out.channels[0].pcm;
        pcm.resize(n);
        std::memcpy(pcm.data(), b.data(), b.size());
        return true;
    }
    for (int ch = 0; ch < count; ++ch) {
        auto& pcm = out.channels[size_t(ch)].pcm;
        pcm.reserve(n);
        if (!(format & 3)) {
            for (size_t i = 0; i < n; ++i) pcm.push_back(I16(b, 2 * (i * size_t(count) + size_t(ch))));
            continue;
        }
        for (size_t i = 0; i < b.size(); i += 36 * size_t(count)) {
            int predictor = I16(b, i + 4 * size_t(ch));
            int index = b[i + 4 * size_t(ch) + 2];
            if (index > 88) return false;
            pcm.push_back(int16_t(predictor));
            for (int k = 0; k < 63; ++k) {
                const int byte = b[i + size_t(4 * ((1 + k / 8) * count + ch) + k % 8 / 2)];
                predictor = Nibble((byte >> (4 * (k % 2))) & 15, index, predictor);
                pcm.push_back(int16_t(predictor));
            }
        }
    }
    return true;
}

namespace {
constexpr uint32_t kCompact = 0x20000;
struct Directory { uint32_t at, count, stride; };
bool FindDirectory(Bytes b, Directory& d) {
    if (b.size() < kWaveBankHeader || U32(b, 0) != kWaveBank || U32(b, 4) != 3 || U32(b, 8) != 40) return false;
    d = {U32(b, 16), U32(b, 44), U32(b, 40) & kCompact ? 4u : 24u};
    return d.count <= 65536;
}
}  // namespace

size_t WaveBankDirectorySize(Bytes header) {
    Directory d;
    if (!FindDirectory(header, d)) return 0;
    return std::max<size_t>(kWaveBankHeader, size_t(d.at) + size_t(d.stride) * d.count);
}

bool ReadWaveBank(Bytes b, uint64_t length, WaveBank& out) {
    out = {};
    Directory d;
    if (!FindDirectory(b, d) || !Fits(b, d.at, uint64_t(d.stride) * d.count)) return false;
    out.name = Name(b, 48, 16);
    out.flags = U32(b, 40);
    out.dataOffset = U32(b, 32);
    out.dataSize = U32(b, 36);
    if (uint64_t(out.dataOffset) + out.dataSize > length) return false;
    out.entries.resize(d.count);
    const uint32_t alignment = U32(b, 72), format = U32(b, 76);
    for (uint32_t i = 0; i < d.count; ++i) {
        WaveBank::Entry& e = out.entries[i];
        const size_t at = d.at + size_t(d.stride) * i;
        if (d.stride == 4) {
            const uint32_t word = U32(b, at);
            const uint64_t start = uint64_t(word & 0x1fffff) * alignment;
            const uint64_t next = i + 1 < d.count ? uint64_t(U32(b, at + 4) & 0x1fffff) * alignment : out.dataSize;
            if (next > out.dataSize || start + (word >> 21) > next) return false;
            e.format = format;
            e.offset = uint32_t(start);
            e.size = uint32_t(next - start - (word >> 21));
        } else {
            e = {U32(b, at), U32(b, at + 4), U32(b, at + 8), U32(b, at + 12), U32(b, at + 16), U32(b, at + 20)};
            if (uint64_t(e.offset) + e.size > out.dataSize) return false;
        }
        if (!WaveFrames(e.size, e.format)) return false;
    }
    return true;
}

bool ReadSoundBankNames(Bytes b, SoundBank& out) {
    out = {};
    if (b.size() < 56 || U32(b, 0) != kSoundBank || U16(b, 4) != 11) return false;
    const unsigned banks = U16(b, 34);
    if (!Fits(b, U32(b, 8), 16 * banks)) return false;
    out.name = Name(b, 40, 16);
    for (unsigned i = 0; i < banks; ++i) out.waveBanks.push_back(Name(b, U32(b, 8) + 16 * i, 16));
    return true;
}

// Header: magic, u16 version, u16 checksum, offsets of the wave bank names, crossfades, 3D parameters and parameter
// curves, u16 flags, hash entries, sounds, cues, curves, wave banks, u32 transitions, name[16]. Then the cues (20 bytes:
// u16 flags, u16 sound or 0xffff for a variation list, name, variations, crossfade, hash, transition) and the sounds
// (20 bytes: tracks or the wave itself, u16 volume, u16 pitch, u8 tracks, layer, category, flags, u16 3D parameters, ...).
bool ReadSoundBank(Bytes b, const SoundBankOptions& options, SoundBank& out) {
    if (!ReadSoundBankNames(b, out)) return false;
    const unsigned sounds = U16(b, 28), count = U16(b, 30), curves = U16(b, 32);
    if (!Fits(b, 56, 20 * size_t(count + sounds)) ||
        (!options.cueCrcs.empty() && options.cueCrcs.size() != size_t(count) * 4)) return false;
    // Cue, compact sound and play-event lists share the selector at 0x102f9f00 (FSW PC).
    std::unordered_map<size_t, std::shared_ptr<xact::Choices>> lists;
    auto choices = [&](size_t at, xact::Choices& list, auto resolve) {
        if (!Fits(b, at, 4)) return false;
        const uint32_t header = U32(b, at), n = header & 0x1fff;
        if (!Fits(b, at + 4, 8 * n)) return false;
        list.mode = (header >> 13) & 15;
        list.previous = (header >> 17) & 0x1fff;
        list.pinned = header & 0x40000000;
        for (uint32_t i = 0; i < n; ++i) {
            const size_t p = at + 4 + i * 8;
            const unsigned index = resolve(U32(b, p));
            list.entries.push_back({index, U16(b, p + 4), U16(b, p + 6)});
        }
        return true;
    };
    auto wave = [&](uint32_t ref) -> unsigned {
        return ref >> 16 < out.waveBanks.size() && options.wave ? options.wave(ref >> 16, ref & 0xffff) : 0;
    };
    auto waveList = [&](uint32_t ref, bool variation) {
        if (variation && lists.count(ref)) return lists.at(ref);
        auto list = std::make_shared<xact::Choices>();
        if (variation) {
            if (choices(ref, *list, wave)) lists.emplace(ref, list);
        } else list->entries.push_back({wave(ref), 0, 9999});
        return list;
    };
    for (unsigned i = 0; i < count; ++i) {
        const size_t row = 56 + 20 * size_t(i);
        SoundBank::Cue cue;
        cue.flags = U16(b, row);
        if (options.cueCrcs.empty()) {
            const uint32_t key = U32(b, row + 4);
            if (key >= b.size()) return false;
            cue.crc = CalcLowerCRC((out.name + "::" + Name(b, key, std::min<size_t>(256, b.size() - key))).c_str());
        } else cue.crc = U32(options.cueCrcs, 4 * size_t(i));

        auto sound = [&](unsigned j) -> unsigned {
            if (j >= sounds) return ~0u;
            const size_t s = 56 + 20 * size_t(count + j);
            SoundBank::Sound info;
            info.index = uint16_t(j);
            info.attenuation = I16(b, s + 4);
            info.layer = b[s + 9];
            info.category = b[s + 10];
            info.flags = b[s + 11];
            info.priority = b[s + 14];
            if (info.flags & 1) {
                const size_t distance = size_t(U32(b, 16)) + 40 * size_t(U16(b, s + 12));
                if ((info.hasDistance = Fits(b, distance, 24)))
                    for (size_t k = 0; k < 4; ++k) info.distance[k] = F32(b, distance + 8 + 4 * k);
            }
            xact::Sound program;
            program.volume = std::max(-6400, -16 * int(U16(b, s + 4) & 511));
            program.boost = info.flags & 2;
            program.pitch = I16(b, s + 6);
            auto play = [&](xact::Event& event, uint32_t ref, bool variation, unsigned track) {
                event.waves = waveList(ref, variation);
                for (const auto& entry : event.waves->entries)
                    if (entry.index) info.plays.push_back({entry.index, uint8_t(track), event.repeats});
            };
            const size_t start = U32(b, s);
            // SDBK v11, 0x102e5900 (FSW PC): compact variations use the same selector and wave references on Xbox and
            // PC. Only full track events have the Xbox-specific packed type below.
            if (info.flags & (8 | 16)) {
                program.tracks.resize(1);
                play(program.tracks.front().emplace_back(), uint32_t(start), !(info.flags & 8), 0);
            } else if (Fits(b, start, 4 * size_t(b[s + 8]))) {
                unsigned track = 0;
                for (unsigned k = 0; k < b[s + 8] && track < 32; ++k) {
                    auto& events = program.tracks.emplace_back();
                    const uint32_t descriptor = U32(b, start + 4 * size_t(k));
                    size_t p = descriptor >> 8;
                    const size_t before = info.plays.size();
                    for (unsigned e = 0; e < (descriptor & 255) && Fits(b, p, 8); ++e) {
                        const unsigned length = b[p + 4], flags = b[p + 5];
                        if (!Fits(b, p + 8, length)) break;
                        auto range = [&](size_t off) -> xact::Range { return {I16(b, p + off), I16(b, p + off + 2)}; };
                        xact::Event event;
                        event.time = U32(b, p) >> 8;
                        const int type = options.packedTypes ? b[p] & 31 : b[p];
                        if (type <= 1 && length >= 4) {
                            event.repeats = U16(b, p + 6);
                            if (type == 1 && length >= 12) {
                                event.kind = xact::Event::PlayVariation;
                                event.pitch = range(12);
                                event.volume = range(16);
                            }
                            play(event, U32(b, p + 8), flags & 4, track);
                        } else if (type == 3) event.kind = xact::Event::Stop;
                        else if ((type == 4 || type == 5) && length >= 8) {
                            event.kind = type == 4 ? xact::Event::Pitch : xact::Event::Volume;
                            (type == 4 ? event.pitch : event.volume) = range(8);
                            event.relative = flags & 16;
                            event.ramp = flags & 32;
                            event.duration = U32(b, p + 12) >> 8;
                        } else if (type == 12) {
                            event.kind = xact::Event::Loop;
                            event.repeats = U16(b, p + 6);
                        } else if (type == 16 && length >= 32) {
                            event.kind = xact::Event::Sends;
                            for (size_t q = p + 8; q < p + 40; q += 4)
                                if (U16(b, q) < 6) event.sends[U16(b, q)] = I16(b, q + 2);
                        } else {
                            // Unhandled types still advance the event clock and can mark the timed end of a loop.
                            event.kind = xact::Event::Marker;
                            ++out.markers[type];
                        }
                        events.push_back(std::move(event));
                        p += 8 + length;
                    }
                    if (info.plays.size() != before) ++track;
                }
            }
            if (info.plays.empty()) return ~0u;
            cue.sounds.push_back(std::move(info));
            cue.program.sounds.push_back(std::move(program));
            return unsigned(cue.sounds.size() - 1);
        };
        const unsigned index = U16(b, row + 2);
        if (index == 0xffff) {
            const uint32_t transition = U32(b, row + 16);
            if ((transition & 0x7ffffff) != 0x7ffffff) cue.program.variable = int(transition >> 27);
            choices(U32(b, row + 8), cue.program.choices, sound);
        } else cue.program.choices.entries.push_back({sound(index), 0, 9999});
        out.cues.push_back(std::move(cue));
    }
    const size_t curve = U32(b, 20);
    if (curves && !Fits(b, curve, 24 * size_t(curves))) return false;
    for (size_t i = 0; i < curves; ++i) {
        const size_t at = curve + 24 * i;
        SoundBank::Rpc rpc{Name(b, at + 8, 16), U16(b, at), b[at + 2], {}};
        const size_t table = U32(b, at + 4);
        if (!Fits(b, table, 24 * size_t(b[at + 3]))) return false;
        for (size_t k = 0; k < b[at + 3]; ++k) {
            const size_t m = table + 24 * k;
            SoundBank::Rpc::Mapping map{U16(b, m), U16(b, m + 2), {}, {b[m + 20], b[m + 21], b[m + 22]}};
            for (size_t c = 0; c < 4; ++c) map.curve[c] = {U16(b, m + 4 + 4 * c), I16(b, m + 6 + 4 * c)};
            rpc.mappings.push_back(map);
        }
        out.rpcs.push_back(std::move(rpc));
    }
    return true;
}
}  // namespace fsw::import::xbox
