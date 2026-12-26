#include "fswth/network/CNetTimeout.h"

namespace fswth {

CNetTimeout::CNetTimeout() : _reason(NO_REASON), _timedOut(false) {
}

void CNetTimeout::Start(CNetTimeout::REASON reason) {
    _reason = reason;
    _timedOut = false;
    _timer.Start(GetTimeForReason(reason));
}

bool CNetTimeout::IsFinished() {
    if (_reason == NO_REASON || _timedOut)
        return true;
    if (!_timer.IsFinished())
        return false;
    if (_reason != HOST_TELLING_CLIENT_TO_START_GAME_FROM_LOBBY) {
        HandleTimeout();
        _timedOut = true;
    }
    return true;
}

void CNetTimeout::Clear() {
    _reason = NO_REASON;
    _timedOut = false;
}

// Only took the state "in a game that can be joined" back at Xbox Live (XOnlineNotificationSetState)
void CNetTimeout::HandleTimeout() {
}

uint32_t CNetTimeout::GetTimeForReason(CNetTimeout::REASON reason) const {
    switch (reason) {
    case HOST_TELLING_CLIENT_TO_START_GAME_DURING_RESTORE:
    case CLIENT_WAITING_FOR_START_GAME_PACKET_DURING_RESTORE:
    case HOST_WAITING_FOR_CLIENT_TO_FINISH_LOADING:
    case CLIENT_SENDING_FINISHED_LOADING:
    case HOST_WAITING_FOR_CLIENT_TO_ENTER_LOBBY:
    case CLIENT_WAITING_TO_BE_ACCEPTED_INTO_GAME:
    case CLIENT_WAITING_FOR_TIMESYNC:
        return 60000;
    case HOST_TELLING_CLIENT_TO_START_GAME_FROM_LOBBY:
    case CLIENT_WAITING_FOR_START_GAME_PACKET_FROM_LOBBY:
        return 4000;
    case HOST_REDEPLOYING:
        return 3000;
    default:
        return 15000;
    }
}

}  // namespace fswth
