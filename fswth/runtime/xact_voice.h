#pragma once
// The voices behind XACT (xact.h): a software mixer with the abilities of the console's sound chip the game's banks
// use: Xbox ADPCM and PCM waves with loops, pitch, low pass filter with resonance, one peaking filter, two envelopes,
// two slow oscillators, eight output bins, submixes that place their sounds around the listener, and a room reverb.
// Values change every 32 samples, as on the chip.
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

#include "fswth/runtime/xact_stream.h"
#include "fswth/runtime/xbox_types.h"
#include "media/vag.h"

namespace fswth {

enum : int {
    XACT_BIN_FRONT_LEFT = 0,
    XACT_BIN_FRONT_RIGHT = 1,
    XACT_BIN_CENTER = 2,
    XACT_BIN_LFE = 3,
    XACT_BIN_BACK_LEFT = 4,
    XACT_BIN_BACK_RIGHT = 5,
    XACT_BIN_REVERB = 10,
    XACT_BIN_FX = 11,  // .. 30: effect sends; the game's radio filter
    XACT_BIN_SUBMIX = 31,
    XACT_BIN_COUNT = 32,
};

float XactVolumeToGain(int lVolume);
double XactPitchToRatio(int lPitch);  // the same bits everywhere: it decides when a sound ends
int XactGainToVolume(float fGain);

struct IXACTWaveBank;

uint32_t XactNewNumber();  // never given before

// What the game sets, with a number that is a new one whenever it really changes: what the mixer has worked out from it
// holds as long as the number is the same.
template <class T>
class XactSetting {
public:
    const T *operator->() const { return &_k; }
    const T &operator*() const { return _k; }
    uint32_t Number() const { return _dwNumber; }
    template <class F>
    void Change(F &&f) {
        const T kOld = _k;
        f(_k);
        if (std::memcmp(&kOld, &_k, sizeof _k))
            _dwNumber = XactNewNumber();
    }

private:
    T _k;
    uint32_t _dwNumber = XactNewNumber();
};

struct XactWave {
    static constexpr uint32_t SPU = 2;  // not in the original: the PlayStation 2's ADPCM
    uint32_t dwFormat = 0;  // bits 0..1 codec (0 PCM, 1 Xbox ADPCM, SPU), 2..4 channels, 5..30 rate, 31 sixteen bits
    uint32_t dwOffset = 0, dwSize = 0;
    uint32_t dwLoopStart = 0, dwLoopSize = 0;  // bytes; size 0: the whole wave
    uint32_t dwInterleave = 0;                 // SPU with two channels: so many bytes of one, then of the other

