#pragma once
// XACT for Ten Hammers: the engine, banks, cues and sources the game's sound classes use (the original links Microsoft's
// December 2003 library). The behaviour follows that library: variations, tracks with timed events, parameter curves,
// variable driven transitions, categories, notifications. Left out because no bank of the game uses them: sound layers,
// transition sounds, transitions that wait for a marker, WMA play lists. Voices are mixed by our own software mixer
// (xact_voice.h) instead of the console's sound chip.
//
// Time: everything runs on the clock of the rendered samples. Render() advances it and runs the events that are due;
// DoWork() (once a frame, as in the original) starts, stops and releases.
//
// Threads: Render() holds the engine's lock for 32 samples at a time and lets a waiting thread go first in between. Every
// other use of the engine and of what belongs to it holds Lock(), except what is meant for a game that doesn't wait:
// Post(), IXACTSoundSource::IsIdle(), StreamsInUse(), HasNotification().
//
// Volumes are in 1/100 dB (0 = full, -10000 = silent), pitches in 1/4096 octave.
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/runtime/xact_voice.h"

namespace fswth {

enum : uint32_t {
    XACT_FLAG_AUTORELEASE = 0x1,     // Play, Prepare: the cue goes with its last sound
    XACT_FLAG_STOP_IMMEDIATE = 0x2,  // Stop: no release envelopes, no transition to the end
    XACT_FLAG_PLAY_PREPARED = 0x4,   // Play: the cue was made by Prepare
    XACT_FLAG_PREPARE = 0x8,         // made, but does not start
    XACT_FLAG_PIN_VARIATION = 0x10,
    XACT_FLAG_CROSSFADE_IN = 0x20,
    XACT_FLAG_CROSSFADE_OUT = 0x40,
};

enum : uint32_t { XACT_CATEGORY_ALL = 0xff, XACT_INDEX_NONE = 0xffff };

enum XACT_NOTIFICATION {
    XACT_NOTIFICATION_START = 0,
    XACT_NOTIFICATION_STOP = 1,
    XACT_NOTIFICATION_MARKER = 2,
    XACT_NOTIFICATION_ACTIVATED = 4,
    XACT_NOTIFICATION_MAX = 5,
};

struct XactNotification {
    XACT_NOTIFICATION eType;
    IXACTSoundCue *pSoundCue;  // may be released already: only for comparisons
    uint32_t dwCueIndex;
    uint32_t dwData;  // the marker's number
};

struct IXACTWaveBank {
    ~IXACTWaveBank();
    IXACTEngine *pEngine = nullptr;
    std::string strName;
    std::vector<XactWave> kWaves;
    std::vector<uint8_t> kData;      // the wave data, or empty: it is read from the source while it plays
    const uint8_t *pData = nullptr;  // the same, or the data the bank was registered with
    std::shared_ptr<XactSource> pSource;
    int64_t lDataOffset = 0;

    bool IsStreamed() const { return pSource != nullptr; }
    void Release();
};

struct IXACTSoundSource {
    explicit IXACTSoundSource(IXACTEngine *pEngine, bool b3D);
    IXACTEngine *pEngine;
    std::shared_ptr<XactSubmix> pSubmix;  // the voices keep it until they are done
    std::atomic<int> nSounds = 0;         // attached ones
    std::atomic<uint32_t> dwRefCount = 1;

    // 0 in the world, 1 relative to the listener, 2 off
    void Set3DMode(uint32_t dwMode) { pSubmix->kPlace.Change([&](XactPlace &k) { k.dwMode = dwMode; }); }
    void SetPosition(float x, float y, float z);
    void SetVelocity(float x, float y, float z);
    void StopCues();  // at once
    void SetI3DL2Source(const _DSI3DL2BUFFER &kSource) { pSubmix->kPlace.Change([&](XactPlace &k) { k.kSource = kSource; }); }
    void SetVolume(int lVolume) { pSubmix->lVolume = lVolume; }
    void SetPitch(int lPitch) { pSubmix->lPitch = lPitch; }
    void SetMixBins(const _DSMIXBINS &kBins);
    void SetMixBinVolumes(const _DSMIXBINS &kBins);
    bool IsPlaying() const { return nSounds > 0; }
    bool IsIdle() const { return dwRefCount < 2 && !IsPlaying(); }  // nobody else holds it
    uint32_t AddRef() { return ++dwRefCount; }
    uint32_t Release();
};

class XactSound;  // a sound of a cue with its tracks (the library's CSoundCue)

struct IXACTSoundBank {
    ~IXACTSoundBank();
    IXACTEngine *pEngine = nullptr;
    std::vector<uint8_t> kData;  // the whole file; the choices of the variation lists are kept in it as in the original
    std::string strName;
    std::vector<IXACTWaveBank *> kWaveBanks;  // found when first used
    std::vector<IXACTSoundCue *> kCues;

