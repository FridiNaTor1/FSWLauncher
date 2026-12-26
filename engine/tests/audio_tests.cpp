// Tests for the sound path: the native mixer (engine/audio/mixer: resampling, envelope, volumes, ends, the status
// checks, streams, the PCM input), compared sample for sample with the SPU2 reference model (tests/reference/spu2.h)
// programmed the way the original driver programs it; the PS2 sound importer (engine/import/ps2/sound: ADPCM
// channels with their loop / end flags, streams with the MIB end); the MMI voice layer (allocation, priorities,
// stealing, playing an effect end to end); the WAV writer. Synthetic data only.
#include "audio/output.h"
#include "platform/vita_audio.h"
#include <thread>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "audio/mixer.h"
#include "audio/wav.h"
#include "import/ps2/sound.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "spu2.h"

namespace fs = std::filesystem;
using fsw::audio::Mixer;
static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

namespace {

// One SPU ADPCM block: filter `filter`, shift 0 (sample = nibble << 12, plus the prediction), the 28 nibbles given,
// flag byte `flags`.
void Block(std::vector<uint8_t>& out, const int8_t (&n)[28], uint8_t flags, uint8_t filter = 0) {
    out.push_back(uint8_t(filter << 4));
    out.push_back(flags);
    for (int i = 0; i < 28; i += 2) out.push_back(uint8_t((n[i] & 0xf) | (n[i + 1] & 0xf) << 4));
}
// `blocks` blocks of a constant nibble, a square wave (14 high, 14 low per block) or a ramp; the first and last
// blocks' flags given. `filter` 1.. makes the decoder's history matter (loop parts decode differently on the
// second pass).
enum Shape { Dc, Square, Ramp };
std::vector<uint8_t> Wave(int blocks, Shape shape, int8_t level, uint8_t lastFlags, uint8_t firstFlags = 4,
                          uint8_t filter = 0) {
    std::vector<uint8_t> v;
    for (int b = 0; b < blocks; ++b) {
        int8_t n[28];
        for (int i = 0; i < 28; ++i)
            n[i] = shape == Dc ? level : shape == Square ? (i < 14 ? level : int8_t(-level)) : int8_t((i + b) % 15 - 7);
        Block(v, n, b == blocks - 1 ? lastFlags : (b == 0 ? firstFlags : 0), filter);
    }
    return v;
}

double Rms(const int16_t* s, size_t n) {
    double a = 0;
    for (size_t i = 0; i < n; ++i) a += double(s[i]) * s[i];
    return n ? std::sqrt(a / double(n)) : 0;
}
double Rms(const std::vector<int16_t>& s, size_t from = 0) { return Rms(s.data() + from, s.size() - from); }
double RmsChannel(const std::vector<int16_t>& s, int ch) {
    double a = 0;
    for (size_t i = size_t(ch); i < s.size(); i += 2) a += double(s[i]) * s[i];
    return std::sqrt(a / double(s.size() / 2));
}
int SignChanges(const std::vector<int16_t>& s, int ch) {
    int n = 0;
    for (size_t i = 2 + size_t(ch); i < s.size(); i += 2)
        if ((s[i] >= 0) != (s[i - 2] >= 0)) ++n;
    return n;
}

std::shared_ptr<fsw::audio::SoundData> Sound(const std::vector<uint8_t>& adpcm, int rate) {
    auto s = std::make_shared<fsw::audio::SoundData>();
    s->rate = rate;
    s->channels.emplace_back();
    fsw::import::ps2::DecodeVagChannel(adpcm.data(), adpcm.size(), &s->channels.back());
    return s;
}

Mixer::VoiceParams Vp(int16_t l, int16_t r, uint16_t pitch) {
    Mixer::VoiceParams p;
    p.volL = fsw::audio::DriverVolume(l);
    p.volR = fsw::audio::DriverVolume(r);
    p.pitch = pitch;
    return p;
}

// ---- the SPU2 reference, programmed as the driver's PlaySFX 0x6f7c does ----
using namespace fsw::spu2;
struct RefSpu {
    Spu2 spu;
    RefSpu() {
        spu.Init();
        for (int c = 0; c < 2; ++c) {  // InitSPU 0x653c: main volumes 0x3fff
            spu.SetParam(uint16_t(SD_P_MVOLL | c), 0x3fff);
            spu.SetParam(uint16_t(SD_P_MVOLR | c), 0x3fff);
        }
    }
    void Play(int ch, const std::vector<uint8_t>& data, uint32_t addr, uint16_t volL, uint16_t volR, uint16_t pitch,
              bool once) {
        const uint16_t vp = uint16_t((ch % 24) << 1 | (ch / 24));
        const uint16_t core = uint16_t(ch / 24);
        const uint32_t bit = 1u << (ch % 24);
        spu.WriteRam(addr, data.data(), data.size());
        spu.SetParam(SD_VP_ADSR2 | vp, 0x1fc0);
        spu.SetSwitch(SD_S_KOFF | core, bit);
        spu.SetParam(SD_VP_VOLL | vp, volL);
        spu.SetParam(SD_VP_VOLR | vp, volR);
        spu.SetParam(SD_VP_PITCH | vp, pitch);
        spu.SetParam(SD_VP_ADSR1 | vp, 0x00ff);  // attack 0
        spu.SetParam(SD_VP_ADSR2 | vp, 0x1fc0);  // release 0
        spu.SetAddr(SD_VA_SSA | vp, addr);
        spu.SetSwitch(SD_S_KON | core, bit);
        if (once) spu.SetAddr(SD_VA_LSAX | vp, 0x5000);  // the silent loop block
    }
};

// The mixer against the reference: one-shots and loops at several pitches (also above the resampler's limit),
// filters that carry the decoder's history across the loop, voices of core 1 (the reference's output path is then
// the mixer's: sample-exact) and of core 0 (two more truncating scalings on the original, core 0's main volume
// 0x7ffe / 0x8000 and core 1's input volume 0x7fff / 0x8000: -0.0008 dB, at most 3 steps).
void testMixerVsReference() {
    struct Case {
        int ch;
        Shape shape;
        int blocks;
        uint16_t pitch;
        bool once;
        uint8_t filter;
        int maxDiff;
    };
    const Case cases[] = {
        {30, Square, 20, 0x1000, true, 0, 0}, {30, Ramp, 37, 0x400, true, 1, 0}, {31, Ramp, 9, 0x800, false, 1, 0},
        {40, Square, 3, 0x3fff, false, 2, 0}, {5, Ramp, 12, 0x400, false, 3, 3}, {7, Dc, 30, 0x5000, true, 0, 3},
    };
    for (const Case& c : cases) {
        const std::vector<uint8_t> data = Wave(c.blocks, c.shape, 5, 3, 4, c.filter);
        RefSpu ref;
        ref.Play(c.ch, data, 0x20000, 0x3fff, 0x2000, c.pitch, c.once);
        Mixer mix;
        mix.PlaySound(c.ch, Sound(data, 12000), 0, Vp(0x3fff, 0x2000, c.pitch), !c.once);
        const size_t n = 12000;
        std::vector<int16_t> a(n * 2), b(n * 2);
        ref.spu.Render(a.data(), n);
        mix.Render(b.data(), n);
        int diff = 0;
        for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, std::abs(a[i] - b[i]));
        CHECK(Rms(b) > 100);
        CHECK(diff <= c.maxDiff);
        if (diff > c.maxDiff) std::fprintf(stderr, "  case ch %d pitch 0x%x: max difference %d\n", c.ch, c.pitch, diff);
    }
    // pitch: a square wave of 28 samples' period, looping: 2 sign changes per 28 output samples at 0x1000, half at
    // 0x800
    Mixer mix;
    mix.PlaySound(3, Sound(Wave(4, Square, 6, 3), 48000), 0, Vp(0x3fff, 0x3fff, 0x1000), true);
    std::vector<int16_t> out(28 * 200 * 2);
    mix.Render(out.data(), 28 * 200);
    const int full = SignChanges(out, 0);
    CHECK(full >= 395 && full <= 401);
    mix.SetPitch(3, 0x800);
    mix.Render(out.data(), 28 * 200);
    const int half = SignChanges(out, 0);
    CHECK(half >= 197 && half <= 201);
}

