// The native sound mixer. See mixer.h.
#include "audio/mixer.h"
#include "render/workers.h"
#ifdef __vita__
#include "platform/vita_platform.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace fsw::audio {
namespace {

const int16_t kGauss[512] = {
#include "audio/gauss_table.inc"
};

// The driver's main volume (InitSPU 0x653c: 0x3fff on both outputs) as a Q15 level.
constexpr int32_t kMainLevel = int16_t(uint16_t(0x3fff << 1));
constexpr uint16_t kMaxStep = 0x4000;  // the resampler's largest step (four source samples per output sample)

int32_t Clamp16(int32_t v) { return std::clamp(v, -0x8000, 0x7fff); }
// (up to twice the sound's own level: a 16-bit sample times this still fits 32 bits)
int32_t Q15(float g) { return int32_t(std::clamp(std::lround(double(g) * 32768.0), -32768L, 65535L)); }

// One step of a linear envelope ramp at `rate` (see mixer.h); rate 0x7f never moves.
void EnvelopeStep(int32_t& level, int32_t& counter, int rate, bool decreasing) {
    rate &= 0x7f;
    if (rate == 0x7f) return;
    const int shift = rate >> 2, stepValue = rate & 3;
    int32_t step = decreasing ? -(8 - stepValue) : 7 - stepValue;
    step *= 1 << std::max(0, 11 - shift);
    const int32_t inc = std::max(0x8000 >> std::max(0, shift - 11), 1);
    counter += inc;
    if (!(counter & 0x8000)) return;
    counter = 0;
    level += step;
    level = decreasing ? std::max(level, 0) : std::min(level, 0x7fff);
}
}  // namespace

struct Mixer::Stream {
    std::unique_ptr<StreamSource> source;  // the commanding thread only
    int channels = 1;
    int voice[2] = {-1, -1};
    VoiceParams params[2];
    bool loop = false, hold = false, primed = false, started = false, ended = false;
    StreamBuffering buffering;
    // decoded frames [base, write) (interleaved), and each channel's next frame (absolute)
    std::vector<int16_t> data;
    uint64_t base = 0, write = 0;
    uint64_t pos[2] = {0, 0};
    uint64_t MinPos() const {
        uint64_t m = std::numeric_limits<uint64_t>::max();
        for (int c = 0; c < channels; ++c)
            if (voice[c] >= 0) m = std::min(m, pos[c]);
        return m == std::numeric_limits<uint64_t>::max() ? write : m;
    }
};

struct Mixer::Voice {
    Status status = Free;
    // what it plays: a loaded sound's channel ...
    std::shared_ptr<const SoundData> sound;
    const SoundChannel* ch = nullptr;
    enum Part : uint8_t { Main, Loop, Silence } part = Main;
    size_t pos = 0;
    unsigned repeats = 0;
    SampleBlocks::State decoder, loopDecoder;
    int16_t decoded[SampleBlocks::frames]{};
    // ... or a stream's channel
    std::shared_ptr<Stream> stream;
    int streamCh = 0;
    // ... or, until the reader thread has it, a sound's channel
    std::shared_ptr<SoundLoader> loader;
    int loadCh = 0;
    uint8_t loadRelease = 0;  // its release rate (releaseRate ends the sound before it)
    bool loop = false;     // repeats the loop part
    bool oneShot = false;  // keyed off at the status check after its end (the driver's loop count -1)
    bool endFlag = false;  // passed an end since the last status check
    // resampler
    bool on = false;
    uint16_t pitch = 0x1000;
    uint32_t frac = 0;
    int16_t hist[4] = {};
    int32_t volL = 0, volR = 0;  // Q15
    // envelope
    enum Env : uint8_t { Off, Attack, Sustain, Release } env = Off;
    int32_t level = 0, counter = 0;
    uint8_t attackRate = 0, releaseRate = 0;
};

