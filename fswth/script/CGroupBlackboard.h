#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CGroupMessage {
public:
    enum CGroupMessageType : int {
        GM_ANY, GM_UNKNOWN, GM_AIRSTRIKE, GM_MOVING, GM_FLANKED, GM_NUM_OF_MESSAGE_TYPES,
    };

    CGroupMessage();
    float GetAge();

    ZeroVector3 _vTargetPosition;
    CGroupMessage::CGroupMessageType _messageType;
    float _fMessageTime;
    CCore *_pTargetCore;
    CCore *_pSender;
};

class CGroupBlackboard {
public:
    CGroupBlackboard(const CGroupBlackboard &) = default;
    CGroupBlackboard();
    void ClearData();
    void AddMessage(CGroupMessage &newMessage);
    void RemoveMessages(CGroupMessage::CGroupMessageType messageType, CCore *pSender);
    bool FindMessages(ZeroList<CGroupMessage> &messagesOut, CGroupMessage::CGroupMessageType messageType,
            CCore *pSender);
    void ReportMovement(CCore *pCore, const ZeroVector3 &vDest);
    CGroupBlackboard &operator=(const CGroupBlackboard &) = default;

    ZeroList<CGroupMessage> _messageList;
    int _iMaxListSize;
};

}  // namespace fswth
