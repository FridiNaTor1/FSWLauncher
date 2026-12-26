#include "fswth/sound/CAmbientSound.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth {

ZeroList<CAmbientSound *> CAmbientSound::_kSounds;

// -1 ... 1
float CAmbientSound::GetRandom() {
    return CRandomManager::Get()._soundRand.GetRandCentered();
}

CAmbientSound::CAmbientSound(CRC crcName, bool bSingleShot)
    : _crcName(crcName), _fTime(0.0f), _bTimeTrigger(false), _fDelay(0.0f), _fDelayVariance(0.0f), _bPaused(false),
      _bSingleTrigger(bSingleShot) {}

CAmbientSound::~CAmbientSound() = default;

// False: it is over. Without a time it plays once.
bool CAmbientSound::Update(float fDelta) {
    if (_bPaused)
        return true;
    if (!_bTimeTrigger) {
        CSoundEngine::Get().Play(_crcName);
        return false;
    }
    if (_fTime > 0.0f) {
        _fTime -= fDelta;
        return true;
    }
    if (!CSoundEngine::Get().Play(_crcName))
        return false;
    _fTime = GetRandom() * _fDelayVariance + _fDelay + _fTime;
    return !_bSingleTrigger;
}

void CAmbientSound::Pause(bool bPause) {
    _bPaused = bPause;
}

bool CAmbientSound::ParseAndCreate(WLD2DSound *desc) {
    CAmbientSound *pSound = AddSound(desc->cue, desc->once);
    if (!pSound)
        return false;
    if (desc->timeTrigger)
        pSound->SetTimeTrigger(desc->frequency, desc->frequencyModifier);
    return true;
}

CAmbientSound *CAmbientSound::AddSound(CRC crcName, bool bSingleShot) {
    if (FindSound(crcName))
        return nullptr;
    auto *pSound = new CAmbientSound(crcName, bSingleShot);
    _kSounds.Append(pSound);
    return pSound;
}

CAmbientSound *CAmbientSound::FindSound(CRC crcName) {
    for (auto *pNode = _kSounds.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_crcName == crcName)
            return pNode->info;
    return nullptr;
}

void CAmbientSound::UpdateAll(float fTime) {
    for (auto *pNode = _kSounds.GetFirst(); pNode;) {
        auto *pThis = pNode;
        pNode = pNode->next;
        CAmbientSound *pSound = pThis->info;
        if (!pSound->Update(fTime)) {
            _kSounds.Remove(pThis);
            delete pSound;
        }
    }
}

void CAmbientSound::Cleanup() {
    for (auto *pNode = _kSounds.GetFirst(); pNode; pNode = pNode->next)
        delete pNode->info;
    _kSounds.RemoveAll();
}

void CAmbientSound::SetTimeTrigger(float fDelay, float fVariance) {
    _bTimeTrigger = true;
    _fDelay = fDelay;
    _fTime = fDelay;
    _fDelayVariance = fVariance;
}

}  // namespace fswth
