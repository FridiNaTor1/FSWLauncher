#include "fswth/sound/CSoundVoiceXACT.h"

#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/xact.h"
#include "fswth/sound/CSoundEngineXACT.h"

namespace fswth {

static const _DSMIXBINVOLUMEPAIR akSurroundVolumePairs[] = {{XACT_BIN_CENTER, 0}};
static const _DSMIXBINVOLUMEPAIR akStereoVolumePairs[] = {{XACT_BIN_FRONT_LEFT, 0}, {XACT_BIN_FRONT_RIGHT, 0}};

CSoundVoiceXACT::CSoundVoiceXACT(SOUNDSOURCETYPE eType)
    : CSoundVoice(eType), _kI3DL2Source(), _kDefaultProperties(), _pXACTSoundSource(nullptr), _iMixBin(-1) {}

CSoundVoiceXACT::~CSoundVoiceXACT() {
    CSoundVoiceXACT::Shutdown();
}

// The multichannel voice has no source of its own: its sounds bring their speakers.
bool CSoundVoiceXACT::Setup() {
    Shutdown();
    if (_eType == SOUNDSOURCETYPE_MULTICHANNEL)
        return true;
    if (_eType != SOUNDSOURCETYPE_3D && _eType != SOUNDSOURCETYPE_2D)
        return false;
    IXACTEngine *pEngine = CSoundEngineXACT::Get().GetXACTEngine();
    if (!pEngine)
        return false;
    const auto lock = pEngine->Lock();
    _pXACTSoundSource = pEngine->CreateSoundSource(_eType == SOUNDSOURCETYPE_3D);
    if (_eType == SOUNDSOURCETYPE_3D) {
        _kI3DL2Source = {};
        _pXACTSoundSource->SetI3DL2Source(_kI3DL2Source);
        return true;
    }
    if (CSoundEngine::Get()._eSpeakerSetup == CSoundEngine::SPEAKER_SURROUND) {
        _kDefaultProperties.dwMixBinCount = 1;
        _kDefaultProperties.MixBinVolumePairs[0] = akSurroundVolumePairs[0];
    } else {
        _kDefaultProperties.dwMixBinCount = 2;
        _kDefaultProperties.MixBinVolumePairs[0] = akStereoVolumePairs[0];
        _kDefaultProperties.MixBinVolumePairs[1] = akStereoVolumePairs[1];
    }
    _pXACTSoundSource->SetMixBins({_kDefaultProperties.dwMixBinCount, _kDefaultProperties.MixBinVolumePairs});
    return true;
}

void CSoundVoiceXACT::Shutdown() {
    if (!_pXACTSoundSource)
        return;
    const auto lock = _pXACTSoundSource->pEngine->Lock();
    _pXACTSoundSource->StopCues();
    _pXACTSoundSource->Release();
    _pXACTSoundSource = nullptr;
}

bool CSoundVoiceXACT::IsIdle() {
    return !_pXACTSoundSource || _pXACTSoundSource->IsIdle();
}

// Bin 0 and up: one of the effect sends (the radio); -1: the speakers.
bool CSoundVoiceXACT::SetMixBin(int iMixBin) {
    if (!_pXACTSoundSource)
        return false;
    if (_iMixBin == iMixBin)
        return true;
    const auto lock = _pXACTSoundSource->pEngine->Lock();
    if (iMixBin == -1) {
        _pXACTSoundSource->SetMixBins({_kDefaultProperties.dwMixBinCount, _kDefaultProperties.MixBinVolumePairs});
    } else {
        const _DSMIXBINVOLUMEPAIR kPair = {static_cast<uint32_t>(iMixBin + XACT_BIN_FX), -1200};
        _pXACTSoundSource->SetMixBins({1, &kPair});
    }
    _iMixBin = iMixBin;
    return true;
}

// 0: in the open, 1: behind a wall
bool CSoundVoiceXACT::SetFilter(float fFilter) {
    if (!_pXACTSoundSource)
        return false;
    const CSoundEngine &kEngine = CSoundEngine::Get();
    _kI3DL2Source.Obstruction.lHFLevel = static_cast<int>(static_cast<float>(kEngine._lObstructionLevel) * fFilter);
    _kI3DL2Source.Obstruction.flLFRatio = kEngine._fObstructionFactor * fFilter;
    _kI3DL2Source.Occlusion.lHFLevel = static_cast<int>(static_cast<float>(kEngine._lOcclusionLevel) * fFilter);
    _kI3DL2Source.Occlusion.flLFRatio = kEngine._fOcclusionFactor * fFilter;
    _pXACTSoundSource->pEngine->Post([p = _pXACTSoundSource, k = _kI3DL2Source] { p->SetI3DL2Source(k); });
    return true;
}

bool CSoundVoiceXACT::SetRadius(float fRadius, bool bImmediate) {
    return true;
}

bool CSoundVoiceXACT::SetVolume(int lVolume) {
    if (!_pXACTSoundSource || _eType != SOUNDSOURCETYPE_2D || _iMixBin != -1)
        return false;
    _DSMIXBINVOLUMEPAIR akPairs[8];
    for (uint32_t i = 0; i < _kDefaultProperties.dwMixBinCount; i++)
        akPairs[i] = {_kDefaultProperties.MixBinVolumePairs[i].dwMixBin, lVolume};
    const auto lock = _pXACTSoundSource->pEngine->Lock();
    _pXACTSoundSource->SetMixBinVolumes({_kDefaultProperties.dwMixBinCount, akPairs});
    return true;
}

// Nothing in the game attaches a sound to the camera. (The original would hand MODE3D_NORMAL to the chip as it is, where
// 2 means no 3D at all.)
bool CSoundVoiceXACT::Set3DMode(CSoundVoice::MODE3D eMode, bool bImmediate) {
    if (!_pXACTSoundSource)
        return false;
    if (_eMode == eMode)
        return true;
    _eMode = eMode;
    const auto lock = _pXACTSoundSource->pEngine->Lock();
    _pXACTSoundSource->Set3DMode(eMode == MODE3D_NORMAL ? 0 : eMode == MODE3D_RELATIVE ? 1 : 2);
    return true;
}

// The sound chip's axes are right, up, front.
bool CSoundVoiceXACT::SetPosition(const ZeroVector3 &kPosition, bool bImmediate) {
    if (!_pXACTSoundSource)
        return false;
    _pXACTSoundSource->pEngine->Post([p = _pXACTSoundSource, k = kPosition] { p->SetPosition(k.z, k.y, k.x); });
    return true;
}

bool CSoundVoiceXACT::SetVelocity(const ZeroVector3 &kVelocity, bool bImmediate) {
    if (!_pXACTSoundSource)
        return false;
    _pXACTSoundSource->pEngine->Post([p = _pXACTSoundSource, k = kVelocity] { p->SetVelocity(k.z, k.y, k.x); });
    return true;
}

// fPitch 1 as recorded: up to two octaves down at a quarter of it, up to two octaves up at three times.
bool CSoundVoiceXACT::SetPitch(float fPitch) {
    if (!_pXACTSoundSource)
        return false;
    float fOctaves = 0.0f;
    if (fPitch < 0.25f)
        fOctaves = -2.0f;
    else if (fPitch < 1.0f)
        fOctaves = 0.0f - (1.0f / fPitch - 1.0f);
    else if (fPitch != 1.0f)
        fOctaves = fPitch < 3.0f ? fPitch - 1.0f : 2.0f;
    _pXACTSoundSource->pEngine->Post([p = _pXACTSoundSource, l = static_cast<int>(fOctaves * 4096.0f)] { p->SetPitch(l); });
    return true;
}

IXACTSoundSource *CSoundVoiceXACT::GetXACTSoundSource() const {
    return _pXACTSoundSource;
}

}  // namespace fswth
