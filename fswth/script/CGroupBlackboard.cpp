#include "fswth/script/CGroupBlackboard.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

float CGroupMessage::GetAge() {
    return ZeroTime::GetSimTime().GetTime() - _fMessageTime;
}

CGroupBlackboard::CGroupBlackboard() {
    _iMaxListSize = 0x32;
}

void CGroupBlackboard::ClearData() {
    _iMaxListSize = 50;
    _messageList.RemoveAll();
}

bool CGroupBlackboard::FindMessages(ZeroList<CGroupMessage> &messagesOut,
        CGroupMessage::CGroupMessageType messageType, CCore *pSender) {
    for (auto *pNode = _messageList.GetFirst(); pNode; pNode = pNode->next) {
        if ((messageType == CGroupMessage::GM_ANY || messageType == pNode->info._messageType) &&
                (!pSender || pSender == pNode->info._pSender))
            messagesOut.Append(pNode->info);
    }
    return messagesOut.GetCount() > 0;
}

void CGroupBlackboard::RemoveMessages(CGroupMessage::CGroupMessageType messageType, CCore *pSender) {
    // The message after a removed one is passed over, as in the original
    for (auto iter = _messageList.GetHead(); iter; ++iter) {
        if ((messageType == CGroupMessage::GM_ANY || messageType == (*iter)._messageType) &&
                (!pSender || pSender == (*iter)._pSender)) {
            iter = _messageList.Remove(iter);
            if (!iter)
                return;
        }
    }
}

void CGroupBlackboard::AddMessage(CGroupMessage &newMessage) {
    newMessage._fMessageTime = ZeroTime::GetSimTime().GetTime();
    _messageList.Append(newMessage);
    // The newest go when the list is full, as in the original
    while (_messageList.GetCount() > _iMaxListSize)
        _messageList.Remove(_messageList.last);
}

void CGroupBlackboard::ReportMovement(CCore *pCore, const ZeroVector3 &vDest) {
    if (!pCore)
        return;
    RemoveMessages(CGroupMessage::GM_MOVING, pCore);
    CGroupMessage newMessage;
    newMessage._vTargetPosition = vDest;
    newMessage._messageType = CGroupMessage::GM_MOVING;
    newMessage._pSender = pCore;
    AddMessage(newMessage);
    CAISoldier *pSoldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    CAISquad *pSquad = pSoldier ? pSoldier->GetSquad() : nullptr;
    if (pSquad) {
        pSquad->_DestMap.Remove(pSoldier);
        pSquad->AddDestination(pSoldier, vDest);
    }
}

CGroupMessage::CGroupMessage() {
    _messageType = GM_UNKNOWN;  // inlined; unset in the original
    _fMessageTime = 0.0f;
    _pTargetCore = nullptr;
    _pSender = nullptr;
}

}  // namespace fswth