    uint32_t CueCount() const;
    const char *CueName(uint32_t dwCueIndex) const;
    // pfSoundVariation: the "_SoundVariation" parameter, for lists chosen by it
    bool Prepare(uint32_t dwCueIndex, uint32_t dwFlags, IXACTSoundCue **ppCue, const float *pfSoundVariation = nullptr);
    bool Play(uint32_t dwCueIndex, IXACTSoundSource *pSource, uint32_t dwFlags, IXACTSoundCue **ppCue);
    bool Play(IXACTSoundCue *pPrepared, IXACTSoundSource *pSource, uint32_t dwFlags);
    // pCue null: every cue of that index; index 0xffffffff: every cue
    void Stop(uint32_t dwCueIndex, uint32_t dwFlags, IXACTSoundCue *pCue = nullptr);

    struct CueProperties {
        uint32_t dwSoundIndex = XACT_INDEX_NONE;
        uint32_t dwLength = 0;  // ms; 0xffffffff: endless
        uint32_t dwLoopCount = 0;
        uint32_t dwLayer = 0xff, dwCategory = 0xff;
    };
    bool GetSoundCueProperties(uint32_t dwCueIndex, CueProperties &kProperties);
    void Release();

    // The file (little endian; see engine/import/xbox/xact.h)
    uint32_t U32(size_t nAt) const;
    uint16_t U16(size_t nAt) const;
    int16_t S16(size_t nAt) const { return int16_t(U16(nAt)); }
    uint8_t U8(size_t nAt) const { return nAt < kData.size() ? kData[nAt] : uint8_t(0); }
    float F32(size_t nAt) const;
    void SetU32(size_t nAt, uint32_t dwValue);
    size_t CueAt(uint32_t dwCueIndex) const { return 56 + 20 * size_t(dwCueIndex); }
    size_t SoundAt(uint32_t dwSoundIndex) const { return CueAt(CueCount() + dwSoundIndex); }
    IXACTWaveBank *GetWaveBank(uint32_t dwIndex);
    // The entry (offset in the file) chosen from a variation list, 0: none
    size_t SelectVariation(size_t nTable, uint32_t dwFlags, float fWeight);
    const XactWave *GetWave(uint32_t dwBankIndex, uint32_t dwWaveIndex, IXACTWaveBank **ppBank = nullptr);
    // Milliseconds; 0xffffffff: endless
    struct TrackLength {
        uint32_t dwPass = 0, dwTotal = 0;  // one pass, all passes
        uint32_t dwPlayTime = 0;           // when its wave starts
    };
    bool GetTrackLength(uint32_t dwSoundIndex, uint32_t dwTrack, TrackLength &kLength);
};

struct IXACTSoundCue {
    IXACTSoundBank *pBank = nullptr;
    uint32_t dwCueIndex = 0;
    IXACTSoundSource *pSource = nullptr;
    XactSound *pPlaying = nullptr, *pNext = nullptr;
    uint32_t dwRefCount = 1;
    uint32_t dwVariable = 0;
    uint16_t wLastVariation = 0xffff, wLastTransition = 0xffff;
    bool abRegistered[XACT_NOTIFICATION_MAX] = {};
    bool bPlayed = false, bActivated = false, bStopped = false;  // signalled
    bool bAutoRelease = false, bStopping = false;
    bool bAdvance = false, bAdvanceWhenReady = false, bFromPlaying = false, bToNext = false;
    bool bVariableChanged = false, bStopAfterTransition = false;

    bool IsInteractive() const;  // its sounds are chosen by a variable while it plays
    bool Initialize(IXACTSoundBank *pSoundBank, uint32_t dwIndex);
    bool Start(uint32_t dwFlags);
    bool Activate();
    void AttachSource(IXACTSoundSource *pSoundSource);
    void Stop(uint32_t dwFlags);
    void SetParameter(const char *pszName, float fValue);
    void RegisterNotification(XACT_NOTIFICATION eType) { abRegistered[eType] = true; }
    void DoWork();
    uint32_t AddRef() { return ++dwRefCount; }
    uint32_t Release();

    size_t TransitionAt(uint32_t dwIndex) const;
    XactSound *CreateSound(uint32_t dwSoundIndex);
    uint16_t GetTransitionDestination(uint16_t wValue, bool bLinger) const;
    uint16_t GetTransitionTableIndex(uint16_t wVariation) const;
    bool PrepareTransition(uint16_t wVariation, uint16_t wTransition, bool bPlaying);
    void ScheduleTransition(uint32_t dwTime);
    bool ProcessVariables();
    bool TransitionToStop();
    void PlayNext(bool bFrom, bool bTo);
    void SoundActivated(XactSound *pSound);
    void SoundStopped(XactSound *pSound);
    void Signal(XACT_NOTIFICATION eType, uint32_t dwData = 0);
};

struct XactEvent;

struct IXACTEngine {
    struct Parameters {
        uint32_t dwMax2DVoices = 188, dwMax3DVoices = 32, dwMaxStreams = 32, dwMaxNotifications = 256;
        uint32_t dwLookahead = 0;  // ms
    };
    explicit IXACTEngine(const Parameters &kParameters);
    ~IXACTEngine();
    IXACTEngine(const IXACTEngine &) = delete;
    IXACTEngine &operator=(const IXACTEngine &) = delete;