// Status as the voice layer sees it (one report per 800 samples): a one-shot reported playing until the check after
// its end, keyed off there, free at the next check; a looping voice playing until Stop, then free at the next check.
// Two extra passes over a suffix must sound identical to contiguous PCM.
void testFiniteRepeat() {
    auto render = [](unsigned repeats) {
        Mixer mix;
        auto data = std::make_shared<fsw::audio::SoundData>();
        auto& channel = data->channels.emplace_back();
        channel.pcm = {10000,2000,-2000,4000};
        channel.loopStart = 1;
        channel.repeats = repeats;
        if (!repeats) channel.pcm.insert(channel.pcm.end(),{2000,-2000,4000,2000,-2000,4000});
        mix.PlaySound(0,data,0,Vp(0x3fff,0x3fff,0x1000),false);
        std::vector<int16_t> output(64);
        mix.Render(output.data(),output.size()/2);
        return output;
    };
    CHECK(render(2) == render(0));
    CHECK(render(1) != render(0));
}

void testMixerStatus() {
    Mixer mix;
    uint8_t st[Mixer::kVoices], ready[Mixer::kVoices];
    // 20 blocks = 560 samples at 48 kHz: the end comes before the first check
    mix.PlaySound(7, Sound(Wave(20, Square, 5, 3), 48000), 0, Vp(0x3fff, 0x3fff, 0x1000), false);
    CHECK(mix.VoiceStatus(7) == Mixer::Keyed);
    std::vector<int16_t> out(800 * 2);
    mix.Render(out.data(), 800);
    CHECK(Rms(out) > 100);
    mix.Report(st, ready);
    CHECK(st[7] == 1 && mix.ReportCounter() == 1);
    mix.Render(out.data(), 800);
    mix.Report(st, ready);
    CHECK(st[7] == 0 && mix.VoiceStatus(7) == Mixer::Free && !mix.VoiceSounding(7));
    CHECK(Rms(out) == 0);
    // an end without repeat (flag 1) stops the voice at once (silent), yet the first check still reports the keyed
    // voice playing (the status poll skips the envelope test for just keyed voices); free at the second
    mix.PlaySound(8, Sound(Wave(2, Dc, 4, 1), 48000), 0, Vp(0x3fff, 0x3fff, 0x1000), false);
    mix.Render(out.data(), 800);
    mix.Report(st, ready);
    CHECK(st[8] == 1 && !mix.VoiceSounding(8) && Rms(out.data() + 120, 1480) == 0);
    mix.Render(out.data(), 800);
    mix.Report(st, ready);
    CHECK(st[8] == 0);
    // looping until Stop
    mix.PlaySound(9, Sound(Wave(4, Square, 5, 3), 48000), 0, Vp(0x3fff, 0x3fff, 0x1000), true);
    for (int t = 0; t < 10; ++t) mix.Render(out.data(), 800);
    mix.Report(st, ready);
    CHECK(st[9] == 1 && Rms(out) > 100);
    mix.Stop(9);
    mix.Render(out.data(), 800);
    mix.Report(st, ready);
    CHECK(st[9] == 0);
    // volume 0 silences, the voice keeps playing
    mix.PlaySound(9, Sound(Wave(4, Square, 5, 3), 48000), 0, Vp(0x3fff, 0x3fff, 0x1000), true);
    mix.Render(out.data(), 800);
    mix.SetVolume(9, 0.0f, 0.0f);
    mix.Render(out.data(), 800);
    CHECK(Rms(out) == 0 && mix.VoiceStatus(9) == Mixer::Playing);
}

// A synthetic stream source: a square wave (left) and a quarter of it (right), `frames` long.
struct TestSource : fsw::audio::StreamSource {
    int ch;
    size_t frames, pos = 0;
    int rewinds = 0;
    TestSource(int c, size_t n) : ch(c), frames(n) {}
    int Channels() const override { return ch; }
    size_t Read(int16_t* out, size_t n) override {
        const size_t take = std::min(n, frames - pos);
        for (size_t i = 0; i < take; ++i, ++pos) {
            const int16_t v = int16_t((pos / 24) % 2 ? 12000 : -12000);
            out[i * size_t(ch)] = v;
            if (ch == 2) out[i * 2 + 1] = int16_t(v / 4);
        }
        return take;
    }
    bool Rewind() override {
        pos = 0;
        ++rewinds;
        return true;
    }
};

