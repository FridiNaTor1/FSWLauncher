// Bolt3d's audio layer on the native mixer. See audio.h.
#include "mmi/audio.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "import/ps2/sound.h"
#include "mmi/controller.h"
#include "mmi/system.h"

namespace MMI {

int BOLTMaxFiles = 0, BOLTMaxStreams = 0, BOLTMaxSfx = 0, BOLTStreamBufferSize = 0x8000, BOLTSPUBufferSize = 0x2000;
int NumAudioReserveStreams = 0, AudioSamplePriority = 0, AudioStreamPriority = 0, ActualDataFileStreams = 1;
bool MultistreamInitFlag = false;
bool AudioReaderThread = false;
AudioVolumes gAudioVolumes;
uint16_t gAudioAttack = 0, gAudioRelease = 0;

namespace {
using fsw::audio::Mixer;
constexpr int kVoices = 48, kChannels = Mixer::kVoices;

std::unique_ptr<Mixer> sMixer;
std::atomic<Mixer*> sMixerShared{nullptr};  // AudioMixer(): read by the audio device thread
VoiceEntry sVoice[kVoices];
ChannelEntry sChannel[kChannels];
std::vector<FileStream> sFile;        // BOLTFile: BOLTMaxFiles data files, then BOLTMaxStreams audio streams
std::vector<int> sFileStreams;        // BOLTFileStreams (iGpffffba24): 1 data / 2 audio per entry in use
int sLastFileStream = -1;             // LastAllocatedFileStreamNdx
AudioSample *sFirstSample = nullptr, *sLastSample = nullptr;
size_t sSampleBytes = 0;
// The EE's copy of the driver's report (SOUND_CopyIOPBuffer): channel statuses DAT_00500f50 (3 = requested by the
// EE), the streams' active bits DAT_007393c0 (here per channel: the channel's stream is ready), the report counter
// DAT_0070fc14.
uint8_t sKeyStatus[kChannels] = {};
uint8_t sStreamReady[kChannels] = {};
uint32_t sReportSeen = 0;

// ---- what the SOUND_* commands make the driver do, as mixer calls ----
// The driver's volume / pitch values as the voice layer computes them: volumes 0..0x3fff (vol x 16383) or a
// direct 16-bit value, pitch = rate << 12 / 48000.
Mixer::VoiceParams Params(int16_t volL, int16_t volR, uint16_t pitch, float boost) {
    Mixer::VoiceParams p;
    p.volL = fsw::audio::DriverVolume(volL) * boost;
    p.volR = fsw::audio::DriverVolume(volR) * boost;
    p.pitch = pitch;
    p.attack = uint8_t(gAudioAttack);
    p.release = uint8_t(gAudioRelease);
    return p;
}
void SOUND_SetChannelRequested(int ch) {
    if (ch >= 0 && ch < kChannels && sKeyStatus[ch] == 0) sKeyStatus[ch] = 3;
}
// SOUND_PlaySFXLoop (the driver's PlaySFX): the effect's channel on the channel's voice, once or looping.
void SOUND_PlaySFXLoop(const AudioSample* s, int channel, int ch, int16_t volL, int16_t volR, uint16_t pitch, float boost,
                       bool once) {
    if (ch < 0 || ch >= kChannels || !sMixer) return;
    sKeyStatus[ch] = 3;
    if (s && s->sound) sMixer->PlaySound(ch, s->sound, channel, Params(volL, volR, pitch, boost), !once);
    else if (s && s->loader) sMixer->PlaySound(ch, s->loader, channel, Params(volL, volR, pitch, boost), !once);
}
void SOUND_SetChannelVolume(int ch, int16_t l, int16_t r, float boost) {
    if (sMixer) sMixer->SetVolume(ch, fsw::audio::DriverVolume(l) * boost, fsw::audio::DriverVolume(r) * boost);
}
void SOUND_SetChannelPitch(int ch, uint16_t p) {
    if (sMixer) sMixer->SetPitch(ch, p);
}
void SOUND_StopSound(int ch) {
    if (sMixer) sMixer->Stop(ch);
}
void SOUND_StopStream(int ch) {  // (by the stream's channel: the mixer keeps streams on their voices)
    if (sMixer) sMixer->StopStream(ch);
}

// The flush's status part: a new report updates the EE's channel statuses (a channel the EE requested, 3, becomes
// 4 on its first "free" report and free only on the next one) and the channels' stream-ready bits. A report from
// before a queued start (Mixer::StartReader) says nothing about that channel.
void CopyIOPReport() {
    uint8_t st[kChannels], ready[kChannels];
    bool known[kChannels];
    if (!sMixer || !sMixer->NewReport(sReportSeen, st, ready, known)) return;
    for (int ch = 0; ch < kChannels; ++ch) {
        if (!known[ch]) continue;
        if (st[ch] == 0) sKeyStatus[ch] = sKeyStatus[ch] == 3 ? 4 : 0;
        else sKeyStatus[ch] = st[ch];
        sStreamReady[ch] = ready[ch];
    }
}

// BOLT_FlushIOPCommand: the report, and the streams decoded ahead (the driver's reads).
void FlushIOPCommand() {
    CopyIOPReport();
    if (sMixer) sMixer->Feed();
}

uint32_t Age(const VoiceEntry& v) { return BOLTVBlankCount - v.allocTick; }
int Pitch(uint32_t rate) { return int((uint32_t(rate) << 12) / 48000); }
}  // namespace

VoiceEntry& VoiceAt(int i) { return sVoice[i]; }
ChannelEntry& ChannelAt(int i) { return sChannel[i]; }
Mixer* AudioMixer() { return sMixerShared.load(std::memory_order_acquire); }
size_t LoadedSampleBytes() { return sSampleBytes; }

int KeyStatus(int ch) { return (ch >= 0 && ch < kChannels) ? sKeyStatus[ch] : -1; }

// ---------------------------------------------------------------------------------------------------------------
// File streams
namespace {
// 0x3d0138: bit 31 of `type` skips the reserve check; type 0 = a data file, otherwise an audio stream.
FileStream* AllocFileStream(uint32_t type) {
    const uint32_t kind = type & 0x7fffffff;
    int lo = 0, hi = BOLTMaxFiles;
    if (kind != 0) {
        lo = BOLTMaxFiles;
        hi = BOLTMaxFiles + BOLTMaxStreams;
        if (!(type & 0x80000000u)) {
            int used = 0;
            for (int i = lo; i < hi; ++i) used += sFile[size_t(i)].use != 0;
            if (BOLTMaxStreams - used < NumAudioReserveStreams) {
                sLastFileStream = -1;
                return nullptr;
            }
        }
    }
    for (int i = lo; i < hi; ++i) {
        FileStream& f = sFile[size_t(i)];
        if (f.use) continue;
        f = FileStream{};
        f.fileId = uint8_t(i);
        if (kind == 0) f.streamCh = uint8_t(i == 0 ? 0 : (i | 0x80));
        else f.streamCh = uint8_t(ActualDataFileStreams + (i - BOLTMaxFiles));
        f.use = kind == 0 ? 1 : 2;
        sFileStreams[size_t(i)] = kind == 0 ? 1 : 2;
        sLastFileStream = i;
        return &f;
    }
    sLastFileStream = -1;
    return nullptr;
}

bool FreeFileStream(FileStream* f) {
    if (!f) return false;
    const int i = int(f - sFile.data());
    if (i < 0 || i >= int(sFile.size())) return false;
    if (f->streamCh != 0) sFileStreams[size_t(i)] = 0;
    *f = FileStream{};
    return true;
}

bool FreeFileStreamByAudioChannel(int streamCh) {
    const int i = streamCh + (BOLTMaxFiles - ActualDataFileStreams);
    if (i < 0 || i >= int(sFile.size())) return false;
    FileStream& f = sFile[size_t(i)];
    if (f.fileId != i || f.streamCh != streamCh || sFileStreams[size_t(i)] == 0) return false;
    sFileStreams[size_t(i)] = 0;
    f = FileStream{};
    return true;
}

int ReturnAudioStreamsAvailable() {
    int n = 0;
    for (int i = BOLTMaxFiles; i < BOLTMaxFiles + BOLTMaxStreams; ++i) n += sFile[size_t(i)].use == 0;
    return std::max(0, n - NumAudioReserveStreams);
}

bool FreeAudioStreamChannelAndFileID(FileStream* f, int streamCh, int fileId) {
    if (!f || streamCh < 1 || fileId == 0) return false;
    if (f->fileId != fileId || f->streamCh != streamCh) return false;
    FreeFileStream(f);  // (and SOUND_FreeFileID, SOUND_ResizeStreamBuffer: the driver's file / buffer state)
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Voices
void VoiceChannelFree(int ch) {  // 0x3e8308
    if (ch < 0 || ch >= kChannels) return;
    VoiceEntry& v = sVoice[sChannel[ch].voice];
    int other;
    if (v.ch[0] == ch) {
        other = v.ch[1];
        v.ch[0] = -1;
    } else if (v.ch[1] == ch) {
        other = v.ch[0];
        v.ch[1] = -1;
    } else {
        sChannel[ch].state = 0;
        return;
    }
    if (other == -1) {
        v.status = 0;
        v.handle |= 0x80000000u;
    }
    sChannel[ch].state = 0;
}

void FreeVoice(VoiceEntry& v) {  // 0x3e8188
    if (v.ch[0] != -1) VoiceChannelFree(v.ch[0]);
    if (v.ch[1] != -1) VoiceChannelFree(v.ch[1]);
    v.status = 0;
}

void TerminateAndReleaseStereoStream(VoiceEntry& v, bool terminate) {  // 0x3ea990
    if (!(v.flags & 2)) {
        std::fprintf(stderr, "audio: TerminateAndReleaseStereoStream on a voice without a stream\n");
        return;
    }
    FileStream* fs = v.stream;
    if (terminate) {
        if (v.status >= 4 && v.status != 9) {
            if (fs) {
                SOUND_StopStream(v.ch[0]);
                SOUND_StopSound(v.ch[0]);
            }
            if (v.childStream != -1) {
                SOUND_StopStream(v.ch[1]);
                SOUND_StopSound(v.ch[1]);
            }
        }
        if (fs && v.ch[0] >= 0) sChannel[v.ch[0]].state = 0;
        if (v.childStream != -1 && v.ch[1] >= 0) sChannel[v.ch[1]].state = 0;
    }
    int parentCh = -1;
    if (fs) {
        parentCh = fs->streamCh;
        if (FreeAudioStreamChannelAndFileID(fs, fs->streamCh, fs->fileId) && v.ch[0] != -1) VoiceChannelFree(v.ch[0]);
    }
    const int childCh = (v.flags & 4) ? v.childStream : -1;
    if (childCh != -1) {
        const int idx = childCh + (BOLTMaxFiles - ActualDataFileStreams);
        if (idx >= 0 && idx < int(sFile.size()) &&
            FreeAudioStreamChannelAndFileID(&sFile[size_t(idx)], childCh, idx) && v.ch[1] != -1)
            VoiceChannelFree(v.ch[1]);
    }
    (void)parentCh;  // (SOUND_ClearParentChildFlags: the driver's stream pairing; the mixer drops it with the stream)
}

void StompKillVoice(VoiceEntry& v, bool flush) {  // 0x3e81e0
    if (v.status == 0) return;
    if (v.status < 4 || v.status == 9) {
        if (v.flags & 2) TerminateAndReleaseStereoStream(v, false);
    } else if (!(v.flags & 2)) {
        for (int k = 0; k < 2; ++k) {
            if (v.ch[k] == -1) continue;
            SOUND_StopSound(v.ch[k]);
            sChannel[v.ch[k]].state = 0;
        }
    } else {
        TerminateAndReleaseStereoStream(v, true);
    }
    if (flush) FlushIOPCommand();
    FreeVoice(v);
}

// 0x3e7a08. The list is indexed by channels reclaimed, not voices.
int ForceFreeAudioStreams(int n, int pri) {
    if (n > 2) n = 2;
    if (AudioStreamPriority != 0) --pri;
    int list[2] = {-1, -1}, chans = 0;
    for (int pass = 0; pass < n && chans < n; ++pass) {
        for (int i = 0; i < kVoices && chans < n; ++i) {
            const VoiceEntry& v = sVoice[i];
            if (!(v.flags & 2) || (v.status != 8 && v.status != 9)) continue;
            list[chans] = i;
            // 0x3e7ae4 / 0x3e7af4 test nonzero, even for the absent channel (-1).
            // A second pass may select the same stopping voice again.
            chans += (v.ch[0] != 0) + (v.ch[1] != 0);
        }
    }
    for (int pass = chans; pass < n && chans < n; ++pass) {
        for (int i = 0; i < kVoices; ++i) {
            const VoiceEntry& v = sVoice[i];
            if (!(v.flags & 2) || i == list[0] || v.status == 0) continue;
            if (v.priority > pri || (v.priority == pri && Age(v) == 0)) continue;
            pri = v.priority;
            list[chans] = i;
            chans += (v.ch[0] != -1) + (v.ch[1] != -1);
            break;
        }
    }
    if (chans < n) return 0;
    for (int k = 0; k < n; ++k)
        if (list[k] != -1) StompKillVoice(sVoice[list[k]], true);
    return n;
}

// Steal candidate: the non-stream voice on a channel with the lowest priority not above `pri`, the oldest of equals.
// `ageOfChannelVoice`: the second search of the original reads the age of VoiceEntry[channel] rather than of the
// channel's voice (kept as it is).
int FindVictimChannel(int pri, int exclude, bool ageOfChannelVoice, int* victim) {
    int best = pri, found = kChannels;
    uint32_t bestAge = 0;
    *victim = -1;
    for (int ch = 0; ch < kChannels; ++ch) {
        if (ch == exclude) continue;
        const int vi = sChannel[ch].voice;
        const VoiceEntry& v = sVoice[vi];
        if (v.flags & 2) continue;
        if (v.priority > best) continue;
        if (v.priority < best || bestAge < Age(v)) {
            found = ch;
            bestAge = Age(ageOfChannelVoice ? sVoice[ch] : v);
            best = v.priority;
            *victim = vi;
        }
    }
    return found;
}

VoiceEntry* AllocVoice(int nch, int pri) {  // 0x3e7ca8
    int c1 = 0;
    while (c1 < kChannels && sChannel[c1].state != 0) ++c1;
    int victim1 = -1, victim2 = -1, other = -1;
    if (c1 == kChannels) {
        c1 = FindVictimChannel(pri, -1, false, &victim1);
        if (victim1 != -1) other = sVoice[victim1].ch[0] == c1 ? sVoice[victim1].ch[1] : sVoice[victim1].ch[0];
    }
    if (c1 >= kChannels) return nullptr;
    int c2 = -1;
    if (nch == 2) {
        c2 = other;
        if (c2 == -1) {
            c2 = 0;
            while (c2 < kChannels && (c2 == c1 || sChannel[c2].state != 0)) ++c2;
        }
        if (c2 == kChannels) {
            c2 = FindVictimChannel(pri, c1, true, &victim2);
            if (c2 == kChannels) return nullptr;
        }
    }
    int slot = 0;
    while (slot < kVoices && sVoice[slot].status != 0) ++slot;
    if (slot == kVoices) slot = victim2 != -1 ? victim2 : (victim1 != -1 ? victim1 : kVoices);
    if (slot >= kVoices) return nullptr;
    if (victim1 != -1 || victim2 != -1) {
        if (victim1 != -1) {
            if (victim2 != -1 && (sVoice[victim2].flags & 4)) {
                // Keep both channels of the stereo victim together. PAL 0x3e8010 reads before
                // the voice table for a reversed pair, aliasing channel zero. Imported stereo
                // effects must not take a channel that belongs to an unrelated voice.
                victim1 = -1;
                c1 = sVoice[victim2].ch[0] == c2 ? sVoice[victim2].ch[1] : sVoice[victim2].ch[0];
            }
            if (victim1 != -1) StompKillVoice(sVoice[victim1], false);
        }
        if (victim2 != -1) StompKillVoice(sVoice[victim2], false);
        FlushIOPCommand();
    }
    if (c1 != -1) SOUND_SetChannelRequested(c1);
    if (c2 != -1) SOUND_SetChannelRequested(c2);
    VoiceEntry& v = sVoice[slot];
    v.flags = nch == 2 ? 4 : 0;
    sChannel[c1] = ChannelEntry{1, uint8_t(slot)};
    v.ch[0] = int8_t(c1);
    v.ch[1] = int8_t(c2);
    if (c2 != -1) sChannel[c2] = ChannelEntry{1, uint8_t(slot)};
    v.status = 1;
    v.handle = ((v.handle + 0x100) & 0x7fffff00u) | uint32_t(slot);
    v.priority = int16_t(pri);
    v.allocTick = BOLTVBlankCount;
    v.sample = nullptr;
    v.stream = nullptr;
    return &v;
}
}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// Init and the loaders

// 0x3cfd18: the tables. (The original also starts the driver: SOUND_InitSPU, the stream table and buffers, the
// effect area after the 12 SPU stream buffers, the data stream for effect loads: here the mixer.)
void InitAudio() {
    if (MultistreamInitFlag) return;
    MultistreamInitFlag = true;
    ++BOLTMaxFiles;  // the data stream
    sMixer = std::make_unique<Mixer>();
    if (AudioReaderThread) sMixer->StartReader();
    sMixerShared.store(sMixer.get(), std::memory_order_release);
    sFileStreams.assign(size_t(BOLTMaxFiles + BOLTMaxStreams), 0);
    sFile.assign(size_t(BOLTMaxFiles + BOLTMaxStreams), FileStream{});
    for (auto& v : sVoice) v = VoiceEntry{};
    for (auto& c : sChannel) c = ChannelEntry{};
    std::memset(sKeyStatus, 0, sizeof sKeyStatus);
    std::memset(sStreamReady, 0, sizeof sStreamReady);
    sReportSeen = 0;
    sFirstSample = sLastSample = nullptr;
    sSampleBytes = 0;
    ActualDataFileStreams = 1;
    AllocFileStream(0);  // DataStream (the original loads effects through it; kept for the table's layout)
    BootLog("MMI::InitAudio: native mixer, %d voices; %d audio streams (%d reserved), decode-ahead 0x%x + 0x%x bytes "
            "of ADPCM per stream", kChannels, BOLTMaxStreams, NumAudioReserveStreams, BOLTStreamBufferSize,
            BOLTSPUBufferSize);
}

void ShutdownAudio() {
    sMixerShared.store(nullptr, std::memory_order_release);
    sMixer.reset();
    MultistreamInitFlag = false;
    for (auto& v : sVoice) v = VoiceEntry{};
    for (auto& c : sChannel) c = ChannelEntry{};
    sFile.clear();
    sFileStreams.clear();
    sFirstSample = sLastSample = nullptr;
    sSampleBytes = 0;
}

// 0x3e8998: the header, then the sound. The original allocates an effect id per channel and transfers the ADPCM
// into SPU memory; the importer keeps the blocks (engine/import/ps2/sound.h).
void InitAudioSample(BOLTLoadContext& c) {
    auto s = std::make_unique<AudioSample>();
    if (!sMixer || !ReadMemberVagInfo(c.lib, c.id, &s->info)) return;
    s->info.flags &= uint16_t(~kAudioStream);
    auto sound = std::make_shared<fsw::audio::SoundData>();
    if (!fsw::import::ps2::ImportVagSample(c.lib, s->info, sound.get())) {
        BootLog("MMI::InitAudioSample(0x%x): the sample does not read", c.id);
        return;
    }
    sSampleBytes += sound->Bytes();
    s->sound = std::move(sound);
    AudioSample* sp = s.release();
    c.member->data = sp;
    if (!sFirstSample) sFirstSample = sp;
    if (sLastSample) sLastSample->next = sp;
    sLastSample = sp;
}

// 0x3e8f20. (The original frees the effect ids and compacts SPU memory, FreeSampleInSPU / SOUND_SPUMemMove.)
void TermAudioSample(BOLTLoadContext& c) {
    auto* s = static_cast<AudioSample*>(c.member->data);
    if (!s) return;
    if (s->info.flags & kAudioStream) {
        TermAudioStream(c);
        return;
    }
    StopSampleIfPlaying(s);
    AudioSample* prev = nullptr;
    for (AudioSample* p = sFirstSample; p; prev = p, p = p->next) {
        if (p != s) continue;
        (prev ? prev->next : sFirstSample) = s->next;
        if (sLastSample == s) sLastSample = prev;
        break;
    }
    if (s->sound) sSampleBytes -= std::min(sSampleBytes, s->sound->Bytes());
    delete s;
    c.member->data = nullptr;
}

// 0x3e87b0
void InitAudioStream(BOLTLoadContext& c) {
    auto s = std::make_unique<AudioSample>();
    if (!ReadMemberVagInfo(c.lib, c.id, &s->info)) return;
    s->info.flags |= kAudioStream;
    s->lib = c.lib;
    c.member->data = s.release();
}

void TermAudioStream(BOLTLoadContext& c) {
    delete static_cast<AudioSample*>(c.member->data);
    c.member->data = nullptr;
}

const BOLTProcs& AudioBOLTProcs() {
    static BOLTProc load[BOLT_NumTypes], free[BOLT_NumTypes];
    static BOLTProcs procs;
    static bool init = false;
    if (!init) {
        init = true;
        std::copy(kDefaultLoadProcs, kDefaultLoadProcs + BOLT_NumTypes, load);
        std::copy(kDefaultFreeProcs, kDefaultFreeProcs + BOLT_NumTypes, free);
        load[BOLT_AudioSample] = InitAudioSample;
        free[BOLT_AudioSample] = TermAudioSample;
        load[BOLT_AudioStream] = InitAudioStream;
        free[BOLT_AudioStream] = TermAudioStream;
        procs = DefaultBOLTProcs();
        procs.load = load;
        procs.free = free;
    }
    return procs;
}

// ---------------------------------------------------------------------------------------------------------------
// Playing

// 0x3e91f8
int PlaySampleWithFlagsVolumeRatePriChain(AudioSample* sample, int flags, int rate, float volL, float volR,
                                          unsigned pri, void* chain) {
    if (!sample || !sMixer) return -1;
    const bool stereo = (sample->info.flags & kAudioStereo) != 0;
    const bool pan = (flags & 0x10) != 0;
    VoiceEntry* vp = AllocVoice(stereo ? 2 : 1, AudioSamplePriority != 0 ? int(pri) - 1 : int(pri));
    if (!vp) return -1;
    VoiceEntry& v = *vp;
    v.sample = sample;
    v.chain = chain;
    v.boost = 1.0f;
    if (flags & 8) v.flags |= 8;
    const float m = gAudioVolumes.master;
    const int16_t l = int16_t(int(volL * m * 16383.0f)), r = int16_t(int(volR * m * 16383.0f));
    if (!stereo) {
        v.vol[0] = l;
        v.vol[1] = r;
        v.vol[2] = v.vol[3] = 0;
    } else {
        v.flags |= 4;
        if (gAudioVolumes.stereoMode != 0 && !pan) {
            // the other stereo mode: each channel also to the other side
            v.vol[0] = l;
            v.vol[2] = r;
            v.flags |= 0x10;
            v.vol[1] = int16_t(int(gAudioVolumes.stereoL * m * 16383.0f));
            v.vol[3] = int16_t(int(gAudioVolumes.stereoR * m * 16383.0f));
        } else {
            // PAL XOverride at 0x742788 has zero cross gains for all four
            // pan modes. SetSampleAtten still tests the separate-volume bit.
            if (pan) v.flags |= 0x10;
            v.vol[0] = l;
            v.vol[2] = r;
            v.vol[1] = v.vol[3] = 0;
        }
    }
    v.rate = uint16_t(rate == 0 ? sample->info.rate : rate);
    v.status = 3;
    sChannel[v.ch[0]].state = 3;
    if (stereo) sChannel[v.ch[1]].state = 3;
    if (!(sample->info.flags & kAudioStream)) return int(v.handle);

    v.flags |= (flags & 1) ? 3 : 2;
    const int avail = ReturnAudioStreamsAvailable();
    int force = 0;
    if (avail < (stereo ? 2 : 1) && NumAudioReserveStreams != 0) {
        int n = 0;
        for (int i = BOLTMaxFiles; i < BOLTMaxFiles + BOLTMaxStreams; ++i) {
            const FileStream& f = sFile[size_t(i)];
            if (f.use) continue;
            n += AudioStreamPriority == 0 ? f.priority <= int(pri) : f.priority < int(pri);
        }
        force = stereo ? 2 : 1;
        if (n < force) return -1;  // (the voice stays requested without a stream; ProcessVoices frees it)
    }
    const uint32_t type = force ? 0x80000001u : 1u;
    FileStream* fs = AllocFileStream(type);
    bool childFailed = false;
    if (fs && stereo) {
        v.interleave16 = uint16_t(sample->info.interleave >> 4);
        FileStream* fs2 = AllocFileStream(type);
        if (!fs2) {
            childFailed = true;
        } else {
            fs2->priority = int8_t(pri);
            v.childStream = int8_t(sFile[size_t(sLastFileStream)].streamCh);
        }
    }
    if (force) ForceFreeAudioStreams(force, int(pri));
    if (!fs || childFailed) {
        VoiceChannelFree(v.ch[0]);
        if (stereo) VoiceChannelFree(v.ch[1]);
        return -1;
    }
    fs->flags = 0x80;
    fs->priority = int8_t(pri);
    fs->lib = sample->lib;  // (SOUND_SetFileInfo / SetFileOffsetAndPlaySize: the stream's file and play range)
    fs->offset = sample->info.dataOffset;
    fs->size = sample->info.size;
    v.stream = fs;
    return int(v.handle);
}

int PlaySample(AudioSample* sample) { return PlaySampleWithFlagsVolumeRatePriChain(sample, 0, 0, 1.0f, 1.0f, 0, nullptr); }

int GetHandleVoice(int handle) {  // 0x3e9878
    if (handle < 0) return -1;
    const int i = handle & 0xff;
    if (i >= kVoices || int(sVoice[i].handle) != handle || sVoice[i].status == 0) return -1;
    return i;
}

bool CheckSample(int handle) { return GetHandleVoice(handle) != -1; }

bool StopSample(int handle) {  // 0x3e9b50
    const int i = GetHandleVoice(handle);
    if (i == -1) return false;
    VoiceEntry& v = sVoice[i];
    if (v.status == 8) return false;
    if (v.status == 3) {
        if (v.flags & 2) {
            if (v.flags & 4) FreeFileStreamByAudioChannel(v.childStream);  // (and SOUND_FreeFileID)
            if (v.stream) FreeFileStream(v.stream);
        }
        FreeVoice(v);
    } else {
        v.status = 8;
    }
    v.handle |= 0x80000000u;
    return true;
}

bool SetSampleAtten(int handle, float l, float r) {  // 0x3e99b8
    const int i = GetHandleVoice(handle);
    if (i == -1 || !(-1.0f <= l && l <= 1.0f && -1.0f <= r && r <= 1.0f)) return false;
    VoiceEntry& v = sVoice[i];
    const float m = gAudioVolumes.master;
    v.directSet = 0;
    const int16_t vr = int16_t(uint16_t(int(r * m * 16383.0f)) & 0x7fff);
    const int16_t vl = int16_t(uint16_t(int(l * m * 16383.0f)) & 0x7fff);
    if (!(v.flags & 4)) {
        v.vol[0] = vl;
        v.vol[1] = vr;
        v.flags |= 0x20;
        return true;
    }
    if ((v.flags & 0x10) && !(uint16_t(v.vol[1] + 1) < 2 && uint16_t(v.vol[3] + 1) < 2)) return false;
    v.vol[0] = vl;
    v.vol[2] = vr;
    v.flags |= 0x20;
    return false;
}

void SetSampleRate(int handle, unsigned rate) {
    const int i = GetHandleVoice(handle);
    if (i < 0 || !rate || rate > 4 * 48000) return;
    VoiceEntry& v = sVoice[i];
    if (v.rate == rate) return;
    v.rate = rate;
    if (v.status == 4) {
        SOUND_SetChannelPitch(v.ch[0], uint16_t(Pitch(rate)));
        if (v.flags & 4) SOUND_SetChannelPitch(v.ch[1], uint16_t(Pitch(rate)));
    }
}

void SetSampleVolume(int handle, float vol) { SetSampleAtten(handle, vol, vol); }

bool SetSampleAttenDirect(int handle, int16_t l, int16_t r) {  // 0x3e9918
    const int i = GetHandleVoice(handle);
    if (i == -1) return false;
    VoiceEntry& v = sVoice[i];
    if (v.flags & 4) return false;
    v.flags |= 0x20;
    v.directSet = 1;
    v.direct[0] = l;
    v.direct[1] = r;
    SOUND_SetChannelVolume(v.ch[0], l, r, v.boost);
    return true;
}

bool SetSampleBoost(int handle, float boost) {
    const int i = GetHandleVoice(handle);
    if (i == -1 || !(1.0f <= boost && boost <= 2.0f)) return false;
    sVoice[i].boost = boost;
    return true;
}

bool PauseSample(int handle) {  // 0x3e9db0
    const int i = GetHandleVoice(handle);
    if (i == -1) return false;
    VoiceEntry& v = sVoice[i];
    if (v.status == 3) v.flags |= 0x40;
    else if (v.status != 8) v.status = 5;
    else return false;
    return true;
}

bool ResumeSample(int handle) {  // 0x3e9e30
    const int i = GetHandleVoice(handle);
    if (i == -1) return false;
    VoiceEntry& v = sVoice[i];
    if (v.status == 3) v.flags &= 0xbf;
    else if (v.status != 8) v.status = 7;
    else return false;
    return true;
}

int IsSamplePlaying(AudioSample* sample, bool stop) {  // 0x3e8e20
    int n = 0;
    for (int i = 0; i < kVoices; ++i) {
        VoiceEntry& v = sVoice[i];
        if (v.sample != sample) continue;
        switch (v.status) {
        case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 10: case 11:
            if (stop && int32_t(v.handle) >= 0) StopSample(int(v.handle));
            ++n;
            break;
        default: break;
        }
    }
    return n;
}

void StopSampleIfPlaying(AudioSample* sample) { IsSamplePlaying(sample, true); }

void StopAllSamples() {  // 0x3e9d20
    for (int i = 0; i < kVoices; ++i) {
        const uint8_t st = sVoice[i].status;
        if (st != 0 && st != 8 && st != 9) StopSample(int(sVoice[i].handle));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Per VBlank
namespace {
void IssueStop(VoiceEntry& v) {
    const int ch0 = v.ch[0], ch1 = v.ch[1];
    v.status = 9;
    if (!(v.flags & 2)) {
        SOUND_StopSound(ch0);
        if (v.flags & 4) SOUND_StopSound(ch1);
        return;
    }
    if (v.stream) SOUND_StopStream(ch0);
    SOUND_StopSound(ch0);
    if (v.flags & 4) {
        SOUND_StopStream(ch1);
        SOUND_StopSound(ch1);
    }
}

// 0x3e9eb0
void ProcessVoices() {
    for (int i = 0; i < kVoices; ++i) {
        VoiceEntry& v = sVoice[i];
        const uint8_t st = v.status;
        if (st == 0) continue;
        const uint8_t fl = v.flags;
        const int ch0 = v.ch[0], ch1 = v.ch[1];
        int16_t aL, aR, bL, bR;  // left channel L / R, right channel L / R
        if (v.directSet == 0 || (fl & 4)) {
            aL = v.vol[0];
            aR = v.vol[1];
            if (aR == -1 && (fl & 0x10)) aR = aL;
            bL = v.vol[2];
            bR = v.vol[3];
            if (bR == -1) bR = (fl & 0x10) ? bL : -1;
        } else {
            v.directSet = 0;
            aR = v.direct[1];
            v.vol[0] = v.direct[1];  // (as the original: the left volume takes the direct right one)
            aL = v.direct[0];
            v.vol[3] = 0;
            bL = 0;
            bR = 0;
        }
        if (st == 3) {
            const uint16_t pitch = (fl & 0x40) ? 0 : uint16_t(Pitch(v.rate));
            if (!(fl & 2)) {
                const bool once = !(fl & 8);
                SOUND_PlaySFXLoop(v.sample, 0, ch0, aL, aR, pitch, v.boost, once);
                if (fl & 4) SOUND_PlaySFXLoop(v.sample, 1, ch1, bR, bL, pitch, v.boost, once);
                v.status = 4;
            } else {
                FileStream* fs = v.stream;
                if (!fs) {
                    // (the original prints "attempting to start a stream with a NULL ptr": a stream play that found
                    // no free stream slot, PlaySampleWithFlagsVolumeRatePriChain's refusal by priority)
                    std::fprintf(stderr, "audio: VoiceEntry[%d] starting a stream without a FILESTREAM\n", i);
                    v.handle |= 0x80000000u;
                    for (auto& c : sChannel)
                        if (c.voice == i) c.state = 0;
                    v.status = 0;
                    continue;
                }
                // SOUND_PlayStream (+ SOUND_StreamDisableKeyOn with flag 1; stereo: SOUND_SetStreamParent_Int /
                // SetStreamChild_Int with the right channel's volumes R, L, and SOUND_SetMIBEndOffset, which ends the
                // stream after size / 2 bytes per channel: the importer's stream length)
                const bool stereo = (fl & 4) != 0;
                const uint32_t chBytes = uint32_t(BOLTStreamBufferSize) / (stereo ? 2u : 1u) + uint32_t(BOLTSPUBufferSize);
                fsw::audio::Mixer::StreamBuffering buf;
                buf.capacityFrames = fsw::import::ps2::AdpcmFrames(chBytes);
                buf.primeFrames = fsw::import::ps2::AdpcmFrames(uint32_t(BOLTSPUBufferSize));
#ifdef __vita__
                // Key-on fetches one sample. At maximum pitch each
                // output frame consumes up to four more before the next Feed.
                buf.incremental = buf.primeFrames > (Mixer::kOutputRate / 50) * 4;
#endif
                sKeyStatus[ch0] = 3;  // (SOUND_PlayStream: the channel requested, the stream not active yet)
                sStreamReady[ch0] = 0;
                auto source = v.sample->openStream ? v.sample->openStream(*v.sample)
                                                   : fsw::import::ps2::OpenVagStream(fs->lib, v.sample->info);
                if (!source) std::fprintf(stderr, "audio: VoiceEntry[%d]: the stream does not open\n", i);
                else
                    sMixer->PlayStream(ch0, stereo ? ch1 : -1, std::move(source), Params(aL, aR, pitch, v.boost),
                                       Params(bR, bL, pitch, v.boost), (fl & 8) != 0, (fl & 1) != 0, buf);
                v.status = (fl & 1) ? 10 : 4;
            }
            v.flags &= 0x9f;
            continue;
        }
        if (st == 0xb && (fl & 1) && v.stream && sStreamReady[ch0]) {  // SOUND_CheckStreamActive
            sMixer->ReleaseStreamStart(ch0);                             // SOUND_StreamAllowKeyOn
            v.status = 4;
        }
        if (st == 8) {
            IssueStop(v);
        } else {
            if (st == 5) {
                SOUND_SetChannelPitch(ch0, 0);
                if (fl & 4) SOUND_SetChannelPitch(ch1, 0);
                v.status = 6;
            } else if (st == 7 || (fl & 0x40)) {
                const uint16_t p = uint16_t(Pitch(v.rate));
                SOUND_SetChannelPitch(ch0, p);
                if (fl & 4) SOUND_SetChannelPitch(ch1, p);
                if (st == 7) v.status = 4;
            }
            if (fl & 0x20) {
                SOUND_SetChannelVolume(ch0, aL, aR, v.boost);
                if (fl & 4) SOUND_SetChannelVolume(ch1, bR, bL, v.boost);
            }
        }
        v.flags &= 0x9f;
    }
}

// 0x3ea608
void UpdateChannelStatus() {
    for (int ch = 0; ch < kChannels; ++ch) {
        ChannelEntry& ce = sChannel[ch];
        if (ce.state == 0) continue;
        const int ks = KeyStatus(ch);
        const int vi = ce.voice;
        VoiceEntry& v = sVoice[vi];
        if (ks == 0) {
            VoiceChannelFree(ch);
            if (v.status == 0 && (v.flags & 2)) TerminateAndReleaseStereoStream(v, false);
        } else if (ce.state < 4 && ks == 1) {
            ce.state = 4;
            if (v.status < 4) {
                int other = -1;
                if (v.ch[0] == ch) other = v.ch[1];
                else if (v.ch[1] == ch) other = v.ch[0];
                else continue;
                if (other == -1 || sChannel[other].state > 3) v.status = 4;
            }
        }
    }
}
}  // namespace

void AudioHousekeeping() {
    if (!sMixer) return;
    ProcessVoices();
    FlushIOPCommand();
    UpdateChannelStatus();
}

void IssueStops() {
    if (!sMixer) return;
    for (VoiceEntry& v : sVoice)
        if (v.status == 8) IssueStop(v);
}

void DrainStoppedSamples() {
    if (!sMixer) return;
    // mmiaStopAllSounds 0x161288 waits for two Bolt3DIdle passes.
    // Issue the stops, then collect completed channels. The native
    // mixer stops streams synchronously even without a device callback.
    AudioHousekeeping();
    AudioHousekeeping();
    sMixer->DropStopped();
    for (int ch = 0; ch < kChannels; ++ch) {
        const auto& channel = sChannel[ch];
        if (channel.state && sVoice[channel.voice].status == 9 && sMixer->VoiceStatus(ch) == Mixer::Free)
            sKeyStatus[ch] = 0;
    }
    UpdateChannelStatus();
}

}  // namespace MMI
