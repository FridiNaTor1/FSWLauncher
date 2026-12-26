#include "fswth/runtime/xact_voice.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

#include "engine/once.h"
#include "fswth/runtime/xact.h"
#include "fswth/sound/XADPCM.h"
#include "scene/float4.h"

namespace fswth {

using fsw::scene::F4;

static constexpr int RATE = 48000;
static constexpr float PI = 3.14159265358979f;

uint32_t XactNewNumber() {
    static std::atomic<uint32_t> s_dwLast{0};
    return s_dwLast.fetch_add(1, std::memory_order_relaxed) + 1;
}

float XactVolumeToGain(int lVolume) {
    const auto &kGain = fsw::Once([]() -> auto & {
        static const std::vector<float> s_kGain = [] {
            std::vector<float> k(10001);
            for (int i = 1; i < 10000; i++)
                k[size_t(i)] = std::pow(10.0f, float(-i) / 2000.0f);
            k[0] = 1.0f;
            return k;
        }();
        return s_kGain;
    });
    return kGain[size_t(std::clamp(-lVolume, 0, 10000))];
}

int XactGainToVolume(float fGain) {
    if (fGain >= 1.0f)
        return 0;
    return fGain <= 0.00001f ? -10000 : std::max(int(std::lround(2000.0f * std::log10(fGain))), -10000);
}

double XactPitchToRatio(int lPitch) {
    struct Roots {
        double af[12];
        Roots() {
            double f = 2.0;
            for (int i = 11; i >= 0; i--)
                af[i] = f = std::sqrt(f);
        }
    };
    const Roots &kRoots = fsw::Once([]() -> auto & {
        static const Roots s_kRoots;
        return s_kRoots;
    });
    double fRatio = std::ldexp(1.0, lPitch >> 12);
    for (int i = 0; i < 12; i++)
        if (lPitch >> i & 1)
            fRatio *= kRoots.af[i];
    return fRatio;
}

bool XactWave::IsValid() const {
    if (Channels() < 1 || Channels() > 2 || !Rate() || (dwFormat & 3) > SPU || (IsSpu() && Channels() == 2 && !dwInterleave))
        return false;
    return dwSize >= BlockBytes();
}

void XactBins::Clear() {
    alVolume.fill(-10000);
    abChannel.fill(0);
}

void XactBins::Set(const _DSMIXBINVOLUMEPAIR *pPairs, uint32_t dwCount) {
    Clear();
    for (uint32_t i = 0; i < dwCount; i++)
        Add(pPairs[i].dwMixBin, pPairs[i].lVolume, int(i & 1));
}

void XactBins::Add(uint32_t dwBin, int lVolume, int iChannel) {
    if (dwBin >= XACT_BIN_COUNT)
        return;
    alVolume[dwBin] = std::clamp(lVolume, -10000, 0);
    abChannel[dwBin] = uint8_t(iChannel);
}

// ---- Samples, by fours --------------------------------------------------------------------------------------------

namespace {
// a + b * c
F4 AddProduct(F4 a, F4 b, F4 c) {
#if defined(__ARM_NEON)
    return {vmlaq_f32(a.v, b.v, c.v)};
#else
    return a + b * c;
#endif
}

// a + b * lane LANE of c
template <int LANE>
F4 AddProductLane(F4 a, F4 b, F4 c) {
#if defined(__ARM_NEON)
    if constexpr (LANE < 2)
        return {vmlaq_lane_f32(a.v, b.v, vget_low_f32(c.v), LANE)};
    else
        return {vmlaq_lane_f32(a.v, b.v, vget_high_f32(c.v), LANE - 2)};
#else
    return a + b * c.template lane<LANE>();
#endif
}

// nCount samples; up to three more are read and written
void ToFloats(const short *pFrom, uint32_t nCount, float *pTo) {
#if defined(__ARM_NEON)
    for (uint32_t i = 0; i < nCount; i += 4)
        vst1q_f32(pTo + i, vcvtq_f32_s32(vmovl_s16(vld1_s16(pFrom + i))));
#else
    std::copy_n(pFrom, nCount, pTo);
#endif
}

// The same for two channels that alternate
void ToFloats(const short *pFrom, uint32_t nCount, float *pLeft, float *pRight) {
#if defined(__ARM_NEON)
    for (uint32_t i = 0; i < nCount; i += 4) {
        const int16x4x2_t k = vld2_s16(pFrom + 2 * i);
        vst1q_f32(pLeft + i, vcvtq_f32_s32(vmovl_s16(k.val[0])));
        vst1q_f32(pRight + i, vcvtq_f32_s32(vmovl_s16(k.val[1])));
    }
#else
    for (uint32_t i = 0; i < nCount; i++)
        pLeft[i] = pFrom[2 * i], pRight[i] = pFrom[2 * i + 1];
#endif
}

void ToStereo(const float *pLeft, const float *pRight, int16_t *pStereo) {
#if defined(__ARM_NEON)
    const auto Whole = [](const float *p) {
        return vcombine_s16(vqmovn_s32(vcvtq_s32_f32(vld1q_f32(p))), vqmovn_s32(vcvtq_s32_f32(vld1q_f32(p + 4))));
    };
    for (int n = 0; n < XactMixer::FRAME; n += 8) {
        const int16x8x2_t Both{{Whole(pLeft + n), Whole(pRight + n)}};  // (Clang's vst2q_s16 is a macro)
        vst2q_s16(pStereo + 2 * n, Both);
    }
#else
    for (int n = 0; n < XactMixer::FRAME; n++) {
        pStereo[2 * n] = int16_t(std::clamp(pLeft[n], -32768.0f, 32767.0f));
        pStereo[2 * n + 1] = int16_t(std::clamp(pRight[n], -32768.0f, 32767.0f));
    }
#endif
}

// The fractions of the places in a wave, by fours
class Parts {
public:
#if defined(__ARM_NEON)
    Parts(uint32_t dwAt, uint32_t dwStep) : _kStep(vdupq_n_u32(4 * dwStep)) {
        const uint32_t adw[4] = {dwAt, dwAt + dwStep, dwAt + 2 * dwStep, dwAt + 3 * dwStep};
        _kAt = vld1q_u32(adw);
    }
    F4 Next() {
        const F4 t = {vcvtq_n_f32_u32(_kAt, 32)};
        _kAt = vaddq_u32(_kAt, _kStep);
        return t;
    }

private:
    uint32x4_t _kAt, _kStep;
#else
    Parts(uint32_t dwAt, uint32_t dwStep) : _dwAt(dwAt), _dwStep(dwStep) {}
    F4 Next() {
        float af[4];
        for (float &f : af) {
            f = float(_dwAt) * (1.0f / 4294967296.0f);
            _dwAt += _dwStep;
        }
        return F4::load(af);
    }

private:
    uint32_t _dwAt, _dwStep;
#endif
};

// Two fours that are worked on together: each step of one falls into the time in which the other waits for its last
struct Pair {
    F4 a, b;
    friend Pair operator+(const Pair &x, const Pair &y) { return {x.a + y.a, x.b + y.b}; }
    friend Pair operator-(const Pair &x, const Pair &y) { return {x.a - y.a, x.b - y.b}; }
    friend Pair operator*(const Pair &x, F4 y) { return {x.a * y, x.b * y}; }
};

Pair AddProduct(const Pair &x, const Pair &y, const Pair &z) { return {AddProduct(x.a, y.a, z.a), AddProduct(x.b, y.b, z.b)}; }

template <int LANE>
Pair AddProductLane(const Pair &x, const Pair &y, const Pair &z) {
    return {AddProductLane<LANE>(x.a, y.a, z.a), AddProductLane<LANE>(x.b, y.b, z.b)};
}

// Between the second and the third of four frames of the wave: each of them for four samples of the output
void Interpolate(const float *pWave, uint64_t qwAt, uint64_t qwStep, float *pOut) {
    Parts kParts{uint32_t(qwAt), uint32_t(qwStep)};
    const F4 kHalf = F4::all(0.5f), kThree = F4::all(3.0f);
    for (int n = 0; n < XactMixer::FRAME; n += 8) {
        const uint64_t qw1 = qwAt + qwStep, qw2 = qw1 + qwStep, qw3 = qw2 + qwStep, qw4 = qw3 + qwStep;
        const uint64_t qw5 = qw4 + qwStep, qw6 = qw5 + qwStep, qw7 = qw6 + qwStep;
        Pair a = {F4::load(pWave + (qwAt >> 32)), F4::load(pWave + (qw4 >> 32))};
        Pair b = {F4::load(pWave + (qw1 >> 32)), F4::load(pWave + (qw5 >> 32))};
        Pair d = {F4::load(pWave + (qw2 >> 32)), F4::load(pWave + (qw6 >> 32))};
        Pair e = {F4::load(pWave + (qw3 >> 32)), F4::load(pWave + (qw7 >> 32))};
        qwAt = qw7 + qwStep;
        Transpose(a.a, b.a, d.a, e.a);
        Transpose(a.b, b.b, d.b, e.b);
        const Pair one = d - a, three = (b - d) * kThree + (e - a), two = (a - b) + (a - b) + (one - three);
        const F4 t = kParts.Next();
        const Pair part = {t, kParts.Next()};
        const Pair r = AddProduct(b, part * kHalf, AddProduct(one, part, AddProduct(two, part, three)));
        r.a.store(pOut + n);
        r.b.store(pOut + n + 4);
    }
}

// pTo += pIn * fGain
void MixIn(float *pTo, const float *pIn, float fGain) {
    const F4 g = F4::all(fGain);
    for (int n = 0; n < XactMixer::FRAME; n += 16) {
        const F4 a = AddProduct(F4::load(pTo + n), F4::load(pIn + n), g);
        const F4 b = AddProduct(F4::load(pTo + n + 4), F4::load(pIn + n + 4), g);
        const F4 c = AddProduct(F4::load(pTo + n + 8), F4::load(pIn + n + 8), g);
        const F4 d = AddProduct(F4::load(pTo + n + 12), F4::load(pIn + n + 12), g);
        a.store(pTo + n);
        b.store(pTo + n + 4);
        c.store(pTo + n + 8);
        d.store(pTo + n + 12);
    }
}

// The same from one loudness to another in the steps of the chip
void MixIn(float *pTo, const float *pIn, float fNow, float fTarget) {
    const float fStep = (fTarget - fNow) / float(XactMixer::FRAME);
    const float afFirst[4] = {fNow + fStep, fNow + 2.0f * fStep, fNow + 3.0f * fStep, fNow + 4.0f * fStep};
    F4 g = F4::load(afFirst);
    const F4 step = F4::all(4.0f * fStep);
    for (int n = 0; n < XactMixer::FRAME; n += 4, g = g + step)
        AddProduct(F4::load(pTo + n), F4::load(pIn + n), g).store(pTo + n);
}

// Two low passes: four samples at a time from the four before the filter and the last one behind it
void LowPasses(XactLowPass &kFirst, const float *pIn, float *pOut, XactLowPass &kSecond, const float *pIn2, float *pOut2) {
    float aafIn[2][7] = {}, aafBack[2][4];
    for (size_t i = 0; i < 2; i++) {
        const float f = i ? kSecond.fBack : kFirst.fBack, f2 = f * f, g = 1.0f - f;
        aafIn[i][3] = g, aafIn[i][4] = g * f, aafIn[i][5] = g * f2, aafIn[i][6] = g * f2 * f;
        aafBack[i][0] = f, aafBack[i][1] = f2, aafBack[i][2] = f2 * f, aafBack[i][3] = f2 * f2;
    }
    const auto In = [&](size_t i) { return Pair{F4::load(aafIn[0] + i), F4::load(aafIn[1] + i)}; };
    const Pair k0 = In(3), k1 = In(2), k2 = In(1), k3 = In(0), back = {F4::load(aafBack[0]), F4::load(aafBack[1])};
    Pair y = {F4::load(kFirst.afLast.data()), F4::load(kSecond.afLast.data())};
    for (int n = 0; n < XactMixer::FRAME; n += 4) {
        const Pair x = {F4::load(pIn + n), F4::load(pIn2 + n)};
        const Pair early = {k0.a * x.a.lane<0>(), k0.b * x.b.lane<0>()}, late = {k2.a * x.a.lane<2>(), k2.b * x.b.lane<2>()};
        y = AddProductLane<3>(AddProductLane<1>(early, k1, x) + AddProductLane<3>(late, k3, x), back, y);
        y.a.store(pOut + n);
        y.b.store(pOut2 + n);
    }
    y.a.store(kFirst.afLast.data());
    y.b.store(kSecond.afLast.data());
}
}  // namespace

// ---- Ways to the outputs ------------------------------------------------------------------------------------------

void XactWays::Set(const std::array<float, COUNT> &afGains, float fGain) {
    dwTarget = 0;
    for (size_t i = 0; i < COUNT; i++) {
        afTarget[i] = afGains[i] * fGain;
        dwTarget |= uint32_t(afTarget[i] != 0.0f) << i;
    }
    bSteady = false;
}

void XactWays::Jump(bool bFromSilence) {
    if (bFromSilence)
        afNow.fill(0.0f);
    else
        afNow = afTarget;
    dwNow = bFromSilence ? 0 : dwTarget;
    bSteady = !bFromSilence;
}

// Six speakers and the effect bins into two channels
// STAND-IN: the effect sends (the game's own effect program) are mixed as they are.
static void AddBin(std::array<float, XactWays::COUNT> &afGain, int iBin, int iChannel, float fGain) {
    int iOutput = XactWays::LEFT + (iBin & 1);
    if (iBin == XACT_BIN_REVERB)
        iOutput = XactWays::REVERB;
    else if (iBin == XACT_BIN_CENTER || iBin == XACT_BIN_LFE || iBin >= XACT_BIN_FX)
        iOutput = XactWays::BOTH;
    if (iBin == XACT_BIN_LFE)
        fGain *= 0.5f;
    else if (iOutput == XactWays::BOTH || iBin == XACT_BIN_BACK_LEFT || iBin == XACT_BIN_BACK_RIGHT)
        fGain *= 0.7071f;
    afGain[size_t(2 * iOutput + iChannel)] += fGain;
}

// ---- Voices -------------------------------------------------------------------------------------------------------

void XactVoice::SetSubmix(std::shared_ptr<XactSubmix> pTarget) {
    if (pSubmix)
        pSubmix->nVoices--;
    pSubmix = std::move(pTarget);
    if (pSubmix)
        pSubmix->nVoices++;
}

const std::shared_ptr<XactStream> &XactVoice::StreamOf(IXACTWaveBank &kBank, const XactWave &k) {
    const int64_t lOffset = kBank.lDataOffset + k.dwOffset;
    for (const auto &p : kStreams)
        if (p->IsOf(kBank.pSource, lOffset, k.StoredBytes()))
            return p;
    return kStreams.emplace_back(std::make_shared<XactStream>(kBank.pSource, kBank.pEngine->pReader.get(), lOffset, k.StoredBytes(),
            k.UnitBytes(), uint32_t(k.Rate()) / k.BlockFrames() * k.BlockBytes()));
}

void XactVoice::SetWave(IXACTWaveBank *pBank, int iWave, const XactWave &kNewWave, const uint8_t *pData,
                        uint32_t dwStartFrame, int iLoops, bool bContinue) {
    kWave = kNewWave;
    pWaveData = pBank ? nullptr : pData;
    pStream = nullptr;
    if (!bContinue || kStreams.size() > MOST_STREAMS)
        kStreams.clear();
    if (pBank)
        pStream = StreamOf(*pBank, kWave);
    dwEnd = kWave.Frames(kWave.dwSize);
    dwLoopStart = kWave.Frames(kWave.dwLoopStart);
    dwLoopEnd = kWave.dwLoopSize ? std::min(dwLoopStart + kWave.Frames(kWave.dwLoopSize), dwEnd) : dwEnd;
    if (dwLoopStart >= dwLoopEnd)
        dwLoopStart = 0, dwLoopEnd = dwEnd;
    iLoopsLeft = iLoops;
    dwFrame = std::min(dwStartFrame, dwEnd);
    dwBlock = ~0u;
    akSpu[0] = akSpu[1] = {};
    bEnded = false;
    if (!bContinue) {
        std::memset(aafHistory, 0, sizeof aafHistory);
        qwPosition = uint64_t(3) << 32;  // three silent frames, then the first one
    }
}

void XactVoice::RestartPass(int iLoops) {
    iLoopsLeft = iLoops;
    dwFrame = 0;
    bEnded = false;
}

void XactVoice::Rewind(int iLoops) {
    RestartPass(iLoops);
    std::memset(aafHistory, 0, sizeof aafHistory);
    qwPosition = uint64_t(3) << 32;
}

void XactVoice::EndPass() {
    iLoopsLeft = 0;
    dwFrame = dwEnd;
}

void XactVoice::Expect(IXACTWaveBank &kBank, const XactWave &kNext) {
    if (!kBank.pEngine->pReader || kStreams.size() >= MOST_STREAMS)
        return;
    static constexpr uint32_t s_dwBeginning = 0;
    if (const auto &p = StreamOf(kBank, kNext); p != pStream)
        p->Want(&s_dwBeginning, 1);
}

XactVoice::Way XactVoice::Ahead() const {
    Way w{dwFrame, dwEnd, iLoopsLeft != 0};
    if (iLoopsLeft && dwFrame >= dwLoopEnd) {  // it goes back first, as in Fetch
        w.dwFrom = dwLoopStart + (dwFrame - dwLoopEnd) % (dwLoopEnd - dwLoopStart);
        w.bLoops = iLoopsLeft != 1;
    }
    if (w.bLoops)
        w.dwTo = dwLoopEnd;
    return w;
}

void XactVoice::ReadAhead() {
    if (!pStream)
        return;
    // In the order they will play; at the end the beginning is ready for another pass
    std::array<uint32_t, XactStream::PIECES> adwPieces;
    int nPieces = 0;
    const auto Add = [&](uint32_t dwFrom, uint32_t dwTo) {
        if (dwFrom >= dwTo)
            return;
        const uint32_t dwLast = pStream->PieceOf(kWave.UnitAt(dwTo - 1));
        for (uint32_t i = pStream->PieceOf(kWave.UnitAt(dwFrom)); i <= dwLast && nPieces < XactStream::PIECES; i++)
            if (std::find(adwPieces.begin(), adwPieces.begin() + nPieces, i) == adwPieces.begin() + nPieces)
                adwPieces[size_t(nPieces++)] = i;
    };
    const Way w = Ahead();
    Add(w.dwFrom, w.dwTo);
    if (w.bLoops)
        Add(dwLoopStart, dwLoopEnd);
    if (pfnPassEnd)
        Add(0, dwEnd);
    pStream->Want(adwPieces.data(), nPieces);
}

bool XactVoice::IsReady() const {
    if (!pStream || !pStream->IsReadAhead())
        return true;
    constexpr uint32_t dwMost = 4 * XactMixer::FRAME + 4;  // of the wave for one frame of the mixer
    const auto Has = [this](uint32_t dwFrom, uint32_t dwTo) {
        return dwFrom >= dwTo || (pStream->Get(kWave.UnitAt(dwFrom)) && pStream->Get(kWave.UnitAt(dwTo - 1)));
    };
    const Way w = Ahead();
    return Has(w.dwFrom, std::min(w.dwFrom + dwMost, w.dwTo)) &&
           (!w.bLoops || w.dwFrom + dwMost <= w.dwTo || Has(dwLoopStart, std::min(dwLoopStart + dwMost, dwLoopEnd)));
}

// The unit at dwAt; null: it isn't read yet
const uint8_t *XactVoice::Stored(uint32_t dwAt) {
    if (!pStream)
        return pWaveData + dwAt;
    const uint8_t *pData = pStream->Get(dwAt);
    if (!pData) {
        ReadAhead();
        pData = pStream->Get(dwAt);
        bLate = !pData;
    }
    return pData;
}

void XactVoice::Play() {
    if (!bPlaying) {
        bPlaying = dwEnd > 0;
        bReleasing = false;
        iAmplitudePhase = iAmplitudeCount = iFilterPhase = iFilterCount = 0;
        fAmplitudeLevel = kAmplitude.bOn ? 0.0f : 1.0f;
        fFilterLevel = 0.0f;
        dwOscillatorTime = 0;
        bGains = false;
    }
    bPaused = false;
}

void XactVoice::Stop(bool bEnvelope) {
    if (!bPlaying)
        return;
    if (bEnvelope) {
        ExitLoop();
        if (kAmplitude.bOn && kAmplitude.iRelease && !bPaused) {
            if (!bReleasing) {
                bReleasing = true;
                iAmplitudeCount = kAmplitude.iRelease * 16;
                iFilterCount = kFilterEnvelope.iRelease * 16;
            }
            return;
        }
    }
    bPlaying = false;
}

// The next frames of the wave, following its loops; less than nCount at its end. A wave with one channel leaves the
// right one alone, unless it is there already: bRight.
int XactVoice::Fetch(float (*paafWave)[WAVE], int nCount, bool &bRight) {
    int nDone = 0;
    while (nDone < nCount) {
        if (iLoopsLeft && dwFrame >= dwLoopEnd) {
            dwFrame = dwLoopStart + (dwFrame - dwLoopEnd) % (dwLoopEnd - dwLoopStart);
            if (iLoopsLeft > 0)
                iLoopsLeft--;
        }
        if (dwFrame >= dwEnd && (!pfnPassEnd || !pfnPassEnd() || dwFrame >= dwEnd))
            break;
        const uint32_t nChannels = uint32_t(kWave.Channels());
        if (nChannels == 2 && !bRight) {
            std::copy_n(paafWave[0], HISTORY + nDone, paafWave[1]);
            bRight = true;
        }
        // As many as lie one after the other in the wave
        uint32_t dwRun = std::min(uint32_t(nCount - nDone), (iLoopsLeft && dwFrame < dwLoopEnd ? dwLoopEnd : dwEnd) - dwFrame);
        float *pLeft = paafWave[0] + HISTORY + nDone, *pRight = paafWave[1] + HISTORY + nDone;
        if (kWave.IsAdpcm()) {
            const uint32_t dwAt = dwFrame % 64;
            dwRun = std::min(dwRun, 64 - dwAt);
            if (const uint32_t dwNewBlock = dwFrame / 64; dwNewBlock != dwBlock) {
                const uint8_t *pData = Stored(kWave.UnitAt(dwFrame));
                if (!pData)
                    break;
                dwBlock = dwNewBlock;
                if (nChannels == 2)
                    XADPCMDecodeStereoBlock(asBlock.data(), pData);
                else
                    XADPCMDecodeMonoBlock(asBlock.data(), pData);
            }
            if (nChannels == 2)
                ToFloats(&asBlock[2 * dwAt], dwRun, pLeft, pRight);
            else
                ToFloats(&asBlock[dwAt], dwRun, pLeft);
        } else if (kWave.IsSpu()) {
            const uint32_t dwAt = dwFrame % 28;
            dwRun = std::min(dwRun, 28 - dwAt);
            if (const uint32_t dwNewBlock = dwFrame / 28; dwNewBlock != dwBlock) {
                const uint8_t *pData = Stored(kWave.UnitAt(dwFrame));
                if (!pData)
                    break;
                dwBlock = dwNewBlock;
                const uint32_t dwBlocks = std::max(kWave.dwInterleave / 16, 1u);  // of a channel at a time
                for (uint32_t i = 0; i < nChannels; i++)
                    akSpu[i].DecodeBlock(pData + 16 * (nChannels == 2 ? i * dwBlocks + dwBlock % dwBlocks : 0), &asBlock[28 * i]);
            }
            ToFloats(&asBlock[dwAt], dwRun, pLeft);
            if (nChannels == 2)
                ToFloats(&asBlock[dwAt + 28], dwRun, pRight);
        } else {
            const uint32_t dwUnit = kWave.UnitAt(dwFrame);
            const uint8_t *pData = Stored(dwUnit);
            if (!pData)
                break;
            if (pStream)
                dwRun = std::min(dwRun, pStream->Together(dwUnit) / kWave.BlockBytes());
            if (kWave.dwFormat >> 31) {
                // (a wave can begin at any byte)
                short as[64 + 8];
                dwRun = std::min(dwRun, 64 / nChannels);
                std::memcpy(as, pData, 2 * nChannels * dwRun);
                if (nChannels == 2)
                    ToFloats(as, dwRun, pLeft, pRight);
                else
                    ToFloats(as, dwRun, pLeft);
            } else {
                for (uint32_t i = 0; i < dwRun; i++, pData += nChannels) {
                    pLeft[i] = float((int(pData[0]) - 128) * 256);
                    if (nChannels == 2)
                        pRight[i] = float((int(pData[1]) - 128) * 256);
                }
            }
        }
        if (nChannels == 1 && bRight)
            std::copy_n(pLeft, dwRun, pRight);
        dwFrame += dwRun;
        nDone += int(dwRun);
    }
    return nDone;
}

// One step (32 samples) of delay, attack, hold, decay and sustain; the release counts down. Attack is a straight line,
// decay and release fall by 96 dB in their time.
static bool StepEnvelope(const XactEnvelope &kEnvelope, bool bReleasing, int &iPhase, int &iCount, float &fLevel) {
    static const float s_fFall = std::log(10.0f) * 96.0f / 20.0f;
    if (bReleasing) {
        if (iCount-- <= 0 || !kEnvelope.iRelease)
            return false;
        fLevel *= std::exp(-s_fFall / float(kEnvelope.iRelease * 16));
        return true;
    }
    const int aiLength[4] = {kEnvelope.iDelay, kEnvelope.iAttack, kEnvelope.iHold, kEnvelope.iDecay};
    while (iPhase < 4 && iCount >= aiLength[iPhase] * 16) {
        iPhase++;
        iCount = 0;
    }
    const float fSustain = float(kEnvelope.iSustain) / 255.0f;
    switch (iPhase) {
    case 0: fLevel = 0.0f; break;
    case 1: fLevel = float(iCount + 1) / float(kEnvelope.iAttack * 16); break;
    case 2: fLevel = 1.0f; break;
    case 3: fLevel = std::max(std::exp(-s_fFall * float(iCount) / float(kEnvelope.iDecay * 16)), fSustain); break;
    default: fLevel = fSustain; break;
    }
    iCount++;
    return true;
}

// INFERRED: the chip's oscillator is a triangle; its speed is taken as delta / 32768 of a period per 32 samples.
static float Oscillate(const XactOscillator &kOscillator, uint32_t dwTime) {
    if (!kOscillator.iDelta || dwTime < uint32_t(kOscillator.iDelay) * 16)
        return 0.0f;
    const uint32_t dwPhase = (dwTime - uint32_t(kOscillator.iDelay) * 16) * uint32_t(kOscillator.iDelta) & 0x7fff;
    const float f = float(dwPhase) / 8192.0f;  // 0 .. 4
    return f < 1.0f ? f : f < 3.0f ? 2.0f - f : f - 4.0f;
}

// ---- Placing sounds -----------------------------------------------------------------------------------------------

namespace {
struct Placement {
    float afDirection[3];
    float fDistance;
};

float Dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Placement Place(const XactPlace &k, const XactListener &kListener) {
    Placement p;
    for (int i = 0; i < 3; i++)
        p.afDirection[i] = k.afPosition[i] - (k.dwMode == 1 ? 0.0f : kListener.afPosition[i]);
    p.fDistance = std::sqrt(Dot(p.afDirection, p.afDirection));
    for (float &f : p.afDirection)
        f = p.fDistance > 0.0f ? f / p.fDistance : 0.0f;
    return p;
}

float DistanceGain(const XactDistances &k, float fDistance) {
    fDistance *= k.fDistanceFactor;
    if (fDistance <= k.fMinDistance || k.fMinDistance <= 0.0f)
        return 1.0f;
    fDistance = std::min(fDistance, k.fMaxDistance);
    return 1.0f / (1.0f + std::max((fDistance / k.fMinDistance - 1.0f) * k.fRolloffFactor, 0.0f));
}

// The pitch decides when a sound ends: + - * / and the square root only.
double DopplerRatio(const XactPlace &k, const XactDistances &kDistances, const XactListener &kListener, const Placement &p) {
    float afVelocity[3];
    for (int i = 0; i < 3; i++)
        afVelocity[i] = k.afVelocity[i] - (k.dwMode == 1 ? 0.0f : kListener.afVelocity[i]);
    const float fReceding = Dot(afVelocity, p.afDirection) * kDistances.fDistanceFactor * kDistances.fDopplerFactor;
    if (fReceding == 0.0f)
        return 1.0;
    if (fReceding <= -171.5f)
        return 2.0;
    return 343.0 / (343.0 + double(std::min(fReceding, 87465.0f)));
}

// The feedback of a one pole low pass that lets fGain through at fReference
float LowPass(int lVolume, float fReference) {
    const float fGain = std::max(XactVolumeToGain(lVolume), 0.001f);
    if (fGain >= 0.9999f)
        return 0.0f;
    const float g = fGain * fGain, c = std::cos(2.0f * PI * fReference / float(RATE));
    const float b = 1.0f - g * c;
    return std::clamp((b - std::sqrt(std::max(b * b - (1.0f - g) * (1.0f - g), 0.0f))) / (1.0f - g), 0.0f, 0.999f);
}
}  // namespace

// ---- Room reverb --------------------------------------------------------------------------------------------------

// The listener's I3DL2 room: early reflections as single echoes, the late part as a ring of eight delay lines.
// STAND-IN: the console's effect program is not reproduced, only its parameters are followed.
struct XactMixer::Reverb {
    static constexpr int LINES = 8;
    static constexpr int INPUT = 32768;
    _DSI3DL2LISTENER kListener{};
    std::vector<float> kInput = std::vector<float>(INPUT + FRAME);  // the first frame is there again behind the last one
    std::array<std::vector<float>, LINES> akLine;
    std::array<int, LINES> aiAt{};
    std::array<float, LINES> afGain{};
    std::array<XactLowPass, LINES> akDamp;
    XactLowPass kRoomFilter;
    float fRoom = 0.0f, fEarly = 0.0f, fLate = 0.0f;
    int iInput = 0, iEarlyDelay = 0, iLateDelay = 0;
    bool bOn = false;
    int nQuiet = 1 << 30;  // frames since the last input

