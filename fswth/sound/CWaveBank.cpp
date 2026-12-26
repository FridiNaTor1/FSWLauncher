#include "fswth/sound/CWaveBank.h"

#include <cstdio>

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

CWaveBank::CWaveBank(const char *pszName, void *pData, unsigned int lDataSize, bool bDataOwner)
    : _crcName(pszName), _hStream(nullptr), _lStreamBufferInMilliseconds(250), _lStreamOffset(0), _bDataOwner(bDataOwner),
      _pData(static_cast<unsigned char *>(pData)), _lDataSize(lDataSize) {}

CWaveBank::~CWaveBank() {
    if (_bDataOwner)
        delete[] _pData;
}

bool CWaveBank::IsStreamed() const {
    return _hStream != nullptr;
}

const char *CWaveBank::GetName() const {
    return nullptr;  // not kept, only its checksum
}

CRC CWaveBank::GetNameCRC() const {
    return _crcName;
}

}  // namespace fswth