struct Mixer::Command {
    enum Kind : uint8_t { Sound, Load, Play, Release, Volume, Pitch, Stop, StopStream } kind;
    int voice = 0;
    int channel = 0;
    bool loop = false;
    VoiceParams params;  // (volume and pitch commands: their values)
    std::shared_ptr<const SoundData> sound;
    std::shared_ptr<SoundLoader> loader;
    std::shared_ptr<Stream> stream;
};

Mixer::Mixer() : m_voice(kVoices) {}
Mixer::~Mixer() = default;

void Mixer::StartReader() {
    if (m_reader) return;
    m_posted.reserve(64);
    m_applying.reserve(64);
    m_retired.reserve(64);
    m_reader = std::make_unique<render::Worker>();
}

void Mixer::Post(Command&& c) {
    if (!m_reader) {
        std::lock_guard<std::mutex> lock(m_mutex);
        Apply(c);
        return;
    }
    std::lock_guard<std::mutex> lock(m_postMutex);
    ++m_postCount;
    if (c.kind == Command::Sound || c.kind == Command::Load) m_started[c.voice] = m_postCount;
    if (c.kind == Command::Play)
        for (int c2 = 0; c2 < c.stream->channels; ++c2) m_started[c.stream->voice[c2]] = m_postCount;
    m_posted.push_back(std::move(c));
}

// (m_mutex held)
void Mixer::ApplyPosted() {
    {
        std::lock_guard<std::mutex> lock(m_postMutex);
        if (m_posted.empty()) return;
        m_posted.swap(m_applying);
        m_applyCount += uint32_t(m_applying.size());
    }
    for (Command& c : m_applying) Apply(c);
    m_applying.clear();
}

void Mixer::Apply(Command& c) {
    // With a reader thread this can be the audio thread, which must not wait for the heap: what a voice lets go of is
    // freed by the reader.
    auto retire = [this](auto& p) {
        if (!p) return;
        if (m_reader) {
            m_retired.push_back(std::move(p));
            m_toRead.store(true, std::memory_order_relaxed);
        }
        p.reset();
    };
    if (c.voice < 0 || c.voice >= kVoices) return;
    Voice& v = m_voice[size_t(c.voice)];
    switch (c.kind) {
    case Command::Sound:
        DetachStream(c.voice);
        retire(v.sound);
        retire(v.loader);
        v.sound = std::move(c.sound);
        v.ch = &v.sound->channels[size_t(c.channel)];
        v.loop = c.loop;
        v.oneShot = !c.loop;
        v.volL = Q15(c.params.volL);
        v.volR = Q15(c.params.volR);
        v.pitch = c.params.pitch;
        v.attackRate = c.params.attack & 0x7f;
        v.releaseRate = uint8_t((c.params.release & 0x1f) << 2);
        KeyOn(v);
        break;
    case Command::Load:
        DetachStream(c.voice);
        v.releaseRate = 0;  // as before a stream: what the voice played ends at the fastest release
        KeyOff(v);
        retire(v.sound);
        retire(v.loader);
        v.ch = nullptr;
        v.status = Starting;
        v.oneShot = false;
        v.loader = std::move(c.loader);
        v.loadCh = c.channel;
        v.loop = c.loop;
        v.volL = Q15(c.params.volL);
        v.volR = Q15(c.params.volR);
        v.pitch = c.params.pitch;
        v.attackRate = c.params.attack & 0x7f;
        v.loadRelease = uint8_t((c.params.release & 0x1f) << 2);
        m_toRead.store(true, std::memory_order_relaxed);
        break;
    case Command::Play: {
        Stream& s = *c.stream;
        for (int i = 0; i < s.channels; ++i) {
            const int vi = s.voice[i];
            DetachStream(vi);
            Voice& sv = m_voice[size_t(vi)];
            sv.releaseRate = 0;  // the driver keys the channel off at the fastest release before the stream starts
            KeyOff(sv);
            retire(sv.sound);
            retire(sv.loader);
            sv.ch = nullptr;
            sv.status = Starting;
            sv.oneShot = false;
            sv.loop = false;
            sv.stream = c.stream;
            sv.streamCh = i;
        }
        m_streams.push_back(std::move(c.stream));
        m_toRead.store(true, std::memory_order_relaxed);
        break;
    }
    case Command::Release:
        if (v.stream) {
            Stream& s = *v.stream;
            s.hold = false;
            if (s.primed && !s.started) StartStreamVoices(s);
        }
        break;
    case Command::Volume:
        v.volL = Q15(c.params.volL);
        v.volR = Q15(c.params.volR);
        if (v.stream && !v.stream->started) {
            v.stream->params[v.streamCh].volL = c.params.volL;
            v.stream->params[v.streamCh].volR = c.params.volR;
        }
        break;
    case Command::Pitch:
        v.pitch = c.params.pitch;
        if (v.stream && !v.stream->started) v.stream->params[v.streamCh].pitch = c.params.pitch;
        break;
    // The driver's StopSound: key off at the voice's own release; a voice that is already silent is free now.
    case Command::Stop:
        KeyOff(v);
        if (v.level == 0 || v.loader) {
            v.status = Free;
            v.oneShot = false;
        }
        retire(v.loader);
        break;
    // The driver's StopStream: the stream ends, its voices are keyed off at the fastest release and free now.
    case Command::StopStream: {
        const std::shared_ptr<Stream> s = v.stream;
        if (!s) break;
        for (int i = 0; i < s->channels; ++i) {
            if (s->voice[i] < 0) continue;
            Voice& sv = m_voice[size_t(s->voice[i])];
            KeyOff(sv);
            sv.releaseRate = 0;
            sv.status = Free;
            sv.oneShot = false;
        }
        DetachStream(c.voice);
        break;
    }
    }
}

