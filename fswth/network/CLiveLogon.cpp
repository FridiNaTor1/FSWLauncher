#include "fswth/network/CLiveLogon.h"

#include "fswth/network/CNetError.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"

// The login of the console's accounts. It is WarriorSpy's sign-in here (live_service.h), which starts by itself with the
// account used last and comes back by itself after a break; this class shows the game where it stands.
namespace fswth {

HRESULT Pandemic_OnlineSilentLogon(uint32_t, XONLINETASK_HANDLE__ *&_hLogonTask) {
    _hLogonTask = nullptr;
    return live_service::GetSignIn().state == live_service::SignIn::Out
            ? static_cast<HRESULT>(XONLINE_E_SILENT_LOGON_DISABLED) : 0;
}

CLiveLogon::CLiveLogon()
    : _hasMessage(false), _bSilentLogon(false), _bSilentLogonError(false), _bSilentLogonPasscodeRequired(false),
      _state(LOGON_STATE_NONE), _loggedInUser(), _hLogonTask(nullptr), _hStartup(nullptr) {
}

CLiveLogon::~CLiveLogon() = default;

bool CLiveLogon::IsLoggedIn() const {
    return _state == LOGON_STATE_ESTABLISHED;
}

bool CLiveLogon::IsAutoLogonAllowed() const {
    return XGetAutoLogonFlag() == 1;
}

// One player signs in for the whole machine; the original took up to four guests of that account with him.
bool CLiveLogon::Login(_XONLINE_USER *users) {
    SignOff();
    const _XONLINE_USER *pUser = nullptr;
    for (int i = 0; i < 4 && !pUser; i++)
        if (users[i].xuid.qwUserID)
            pUser = &users[i];
    if (!pUser || !live_service::Choose(static_cast<int>(pUser->xuid.qwUserID))) {
        CNetError::HandleError(static_cast<HRESULT>(XONLINE_E_LOGON_INVALID_USER));
        return false;
    }
    _state = LOGON_STATE_LOGON_RUNNING;
    return true;
}

bool CLiveLogon::SilentLogon(unsigned int gamepadIndex) {
    _bSilentLogon = false;
    _bSilentLogonError = false;
    _bSilentLogonPasscodeRequired = false;
    const HRESULT hr = Pandemic_OnlineSilentLogon(gamepadIndex, _hLogonTask);
    if (hr != 0)
        return false;
    _state = LOGON_STATE_SILENT_LOGON_RUNNING;
    _bSilentLogon = true;
    return true;
}

bool CLiveLogon::IsSilentLogon() const {
    return _bSilentLogon;
}

bool CLiveLogon::IsSilentLogonError() const {
    return _bSilentLogonError;
}

bool CLiveLogon::IsSilentPasscodeRequired() const {
    return _bSilentLogonPasscodeRequired;
}

static uint32_t ErrorOf(live_service::SignIn state) {
    using live_service::SignIn;
    switch (state) {
    case SignIn::Denied: return XONLINE_E_LOGON_INVALID_USER;
    case SignIn::InUse:
    case SignIn::Elsewhere: return XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON;
    case SignIn::UpdateRequired: return XONLINE_E_LOGON_UPDATE_REQUIRED;
    default: return XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE;
    }
}

// False: the login that was wanted failed, or the one that stood is lost. The original threw the players out of their
// game with that; their packets do not need the server, so a game that runs goes on, and in the menus without a network
// nobody is told about a connection that comes back by itself.
bool CLiveLogon::Update() {
    using live_service::SignIn;
    if (!live_service::IsRunning())
        return _state != LOGON_STATE_NONE;
    const SignIn state = live_service::GetSignIn().state;
    if (state == SignIn::In) {
        if (_state != LOGON_STATE_ESTABLISHED || _loggedInUser.xuid.qwUserID != static_cast<uint64_t>(live_service::GetSignIn().account))
            FinishLogon(0);
        return true;
    }
    if (state == SignIn::Going) {
        if (_state == LOGON_STATE_NONE)
            _state = LOGON_STATE_SILENT_LOGON_RUNNING;
        return true;
    }
    if (_state == LOGON_STATE_NONE)
        return false;
    const CNetManager &manager = CNetManager::Get();
    if (_state == LOGON_STATE_ESTABLISHED && manager._state != MULTIPLAYER_GAME_STATE_NONE && !manager._bLAN)
        return true;
    const LOGON_STATE before = _state;
    _state = LOGON_STATE_NONE;
    if (before == LOGON_STATE_SILENT_LOGON_RUNNING)
        _bSilentLogonError = true;
    else if (before == LOGON_STATE_LOGON_RUNNING || (CNetState::Get()._bNetworking && !manager._bLAN))
        CNetError::HandleError(static_cast<HRESULT>(before == LOGON_STATE_ESTABLISHED && ErrorOf(state) == XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE
                        ? XONLINE_E_LOGON_CONNECTION_LOST : ErrorOf(state)));
    SignOff();
    return false;
}

// Only here: whoever asked for the sign-off decides whether the account stays signed in at WarriorSpy.
bool CLiveLogon::SignOff() {
    _state = LOGON_STATE_NONE;
    _bSilentLogon = false;
    _hasMessage = false;
    _loggedInUser = {};
    return true;
}

bool CLiveLogon::FinishLogon(HRESULT hr) {
    if (hr < 0)
        return false;
    const live_service::SignInState &signIn = live_service::GetSignIn();
    _loggedInUser = {};
    _loggedInUser.xuid.qwUserID = static_cast<uint64_t>(signIn.account);
    str::Copy(_loggedInUser.szGamertag, signIn.name.c_str(), kNameSize);
    _state = LOGON_STATE_ESTABLISHED;
    _bSilentLogonError = false;
    CBackGroundUI::SetShowSilentLoginFailedMsg(false);
    CBackGroundUI::SetGamerTag(_loggedInUser.szGamertag);
    return true;
}

bool CLiveLogon::GetHasMessage() const {
    return _hasMessage;  // inlined
}

CLiveLogon::LOGON_STATE CLiveLogon::GetLogonState() const {
    return _state;  // inlined
}

const _XONLINE_USER &CLiveLogon::GetLoggedInUser() const {
    return _loggedInUser;  // inlined
}

}  // namespace fswth