    Reverb() {
        static constexpr int s_aiLength[LINES] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2833};
        for (int i = 0; i < LINES; i++)
            akLine[size_t(i)].assign(size_t(s_aiLength[i]), 0.0f);
    }

    void Set(const _DSI3DL2LISTENER &k) {
        kListener = k;
        fRoom = XactVolumeToGain(k.lRoom);
        bOn = fRoom > 0.0f && k.lReflections + k.lReverb > -20000;
        const float fReference = std::clamp(k.flHFReference, 20.0f, 20000.0f);
        kRoomFilter.fBack = LowPass(k.lRoomHF, fReference);
        auto Gain = [](int l) { return l <= -10000 ? 0.0f : std::pow(10.0f, float(l) / 2000.0f); };
        fEarly = Gain(k.lReflections);
        fLate = Gain(k.lReverb) * 0.35f;
        iEarlyDelay = std::clamp(int(k.flReflectionsDelay * RATE), 1, 14400);
        iLateDelay = std::clamp(iEarlyDelay + int(k.flReverbDelay * RATE), 1, 19200);
        const float fTime = std::clamp(k.flDecayTime, 0.1f, 20.0f);
        for (size_t i = 0; i < LINES; i++) {
            const float fSeconds = float(akLine[i].size()) / float(RATE);
            const float fDecibels = -60.0f * fSeconds / fTime;
            afGain[i] = std::pow(10.0f, fDecibels / 20.0f);
            const float fRatio = std::clamp(k.flDecayHFRatio, 0.1f, 1.0f);
            akDamp[i].fBack = LowPass(int(100.0f * (fDecibels / fRatio - fDecibels)), fReference);
        }
    }