std::shared_ptr<Mixer::Stream> Mixer::StreamOf(int voice) const {
    return (voice >= 0 && voice < kVoices) ? m_voice[size_t(voice)].stream : nullptr;
}

void Mixer::KeyOn(Voice& v) {
    v.status = Keyed;
    v.env = Voice::Attack;
    v.level = 0;
    v.counter = 0;
    v.frac = 0;
    v.part = Voice::Main;
    v.decoder = {};
    v.repeats = v.ch ? v.ch->repeats : 0;
    v.pos = 0;
    v.on = true;
    v.endFlag = false;
    v.hist[0] = v.hist[1] = v.hist[2] = 0;
    v.hist[3] = int16_t(Fetch(v));
}

void Mixer::KeyOff(Voice& v) {
    if (v.env != Voice::Off) {
        v.env = Voice::Release;
        v.counter = 0;
    }
}

// Drops the stream on `voice` (its other voice stops too: the stream's data is gone).
void Mixer::DetachStream(int voice) {
    std::shared_ptr<Stream> s = StreamOf(voice);
    if (!s) return;
    for (int c = 0; c < s->channels; ++c) {
        const int vi = s->voice[c];
        if (vi < 0) continue;
        Voice& v = m_voice[size_t(vi)];
        if (v.stream == s) {
            v.stream.reset();
            if (vi != voice) {
                v.on = false;
                v.env = Voice::Off;
                v.level = 0;
            }
        }
        s->voice[c] = -1;
    }
    m_streams.erase(std::remove(m_streams.begin(), m_streams.end(), s), m_streams.end());
    if (m_reader) {  // (its file and buffers: not freed on the audio thread, see Apply)
        m_retired.push_back(std::move(s));
        m_toRead.store(true, std::memory_order_relaxed);
    }
}

void Mixer::PlaySound(int voice, std::shared_ptr<const SoundData> sound, int channel, const VoiceParams& p, bool loop) {
    if (voice < 0 || voice >= kVoices || !sound || channel < 0 || channel >= int(sound->channels.size())) return;
    Command c{Command::Sound, voice, channel, loop, p, {}, {}, {}};
    c.sound = std::move(sound);
    Post(std::move(c));
}