    std::unique_lock<std::recursive_mutex> Lock();
    // f() under the lock, after at most 32 samples and before anything that is done under a Lock() taken later: for the
    // many small changes that need no answer.
    template <typename F>
    void Post(const F &f) {
        static_assert(std::is_trivially_copyable_v<F> && sizeof(F) <= sizeof(Order::ab) && alignof(F) <= 8);
        Order k;
        new (k.ab) F(f);
        k.pfn = [](const void *p) { (*static_cast<const F *>(p))(); };
        const std::lock_guard kLock(kOrderMutex);
        kOrders.push_back(k);
        bOrders = true;
    }
    // From now on a thread reads the streamed waves (xact_stream.h): for a sound device, where time goes on by itself
    void ReadInBackground();

    // pData stays the caller's and must live as long as the bank.
    IXACTWaveBank *RegisterWaveBank(const uint8_t *pData, size_t nSize);
    // Streamed, or read into memory when !bStreamed. The bank owns pFile.
    IXACTWaveBank *RegisterWaveBank(std::FILE *pFile, int64_t lOffset, bool bStreamed);
    // Of waves the caller has found: in kData, or in pFile, which the bank then owns
    IXACTWaveBank *RegisterWaves(const char *pszName, std::vector<XactWave> kWaves, std::vector<uint8_t> kData, std::FILE *pFile);
    IXACTSoundBank *CreateSoundBank(const uint8_t *pData, size_t nSize);
    IXACTSoundSource *CreateSoundSource(bool b3D) { return new IXACTSoundSource(this, b3D); }

    void SetListenerPosition(float x, float y, float z);
    void SetListenerVelocity(float x, float y, float z);
    void SetListenerOrientation(const float afFront[3], const float afTop[3]);
    void SetI3DL2Listener(const _DSI3DL2LISTENER &kListener) { kMixer.SetReverb(kListener); }
    void SetCategoryVolume(uint32_t dwCategory, int lVolume);
    int GetCategoryVolume(uint32_t dwCategory) const;
    void GlobalPause(uint32_t dwCategory, bool bPause);
    void SetVariable(uint32_t dwVariable, uint16_t wValue);
    void StopAllCues();
    bool GetNotification(XactNotification &kNotification);
    bool HasNotification() const { return nNotifications != 0; }
    void DoWork();

    // 48 kHz stereo; advances the engine's time
    void Render(int16_t *pStereo, size_t nFrames);
    uint32_t StreamsInUse() const { return nStreams; }
    uint64_t Now() const { return qwFrames; }  // in frames of 1/48000 s
    uint32_t NowMs() const { return uint32_t(qwFrames / 48); }
    // 0 .. dwRange - 1, from the engine's own numbers: sound never moves the game's random numbers
    uint32_t Rand(uint32_t dwRange);
    void Seed(uint32_t dwSeed) { dwRandom = dwSeed; }

    // Reports what happens, for tests and for comparisons with the original
    std::function<void(const char *pszWhat, const IXACTSoundCue *pCue, uint32_t dwSoundIndex)> pfnLog;

    Parameters kParameters;
    XactMixer kMixer;
    std::vector<IXACTWaveBank *> kWaveBanks;
    std::vector<IXACTSoundBank *> kSoundBanks;
    std::vector<IXACTSoundCue *> kCues;      // started ones
    std::vector<XactSound *> kActiveSounds;  // in the order they were started
    std::vector<XactNotification> kNotifications;
    std::atomic<uint32_t> nNotifications = 0;  // how many
    std::atomic<uint32_t> nStreams = 0;        // voices that read from the disc
    std::unique_ptr<XactReader> pReader;
    int alCategoryVolume[256];
    uint16_t awVariables[32] = {};
    uint64_t qwFrames = 0;
    uint32_t dwRandom = 1;

    // The sequencer
    struct EventOrder {
        bool operator()(const XactEvent *a, const XactEvent *b) const;
    };
    std::set<XactEvent *, EventOrder> kQueue;
    uint64_t qwEventOrder = 0;
    bool bDispatching = false;
    void Enqueue(XactEvent *pEvent);
    void Dispatch();  // the events that are due

    // Finished ones stay until the next DoWork, for the loops that are walking over them.
    void Bury(XactSound *pSound);
    void Bury(IXACTSoundCue *pCue);

private:
    std::recursive_mutex kMutex;
    std::mutex kTurn;  // whoever waits for kMutex has it, so that the next one waits here
    struct Order {
        void (*pfn)(const void *);
        alignas(8) unsigned char ab[56];
    };
    std::vector<Order> kOrders, kOrdersNow;  // new ones; the ones that are being done, under kMutex
    std::mutex kOrderMutex;                  // of kOrders
    std::atomic<bool> bOrders = false;
    void DoOrders();
    void ClearGraves();
    std::vector<std::unique_ptr<XactSound>> kDeadSounds;
    std::vector<std::unique_ptr<IXACTSoundCue>> kDeadCues;
    int16_t asBlock[2 * XactMixer::FRAME] = {};
    size_t nBlockLeft = 0;  // frames of asBlock not handed out yet
};

}  // namespace fswth
