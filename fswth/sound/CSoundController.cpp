#include "fswth/sound/CSoundController.h"

#include <algorithm>

#include "fswth/sound/CSoundBank.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundSource.h"

namespace fswth {

CSoundController::CSoundController(CSoundBank *pBank, CSoundCue *pCue, int lCueIndex)
    : CSoundController(pBank, nullptr, pCue, lCueIndex) {}

CSoundController::CSoundController(CSoundBank *pBank, CSoundSource *pSource, CSoundCue *pCue, int lCueIndex)
    : _pSoundBank(pBank), _lCueIndex(lCueIndex), _lSoundIndex(pCue->_lSoundIndex), _fSoundLength(pCue->_fLength),
      _pSource(pSource), _pCue(pCue) {
    _pSoundBank->AddRef();
    _pCue->AddRef();
    if (_pSource)
        _pSource->AddRef();
}

CSoundController::~CSoundController() {
    if (_pCue)
        _pCue->Release();
    if (_pSource)
        _pSource->Release();
    if (_pSoundBank)
        _pSoundBank->Release();
}

void CSoundController::SetLength(float fLength) {
    _fSoundLength = fLength;
}

bool CSoundController::SetParameter(const char *pszParameter, float fValue) {
    return _pCue && _pCue->SetParameter(pszParameter, std::clamp(fValue, 0.0f, 1.0f));
}

bool CSoundController::Play() {
    if (!_pSource || !_pCue)
        return false;
    if (_pCue->Play(_pSource))
        return true;
    _pCue->Release();
    _pCue = nullptr;
    return false;
}

bool CSoundController::Stop(bool bImmediatly) {
    if (!_pCue)
        return false;
    _pCue->Stop(bImmediatly);
    _pCue->Release();
    _pCue = nullptr;
    return true;
}

void CSoundController::ReplaceCue(CSoundCue *pCue) {
    if (_pCue)
        _pCue->Release();
    _pCue = pCue;
    if (_pCue)
        _pCue->AddRef();
}

// False: nothing plays any more, or nobody but the engine holds it.
bool CSoundController::Update(float fDelta) {
    if (!_pCue)
        return false;
    if (_pCue->IsDone()) {
        _pCue->Release();
        _pCue = nullptr;
        return false;
    }
    return _lRefCount > 1;
}

float CSoundController::GetLength() const {
    return _fSoundLength;
}

int CSoundController::GetSoundIndex() const {
    return _lSoundIndex;
}

CSoundCue *CSoundController::GetCue() const {
    return _pCue;
}

bool CSoundController::IsDead() const {
    return !_pCue;
}

}  // namespace fswth