void Mixer::PlaySound(int voice, std::shared_ptr<SoundLoader> loader, int channel, const VoiceParams& p, bool loop) {
    if (voice < 0 || voice >= kVoices || !loader || channel < 0) return;
    if (!m_reader) return PlaySound(voice, loader->Load(), channel, p, loop);
    Command c{Command::Load, voice, channel, loop, p, {}, {}, {}};
    c.loader = std::move(loader);
    Post(std::move(c));
}

void Mixer::PlayStream(int voiceL, int voiceR, std::unique_ptr<StreamSource> source, const VoiceParams& pL,
                       const VoiceParams& pR, bool loop, bool holdStart, const StreamBuffering& buffering) {
    if (voiceL < 0 || voiceL >= kVoices || voiceR >= kVoices || voiceR == voiceL || !source) return;
    auto s = std::make_shared<Stream>();
    s->channels = voiceR >= 0 ? 2 : 1;
    if (source->Channels() != s->channels) return;
    s->source = std::move(source);
    s->voice[0] = voiceL;
    s->voice[1] = voiceR;
    s->params[0] = pL;
    s->params[1] = pR;
    s->loop = loop;
    s->hold = holdStart;
    s->buffering = buffering;
    s->buffering.capacityFrames = std::max(buffering.capacityFrames, buffering.primeFrames);
    Command c{Command::Play, voiceL, 0, loop, pL, {}, {}, {}};
    c.stream = std::move(s);
    Post(std::move(c));
}

void Mixer::StartStreamVoices(Stream& s) {
    s.started = true;
    for (int c = 0; c < s.channels; ++c) {
        if (s.voice[c] < 0) continue;
        Voice& v = m_voice[size_t(s.voice[c])];
        v.volL = Q15(s.params[c].volL);
        v.volR = Q15(s.params[c].volR);
        v.pitch = s.params[c].pitch;
        v.attackRate = s.params[c].attack & 0x7f;
        v.releaseRate = uint8_t((s.params[c].release & 0x1f) << 2);
        v.oneShot = false;
        KeyOn(v);
    }
}

void Mixer::ReleaseStreamStart(int voice) { Post({Command::Release, voice, 0, false, {}, {}, {}, {}}); }

void Mixer::SetVolume(int voice, float l, float r) {
    Command c{Command::Volume, voice, 0, false, {}, {}, {}, {}};
    c.params.volL = l;
    c.params.volR = r;
    Post(std::move(c));
}

void Mixer::SetPitch(int voice, uint16_t pitch) {
    Command c{Command::Pitch, voice, 0, false, {}, {}, {}, {}};
    c.params.pitch = pitch;
    Post(std::move(c));
}

void Mixer::Stop(int voice) { Post({Command::Stop, voice, 0, false, {}, {}, {}, {}}); }

void Mixer::StopStream(int voice) { Post({Command::StopStream, voice, 0, false, {}, {}, {}, {}}); }

void Mixer::StopAll() {
    std::lock_guard<std::mutex> lock(m_mutex);
    ApplyPosted();
    for (Voice& v : m_voice) v = Voice{};
    m_streams.clear();
    m_pcm.clear();
    m_pcmPos = 0;
}

void Mixer::DropStopped() {
    std::vector<std::shared_ptr<const void>> ended;  // freed after the lock
    std::lock_guard<std::mutex> lock(m_mutex);
    ApplyPosted();
    ended.swap(m_retired);
    if (m_reader) m_retired.reserve(64);
    for (Voice& v : m_voice) {
        if (v.env == Voice::Release) {
            v.env = Voice::Off;
            v.level = 0;
            v.on = false;
        }
        if (v.on || !v.sound) continue;
        ended.push_back(std::move(v.sound));
        v.ch = nullptr;
    }
}