    void Render(const float *pInput, float *pLeft, float *pRight) {
        if (pInput)
            nQuiet = 0;
        else if ((nQuiet += FRAME) > int(kListener.flDecayTime * RATE * 1.5f) + 19200)
            return;
        // A frame at a time: the lines are longer than one, and an echo is read when all of the input is written
        alignas(16) float afIn[FRAME] = {}, afUnused[FRAME], aafLine[LINES][FRAME], afSum[FRAME] = {};
        if (pInput)
            MixIn(afIn, pInput, fRoom);
        float *const pNow = &kInput[size_t(iInput)];
        XactLowPass kUnused;
        LowPasses(kRoomFilter, afIn, pNow, kUnused, afIn, afUnused);
        if (!iInput)
            std::copy_n(pNow, FRAME, &kInput[INPUT]);
        const auto Tap = [&](int iDelay) { return &kInput[size_t((iInput - iDelay) & (INPUT - 1))]; };
        // Echoes of the first reflections, relative to their delay (samples)
        static constexpr int s_aiEcho[2][3] = {{0, 331, 797}, {97, 439, 911}};
        for (int i = 0; i < 3; i++) {
            MixIn(pLeft, Tap(iEarlyDelay + s_aiEcho[0][i]), (0.58f - 0.12f * float(i)) * fEarly);
            MixIn(pRight, Tap(iEarlyDelay + s_aiEcho[1][i]), (0.58f - 0.12f * float(i)) * fEarly);
        }
        // What comes out of the lines, dulled and quieter
        const auto Parts = [&](size_t i) { return std::min(FRAME, int(akLine[i].size()) - aiAt[i]); };  // up to its end
        for (size_t i = 0; i < LINES; i++) {
            const int nFirst = Parts(i);
            std::copy_n(&akLine[i][size_t(aiAt[i])], nFirst, aafLine[i]);
            std::copy_n(akLine[i].data(), FRAME - nFirst, aafLine[i] + nFirst);
        }
        for (size_t i = 0; i < LINES; i += 2)
            LowPasses(akDamp[i], aafLine[i], aafLine[i], akDamp[i + 1], aafLine[i + 1], aafLine[i + 1]);
        for (size_t i = 0; i < LINES; i++) {
            for (int n = 0; n < FRAME; n += 4) {
                const F4 f = F4::load(aafLine[i] + n) * afGain[i];
                f.store(aafLine[i] + n);
                (F4::load(afSum + n) + f).store(afSum + n);
            }
        }
        // and what goes into them: the late sound and what the others give back
        const float *pLate = Tap(iLateDelay);
        for (int n = 0; n < FRAME; n += 4)
            (F4::load(pLate + n) - F4::load(afSum + n) * (2.0f / float(LINES))).store(afSum + n);
        for (size_t i = 0; i < LINES; i++) {
            // (lines 0 to 7: + - + - to the left and to the right in turn)
            MixIn(i % 2 ? pRight : pLeft, aafLine[i], i / 2 % 2 ? -fLate : fLate);
            MixIn(aafLine[i], afSum, 1.0f);
            const int nFirst = Parts(i);
            std::copy_n(aafLine[i], nFirst, &akLine[i][size_t(aiAt[i])]);
            std::copy_n(aafLine[i] + nFirst, FRAME - nFirst, akLine[i].data());
            if ((aiAt[i] += FRAME) >= int(akLine[i].size()))
                aiAt[i] -= int(akLine[i].size());
        }
        iInput = (iInput + FRAME) & (INPUT - 1);
    }
};

