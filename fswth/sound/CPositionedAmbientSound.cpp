#include "fswth/sound/CPositionedAmbientSound.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"

namespace fswth {

CPositionedAmbientSound::CPositionedAmbientSound(CRC crcName, const ZeroMatrix &kMatrix, bool bSingleShot)
    : CAmbientSound(crcName, bSingleShot), _bFake3D(false), _bComplex(false), _fInnerRadius(0.0f), _fOuterRadius(0.0f),
      _bDistanceTrigger(false), _fDistance(0.0f), _kMatrix(kMatrix), _pController(nullptr), _pSource(nullptr) {}

CPositionedAmbientSound::~CPositionedAmbientSound() {
    if (_pController) {
        _pController->Stop(true);
        _pController->Release();
    }
    if (_pSource)
        _pSource->Release();
}

bool CPositionedAmbientSound::ParseAndCreate(WLD3DSound *desc) {
    CPositionedAmbientSound *pSound = AddSound(desc->cue, desc->matrix, desc->once);
    if (!pSound)
        return false;
    if (desc->volumeControl)
        pSound->SetFake3D(desc->minDist, desc->maxDist, desc->complex);
    if (desc->distanceTrigger)
        pSound->SetDistanceTrigger(desc->distance);
    if (desc->timeTrigger)
        pSound->SetTimeTrigger(desc->frequency, desc->frequencyModifier);
    return true;
}

CPositionedAmbientSound *CPositionedAmbientSound::AddSound(CRC crcName, const ZeroMatrix &kMatrix, bool bSingleShot) {
    auto *pSound = new CPositionedAmbientSound(crcName, kMatrix, bSingleShot);
    _kSounds.Append(pSound);
    return pSound;
}

// 1 within the inner radius, 0 at the outer one
float CPositionedAmbientSound::CalcVolume(float fDistance) {
    if (fDistance > _fOuterRadius)
        return 0.0f;
    if (fDistance < _fInnerRadius)
        return 1.0f;
    if (_fOuterRadius > _fInnerRadius)
        return 1.0f - (fDistance - _fInnerRadius) / (_fOuterRadius - _fInnerRadius);
    return 1.0f - fDistance / _fOuterRadius;
}

void CPositionedAmbientSound::Pause(bool bPause) {
    if (bPause == _bPaused)
        return;
    if (bPause && _pController) {
        _pController->Stop(true);
        _pController->Release();
        _pController = nullptr;
    }
    _bPaused = bPause;
}

// "Fake 3D" sounds are flat ones whose volume (or, for complex ones, whose own "distance" curve) follows the distance.
bool CPositionedAmbientSound::Update(float fDelta) {
    if (_bPaused)
        return true;
    if (_pController && !_pController->_pCue) {
        _pController->Release();
        _pController = nullptr;
        if (_bSingleTrigger)
            return false;
    }
    CSoundEngine &kEngine = CSoundEngine::Get();
    const float fLimit = _bDistanceTrigger ? _fDistance * _fDistance : _bFake3D ? 3.4028235e+38f : 10000.0f;
    const float fDistanceSq = kEngine.GetListenerDistanceSq(_kMatrix.posit___);
    if (_pController) {
        if (_bComplex)
            _pController->SetParameter("distance", std::clamp(1.0f - CalcVolume(Zero_sqrt(fDistanceSq)), 0.0f, 1.0f));
        if (fDistanceSq > fLimit) {
            _pController->Stop(false);
            _pController->Release();
            _pController = nullptr;
            return true;
        }
        if (_bFake3D && fDistanceSq > _fOuterRadius * _fOuterRadius) {
            _pController->Stop(true);
            _pController->Release();
            _pController = nullptr;
            if (_pSource)
                _pSource->Release();
            _pSource = nullptr;
        }
        if (_bFake3D && _pSource)
            _pSource->SetVolume(CalcVolume(Zero_sqrt(fDistanceSq)));
        return true;
    }
    if (fDistanceSq > fLimit)
        return true;
    if (_bTimeTrigger) {
        _fTime = _fTime - fDelta;
        if (_fTime + fDelta > 0.0f)
            return true;
        _fTime = GetRandom() * _fDelayVariance + _fDelay + _fTime;
    }
    if (_bFake3D && fDistanceSq > _fOuterRadius * _fOuterRadius)
        return true;
    if (ZeroTime::GetSimTime()._fCurrentTime < 1.0f || kEngine.GetStreamLoad() > 0.5f)
        return true;
    if (!_bFake3D) {
        _pController = kEngine.GetTemp3DSource(_kMatrix.posit___, SOUNDSOURCEPRIORITY_MEDIUM)->PlayControlled(_crcName);
    } else if (_bComplex) {
        _pController = kEngine.PlayControlledMultichannel(_crcName);
        if (_pController)
            _pController->SetParameter("distance", 1.0f - CalcVolume(Zero_sqrt(fDistanceSq)));
    } else {
        if (!_pSource) {
            _pSource = kEngine.Get2DSource(SOUNDSOURCEPRIORITY_MEDIUM);
            _pSource->SetLocalMatrix(_kMatrix);
            _pSource->UpdateWorldMatrix(true);
        }
        _pSource->SetVolume(CalcVolume(Zero_sqrt(fDistanceSq)));
        _pController = _pSource->PlayControlled(_crcName);
    }
    return _pController != nullptr;
}

void CPositionedAmbientSound::SetFake3D(float fInnerRadius, float fOuterRadius, bool bComplex) {
    _bFake3D = true;
    _fInnerRadius = fInnerRadius;
    _fOuterRadius = fOuterRadius;
    _bComplex = bComplex;
}

void CPositionedAmbientSound::SetDistanceTrigger(float fDistance) {
    _bDistanceTrigger = true;
    _fDistance = fDistance;
}

}  // namespace fswth
