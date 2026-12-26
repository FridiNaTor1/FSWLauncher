#pragma once
// Bolt3d's audio layer (MMI::, SLES_531.14), ported, on the native mixer (engine/audio/mixer.h) in place of the
// IOP sound driver:
//   MMI::InitAudio 0x3cfd18          the voice / channel tables and the stream table (BOLTMaxFiles + 1 data files,
//                                    BOLTMaxStreams audio streams); the original also sets up the driver (SPU stream
//                                    buffers, the effect area): here the mixer
//   MMI::InitAudioSample 0x3e8998    loader of AudioSample members: the VAG header (ReadCurMemberVAGheader); the
//                                    original gives each channel an effect id (AllocSfxID 0x3e8478) and copies the
//                                    ADPCM into SPU memory (TransferSFXToSPU 0x3e83b0); here the PS2 importer
//                                    (engine/import/ps2/sound.h) retains the blocks in SoundData
//   MMI::TermAudioSample 0x3e8f20, MMI::InitAudioStream 0x3e87b0, MMI::TermAudioStream 0x3e8840
//   MMI::AllocVoice 0x3e7ca8         a voice and one or two channels (= mixer voices); steals the lowest-priority,
//                                    oldest non-stream voice when all 48 channels are taken
//   MMI::PlaySampleWithFlagsVolumeRatePriChain 0x3e91f8, MMI::PlaySample 0x3e9830
//   MMI::ProcessVoices 0x3e9eb0, MMI::UpdateChannelStatus 0x3ea608 (both per VBlank in MMI::Housekeeping 0x3ea780)
//   MMI::StopSample 0x3e9b50, SetSampleVolume 0x3e98f8, SetSampleAtten 0x3e99b8, SetSampleAttenDirect 0x3e9918,
//   PauseSample 0x3e9db0, ResumeSample 0x3e9e30, CheckSample 0x3e98d0, IsSamplePlaying 0x3e8e20,
//   StopSampleIfPlaying 0x3e8f00, StopAllSamples 0x3e9d20, GetHandleVoice 0x3e9878
//   voice / stream bookkeeping: FreeVoice 0x3e8188, VoiceChannelFree 0x3e8308, StompKillVoice 0x3e81e0,
//   TerminateAndReleaseStereoStream 0x3ea990, AllocFileStream 0x3d0138, FreeFileStream 0x3d03a8,
//   FreeFileStreamByAudioChannel 0x3d0448, ReturnAudioStreamsAvailable 0x3d00c0, ForceFreeAudioStreams 0x3e7a08,
//   FreeAudioStreamChannelAndFileID 0x3ea8c0
//   the EE side of the driver (SOUND_*, 0x3cb120..): what a play / stop / volume / pitch command makes the driver do
//   is a direct mixer call (see mixer.h for the driver behaviour it keeps); the channel status the driver reports
//   after each 60 Hz check reaches the voice layer as SOUND_CopyIOPBuffer 0x3cc4d8 copies it (a channel the EE has
//   just requested, status 3, survives one report of "free").
// Cut: the IOP RPC / command buffers and file ids, the SPU memory layout (stream buffers, effect ids, the effect
// area and its "SPU memory full" refusal: FSW's effects use 0x1bf4b0 of the 2 MB and 274 of the 320 effect ids, so
// neither limit is ever reached), the CD error handling, the data stream ticket queue (KickStreamCheck: BOLT reads
// are the platform's), ATMON / host0 files, the volume groups (SOUND_MixVol: every FSW channel is in group 0,
// unscaled), chained streams (SOUND_ChainStreams: no FSW caller passes a chain).
#include <cstdint>
#include <memory>

#include "audio/mixer.h"
#include "audio/sound_data.h"
#include "bolt/bolt.h"
#include "media/vag.h"