// ---- Mixer --------------------------------------------------------------------------------------------------------

XactMixer::XactMixer() : pReverb(new Reverb) {}

XactMixer::~XactMixer() = default;

void XactMixer::Add(XactVoice *pVoice) {
    if (std::find(kVoices.begin(), kVoices.end(), pVoice) == kVoices.end())
        kVoices.push_back(pVoice);
}

void XactMixer::Remove(XactVoice *pVoice) {
    kVoices.erase(std::remove(kVoices.begin(), kVoices.end(), pVoice), kVoices.end());
}

void XactMixer::SetReverb(const _DSI3DL2LISTENER &kReverbListener) {
    if (std::memcmp(&kReverbListener, &pReverb->kListener, sizeof kReverbListener))
        pReverb->Set(kReverbListener);
}

// Adds the two channels to the outputs they are heard on
void XactMixer::Mix(XactWays &k, const float (*paafIn)[FRAME], XactSubmix *pSubmix) {
    for (uint32_t dw = k.bSteady ? k.dwNow : k.dwNow | k.dwTarget; dw; dw &= dw - 1) {
        const size_t i = size_t(std::countr_zero(dw)), nOutput = i / 2;
        float *pTo = nullptr;
        if (nOutput >= XactWays::SUBMIX) {
            if (!pSubmix)
                continue;
            pTo = pSubmix->afBuffer[nOutput - XactWays::SUBMIX].data();
        } else {
            if (nOutput == XactWays::REVERB && !pReverb->bOn)
                continue;
            bReverbUsed |= nOutput == XactWays::REVERB;
            pTo = aafOutput[nOutput];
        }
        if (k.bSteady)
            MixIn(pTo, paafIn[i % 2], k.afNow[i]);
        else
            MixIn(pTo, paafIn[i % 2], k.afNow[i], k.afTarget[i]);
    }
    if (!k.bSteady)
        k.Jump(false);
}

