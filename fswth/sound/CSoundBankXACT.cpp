#include "fswth/sound/CSoundBankXACT.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/xact.h"
#include "fswth/sound/CSoundCueXACT.h"
#include "fswth/sound/CSoundEngineXACT.h"

namespace fswth {

CSoundBankXACT::CSoundBankXACT(CRC crcName, void *pData, unsigned int lDataSize, bool bDataOwner)
    : CSoundBank(crcName, pData, lDataSize, bDataOwner), _pXACTSoundBank(nullptr) {
    IXACTEngine *pEngine = CSoundEngineXACT::Get().GetXACTEngine();
    const auto lock = pEngine->Lock();
    _pXACTSoundBank = pEngine->CreateSoundBank(_pData, _lDataSize);
}

CSoundBankXACT::~CSoundBankXACT() {
    if (!_pXACTSoundBank)
        return;
    const auto lock = _pXACTSoundBank->pEngine->Lock();
    _pXACTSoundBank->Stop(0xffffffff, 0);
    _pXACTSoundBank->Release();
    _pXACTSoundBank = nullptr;
}

bool CSoundBankXACT::Prepare(int lCueIndex, CSoundCue **ppCue) {
    if (!_pXACTSoundBank)
        return false;
    auto *pCue = new CSoundCueXACT(this, lCueIndex, nullptr);
    if (!pCue->Prepare()) {
        pCue->Release();
        return false;
    }
    CSoundEngine::Get().AttachCue(pCue);
    pCue->Release();
    if (ppCue)
        *ppCue = pCue;
    return true;
}

int CSoundBankXACT::FindCueIndex(const char *pszName) const {
    return CSoundBank::FindCueIndex(pszName);
}

int CSoundBankXACT::FindCueIndex(CRC crcName) const {
    return CSoundBank::FindCueIndex(crcName);
}

IXACTSoundBank *CSoundBankXACT::GetXACTSoundBank() const {
    return _pXACTSoundBank;
}

}  // namespace fswth
