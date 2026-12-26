#include "fswth/sound/CWaveBankXACT.h"

#include <cstdio>

#include "fswth/runtime/xact.h"
#include "fswth/sound/CSoundEngineXACT.h"

namespace fswth {

CWaveBankXACT::CWaveBankXACT(const char *pszName, void *pData, unsigned int lDataSize, bool bDataOwner)
    : CWaveBank(pszName, pData, lDataSize, bDataOwner), _pXACTWaveBank(nullptr) {
    if (!_pData || !lDataSize)
        return;
    IXACTEngine *pEngine = CSoundEngineXACT::Get().GetXACTEngine();
    const auto lock = pEngine->Lock();
    _pXACTWaveBank = pEngine->RegisterWaveBank(_pData, _lDataSize);
}

CWaveBankXACT::CWaveBankXACT(const char *pszName, IXACTWaveBank *pBank)
    : CWaveBank(pszName, nullptr, 0, false), _pXACTWaveBank(pBank) {
    _hStream = pBank->pSource.get();
}

CWaveBankXACT::~CWaveBankXACT() {
    CWaveBankXACT::ShutdownStream();
}

// The bank owns the file from here on. What is read ahead of a voice is always more than lBufferInMilliseconds asks for
// (xact_stream.h).
bool CWaveBankXACT::SetupStream(void *hFile, int lOffset, int lBufferInMilliseconds) {
    if (_pXACTWaveBank || _pData)
        return false;
    IXACTEngine *pEngine = CSoundEngineXACT::Get().GetXACTEngine();
    const auto lock = pEngine->Lock();
    _pXACTWaveBank = pEngine->RegisterWaveBank(static_cast<std::FILE *>(hFile), lOffset, true);
    if (!_pXACTWaveBank)
        return false;
    _hStream = hFile;
    _lStreamOffset = lOffset;
    _lStreamBufferInMilliseconds = lBufferInMilliseconds;
    return true;
}

void CWaveBankXACT::ShutdownStream() {
    if (_pXACTWaveBank) {
        const auto lock = _pXACTWaveBank->pEngine->Lock();
        _pXACTWaveBank->Release();
        _pXACTWaveBank = nullptr;
    }
    _hStream = nullptr;
    _lStreamOffset = 0;
    _lStreamBufferInMilliseconds = 0;
}

IXACTWaveBank *CWaveBankXACT::GetXACTWaveBank() const {
    return _pXACTWaveBank;
}

}  // namespace fswth
