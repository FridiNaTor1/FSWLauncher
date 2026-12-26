#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CWaveBank.h"

namespace fswth {

class CWaveBankXACT : public CWaveBank {
public:
    CWaveBankXACT(const CWaveBankXACT &) = default;
    CWaveBankXACT(const char *pszName, void *pData, unsigned int lDataSize, bool bDataOwner);
    CWaveBankXACT(const char *pszName, IXACTWaveBank *pBank);  // it owns the bank
    virtual bool SetupStream(void *hFile, int lOffset, int lBufferInMilliseconds) override;
    virtual void ShutdownStream() override;
    IXACTWaveBank *GetXACTWaveBank() const;
    virtual ~CWaveBankXACT();
    CWaveBankXACT &operator=(const CWaveBankXACT &) = default;

    IXACTWaveBank *_pXACTWaveBank;
};

}  // namespace fswth
