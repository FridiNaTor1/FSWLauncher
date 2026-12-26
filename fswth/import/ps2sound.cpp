#include "import/ps2sound.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "import/ps2/mma.h"
#include "interface/crc.h"
#include "media/vag.h"

namespace fswth::import {
namespace {
bool Fail(std::string* error, const char* what) {
    if (error) *error = what;
    return false;
}
// Flags of a cue in the list
enum : uint32_t { FOLLOWS = 1, PLACED = 4, MUSIC = 0x10, SPEECH = 0x20, MENU = 0x40, SHOTS = 0x100, VEHICLES = 0x200, PLACES = 0x2000 };

// Sounds whose tracks start one after the other: seconds, from the tables of the console's player (0x374f78)
struct Late { uint32_t cue; float after[6]; };
constexpr Late LATE[] = {{0x68fcae5e, {0, 0.4f, 2, 2.1f, 2.2f, 0}}, {0xc018736d, {0, 1, 1.7f, 0}}, {0xfcbf5768, {0, 0.4f, 0.5f}}};

// STAND-IN: sounds with FOLLOWS change with a number the game gives them. The console's program has nothing for it: the
// function that takes the number is empty (0x101dc0), the first track plays, always as loud (0x374a90), and a sound of a
// place is there or not. The others fade their tracks with it, so there are curves of our own here.
// 1/100 dB, and 1/4096 octave for the pitch, over 0 .. 1.
struct Point { float x; int y; };
struct Curve { int track; bool pitch; Point points[4]; };  // track -1: every one, -2: every one but the first
constexpr Curve AWAY[] = {{-1, false, {{0, 0}, {0.5f, -1200}, {0.85f, -3300}, {1, -6400}}}};  // as loud as (1 - x) squared
constexpr Curve WIND[] = {{-1, false, {{0, -6400}, {0.2f, -2800}, {0.5f, -1200}, {1, 0}}}};  // pressure: speed squared
constexpr Curve FORCE[] = {{-1, false, {{0, -1200}, {0.25f, -600}, {0.5f, -300}, {1, 0}}}};
// An engine turns faster, and what is heard of it standing still goes away
constexpr Curve SPEED[] = {{0, false, {{0, -600}, {0.1f, 0}, {0.5f, 0}, {1, 0}}},
                           {0, true, {{0, -600}, {0.3f, 0}, {0.7f, 300}, {1, 600}}},
                           {-2, false, {{0, 0}, {0.1f, -300}, {0.3f, -2000}, {0.4f, -6400}}}};

// The action music plays only while there is action. The console's program does that itself (it has one player for both: the
// ambient music below an intensity of 200 of 10000, 0x372748, and what plays goes in volume by a half a second at the
// change, 0x373844); the others' cue has the range in it. Here it is as on the others: the ambient music ends at 2500
// (CInteractiveMusic::Update).
constexpr uint16_t ACTION = 2500, FADE_MS = 1800;
bool IsActionMusic(uint32_t cue) {
    for (const char* level : {"AC", "BDE", "BDS", "BH", "BR", "HB", "MOE", "MOS", "OT", "PA", "PR", "SR"})
        if (cue == CalcLowerCRC(("Music::mu_" + std::string(level) + "_act").c_str())) return true;
    return false;
}

struct Writer {
    std::vector<uint8_t> out;
    size_t at() const { return out.size(); }
    template <class T>
    void set(size_t where, T value) { std::memcpy(out.data() + where, &value, sizeof value); }
    template <class T>
    void put(T value) { out.resize(out.size() + sizeof value), set(out.size() - sizeof value, value); }
    void name(const char* text) {
        char fixed[16] = {};
        for (size_t i = 0; i < 15 && text[i]; ++i) fixed[i] = text[i];
        out.insert(out.end(), fixed, fixed + 16);
    }
    // Entries with weights over 0 .. 10000
    template <class T, class Id, class Weight>
    uint32_t choices(const std::vector<T>& of, Id&& id, Weight&& weight) {
        const uint32_t where = uint32_t(at());
        uint64_t all = 0, sum = 0;
        for (const T& t : of) all += weight(t);
        // With equal weights never the same twice, as the makers had it on the Xbox
        const bool equal = std::all_of(of.begin(), of.end(), [&](const T& t) { return weight(t) == weight(of[0]); });
        put(uint32_t(of.size()) | (equal ? 0u : 4u) << 13 | 0x1fffu << 17);
        uint32_t low = 0;
        for (size_t i = 0; i < of.size(); ++i) {
            sum += weight(of[i]);
            const uint32_t high = i + 1 == of.size() ? 10000 : std::max(low, uint32_t(all ? sum * 10000 / all : (i + 1) * 10000 / of.size()));
            put(id(of[i])), put(uint16_t(low)), put(uint16_t(high));
            low = std::min(high + 1, 10000u);
        }
        return where;
    }
};

// Sound and cue records as fswth/sound/CSoundBank.h has them
std::vector<uint8_t> Bank(const char* name, const std::vector<mma::Cue>& cues, const std::map<uint32_t, uint32_t>& waves) {
    constexpr uint16_t NONE = 0xffff;
    size_t sounds = 0;
    for (const mma::Cue& c : cues) sounds += c.variants.size();
    Writer w;
    w.out.resize(56 + 20 * (cues.size() + sounds));
    std::memcpy(w.out.data(), "SDBK", 4);
    w.set(4, uint16_t(11));
    w.set(28, uint16_t(sounds)), w.set(30, uint16_t(cues.size())), w.set(34, uint16_t(2));
    std::memcpy(w.out.data() + 40, name, std::min<size_t>(std::strlen(name), 15));
    w.set(8, uint32_t(w.at()));
    w.name(Ps2Sounds::MEMORY), w.name(Ps2Sounds::STREAM);
    // instead of the first cue's name: the checksums of all
    const uint32_t names = uint32_t(w.at());
    for (char c : {'C', 'R', 'C', '\0'}) w.put(c);
    for (const mma::Cue& c : cues) w.put(c.crc);

    using Place = std::pair<std::pair<float, float>, float>;  // near, far, roll-off
    std::map<Place, uint16_t> places;
    struct Follows { uint16_t sound; const char* what; std::vector<std::pair<uint16_t, const Curve*>> curves; };
    std::vector<Follows> follows;
    uint16_t sound = 0;
    uint32_t transitions = 0;
    if (std::ranges::any_of(cues, [](const mma::Cue& c) { return IsActionMusic(c.crc); })) {
        // From silence to the music at once, from it to silence with a fade
        transitions = uint32_t(w.at());
        w.put(uint32_t(2));
        for (const uint16_t to : {uint16_t(0), NONE})
            w.put(uint16_t(to ? 0x10 : 0)), w.put(to), w.put(FADE_MS), w.put(uint16_t(0)), w.put(uint64_t(0)), w.put(uint64_t(0));
    }
    for (size_t i = 0; i < cues.size(); ++i) {
        const size_t cue = 56 + 20 * i;
        const auto& variants = cues[i].variants;
        w.set(cue + 2, variants.size() == 1 ? sound : NONE);
        w.set(cue + 4, names);
        w.set(cue + 8, variants.size() == 1 ? ~0u : w.choices(variants, [&](const mma::Variant& v) { return uint32_t(sound + (&v - variants.data())); }, [](const mma::Variant&) { return 1u; }));
        w.set(cue + 12, NONE);
        if (variants.size() == 1 && IsActionMusic(cues[i].crc)) {
            w.set(cue, uint16_t(8)), w.set(cue + 2, NONE), w.set(cue + 8, uint32_t(w.at())), w.set(cue + 16, uint32_t(0));  // variable 0
            w.put(uint32_t(1 | 3 << 13)), w.put(uint32_t(sound)), w.put(ACTION), w.put(uint16_t(10000));
        }
        for (const mma::Variant& v : variants) {
            const size_t at = 56 + 20 * (cues.size() + sound++);
            // Speech has no distances of its own
            Place place{{float(v.dist0), float(v.dist1)}, float(v.value) / 4096};
            if (!v.dist1) place = {{10.0f, 10000.0f}, 1.0f};
            uint16_t placeAt = 0;
            if (v.flags & PLACED) placeAt = places.try_emplace(place, uint16_t(places.size())).first->second;
            std::map<uint8_t, std::vector<mma::Sample>> tracks;
            for (const mma::Sample& s : v.samples)
                if (waves.contains(s.member)) tracks[s.track].push_back(s);
            // An event per track, in front of them the list where they are
            std::vector<uint32_t> events;
            const auto late = std::find_if(std::begin(LATE), std::end(LATE), [&](const Late& l) { return l.cue == cues[i].crc; });
            for (const auto& [track, list] : tracks) {
                const auto wave = [&](const mma::Sample& s) { return waves.at(s.member); };
                const uint32_t what = list.size() == 1 ? wave(list[0]) : w.choices(list, wave, [](const mma::Sample& s) { return uint32_t(s.priority); });
                events.push_back(uint32_t(w.at()));
                w.put(uint32_t(late != std::end(LATE) && track < 6 ? std::lround(late->after[track] * 1000) << 8 : 0));  // play; when
                w.put(uint8_t(4)), w.put(uint8_t(list.size() == 1 ? 0 : 4));  // four bytes; a choice
                w.put(uint16_t(list[0].loops == 0xff ? 0xffff : list[0].loops));
                w.put(what);
            }
            if (v.flags & FOLLOWS && !(v.flags & (MUSIC | SPEECH | MENU))) {
                const auto add = [&](const char* what, auto& curves) {
                    Follows f{uint16_t(sound - 1), what, {}};
                    for (const Curve& c : curves)
                        for (size_t t = 0; t < events.size(); ++t)
                            if (c.track == int(t) || c.track == -1 || (c.track == -2 && t)) f.curves.push_back({uint16_t(t), &c});
                    follows.push_back(std::move(f));
                };
                if (v.flags & (SHOTS | PLACES)) add("distance", AWAY), add("wind_strength", WIND);
                else if (v.flags & VEHICLES) add("", SPEED);  // every vehicle has its own name for it
                else add("force", FORCE);
            }
            w.set(at, uint32_t(w.at()));
            for (const uint32_t e : events) w.put(1 | e << 8);
            // The console's player adds 600 for speech, which is -500 everywhere: as loud as it can be, as on the others
            const int quiet = v.flags & SPEECH ? std::clamp((-v.atten - 600) / 16, 0, 0x1ff) : std::clamp(int(std::lround(double(-v.atten) / 16)), 0, 0x1ff);
            w.set(at + 4, uint16_t(quiet | 127 << 9));
            w.out[at + 8] = uint8_t(events.size());
            w.out[at + 9] = 0xff;
            w.out[at + 10] = v.flags & SPEECH ? 0 : v.flags & MUSIC ? 1 : v.flags & MENU ? 3 : 2;
            w.out[at + 11] = v.flags & PLACED ? 3 : 2;  // the volumes are the PS2's own: nothing is taken off for headroom
            w.set(at + 12, placeAt);
            w.out[at + 14] = v.unused ? uint8_t(std::min(v.unused, 255)) : 255;
            w.out[at + 15] = 7;  // some of it in the echo of the place
        }
    }
    w.set(36, transitions);
    w.set(16, uint32_t(w.at()));
    std::vector<Place> rows(places.size());
    for (const auto& [place, i] : places) rows[i] = place;
    for (const Place& p : rows) {
        w.put(uint16_t(360)), w.put(uint16_t(360)), w.put(1.0f);
        w.put(p.first.first), w.put(p.first.second), w.put(1.0f), w.put(p.second), w.put(1.0f);
        w.put(uint32_t(0)), w.put(uint64_t(0));
    }
    std::vector<uint32_t> curvesAt;
    for (const Follows& f : follows) {
        curvesAt.push_back(uint32_t(w.at()));
        for (const auto& [track, curve] : f.curves) {
            w.put(track), w.put(uint16_t(curve->pitch ? 1 : 0));
            for (const Point& p : curve->points) w.put(uint16_t(std::lround(p.x * 65535))), w.put(int16_t(p.y));
            w.put(uint32_t(0));
        }
    }
    w.set(20, uint32_t(w.at())), w.set(32, uint16_t(follows.size()));
    for (size_t i = 0; i < follows.size(); ++i) {
        w.put(follows[i].sound), w.put(uint8_t(0)), w.put(uint8_t(follows[i].curves.size())), w.put(curvesAt[i]);
        w.name(follows[i].what);
    }
    return std::move(w.out);
}
}  // namespace

uint32_t g_TestSpeechRate = 0;

bool ReadPs2Sounds(Bytes list, MMI::BOLTLib* archive, Ps2Sounds& out, std::string* error) {
    out = {};
    mma::Bank bank;
    if (!bank.Parse(list.data(), list.size(), error)) return false;
    std::vector<mma::Cue> speech, sounds;
    std::map<uint32_t, uint32_t> waves;  // number of a member -> wave, wave bank << 16
    for (uint32_t i = 0; i < bank.Count(); ++i) {
        mma::Cue cue;
        // One record of every list is empty
        if (!bank.ReadCue(i, &cue) || cue.variants.empty()) continue;
        for (const mma::Variant& v : cue.variants)
            for (const mma::Sample& s : v.samples) {
                if (waves.contains(s.member)) continue;
                const MMI::BOLTMember* member = MMI::SetupMemberInfo(archive, s.member);
                if (!member) continue;
                MMI::AudioSampleInfo info;
                Ps2Wave wave;
                // The heads of thousands of spoken lines are not read: they lie the same way in all
                const bool plain = s.flags & mma::kStream && !(s.flags & mma::kStereo) && s.flags & (mma::kRate12k | mma::kRate24k | mma::kRate48k);
                if (plain && member->entry.size > 0x800) {
                    wave = {uint32_t(mma::StreamRate(s.flags)), member->entry.offset + 0x800, member->entry.size - 0x800, 0};
                } else if (MMI::ReadMemberVagInfo(archive, s.member, &info) && (!(info.flags & MMI::kAudioStereo) || info.interleave)) {
                    wave = {info.rate, info.dataOffset, info.size, info.interleave};
                } else {
                    continue;
                }
                const uint32_t left = member->entry.offset + member->entry.size - wave.offset, channels = wave.interleave ? 2 : 1;
                wave.size = std::min(wave.size, left);
                // Streams are filled up to seven seconds, short loops with themselves
                if (s.flags & mma::kStream && !s.loops)
                    wave.size = std::min(wave.size, uint32_t(std::ceil(s.length * float(wave.rate) / 28)) * 16 * channels);
                if (wave.size < 16 * channels) continue;
                auto& to = s.flags & mma::kStream ? out.streamWaves : out.memoryWaves;
                if (!(s.flags & mma::kStream)) {
                    const size_t at = out.memory.size();
                    out.memory.resize(at + wave.size);
                    if (!archive->file.read(wave.offset, out.memory.data() + at, wave.size)) return Fail(error, "the sound archive is cut off");
                    wave.offset = uint32_t(at);
                }
                if (g_TestSpeechRate && cue.variants[0].flags & SPEECH) wave.rate = g_TestSpeechRate;
                waves[s.member] = uint32_t(to.size()) | (s.flags & mma::kStream ? 1u << 16 : 0);
                to.push_back(wave);
            }
        (cue.variants[0].flags & SPEECH ? speech : sounds).push_back(std::move(cue));
    }
    if (out.streamWaves.size() > 0xffff || out.memoryWaves.size() > 0xffff) return Fail(error, "too many sounds");
    out.speech = Bank("speech", speech, waves);
    out.sounds = Bank("ps2", sounds, waves);
    return true;
}
}  // namespace fswth::import
