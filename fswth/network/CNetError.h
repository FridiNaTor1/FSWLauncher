#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CNetError {
public:
    static void ClearError();
    static void HandleError(HRESULT hResult);
    static HRESULT GetLastError();
    static bool HasErrorOccured();

    static HRESULT _sLastError;
};

}  // namespace fswth