// A blocking port can retain the previous buffer until the next
// submission returns. Check both buffers across wraps and stop the
// producer whether or not the port ever started consuming.
void testAudioQueue() {
    using fsw::vita::AudioQueue;
    for (int n : {0, 1, 1024}) {
        AudioQueue queue;
        int produced = 0;
        std::thread worker([&] {
            queue.produce([&](int16_t* pcm, unsigned frames) {
                std::fill_n(pcm, 2 * frames, int16_t(++produced));
            });
        });
        const int16_t* previous = nullptr;
        for (int i = 1; i <= n; ++i) {
            const auto* current = queue.next();
            CHECK(uintptr_t(current) % 64 == 0);
            std::this_thread::yield();
            auto intact = [](const int16_t* p, int value) {
                return std::all_of(p, p + 2 * AudioQueue::frames, [value](int v) { return v == value; });
            };
            CHECK(intact(current, i));
            if (previous) CHECK(intact(previous, i - 1));
            previous = current;
        }
        queue.close();
        worker.join();
        CHECK(produced >= n && produced <= n + 2);
    }
    // The port starts with the whole reserve ready, and the mixer never gets further ahead than that.
    AudioQueue queue;
    std::atomic<int> produced{0};
    std::thread worker([&] { queue.produce([&](int16_t*, unsigned) { ++produced; }); });
    CHECK(queue.ready());
    queue.next();
    CHECK(produced >= 2 && produced <= 3);
    queue.next();
    CHECK(produced >= 2 && produced <= 4);
    queue.close();
    worker.join();
}

void testMixerStreams() {
    const Mixer::StreamBuffering buf{fsw::import::ps2::AdpcmFrames(0x8000 + 0x2000),
                                     fsw::import::ps2::AdpcmFrames(0x2000)};
    uint8_t st[Mixer::kVoices], ready[Mixer::kVoices];
    std::vector<int16_t> out(800 * 2);
    // The Vita port can pull six 512-frame grains (64 ms) between
    // game-thread reads even at maximum pitch. Check both channels
    // across repeated missed ticks and read-ahead buffer compaction.
    {
        Mixer device, reference;
        auto incremental = buf;
        incremental.incremental = true;
        for (auto* mixer : {&device, &reference}) {
            mixer->PlayStream(0, 1, std::make_unique<TestSource>(2, 48000),
                              Vp(0x3fff, 0, 0x4000), Vp(0, 0x3fff, 0x4000),
                              true, false, mixer == &device ? incremental : buf);
        }
        std::vector<int16_t> block(512 * 2), expected(block.size());
        for (int i = 0; i < 120; ++i) {
            if (i % 6 == 0) device.Feed();
            reference.Feed();
            reference.Render(expected.data(), 512);
            device.Render(block.data(), 512);
            CHECK(block == expected && Rms(block) > 100);
        }
        CHECK(device.ReportCounter() == 120 * 512 / Mixer::kTickFrames);
    }
    // A tick-synchronous device can fill the read-ahead one prime at a
    // time. Compare its first read, PCM, end and ready reports at the
    // maximum pitch, including a held stereo start and a looping source.
    for (int channels : {1, 2}) {
        for (bool loop : {false, true}) {
            Mixer full, incremental;
            const size_t length = 3 * buf.primeFrames;
            const auto params = Vp(0x3fff, 0x3fff, 0x4000);
            for (Mixer* mix : {&full, &incremental}) {
                auto settings = buf;
                settings.incremental = mix == &incremental;
                auto source = std::make_unique<TestSource>(channels, length);
                auto* read = source.get();
                mix->PlayStream(0, channels == 2 ? 1 : -1, std::move(source), params, params, loop, channels == 2, settings);
                mix->Feed();
                if (settings.incremental) CHECK(read->pos == buf.primeFrames && read->rewinds == 0);
            }
            std::vector<int16_t> a(960 * 2), b(a.size());
            uint8_t status[Mixer::kVoices], primed[Mixer::kVoices];
            for (int t = 0; t < 24; ++t) {
                for (Mixer* mix : {&full, &incremental}) {
                    if (t) mix->Feed();
                    if (t == 1 && channels == 2) mix->ReleaseStreamStart(0);
                }
                full.Render(a.data(), 960);
                incremental.Render(b.data(), 960);
                CHECK(a == b);
                full.Report(st, ready);
                incremental.Report(status, primed);
                CHECK(!std::memcmp(st, status, sizeof st) && !std::memcmp(ready, primed, sizeof ready));
            }
            CHECK(full.VoiceStatus(0) == (loop ? Mixer::Playing : Mixer::Free));
        }
    }
    {
        // mono, 43008 frames at 48 kHz (more than the decode-ahead holds): starts at the first Feed, plays about
        // 54 checks' worth, free at the check after its end
        Mixer mix;
        mix.PlayStream(4, -1, std::make_unique<TestSource>(1, 43008), Vp(0x3fff, 0x3fff, 0x1000), {}, false, false, buf);
        CHECK(mix.VoiceStatus(4) == Mixer::Starting);
        mix.Feed();
        CHECK(mix.VoiceStatus(4) == Mixer::Keyed);
        int loud = 0, ticks = 0;
        for (; ticks < 200; ++ticks) {
            mix.Feed();
            mix.Render(out.data(), 800);
            mix.Report(st, ready);
            if (Rms(out) > 100) ++loud;
            if (st[4] == 0) break;
        }
        CHECK(loud >= 53 && loud <= 55);
        CHECK(ticks == 53 || ticks == 54);
        mix.Feed();  // the finished stream is dropped
        CHECK(mix.VoiceStatus(4) == Mixer::Free);
    }
    {
        // stereo on two voices: channel 0 left only, channel 1 right only (the voice layer's stereo volumes)
        Mixer mix;
        mix.PlayStream(10, 11, std::make_unique<TestSource>(2, 48000), Vp(0x3fff, 0, 0x800), Vp(0, 0x3fff, 0x800), false,
                       false, buf);
        mix.Feed();
        mix.Render(out.data(), 800);
        const double l = RmsChannel(out, 0), r = RmsChannel(out, 1);
        CHECK(l > 8000 && r > 2000 && r < l / 3);
        // StopStream ends both voices: free now
        mix.StopStream(10);
        CHECK(mix.VoiceStatus(10) == Mixer::Free && mix.VoiceStatus(11) == Mixer::Free);
        mix.Render(out.data(), 800);
        CHECK(Rms(out, 20) == 0);
    }
    {
        // held start: ready, but starting until released
        Mixer mix;
        mix.PlayStream(2, -1, std::make_unique<TestSource>(1, 48000), Vp(0x3fff, 0x3fff, 0x1000), {}, false, true, buf);
        mix.Feed();
        mix.Render(out.data(), 800);
        mix.Report(st, ready);
        CHECK(st[2] == 2 && ready[2] == 1 && Rms(out) == 0);
        mix.ReleaseStreamStart(2);
        mix.Render(out.data(), 800);
        mix.Report(st, ready);
        CHECK(st[2] == 1 && Rms(out) > 100);
    }
    {
        // a looping stream rewinds its source and keeps playing
        Mixer mix;
        auto src = std::make_unique<TestSource>(1, 1000);
        TestSource* raw = src.get();
        mix.PlayStream(0, -1, std::move(src), Vp(0x3fff, 0x3fff, 0x1000), {}, true, false, buf);
        for (int t = 0; t < 20; ++t) {
            mix.Feed();
            mix.Render(out.data(), 800);
        }
        mix.Report(st, ready);
        CHECK(st[0] == 1 && Rms(out) > 100 && raw->rewinds > 10);
    }
}

