#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CSoundUnknown {
public:
    CSoundUnknown(const CSoundUnknown &) = default;
    CSoundUnknown();
    int AddRef();
    int Release();
    int GetRefCount() const;
    virtual ~CSoundUnknown();
    CSoundUnknown &operator=(const CSoundUnknown &) = default;

    int _lRefCount;
};

}  // namespace fswth
