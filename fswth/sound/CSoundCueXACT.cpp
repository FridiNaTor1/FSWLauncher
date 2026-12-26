#include "fswth/sound/CSoundCueXACT.h"

#include <algorithm>
#include <cstring>

#include "fswth/runtime/xact.h"
#include "fswth/sound/CSoundBankXACT.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/sound/CSoundVoiceXACT.h"

namespace fswth {

CSoundCueXACT::CSoundCueXACT(CSoundBank *pSoundBank, int lCueIndex, IXACTSoundCue *pXACTSoundCue)
    : CSoundCue(pSoundBank, lCueIndex), _pXACTSoundCue(pXACTSoundCue) {}

CSoundCueXACT::~CSoundCueXACT() = default;

bool CSoundCueXACT::SetParameter(const char *pszParameter, float fValue) {
    if (!_pSoundBank || !_pXACTSoundCue)
        return false;
    struct {
        IXACTSoundCue *pCue;
        float fValue;
        char szName[17];  // (names have 16 characters)
        void operator()() const { pCue->SetParameter(szName, fValue); }
    } kChange = {_pXACTSoundCue, fValue, {}};
    std::memcpy(kChange.szName, pszParameter, std::min<size_t>(std::strlen(pszParameter), 16));
    static_cast<CSoundBankXACT *>(_pSoundBank)->_pXACTSoundBank->pEngine->Post(kChange);
    return true;
}

bool CSoundCueXACT::Prepare() {
    if (_pXACTSoundCue)
        return false;
    IXACTSoundBank *pBank = static_cast<CSoundBankXACT *>(_pSoundBank)->_pXACTSoundBank;
    const auto lock = pBank->pEngine->Lock();
    if (!pBank->Prepare(static_cast<uint32_t>(_lCueIndex), XACT_FLAG_PREPARE, &_pXACTSoundCue))
        return false;
    // One that picks its sound while it plays has no length.
    const CXACTSoundbankCue *pCue = _pSoundBank->GetXACTCue(_lCueIndex);
    if (pCue && pCue->_lSoundIndex != 0xffff) {
        IXACTSoundBank::CueProperties kProperties;
        pBank->GetSoundCueProperties(static_cast<uint32_t>(_lCueIndex), kProperties);
        _lSoundIndex = static_cast<int>(kProperties.dwSoundIndex);
        _fLength = static_cast<float>(kProperties.dwLength) * 0.001f;
    }
    return true;
}

bool CSoundCueXACT::Play(CSoundSource *pSoundSource) {
    if (!pSoundSource || !_pXACTSoundCue)
        return false;
    if (!pSoundSource->_pSoundVoice)
        CSoundEngine::Get().ReactivateSource(pSoundSource);
    if (!pSoundSource->_pSoundVoice)
        return false;
    IXACTSoundBank *pBank = static_cast<CSoundBankXACT *>(_pSoundBank)->_pXACTSoundBank;
    const auto lock = pBank->pEngine->Lock();
    if (!pBank->Play(_pXACTSoundCue, static_cast<CSoundVoiceXACT *>(pSoundSource->_pSoundVoice)->_pXACTSoundSource,
                XACT_FLAG_PLAY_PREPARED))
        return false;
    _pXACTSoundCue->RegisterNotification(XACT_NOTIFICATION_STOP);
    return true;
}

// Without bImmediatly the sound fades as its bank says; either way it is no longer ours.
void CSoundCueXACT::Stop(bool bImmediatly) {
    if (!_pXACTSoundCue)
        return;
    IXACTSoundBank *pBank = static_cast<CSoundBankXACT *>(_pSoundBank)->_pXACTSoundBank;
    const auto lock = pBank->pEngine->Lock();
    pBank->Stop(static_cast<uint32_t>(_lCueIndex), (bImmediatly ? XACT_FLAG_STOP_IMMEDIATE : 0u) | XACT_FLAG_AUTORELEASE,
            _pXACTSoundCue);
    _pXACTSoundCue = nullptr;
}

void CSoundCueXACT::DebugRender(ZeroCamera *pCamera, CUIFont *pFont) {
    CSoundCue::DebugRender(pCamera, pFont);
}

IXACTSoundCue *CSoundCueXACT::GetXACTSoundCue() const {
    return _pXACTSoundCue;
}

bool CSoundCueXACT::IsDone() const {
    return !_pXACTSoundCue;
}

}  // namespace fswth