// A sound that arrives when the test lets it.
struct TestLoader : fsw::audio::SoundLoader {
    std::shared_ptr<const fsw::audio::SoundData> sound;
    std::atomic<bool> go{false};
    std::atomic<std::thread::id> thread{};
    explicit TestLoader(std::shared_ptr<const fsw::audio::SoundData> s, bool now = false) : sound(std::move(s)), go(now) {}
    std::shared_ptr<const fsw::audio::SoundData> Load() override {
        thread = std::this_thread::get_id();
        while (!go) std::this_thread::yield();
        return sound;
    }
};
// Until the reader thread has settled a voice (every step is one tick's Feed).
void Arrive(Mixer& mix, int voice) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (mix.VoiceStatus(voice) == Mixer::Starting && std::chrono::steady_clock::now() < end) {
        mix.Feed();
        std::this_thread::yield();
    }
}

// With a reader thread: the same samples and status checks as without; the caller never waits for a sound; a status
// check from before a queued start is not taken for the new sound's.
void testMixerReader() {
    uint8_t st[Mixer::kVoices], ready[Mixer::kVoices], st2[Mixer::kVoices], ready2[Mixer::kVoices];
    bool known[Mixer::kVoices];
    {
        Mixer direct, queued;
        queued.StartReader();
        CHECK(queued.HasReader() && !direct.HasReader());
        const std::shared_ptr<const fsw::audio::SoundData> sounds[] = {
            Sound(Wave(40, Square, 5, 3), 48000), Sound(Wave(200, Ramp, 6, 3), 22050), Sound(Wave(9, Dc, 3, 1), 12000)};
        std::vector<int16_t> a(512 * 2), b(a.size());
        uint32_t seed = 7, seenA = 0, seenB = 0;
        auto draw = [&](uint32_t n) { return (seed = seed * 1664525u + 1013904223u) / 65536 % n; };
        bool same = true, checks = true;
        for (int step = 0; step < 400; ++step) {
            for (uint32_t n = draw(6); n; --n) {
                const int voice = int(draw(8)), kind = int(draw(6));
                const auto params = Vp(int16_t(draw(0x4000)), int16_t(draw(0x4000)), uint16_t(0x400 + draw(0x3000)));
                const bool loop = draw(3) == 0;
                const auto& sound = sounds[draw(3)];
                for (Mixer* mix : {&direct, &queued}) {
                    if (kind < 3) mix->PlaySound(voice, sound, 0, params, loop);
                    else if (kind == 3) mix->SetVolume(voice, params.volL, params.volR);
                    else if (kind == 4) mix->SetPitch(voice, params.pitch);
                    else mix->Stop(voice);
                }
            }
            direct.Feed();
            queued.Feed();
            direct.Render(a.data(), 512);
            queued.Render(b.data(), 512);
            same &= a == b;
            const bool newA = direct.NewReport(seenA, st, ready, known), newB = queued.NewReport(seenB, st2, ready2, known);
            checks &= newA == newB && (!newA || !std::memcmp(st, st2, sizeof st));
        }
        CHECK(same && checks && Rms(a) > 0);
    }
    {
        // both channels of a stereo sound start together when it arrives, from their first sample
        auto stereo = std::make_shared<fsw::audio::SoundData>(*Sound(Wave(300, Square, 5, 3), 48000));
        stereo->channels.push_back(Sound(Wave(300, Ramp, 6, 3), 48000)->channels[0]);
        auto loader = std::make_shared<TestLoader>(stereo);
        Mixer direct, queued;
        queued.StartReader();
        std::vector<int16_t> a(800 * 2), b(a.size());
        for (int ch : {0, 1}) queued.PlaySound(5 + ch, loader, ch, Vp(0x3fff, 0x1000, 0x1000), false);
        queued.SetVolume(6, 0.25f, 0.5f);
        queued.Feed();
        queued.Render(b.data(), 800);
        uint32_t seen = 0;
        CHECK(Rms(b) == 0 && queued.NewReport(seen, st, ready, known) && known[5] && st[5] == 2 && st[6] == 2);
        loader->go = true;
        Arrive(queued, 5);
        CHECK(queued.VoiceStatus(5) == Mixer::Keyed && queued.VoiceStatus(6) == Mixer::Keyed);
        CHECK(loader->thread.load() != std::this_thread::get_id());
        for (int ch : {0, 1}) direct.PlaySound(5 + ch, stereo, ch, Vp(0x3fff, 0x1000, 0x1000), false);
        direct.SetVolume(6, 0.25f, 0.5f);
        for (int i = 0; i < 14; ++i) {
            direct.Render(a.data(), 800);
            queued.Render(b.data(), 800);
            direct.Report(st, ready);
            queued.Report(st2, ready2);
            CHECK(a == b && !std::memcmp(st, st2, sizeof st));
        }
        CHECK(st[5] == 0 && st[6] == 0);
    }
    {
        // stopped or replaced before it arrives; one that does not read
        auto late = std::make_shared<TestLoader>(Sound(Wave(100, Square, 5, 3), 48000));
        auto missing = std::make_shared<TestLoader>(nullptr);
        auto other = Sound(Wave(100, Ramp, 5, 3), 48000);
        Mixer mix;
        mix.StartReader();
        std::vector<int16_t> out(800 * 2);
        for (int voice : {1, 2}) mix.PlaySound(voice, late, 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        mix.PlaySound(3, missing, 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        mix.Feed();
        mix.Stop(1);
        mix.PlaySound(2, other, 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        CHECK(mix.VoiceStatus(1) == Mixer::Free && mix.VoiceStatus(2) == Mixer::Keyed && mix.VoiceStatus(3) == Mixer::Starting);
        late->go = missing->go = true;
        Arrive(mix, 3);
        CHECK(mix.VoiceStatus(3) == Mixer::Free && mix.VoiceStatus(1) == Mixer::Free);
        Mixer alone;
        std::vector<int16_t> expected(out.size());
        alone.PlaySound(2, other, 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        alone.Render(expected.data(), 800);
        mix.Render(out.data(), 800);
        CHECK(out == expected && Rms(out) > 100);
    }
    {
        // a check from before the queued start
        Mixer mix;
        mix.StartReader();
        std::vector<int16_t> out(800 * 2);
        mix.Render(out.data(), 800);
        mix.PlaySound(4, Sound(Wave(100, Square, 5, 3), 48000), 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        uint32_t seen = 0;
        CHECK(mix.NewReport(seen, st, ready, known) && !known[4] && known[5] && !mix.NewReport(seen, st, ready, known));
        mix.Render(out.data(), 800);
        CHECK(mix.NewReport(seen, st, ready, known) && known[4] && st[4] == 1);
    }
    {
        // streams: read on the other thread, the samples of a mixer that reads them itself
        const Mixer::StreamBuffering buf{fsw::import::ps2::AdpcmFrames(0x8000 + 0x2000),
                                         fsw::import::ps2::AdpcmFrames(0x2000), true};
        Mixer direct, queued;
        queued.StartReader();
        std::vector<int16_t> a(800 * 2), b(a.size());
        for (Mixer* mix : {&direct, &queued})
            mix->PlayStream(0, 1, std::make_unique<TestSource>(2, 60000), Vp(0x3fff, 0, 0x1000), Vp(0, 0x3fff, 0x1000), false,
                            true, buf);
        // (a sound asked for behind the streams: once it is there, they have been fed)
        const auto fence = [&] {
            queued.PlaySound(40, std::make_shared<TestLoader>(nullptr, true), 0, {}, false);
            Arrive(queued, 40);
        };
        bool same = true;
        int loud = 0;
        for (int i = 0; i < 90; ++i) {
            direct.Feed();
            fence();
            if (i == 2)
                for (Mixer* mix : {&direct, &queued}) mix->ReleaseStreamStart(0);
            direct.Render(a.data(), 800);
            queued.Render(b.data(), 800);
            direct.Report(st, ready);
            queued.Report(st2, ready2);
            same &= a == b && st[0] == st2[0] && ready[0] == ready2[0];
            loud += Rms(b) > 100;
        }
        CHECK(same && loud >= 74 && loud <= 76 && st[0] == 0);
        queued.PlayStream(0, 1, std::make_unique<TestSource>(2, 60000), {}, {}, true, false, buf);
        fence();
        queued.StopStream(1);
        CHECK(queued.VoiceStatus(0) == Mixer::Free && queued.VoiceStatus(1) == Mixer::Free);
        // (and one is still being read when the mixer goes)
        queued.PlaySound(7, std::make_shared<TestLoader>(Sound(Wave(10, Dc, 4, 1), 48000), true), 0, {}, false);
        queued.Feed();
    }
    // a voice lets go of a sound that has ended or was stopped, and of no other
    for (const bool reader : {false, true}) {
        Mixer mix;
        if (reader) mix.StartReader();
        std::vector<int16_t> out(800 * 2);
        const auto once = Sound(Wave(100, Square, 5, 3), 48000), looping = Sound(Wave(100, Ramp, 5, 3), 48000);
        const auto released = [&](const auto& sound) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            for (int i = 0; i < 8; ++i) mix.Render(out.data(), 800);
            while (sound.use_count() > 1 && std::chrono::steady_clock::now() < end) {
                mix.Feed();
                std::this_thread::yield();
            }
            return sound.use_count() == 1;
        };
        mix.PlaySound(1, once, 0, Vp(0x3fff, 0x3fff, 0x1000), false);
        mix.PlaySound(2, looping, 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        mix.Render(out.data(), 800);
        mix.Feed();
        CHECK(Rms(out) > 0 && once.use_count() == 2 && looping.use_count() == 2);
        CHECK(released(once) && looping.use_count() == 2 && mix.VoiceSounding(2));
        mix.Stop(2);
        CHECK(released(looping) && !mix.VoiceSounding(2));
        // and at once when all is stopped for the next level
        for (int voice : {3, 4}) mix.PlaySound(voice, looping, 0, Vp(0x3fff, 0x3fff, 0x1000), true);
        mix.Render(out.data(), 800);
        mix.Stop(3);
        mix.DropStopped();
        CHECK(looping.use_count() == 2 && !mix.VoiceSounding(3) && mix.VoiceSounding(4));
        mix.Render(out.data(), 800);
        CHECK(mix.VoiceStatus(3) == Mixer::Free && mix.VoiceStatus(4) == Mixer::Playing && Rms(out) > 0);
    }
}

// Mix the same voices one frame at a time and in irregular callback blocks.
// Cover the first and last slots, holes, a voice ending mid-block and a
// release straddling a driver status poll. PCM must be clipped only once.
void testMixerBlocks() {
    Mixer reference, blocks;
    auto loop = Sound(Wave(6, Ramp, 5, 3), 12000);
    auto once = Sound(Wave(3, Square, 5, 1), 48000);
    std::vector<int16_t> pcm(3100, 10000);
    for (auto* mix : {&reference, &blocks}) {
        mix->QueuePcm(pcm.data(), pcm.size() / 2);
        for (int i = 0; i < Mixer::kVoices; ++i)
            mix->PlaySound(i, i % 3 ? once : loop, 0, Vp(0x3fff, 0x3000, uint16_t(0x400 + i * 101)), !(i % 3));
    }
    for (const int count : {799, 17, 816, 768, 1701}) {
        std::vector<int16_t> a(count * 2), b(count * 2);
        for (int i = 0; i < count; ++i) reference.Render(a.data() + 2 * i, 1);
        blocks.Render(b.data(), count);
        CHECK(a == b);
        CHECK(reference.ReportCounter() == blocks.ReportCounter());
        for (int i = 0; i < Mixer::kVoices; ++i) {
            CHECK(reference.VoiceStatus(i) == blocks.VoiceStatus(i));
            CHECK(reference.VoiceSounding(i) == blocks.VoiceSounding(i));
        }
        if (count == 799)
            for (auto* mix : {&reference, &blocks}) mix->Stop(0);
    }
}

// The PCM input (movie sound): mixed at its gain.
void testMixerPcm() {
    Mixer mix;
    std::vector<int16_t> pcm(4800 * 2);
    for (size_t i = 0; i < 4800; ++i) {
        pcm[i * 2] = int16_t(i % 100 < 50 ? 8000 : -8000);
        pcm[i * 2 + 1] = int16_t(-pcm[i * 2]);
    }
    mix.QueuePcm(pcm.data(), 4800);
    CHECK(mix.PcmQueued() == 4800);
    std::vector<int16_t> out(2400 * 2);
    mix.Render(out.data(), 2400);
    CHECK(Rms(out) > 7900 && Rms(out) < 8000);
    CHECK(out[1000] > 7900 && out[1001] < -7900);
    mix.SetPcmGain(0.0f, 0.0f);
    mix.Render(out.data(), 2400);
    CHECK(Rms(out) == 0 && mix.PcmQueued() == 0);
    mix.SetPcmGain(1, 1);
    mix.QueuePcm(pcm.data(), 4800);
    mix.Render(out.data(), 960);
    CHECK(mix.PcmQueued() == 3840);
    mix.ClearPcm();
    mix.Render(out.data(), 2400);
    CHECK(Rms(out) == 0 && mix.PcmQueued() == 0);
}

// The importer: an ADPCM channel's end / loop flags, and streams (mono, interleaved stereo ending at the MIB end).
void testImporter() {
    fsw::audio::SoundChannel c;
    // loop start on block 2, end + repeat on block 5, blocks after it ignored
    std::vector<uint8_t> d = Wave(8, Ramp, 0, 0, 0, 1);
    d[2 * 16 + 1] = 4;
    d[5 * 16 + 1] = 3;
    fsw::import::ps2::DecodeVagChannel(d.data(), d.size(), &c);
    CHECK(c.pcm.size() == 6 * 28 && c.endRepeats && c.loopStart == 2 * 28 && c.loop.size() == 4 * 28);
    // (filter 1: the loop part's first samples carry the end's decoder history, so they differ from the first pass)
    CHECK(!std::equal(c.loop.begin(), c.loop.begin() + 4, c.pcm.begin() + 56));
    // The block mixer must reproduce both passes and every repeated
    // loop, even when the first block depends on the final predictor.
    auto compressed = std::make_shared<fsw::audio::SoundData>();
    MMI::AudioSampleInfo header{};
    header.size = uint32_t(d.size());
    CHECK(fsw::import::ps2::ImportVagSample([&](uint64_t off, void* dst, size_t n) {
        std::memcpy(dst, d.data() + off, n);
        return true;
    }, header, compressed.get()));
    CHECK(compressed->Bytes() == 6 * 16);
    for (bool looping : {false, true}) {
        Mixer oldMixer, newMixer;
        auto params = Vp(0x3fff, 0x3fff, 0x1000);
        oldMixer.PlaySound(0, Sound(d, 12000), 0, params, looping);
        newMixer.PlaySound(0, compressed, 0, params, looping);
        std::vector<int16_t> a(4096), b(4096);
        oldMixer.Render(a.data(), a.size() / 2);
        newMixer.Render(b.data(), b.size() / 2);
        CHECK(a == b && Rms(a) > 0);
    }
    // an end without repeat: no loop
    d[5 * 16 + 1] = 1;
    fsw::import::ps2::DecodeVagChannel(d.data(), d.size(), &c);
    CHECK(c.pcm.size() == 6 * 28 && !c.endRepeats && c.loop.empty());
    // no end flag at all: every block, ending without repeat
    fsw::import::ps2::DecodeVagChannel(d.data(), 3 * 16, &c);
    CHECK(c.pcm.size() == 3 * 28 && !c.endRepeats);

    // an interleaved stereo stream: interleave 0x40 (4 blocks), left blocks DC +3, right DC -3, data for 2.5 block
    // pairs: size / 2 = 0xa0 bytes per channel (two whole blocks + a 0x20-byte MIB end)
    std::vector<uint8_t> file(0x30);
    for (int pair = 0; pair < 3; ++pair) {
        const std::vector<uint8_t> l = Wave(4, Dc, 3, 0, 0), r = Wave(4, Dc, -3, 0, 0);
        file.insert(file.end(), l.begin(), l.end());
        file.insert(file.end(), r.begin(), r.end());
    }
    auto reader = [&file](uint64_t o, void* dst, size_t n) {
        if (o + n > file.size()) return false;
        std::memcpy(dst, file.data() + o, n);
        return true;
    };
    MMI::AudioSampleInfo info;
    info.flags = MMI::kAudioStream | MMI::kAudioStereo;
    info.rate = 24000;
    info.dataOffset = 0x30;
    info.interleave = 0x40;
    info.size = 0xa0 * 2;
    fsw::import::ps2::VagStreamSource src(reader, info);
    CHECK(src.Channels() == 2);
    std::vector<int16_t> pcm(4096);
    const size_t frames = src.Read(pcm.data(), 2048);
    CHECK(frames == 0xa0 / 16 * 28);
    bool lr = true;
    for (size_t i = 0; i < frames; ++i) lr = lr && pcm[i * 2] == 3 << 12 && pcm[i * 2 + 1] == -3 * 4096;
    CHECK(lr);
    CHECK(src.Read(pcm.data(), 16) == 0);
    CHECK(src.Rewind() && src.Read(pcm.data(), 2048) == frames);
    // mono: `size` bytes from the data offset
    info.flags = MMI::kAudioStream;
    info.interleave = 0;
    info.size = 0x100;
    fsw::import::ps2::VagStreamSource mono(reader, info);
    CHECK(mono.Channels() == 1 && mono.Read(pcm.data(), 4096) == 0x100 / 16 * 28);
    // a loaded stereo-halves sample: the right half 16 bytes after the left one (InitAudioSample)
    std::vector<uint8_t> halves = Wave(2, Dc, 2, 3);
    const std::vector<uint8_t> pad(16, 0), right = Wave(2, Dc, -2, 3);
    halves.insert(halves.end(), pad.begin(), pad.end());
    halves.insert(halves.end(), right.begin(), right.end());
    MMI::AudioSampleInfo hi;
    hi.flags = MMI::kAudioStereo;
    hi.rate = 12000;
    hi.size = 0x40;
    fsw::audio::SoundData sd;
    CHECK(fsw::import::ps2::ImportVagSample(
        [&halves](uint64_t o, void* dst, size_t n) {
            if (o + n > halves.size()) return false;
            std::memcpy(dst, halves.data() + o, n);
            return true;
        },
        hi, &sd));
    CHECK(sd.channels.size() == 2 && sd.channels[0].mainFrames() == 56 && sd.rate == 12000);
    for (size_t i = 0; i < 2; ++i) {
        const auto& blocks = sd.channels[i].blocks;
        fsw::audio::SampleBlocks::State state;
        int16_t samples[28];
        blocks.decode(blocks.encoded.data(), 0, state, samples);
        CHECK(samples[10] == (i ? -2 : 2) * 4096);
    }
}

// The MMI voice layer on the mixer: 48 channels, priorities, stealing, housekeeping, a one-shot's end.
void testMmiVoices() {
    MMI::BOLTMaxFiles = 6;
    MMI::BOLTMaxStreams = 12;
    MMI::BOLTMaxSfx = 0x140;
    MMI::NumAudioReserveStreams = 2;
    MMI::InitAudio();
    Mixer* d = MMI::AudioMixer();
    CHECK(d != nullptr);
    MMI::AudioSample s;
    s.info.rate = 48000;
    s.sound = Sound(Wave(200, Square, 5, 3), 48000);
    // 0x3e91f8 and 0x3e99b8. Check the requested voice before housekeeping.
    s.info.flags = MMI::kAudioStereo;
    for (int flags : {0, 0x10, 0x30, 0x50, 0x70}) {
        const int handle = MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, flags, 0, .5f, .25f, 0, nullptr);
        const int slot = MMI::GetHandleVoice(handle);
        CHECK(slot >= 0);
        if (slot < 0) continue;
        const auto& v = MMI::VoiceAt(slot);
        CHECK(v.flags == (4 | (flags & 0x10)));
        CHECK(v.vol[0] == 8191 && v.vol[1] == 0 && v.vol[2] == 4095 && v.vol[3] == 0);
        CHECK(MMI::StopSample(handle));
    }
    s.info.flags = 0;
    const int mono = MMI::PlaySample(&s);
    CHECK(MMI::SetSampleAtten(mono, 1, -1));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(!MMI::SetSampleAtten(mono, nan, 0));
    CHECK(!MMI::SetSampleAtten(mono, 0, nan));
    CHECK(!MMI::SetSampleAtten(mono, 1.01f, 0));
    CHECK(MMI::StopSample(mono));
    std::vector<int> h;
    for (int i = 0; i < 48; ++i) {
        MMI::BOLTVBlankCount = MMI::BOLTVBlankCount + 1;  // older voices first
        h.push_back(MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 0, 0, 1.0f, 1.0f, 1, nullptr));
    }
    for (int x : h) CHECK(x != -1);
    // all 48 channels taken: a lower priority gets nothing, the same priority steals the oldest
    CHECK(MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 0, 0, 1.0f, 1.0f, 0, nullptr) == -1);
    MMI::BOLTVBlankCount = MMI::BOLTVBlankCount + 1;
    const int stolen = MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 0, 0, 1.0f, 1.0f, 1, nullptr);
    CHECK(stolen != -1);
    CHECK(!MMI::CheckSample(h[0]));
    CHECK(MMI::CheckSample(h[1]));
    // started at the next housekeeping, sounding, then free again once stopped
    MMI::AudioHousekeeping();
    std::vector<int16_t> out(960 * 2);
    d->Render(out.data(), 800);
    MMI::AudioHousekeeping();
    CHECK(Rms(out.data(), 1600) > 100);
    const int ch = MMI::VoiceAt(MMI::GetHandleVoice(stolen)).ch[0];
    CHECK(MMI::KeyStatus(ch) == 1 && MMI::ChannelAt(ch).state == 4);
    MMI::StopAllSamples();
    for (int t = 0; t < 4; ++t) {
        MMI::AudioHousekeeping();
        d->Render(out.data(), 800);
    }
    MMI::AudioHousekeeping();
    int busy = 0;
    for (int i = 0; i < 48; ++i) busy += MMI::VoiceAt(i).status != 0;
    CHECK(busy == 0);
    CHECK(!MMI::CheckSample(stolen));
    // a one-shot ends by itself: 5600 samples of sound; the check at 5600 finds it past its end (keyed off), the
    // check at 6400 free -> the voice layer frees it at the housekeeping after the 7th VBlank's output (6720
    // samples), the 8th housekeeping
    const int once = MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 0, 0, 1.0f, 1.0f, 1, nullptr);
    int vblanks = 0;
    for (; vblanks < 20 && MMI::CheckSample(once); ++vblanks) {
        MMI::AudioHousekeeping();
        d->Render(out.data(), 960);
    }
    CHECK(vblanks == 8);
    {
        // IssueStops: a loop ends without another housekeeping, a voice not stopped plays on
        const int loop = MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 8, 0, 1.0f, 1.0f, 1, nullptr);
        const int other = MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 8, 0, 1.0f, 1.0f, 1, nullptr);
        MMI::AudioHousekeeping();
        std::vector<int16_t> block(1600);
        d->Render(block.data(), 800);
        const int a = MMI::VoiceAt(MMI::GetHandleVoice(loop)).ch[0], b = MMI::VoiceAt(MMI::GetHandleVoice(other)).ch[0];
        CHECK(d->VoiceSounding(a) && d->VoiceSounding(b));
        MMI::StopSample(loop);
        d->Render(block.data(), 800);
        CHECK(d->VoiceSounding(a));
        MMI::IssueStops();
        d->Render(block.data(), 800);
        CHECK(!d->VoiceSounding(a) && d->VoiceSounding(b));
        MMI::StopAllSamples();
        MMI::DrainStoppedSamples();
    }
    {
        // SetSampleBoost: twice as loud as the volume says, from the start on, and only that one voice; the sum is limited
        const auto play = [&](float volume, float boost, bool after) {
            const int voice = MMI::PlaySampleWithFlagsVolumeRatePriChain(&s, 8, 0, volume, volume, 1, nullptr);
            CHECK(after || MMI::SetSampleBoost(voice, boost));
            MMI::AudioHousekeeping();
            std::vector<int16_t> block(1600);
            d->Render(block.data(), 800);
            if (after) {
                CHECK(MMI::SetSampleBoost(voice, boost) && MMI::SetSampleAtten(voice, volume, volume));
                MMI::AudioHousekeeping();
                d->Render(block.data(), 800);
            }
            d->Render(block.data(), 800);
            CHECK(MMI::StopSample(voice));
            CHECK(!MMI::SetSampleBoost(voice, boost));
            MMI::DrainStoppedSamples();
            return Rms(block.data(), 1600);
        };
        const double quarter = play(.25f, 1, false), full = play(1, 1, false);
        CHECK(std::abs(play(.25f, 2, false) / quarter - 2) < .01);
        CHECK(std::abs(play(.25f, 2, true) / quarter - 2) < .01);
        CHECK(std::abs(play(.25f, 1, false) / quarter - 1) < .001);  // the next sound is not boosted
        CHECK(play(1, 2, false) > full * 1.05);
        const int voice = MMI::PlaySample(&s);
        CHECK(!MMI::SetSampleBoost(voice, 2.1f) && !MMI::SetSampleBoost(voice, .9f) && !MMI::SetSampleBoost(voice, nan));
        MMI::StopAllSamples();
        MMI::DrainStoppedSamples();
    }
    MMI::ShutdownAudio();
    CHECK(MMI::AudioMixer() == nullptr);
}