    int Channels() const { return dwFormat >> 2 & 7; }
    int Rate() const { return dwFormat >> 5 & 0x3ffffff; }
    bool IsAdpcm() const { return (dwFormat & 3) == 1; }
    bool IsSpu() const { return (dwFormat & 3) == SPU; }
    uint32_t BlockBytes() const { return uint32_t(Channels()) * (IsAdpcm() ? 36u : IsSpu() ? 16u : dwFormat >> 31 ? 2u : 1u); }
    uint32_t BlockFrames() const { return IsAdpcm() ? 64u : IsSpu() ? 28u : 1u; }
    // What has to be read of it: for the frames of `dwBytes`, all of it
    uint32_t StoredBytes(uint32_t dwBytes) const {
        const uint32_t dwBoth = 2 * dwInterleave;
        return dwBoth ? (dwBytes + dwBoth - 1) / dwBoth * dwBoth : dwBytes;
    }
    uint32_t StoredBytes() const { return StoredBytes(dwSize); }
    uint32_t Frames(uint32_t dwBytes) const { return dwBytes / BlockBytes() * BlockFrames(); }
    uint32_t UnitBytes() const { return IsSpu() && Channels() == 2 ? 2 * dwInterleave : BlockBytes(); }
    // Where the unit with this frame is
    uint32_t UnitAt(uint32_t dwFrame) const {
        if (IsAdpcm())
            return dwFrame / 64 * BlockBytes();
        if (!IsSpu())
            return dwFrame * BlockBytes();
        const uint32_t dwAt = dwFrame / 28 * BlockBytes();
        return Channels() == 2 ? dwAt / UnitBytes() * UnitBytes() : dwAt;
    }
    bool IsValid() const;
};

// Where a voice goes: the volume of each bin (-10000: not connected). A stereo voice's channels alternate over the list
// the bins were set with.
struct XactBins {
    std::array<int, XACT_BIN_COUNT> alVolume;
    std::array<uint8_t, XACT_BIN_COUNT> abChannel;
    XactBins() { Clear(); }
    void Clear();
    void Set(const _DSMIXBINVOLUMEPAIR *pPairs, uint32_t dwCount);  // replaces all
    void Add(uint32_t dwBin, int lVolume, int iChannel = 0);
};

struct XactPlace {  // of a source
    uint32_t dwMode = 0;  // 0 in the world, 1 relative to the listener, 2 off
    float afPosition[3] = {}, afVelocity[3] = {};
    _DSI3DL2BUFFER kSource = {0, 0, 0, 0, 0.0f, {0, 0.0f}, {0, 0.25f}};
};

struct XactDistances {  // how a sound fades with the distance
    float fMinDistance = 1.0f, fMaxDistance = 1e9f, fDistanceFactor = 1.0f, fRolloffFactor = 1.0f, fDopplerFactor = 1.0f;
};

struct XactListener {
    float afPosition[3] = {}, afVelocity[3] = {};
    float afFront[3] = {0.0f, 0.0f, 1.0f}, afTop[3] = {0.0f, 1.0f, 0.0f};
};

struct XactEnvelope {  // times in units of 512 samples, sustain 0..255
    bool bOn = false;
    int iDelay = 0, iAttack = 0, iHold = 0, iDecay = 0, iRelease = 0, iSustain = 255;
};

struct XactOscillator {
    int iDelay = 0, iDelta = 0;
    int iPitch = 0, iFilter = 0, iAmplitude = 0;
};

// How much of each of a sound's two channels goes to each of the mixer's outputs
struct XactWays {
    enum : int {
        LEFT,
        RIGHT,
        BOTH,    // as loud in both
        REVERB,
        SUBMIX,  // a voice's source: a placed one has one channel
        SUBMIX_2,
        OUTPUTS,
        COUNT = 2 * OUTPUTS,  // [2 * output + channel]
    };
    std::array<float, COUNT> afTarget{}, afNow{};
    uint32_t dwTarget = 0, dwNow = 0;  // which of them are not 0
    bool bSteady = false;              // no longer on the way from one to the other
    void Set(const std::array<float, COUNT> &afGains, float fGain);  // where to go from now on
    void Jump(bool bFromSilence);      // the first time: there at once, or from nothing
};

// y[n] = x[n] + fBack * (y[n - 1] - x[n])
struct XactLowPass {
    float fBack = 0.0f;
    std::array<float, 4> afLast{};  // the last samples behind it
};

// A source of the game: the sounds attached to it are added up here and then placed.
struct XactSubmix {
    bool b3D = false;
    int lVolume = 0, lPitch = 0;
    XactSetting<XactBins> kBins;
    XactSetting<XactPlace> kPlace;
    alignas(16) std::array<float, 32> afBuffer[2] = {};  // placed: only the first
    int nVoices = 0;  // attached sounds
    bool bUsed = false;

    // The mixer's: worked out from the settings with these numbers
    uint32_t dwPlace = 0, dwListener = 0, dwBins = 0;
    int lWaysVolume = 0;
    bool bWays = false;
    XactWays kWays;
    int alFilter[2] = {1, 1};  // the volume of the ears' last filters
    XactLowPass akEar[2];
};

class XactVoice {
public:
    // Settings, from the track's events
    int lVolume = 0, lPitch = 0;
    XactSetting<XactBins> kBins;
    int iFilterFrequency = 0, iFilterResonance = 0;  // the chip's values: log2(f) * 4096, gain
    bool bLowPass = false, bPeaking = false;
    float fPeakFrequency = 0.0f, fPeakGain = 0.0f;
    int iPeakQ = 0;
    XactEnvelope kAmplitude, kFilterEnvelope;
    int iEnvelopePitch = 0, iEnvelopeFilter = 0;
    XactOscillator kOscillator, kVibrato;
    XactSetting<XactDistances> kDistances;
    // The wave has ended: may call SetWave(.., bContinue) and return true to play on without a gap.
    std::function<bool()> pfnPassEnd;
    std::shared_ptr<XactSubmix> pSubmix;
    const void *pSound = nullptr;  // whose voice it is: streamed ones of the same sound stay together
    bool bEndless = false;         // waits for the disc however long it takes

