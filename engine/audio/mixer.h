#pragma once
// The native sound mixer: 48 voices playing loaded sounds (SoundData) or streams (StreamSource), mixed to 48 kHz
// stereo, plus a PCM input (movie sound). It plays what the game's sound driver made the PS2 play, expressed as
// plain voices; the MMI audio layer (engine/mmi/audio.h) drives it with direct calls.
//
// What a voice does, and why (the behaviour SLES_531.14's IOP sound driver, MultiStream V7.2 Rev.09 in MODULES.BLT
// member 10, gives the game; offsets are in the IRX's .text, see notes/RE.md "Sound: driver and engine"):
// - Resampling: each output sample interpolates four consecutive source samples with the 4-point Gaussian table
//   (gauss_table.inc) at a 4.12 fixed-point step per output sample ("pitch", 0x1000 = the source at 48 kHz, at most
//   0x4000); the voice starts with three silent samples of history before its first sample. This is the sound of
//   every voice on the original (the 12 kHz effects and 24 kHz music go through it), so it is kept.
// - Envelope: a linear attack from silence to full level at the driver's attack rate, held, and a linear release to
//   silence at a release rate (PlaySFX 0x6f7c programs attack << 8 | 0xff and release | 0x1fc0: sustain at full
//   level, held for ever). A rate is 7 bits, shift << 2 | step: every 2^max(0, shift - 11) samples the level moves
//   by (7 - step) << max(0, 11 - shift) (attack) or (8 - step) << max(0, 11 - shift) (release), 0x7f never moves.
//   FSW passes attack 0 and release 0: full level after 3 samples, silent 2 samples after a key off.
// - Volume: per voice left / right gains (the driver's fixed volumes: 0x3fff = unity; MMI::SetSampleBoost: up to twice that), the sum clipped to 16 bits
//   and scaled by the driver's main volume (InitSPU 0x653c: 0x3fff).
// - End: a loaded sound plays its PCM; at the end the voice either stops (SoundChannel::endRepeats false), goes on
//   with the loop part (looping voice) or with silence (one-shot voice). A stream voice stops when its source
//   ends; a looping stream rewinds its source.
// - Status, as the game polls it: the driver checks its channels on a 60 Hz timer (0x3258, every 16666 us = 800
//   output samples) and reports to the EE once per check. Each check (Tick) runs, in the driver's order:
//   the status poll (0xa964): a voice keyed since the last check becomes "playing"; a voice whose envelope is at
//   zero becomes free (streams still starting are skipped); then the one-shot poll (0xaa48): a one-shot voice that
//   has passed its end since the last check is keyed off at the fastest release (rate 0). The report (Report())
//   is the voices' status after the check: 0 free, 1 playing (also just keyed), 2 stream starting, and per voice
//   whether its stream is ready (decoded ahead far enough to start). So a one-shot effect is reported free two
//   checks after its last sample, a stream one check after its end, exactly as on the original.
// - Streams: the source is decoded ahead into a buffer (Feed, on the game thread) of the size the caller gives
//   (the MMI layer: the original's IOP + SPU buffer sizes); the voice starts once `primeFrames` are buffered (the
//   driver keys a stream on once its SPU buffer is filled) or the source has ended, unless the start is held
//   (MMI's hold-key-on flag) until ReleaseStreamStart.
//
// Threads: every call takes the mixer's lock, except Feed, which decodes without it (the sources belong to the
// calling thread) and takes it to hand the frames over. Render runs on the audio device thread (or the game thread
// for frame-synchronous output).
// With a reader thread (StartReader) the game thread never waits for a block that is being mixed, nor for the disc.
// As on the original, where the SOUND_* calls fill a command buffer for the IOP and the driver there reads the
// streams: the commands are queued and Render applies them in order before its next block, so each takes effect at
// the same sample as with the lock. Feed only wakes the reader, which decodes the streams ahead and fetches the
// loaded sounds that are not in memory yet (SoundLoader).
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "audio/sound_data.h"

namespace fsw::render { class Worker; }

namespace fsw::audio {

class Mixer {
public:
    static constexpr int kOutputRate = 48000;
    static constexpr int kVoices = 48;
    static constexpr int kTickFrames = 800;  // the driver's status check: 16666 us at 48 kHz

    enum Status : uint8_t { Free = 0, Playing = 1, Starting = 2, Keyed = 4 };

    struct VoiceParams {
        float volL = 0.0f, volR = 0.0f;  // gains (1.0 = unity; the driver's 0x3fff; at most 2.0)
        uint16_t pitch = 0x1000;         // 4.12 source samples per output sample
        uint8_t attack = 0;              // the driver's attack value (low byte of its ADSR word): rate = attack & 0x7f
        uint8_t release = 0;             // the driver's release value (high byte): rate = (release & 0x1f) << 2
    };
    struct StreamBuffering {
        size_t capacityFrames = 0;  // decoded ahead at most
        size_t primeFrames = 0;     // buffered before the voice starts
        bool incremental = false;   // decode at most one prime per Feed (must cover the next Render)
    };