// 0x3e7a08. Fill the ordinary stream slots, then request a reserved one or pair.
void testReservedStreams() {
    MMI::AudioSample mono, stereo;
    mono.info.rate = stereo.info.rate = 48000;
    mono.info.flags = MMI::kAudioStream;
    stereo.info.flags = MMI::kAudioStream | MMI::kAudioStereo;
    mono.openStream = [](const auto&) -> std::unique_ptr<fsw::audio::StreamSource> {
        return std::make_unique<TestSource>(1, 48000);
    };
    const auto play = [](MMI::AudioSample& sample, unsigned pri) {
        return MMI::PlaySampleWithFlagsVolumeRatePriChain(&sample, 0, 0, 1, 1, pri, nullptr);
    };
    for (int scenario = 0; scenario < 4; ++scenario) {
        MMI::BOLTMaxFiles = 6;
        MMI::BOLTMaxStreams = 4;
        MMI::NumAudioReserveStreams = 2;
        MMI::InitAudio();
        const int first = play(mono, scenario == 0 ? 3 : 1);
        const int second = play(mono, scenario == 2 ? 1 : 2);
        CHECK(first >= 0 && second >= 0);
        if (scenario == 2) MMI::BOLTVBlankCount = MMI::BOLTVBlankCount + 1;
        if (scenario == 3) {
            MMI::AudioHousekeeping();
            CHECK(MMI::StopSample(first));
        }
        CHECK(play(scenario == 0 ? mono : stereo, 3) >= 0);
        // Same tick at equal priority is protected. A pair needs a second
        // eligible voice at or below the first one's priority. A stopping
        // voice can fill both entries in the original's first pass.
        CHECK(MMI::CheckSample(first) == (scenario == 0 || scenario == 1));
        CHECK(MMI::CheckSample(second) == (scenario == 1 || scenario == 3));
        MMI::ShutdownAudio();
    }
}

