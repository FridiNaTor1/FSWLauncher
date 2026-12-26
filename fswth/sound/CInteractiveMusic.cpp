#include "fswth/sound/CInteractiveMusic.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

#include "fswth/ai/vo/CAIVOBucket.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth {

static constexpr CRC crcIntensity("InteractiveMusic_Intensity");

static void StopAndRelease(CSoundController *&pController) {
    if (!pController)
        return;
    pController->Stop(true);
    pController->Release();
    pController = nullptr;
}

CInteractiveMusic &CInteractiveMusic::Get() {
    static CInteractiveMusic kInstance;
    return kInstance;
}

CInteractiveMusic::CInteractiveMusic() {
    Reset();
}

CInteractiveMusic::~CInteractiveMusic() {
    Stop(true);
}

void CInteractiveMusic::Reset() {
    _crcInitMusic = 0;
    _crcActionMusic = 0;
    _crcAmbientMusic = 0;
    _fIdleTime = 0.0f;
    _fAmbientDelay = 0.0f;
    _pActionController = nullptr;
    _pAmbientController = nullptr;
    _fAmbientVolume = 1.0f;
    _lIntensity = -100;
    _lMaxIntensity = 10000;
    _lMinIntensity = 0;
    _bPlaying = false;
    _bPaused = false;
    _bIdle = true;
}

// "bank::name": the cues name_act and name_amb; their waves are streamed from "name-DVD".
bool CInteractiveMusic::Init(const char *pszMusic) {
    if (_pActionController || _pAmbientController)
        return false;
    CRC crcAction(pszMusic), crcAmbient(pszMusic);
    crcAction.Append("_act");
    crcAmbient.Append("_amb");
    if (_crcActionMusic == crcAction && _crcAmbientMusic == crcAmbient)
        return true;
    if (const char *pszName = pszMusic ? std::strstr(pszMusic, "::") : nullptr)
        CSoundEngine::Get().LoadWaveBank((std::string(pszName + 2) + "-DVD").c_str(), 1000, 0);
    _crcInitMusic = CRC(pszMusic);
    _crcActionMusic = crcAction;
    _crcAmbientMusic = crcAmbient;
    _lIntensity = -100;
    _lMaxIntensity = 10000;
    _lMinIntensity = 0;
    return true;
}

void CInteractiveMusic::Cleanup() {
    Stop(true);
    Reset();
}

void CInteractiveMusic::SetMaxIntensity(int lMaxIntensity) {
    _lMaxIntensity = std::clamp(lMaxIntensity, 0, 10000);
}

void CInteractiveMusic::SetMinIntensity(int lMinIntensity) {
    _lMinIntensity = std::clamp(lMinIntensity, 0, 10000);
}

// 0: the music of Init
bool CInteractiveMusic::Play(CRC crcActionMusic, bool bInterruptImmediatly) {
    if (_pActionController && _crcActionMusic == crcActionMusic)
        return true;
    if (_crcActionMusic == CRC() && crcActionMusic == CRC())
        return false;
    StopAndRelease(_pActionController);
    if (crcActionMusic != CRC())
        _crcActionMusic = crcActionMusic;
    _lIntensity = -100;
    _pActionController = CSoundEngine::Get().PlayControlledMultichannel(_crcActionMusic);
    if (!_pAmbientController)
        _pAmbientController = CSoundEngine::Get().PlayControlledMultichannel(_crcAmbientMusic);
    _bPlaying = _pActionController || _pAmbientController;
    return Update(0.0f);
}

void CInteractiveMusic::Stop(bool bImmediatly) {
    StopAndRelease(_pActionController);
    StopAndRelease(_pAmbientController);
    _bPlaying = false;
}

bool CInteractiveMusic::SetLevel(float fLevel) {
    CAIVOBucket *pBucket = CAIVOManager::Get().FindBucketByCRC(crcIntensity);
    if (!pBucket)
        return false;
    pBucket->_Level = pBucket->_Size * fLevel;
    return true;
}

// The action music follows the intensity by itself (an interactive cue on the engine's variable 0); the ambient one
// plays now and then while there is little action.
bool CInteractiveMusic::Update(float fDelta) {
    CSoundEngine &kEngine = CSoundEngine::Get();
    if (_bIdle) {
        _fIdleTime += fDelta;
        if (_fIdleTime > 5.0f) {
            _bIdle = false;
            Play(CRC(), false);
        }
    }
    if (!_bPlaying)
        return true;
    const bool bSilent = kEngine._akCategoryVolumes[CSoundEngine::CATEGORY_MUSIC]._fTargetVolume == 0.0f;
    if (bSilent && !_bPaused)
        kEngine.Pause(CSoundEngine::CATEGORY_MUSIC);
    else if (!bSilent && _bPaused)
        kEngine.Resume(CSoundEngine::CATEGORY_MUSIC);
    _bPaused = bSilent;
    // (With less than 256 KB of memory left the console went without music.)
    if (!_pActionController) {
        _pActionController = kEngine.PlayControlledMultichannel(_crcActionMusic);
    } else if (!_bPaused && _bPlaying && !_pActionController->_pCue) {
        StopAndRelease(_pActionController);
        _pActionController = kEngine.PlayControlledMultichannel(_crcActionMusic);
    }
    if (_pAmbientController && bSilent) {
        StopAndRelease(_pAmbientController);
        _fAmbientDelay = 10.0f;
    }
    const CAIVOBucket *pBucket = CAIVOManager::Get().FindBucketByCRC(crcIntensity);
    if (!pBucket)
        return false;
    int lIntensity = static_cast<int>(pBucket->_Level / pBucket->_Size * 10000.0f);
    if (lIntensity < _lMinIntensity)
        lIntensity = _lMinIntensity;
    else if (lIntensity > _lMaxIntensity)
        lIntensity = _lMaxIntensity;
    if (lIntensity < 2500) {
        if (_pAmbientController && !_pAmbientController->_pCue) {
            StopAndRelease(_pAmbientController);
            _fAmbientDelay = CRandomManager::Get()._soundRand.GetRandFloat() * 15.0f + 5.0f;
        }
        if (!_pAmbientController && _fAmbientDelay <= 0.0f && !bSilent)
            _pAmbientController = kEngine.PlayControlledMultichannel(_crcAmbientMusic);
        _fAmbientDelay -= fDelta;
        _fAmbientVolume = 1.0f;
    } else if (_pAmbientController) {
        if (_fAmbientVolume <= 0.0f || !_pAmbientController->_pCue) {
            StopAndRelease(_pAmbientController);
        } else {
            _fAmbientVolume -= fDelta * 0.25f;
            _pAmbientController->SetParameter("Volume_Fader", _fAmbientVolume);
        }
    }
    if (std::abs(_lIntensity - lIntensity) < 100)
        return true;
    _lIntensity = lIntensity;
    return kEngine.SetVariable(0, lIntensity);
}

int CInteractiveMusic::GetIntesity() const {
    return _lIntensity;
}

CRC CInteractiveMusic::GetInitMusic() const {
    return _crcInitMusic;
}

}  // namespace fswth
