#include "fswth/runtime/xact.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "import/xbox/xact.h"

namespace fswth {

namespace {
constexpr uint32_t ENDLESS = 0xffffffff;
constexpr uint32_t FRAMES_PER_MS = 48;

enum XactEventType : uint8_t {
    EVENT_PLAY = 0,
    EVENT_PLAY_VARIED = 1,  // with a random pitch, volume and delay
    EVENT_STOP = 2,
    EVENT_STOP_ENVELOPE = 3,
    EVENT_PITCH = 4,
    EVENT_VOLUME = 5,
    EVENT_CROSSFADE = 6,
    EVENT_LOW_PASS = 7,
    EVENT_PITCH_LFO = 8,
    EVENT_MULTI_LFO = 9,
    EVENT_AMPLITUDE_ENVELOPE = 10,
    EVENT_FILTER_ENVELOPE = 11,
    EVENT_LOOP_START = 12,
    EVENT_LOOP_END = 13,
    EVENT_MARKER = 14,
    EVENT_SET_MIX_BINS = 16,
    EVENT_LISTENER = 17,
    EVENT_MIX_BIN_PAN = 18,
};

enum : uint8_t {
    EVENT_FLAG_RUNTIME = 1,      // made by the engine
    EVENT_FLAG_VARIATION = 4,    // the wave is chosen from a list, the value from a range
    EVENT_FLAG_IMMEDIATE = 8,    // with the track's start
    EVENT_FLAG_RELATIVE = 0x10,  // added to the value there is
    EVENT_FLAG_RECURRING = 0x20,
    EVENT_FLAG_NEW_WAVE = 0x40,  // another wave of the list for every pass
};

enum : uint8_t {
    SOUND_3D = 1,
    SOUND_NO_HEADROOM = 2,
    SOUND_PARAMETRIC_EQ = 4,
    SOUND_DIRECT = 8,             // one wave, no tracks
    SOUND_DIRECT_VARIATION = 16,  // one wave of a list
    SOUND_LINGER = 32,            // stays while the variable is in its range
};

enum : uint16_t { CUE_INTERACTIVE = 8 };

enum : uint16_t {  // of a transition
    TRANSITION_FROM = 0xf,        // 0 at once, 4 at the end of the loop, 8 at the end of the sound
    TRANSITION_CROSSFADE = 0x10,
    TRANSITION_TO = 0x780,        // 0x200 the first marker in a range, 0x400 a marker chosen by chance
};

uint32_t Read32(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t Read16(const uint8_t *p) { return uint16_t(p[0] | p[1] << 8); }

uint32_t BytesToMs(uint32_t dwBytes, const XactWave &kWave) {
    return uint32_t(uint64_t(kWave.Frames(dwBytes)) * 1000 / uint32_t(kWave.Rate()));
}

short PickBetween(IXACTEngine &kEngine, short sLow, short sHigh) {
    if (sLow == sHigh)
        return sLow;
    return short(std::min(sLow, sHigh) + int(kEngine.Rand(uint32_t(std::abs(int(sHigh) - int(sLow))))));
}

float VolumeToLinear(int lVolume) { return std::pow(10.0f, float(lVolume) / 2000.0f); }
int LinearToVolume(float f) { return f <= 0.0f ? -10000 : std::clamp(int(2000.0f * std::log10(f)), -10000, 0); }
}  // namespace

struct XactEvent {
    XactSound *pSound = nullptr;
    int iTrack = 0;
    uint64_t qwTime = 0, qwOrder = 0;
    uint8_t bType = EVENT_PLAY, bFlags = 0;
    uint16_t wLoopCount = 0;  // the wave's loops, the steps of a recurring event
    uint32_t dwTime = 0;      // ms from the track's start
    uint8_t abData[56] = {};
    uint16_t wStep = 0;
    short sStart = 0;
    bool bQueued = false;
    bool bTransition = false;  // a marker the engine set to change the sound

    uint32_t U32(size_t nAt) const { return Read32(abData + nAt); }
    uint16_t U16(size_t nAt) const { return Read16(abData + nAt); }
    short S16(size_t nAt) const { return short(U16(nAt)); }
    void Set16(size_t nAt, int iValue) {
        abData[nAt] = uint8_t(iValue);
        abData[nAt + 1] = uint8_t(iValue >> 8);
    }
    uint32_t Duration() const { return U32(4) >> 8; }
};

// A sound of a cue: its tracks and their events (the library's CSoundCue).
class XactSound {
public:
    enum State { INITIALISED = 1, PLAYING = 2, CROSSFADING = 3, PREPARED = 5, PAUSED = 6, STOPPING = 7, DONE = 8 };

    XactSound(IXACTSoundCue *pCue, uint32_t dwSoundIndex);
    ~XactSound();
    bool Prepare(uint32_t dwNewFlags);
    bool Activate();
    void AttachSource(IXACTSoundSource *pNewSource);
    void Stop(uint32_t dwNewFlags);
    void Pause(bool bPause);
    void DoWork();
    void Leave();  // gives back the source and the cue, then waits for its deletion
    void StartCrossfade();
    void SetParameter(const char *pszName, float fValue);
    void Set3DProperties();
    void UpdateVolume();
    bool DispatchEvent(XactEvent *pEvent);  // true: the event comes again
    bool AddRuntimeEvent(const XactEvent &kTemplate, int iTrack);
    uint32_t GetMarkerTime(uint32_t dwLow, uint32_t dwHigh) const;
    bool GetNextLoopEnd(uint32_t &dwTime);
    void StopStreamsOf(const IXACTWaveBank *pBank);
    uint8_t Category() const { return kBank.U8(nEntry + 10); }
    uint8_t Flags() const { return kBank.U8(nEntry + 11); }

    struct Track {
        size_t nEvents = 0;  // the first one in the file; 0: a direct sound
        uint32_t dwEventCount = 0;
        XactVoice kVoice;
        bool bVoice = false, bStream = false;  // bStream: counted in nStreams
        IXACTWaveBank *pWaveBank = nullptr;
        size_t nWaveList = 0;  // for EVENT_FLAG_NEW_WAVE
        uint32_t dwNextEvent = 0, dwLoopStartEvent = 0;
        size_t nNextEvent = 0, nLoopStartEvent = 0;
        uint32_t dwLoopCount = 0;  // passes left; 0xffff: for ever
        int iWaveLoops = 0;
        uint64_t qwStart = 0;
        uint32_t dwStartOffset = 0;  // ms the sound starts into its first pass
        int lVolume = 0, lPitch = 0, lFrequency = 0, lResonance = 0;     // from events
        int lSliderVolume = 0, lSliderPitch = 0, lSliderFrequency = 0;  // from variables
        std::vector<_DSMIXBINVOLUMEPAIR> kCustomBins;
        std::vector<std::unique_ptr<XactEvent>> kEvents;
        bool bPaused = true;
        bool bLooping = false;       // has a loop start event and passes left
        bool bLoopEndSent = false;   // no more events until the loop's end
        bool bLoopEndPending = false;
        bool bRestarted = false;     // the wave of this pass is over
        bool bPlayed = false;        // the voice was started
        bool bStopHandled = false, bDone = false;
        bool bSkipPlay = false;      // the start offset is behind the wave
    };