uint32_t Mixer::ReportCounter() const {
    std::lock_guard<std::mutex> lock(m_postMutex);
    return m_reportCounter;
}

void Mixer::Report(uint8_t status[kVoices], uint8_t streamReady[kVoices]) const {
    std::lock_guard<std::mutex> lock(m_postMutex);
    std::memcpy(status, m_report, kVoices);
    std::memcpy(streamReady, m_reportReady, kVoices);
}

bool Mixer::NewReport(uint32_t& seen, uint8_t status[kVoices], uint8_t streamReady[kVoices], bool known[kVoices]) const {
    std::lock_guard<std::mutex> lock(m_postMutex);
    if (m_reportCounter == seen) return false;
    seen = m_reportCounter;
    std::memcpy(status, m_report, kVoices);
    std::memcpy(streamReady, m_reportReady, kVoices);
    for (int i = 0; i < kVoices; ++i) known[i] = int32_t(m_reportApplied - m_started[i]) >= 0;
    return true;
}

int Mixer::VoiceStatus(int voice) {
    if (voice < 0 || voice >= kVoices) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    ApplyPosted();
    return m_voice[size_t(voice)].status;
}

bool Mixer::VoiceSounding(int voice) {
    if (voice < 0 || voice >= kVoices) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    ApplyPosted();
    return m_voice[size_t(voice)].level > 0;
}

// The next source sample. A loaded sound past its end: stop (no repeat), the loop part (looping voice), or the
// silence a one-shot rests in (the end flag passed again every 28 samples, as the driver's silent loop block
// does). A stream: its buffered frames; at the end of a finished source the voice stops; with nothing buffered yet
// (the feeder fell behind) silence, and the voice waits.
int Mixer::Fetch(Voice& v) {
    auto stop = [&v]() {
        v.endFlag = true;
        v.on = false;
        v.env = Voice::Off;
        v.level = 0;
        return 0;
    };
    if (v.stream) {
        Stream& s = *v.stream;
        uint64_t& p = s.pos[v.streamCh];
        if (p < s.write) {
            const int16_t x = s.data[size_t((p - s.base) * uint64_t(s.channels)) + size_t(v.streamCh)];
            ++p;
            return x;
        }
#ifdef __vita__
        if (!s.ended) ++vita::starvedSamples;
#endif
        return s.ended ? stop() : 0;
    }
    if (!v.ch) return stop();
    const SoundChannel& c = *v.ch;
    auto next = [&]() -> int {
        size_t index = v.pos++;
        if (!c.blocks.decode) return v.part == Voice::Loop ? c.loop[index] : c.pcm[index];
        if (v.part == Voice::Loop) index += c.loopStart;
        const size_t offset = index % SampleBlocks::frames;
        if (!offset) c.blocks.decode(c.blocks.encoded.data(), index / SampleBlocks::frames, v.decoder, v.decoded);
        return v.decoded[offset];
    };
    switch (v.part) {
    case Voice::Main:
        if (v.pos == c.mainFrames() && v.repeats && c.loopStart < c.mainFrames()) {
            if (v.repeats != ~0u) --v.repeats;
            v.pos = c.loopStart;
        }
        if (v.pos < c.mainFrames()) return next();
        v.endFlag = true;
        if (!c.endRepeats || (v.loop && !c.loopFrames())) return stop();
        if (v.loop) {
            v.part = Voice::Loop;
            // Preserve the first pass predictor for each replay of the loop.
            v.loopDecoder = v.decoder;
            v.pos = 0;
            return next();
        }
        v.part = Voice::Silence;
        v.pos = 1;
        return 0;
    case Voice::Loop:
        if (v.pos >= c.loopFrames()) {
            v.endFlag = true;
            v.pos = 0;
            v.decoder = v.loopDecoder;
        }
        return next();
    case Voice::Silence:
        if (++v.pos > 28) {
            v.endFlag = true;
            v.pos = 1;
        }
        return 0;
    }
    return 0;
}