void XactMixer::RenderVoice(XactVoice &v) {
    // Envelopes and oscillators
    float fLevel = 1.0f, fFilterLevel = 0.0f;
    if (v.kAmplitude.bOn) {
        if (!StepEnvelope(v.kAmplitude, v.bReleasing, v.iAmplitudePhase, v.iAmplitudeCount, v.fAmplitudeLevel)) {
            v.bPlaying = false;
            return;
        }
        fLevel = v.fAmplitudeLevel;
    }
    if (v.kFilterEnvelope.bOn) {
        if (!StepEnvelope(v.kFilterEnvelope, v.bReleasing, v.iFilterPhase, v.iFilterCount, v.fFilterLevel))
            v.fFilterLevel = 0.0f;
        fFilterLevel = v.fFilterLevel;
    }
    const float fSlow = Oscillate(v.kOscillator, v.dwOscillatorTime);
    const float fVibrato = Oscillate(v.kVibrato, v.dwOscillatorTime);
    v.dwOscillatorTime++;

    // What follows from the source's place and the listener's
    XactSubmix *const pSource = v.pSubmix.get();
    const bool bPlaced = pSource && pSource->b3D && pSource->kPlace->dwMode != 2;
    const uint32_t dwPlace = pSource ? pSource->kPlace.Number() : 0;
    const bool bMoved = v.dwPlace != dwPlace || v.dwDistances != v.kDistances.Number() || (bPlaced && v.dwListener != kListener.Number());
    if (bMoved) {
        v.dwPlace = dwPlace;
        v.dwDistances = v.kDistances.Number();
        v.dwListener = kListener.Number();
        v.fDoppler = 1.0;
        v.lReverbVolume = 0;
        if (bPlaced) {
            const Placement kPlace = Place(*pSource->kPlace, *kListener);
            v.fDoppler = DopplerRatio(*pSource->kPlace, *v.kDistances, *kListener, kPlace);
            if (const float f = DistanceGain(*v.kDistances, kPlace.fDistance); std::exchange(v.fDistanceGain, f) != f)
                v.lDistanceVolume = XactGainToVolume(f);
            const _DSI3DL2BUFFER &k = pSource->kPlace->kSource;
            v.lReverbVolume = k.lRoom + int(float(k.Occlusion.lHFLevel) * k.Occlusion.flLFRatio);
        }
    }

    // Pitch
    int lPitch = v.lPitch;
    if (pSource)
        lPitch += pSource->lPitch;
    // A modulation of 1 is 32 / 4096 octaves.
    if (v.iEnvelopePitch || v.kOscillator.iPitch || v.kVibrato.iPitch)
        lPitch += int(std::floor(float(32 * v.iEnvelopePitch) * fFilterLevel + float(32 * v.kOscillator.iPitch) * fSlow +
                                 float(32 * v.kVibrato.iPitch) * fVibrato + 0.5f));
    if (const int iRate = v.kWave.Rate(); bMoved || v.lStepPitch != lPitch || v.iStepRate != iRate) {
        v.lStepPitch = lPitch;
        v.iStepRate = iRate;
        v.qwStep = uint64_t(std::min(XactPitchToRatio(std::clamp(lPitch, -32767, 32767)) * v.fDoppler * double(iRate) / double(RATE),
                                     4.0) * 4294967296.0);
    }
    const uint64_t qwStep = v.qwStep;

    // The wave at the output rate. Four of its frames are the most that a sample moves on
    alignas(16) float aafWave[2][XactVoice::WAVE], aafOut[2][FRAME];
    const int nChannels = v.kWave.Channels();
    const int nWanted = int((v.qwPosition + (FRAME - 1) * qwStep) >> 32);
    bool bRight = nChannels == 2;
    std::copy_n(v.aafHistory[0], XactVoice::HISTORY, aafWave[0]);
    if (bRight)
        std::copy_n(v.aafHistory[1], XactVoice::HISTORY, aafWave[1]);
    const int nGot = v.Fetch(aafWave, nWanted, bRight);
    int nOut = FRAME;
    if (nGot < nWanted) {
        // At its end, or the disc is late: then it goes on from here as soon as it can
        v.bEnded = !std::exchange(v.bLate, false);
        kWaits.dwLate += !v.bEnded;
        for (nOut = 0; int((v.qwPosition + uint64_t(nOut) * qwStep) >> 32) <= nGot;)
            nOut++;
        for (auto &afWave : aafWave)
            std::fill(afWave + XactVoice::HISTORY + nGot, afWave + XactVoice::HISTORY + nWanted, 0.0f);
    }
    for (int c = 0; c < nChannels; c++) {
        Interpolate(aafWave[c], v.qwPosition, qwStep, aafOut[c]);
        if (nOut < FRAME)
            std::fill(aafOut[c] + nOut, aafOut[c] + FRAME, 0.0f);
    }
    std::copy_n(aafWave[0] + nGot, XactVoice::HISTORY, v.aafHistory[0]);
    std::copy_n(aafWave[bRight] + nGot, XactVoice::HISTORY, v.aafHistory[1]);
    v.qwPosition += uint64_t(nOut) * qwStep - (uint64_t(nGot) << 32);
    v.dwFramesPlayed += uint32_t(nOut);

    // Filters
    if (v.bLowPass || v.kOscillator.iFilter || v.iEnvelopeFilter) {
        const float fPitch = float(v.bLowPass ? v.iFilterFrequency : 0) + float(32 * v.iEnvelopeFilter) * fFilterLevel +
                             float(32 * v.kOscillator.iFilter) * fSlow;
        if (std::exchange(v.kFilter.fPitch, fPitch) != fPitch)
            v.kFilter.f = std::clamp(std::pow(2.0f, fPitch / 4096.0f), 1.0f / 256.0f, 1.0f);
        const float f = v.kFilter.f;
        const float q = v.bLowPass ? std::clamp(float(v.iFilterResonance) / 32768.0f, 0.08f, 1.0f) : 1.0f;
        if (f < 1.0f || v.bLowPass) {
            const float fIn = std::sqrt(q);
            for (int c = 0; c < nChannels; c++)
                for (float &x : aafOut[c]) {
                    v.afLow[c] += f * v.afBand[c];
                    v.afBand[c] += f * (x * fIn - v.afLow[c] - q * v.afBand[c]);
                    x = v.afLow[c];
                }
        }
    }
    if (v.bPeaking) {
        // INFERRED: 1 + gain * band pass, the band an octave wide for 0 and half as wide for each step more
        auto &k = v.kFilter;
        if (k.fFrequency != v.fPeakFrequency || k.iQ != v.iPeakQ) {
            k.fFrequency = v.fPeakFrequency;
            k.iQ = v.iPeakQ;
            const float w = 2.0f * PI * std::clamp(v.fPeakFrequency, 30.0f, 8000.0f) / float(RATE);
            const float fAlpha = std::sin(w) * 0.7f / float(1 << v.iPeakQ);
            k.a1 = -2.0f * std::cos(w) / (1.0f + fAlpha);
            k.a2 = (1.0f - fAlpha) / (1.0f + fAlpha);
            k.b0 = fAlpha / (1.0f + fAlpha);
        }
        const float a1 = k.a1, a2 = k.a2, fGain = v.fPeakGain * k.b0;
        for (int c = 0; c < nChannels; c++)
            for (float &x : aafOut[c]) {
                const float s = x - a1 * v.afPeak[c][0] - a2 * v.afPeak[c][1];
                x += fGain * (s - v.afPeak[c][1]);
                v.afPeak[c][1] = v.afPeak[c][0];
                v.afPeak[c][0] = s;
            }
    }

    // Volumes
    if (const int lVolume = v.lVolume + (bPlaced ? v.lDistanceVolume : 0); std::exchange(v.lGainVolume, lVolume) != lVolume)
        v.fVolumeGain = XactVolumeToGain(lVolume);
    const float fGain = v.fVolumeGain * fLevel *
                        (v.kOscillator.iAmplitude ? std::pow(2.0f, float(v.kOscillator.iAmplitude) * fSlow / 128.0f) : 1.0f);
    const bool bBins = bMoved || v.dwBins != v.kBins.Number() || v.nWaysChannels != nChannels;
    if (bBins) {
        v.dwBins = v.kBins.Number();
        v.nWaysChannels = nChannels;
        v.afGain.fill(0.0f);
        for (int iBin = 0; iBin < XACT_BIN_COUNT; iBin++) {
            const int lVolume = v.kBins->alVolume[size_t(iBin)];
            if (lVolume <= -10000)
                continue;
            const float f = XactVolumeToGain(lVolume + (iBin == XACT_BIN_REVERB ? v.lReverbVolume : 0));
            if (iBin != XACT_BIN_SUBMIX) {
                AddBin(v.afGain, iBin, nChannels == 2 ? v.kBins->abChannel[size_t(iBin)] : 0, f);
            } else if (pSource) {
                float *p = &v.afGain[2 * XactWays::SUBMIX];
                p[0] = pSource->b3D && nChannels == 2 ? 0.5f * f : f;
                if (nChannels == 2)
                    p[pSource->b3D ? 1 : 3] = p[0];
                else if (!pSource->b3D)
                    p[2] = f;
            }
        }
    }
    if (bBins || v.fWaysGain != fGain) {
        v.fWaysGain = fGain;
        v.kWays.Set(v.afGain, fGain);
    }
    if (!std::exchange(v.bGains, true))
        v.kWays.Jump(v.kAmplitude.bOn && v.dwOscillatorTime <= 1);
    if (pSource && !pSource->bUsed && (v.kWays.dwNow | v.kWays.dwTarget) >> 2 * XactWays::SUBMIX) {
        pSource->bUsed = true;
        for (auto &afBuffer : pSource->afBuffer)
            afBuffer.fill(0.0f);
        kSubmixes.push_back(pSource);
    }
    Mix(v.kWays, aafOut, pSource);
    if (v.bEnded)
        v.bPlaying = false;
}

