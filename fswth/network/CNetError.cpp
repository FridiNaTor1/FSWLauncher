#include "fswth/network/CNetError.h"

#include "fswth/network/CNetService.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

HRESULT CNetError::_sLastError;

void CNetError::ClearError() {
    _sLastError = 0;
}

void CNetError::HandleError(HRESULT hResult) {
    if (_sLastError != 0)
        return;
    _sLastError = hResult;
    const auto error = static_cast<uint32_t>(hResult);
    if (error == NET_E_CABLE_LOST) {
        if (CNetService::Get().IsLoggedIn())
            _sLastError = static_cast<HRESULT>(NET_E_CABLE_LOST_ONLINE);
    } else if (error != XONLINE_E_LOGON_NO_NETWORK_CONNECTION && error != XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON) {
        return;
    }
    // Nobody asked for the silent login at the start, and nobody needs to know that it failed.
    const auto &state = static_cast<const CNetStateXbox &>(CNetState::Get());
    if (state.IsSilentLogon() && !state._bNetworking && !state._bDisplayLiveError)
        _sLastError = 0;
}

HRESULT CNetError::GetLastError() {
    return _sLastError;
}

bool CNetError::HasErrorOccured() {
    return _sLastError != 0;
}

}  // namespace fswth