// The driver's status check (see mixer.h): the status poll, the one-shot poll, the report.
void Mixer::Tick() {
    for (Voice& v : m_voice) {
        if (v.status == Starting) continue;
        if (v.status != Keyed && v.level == 0) {
            if (v.status != Free) {
                v.status = Free;
                v.oneShot = false;
            }
            continue;
        }
        v.status = Playing;
    }
    for (Voice& v : m_voice) {
        if (v.status == Playing && v.oneShot && v.endFlag) {
            v.releaseRate = 0;
            KeyOff(v);
            v.oneShot = false;
        }
        v.endFlag = false;
        if (m_reader && !v.on && v.sound) m_toRead.store(true, std::memory_order_relaxed);  // (FeedStreams takes it)
    }
    std::lock_guard<std::mutex> lock(m_postMutex);
    m_reportApplied = m_applyCount;
    for (int i = 0; i < kVoices; ++i) {
        const Voice& v = m_voice[size_t(i)];
        m_report[i] = v.status == Keyed ? uint8_t(Playing) : uint8_t(v.status & 3);
        m_reportReady[i] = (v.stream && v.stream->primed) ? 1 : 0;
    }
    ++m_reportCounter;
}

void Mixer::Feed() {
    if (!m_reader) return FeedStreams();
    {
        std::lock_guard<std::mutex> lock(m_postMutex);
        if (m_posted.empty() && !m_toRead.load(std::memory_order_relaxed)) return;
    }
    if (!m_reader->poll()) return;  // still at the last one: with the next call
    // (no lane of its own: the system runs it where a core has nothing else to do. It has the world builder's priority,
    // so a long read has to sleep now and then to let that one run: decodeInPieces, fsw/import/pc/audio.cpp)
    m_reader->start([](void* p) {
        auto& m = *static_cast<Mixer*>(p);
#ifdef __vita__
        static bool named = false;
        if (!named) vita::perf::registerThread("read");
        named = true;
#endif
        m.m_toRead.store(false, std::memory_order_relaxed);
        do m.FeedStreams();
        while (m.LoadSounds());
    }, this, ~0u);
}

// The reader thread: the sounds voices wait for. One at a time, so that the streams are fed in between.
bool Mixer::LoadSounds() {
    std::shared_ptr<SoundLoader> loader;
    std::vector<std::shared_ptr<const void>> retired;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ApplyPosted();
        retired.swap(m_retired);
        m_retired.reserve(64);
        for (const Voice& v : m_voice)
            if (v.loader) {
                loader = v.loader;
                break;
            }
        if (!loader) {
            if (!m_streams.empty()) m_toRead.store(true, std::memory_order_relaxed);
            return false;
        }
    }
    retired.clear();
    const std::shared_ptr<const SoundData> sound = loader->Load();
    std::lock_guard<std::mutex> lock(m_mutex);
    ApplyPosted();
    for (Voice& v : m_voice) {
        if (v.loader != loader) continue;
        v.loader.reset();
        if (!sound || v.loadCh >= int(sound->channels.size())) {
            v.status = Free;
            continue;
        }
        v.sound = sound;
        v.ch = &sound->channels[size_t(v.loadCh)];
        v.oneShot = !v.loop;
        v.releaseRate = v.loadRelease;
        KeyOn(v);
    }
    return true;
}