void testWav(const fs::path& dir) {
    const int16_t pcm[6] = {1, -1, 1000, -1000, 32767, -32768};
    const fs::path p = dir / "t.wav";
    CHECK(fsw::audio::WriteWav(p, pcm, 6, 2, 48000));
    std::ifstream in(p, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(b.size() == 44 + 12);
    CHECK(std::memcmp(b.data(), "RIFF", 4) == 0 && std::memcmp(b.data() + 8, "WAVEfmt ", 8) == 0);
    uint32_t riff, rate, data;
    std::memcpy(&riff, b.data() + 4, 4);
    std::memcpy(&rate, b.data() + 24, 4);
    std::memcpy(&data, b.data() + 40, 4);
    CHECK(riff == 36 + 12 && rate == 48000 && data == 12);
    CHECK(std::memcmp(b.data() + 44, pcm, 12) == 0);
}

}  // namespace

static void testOutput() {
    std::vector<int16_t> original(1920);
    for (int i = 0; i < 1920; ++i) original[i] = i % 2 ? int16_t(32767 - i) : int16_t(i - 32768);
    for (int q = 0; q < 4; ++q) {
        fsw::audio::Output a, b;
        auto block = original, split = original;
        a.process(block.data(), 960, q, false, false);
        b.process(split.data(), 211, q, false, false);
        b.process(split.data() + 422, 749, q, false, false);
        CHECK(block == split);
        CHECK((block == original) == (q == 3));
        if (q == 0) CHECK(block[30] == block[31]);
        a.process(block.data(), 960, q, false, true);
        CHECK(block == std::vector<int16_t>(1920));
    }
    int16_t l[] = {100, 200};
    fsw::audio::Output{}.process(l, 1, 3, true, false);
    CHECK(l[0] == 150 && l[1] == 150);
    // The unchanged 48 kHz path leaves the state the per-frame loop would (seen when the setting changes later):
    // the reference is the loop itself, run with mono averaging of a block whose channels are already equal.
    for (int frames : {1, 2, 7, 960}) {
        for (int next : {0, 1, 2}) {
            fsw::audio::Output fast, loop;
            std::vector<int16_t> a(size_t(frames) * 2), b;
            for (int i = 0; i < frames; ++i) a[size_t(2 * i)] = a[size_t(2 * i + 1)] = int16_t(i * 977 - 15000);
            b = a;
            fast.process(a.data(), frames, 3, false, false);
            loop.process(b.data(), frames, 3, true, false);  // equal channels: the same samples, the loop's state
            CHECK(a == b);
            auto c = original, d = original;
            fast.process(c.data(), 960, next, false, false);
            loop.process(d.data(), 960, next, false, false);
            CHECK(c == d);
        }
    }
}

int main() {
    testOutput();
    const fs::path dir = fs::temp_directory_path() /
                         ("fsw_audio_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    testMixerVsReference();
    testFiniteRepeat();
    testMixerStatus();
    testAudioQueue();
    testMixerStreams();
    testMixerReader();
    testMixerBlocks();
    testMixerPcm();
    testImporter();
    testMmiVoices();
    testReservedStreams();
    testWav(dir);
    fs::remove_all(dir);
    std::printf("audio_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
