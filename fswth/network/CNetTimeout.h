#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetTimer.h"

namespace fswth {

class CNetTimeout {
public:
    enum REASON : int {
        NO_REASON, HOST_TELLING_CLIENT_TO_START_GAME_DURING_RESTORE, HOST_TELLING_CLIENT_TO_START_GAME_FROM_LOBBY,
        CLIENT_WAITING_FOR_START_GAME_PACKET_DURING_RESTORE, CLIENT_WAITING_FOR_START_GAME_PACKET_FROM_LOBBY,
        HOST_WAITING_FOR_CLIENT_TO_FINISH_LOADING, CLIENT_SENDING_FINISHED_LOADING,
        HOST_WAITING_FOR_CLIENT_TO_ENTER_LOBBY, CLIENT_WAITING_TO_BE_ACCEPTED_INTO_GAME, CLIENT_WAITING_FOR_TIMESYNC,
        PEER_ENDING_INTERNET_GAME, HOST_REDEPLOYING, CLIENT_WAITING_AT_SAVEPOINT,
    };

    CNetTimeout();
    void Start(CNetTimeout::REASON reason);
    bool IsFinished();
    void Clear();
    void HandleTimeout();
    uint32_t GetTimeForReason(CNetTimeout::REASON reason) const;

    CNetTimer _timer;
    CNetTimeout::REASON _reason;
    bool _timedOut;
};

}  // namespace fswth