void Mixer::FeedStreams() {
    std::vector<std::shared_ptr<Stream>> work;
    std::vector<std::shared_ptr<const void>> ended;  // freed after the lock
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ApplyPosted();
        // A voice that has gone silent starts again only with a new sound, so the old one goes: decoded music is 10 MB,
        // and what the voices held at a level's end would lie in the heap through the next one's load.
        for (Voice& v : m_voice)
            if (!v.on && v.sound) {
                ended.push_back(std::move(v.sound));
                v.ch = nullptr;
            }
        // a finished stream whose voices have played it out is dropped
        for (size_t i = 0; i < m_streams.size();) {
            const std::shared_ptr<Stream> s = m_streams[i];
            bool done = s->ended && s->started;
            for (int c = 0; c < s->channels && done; ++c)
                if (s->voice[c] >= 0 && m_voice[size_t(s->voice[c])].on) done = false;
            if (!done) {
                ++i;
                continue;
            }
            for (int c = 0; c < s->channels; ++c)
                if (s->voice[c] >= 0 && m_voice[size_t(s->voice[c])].stream == s) m_voice[size_t(s->voice[c])].stream.reset();
            m_streams.erase(m_streams.begin() + std::ptrdiff_t(i));
        }
        work = m_streams;
    }
    std::vector<int16_t> buf;
    for (const std::shared_ptr<Stream>& sp : work) {
        Stream& s = *sp;
        if (s.ended) continue;
        size_t space;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            space = size_t(s.buffering.capacityFrames - std::min<uint64_t>(s.write - s.MinPos(), s.buffering.capacityFrames));
        }
        // With a tick-synchronous mixer the first prime is enough
        // to start. Decode the rest of the read-ahead over later ticks.
        if (s.buffering.incremental && s.buffering.primeFrames)
            space = std::min(space, s.buffering.primeFrames);
        if (space == 0) continue;
        buf.resize(space * size_t(s.channels));
        size_t done = 0;
        bool ended = false;
        while (done < space) {
            const size_t n = s.source->Read(buf.data() + done * size_t(s.channels), space - done);
            if (n > 0) {
                done += n;
                continue;
            }
            // the end: a looping stream goes on from its first frame (an empty source ends)
            if (!s.loop || !s.source->Rewind()) {
                ended = true;
                break;
            }
            const size_t m = s.source->Read(buf.data() + done * size_t(s.channels), space - done);
            if (m == 0) {
                ended = true;
                break;
            }
            done += m;
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        const uint64_t minPos = s.MinPos();
        if (minPos > s.base && (minPos - s.base) * 2 >= s.buffering.capacityFrames) {
            s.data.erase(s.data.begin(), s.data.begin() + std::ptrdiff_t((minPos - s.base) * uint64_t(s.channels)));
            s.base = minPos;
        }
        s.data.insert(s.data.end(), buf.begin(), buf.begin() + std::ptrdiff_t(done * size_t(s.channels)));
        s.write += done;
#ifdef __vita__
        vita::streamFrames += done;
#endif
        s.ended = ended;
        if (!s.primed && (s.write - s.base >= s.buffering.primeFrames || s.ended)) {
            s.primed = true;
            if (!s.hold) StartStreamVoices(s);
        }
    }
}

void Mixer::Render(int16_t* out, size_t frames) {
    std::lock_guard<std::mutex> lock(m_mutex);
    ApplyPosted();
    // Voice by voice over the block: each voice's state only depends on
    // itself, and the integer sums are the same in any order.
    int32_t left[kTickFrames], right[kTickFrames];
    while (frames) {
        const size_t n = std::min<size_t>(frames, size_t(kTickFrames - m_tickPhase));
        // Only commands can start voices, and Render holds the lock.
        // Ends and releases can still silence a voice mid-block.
        std::fill_n(left, n, 0);
        std::fill_n(right, n, 0);
        for (Voice& v : m_voice)
            if (v.on) MixVoice(v, left, right, n);
        for (size_t f = 0; f < n; ++f) {
            int32_t l = left[f], r = right[f];
            if (m_pcmPos + 1 < m_pcm.size()) {
                l += (m_pcm[m_pcmPos] * m_pcmGainL) >> 15;
                r += (m_pcm[m_pcmPos + 1] * m_pcmGainR) >> 15;
                m_pcmPos += 2;
            }
            out[f * 2] = int16_t(Clamp16((Clamp16(l) * kMainLevel) >> 15));
            out[f * 2 + 1] = int16_t(Clamp16((Clamp16(r) * kMainLevel) >> 15));
        }
        out += n * 2;
        frames -= n;
        m_tickPhase += int(n);
        if (m_tickPhase >= kTickFrames) {
            m_tickPhase = 0;
            Tick();
        }
    }
}

