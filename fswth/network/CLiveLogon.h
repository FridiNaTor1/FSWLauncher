#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CLiveLogon {
public:
    enum LOGON_STATE : int {
        LOGON_STATE_NONE, LOGON_STATE_SILENT_LOGON_RUNNING, LOGON_STATE_LOGON_RUNNING, LOGON_STATE_ESTABLISHED,
    };

    CLiveLogon();
    ~CLiveLogon();
    bool GetHasMessage() const;
    bool IsLoggedIn() const;
    CLiveLogon::LOGON_STATE GetLogonState() const;
    bool IsAutoLogonAllowed() const;
    const _XONLINE_USER &GetLoggedInUser() const;
    bool Login(_XONLINE_USER *users);
    bool SilentLogon(unsigned int gamepadIndex);
    bool IsSilentLogon() const;
    bool IsSilentLogonError() const;
    bool IsSilentPasscodeRequired() const;
    bool Update();
    bool SignOff();
    bool FinishLogon(HRESULT hr);

    bool _hasMessage;
    bool _bSilentLogon;
    bool _bSilentLogonError;
    bool _bSilentLogonPasscodeRequired;
    CLiveLogon::LOGON_STATE _state;
    _XONLINE_USER _loggedInUser;
    XONLINETASK_HANDLE__ *_hLogonTask;
    XONLINETASK_HANDLE__ *_hStartup;
};

HRESULT Pandemic_OnlineSilentLogon(uint32_t port, XONLINETASK_HANDLE__ *&_hLogonTask);

}  // namespace fswth