    IXACTSoundCue *pCue;
    IXACTSoundBank &kBank;
    IXACTEngine &kEngine;
    uint32_t dwSoundIndex;
    size_t nEntry;
    IXACTSoundSource *pSource = nullptr;
    std::vector<std::unique_ptr<Track>> kTracks;
    int iState = INITIALISED;
    uint32_t dwFlags = 0;
    bool bReady = false, bStartSent = false;
    uint32_t dwStartTime = 0;      // ms: where to start in the sound
    uint32_t dwTimeActivated = 0;  // ms
    uint32_t dwTotalTimePaused = 0;
    uint64_t qwPaused = 0;
    float fWaveVariation = 1.0f;

private:
    bool SetState(int iNewState);
    size_t FindEvent(const Track &t, int iLow, int iHigh) const;
    bool PreparePlay(int iTrack, size_t nEvent);
    bool SetWave(Track &t, uint32_t dwWaveBank, uint32_t dwWave, uint32_t dwFrame, bool bContinue);
    void ExpectWaves(Track &t);
    void SetStartingOffset(int iTrack, const XactWave &kWave, uint32_t &dwFrame);
    bool OnPassEnd(int iTrack);
    void HandleLoopEnd(Track &t);
    void ScheduleEvents();
    XactEvent ReadEvent(size_t nAt) const;
    bool Submit(std::unique_ptr<XactEvent> pEvent);
    void FreeEvent(XactEvent *pEvent);
    void FreeTrack(Track &t);
    void CountStream(Track &t);
    void UpdateTrackVolume(Track &t);
    void UpdateTrackBins(Track &t);
    void UpdateTrackPitch(Track &t);
    void UpdateTrackFilter(Track &t);
    bool ProcessComplexEvent(XactEvent &e, int &lValue);
    bool ProcessCrossfadeEvent(XactEvent &e);
    int RecurringVolume(const XactEvent &e) const;
    int SoundVolume() const { return -16 * int(kBank.U16(nEntry + 4) & 0x1ff); }
    std::vector<short> kParameterValues;  // what each curve has added to its track
};

// ---- Wave banks, sources ------------------------------------------------------------------------------------------

IXACTWaveBank::~IXACTWaveBank() {
    if (pEngine) {
        const std::vector<XactSound *> kSounds = pEngine->kActiveSounds;
        for (XactSound *pSound : kSounds)
            pSound->StopStreamsOf(this);
        for (IXACTSoundBank *pBank : pEngine->kSoundBanks)
            std::replace(pBank->kWaveBanks.begin(), pBank->kWaveBanks.end(), this, static_cast<IXACTWaveBank *>(nullptr));
        auto &kBanks = pEngine->kWaveBanks;
        kBanks.erase(std::remove(kBanks.begin(), kBanks.end(), this), kBanks.end());
    }
}

void IXACTWaveBank::Release() { delete this; }

IXACTSoundSource::IXACTSoundSource(IXACTEngine *pOwner, bool b3D) : pEngine(pOwner), pSubmix(std::make_shared<XactSubmix>()) {
    pSubmix->b3D = b3D;
    if (!b3D) {
        pSubmix->kBins.Change([](XactBins &k) {
            k.Add(XACT_BIN_FRONT_LEFT, 0, 0);
            k.Add(XACT_BIN_FRONT_RIGHT, 0, 1);
        });
    }
}

void IXACTSoundSource::SetPosition(float x, float y, float z) {
    pSubmix->kPlace.Change([&](XactPlace &k) { k.afPosition[0] = x, k.afPosition[1] = y, k.afPosition[2] = z; });
}

void IXACTSoundSource::SetVelocity(float x, float y, float z) {
    pSubmix->kPlace.Change([&](XactPlace &k) { k.afVelocity[0] = x, k.afVelocity[1] = y, k.afVelocity[2] = z; });
}

void IXACTSoundSource::StopCues() {
    const std::vector<XactSound *> kSounds = pEngine->kActiveSounds;
    for (XactSound *pSound : kSounds)
        if (pSound->pSource == this)
            pSound->Stop(XACT_FLAG_STOP_IMMEDIATE);
}

void IXACTSoundSource::SetMixBins(const _DSMIXBINS &kBins) {
    pSubmix->kBins.Change([&](XactBins &k) { k.Set(kBins.lpMixBinVolumePairs, kBins.dwMixBinCount); });
}

void IXACTSoundSource::SetMixBinVolumes(const _DSMIXBINS &kBins) {
    pSubmix->kBins.Change([&](XactBins &kNew) {
        for (uint32_t i = 0; i < kBins.dwMixBinCount; i++) {
            const _DSMIXBINVOLUMEPAIR &k = kBins.lpMixBinVolumePairs[i];
            if (k.dwMixBin < XACT_BIN_COUNT)
                kNew.alVolume[k.dwMixBin] = std::clamp(int(k.lVolume), -10000, 0);
        }
    });
}

uint32_t IXACTSoundSource::Release() {
    const uint32_t dwCount = --dwRefCount;
    if (!dwCount)
        delete this;
    return dwCount;
}

// ---- Sounds -------------------------------------------------------------------------------------------------------

XactSound::XactSound(IXACTSoundCue *pOwner, uint32_t dwIndex)
    : pCue(pOwner), kBank(*pOwner->pBank), kEngine(*pOwner->pBank->pEngine), dwSoundIndex(dwIndex),
      nEntry(pOwner->pBank->SoundAt(dwIndex)) {
    pCue->AddRef();
    const uint8_t bTracks = kBank.U8(nEntry + 8);
    for (uint32_t i = 0; i < bTracks; i++) {
        auto pTrack = std::make_unique<Track>();
        if (!(Flags() & (SOUND_DIRECT | SOUND_DIRECT_VARIATION))) {
            const uint32_t dwEntry = kBank.U32(kBank.U32(nEntry) + 4 * size_t(i));
            pTrack->dwEventCount = dwEntry & 0xff;
            pTrack->nEvents = pTrack->nNextEvent = dwEntry >> 8;
        }
        kTracks.push_back(std::move(pTrack));
    }
    // The curves of this sound follow each other in the bank.
    for (uint32_t i = 0, n = kBank.U16(32); i < n; i++) {
        const size_t nRow = kBank.U32(20) + 24 * size_t(i);
        if (kBank.U16(nRow) == dwSoundIndex)
            kParameterValues.resize(kParameterValues.size() + kBank.U8(nRow + 3));
    }
    AttachSource(pCue->pSource);
}

XactSound::~XactSound() {
    for (auto &pTrack : kTracks)
        FreeTrack(*pTrack);
}

void XactSound::AttachSource(IXACTSoundSource *pNewSource) {
    if (!pNewSource || pNewSource == pSource)
        return;
    pNewSource->AddRef();
    pNewSource->nSounds++;
    if (pSource) {
        pSource->nSounds--;
        pSource->Release();
    }
    pSource = pNewSource;
    for (auto &pTrack : kTracks)
        if (pTrack->bVoice) {
            pTrack->kVoice.SetSubmix(pSource->pSubmix);
            UpdateTrackBins(*pTrack);
        }
}

bool XactSound::SetState(int iNewState) {
    bool bAllowed = true;
    switch (iNewState) {
    case PLAYING: bAllowed = iState != PREPARED; break;
    case PREPARED: bAllowed = iState != STOPPING; break;
    case PAUSED: bAllowed = iState <= CROSSFADING || iState == PAUSED; break;
    case STOPPING: bAllowed = iState < STOPPING; break;
    default: break;
    }
    if (bAllowed)
        iState = iNewState;
    return bAllowed;
}

size_t XactSound::FindEvent(const Track &t, int iLow, int iHigh) const {
    size_t nAt = t.nEvents;
    for (uint32_t i = 0; i < t.dwEventCount; i++, nAt += size_t(kBank.U8(nAt + 4)) + 8)
        if (const int iType = kBank.U8(nAt) & 0x1f; iType >= iLow && iType <= iHigh)
            return nAt;
    return 0;
}

bool XactSound::Prepare(uint32_t dwNewFlags) {
    dwFlags = dwNewFlags;
    if (!SetState(PREPARED))
        return false;
    for (size_t i = 0; i < kTracks.size(); i++) {
        Track &t = *kTracks[i];
        t.bPaused = true;
        if (t.nEvents) {
            if (const size_t nLoop = FindEvent(t, EVENT_LOOP_START, EVENT_LOOP_START)) {
                t.bLooping = true;
                t.dwLoopCount = kBank.U16(nLoop + 6);
            }
            const size_t nPlay = FindEvent(t, EVENT_PLAY, EVENT_PLAY_VARIED);
            if (nPlay && !PreparePlay(int(i), nPlay))
                return false;
        } else if (!PreparePlay(int(i), 0)) {
            return false;
        }
    }
    bReady = true;
    kEngine.kActiveSounds.push_back(this);
    return true;
}

// nEvent 0: a direct sound
bool XactSound::PreparePlay(int iTrack, size_t nEvent) {
    Track &t = *kTracks[size_t(iTrack)];
    uint8_t bFlags = nEvent ? kBank.U8(nEvent + 5) : Flags() & SOUND_DIRECT_VARIATION ? EVENT_FLAG_VARIATION : 0;
    size_t nWave = nEvent ? nEvent + 8 : nEntry;
    t.nWaveList = 0;
    if (bFlags & EVENT_FLAG_VARIATION) {
        const size_t nList = kBank.U32(nWave);
        nWave = kBank.SelectVariation(nList, 0, fWaveVariation);
        if (!nWave)
            return false;
        if (bFlags & EVENT_FLAG_NEW_WAVE)
            t.nWaveList = nList;
    }
    t.iWaveLoops = nEvent ? kBank.U16(nEvent + 6) : 0;
    const uint32_t dwWave = kBank.U16(nWave), dwBank = kBank.U16(nWave + 2);
    const XactWave *pWave = kBank.GetWave(dwBank, dwWave);
    if (!pWave)
        return false;
    uint32_t dwFrame = 0;
    SetStartingOffset(iTrack, *pWave, dwFrame);
    if (!SetWave(t, dwBank, dwWave, dwFrame, false))
        return false;
    t.bVoice = true;
    t.kVoice.bEndless = t.iWaveLoops == 0xffff || (t.bLooping && t.dwLoopCount == 0xffff);
    CountStream(t);
    if (t.kVoice.IsStreamed())
        t.kVoice.pfnPassEnd = [this, iTrack] { return OnPassEnd(iTrack); };
    if (Flags() & SOUND_PARAMETRIC_EQ) {
        const uint16_t w = kBank.U16(nEntry + 18);
        t.kVoice.bPeaking = true;
        t.kVoice.iPeakQ = w & 7;
        t.kVoice.fPeakFrequency = float(w >> 3);
        t.kVoice.fPeakGain = float(kBank.S16(nEntry + 16)) / 8192.0f;
    }
    if (pSource)
        t.kVoice.SetSubmix(pSource->pSubmix);
    UpdateTrackPitch(t);
    UpdateTrackVolume(t);
    UpdateTrackBins(t);
    kEngine.kMixer.Add(&t.kVoice);
    return true;
}

bool XactSound::SetWave(Track &t, uint32_t dwWaveBank, uint32_t dwWave, uint32_t dwFrame, bool bContinue) {
    IXACTWaveBank *pBank = nullptr;
    const XactWave *pWave = kBank.GetWave(dwWaveBank, dwWave, &pBank);
    if (!pWave)
        return false;
    t.pWaveBank = pBank;
    const bool bStreamed = pBank->IsStreamed();
    t.kVoice.SetWave(bStreamed ? pBank : nullptr, int(dwWave), *pWave, bStreamed ? nullptr : pBank->pData + pWave->dwOffset,
                     dwFrame, t.iWaveLoops == 0xffff ? -1 : t.iWaveLoops, bContinue);
    CountStream(t);
    t.kVoice.pSound = this;
    t.kVoice.ReadAhead();
    ExpectWaves(t);
    return true;
}

// Every wave that may be the next one is ready when the pass ends
void XactSound::ExpectWaves(Track &t) {
    if (!t.nWaveList || !t.bLooping || !t.kVoice.IsStreamed())
        return;
    for (uint32_t i = 0; i < (kBank.U32(t.nWaveList) & 0x1fff); i++) {
        const size_t nWave = t.nWaveList + 4 + 8 * size_t(i);
        IXACTWaveBank *pBank = nullptr;
        if (const XactWave *pWave = kBank.GetWave(kBank.U16(nWave + 2), kBank.U16(nWave), &pBank); pWave && pBank->IsStreamed())
            t.kVoice.Expect(*pBank, *pWave);
    }
}

// Starting inside the sound: how far its first pass has gone, and its wave
void XactSound::SetStartingOffset(int iTrack, const XactWave &kWave, uint32_t &dwFrame) {
    Track &t = *kTracks[size_t(iTrack)];
    dwFrame = 0;
    t.dwStartOffset = dwStartTime;
    IXACTSoundBank::TrackLength kLength;
    if (!dwStartTime || !kBank.GetTrackLength(dwSoundIndex, uint32_t(iTrack), kLength) || !kLength.dwPass)
        return;
    if (t.nEvents && kLength.dwPass <= t.dwStartOffset && t.dwLoopCount) {
        uint32_t dwPasses = t.dwStartOffset / kLength.dwPass;
        if (t.dwLoopCount == 0xffff) {
            // any number of passes
        } else if (dwPasses < t.dwLoopCount) {
            t.dwLoopCount -= dwPasses;
        } else {
            dwPasses = t.dwLoopCount;
            t.dwLoopCount = 0;
            t.bLooping = false;
        }
        t.dwStartOffset -= dwPasses * kLength.dwPass;
    }
    if (t.dwStartOffset <= kLength.dwPlayTime)
        return;
    uint64_t qwFrame = uint64_t(t.dwStartOffset - kLength.dwPlayTime) * uint32_t(kWave.Rate()) / 1000;
    const uint32_t dwEnd = kWave.Frames(kWave.dwSize), dwLoop = kWave.Frames(kWave.dwLoopStart);
    const uint32_t dwLoopLength = kWave.dwLoopSize ? kWave.Frames(kWave.dwLoopSize) : dwEnd;
    if (t.iWaveLoops && dwLoopLength && qwFrame >= uint64_t(dwLoop) + dwLoopLength) {
        const uint64_t qwLoops = std::min<uint64_t>((qwFrame - dwLoop) / dwLoopLength, uint32_t(t.iWaveLoops));
        if (t.iWaveLoops != 0xffff)
            t.iWaveLoops -= int(qwLoops);
        else
            qwFrame = (qwFrame - dwLoop) % dwLoopLength + dwLoop + qwLoops * dwLoopLength;
        qwFrame -= qwLoops * dwLoopLength;
    }
    qwFrame -= qwFrame % kWave.BlockFrames();
    if (qwFrame >= dwEnd)
        t.bSkipPlay = true;
    else
        dwFrame = uint32_t(qwFrame);
}

bool XactSound::Activate() {
    if (iState >= STOPPING || !bReady)
        return false;
    for (auto &pTrack : kTracks)
        pTrack->bPaused = false;
    iState = PLAYING;
    if (dwFlags & XACT_FLAG_CROSSFADE_IN)
        StartCrossfade();
    ScheduleEvents();
    dwTimeActivated = kEngine.NowMs();
    pCue->SoundActivated(this);
    return true;
}

void XactSound::Stop(uint32_t dwNewFlags) {
    dwFlags |= dwNewFlags;
    SetState(STOPPING);
    DoWork();
}

void XactSound::Pause(bool bPause) {
    if (bPause == (iState == PAUSED) || !SetState(bPause ? PAUSED : PLAYING))
        return;
    for (auto &pTrack : kTracks) {
        pTrack->bPaused = bPause;
        if (pTrack->bPlayed && pTrack->bVoice)
            pTrack->kVoice.SetPaused(bPause);
    }
    if (bPause) {
        qwPaused = kEngine.Now();
        return;
    }
    const uint64_t qwDelta = kEngine.Now() - qwPaused;
    dwTotalTimePaused += uint32_t(qwDelta / FRAMES_PER_MS);
    std::vector<XactEvent *> kWaiting;
    for (auto &pTrack : kTracks)
        for (auto &pEvent : pTrack->kEvents) {
            if (pEvent->bQueued)
                kEngine.kQueue.erase(pEvent.get());
            pEvent->bQueued = false;
            pEvent->qwTime += qwDelta;
            kWaiting.push_back(pEvent.get());
        }
    for (XactEvent *pEvent : kWaiting)
        kEngine.Enqueue(pEvent);
}

void XactSound::StopStreamsOf(const IXACTWaveBank *pBank) {
    for (auto &pTrack : kTracks)
        if (pTrack->bVoice && pTrack->pWaveBank == pBank) {
            Stop(XACT_FLAG_STOP_IMMEDIATE);
            return;
        }
}

// Once a frame: stops, restarts loops, finds out that the sound is over
void XactSound::DoWork() {
    if (iState == DONE || iState == INITIALISED)
        return;
    size_t nDone = 0;
    for (auto &pTrack : kTracks) {
        Track &t = *pTrack;
        bool bFree = false;
        if (iState == STOPPING) {
            bFree = dwFlags & XACT_FLAG_STOP_IMMEDIATE;
            if (!t.bStopHandled) {
                t.bStopHandled = true;
                while (!t.kEvents.empty())
                    FreeEvent(t.kEvents.back().get());
                if (t.bVoice) {
                    t.bLooping = false;
                    if (!t.bPlayed) {
                        bFree = true;
                    } else {
                        t.bPlayed = false;
                        t.kVoice.Stop(!bFree);
                    }
                }
            }
        }
        if (!t.bDone && !bFree && iState != PAUSED && iState != PREPARED && t.kEvents.empty() &&
            (!t.nEvents || !t.dwNextEvent || t.dwNextEvent >= t.dwEventCount) && !(t.bVoice && t.kVoice.IsPlaying())) {
            if (t.bVoice && !t.kVoice.IsStreamed() && t.bLooping && !t.bRestarted) {
                t.kVoice.Rewind(t.iWaveLoops == 0xffff ? -1 : t.iWaveLoops);
                t.bRestarted = true;
                if (t.bLoopEndPending) {
                    t.bLoopEndPending = false;
                    HandleLoopEnd(t);
                }
            } else {
                bFree = true;
            }
        }
        if (!t.bDone && bFree)
            FreeTrack(t);
        nDone += t.bDone;
    }
    if (nDone < kTracks.size()) {
        ScheduleEvents();
        return;
    }
    iState = DONE;
    pCue->SoundStopped(this);
    auto &kActive = kEngine.kActiveSounds;
    kActive.erase(std::remove(kActive.begin(), kActive.end(), this), kActive.end());
    Leave();
}

void XactSound::Leave() {
    if (pSource) {
        pSource->nSounds--;
        pSource->Release();
        pSource = nullptr;
    }
    kEngine.Bury(this);
    pCue->Release();
}

void XactSound::FreeTrack(Track &t) {
    while (!t.kEvents.empty())
        FreeEvent(t.kEvents.back().get());
    if (t.bVoice) {
        kEngine.kMixer.Remove(&t.kVoice);
        t.kVoice.SetSubmix(nullptr);
        t.bVoice = false;
        CountStream(t);
    }
    t.bDone = true;
}

void XactSound::CountStream(Track &t) {
    const bool bStream = t.bVoice && t.kVoice.IsStreamed();
    if (bStream != std::exchange(t.bStream, bStream))
        kEngine.nStreams += bStream ? 1u : ~0u;
}

// ---- Events -------------------------------------------------------------------------------------------------------

XactEvent XactSound::ReadEvent(size_t nAt) const {
    XactEvent e;
    const uint32_t dw = kBank.U32(nAt);
    e.bType = dw & 0x1f;
    e.dwTime = dw >> 8;
    e.bFlags = uint8_t(kBank.U8(nAt + 5) & ~EVENT_FLAG_RUNTIME);
    e.wLoopCount = kBank.U16(nAt + 6);
    const size_t nSize = std::min<size_t>(kBank.U8(nAt + 4), sizeof e.abData);
    for (size_t i = 0; i < nSize; i++)
        e.abData[i] = kBank.U8(nAt + 8 + i);
    return e;
}

void XactSound::ScheduleEvents() {
    for (size_t i = 0; i < kTracks.size(); i++) {
        Track &t = *kTracks[i];
        if (t.bDone || t.bPaused || t.bLoopEndSent)
            continue;
        if (!t.nEvents) {
            if (t.dwNextEvent)
                continue;
            t.dwNextEvent++;
            if (!t.bSkipPlay)
                AddRuntimeEvent(XactEvent(), int(i));
            continue;
        }
        if (t.dwNextEvent >= t.dwEventCount)
            continue;
        uint32_t dwLast = 0;
        while (t.dwNextEvent < t.dwEventCount) {
            auto pEvent = std::make_unique<XactEvent>(ReadEvent(t.nNextEvent));
            XactEvent &e = *pEvent;
            e.pSound = this;
            e.iTrack = int(i);
            t.dwNextEvent++;
            t.nNextEvent += size_t(kBank.U8(t.nNextEvent + 4)) + 8;
            const bool bValue = e.bType == EVENT_PITCH || e.bType == EVENT_VOLUME || e.bType == EVENT_LOW_PASS;
            const bool bRecurring = e.bFlags & EVENT_FLAG_RECURRING;
            uint32_t dwEnd = e.dwTime;
            if (bRecurring && (bValue || e.bType == EVENT_MARKER))
                dwEnd += e.Duration();
            else if (bRecurring && e.bType == EVENT_CROSSFADE)
                dwEnd += e.U32(0);
            dwLast = std::max(dwLast, dwEnd);

            const uint32_t dwStart = t.dwStartOffset;
            if (e.dwTime >= dwStart) {
                Submit(std::move(pEvent));
                continue;
            }
            // The sound started behind this event.
            if (e.bType <= EVENT_STOP_ENVELOPE) {
                if (!t.bSkipPlay)
                    Submit(std::move(pEvent));
            } else if (bRecurring && (bValue || e.bType == EVENT_MARKER)) {
                const uint32_t dwStep = std::max(e.wLoopCount ? e.Duration() / e.wLoopCount : 0u, 1u);
                const uint32_t dwPassed = (dwStart - e.dwTime + dwStep - 1) / dwStep;
                if (dwStart < dwEnd && dwPassed < e.wLoopCount) {
                    if (bValue) {
                        const int iLow = e.S16(0), iHigh = e.S16(2);
                        e.Set16(0, (iHigh - iLow) * int(dwPassed) / int(e.wLoopCount) + iLow);
                    }
                    e.wLoopCount = uint16_t(e.wLoopCount - dwPassed);
                    const uint32_t dwLeft = (dwEnd - dwStart) << 8 | e.abData[4];
                    for (size_t n = 0; n < 4; n++)
                        e.abData[4 + n] = uint8_t(dwLeft >> 8 * n);
                    AddRuntimeEvent(e, int(i));
                } else if (bValue) {
                    e.Set16(0, e.S16(2));
                    e.bFlags &= uint8_t(~EVENT_FLAG_RECURRING);
                    e.wLoopCount = 0;
                    AddRuntimeEvent(e, int(i));
                }
            } else if (bValue || (e.bType != EVENT_CROSSFADE && e.bType != EVENT_LOOP_END && e.bType != EVENT_MARKER)) {
                Submit(std::move(pEvent));
            }
        }
        if (t.bLooping) {
            auto pEnd = std::make_unique<XactEvent>();
            pEnd->pSound = this;
            pEnd->iTrack = int(i);
            pEnd->bType = EVENT_LOOP_END;
            pEnd->wLoopCount = 1;  // wait for the wave
            pEnd->dwTime = dwLast + 1;
            t.bRestarted = false;
            Submit(std::move(pEnd));
        }
        t.dwStartOffset = 0;
    }
}

// iTrack -1: all tracks
bool XactSound::AddRuntimeEvent(const XactEvent &kTemplate, int iTrack) {
    bool bResult = true;
    for (int i = iTrack < 0 ? 0 : iTrack; i < (iTrack < 0 ? int(kTracks.size()) : iTrack + 1); i++) {
        auto pEvent = std::make_unique<XactEvent>(kTemplate);
        pEvent->pSound = this;
        pEvent->iTrack = i;
        pEvent->bFlags |= EVENT_FLAG_RUNTIME;
        bResult = Submit(std::move(pEvent));
    }
    return bResult;
}

bool XactSound::Submit(std::unique_ptr<XactEvent> pEvent) {
    XactEvent &e = *pEvent;
    Track &t = *kTracks[size_t(e.iTrack)];
    // The first event starts the track's clock.
    bool bResetStart = t.dwNextEvent == 1 && !e.bTransition;
    switch (e.bType) {
    case EVENT_CROSSFADE:
        if (!t.bVoice)
            return false;
        if (dwFlags & XACT_FLAG_CROSSFADE_IN)
            t.kVoice.lVolume = -6400;
        break;
    case EVENT_LOOP_START:
        if (t.bLooping) {
            t.dwLoopStartEvent = t.dwNextEvent;
            t.nLoopStartEvent = t.nNextEvent;
            bResetStart = true;
        }
        break;
    case EVENT_LOOP_END: t.bLoopEndSent = true; break;
    default: break;
    }
    if (bResetStart)
        t.qwStart = kEngine.Now();
    if ((e.bFlags & EVENT_FLAG_RUNTIME) && e.bType != EVENT_MARKER) {
        e.qwTime = kEngine.Now();
    } else {
        uint32_t dwMs = e.bTransition ? e.dwTime : e.dwTime > t.dwStartOffset ? e.dwTime - t.dwStartOffset : 0;
        if (e.bFlags & EVENT_FLAG_IMMEDIATE)
            dwMs = 0;
        else if (e.bType == EVENT_PLAY_VARIED && e.U16(12))
            dwMs += kEngine.Rand(e.U16(12));
        e.qwTime = t.qwStart + uint64_t(dwMs) * FRAMES_PER_MS;
    }
    t.kEvents.push_back(std::move(pEvent));
    kEngine.Enqueue(&e);
    return true;
}

void XactSound::FreeEvent(XactEvent *pEvent) {
    if (pEvent->bQueued)
        kEngine.kQueue.erase(pEvent);
    auto &kEvents = kTracks[size_t(pEvent->iTrack)]->kEvents;
    kEvents.erase(std::find_if(kEvents.begin(), kEvents.end(), [&](const auto &p) { return p.get() == pEvent; }));
}

bool IXACTEngine::EventOrder::operator()(const XactEvent *a, const XactEvent *b) const {
    return a->qwTime != b->qwTime ? a->qwTime < b->qwTime : a->qwOrder < b->qwOrder;
}

// An event that is already due runs at once, after the ones before it.
void IXACTEngine::Enqueue(XactEvent *pEvent) {
    pEvent->qwOrder = ++qwEventOrder;
    pEvent->bQueued = true;
    kQueue.insert(pEvent);
    if (pEvent->qwTime <= qwFrames && !bDispatching)
        Dispatch();
}

void IXACTEngine::Dispatch() {
    bDispatching = true;
    while (!kQueue.empty() && (*kQueue.begin())->qwTime <= qwFrames) {
        XactEvent *pEvent = *kQueue.begin();
        kQueue.erase(kQueue.begin());
        pEvent->bQueued = false;
        if (pEvent->pSound->DispatchEvent(pEvent))
            Enqueue(pEvent);
    }
    bDispatching = false;
}

bool XactSound::DispatchEvent(XactEvent *pEvent) {
    XactEvent &e = *pEvent;
    Track &t = *kTracks[size_t(e.iTrack)];
    if (t.bPaused)
        return false;  // kept for Pause(false)
    bool bAgain = false;
    switch (e.bType) {
    case EVENT_PLAY_VARIED:
        t.lPitch = short(t.lPitch + PickBetween(kEngine, e.S16(4), e.S16(6)));
        t.lVolume = short(t.lVolume + PickBetween(kEngine, e.S16(8), e.S16(10)));
        UpdateTrackPitch(t);
        UpdateTrackVolume(t);
        [[fallthrough]];
    case EVENT_PLAY:
        if (!t.bVoice)
            break;
        t.kVoice.Play();
        t.bPlayed = true;
        if (!bStartSent) {
            bStartSent = true;
            pCue->Signal(XACT_NOTIFICATION_START);
            if (kEngine.pfnLog)
                kEngine.pfnLog("play", pCue, dwSoundIndex);
        }
        break;
    case EVENT_STOP:
    case EVENT_STOP_ENVELOPE:
        if (!t.bPlayed || !t.bVoice)
            break;
        if (t.bLooping && t.dwLoopCount) {
            if (t.bRestarted)
                break;
            if (t.kVoice.IsStreamed()) {
                t.kVoice.EndPass();
                break;
            }
        }
        t.bPlayed = false;
        t.kVoice.Stop(e.bType == EVENT_STOP_ENVELOPE);
        break;
    case EVENT_PITCH:
        bAgain = ProcessComplexEvent(e, t.lPitch);
        UpdateTrackPitch(t);
        break;
    case EVENT_VOLUME:
        bAgain = ProcessComplexEvent(e, t.lVolume);
        UpdateTrackVolume(t);
        break;
    case EVENT_CROSSFADE: bAgain = ProcessCrossfadeEvent(e); break;
    case EVENT_LOW_PASS:
        bAgain = ProcessComplexEvent(e, t.lFrequency);
        t.lResonance = PickBetween(kEngine, e.S16(8), e.S16(10));
        UpdateTrackFilter(t);
        break;
    case EVENT_PITCH_LFO:
    case EVENT_MULTI_LFO: {
        XactOscillator &k = e.bType == EVENT_PITCH_LFO ? t.kVoice.kVibrato : t.kVoice.kOscillator;
        k.iDelay = e.U16(0);
        k.iDelta = e.abData[2] << 2;
        k.iPitch = int8_t(e.abData[3]);
        if (e.bType == EVENT_MULTI_LFO) {
            k.iFilter = int8_t(e.abData[4]);
            k.iAmplitude = int8_t(e.abData[5]);
        }
        break;
    }
    case EVENT_AMPLITUDE_ENVELOPE:
    case EVENT_FILTER_ENVELOPE: {
        XactEnvelope &k = e.bType == EVENT_AMPLITUDE_ENVELOPE ? t.kVoice.kAmplitude : t.kVoice.kFilterEnvelope;
        const int iFirst = e.abData[11];  // 0 off, 1 from the delay, 2 from the attack, 3 from the hold
        k.bOn = iFirst != 0;
        k.iDelay = iFirst > 1 ? 0 : e.U16(0);
        k.iAttack = iFirst > 2 ? 0 : e.U16(2);
        k.iHold = e.U16(4);
        k.iDecay = e.U16(6);
        k.iRelease = e.U16(8);
        k.iSustain = e.abData[10];
        if (e.bType == EVENT_FILTER_ENVELOPE) {
            t.kVoice.iEnvelopePitch = int8_t(e.abData[14]);
            t.kVoice.iEnvelopeFilter = int8_t(e.abData[15]);
        }
        break;
    }
    case EVENT_LOOP_END:
        if (!e.wLoopCount || t.bRestarted)
            HandleLoopEnd(t);
        else
            t.bLoopEndPending = true;
        break;
    case EVENT_MARKER:
        if (e.bTransition) {
            pCue->PlayNext(e.abData[0], e.abData[1]);
            break;
        }
        bAgain = ++e.wStep < e.wLoopCount;
        if (bAgain)
            e.qwTime += uint64_t(e.Duration()) * FRAMES_PER_MS / e.wLoopCount;
        pCue->Signal(XACT_NOTIFICATION_MARKER, e.U32(0));
        break;
    case EVENT_SET_MIX_BINS:
        t.kCustomBins.clear();
        for (size_t i = 0; i < (pSource ? 7u : 8u); i++)
            t.kCustomBins.push_back({e.U16(4 * i), e.S16(4 * i + 2)});
        UpdateTrackBins(t);
        break;
    case EVENT_LISTENER: {
        _DSI3DL2LISTENER k;
        static_assert(sizeof k == 48);
        std::memcpy(&k, e.abData, sizeof k);
        kEngine.SetI3DL2Listener(k);
        break;
    }
    case EVENT_MIX_BIN_PAN: {
        // Speakers around the listener: bin, x, y, width. Without the direct flag the front and back pairs of the
        // positioned sounds become the plain ones.
        static constexpr struct { uint32_t dwBin; float x, y; } s_akSpeakers[] = {
            {6, -0.7f, 0.7f}, {7, 0.7f, 0.7f}, {8, -0.7f, -0.7f}, {9, 0.7f, -0.7f}, {2, 0.0f, 1.0f}};
        const uint32_t dw = e.U32(0);
        const size_t nSpeakers = (dw & 0xff) == 0 ? 5 : 4;
        int iAngle = int(dw >> 8 & 0x1ff), iEnd = int(dw >> 17 & 0x1ff);
        if (iAngle != iEnd)
            iAngle = PickBetween(kEngine, short(iAngle), short(iEnd < iAngle ? iEnd + 360 : iEnd)) % 360;
        const float fAngle = float(270 - iAngle) * 0.017453292f, x = std::cos(fAngle), y = std::sin(fAngle);
        t.kCustomBins.clear();
        for (size_t i = 0; i < nSpeakers; i++) {
            const auto &k = s_akSpeakers[i];
            const float dx = (x - k.x) * 0.5f, dy = (y - k.y) * 0.5f;
            uint32_t dwBin = k.dwBin;
            if (!(dw & 0x4000000) && dwBin >= 6)
                dwBin = dwBin < 8 ? dwBin - 6 : dwBin - 4;
            t.kCustomBins.push_back({dwBin, -6400 - int((dx * dx + dy * dy) * -6400.0f)});
        }
        for (size_t i = 0; i < 4 && t.kCustomBins.size() < 8; i++)
            t.kCustomBins.push_back({e.U16(4 + 4 * i), e.S16(6 + 4 * i)});
        UpdateTrackBins(t);
        break;
    }
    default: break;
    }
    if (!bAgain)
        FreeEvent(pEvent);
    return bAgain;
}

// Streamed waves: the next pass of a looping track without a gap
bool XactSound::OnPassEnd(int iTrack) {
    Track &t = *kTracks[size_t(iTrack)];
    if (!t.bLooping)
        return false;
    t.bRestarted = true;
    if (t.bLoopEndPending) {
        t.bLoopEndPending = false;
        HandleLoopEnd(t);
        if (!t.bLooping)
            return false;
    }
    uint32_t dwBank = 0, dwWave = 0;
    if (t.nWaveList) {
        const size_t nWave = kBank.SelectVariation(t.nWaveList, 0, fWaveVariation);
        if (!nWave)
            return false;
        dwWave = kBank.U16(nWave), dwBank = kBank.U16(nWave + 2);
        return SetWave(t, dwBank, dwWave, 0, true);
    }
    t.kVoice.RestartPass(t.iWaveLoops == 0xffff ? -1 : t.iWaveLoops);
    return true;
}

void XactSound::HandleLoopEnd(Track &t) {
    t.bLoopEndPending = false;
    if (!t.dwLoopCount) {
        t.bLooping = false;
        return;
    }
    t.dwNextEvent = t.dwLoopStartEvent;
    t.nNextEvent = t.nLoopStartEvent;
    if (t.dwLoopCount != 0xffff)
        t.dwLoopCount--;
    t.qwStart = kEngine.Now();
    t.bLoopEndSent = false;
}

bool XactSound::ProcessComplexEvent(XactEvent &e, int &lValue) {
    if (!e.wStep && (e.bFlags & EVENT_FLAG_RELATIVE))
        e.sStart = short(lValue);
    bool bAgain = false;
    int l;
    if (e.bFlags & EVENT_FLAG_RECURRING) {
        const int iSteps = std::max<int>(e.wLoopCount, 1);
        if (e.bType == EVENT_VOLUME)
            l = RecurringVolume(e) - e.sStart;
        else
            l = (e.S16(2) - e.S16(0)) * int(e.wStep) / iSteps + e.S16(0);
        bAgain = ++e.wStep <= iSteps;
        if (bAgain)
            e.qwTime += uint64_t(e.Duration()) * FRAMES_PER_MS / uint32_t(iSteps);
        else
            l = e.S16(2);
    } else {
        l = e.bFlags & EVENT_FLAG_VARIATION ? PickBetween(kEngine, e.S16(0), e.S16(2)) : e.S16(0);
    }
    lValue = short(std::min(l + e.sStart, 0x7fff));
    return bAgain;
}

// Volume ramps are straight in amplitude, or in dB for curve 2.
int XactSound::RecurringVolume(const XactEvent &e) const {
    int iLow, iHigh, iSteps, iCurve, lSound = 0;
    if (e.bType == EVENT_VOLUME) {
        int lStart = 0;
        if (e.bFlags & EVENT_FLAG_RELATIVE) {
            lStart = e.sStart;
            lSound = SoundVolume();
        }
        iLow = std::clamp(lStart + e.S16(0), -6400, 0);
        iHigh = std::clamp(lStart + e.S16(2), -6400, 0);
        iSteps = std::max<int>(e.wLoopCount, 1);
        iCurve = e.abData[4];
        lSound = std::max(lSound, -6400 - iLow);
        iLow += lSound;
    } else {
        const bool bIn = e.abData[6] & 1;
        iHigh = bIn ? 0 : e.S16(4);
        iLow = bIn ? e.S16(4) : e.sStart;
        iSteps = std::max<int>(e.abData[7], 1);
        iCurve = e.abData[6] >> 4;
    }
    if (iCurve == 2)
        return (iHigh - iLow) / iSteps * int(e.wStep) + iLow - lSound;
    const float fLow = VolumeToLinear(iLow), fHigh = VolumeToLinear(iHigh);
    return LinearToVolume((fHigh - fLow) / float(iSteps) * float(e.wStep) + fLow) - lSound;
}

bool XactSound::ProcessCrossfadeEvent(XactEvent &e) {
    Track &t = *kTracks[size_t(e.iTrack)];
    const bool bIn = e.abData[6] & 1, bRuntime = e.bFlags & EVENT_FLAG_RUNTIME;
    if (bRuntime && bIn != bool(dwFlags & XACT_FLAG_CROSSFADE_IN))
        return false;  // replaced by the other direction
    if (e.wStep < e.abData[7]) {
        t.lVolume = RecurringVolume(e);
        UpdateTrackVolume(t);
        e.wStep++;
        e.qwTime += uint64_t(e.U32(0)) * FRAMES_PER_MS / e.abData[7];
        return true;
    }
    if (bIn) {
        t.lVolume = 0;
        UpdateTrackVolume(t);
        if (bRuntime)
            SetState(PLAYING);
    } else if (bRuntime) {
        SetState(STOPPING);
    } else {
        t.lVolume = e.S16(4);
        UpdateTrackVolume(t);
    }
    return false;
}

void XactSound::StartCrossfade() {
    XactEvent e;
    e.bType = EVENT_CROSSFADE;
    const bool bOut = dwFlags & XACT_FLAG_CROSSFADE_OUT;
    if (pCue->IsInteractive()) {
        const size_t nTransition = pCue->TransitionAt(pCue->wLastTransition);
        // The sound that plays uses the first time, the one it leads to the second.
        const uint32_t dwMs = kBank.U16(nTransition + (bOut && pCue->pPlaying == this ? 4 : 6));
        for (size_t i = 0; i < 4; i++)
            e.abData[i] = uint8_t(dwMs >> 8 * i);
        e.Set16(4, -6400);
        e.abData[6] = uint8_t(0x10 | (bOut ? 0 : 1));
        e.abData[7] = uint8_t(std::min(dwMs / 50, 100u));
    } else {
        const size_t nRow = kBank.U32(12) + 16 * size_t(kBank.U16(kBank.CueAt(pCue->dwCueIndex) + 12)) + (bOut ? 8 : 0);
        for (size_t i = 0; i < 8; i++)
            e.abData[i] = kBank.U8(nRow + i);
    }
    dwFlags &= ~(bOut ? XACT_FLAG_CROSSFADE_IN : XACT_FLAG_CROSSFADE_OUT);
    SetState(CROSSFADING);
    AddRuntimeEvent(e, -1);
}

// ---- What the voices play with ------------------------------------------------------------------------------------

void XactSound::UpdateVolume() {
    for (auto &pTrack : kTracks)
        UpdateTrackVolume(*pTrack);
}

void XactSound::UpdateTrackVolume(Track &t) {
    const uint8_t bCategory = Category();
    int l = std::min(t.lVolume + t.lSliderVolume + SoundVolume(), 0) + kEngine.GetCategoryVolume(bCategory);
    if (bCategory != XACT_CATEGORY_ALL)
        l += kEngine.GetCategoryVolume(XACT_CATEGORY_ALL);
    // DirectSound takes 6 dB off every voice, as room for the others, unless the sound says no (CSoundCue::PreProcessTrackPlayEvent)
    t.kVoice.lVolume = std::clamp(l, -10000, 0) - (Flags() & SOUND_NO_HEADROOM ? 0 : 600);
}

void XactSound::UpdateTrackBins(Track &t) {
    t.kVoice.kBins.Change([&](XactBins &k) {
        k.Clear();
        if (!t.kCustomBins.empty()) {
            k.Set(t.kCustomBins.data(), uint32_t(t.kCustomBins.size()));
            if (pSource)
                k.Add(XACT_BIN_SUBMIX, 0);
        } else if (pSource) {
            k.Add(XACT_BIN_SUBMIX, 0);
            if (pSource->pSubmix->b3D) {
                k.Add(XACT_BIN_REVERB, 0);
                k.Add(XACT_BIN_LFE, 0);
            }
        } else {
            k.Add(XACT_BIN_FRONT_LEFT, 0, 0);
            k.Add(XACT_BIN_FRONT_RIGHT, 0, 1);
        }
        if (k.alVolume[XACT_BIN_LFE] > -10000)
            k.alVolume[XACT_BIN_LFE] = std::max(int(kBank.U16(nEntry + 4) >> 9) * -50, -10000);
        if (k.alVolume[XACT_BIN_REVERB] > -10000)
            k.alVolume[XACT_BIN_REVERB] = std::max(int(kBank.U8(nEntry + 15)) * -0x100, -10000);
    });
}

void XactSound::UpdateTrackPitch(Track &t) {
    t.kVoice.lPitch = std::clamp(t.lPitch + t.lSliderPitch + kBank.S16(nEntry + 6), -32767, 32767);
}

void XactSound::UpdateTrackFilter(Track &t) {
    const int iFrequency = std::clamp(t.lFrequency + t.lSliderFrequency, 0, 0x2000);
    XactVoice &v = t.kVoice;
    v.bLowPass = true;
    v.bPeaking = false;
    v.iFilterFrequency = iFrequency <= 30 ? -0x8000 : iFrequency >= 0x2000 ? 0
        : std::min(int(4096.0f * std::log2(2.0f * std::sin(3.14159265f * float(iFrequency) / 48000.0f))), 0);
    v.iFilterResonance = int(std::pow(10.0f, -std::min(float(t.lResonance) / 100.0f, 22.5f) / 20.0f) * 32768.0f);
}

void XactSound::Set3DProperties() {
    if (!(Flags() & SOUND_3D) || !pSource || !pSource->pSubmix->b3D)
        return;
    const size_t nRow = kBank.U32(16) + 40 * size_t(kBank.U16(nEntry + 12));
    for (auto &pTrack : kTracks)
        pTrack->kVoice.kDistances.Change([&](XactDistances &k) {
            k.fMinDistance = kBank.F32(nRow + 8);
            k.fMaxDistance = kBank.F32(nRow + 12);
            k.fDistanceFactor = kBank.F32(nRow + 16);
            k.fRolloffFactor = kBank.F32(nRow + 20);
            k.fDopplerFactor = kBank.F32(nRow + 24);
        });
    pSource->Set3DMode(kBank.U8(nRow + 28));
    UpdateVolume();
}

void XactSound::SetParameter(const char *pszName, float fValue) {
    if (!std::strncmp(pszName, "_WaveVariation", 16)) {
        fWaveVariation = fValue;
        return;
    }
    size_t nValue = 0;
    for (uint32_t i = 0, n = kBank.U16(32); i < n; i++) {
        const size_t nRow = kBank.U32(20) + 24 * size_t(i);
        if (kBank.U16(nRow) != dwSoundIndex)
            continue;
        const uint32_t dwMappings = kBank.U8(nRow + 3);
        // A row without a name takes every number (import/ps2sound)
        if (nRow + 24 > kBank.kData.size() ||
            (kBank.kData[nRow + 8] && std::strncmp(reinterpret_cast<const char *>(&kBank.kData[nRow + 8]), pszName, 16))) {
            nValue += dwMappings;
            continue;
        }
        const int l = int(std::clamp(fValue * 65536.0f, -2147483648.0f, 2147483520.0f));
        for (uint32_t m = 0; m < dwMappings; m++, nValue++) {
            const size_t nMap = kBank.U32(nRow + 4) + 24 * size_t(m);
            auto X = [&](size_t j) { return int(kBank.U16(nMap + 4 + 4 * j)); };
            auto Y = [&](size_t j) { return int(kBank.S16(nMap + 6 + 4 * j)); };
            int iNew = Y(3);
            if (l <= X(0)) {
                iNew = Y(0);
            } else if (l < X(3)) {
                for (size_t j = 1; j < 4; j++)
                    if (l < X(j)) {
                        iNew = int(int64_t(Y(j) - Y(j - 1)) * (l - X(j - 1)) / (X(j) - X(j - 1))) + Y(j - 1);
                        break;
                    }
            }
            const uint32_t dwTrack = kBank.U16(nMap);
            if (dwTrack >= kTracks.size())
                continue;
            Track &t = *kTracks[dwTrack];
            const int iChange = short(iNew) - kParameterValues[nValue];
            kParameterValues[nValue] = short(iNew);
            switch (kBank.U16(nMap + 2)) {
            case 0: t.lSliderVolume += iChange, UpdateTrackVolume(t); break;
            case 1: t.lSliderPitch += iChange, UpdateTrackPitch(t); break;
            case 2: t.lSliderFrequency += iChange, UpdateTrackFilter(t); break;
            default: break;
            }
        }
        return;
    }
}

// ms from the sound's start; 0 when it has no such marker
uint32_t XactSound::GetMarkerTime(uint32_t dwLow, uint32_t dwHigh) const {
    if (kTracks.empty())
        return 0;
    size_t nAt = kTracks[0]->nEvents;
    for (uint32_t i = 0; i < kTracks[0]->dwEventCount; i++, nAt += size_t(kBank.U8(nAt + 4)) + 8)
        if ((kBank.U8(nAt) & 0x1f) == EVENT_MARKER && kBank.U32(nAt + 8) >= dwLow && kBank.U32(nAt + 8) <= dwHigh)
            return kBank.U32(nAt) >> 8;
    return 0;
}

// ms from the track's start to the end of the pass or wave loop that plays; false: there is none
bool XactSound::GetNextLoopEnd(uint32_t &dwTime) {
    IXACTSoundBank::TrackLength kLength;
    if (kTracks.empty() || !kBank.GetTrackLength(dwSoundIndex, 0, kLength))
        return false;
    Track &t = *kTracks[0];
    const uint32_t dwElapsed = kEngine.NowMs() - dwTotalTimePaused - dwTimeActivated;
    const uint32_t dwAt = dwStartTime + dwElapsed;
    if (!t.nEvents) {
        dwTime = kLength.dwPass - dwStartTime - dwTotalTimePaused;
    } else if (dwStartTime >= kLength.dwTotal) {
        return false;
    } else if (t.dwLoopCount) {
        if (kLength.dwPass == ENDLESS || !kLength.dwPass)
            return false;
        dwTime = kLength.dwPass - dwAt % kLength.dwPass + dwElapsed;
    } else {
        const size_t nPlay = FindEvent(t, EVENT_PLAY, EVENT_PLAY_VARIED);
        if (!nPlay)
            return false;
        const bool bList = kBank.U8(nPlay + 5) & EVENT_FLAG_VARIATION;
        const size_t nList = kBank.U32(nPlay + 8);
        const size_t nWave = bList ? nList + 4 + 8 * size_t(kBank.U32(nList) >> 17 & 0x1fff) : nPlay + 8;
        const XactWave *pWave = kBank.GetWave(kBank.U16(nWave + 2), kBank.U16(nWave));
        if (!pWave)
            return false;
        const uint32_t dwLoopStart = kLength.dwPlayTime + BytesToMs(pWave->dwLoopStart, *pWave);
        const uint32_t dwLoop = std::max(BytesToMs(pWave->dwLoopSize ? pWave->dwLoopSize : pWave->dwSize, *pWave), 1u);
        if (dwAt < dwLoopStart)
            dwTime = dwLoopStart + dwLoop;
        else if (dwAt >= kLength.dwTotal)
            return false;
        else
            dwTime = dwLoop - (dwAt - dwLoopStart) % dwLoop + dwElapsed;
    }
    return dwTime != 0 && dwTime != ENDLESS;
}

// ---- Cues ---------------------------------------------------------------------------------------------------------

bool IXACTSoundCue::IsInteractive() const { return pBank->U16(pBank->CueAt(dwCueIndex)) & CUE_INTERACTIVE; }

size_t IXACTSoundCue::TransitionAt(uint32_t dwIndex) const {
    return size_t(pBank->U32(36)) + (pBank->U32(pBank->CueAt(dwCueIndex) + 16) & 0x7ffffff) + 4 + 24 * size_t(dwIndex);
}

XactSound *IXACTSoundCue::CreateSound(uint32_t dwSoundIndex) {
    return dwSoundIndex < pBank->U16(28) ? new XactSound(this, dwSoundIndex) : nullptr;
}

bool IXACTSoundCue::Initialize(IXACTSoundBank *pSoundBank, uint32_t dwIndex) {
    pBank = pSoundBank;
    dwCueIndex = dwIndex;
    if (!IsInteractive()) {
        pPlaying = CreateSound(pBank->U16(pBank->CueAt(dwIndex) + 2));
        return pPlaying;
    }
    dwVariable = pBank->U32(pBank->CueAt(dwIndex) + 16) >> 27;
    const uint16_t wVariation = GetTransitionDestination(pBank->pEngine->awVariables[dwVariable], false);
    if (wVariation != 0xffff) {
        wLastTransition = GetTransitionTableIndex(wVariation);
        wLastVariation = wVariation;
        pNext = CreateSound(pBank->U16(pBank->U32(pBank->CueAt(dwIndex) + 8) + 4 + 8 * size_t(wVariation)));
        return pNext;
    }
    return true;
}

bool IXACTSoundCue::Start(uint32_t dwFlags) {
    if (!IsInteractive()) {
        if (dwFlags & XACT_FLAG_AUTORELEASE)
            bAutoRelease = true;
        if (!pPlaying->Prepare(dwFlags))
            return false;
    } else if (wLastTransition != 0xffff) {
        if (!PrepareTransition(wLastVariation, wLastTransition, false))
            return false;
    }
    pBank->pEngine->kCues.push_back(this);
    return true;
}

void IXACTSoundCue::AttachSource(IXACTSoundSource *pSoundSource) {
    if (!pSoundSource)
        return;
    pSource = pSoundSource;
    for (XactSound *pSound : {pPlaying, pNext})
        if (pSound)
            pSound->AttachSource(pSource);
}

bool IXACTSoundCue::Activate() {
    XactSound *pSound = pPlaying ? pPlaying : pNext;
    if (pSound && !pSound->Activate())
        return false;
    Signal(XACT_NOTIFICATION_ACTIVATED);
    return true;
}

// XACT_FLAG_AUTORELEASE: the caller gives up its reference.
void IXACTSoundCue::Stop(uint32_t dwFlags) {
    bStopping = true;
    if (dwFlags & XACT_FLAG_AUTORELEASE)
        bAutoRelease = true;
    if (dwRefCount == 1 && !pPlaying && !pNext) {
        Release();
    } else if (!IsInteractive()) {
        if (pPlaying)
            pPlaying->Stop(dwFlags & XACT_FLAG_STOP_IMMEDIATE);
    } else if (dwFlags & XACT_FLAG_STOP_IMMEDIATE) {
        XactSound *apSounds[2] = {pPlaying, pNext};
        for (XactSound *pSound : apSounds)
            if (pSound)
                pSound->Stop(XACT_FLAG_STOP_IMMEDIATE);
    } else if (!pNext) {
        TransitionToStop();
    } else {
        bStopAfterTransition = true;
    }
}

uint32_t IXACTSoundCue::Release() {
    const uint32_t dwCount = --dwRefCount;
    if (dwCount == 1 && !pPlaying && !pNext) {
        // Only the game holds it now: it is over.
        if (!IsInteractive())
            Signal(XACT_NOTIFICATION_STOP);
        if (bAutoRelease)
            return Release();
    }
    if (dwCount)
        return dwCount;
    if (IsInteractive())
        Signal(XACT_NOTIFICATION_STOP);
    pBank->pEngine->Bury(this);
    return 0;
}

void IXACTSoundCue::SetParameter(const char *pszName, float fValue) {
    if (pPlaying)
        pPlaying->SetParameter(pszName, fValue);
}

void IXACTSoundCue::DoWork() {
    if (bAdvanceWhenReady) {
        bFromPlaying = pPlaying;
        bToNext = pNext;
        if (!pNext || pNext->bReady)
            bAdvance = true;
    }
    if (bAdvance) {
        bAdvance = bAdvanceWhenReady = false;
        if (bToNext && pNext) {
            pNext->Activate();
        } else if (bFromPlaying && pPlaying) {
            if (pBank->U16(TransitionAt(wLastTransition)) & TRANSITION_CROSSFADE) {
                pPlaying->dwFlags |= XACT_FLAG_CROSSFADE_OUT;
                pPlaying->StartCrossfade();
            } else {
                pPlaying->Stop(0);
            }
        }
    }
    if (pNext)
        return;
    if (bStopAfterTransition)
        TransitionToStop();
    else if (bVariableChanged)
        ProcessVariables();
}

void IXACTSoundCue::PlayNext(bool bFrom, bool bTo) {
    bAdvance = true;
    bFromPlaying = bFrom;
    bToNext = bTo;
}

void IXACTSoundCue::SoundActivated(XactSound *pSound) {
    if (!IsInteractive() || pSound != pNext)
        return;
    if (pPlaying) {
        if (pBank->U16(TransitionAt(wLastTransition)) & TRANSITION_CROSSFADE) {
            pPlaying->dwFlags |= XACT_FLAG_CROSSFADE_OUT;
            pPlaying->StartCrossfade();
        } else {
            pPlaying->Stop(0);
        }
    }
    pPlaying = pSound;
    pNext = nullptr;
}

void IXACTSoundCue::SoundStopped(XactSound *pSound) {
    if (pSound == pPlaying)
        pPlaying = nullptr;
    else if (pSound == pNext)
        pNext = nullptr;
}

void IXACTSoundCue::Signal(XACT_NOTIFICATION eType, uint32_t dwData) {
    bool *pOnce = eType == XACT_NOTIFICATION_START ? &bPlayed : eType == XACT_NOTIFICATION_STOP ? &bStopped
        : eType == XACT_NOTIFICATION_ACTIVATED ? &bActivated : nullptr;
    const bool bRepeated = pOnce && *pOnce;
    if (pOnce)
        *pOnce = true;
    IXACTEngine &kEngine = *pBank->pEngine;
    if (!abRegistered[eType] || bRepeated || kEngine.kNotifications.size() >= kEngine.kParameters.dwMaxNotifications)
        return;
    kEngine.kNotifications.push_back({eType, this, dwCueIndex, dwData});
    kEngine.nNotifications++;
}

// 0xffff: the value is in no variation's range.
uint16_t IXACTSoundCue::GetTransitionDestination(uint16_t wValue, bool bLinger) const {
    const size_t nTable = pBank->U32(pBank->CueAt(dwCueIndex) + 8);
    const uint32_t dwCount = pBank->U32(nTable) & 0x1fff;
    auto InRange = [&](uint32_t i) {
        return pBank->U16(nTable + 8 + 8 * size_t(i)) <= wValue && wValue <= pBank->U16(nTable + 10 + 8 * size_t(i));
    };
    if (bLinger && wLastVariation != 0xffff && InRange(wLastVariation))
        return wLastVariation;
    uint32_t dwMatches = 0;
    uint16_t wResult = 0xffff;
    for (uint32_t i = 0; i < dwCount; i++)
        if (InRange(i)) {
            dwMatches++;
            wResult = uint16_t(i);
        }
    if (dwMatches < 2)
        return wResult;
    uint32_t dwPick = pBank->pEngine->Rand(dwMatches);
    for (uint32_t i = 0; i < dwCount; i++)
        if (InRange(i) && !dwPick--)
            return uint16_t(i);
    return wResult;
}

uint16_t IXACTSoundCue::GetTransitionTableIndex(uint16_t wVariation) const {
    if (wLastVariation == 0xffff)
        return wVariation;
    const uint32_t dwCount = pBank->U32(pBank->U32(pBank->CueAt(dwCueIndex) + 8)) & 0x1fff;
    const uint32_t dwRow = dwCount * (wLastVariation + 1u);
    if (wVariation == 0xffff)
        return uint16_t(dwRow);
    return uint16_t(dwRow + wVariation + (wVariation < wLastVariation ? 1 : 0));
}

// wVariation 0xffff: to silence
bool IXACTSoundCue::PrepareTransition(uint16_t wVariation, uint16_t wTransition, bool bPlaying) {
    wLastTransition = wTransition;
    const size_t nTransition = TransitionAt(wTransition);
    const uint16_t wFlags = pBank->U16(nTransition);
    if (wVariation != 0xffff && !pNext) {
        pNext = CreateSound(pBank->U16(pBank->U32(pBank->CueAt(dwCueIndex) + 8) + 4 + 8 * size_t(wVariation)));
        if (!pNext)
            return false;
    }
    if (!pPlaying) {
        if (bPlaying)
            bAdvanceWhenReady = true;
    } else {
        uint32_t dwTime = 0;
        bool bTimed = false;
        if ((wFlags & TRANSITION_FROM) == 4) {
            bTimed = pPlaying->GetNextLoopEnd(dwTime);
        } else if ((wFlags & TRANSITION_FROM) == 8) {
            IXACTSoundBank::TrackLength kLength;
            if (pBank->GetTrackLength(pPlaying->dwSoundIndex, 0, kLength) && kLength.dwPass != ENDLESS &&
                pPlaying->dwStartTime < kLength.dwPass) {
                dwTime = kLength.dwPass - pPlaying->dwStartTime;
                bTimed = true;
            }
        }
        if (bTimed)
            ScheduleTransition(dwTime + pPlaying->dwTotalTimePaused);
        else
            bAdvanceWhenReady = true;
    }
    if (!pNext)
        return true;
    if (wFlags & (TRANSITION_TO & 0x600)) {
        uint32_t dwLow = pBank->U32(nTransition + 16), dwHigh = pBank->U32(nTransition + 20);
        if ((wFlags & TRANSITION_TO) == 0x400)
            dwLow = dwHigh = dwLow + pBank->pEngine->Rand(dwHigh - dwLow + 1);
        pNext->dwStartTime = pNext->GetMarkerTime(dwLow, dwHigh);
    }
    const uint32_t dwFlags = XACT_FLAG_PREPARE | (wFlags & TRANSITION_CROSSFADE ? uint32_t(XACT_FLAG_CROSSFADE_IN) : 0u);
    if (pNext->Prepare(dwFlags))
        return true;
    XactSound *pFailed = pNext;
    pNext = nullptr;
    pFailed->Leave();
    return false;
}

void IXACTSoundCue::ScheduleTransition(uint32_t dwTime) {
    if (pPlaying->iState >= XactSound::STOPPING)
        return;
    XactEvent e;
    e.bType = EVENT_MARKER;
    e.bTransition = true;
    e.dwTime = dwTime;
    e.abData[0] = 1;
    e.abData[1] = pNext != nullptr;
    pPlaying->AddRuntimeEvent(e, 0);
}

bool IXACTSoundCue::ProcessVariables() {
    if (bStopping)
        return true;
    bVariableChanged = false;
    const uint16_t wVariation =
        GetTransitionDestination(pBank->pEngine->awVariables[dwVariable], pPlaying && (pPlaying->Flags() & SOUND_LINGER));
    if (wVariation == wLastVariation)
        return true;
    const uint16_t wTransition = GetTransitionTableIndex(wVariation);
    wLastVariation = wVariation;
    return PrepareTransition(wVariation, wTransition, true);
}

bool IXACTSoundCue::TransitionToStop() {
    bStopAfterTransition = false;
    const uint16_t wTransition = GetTransitionTableIndex(0xffff);
    wLastVariation = 0xffff;
    if (wTransition == 0xffff) {
        wLastTransition = 0xffff;
        return true;
    }
    return PrepareTransition(0xffff, wTransition, true);
}

// ---- Sound banks --------------------------------------------------------------------------------------------------

IXACTSoundBank::~IXACTSoundBank() {
    Stop(0xffffffff, XACT_FLAG_STOP_IMMEDIATE | XACT_FLAG_AUTORELEASE);
    auto &kBanks = pEngine->kSoundBanks;
    kBanks.erase(std::remove(kBanks.begin(), kBanks.end(), this), kBanks.end());
}

void IXACTSoundBank::Release() { delete this; }

uint32_t IXACTSoundBank::U32(size_t nAt) const { return nAt + 4 <= kData.size() ? Read32(&kData[nAt]) : 0; }
uint16_t IXACTSoundBank::U16(size_t nAt) const { return nAt + 2 <= kData.size() ? Read16(&kData[nAt]) : uint16_t(0); }

float IXACTSoundBank::F32(size_t nAt) const {
    const uint32_t dw = U32(nAt);
    float f;
    std::memcpy(&f, &dw, sizeof f);
    return f;
}

void IXACTSoundBank::SetU32(size_t nAt, uint32_t dwValue) {
    if (nAt + 4 <= kData.size())
        for (size_t i = 0; i < 4; i++)
            kData[nAt + i] = uint8_t(dwValue >> 8 * i);
}

uint32_t IXACTSoundBank::CueCount() const { return U16(30); }

const char *IXACTSoundBank::CueName(uint32_t dwCueIndex) const {
    const uint32_t dwAt = U32(CueAt(dwCueIndex) + 4);
    if (!dwAt || dwAt >= kData.size() || !std::memchr(&kData[dwAt], 0, kData.size() - dwAt))
        return "";
    return reinterpret_cast<const char *>(&kData[dwAt]);
}

IXACTWaveBank *IXACTSoundBank::GetWaveBank(uint32_t dwIndex) {
    if (dwIndex >= U16(34))
        return nullptr;
    kWaveBanks.resize(U16(34));
    if (!kWaveBanks[dwIndex]) {
        const size_t nName = U32(8) + 16 * size_t(dwIndex);
        if (nName + 16 > kData.size())
            return nullptr;
        for (IXACTWaveBank *pBank : pEngine->kWaveBanks)
            if (!std::strncmp(pBank->strName.c_str(), reinterpret_cast<const char *>(&kData[nName]), 16))
                kWaveBanks[dwIndex] = pBank;
    }
    return kWaveBanks[dwIndex];
}

const XactWave *IXACTSoundBank::GetWave(uint32_t dwBankIndex, uint32_t dwWaveIndex, IXACTWaveBank **ppBank) {
    IXACTWaveBank *pBank = GetWaveBank(dwBankIndex);
    if (ppBank)
        *ppBank = pBank;
    if (!pBank || dwWaveIndex >= pBank->kWaves.size() || !pBank->kWaves[dwWaveIndex].IsValid())
        return nullptr;
    return &pBank->kWaves[dwWaveIndex];
}

// The list: entry count : 13, how to choose : 4, the last choice : 13, pinned : 1; then {what, u16 low, u16 high};
// for a shuffled list the bits of what was played already. The ranges of the weights cover 0 .. 10000.
size_t IXACTSoundBank::SelectVariation(size_t nTable, uint32_t dwFlags, float fWeight) {
    uint32_t dwHeader = U32(nTable);
    const uint32_t dwCount = dwHeader & 0x1fff, dwLast = dwHeader >> 17 & 0x1fff;
    const size_t nPlayed = nTable + 4 + 8 * size_t(dwCount);
    auto Low = [&](uint32_t i) { return uint32_t(U16(nTable + 8 + 8 * size_t(i))); };
    auto High = [&](uint32_t i) { return uint32_t(U16(nTable + 10 + 8 * size_t(i))); };
    auto IsPlayed = [&](uint32_t i) { return U32(nPlayed + 4 * size_t(i / 32)) >> (i % 32) & 1; };
    uint32_t dwPick = ENDLESS;
    if (((dwHeader & 0x40000000) || (dwFlags & XACT_FLAG_PIN_VARIATION)) && dwLast < dwCount) {
        dwHeader &= ~0x40000000u;
        dwPick = dwLast;
    } else {
        const uint32_t dwMode = dwHeader >> 13 & 0xf;
        switch (dwMode) {
        case 0:    // by weight, never the same twice
        case 2:    // by weight, each once before any comes again
        case 4: {  // by weight
            uint32_t dwRange = 10001;
            if (dwMode == 0 && dwLast < dwCount)
                dwRange = Low(dwLast) - High(dwLast) + 10000;
            if (dwMode == 2) {
                for (uint32_t i = 0; i < dwCount; i++)
                    if (IsPlayed(i))
                        dwRange = dwRange - 1 + Low(i) - High(i);
                if (!dwRange) {
                    for (uint32_t i = 0; i < (dwCount + 31) / 32; i++)
                        SetU32(nPlayed + 4 * size_t(i), 0);
                    dwRange = 10001;
                }
            }
            uint32_t dwValue = pEngine->Rand(dwRange);
            for (dwPick = 0; dwPick < dwCount; dwPick++) {
                if (dwMode == 0 ? dwPick == dwLast : dwMode == 2 && IsPlayed(dwPick))
                    dwValue += 1 + High(dwPick) - Low(dwPick);
                if (Low(dwPick) <= dwValue && dwValue <= High(dwPick))
                    break;
            }
            if (dwMode == 2)
                SetU32(nPlayed + 4 * size_t(dwPick / 32), U32(nPlayed + 4 * size_t(dwPick / 32)) | 1u << dwPick % 32);
            break;
        }
        case 3: {  // by the variable
            const uint32_t dwValue = uint32_t(int(fWeight * 10000.0f));
            uint32_t dwMatches = 0;
            for (uint32_t i = 0; i < dwCount; i++)
                if (Low(i) <= dwValue && dwValue <= High(i)) {
                    dwMatches++;
                    dwPick = i;
                }
            if (dwMatches > 1) {
                uint32_t dwSkip = pEngine->Rand(dwMatches);
                for (dwPick = 0; dwPick < dwCount; dwPick++)
                    if (Low(dwPick) <= dwValue && dwValue <= High(dwPick) && !dwSkip--)
                        break;
            }
            break;
        }
        case 5:  // in order, from any
            if (dwLast >= dwCount) {
                dwPick = pEngine->Rand(dwCount);
                break;
            }
            [[fallthrough]];
        default:  // in order
            dwPick = dwLast + 1 < dwCount ? dwLast + 1 : 0;
            break;
        }
    }
    SetU32(nTable, (dwHeader & ~0x3ffe0000u) | (dwPick & 0x1fff) << 17);
    return dwPick < dwCount ? nTable + 4 + 8 * size_t(dwPick) : 0;
}

bool IXACTSoundBank::Prepare(uint32_t dwCueIndex, uint32_t dwFlags, IXACTSoundCue **ppCue, const float *pfSoundVariation) {
    *ppCue = nullptr;
    if (dwCueIndex >= CueCount())
        return false;
    const size_t nCue = CueAt(dwCueIndex);
    if (!(U16(nCue) & CUE_INTERACTIVE)) {
        if (const uint32_t dwTable = U32(nCue + 8); dwTable != ENDLESS) {
            const size_t nEntry = SelectVariation(dwTable, dwFlags, pfSoundVariation ? *pfSoundVariation : 1.0f);
            const uint16_t wSound = nEntry ? U16(nEntry) : uint16_t(XACT_INDEX_NONE);
            SetU32(nCue, U16(nCue) | uint32_t(wSound) << 16);
        }
        if (U16(nCue + 2) == XACT_INDEX_NONE)
            return false;
    }
    IXACTSoundCue *pCue = new IXACTSoundCue;
    kCues.push_back(pCue);
    if (pCue->Initialize(this, dwCueIndex) && pCue->Start(dwFlags | XACT_FLAG_PREPARE)) {
        *ppCue = pCue;
        return true;
    }
    pCue->bAutoRelease = false;
    XactSound *apSounds[2] = {pCue->pPlaying, pCue->pNext};
    pCue->pPlaying = pCue->pNext = nullptr;
    for (XactSound *pSound : apSounds)
        if (pSound)
            pSound->Leave();
    pCue->Release();
    return false;
}

bool IXACTSoundBank::Play(uint32_t dwCueIndex, IXACTSoundSource *pSource, uint32_t dwFlags, IXACTSoundCue **ppCue) {
    IXACTSoundCue *pCue = nullptr;
    if (!Prepare(dwCueIndex, dwFlags, &pCue))
        return false;
    if (ppCue)
        *ppCue = pCue;
    return Play(pCue, pSource, dwFlags);
}

bool IXACTSoundBank::Play(IXACTSoundCue *pPrepared, IXACTSoundSource *pSource, uint32_t dwFlags) {
    pPrepared->AttachSource(pSource);
    for (XactSound *pSound : {pPrepared->pPlaying, pPrepared->pNext})
        if (pSound) {
            pSound->dwFlags |= dwFlags;
            pSound->Set3DProperties();
        }
    if (pPrepared->Activate())
        return true;
    pPrepared->Stop(XACT_FLAG_STOP_IMMEDIATE);
    return false;
}

void IXACTSoundBank::Stop(uint32_t dwCueIndex, uint32_t dwFlags, IXACTSoundCue *pCue) {
    if (pCue) {
        pCue->Stop(dwFlags);
        return;
    }
    const std::vector<IXACTSoundCue *> kAll = kCues;
    for (IXACTSoundCue *p : kAll)
        if (dwCueIndex == 0xffffffff || p->dwCueIndex == dwCueIndex)
            p->Stop(dwFlags);
}

bool IXACTSoundBank::GetTrackLength(uint32_t dwSoundIndex, uint32_t dwTrack, TrackLength &kLength) {
    kLength = TrackLength();
    const size_t nSound = SoundAt(dwSoundIndex);
    auto Chosen = [&](size_t nTable) -> size_t {  // the entry chosen last
        const uint32_t dw = U32(nTable), dwLast = dw >> 17 & 0x1fff;
        return dwLast < (dw & 0x1fff) ? nTable + 4 + 8 * size_t(dwLast) : 0;
    };
    if (const uint8_t bFlags = U8(nSound + 11); bFlags & (SOUND_DIRECT | SOUND_DIRECT_VARIATION)) {
        const size_t nWave = bFlags & SOUND_DIRECT_VARIATION ? Chosen(U32(nSound)) : nSound;
        const XactWave *pWave = nWave ? GetWave(U16(nWave + 2), U16(nWave)) : nullptr;
        if (!pWave)
            return false;
        kLength.dwPass = kLength.dwTotal = BytesToMs(pWave->dwSize, *pWave);
        return true;
    }
    const uint32_t dwEntry = U32(U32(nSound) + 4 * size_t(dwTrack));
    size_t nAt = dwEntry >> 8;
    uint32_t dwStop = 0xffffffff, dwPlayed = 0, dwLast = 0, dwLoops = 0;
    for (uint32_t i = 0; i < (dwEntry & 0xff); i++, nAt += size_t(U8(nAt + 4)) + 8) {
        const uint32_t dwType = U8(nAt) & 0x1f, dwTime = U32(nAt) >> 8;
        uint32_t dwEnd = dwTime;
        switch (dwType) {
        case EVENT_PLAY:
        case EVENT_PLAY_VARIED: {
            kLength.dwPlayTime = dwTime;
            const uint32_t dwWaveLoops = U16(nAt + 6);
            if (dwWaveLoops == 0xffff) {
                kLength.dwPass = kLength.dwTotal = ENDLESS;
                return true;
            }
            const size_t nWave = U8(nAt + 5) & EVENT_FLAG_VARIATION ? Chosen(U32(nAt + 8)) : nAt + 8;
            const XactWave *pWave = nWave ? GetWave(U16(nWave + 2), U16(nWave)) : nullptr;
            if (!pWave)
                return false;
            const uint32_t dwWave = BytesToMs(pWave->dwSize, *pWave);
            const uint32_t dwLoop = pWave->dwLoopSize ? BytesToMs(pWave->dwLoopSize, *pWave) : dwWave;
            dwPlayed = dwWave + dwWaveLoops * dwLoop + dwTime;
            break;
        }
        case EVENT_STOP:
        case EVENT_STOP_ENVELOPE: dwStop = std::min(dwStop, dwTime); break;
        case EVENT_LOOP_START: dwLoops = U16(nAt + 6), dwEnd = 0; break;
        case EVENT_PITCH:
        case EVENT_VOLUME:
        case EVENT_LOW_PASS:
        case EVENT_MARKER: dwEnd += U32(nAt + 12) >> 8; break;
        case EVENT_CROSSFADE: dwEnd += U32(nAt + 8); break;
        default: break;
        }
        dwLast = std::max(dwLast, dwEnd);
    }
    kLength.dwPass = std::max(std::min(dwPlayed, dwStop), dwLast);
    kLength.dwTotal = dwLoops == 0xffff ? ENDLESS : (dwLoops + 1) * kLength.dwPass;
    return true;
}

bool IXACTSoundBank::GetSoundCueProperties(uint32_t dwCueIndex, CueProperties &k) {
    k = CueProperties();
    if (dwCueIndex >= CueCount())
        return false;
    k.dwSoundIndex = U16(CueAt(dwCueIndex) + 2);
    if (k.dwSoundIndex >= U16(28))
        return false;
    const size_t nSound = SoundAt(k.dwSoundIndex);
    k.dwLayer = U8(nSound + 9);
    k.dwCategory = U8(nSound + 10);
    const bool bDirect = U8(nSound + 11) & (SOUND_DIRECT | SOUND_DIRECT_VARIATION);
    for (uint32_t i = 0; i < (bDirect ? 1u : U8(nSound + 8)); i++) {
        if (!bDirect) {
            const uint32_t dwEntry = U32(U32(nSound) + 4 * size_t(i));
            size_t nAt = dwEntry >> 8;
            bool bPlays = false;
            for (uint32_t n = 0; n < (dwEntry & 0xff) && !bPlays; n++, nAt += size_t(U8(nAt + 4)) + 8)
                if ((U8(nAt) & 0x1f) <= EVENT_PLAY_VARIED) {
                    k.dwLoopCount = std::max<uint32_t>(k.dwLoopCount, U16(nAt + 6));
                    bPlays = true;
                }
            if (!bPlays)
                continue;
        }
        TrackLength kLength;
        if (!GetTrackLength(k.dwSoundIndex, i, kLength))
            return false;
        k.dwLength = std::max(k.dwLength, kLength.dwTotal);
    }
    return true;
}

// ---- Engine -------------------------------------------------------------------------------------------------------

IXACTEngine::IXACTEngine(const Parameters &k) : kParameters(k) { std::fill(std::begin(alCategoryVolume), std::end(alCategoryVolume), 0); }

IXACTEngine::~IXACTEngine() {
    while (!kSoundBanks.empty())
        kSoundBanks.back()->Release();
    while (!kWaveBanks.empty())
        kWaveBanks.back()->Release();
    ClearGraves();
}

namespace {
using fsw::import::xbox::WaveBank;

IXACTWaveBank *MakeWaveBank(IXACTEngine *pEngine, const WaveBank &kSource) {
    IXACTWaveBank *pBank = new IXACTWaveBank;
    pBank->pEngine = pEngine;
    pBank->strName = kSource.name;
    pBank->lDataOffset = kSource.dataOffset;
    pBank->kWaves.reserve(kSource.entries.size());
    for (const WaveBank::Entry &e : kSource.entries) {
        XactWave k;
        k.dwFormat = e.format;
        k.dwOffset = e.offset;
        k.dwSize = e.size;
        k.dwLoopStart = e.loopStart;
        k.dwLoopSize = e.loopSize;
        if (uint64_t(k.dwOffset) + k.dwSize > kSource.dataSize || uint64_t(k.dwLoopStart) + k.dwLoopSize > k.dwSize)
            k = XactWave();
        pBank->kWaves.push_back(k);
    }
    pEngine->kWaveBanks.push_back(pBank);
    return pBank;
}
}  // namespace

IXACTWaveBank *IXACTEngine::RegisterWaveBank(const uint8_t *pData, size_t nSize) {
    WaveBank k;
    if (!fsw::import::xbox::ReadWaveBank(fsw::import::xbox::Bytes(pData, nSize), nSize, k))
        return nullptr;
    IXACTWaveBank *pBank = MakeWaveBank(this, k);
    pBank->pData = pData + k.dataOffset;
    return pBank;
}

IXACTWaveBank *IXACTEngine::RegisterWaveBank(std::FILE *pFile, int64_t lOffset, bool bStreamed) {
    auto Read = [&](int64_t lAt, std::vector<uint8_t> &kOut) {
        return !std::fseek(pFile, long(lOffset + lAt), SEEK_SET) && std::fread(kOut.data(), 1, kOut.size(), pFile) == kOut.size();
    };
    WaveBank k;
    std::vector<uint8_t> kHead(fsw::import::xbox::kWaveBankHeader);
    bool bGood = !std::fseek(pFile, 0, SEEK_END);
    const int64_t lLength = bGood ? int64_t(std::ftell(pFile)) - lOffset : 0;
    bGood = bGood && Read(0, kHead);
    if (bGood) {
        const size_t nDirectory = fsw::import::xbox::WaveBankDirectorySize(kHead);
        bGood = nDirectory && int64_t(nDirectory) <= lLength;
        if (bGood) {
            kHead.resize(nDirectory);
            bGood = Read(0, kHead) && fsw::import::xbox::ReadWaveBank(kHead, uint64_t(lLength), k);
        }
    }
    std::vector<uint8_t> kData;
    if (bGood && !bStreamed) {
        kData.resize(k.dataSize);
        bGood = Read(k.dataOffset, kData);
    }
    if (!bGood) {
        std::fclose(pFile);
        return nullptr;
    }
    IXACTWaveBank *pBank = MakeWaveBank(this, k);
    if (bStreamed) {
        pBank->pSource = std::make_shared<XactSource>(pFile);
        pBank->lDataOffset += lOffset;
    } else {
        std::fclose(pFile);
        pBank->kData = std::move(kData);
        pBank->pData = pBank->kData.data();
    }
    return pBank;
}

IXACTWaveBank *IXACTEngine::RegisterWaves(const char *pszName, std::vector<XactWave> kWaves, std::vector<uint8_t> kData,
                                          std::FILE *pFile) {
    IXACTWaveBank *pBank = new IXACTWaveBank;
    pBank->pEngine = this;
    pBank->strName = pszName;
    pBank->kWaves = std::move(kWaves);
    pBank->kData = std::move(kData);
    pBank->pData = pBank->kData.data();
    if (pFile)
        pBank->pSource = std::make_shared<XactSource>(pFile);
    kWaveBanks.push_back(pBank);
    return pBank;
}

IXACTSoundBank *IXACTEngine::CreateSoundBank(const uint8_t *pData, size_t nSize) {
    if (nSize < 56 || std::memcmp(pData, "SDBK", 4))
        return nullptr;
    IXACTSoundBank *pBank = new IXACTSoundBank;
    pBank->pEngine = this;
    pBank->kData.assign(pData, pData + nSize);
    const char *pszName = reinterpret_cast<const char *>(pData) + 40;
    pBank->strName.assign(pszName, size_t(std::find(pszName, pszName + 16, '\0') - pszName));
    kSoundBanks.push_back(pBank);
    if (pBank->SoundAt(pBank->U16(28)) > nSize) {
        pBank->Release();
        return nullptr;
    }
    return pBank;
}

void IXACTEngine::SetListenerPosition(float x, float y, float z) {
    kMixer.kListener.Change([&](XactListener &k) { k.afPosition[0] = x, k.afPosition[1] = y, k.afPosition[2] = z; });
}

void IXACTEngine::SetListenerVelocity(float x, float y, float z) {
    kMixer.kListener.Change([&](XactListener &k) { k.afVelocity[0] = x, k.afVelocity[1] = y, k.afVelocity[2] = z; });
}

void IXACTEngine::SetListenerOrientation(const float afFront[3], const float afTop[3]) {
    kMixer.kListener.Change([&](XactListener &k) {
        std::copy(afFront, afFront + 3, k.afFront);
        std::copy(afTop, afTop + 3, k.afTop);
    });
}

void IXACTEngine::SetCategoryVolume(uint32_t dwCategory, int lVolume) {
    alCategoryVolume[dwCategory & 0xff] = lVolume;
    for (XactSound *pSound : kActiveSounds)
        if (dwCategory == XACT_CATEGORY_ALL || pSound->Category() == dwCategory)
            pSound->UpdateVolume();
}

int IXACTEngine::GetCategoryVolume(uint32_t dwCategory) const { return alCategoryVolume[dwCategory & 0xff]; }

void IXACTEngine::GlobalPause(uint32_t dwCategory, bool bPause) {
    const std::vector<XactSound *> kSounds = kActiveSounds;
    for (XactSound *pSound : kSounds)
        if (dwCategory == XACT_CATEGORY_ALL || pSound->Category() == dwCategory)
            pSound->Pause(bPause);
}

void IXACTEngine::SetVariable(uint32_t dwVariable, uint16_t wValue) {
    if (dwVariable >= 32)
        return;
    awVariables[dwVariable] = wValue;
    for (IXACTSoundCue *pCue : kCues)
        if (pCue->IsInteractive() && pCue->dwVariable == dwVariable)
            pCue->bVariableChanged = true;
}

void IXACTEngine::StopAllCues() {
    for (IXACTSoundBank *pBank : kSoundBanks)
        pBank->Stop(0xffffffff, XACT_FLAG_STOP_IMMEDIATE);
}

bool IXACTEngine::GetNotification(XactNotification &kNotification) {
    if (kNotifications.empty())
        return false;
    kNotification = kNotifications.front();
    kNotifications.erase(kNotifications.begin());
    nNotifications--;
    return true;
}

void IXACTEngine::DoWork() {
    ClearGraves();
    const std::vector<IXACTSoundCue *> kAllCues = kCues;
    for (IXACTSoundCue *pCue : kAllCues)
        if (pCue->dwRefCount)
            pCue->DoWork();
    const std::vector<XactSound *> kSounds = kActiveSounds;
    for (XactSound *pSound : kSounds) {
        for (auto &pTrack : pSound->kTracks)
            if (pTrack->bVoice)
                pTrack->kVoice.ReadAhead();
        pSound->DoWork();
    }
    if (pReader)
        pReader->Report();
}

void IXACTEngine::ReadInBackground() {
    const auto kLock = Lock();
    if (!pReader)
        pReader = std::make_unique<XactReader>();
}

std::unique_lock<std::recursive_mutex> IXACTEngine::Lock() {
    std::unique_lock kLock(kMutex, std::try_to_lock);
    if (!kLock) {
        const std::lock_guard kMine(kTurn);
        kLock.lock();
    }
    DoOrders();
    return kLock;
}

void IXACTEngine::DoOrders() {
    if (!bOrders)
        return;
    {
        const std::lock_guard kLock(kOrderMutex);
        kOrdersNow.swap(kOrders);
        bOrders = false;
    }
    for (const Order &k : kOrdersNow)
        k.pfn(k.ab);
    kOrdersNow.clear();
}

void IXACTEngine::Render(int16_t *pStereo, size_t nFrames) {
    while (nFrames) {
        if (!nBlockLeft) {
            std::unique_lock kLock(kMutex, std::defer_lock);
            {
                const std::lock_guard kMine(kTurn);
                kLock.lock();
            }
            DoOrders();
            Dispatch();
            kMixer.RenderFrame(asBlock);
            qwFrames += XactMixer::FRAME;
            nBlockLeft = XactMixer::FRAME;
        }
        const size_t n = std::min(nFrames, nBlockLeft);
        std::memcpy(pStereo, asBlock + 2 * (XactMixer::FRAME - nBlockLeft), 2 * n * sizeof(int16_t));
        pStereo += 2 * n;
        nFrames -= n;
        nBlockLeft -= n;
    }
}

uint32_t IXACTEngine::Rand(uint32_t dwRange) {
    dwRandom = dwRandom * 0x19660d + 0x3c6ef35f;
    return uint32_t(uint64_t(dwRandom) * dwRange >> 32);
}

void IXACTEngine::Bury(XactSound *pSound) { kDeadSounds.emplace_back(pSound); }

void IXACTEngine::Bury(IXACTSoundCue *pCue) {
    kCues.erase(std::remove(kCues.begin(), kCues.end(), pCue), kCues.end());
    auto &kBankCues = pCue->pBank->kCues;
    kBankCues.erase(std::remove(kBankCues.begin(), kBankCues.end(), pCue), kBankCues.end());
    kDeadCues.emplace_back(pCue);
}

void IXACTEngine::ClearGraves() {
    kDeadSounds.clear();
    kDeadCues.clear();
}

}  // namespace fswth