void XactMixer::RenderSubmix(XactSubmix &s) {
    s.bUsed = false;
    const bool bPlaced = s.b3D && s.kPlace->dwMode != 2;
    if (!s.bWays || s.dwPlace != s.kPlace.Number() || (bPlaced && s.dwListener != kListener.Number()) || s.dwBins != s.kBins.Number() ||
            s.lWaysVolume != s.lVolume) {
        s.dwPlace = s.kPlace.Number();
        s.dwListener = kListener.Number();
        s.dwBins = s.kBins.Number();
        s.lWaysVolume = s.lVolume;
        float afEar[2] = {1.0f, 1.0f};
        if (bPlaced) {
            const Placement p = Place(*s.kPlace, *kListener);
            static constexpr float s_afFront[3] = {0.0f, 0.0f, 1.0f}, s_afTop[3] = {0.0f, 1.0f, 0.0f};
            const float *f = s.kPlace->dwMode == 1 ? s_afFront : kListener->afFront;
            const float *t = s.kPlace->dwMode == 1 ? s_afTop : kListener->afTop;
            const float afRight[3] = {t[1] * f[2] - t[2] * f[1], t[2] * f[0] - t[0] * f[2], t[0] * f[1] - t[1] * f[0]};
            const float x = Dot(p.afDirection, afRight), z = Dot(p.afDirection, f);
            // STAND-IN: the console filters each ear with a head response; this keeps its level difference between the
            // ears and dulls the far ear and what is behind.
            const float fSide = std::clamp(x, -1.0f, 1.0f), fBehind = std::max(-z, 0.0f);
            const _DSI3DL2BUFFER &k = s.kPlace->kSource;
            const float fDirect = XactVolumeToGain(k.lDirect + int(float(k.Occlusion.lHFLevel) * k.Occlusion.flLFRatio +
                                                                   float(k.Obstruction.lHFLevel) * k.Obstruction.flLFRatio));
            const int lHigh = k.lDirectHF + int(float(k.Occlusion.lHFLevel) * (1.0f - k.Occlusion.flLFRatio) +
                                                float(k.Obstruction.lHFLevel) * (1.0f - k.Obstruction.flLFRatio));
            for (int c = 0; c < 2; c++) {
                const float fTowards = c ? fSide : -fSide;
                afEar[c] = fDirect * std::sqrt(1.0f + 0.85f * fTowards);
                const int lFilter = lHigh - int(400.0f * std::max(-fTowards, 0.0f) + 300.0f * fBehind);
                if (std::exchange(s.alFilter[c], lFilter) != lFilter)
                    s.akEar[c].fBack = LowPass(lFilter, 5000.0f);
            }
        }
        // A placed one's channels are the ears
        std::array<float, XactWays::COUNT> afGain{};
        for (int iBin = s.b3D ? 2 : 0; iBin < XACT_BIN_SUBMIX; iBin++)
            if (s.kBins->alVolume[size_t(iBin)] > -10000)
                AddBin(afGain, iBin, s.b3D ? 0 : s.kBins->abChannel[size_t(iBin)], XactVolumeToGain(s.kBins->alVolume[size_t(iBin)]));
        if (s.b3D) {
            afGain[2 * XactWays::LEFT] += afEar[0];
            afGain[2 * XactWays::RIGHT + 1] += afEar[1];
        }
        s.kWays.Set(afGain, XactVolumeToGain(s.lVolume));
        if (!std::exchange(s.bWays, true))
            s.kWays.Jump(false);
    }
    alignas(16) float aafOut[2][FRAME];
    const float *apIn[2] = {s.afBuffer[0].data(), s.afBuffer[s.b3D ? 0 : 1].data()};
    if (bPlaced && (s.akEar[0].fBack != 0.0f || s.akEar[1].fBack != 0.0f)) {
        LowPasses(s.akEar[0], apIn[0], aafOut[0], s.akEar[1], apIn[1], aafOut[1]);
    } else {
        for (size_t c = 0; c < 2; c++) {
            std::copy_n(apIn[c], FRAME, aafOut[c]);
            std::copy_n(apIn[c] + FRAME - 4, 4, s.akEar[c].afLast.data());
        }
    }
    Mix(s.kWays, aafOut, nullptr);
}