    Mixer();
    ~Mixer();
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    // ---- commands ----
    // A loaded sound's channel on a voice (anything on the voice ends; a stream on it is dropped). `loop`: the voice
    // repeats the sound's loop part, otherwise it is a one-shot.
    void PlaySound(int voice, std::shared_ptr<const SoundData> sound, int channel, const VoiceParams& p, bool loop);
    // The same for a sound the reader thread fetches first: the voice reports "starting" until then. The voices of one
    // loader start together.
    void PlaySound(int voice, std::shared_ptr<SoundLoader> loader, int channel, const VoiceParams& p, bool loop);
    // A stream on one voice (mono: channel 0) or two (`voiceR` >= 0: channel 0 left voice, channel 1 right voice).
    // The voices are keyed off and report "starting" until the stream is ready (see above).
    void PlayStream(int voiceL, int voiceR, std::unique_ptr<StreamSource> source, const VoiceParams& pL,
                    const VoiceParams& pR, bool loop, bool holdStart, const StreamBuffering& buffering);
    void ReleaseStreamStart(int voice);       // a held stream starts once it is ready
    void SetVolume(int voice, float l, float r);
    void SetPitch(int voice, uint16_t pitch);
    void Stop(int voice);                     // key off at the voice's release rate (free now if already silent)
    void StopStream(int voice);               // the voice's stream (both voices of a stereo one) ends: key off at
                                              // the fastest release, the voices free now
    void StopAll();                           // every voice silent and free, every stream dropped (tests / shutdown)
    // The voices already told to stop end now and let go of their sounds, not after their release: between two levels,
    // where the next one needs the memory (the game's release, 0, is two samples long).
    void DropStopped();

    // ---- status ----
    uint32_t ReportCounter() const;           // changes with every status check
    void Report(uint8_t status[kVoices], uint8_t streamReady[kVoices]) const;
    // The last status check if it is not the one `seen` names. `known`: the check ran after the voice's last start (a
    // queued one can still be on its way: the check then says nothing about it).
    bool NewReport(uint32_t& seen, uint8_t status[kVoices], uint8_t streamReady[kVoices], bool known[kVoices]) const;
    int VoiceStatus(int voice);               // the live status (0 / 1 / 2 / 4), for tests and the overlay
    bool VoiceSounding(int voice);            // envelope above zero

    // ---- running ----
    // Decodes ahead for the playing streams and starts the ready ones; drops streams whose voices are done. With a
    // reader thread: hands that to it.
    void Feed();
    // From here on commands are queued and a thread of its own reads (see "Threads" above).
    void StartReader();
    bool HasReader() const { return m_reader != nullptr; }
    // 48 kHz stereo (interleaved int16 L R), running the status check every kTickFrames.
    void Render(int16_t* out, size_t frames);

    // ---- PCM input (movie sound): interleaved stereo 48 kHz frames, mixed at the input gain ----
    void QueuePcm(const int16_t* stereo, size_t frames);
    void ClearPcm();  // end a movie without disturbing other voices
    void SetPcmGain(float l, float r);
    size_t PcmQueued() const;

private:
    struct Stream;
    struct Voice;
    struct Command;
    void Post(Command&& c);
    void Apply(Command& c);
    void ApplyPosted();
    void FeedStreams();
    bool LoadSounds();
    void KeyOn(Voice& v);
    void KeyOff(Voice& v);
    void DetachStream(int voice);
    void StartStreamVoices(Stream& s);
    int Fetch(Voice& v);  // the next source sample of a voice (advancing it), handling ends
    void MixVoice(Voice& v, int32_t* left, int32_t* right, size_t n);
    void Tick();
    std::shared_ptr<Stream> StreamOf(int voice) const;

    mutable std::mutex m_mutex;
    std::vector<Voice> m_voice;
    std::vector<std::shared_ptr<Stream>> m_streams;
    std::vector<Command> m_applying;                    // (kept for its memory)
    std::vector<std::shared_ptr<const void>> m_retired;  // sounds and streams the reader thread frees
    int m_tickPhase = 0;
    // What the game thread touches: held only to copy, never while mixing. Taken after m_mutex where both are.
    mutable std::mutex m_postMutex;
    std::vector<Command> m_posted;
    uint32_t m_postCount = 0, m_applyCount = 0;  // commands so far
    uint32_t m_started[kVoices] = {};            // each voice's last start (its m_postCount)
    uint32_t m_reportCounter = 0;
    uint32_t m_reportApplied = 0;                // m_applyCount at the last status check
    uint8_t m_report[kVoices] = {};
    uint8_t m_reportReady[kVoices] = {};
    std::atomic<bool> m_toRead{false};  // streams to feed, sounds to fetch or memory to free
    std::vector<int16_t> m_pcm;
    size_t m_pcmPos = 0;
    int32_t m_pcmGainL = 0x8000, m_pcmGainR = 0x8000;  // Q15
    std::unique_ptr<render::Worker> m_reader;  // (last: it ends before what it works on)
};

// The driver's volume value (a 16-bit fixed volume: bits 0-14 = volume / 2) as a mixer gain.
inline float DriverVolume(int16_t v) { return float(int16_t(uint16_t(uint16_t(v) << 1))) / 32768.0f; }

}  // namespace fsw::audio