    ~XactVoice() { SetSubmix(nullptr); }
    void SetSubmix(std::shared_ptr<XactSubmix> pTarget);
    // pBank null: the wave is in memory at pData.
    void SetWave(IXACTWaveBank *pBank, int iWave, const XactWave &kWave, const uint8_t *pData, uint32_t dwStartFrame,
                 int iLoops, bool bContinue = false);
    // This streamed wave may follow without a gap: its beginning is read, too, and what is read of it stays until the
    // next SetWave that doesn't continue
    void Expect(IXACTWaveBank &kBank, const XactWave &kNext);
    void EndPass();  // skips the rest of the wave
    void Play();
    void SetPaused(bool b) { bPaused = b; }
    void Rewind(int iLoops);       // the next Play starts the wave again
    void RestartPass(int iLoops);  // for pfnPassEnd: the same wave again
    void Stop(bool bEnvelope);
    void ExitLoop() { iLoopsLeft = 0; }
    bool IsPlaying() const { return bPlaying; }
    bool IsAudible() const { return bPlaying && !bPaused; }
    bool IsStreamed() const { return pStream != nullptr; }
    bool IsReady() const;          // what comes next of a streamed wave is read
    void ReadAhead();
    uint32_t FramesPlayed() const { return dwFramesPlayed; }

private:
    friend class XactMixer;
    static constexpr int HISTORY = 4, WAVE = HISTORY + 4 * 32 + 8;  // floats of a channel for one frame of the mixer
    int Fetch(float (*paafWave)[WAVE], int nCount, bool &bRight);
    const uint8_t *Stored(uint32_t dwAt);
    // The frames that come next; bLoops: and then the loop from its start
    struct Way {
        uint32_t dwFrom, dwTo;
        bool bLoops;
    };
    Way Ahead() const;
    XactWave kWave;
    const uint8_t *pWaveData = nullptr;
    std::shared_ptr<XactStream> pStream;  // or it is read while it plays
    static constexpr size_t MOST_STREAMS = 16;  // (the lists of the game have 8 waves at most)
    std::vector<std::shared_ptr<XactStream>> kStreams;  // of the waves that may follow each other, this one's as well
    const std::shared_ptr<XactStream> &StreamOf(IXACTWaveBank &kBank, const XactWave &k);
    uint32_t dwFrame = 0, dwEnd = 0, dwLoopStart = 0, dwLoopEnd = 0;
    int iLoopsLeft = 0;  // -1: for ever
    uint32_t dwBlock = ~0u;
    std::array<short, 128 + 8> asBlock;  // (it is read by fours)
    MMI::SpuAdpcm akSpu[2];  // goes on over a loop, as in the chip
    bool bPlaying = false, bPaused = false, bReleasing = false, bEnded = false;
    bool bLate = false;       // what comes next isn't read yet
    uint32_t dwWaiting = 0;   // so many frames of the mixer it has waited for it
    float aafHistory[2][HISTORY] = {};  // of a channel, the last frame of the wave behind the others
    uint64_t qwPosition = 0;  // 32.32, beyond the newest frame but two of aafHistory
    int iAmplitudePhase = 0, iAmplitudeCount = 0, iFilterPhase = 0, iFilterCount = 0;
    float fAmplitudeLevel = 0.0f, fFilterLevel = 0.0f;
    uint32_t dwOscillatorTime = 0;
    float afLow[2] = {}, afBand[2] = {}, afPeak[2][2] = {};
    uint32_t dwFramesPlayed = 0;

    // Worked out from the settings with these numbers
    uint32_t dwPlace = 0, dwListener = 0, dwDistances = 0, dwBins = 0;
    double fDoppler = 1.0;
    float fDistanceGain = 1.0f;  // and its volume
    int lDistanceVolume = 0, lReverbVolume = 0;
    int lStepPitch = 0, iStepRate = 0;
    uint64_t qwStep = 0;  // 32.32: so far a sample goes on in the wave
    int lGainVolume = INT32_MIN, nWaysChannels = 0;
    float fVolumeGain = 0.0f, fWaysGain = 0.0f;
    bool bGains = false;
    std::array<float, XactWays::COUNT> afGain{};  // by the bins alone
    XactWays kWays;
    static constexpr float NONE = std::numeric_limits<float>::quiet_NaN();
    struct {
        float fPitch = NONE, f = 0.0f;  // the low pass
        float fFrequency = NONE;        // the peaking filter
        int iQ = 0;
        float a1 = 0.0f, a2 = 0.0f, b0 = 0.0f;
    } kFilter;
};

class XactMixer {
public:
    static constexpr int FRAME = 32;
    XactMixer();
    ~XactMixer();
    void Add(XactVoice *pVoice);
    void Remove(XactVoice *pVoice);
    void SetReverb(const _DSI3DL2LISTENER &kListener);
    void RenderFrame(int16_t *pStereo);  // FRAME stereo frames
    XactSetting<XactListener> kListener;
    int VoiceCount() const { return int(kVoices.size()); }
    // How often the disc was too late for a voice that played already, how often a voice was given up, the longest wait
    // in frames of the mixer
    struct Waits {
        uint32_t dwLate = 0, dwLeftOut = 0, dwLongest = 0;
    } kWaits;

private:
    struct Reverb;
    void RenderVoice(XactVoice &kVoice);
    void RenderSubmix(XactSubmix &kSubmix);
    void Mix(XactWays &kWays, const float (*paafIn)[FRAME], XactSubmix *pSubmix);
    std::vector<XactVoice *> kVoices;
    std::vector<XactSubmix *> kSubmixes;  // the ones used in this frame
    std::vector<const void *> kWaiting;   // sounds that wait for the disc
    alignas(16) float aafOutput[XactWays::SUBMIX][FRAME] = {};
    bool bReverbUsed = false;
    std::unique_ptr<Reverb> pReverb;
};

}  // namespace fswth