static constexpr uint32_t PATIENCE = 5 * RATE / XactMixer::FRAME;  // 5 seconds

void XactMixer::RenderFrame(int16_t *pStereo) {
    // A voice without its data waits, as the console's stream does, and the sound's other streams with it. One that would
    // come much too late is left out
    kWaiting.clear();
    for (XactVoice *pVoice : kVoices) {
        if (!pVoice->IsAudible())
            continue;
        if (pVoice->IsReady()) {
            pVoice->dwWaiting = 0;
            continue;
        }
        kWaits.dwLongest = std::max(kWaits.dwLongest, ++pVoice->dwWaiting);
        if (pVoice->dwWaiting < PATIENCE || pVoice->bEndless) {
            kWaiting.push_back(pVoice->pSound);
        } else {
            pVoice->bPlaying = false;
            kWaits.dwLeftOut++;
        }
    }
    const auto Waits = [this](const XactVoice &v) {
        return v.IsStreamed() && std::find(kWaiting.begin(), kWaiting.end(), v.pSound) != kWaiting.end();
    };
    for (XactVoice *pVoice : kVoices)
        if (pVoice->IsAudible() && (kWaiting.empty() || !Waits(*pVoice)))
            RenderVoice(*pVoice);
    for (XactSubmix *pSubmix : kSubmixes)
        RenderSubmix(*pSubmix);
    kSubmixes.clear();

    float *pLeft = aafOutput[XactWays::LEFT], *pRight = aafOutput[XactWays::RIGHT];
    MixIn(pLeft, aafOutput[XactWays::BOTH], 1.0f);
    MixIn(pRight, aafOutput[XactWays::BOTH], 1.0f);
    if (pReverb->bOn)
        pReverb->Render(bReverbUsed ? aafOutput[XactWays::REVERB] : nullptr, pLeft, pRight);
    ToStereo(pLeft, pRight, pStereo);
    std::memset(aafOutput, 0, sizeof aafOutput);
    bReverbUsed = false;
}

}  // namespace fswth