namespace MMI {

// MMI::AUDIOSAMPLE as the loaders build it. Effects: `sound` owns the imported blocks (the original's SPU address and
// effect ids); streams: `lib` is the archive the data is read from.
struct AudioSample {
    AudioSampleInfo info;      // +0x00 flags, +0x02 rate, +0x04 data offset, +0x08 size, +0x0c interleave
    std::shared_ptr<const fsw::audio::SoundData> sound;  // effects (the original: +0x04 SPU address, +0x0c ids)
    std::shared_ptr<fsw::audio::SoundLoader> loader;     // instead of `sound`: the mixer's reader thread fetches it
    BOLTLib* lib = nullptr;    // +0x10 (streams: the archive)
    AudioSample* next = nullptr;  // +0x10 (effects: FirstSample / LastSample list)
    // A stream from another importer (a PC / Xbox wave decoded while it plays, import/pc/audio.h): opened at key-on
    // instead of the archive's VAG data.
    std::unique_ptr<fsw::audio::StreamSource> (*openStream)(const AudioSample&) = nullptr;
    std::shared_ptr<const void> streamData;  // what openStream reads
};

// The main's audio options (MMI:: globals; main sets them before Bolt3DInit).
extern int BOLTMaxFiles;            // 0x70fc7c (iGpffffa18c): data files (main: 6; InitAudio adds the data stream)
extern int BOLTMaxStreams;          // iGpffffa190 (main: 12)
extern int BOLTMaxSfx;              // iGpffffa194 (main: 0x140)
extern int BOLTStreamBufferSize;    // 0x70fc88 (main: 0x8000): IOP buffer per stream (decode-ahead size)
extern int BOLTSPUBufferSize;       // 0x70fc8c (0x2000): SPU buffer per stream channel (decoded before a
                                    // stream starts)
extern int NumAudioReserveStreams;  // 0x711520 (main: 2)
extern int AudioSamplePriority;     // 0x7116a0 (main: 0)
extern int AudioStreamPriority;     // 0x71169c (0)
extern int ActualDataFileStreams;   // 0x71151c (1)
extern bool MultistreamInitFlag;

// Volumes the voice layer scales with (the struct at 0x5017e0, pointed to by iGpffffa1dc): +4 master 1.0, +0xc the
// stereo mode 0 (stereo samples: left channel left, right channel right), +0x10 / +0x14 1.0 (the other mode).
struct AudioVolumes {
    float master = 1.0f;
    uint32_t stereoMode = 0;
    float stereoL = 1.0f, stereoR = 1.0f;
};
extern AudioVolumes gAudioVolumes;
extern uint16_t gAudioAttack, gAudioRelease;  // uGpffffa1d4 / uGpffffa1d8 (0): ADSR passed with every play

// Set before InitAudio: the mixer reads streams and cold sounds on its own thread (Mixer::StartReader) instead of in
// AudioHousekeeping.
extern bool AudioReaderThread;
// Sounds stay on the card until they play: always on the Vita, whose heap cannot hold a level's.
inline bool ReadsSoundsLate() {
#ifdef __vita__
    return true;
#else
    return AudioReaderThread;
#endif
}

void InitAudio();
fsw::audio::Mixer* AudioMixer();  // null before InitAudio; safe to read from the audio device thread
void ShutdownAudio();             // tests / tools: drops the mixer and every voice
size_t LoadedSampleBytes();       // ADPCM of the loaded effects (debug overlay, tests)

// The audio part of MMI::Housekeeping (per VBlank): ProcessVoices, the flush (the driver's latest status report,
// the streams decoded ahead: Mixer::Feed), UpdateChannelStatus.
void AudioHousekeeping();

// The loaders the fswaudio library's table holds for AudioSample / AudioStream members.
void InitAudioSample(BOLTLoadContext& c);
void TermAudioSample(BOLTLoadContext& c);
void InitAudioStream(BOLTLoadContext& c);
void TermAudioStream(BOLTLoadContext& c);
// MMI::fswaudio procs: the default table with the audio loaders.
const BOLTProcs& AudioBOLTProcs();

// Playing. Handles are (generation << 8 | voice); -1 = nothing played.
int PlaySample(AudioSample* sample);
// flags: 8 loop; (1 hold the stream's key on, 0x10 / 0x20 / 0x40 pan overrides, 0x80 chain: no FSW caller).
// rate 0 = the sample's own. Volumes 0..1. pri: higher wins voices and streams.
int PlaySampleWithFlagsVolumeRatePriChain(AudioSample* sample, int flags, int rate, float volL, float volR,
                                          unsigned pri, void* chain);
bool StopSample(int handle);
void SetSampleVolume(int handle, float vol);
void SetSampleRate(int handle, unsigned rate);
bool SetSampleAtten(int handle, float l, float r);
bool SetSampleAttenDirect(int handle, int16_t l, int16_t r);
// Not the PS2's: the voice plays `boost` (1..2) times as loud as its volumes say, from the next volume or its start on.
bool SetSampleBoost(int handle, float boost);
bool PauseSample(int handle);
bool ResumeSample(int handle);
bool CheckSample(int handle);
int GetHandleVoice(int handle);
int IsSamplePlaying(AudioSample* sample, bool stop);
void StopSampleIfPlaying(AudioSample* sample);
void StopAllSamples();
void DrainStoppedSamples();
// Hands the stops of this tick to the mixer now. The game thread is about to load for a while and the device plays on:
// a loop would go on until the next housekeeping. Other voices are left alone.
void IssueStops();

// Internals for tests and the debug overlay.
struct VoiceEntry {           // 0x30 bytes at 0x7427c8
    uint8_t flags = 0;        // +0x00: 1 hold key on, 2 stream, 4 stereo, 8 loop, 0x10 separate volumes,
                              //        0x20 volume changed, 0x40 paused before start, 0x80 chain
    uint8_t status = 0;       // +0x01: 1 allocated, 3 play requested, 4 playing, 5 pause requested, 6 paused,
                              //        7 resume requested, 8 stop requested, 9 stopped, 10 / 11 stream key on held
    int8_t ch[2] = {-1, -1};  // +0x02 / +0x03 channels (mixer voices)
    int16_t vol[4] = {};      // +0x04 left L, +0x06 left R, +0x08 right L, +0x0a right R
    int16_t direct[2] = {};   // +0x0c / +0x0e SetSampleAttenDirect
    uint8_t directSet = 0;    // +0x10
    int8_t childStream = 0;   // +0x11 the right channel's stream (stereo streams; not reset per allocation)
    uint16_t interleave16 = 0;  // +0x12 interleave >> 4
    uint32_t handle = 0;      // +0x14
    uint32_t rate = 0;        // +0x18
    int16_t priority = 0;     // +0x1a
    uint32_t allocTick = 0;   // +0x1c BOLTVBlankCount at allocation
    AudioSample* sample = nullptr;  // +0x24
    struct FileStream* stream = nullptr;  // +0x28
    void* chain = nullptr;    // +0x2c
    float boost = 1.0f;       // SetSampleBoost
};
struct FileStream {           // MMI::FILESTREAM (0xc0 bytes; the fields the audio code uses)
    uint8_t fileId = 0;       // +0x00 = its index
    uint8_t streamCh = 0;     // +0x01 the driver stream (here only the slot's number in the bookkeeping)
    uint8_t use = 0;          // +0x02 1 data file, 2 audio stream
    uint8_t flags = 0;        // +0x03
    uint32_t offset = 0, size = 0;  // +0x08 / +0x0c the play range
    BOLTLib* lib = nullptr;   // +0x10.. the file (the archive)
    int8_t priority = 0;      // +0x37
};
struct ChannelEntry {         // 2 bytes at 0x7430c8
    uint8_t state = 0;        // 0 free, 1 allocated, 3 play requested, 4 playing
    uint8_t voice = 0;
};
VoiceEntry& VoiceAt(int i);
ChannelEntry& ChannelAt(int i);
int KeyStatus(int ch);  // SOUND_GetKeyStatus: the EE's copy of the driver's channel status

}  // namespace MMI
