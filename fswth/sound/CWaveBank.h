#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/sound/CSoundUnknown.h"

namespace fswth {

class CWaveBank : public CSoundUnknown {
public:
    CWaveBank(const CWaveBank &) = default;
    CWaveBank(const char *pszName, void *pData, unsigned int lDataSize, bool bDataOwner);
    virtual bool SetupStream(void *, int, int) = 0;
    virtual void ShutdownStream() = 0;
    bool IsStreamed() const;
    const char *GetName() const;
    CRC GetNameCRC() const;
    virtual ~CWaveBank();
    CWaveBank &operator=(const CWaveBank &) = default;

    CRC _crcName;
    void *_hStream;
    int _lStreamBufferInMilliseconds;
    int64_t _lStreamOffset;
    bool _bDataOwner;
    unsigned char *_pData;
    unsigned int _lDataSize;
};

}  // namespace fswth