// One voice's next `n` output frames added to `left` / `right` (stops early when the voice goes off).
void Mixer::MixVoice(Voice& v, int32_t* left, int32_t* right, size_t n) {
    const uint32_t step = std::min(v.pitch, kMaxStep);
    const int32_t volL = v.volL, volR = v.volR;
    int32_t h0 = v.hist[0], h1 = v.hist[1], h2 = v.hist[2], h3 = v.hist[3];
    uint32_t frac = v.frac;
    for (size_t f = 0; f < n; ++f) {
        switch (v.env) {
        case Voice::Attack:
            EnvelopeStep(v.level, v.counter, v.attackRate, false);
            if (v.level >= 0x7fff) {
                v.level = 0x7fff;
                v.env = Voice::Sustain;
                v.counter = 0;
            }
            break;
        case Voice::Release:
            EnvelopeStep(v.level, v.counter, v.releaseRate, true);
            if (v.level <= 0) {
                v.level = 0;
                v.env = Voice::Off;
            }
            break;
        default:
            break;
        }
        const int i = int(frac >> 4) & 0xff;
        int32_t s = (kGauss[0xff - i] * h0) >> 15;
        s += (kGauss[0x1ff - i] * h1) >> 15;
        s += (kGauss[0x100 + i] * h2) >> 15;
        s += (kGauss[i] * h3) >> 15;
        const int32_t o = (s * v.level) >> 15;
        left[f] += (o * volL) >> 15;
        right[f] += (o * volR) >> 15;
        frac += step;
        for (uint32_t adv = frac >> 12; adv; --adv) {
            h0 = h1;
            h1 = h2;
            h2 = h3;
            // Fetch's common case inline: a loaded sound inside its first pass
            const SoundChannel* c = v.ch;
            if (!v.stream && c && v.part == Voice::Main && v.pos < c->mainFrames()) {
                const size_t index = v.pos++;
                if (!c->blocks.decode) {
                    h3 = c->pcm[index];
                } else {
                    const size_t offset = index % SampleBlocks::frames;
                    if (!offset) c->blocks.decode(c->blocks.encoded.data(), index / SampleBlocks::frames, v.decoder, v.decoded);
                    h3 = v.decoded[offset];
                }
            } else {
                h3 = int16_t(Fetch(v));
            }
        }
        frac &= 0xfff;
        if (v.env == Voice::Off) {
            v.on = false;
            break;
        }
    }
    v.hist[0] = int16_t(h0);
    v.hist[1] = int16_t(h1);
    v.hist[2] = int16_t(h2);
    v.hist[3] = int16_t(h3);
    v.frac = frac;
}

void Mixer::QueuePcm(const int16_t* stereo, size_t frames) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_pcmPos > 0 && m_pcmPos * 2 >= m_pcm.size()) {
        m_pcm.erase(m_pcm.begin(), m_pcm.begin() + std::ptrdiff_t(m_pcmPos));
        m_pcmPos = 0;
    }
    m_pcm.insert(m_pcm.end(), stereo, stereo + frames * 2);
}

void Mixer::ClearPcm() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pcm.clear();
    m_pcmPos = 0;
}

void Mixer::SetPcmGain(float l, float r) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pcmGainL = Q15(l);
    m_pcmGainR = Q15(r);
}

size_t Mixer::PcmQueued() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return (m_pcm.size() - m_pcmPos) / 2;
}

}  // namespace fsw::audio
