#include "fswth/sound/CSoundEngine.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/missing.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/trace.h"
#include "fswth/sound/CSoundBank.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundMap.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/sound/CSoundVoice.h"
#include "fswth/sound/CWaveBank.h"

namespace fswth {

CSoundEngine *CSoundEngine::_pInstance;

template <typename T>
static void RemoveEntry(CSoundList<T *> &list, T *pEntry) {
    for (auto *pNode = list.first; pNode; pNode = pNode->next) {
        if (pNode->info == pEntry) {
            list.Remove(pNode);
            return;
        }
    }
}

template <typename T>
static void ReleaseAll(CSoundList<T *> &list) {
    while (list.first) {
        T *pEntry = list.first->info;
        list.Remove(list.first);
        pEntry->Release();
    }
}

// CATEGORY_ALL has the last place.
static int CategoryIndex(CSoundEngine::CATEGORY eCategory) {
    if (eCategory == CSoundEngine::CATEGORY_ALL)
        return CSoundEngine::CATEGORY_MAX;
    return eCategory >= 0 && eCategory < 6 ? eCategory : -1;
}

CSoundEngine &CSoundEngine::Get() {
    return *_pInstance;
}

CSoundEngine::CSoundEngine()
    : _iEnvironment(1), _nEnvironments(0), _fReverbTransition(0.0f), _bReverbTransition(false), _bReverbUpdate(false),
      _lObstructionLevel(-1000), _fObstructionFactor(0.2f), _lOcclusionLevel(0), _fOcclusionFactor(0.0f),
      _alInteractiveVariables(), _bSoundDisabled(false), _eSpeakerSetup(SPEAKER_NONE), _p2DSoundSource(nullptr),
      _pDefaultSoundSource(nullptr), _bInitialized(false), _kWaveBanks(32), _kSoundBanks(32), _kSoundControllers(64),
      _kSoundVoices(128), _kSoundCues(256), _kActiveSoundSources(128), _kPassiveSoundSources(128), _kTempSoundSources(128) {
    for (Listener &kListener : _kListeners)
        kListener._kMatrix = GetIdentityMatrix();
    for (CCategoryVolume &volume : _akCategoryVolumes)
        volume = {1.0f, 1.0f, 0.0f, false};
}

CSoundEngine::~CSoundEngine() {
    CSoundEngine::Shutdown();
}

// In hundredths of a decibel.
int CSoundEngine::CalcLogVolume(float fVolume) {
    fVolume = std::clamp(fVolume, 0.0f, 1.0f);
    if (!(fVolume > 0.0f))
        return -10000;
    return std::max(-10000, static_cast<int>(std::log10(static_cast<double>(fVolume)) * 2000.0));
}

float CSoundEngine::CalcLinearVolume(int lDecibel) {
    lDecibel = std::clamp(lDecibel, -10000, 600);
    return std::max(0.0f, static_cast<float>(std::pow(10.0, lDecibel * static_cast<double>(0.0005f))));
}

bool CSoundEngine::Setup() {
    _pDefaultSoundSource = GetMultiChannelSource(SOUNDSOURCEPRIORITY_HIGH);
    _pDefaultSoundSource->_bTimescalePitch = false;
    _p2DSoundSource = Get2DSource(SOUNDSOURCEPRIORITY_HIGH);
    _p2DSoundSource->_bTimescalePitch = false;
    _iEnvironment = 0;
    SetEnvironment(1, true);
    UpdateCategories(0.0f, true);
    _bInitialized = true;
    return true;
}

void CSoundEngine::Shutdown() {
    for (auto it = _kSoundControllers.GetHead(); it; ++it) {
        if (CSoundCue *pCue = (*it)->_pCue) {
            pCue->Stop(true);
            pCue->Release();
            (*it)->_pCue = nullptr;
        }
    }
    for (auto it = _kSoundCues.GetHead(); it; ++it)
        (*it)->Stop(true);
    UpdateSources(0.0f);
    DeactivateAllSources();
    if (_p2DSoundSource)
        _p2DSoundSource->Release();
    _p2DSoundSource = nullptr;
    if (_pDefaultSoundSource)
        _pDefaultSoundSource->Release();
    _pDefaultSoundSource = nullptr;
    // The stopped cues end and give their banks back.
    Update(0.0f);
    Update(0.0f);
    _kActiveSoundSources.RemoveAll();
    for (Listener &kListener : _kListeners)
        kListener._pRoom = nullptr;
    ReleaseAll(_kSoundBanks);
    ReleaseAll(_kWaveBanks);
}

// A cinematic is seen, and heard, by the first player's camera.
static int CountListeners() {
    return split_screen::IsActive() && !split_screen::IsWhole() ? local_players::Count() : 1;
}

int CSoundEngine::GetNearestListener(const ZeroVector3 &kPosition) const {
    int iNearest = 0;
    float fNearest = 3.4028235e+38f;
    for (int i = 0, n = CountListeners(); n > 1 && i < n; i++) {
        const float fDistance = (ZeroVector3(_kListeners[i]._kMatrix.posit___) - kPosition).GetLengthSq();
        if (fDistance < fNearest) {
            fNearest = fDistance;
            iNearest = i;
        }
    }
    return iNearest;
}

float CSoundEngine::GetListenerDistanceSq(const ZeroVector3 &kPosition) const {
    return (ZeroVector3(_kListeners[GetNearestListener(kPosition)]._kMatrix.posit___) - kPosition).GetLengthSq();
}

ZeroVector3 CSoundEngine::ToMixer(int iListener, const ZeroVector3 &kVector, bool bDirection) const {
    if (iListener == 0)
        return kVector;
    const ZeroMatrix &kFrom = _kListeners[iListener]._kMatrix, &kTo = _kListeners[0]._kMatrix;
    const ZeroVector3 kHeard = kTo.RotateVector(kFrom.UnrotateVector(bDirection ? kVector : kVector - ZeroVector3(kFrom.posit___)));
    return bDirection ? kHeard : kHeard + ZeroVector3(kTo.posit___);
}

void CSoundEngine::SetListener(const ZeroMatrix &kMatrix, const ZeroVector3 &kVelocity) {
    Listener &kListener = _kListeners[local_players::Current()];
    kListener._kMatrix = kMatrix;
    kListener._kVelocity = kVelocity;
}

bool CSoundEngine::SetEnvironment(int iEnvironment, bool bImmediate) {
    if (iEnvironment < 0 || iEnvironment >= _nEnvironments)
        return false;
    if (_iEnvironment != iEnvironment) {
        _iEnvironment = iEnvironment;
        _fReverbTransition = 0.0f;
        _bReverbTransition = !bImmediate;
        _bReverbUpdate = bImmediate;
    }
    return true;
}

void CSoundEngine::SetOcclusion(int lLevel, float fFactor) {
    if (lLevel >= -10000 && lLevel <= 0)
        _lOcclusionLevel = lLevel;
    if (fFactor >= 0.0f && fFactor <= 1.0f)
        _fOcclusionFactor = fFactor;
    for (auto it = _kActiveSoundSources.GetHead(); it; ++it)
        (*it)->Invalidate();
}

void CSoundEngine::SetObstruction(int lLevel, float fFactor) {
    if (lLevel >= -10000 && lLevel <= 0)
        _lObstructionLevel = lLevel;
    if (fFactor >= 0.0f && fFactor <= 1.0f)
        _fObstructionFactor = fFactor;
    for (auto it = _kActiveSoundSources.GetHead(); it; ++it)
        (*it)->Invalidate();
}

bool CSoundEngine::SetVariable(int lIndex, int lValue) {
    if (lIndex < 0 || lIndex >= 32)
        return false;
    _alInteractiveVariables[lIndex] = std::clamp(lValue, 0, 10000);
    return true;
}

int CSoundEngine::GetVariable(int lIndex) const {
    return lIndex >= 0 && lIndex < 32 ? _alInteractiveVariables[lIndex] : 0;
}

bool CSoundEngine::IsCategoryPaused(CSoundEngine::CATEGORY eCategory) {
    const int index = CategoryIndex(eCategory);
    return index >= 0 && _akCategoryVolumes[index]._bPaused;
}

bool CSoundEngine::Pause(CSoundEngine::CATEGORY eCategory) {
    const int index = CategoryIndex(eCategory);
    if (index < 0)
        return false;
    _akCategoryVolumes[index]._bPaused = true;
    return true;
}

bool CSoundEngine::Resume(CSoundEngine::CATEGORY eCategory) {
    const int index = CategoryIndex(eCategory);
    if (index < 0)
        return false;
    _akCategoryVolumes[index]._bPaused = false;
    return true;
}

bool CSoundEngine::SetCategoryVolume(CSoundEngine::CATEGORY eCategory, float fVolume, float fTime) {
    const int index = CategoryIndex(eCategory);
    if (index < 0)
        return false;
    CCategoryVolume &volume = _akCategoryVolumes[index];
    fVolume = std::clamp(fVolume, 0.0f, 1.0f);
    if (fTime <= 0.0f || std::fabs(volume._fTargetVolume - fVolume) <= 0.05f) {
        volume._fCurrentVolume = fVolume;
        volume._fDeltaVolume = 0.0f;
    } else {
        volume._fDeltaVolume = (fVolume - volume._fCurrentVolume) / fTime;
    }
    volume._fTargetVolume = fVolume;
    return true;
}

float CSoundEngine::GetCategoryVolume(CSoundEngine::CATEGORY eCategory) {
    const int index = CategoryIndex(eCategory);
    return index < 0 ? 0.0f : _akCategoryVolumes[index]._fTargetVolume;
}

void CSoundEngine::UpdateListener(float fDelta) {
    for (int i = 0; i < CountListeners(); i++) {
        Listener &kListener = _kListeners[i];
        if (!kListener._pRoom || !kListener._pRoom->IsPointInside(kListener._kMatrix.posit___))
            kListener._pRoom = CSoundMap::Get().FindRoomByPosition(kListener._kMatrix.posit___);
    }
    // The echo is one for the whole mix: that of the first listener's room
    if (_kListeners[0]._pRoom)
        SetEnvironment(_kListeners[0]._pRoom->_iEnvironment, false);
}

void CSoundEngine::UpdateCategories(float fDelta, bool bForce) {
    for (int i = 0; i < 6; i++) {
        CCategoryVolume &volume = _akCategoryVolumes[i];
        if (volume._fDeltaVolume == 0.0f && !bForce)
            continue;
        const float step = volume._fDeltaVolume * fDelta;
        float current = volume._fCurrentVolume + step;
        if ((step > 0.0f && current >= volume._fTargetVolume) || (step < 0.0f && current <= volume._fTargetVolume)) {
            current = volume._fTargetVolume;
            volume._fDeltaVolume = 0.0f;
        }
        volume._fCurrentVolume = current;
        SetCategoryVolume(i == CATEGORY_MAX ? CATEGORY_ALL : static_cast<CATEGORY>(i), CalcLogVolume(current));
    }
}

void CSoundEngine::UpdateControllers(float fDelta) {
    for (auto it = _kSoundControllers.GetHead(); it;) {
        CSoundController *pController = *it;
        ++it;
        if (pController->_pCue) {
            if (pController->_pCue->IsDone()) {
                pController->_pCue->Release();
                pController->_pCue = nullptr;
            } else if (pController->_lRefCount >= 2) {
                continue;
            }
        }
        RemoveEntry(_kSoundControllers, pController);
        pController->Release();
    }
}

void CSoundEngine::UpdateSources(float fDelta) {
    ReleaseAll(_kTempSoundSources);
    for (auto it = _kActiveSoundSources.GetHead(); it;) {
        CSoundSource *pSource = *it;
        ++it;
        if (!pSource->Update(fDelta)) {
            DeactivateSource(pSource);
            continue;
        }
        if (pSource->_pSoundVoice && (pSource->_fIdleTime > 1.0f || _bSoundDisabled))
            DeactivateVoice(pSource->ReleaseVoice(), true);
    }
}

void CSoundEngine::FreeWaveBank(const char *pszName) {
    if (CWaveBank *pBank = FindWaveBank(pszName ? CRC(pszName) : CRC())) {
        RemoveEntry(_kWaveBanks, pBank);
        pBank->Release();
    }
}

void CSoundEngine::FreeSoundBank(CRC crcName) {
    CSoundBank *pBank = FindSoundBank(crcName);
    if (!pBank)
        return;
    for (auto it = _kSoundCues.GetHead(); it; ++it)
        if ((*it)->_pSoundBank == pBank)
            (*it)->Stop(true);
    RemoveEntry(_kSoundBanks, pBank);
    pBank->Release();
}

CWaveBank *CSoundEngine::FindWaveBank(CRC crcName) const {
    for (auto *pNode = _kWaveBanks.first; pNode; pNode = pNode->next)
        if (pNode->info->_crcName == crcName)
            return pNode->info;
    return nullptr;
}

CSoundBank *CSoundEngine::FindSoundBank(CRC crcName) const {
    for (auto *pNode = _kSoundBanks.first; pNode; pNode = pNode->next)
        if (pNode->info->_crcName == crcName)
            return pNode->info;
    return nullptr;
}

CSoundBank *CSoundEngine::FindSoundBankAndCueIndex(CRC crcName, int &lCueIndex) const {
    for (auto *pNode = _kSoundBanks.first; pNode; pNode = pNode->next) {
        const int index = pNode->info->FindCueIndex(crcName);
        if (index != -1) {
            lCueIndex = index;
            return pNode->info;
        }
    }
    missing::Note(missing::CUE, crcName.crc);
    return nullptr;
}

void CSoundEngine::AttachCue(CSoundCue *pCue) {
    for (auto *pNode = _kSoundCues.first; pNode; pNode = pNode->next)
        if (pNode->info == pCue)
            return;
    _kSoundCues.Append(pCue);
    pCue->AddRef();
}

void CSoundEngine::ActivateSource(CSoundSource *pSource, SOUNDSOURCEPRIORITY ePriority) {
    RemoveEntry(_kPassiveSoundSources, pSource);
    // Get2DSource takes one that is active when all are in use. The original enters it a second time then: later it is among the
    // free ones twice, goes to two users at once, and is freed twice when the mission ends.
    RemoveEntry(_kActiveSoundSources, pSource);
    _kActiveSoundSources.Append(pSource);
    pSource->Reset(ePriority);
}

void CSoundEngine::ReactivateSource(CSoundSource *pSource) {
    if (_bSoundDisabled)
        return;
    CSoundVoice *pVoice = FindPassiveVoice(pSource->_eType);
    if (!pVoice)
        pVoice = FindActiveVoice(pSource->_eType, pSource->_ePriority);
    if (!pVoice)
        return;
    if (pSource->AquireVoice(pVoice))
        pVoice->Release();
    else
        DeactivateVoice(pVoice, true);
}

void CSoundEngine::FreeAllWaveBanks(const CRC *pExceptions, const int nExceptions) {
    KillAllCues();
    for (auto it = _kWaveBanks.GetHead(); it;) {
        CWaveBank *pBank = *it;
        ++it;
        if (std::find(pExceptions, pExceptions + nExceptions, pBank->_crcName) != pExceptions + nExceptions)
            continue;
        RemoveEntry(_kWaveBanks, pBank);
        pBank->Release();
    }
}

void CSoundEngine::KillAllCues() {
    for (auto it = _kSoundCues.GetHead(); it; ++it)
        (*it)->Stop(true);
    Update(0.0f);
    Update(0.0f);
}

void CSoundEngine::DeactivateAllSources() {
    while (_kActiveSoundSources.first) {
        CSoundSource *pSource = _kActiveSoundSources.first->info;
        _kActiveSoundSources.Remove(_kActiveSoundSources.first);
        _kPassiveSoundSources.Append(pSource);
        DeactivateVoice(pSource->ReleaseVoice(), true);
    }
}

void CSoundEngine::DeactivateSource(CSoundSource *pSource) {
    if (pSource->parent)
        pSource->Detach();
    RemoveEntry(_kActiveSoundSources, pSource);
    _kPassiveSoundSources.Append(pSource);
    DeactivateVoice(pSource->ReleaseVoice(), true);
}

void CSoundEngine::ReleaseVoices() {
    for (CSoundList<CSoundSource *> *pList : {&_kActiveSoundSources, &_kPassiveSoundSources})
        for (auto it = pList->GetHead(); it; ++it)
            if (CSoundVoice *pVoice = (*it)->ReleaseVoice())
                _kSoundVoices.Append(pVoice);
    ReleaseAll(_kSoundVoices);
}

void CSoundEngine::ReleaseSources() {
    ReleaseAll(_kActiveSoundSources);
    ReleaseAll(_kPassiveSoundSources);
}

// A voice goes to a source that waits for one, else back to the free ones.
void CSoundEngine::DeactivateVoice(CSoundVoice *pVoice, bool bReallocate) {
    if (!pVoice)
        return;
    if (bReallocate && !_bSoundDisabled) {
        CSoundSource *pSource = FindWaitingSource(pVoice->_eType);
        if (pSource && pSource->AquireVoice(pVoice)) {
            pVoice->Release();
            return;
        }
    }
    _kSoundVoices.Append(pVoice);
}

float CSoundEngine::GetStreamLoad() const {
    return 0.0f;
}

float CSoundEngine::GetMemoryLoad() const {
    return 0.0f;
}

CSoundSource *CSoundEngine::GetTemp3DSource(const ZeroVector3 &kPosition, SOUNDSOURCEPRIORITY ePriority) {
    const float fCameraDistance = Zero_sqrt(GetListenerDistanceSq(kPosition));
    const float fMergeDistance = fCameraDistance > 5.0f ? fCameraDistance * 0.2f : 1.0f;
    // One that is near enough to the place for the listener will do.
    for (auto it = _kActiveSoundSources.GetHead(); it; ++it) {
        CSoundSource *pSource = *it;
        if (pSource->_bTemp && pSource->_eType == SOUNDSOURCETYPE_3D &&
            (ZeroVector3(pSource->_WorldMtx.posit___) - kPosition).GetLengthSq() <= fMergeDistance * fMergeDistance)
            return pSource;
    }
    CSoundSource *pSource = Get3DSource(ePriority);
    ZeroMatrix matrix = GetIdentityMatrix();
    matrix.posit___ = ZeroVector4(kPosition, 1.0f);
    pSource->SetLocalMatrix(matrix);
    pSource->UpdateWorldMatrix(true);
    pSource->_bTemp = true;
    _kTempSoundSources.Append(pSource);
    return pSource;
}

CSoundSource *CSoundEngine::Get3DSource(SOUNDSOURCEPRIORITY ePriority) {
    CSoundSource *pSource = FindPassiveSource(SOUNDSOURCETYPE_3D);
    if (!pSource)
        return CreateEmptySource();
    ActivateSource(pSource, ePriority);
    pSource->AddRef();
    return pSource;
}

CSoundSource *CSoundEngine::Get2DSource(SOUNDSOURCEPRIORITY ePriority) {
    CSoundSource *pSource = FindPassiveSource(SOUNDSOURCETYPE_2D);
    if (!pSource)
        pSource = FindActive2DSource();
    if (!pSource)
        return CreateEmptySource();
    ActivateSource(pSource, ePriority);
    pSource->AddRef();
    return pSource;
}

CSoundSource *CSoundEngine::GetMultiChannelSource(SOUNDSOURCEPRIORITY ePriority) {
    CSoundSource *pSource = FindPassiveSource(SOUNDSOURCETYPE_MULTICHANNEL);
    if (!pSource)
        return CreateEmptySource();
    ActivateSource(pSource, ePriority);
    pSource->AddRef();
    return pSource;
}

CSoundSource *CSoundEngine::FindActive2DSource() const {
    for (auto *pNode = _kActiveSoundSources.first; pNode; pNode = pNode->next)
        if (pNode->info != _p2DSoundSource && pNode->info->_eType == SOUNDSOURCETYPE_2D && pNode->info->_lMixBin == -1)
            return pNode->info;
    return nullptr;
}

CSoundSource *CSoundEngine::FindPassiveSource(SOUNDSOURCETYPE eType) const {
    for (auto *pNode = _kPassiveSoundSources.first; pNode; pNode = pNode->next)
        if (pNode->info->_eType == eType)
            return pNode->info;
    return nullptr;
}

CSoundSource *CSoundEngine::FindWaitingSource(SOUNDSOURCETYPE eType) {
    for (SOUNDSOURCEPRIORITY ePriority : {SOUNDSOURCEPRIORITY_HIGH, SOUNDSOURCEPRIORITY_MEDIUM, SOUNDSOURCEPRIORITY_LOW})
        if (CSoundSource *pSource = FindWaitingSourceByPriority(eType, ePriority))
            return pSource;
    return nullptr;
}

// 3D: the original means the one nearest to the listener, but it compares the wrong way round and never finds one. Nor
// does anybody wait: a source without a voice always counts as idle.
CSoundSource *CSoundEngine::FindWaitingSourceByPriority(SOUNDSOURCETYPE eType, SOUNDSOURCEPRIORITY ePriority) {
    CSoundSource *pNearest = nullptr;
    float nearest = 3.4028235e+38f;
    for (auto it = _kActiveSoundSources.GetHead(); it; ++it) {
        CSoundSource *pSource = *it;
        if (pSource->_eType != eType || pSource->IsIdle() || pSource->_pSoundVoice || pSource->_ePriority != ePriority)
            continue;
        if (eType != SOUNDSOURCETYPE_3D)
            return pSource;
        const float distance = Zero_sqrt(GetListenerDistanceSq(pSource->_WorldMtx.posit___));
        if (nearest > distance)
            continue;
        nearest = distance;
        pNearest = pSource;
    }
    return pNearest;
}

CSoundVoice *CSoundEngine::FindPassiveVoice(SOUNDSOURCETYPE eType) {
    for (auto *pNode = _kSoundVoices.first; pNode; pNode = pNode->next) {
        CSoundVoice *pVoice = pNode->info;
        if (pVoice->_eType == eType) {
            _kSoundVoices.Remove(pNode);
            return pVoice;
        }
    }
    return nullptr;
}

CSoundVoice *CSoundEngine::FindActiveVoice(SOUNDSOURCETYPE eType, SOUNDSOURCEPRIORITY ePriority) {
    CSoundVoice *pVoice = nullptr;
    if (ePriority < SOUNDSOURCEPRIORITY_LOW)
        pVoice = FindActiveVoiceByPriority(eType, SOUNDSOURCEPRIORITY_LOW);
    if (!pVoice && ePriority < SOUNDSOURCEPRIORITY_MEDIUM)
        pVoice = FindActiveVoiceByPriority(eType, SOUNDSOURCEPRIORITY_MEDIUM);
    return pVoice;
}

// Takes the voice from a source of this priority; 3D: from the one farthest from the listener.
CSoundVoice *CSoundEngine::FindActiveVoiceByPriority(SOUNDSOURCETYPE eType, SOUNDSOURCEPRIORITY ePriority) {
    CSoundSource *pFarthest = nullptr;
    float farthest = 0.0f;
    for (auto it = _kActiveSoundSources.GetHead(); it; ++it) {
        CSoundSource *pSource = *it;
        if (pSource->_eType != eType || pSource->_ePriority != ePriority || !pSource->_pSoundVoice)
            continue;
        if (eType != SOUNDSOURCETYPE_3D) {
            pFarthest = pSource;
            break;
        }
        const float distance = Zero_sqrt(GetListenerDistanceSq(pSource->_WorldMtx.posit___));
        if (farthest <= distance) {
            farthest = distance;
            pFarthest = pSource;
        }
    }
    return pFarthest ? pFarthest->ReleaseVoice() : nullptr;
}

bool CSoundEngine::Play(CRC crcName) {
    return InternalPlay(_p2DSoundSource, crcName);
}

bool CSoundEngine::InternalPlay(CSoundSource *pSource, CRC crcName) {
    trace::Call("CSoundEngine::InternalPlay", "crcName", crcName);
    if (crcName == CRC() || !pSource)
        return false;
    int lCueIndex = 0;
    CSoundBank *pBank = FindSoundBankAndCueIndex(crcName, lCueIndex);
    CSoundCue *pCue = nullptr;
    return pBank && pBank->Prepare(lCueIndex, &pCue) && pCue->Play(pSource);
}

bool CSoundEngine::CheckCueExistance(CRC crcName) {
    int lCueIndex = 0;
    return FindSoundBankAndCueIndex(crcName, lCueIndex) != nullptr;
}

CSoundController *CSoundEngine::PlayControlled(CRC crcName) {
    return InternalPlayControlled(_p2DSoundSource, crcName);
}

CSoundController *CSoundEngine::PlayControlledMultichannel(CRC crcName) {
    return InternalPlayControlled(_pDefaultSoundSource, crcName);
}

CSoundController *CSoundEngine::InternalPlayControlled(CSoundSource *pSource, CRC crcName) {
    trace::Call("CSoundEngine::InternalPlayControlled", "crcName", crcName);
    if (crcName == CRC() || !pSource)
        return nullptr;
    int lCueIndex = 0;
    CSoundBank *pBank = FindSoundBankAndCueIndex(crcName, lCueIndex);
    CSoundCue *pCue = nullptr;
    if (!pBank || !pBank->Prepare(lCueIndex, &pCue) || !pCue->Play(pSource))
        return nullptr;
    auto *pController = new CSoundController(pBank, pCue, lCueIndex);
    _kSoundControllers.Append(pController);
    pController->AddRef();
    return pController;
}

CSoundController *CSoundEngine::InternalPrepareControlled(CSoundSource *pSource, CRC crcName) {
    trace::Call("CSoundEngine::InternalPrepareControlled", "crcName", crcName);
    if (crcName == CRC() || !pSource)
        return nullptr;
    int lCueIndex = 0;
    CSoundBank *pBank = FindSoundBankAndCueIndex(crcName, lCueIndex);
    CSoundCue *pCue = nullptr;
    if (!pBank || !pBank->Prepare(lCueIndex, &pCue))
        return nullptr;
    auto *pController = new CSoundController(pBank, pSource, pCue, lCueIndex);
    _kSoundControllers.Append(pController);
    pController->AddRef();
    return pController;
}

CSoundController *CSoundEngine::PrepareControlled(CRC crcName) {
    return InternalPrepareControlled(_p2DSoundSource, crcName);
}

int CSoundEngine::GetObstructionLevel() const {
    return _lObstructionLevel;  // inlined
}

float CSoundEngine::GetObstructionFactor() const {
    return _fObstructionFactor;  // inlined
}

int CSoundEngine::GetOcclusionLevel() const {
    return _lOcclusionLevel;  // inlined
}

float CSoundEngine::GetOcclusionFactor() const {
    return _fOcclusionFactor;  // inlined
}

int CSoundEngine::GetEnvironment() const {
    return _iEnvironment;  // inlined
}

const ZeroMatrix &CSoundEngine::GetListener() const {
    return _kListeners[local_players::Current()]._kMatrix;
}

CSoundRoom *CSoundEngine::GetListenerRoom() const {
    return _kListeners[local_players::Current()]._pRoom;  // inlined
}

CSoundEngine::SPEAKER CSoundEngine::GetSpeakerSetup() const {
    return _eSpeakerSetup;  // inlined
}

bool CSoundEngine::IsInitialized() const {
    return _bInitialized;  // inlined
}

void CSoundEngine::SetCategoryVolume(CSoundEngine::CATEGORY eCategory, int lVolume) {}

}  // namespace fswth
