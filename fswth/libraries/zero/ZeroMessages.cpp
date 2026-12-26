#include "fswth/libraries/zero/ZeroMessages.h"

namespace fswth {

ZeroMsgManagerImp::ZeroMsgManagerImp()
    : _pDelayedQueue(nullptr), _bInitialized(false), _Time(0), _MsgProcLimit(0) {}

ZeroMsgManagerImp::~ZeroMsgManagerImp() {
    delete _pDelayedQueue;
    _HandlerMap.Cleanup();
}

ZeroMsgManagerImp &ZeroMsgManagerImp::Get() {
    // never destroyed: handlers in other static data unregister themselves on the way out
    return fsw::Once([]() -> auto & {
        static ZeroMsgManagerImp &singleton = *new ZeroMsgManagerImp;
        return singleton;
    });
}

ZeroMsgManager &MsgManager() {
    return ZeroMsgManagerImp::Get();
}

unsigned int ZeroMsgManagerImp::QueryMemSize(const ZeroMsgManager::CInitData &InitData) {
    return _HandlerMap.QueryMemSize(InitData._HandlerMapEntries);
}

bool ZeroMsgManagerImp::Init(const ZeroMsgManager::CInitData &InitData, void *pMem, unsigned int) {
    delete _pDelayedQueue;
    _pDelayedQueue = new ZeroHeap<ZeroMsgBase *, unsigned int>(InitData._DelayedQueueMaxItems, 0xffffffff);
    // twice the original's size: a message with pointers in it is larger here
    if (!_ImmediateQueue.Init(InitData._ImmediateQueueSizeBytes * 2) ||
            !_HandlerMap.Init(pMem, InitData._HandlerMapEntries))
        return false;
    _Time = InitData._InitialTime;
    _MsgProcLimit = InitData._MsgProcLimit;
    _bInitialized = true;
    return true;
}

// The end of a mission: what is on its way is dropped. The handlers stay, those that live as long as the program register
// only once.
void ZeroMsgManagerImp::Cleanup() {
    _ImmediateQueue.Flush();
    while (_pDelayedQueue && _pDelayedQueue->GetCount()) {
        ::operator delete((*_pDelayedQueue)[1]);
        _pDelayedQueue->Pop();
    }
    _bInitialized = false;
}

int ZeroMsgManagerImp::CreateID() {
    static int id = 0;
    return ++id;
}

// The object may not have its ID yet (base classes, constructors): it goes into the map with the next update
void ZeroMsgManagerImp::RegisterHandler(ZeroMsgHandlerBase *pHandler, int MsgID) {
    _HandRegList.Append(CHandRegInfo(pHandler, MsgID));
}

void ZeroMsgManagerImp::UnregisterHandler(ZeroMsgHandlerBase *pHandler, int MsgID) {
    if (pHandler->_ObjID == ZeroID(0))
        _HandRegList.Remove(CHandRegInfo(pHandler, MsgID));
    else
        _HandlerMap.Remove(CHandlerKey(pHandler->_ObjID, MsgID));
}

void ZeroMsgManagerImp::RegisterGroup(ZeroMsgGroupBase *pGroup, ZeroID ObjID) {
    _GroupMap.Insert(pGroup, ObjID);
}

void ZeroMsgManagerImp::UnregisterGroup(ZeroID ObjID) {
    _GroupMap.Remove(ObjID);
}

ZeroMsgGroupBase *ZeroMsgManagerImp::FindGroup(ZeroID GroupID) const {
    const auto *node = _GroupMap.Find(GroupID);
    return node ? node->info : nullptr;
}

void ZeroMsgManagerImp::UpdateHandlers() {
    while (auto *node = _HandRegList.GetFirst()) {
        const CHandRegInfo info = node->info;
        info._pHandler->InitObjID();
        if (info._pHandler->_ObjID != ZeroID(0))
            _HandlerMap.Insert(CHandlerKey(info._pHandler->_ObjID, info._MsgID), CHandlerData(info._pHandler));
        _HandRegList.Remove(node);
    }
}

bool ZeroMsgManagerImp::Update(unsigned int Time) {
    _Time = Time;
    UpdateHandlers();
    while (DispatchImmediateQueue() && DispatchNextDelayedMsg()) {
    }
    return true;
}

// false: that is enough for this frame
bool ZeroMsgManagerImp::DispatchImmediateQueue() {
    unsigned int size, count = 0;
    while (void *item = _ImmediateQueue.GetHeadItem(size)) {
        if (++count >= _MsgProcLimit)
            return false;
        DispatchMsg(static_cast<ZeroMsgBase *>(item));
        _ImmediateQueue.Pop();
    }
    return true;
}

bool ZeroMsgManagerImp::DispatchNextDelayedMsg() {
    if (!_pDelayedQueue->GetCount())
        return false;
    ZeroMsgBase *msg = (*_pDelayedQueue)[1];
    if (msg->_Info._DelayedDeliveryTime > _Time)
        return false;
    _pDelayedQueue->Pop();
    const ZeroMsgHandlerResult result = DispatchMsg(msg);
    ::operator delete(msg);
    return result != ERROR_MSGRES;
}

ZeroMsgHandlerResult ZeroMsgManagerImp::DispatchMsg(ZeroMsgBase *pMsg) {
    if (pMsg->_Info._ExpirationDate && pMsg->_Info._ExpirationDate <= _Time)
        return UNUSED_MSGRES;
    if (_HandRegList.GetCount())
        UpdateHandlers();
    if (CHandlerData *handler = _HandlerMap.Find(CHandlerKey(pMsg->_Info._Recipient, pMsg->GetTypeID())))
        return handler->_pHandler->HandleMsg(*pMsg);
    if (ZeroMsgGroupBase *group = FindGroup(pMsg->_Info._Recipient))
        return group->HandleMsg(*pMsg);
    return NO_HANDLER_MSGRES;
}

void ZeroMsgManagerImp::Send(ZeroMsgBase &Msg) {
    Msg._Info._Timestamp = _Time;
    _ImmediateQueue.Push(&Msg, Msg.GetSize());
}

void ZeroMsgManagerImp::SendDelayed(ZeroMsgBase &Msg) {
    if (Msg._Info._DelayedDeliveryTime <= _Time) {
        Send(Msg);
        return;
    }
    if (!_pDelayedQueue || _pDelayedQueue->GetMaxSize() - _pDelayedQueue->GetCount() <= 1)
        return;
    Msg._Info._Timestamp = _Time;
    void *copy = ::operator new(Msg.GetSize());
    std::memcpy(copy, static_cast<const void *>(&Msg), Msg.GetSize());
    _pDelayedQueue->Push(static_cast<ZeroMsgBase *>(copy), 0u - Msg._Info._DelayedDeliveryTime);
}

void ZeroMsgManagerImp::SendNet(ZeroMsgBase &) {
}

void ZeroMsgGroup::Attach(ZeroID ObjID, bool bAddToFront) {
    if (auto *node = _ObjectList.Find(ObjID)) {
        if (bAddToFront)
            _ObjectList.RotateToBegin(node);
        else
            _ObjectList.RotateToEnd(node);
    } else if (bAddToFront) {
        _ObjectList.Prepend(ObjID);
    } else {
        _ObjectList.Append(ObjID);
    }
}

void ZeroMsgGroup::Detach(ZeroID ObjID) {
    _ObjectList.Remove(ObjID);
}

void ZeroMsgGroup::MoveToFront(ZeroID ObjID) {
    if (auto *node = _ObjectList.Find(ObjID))
        _ObjectList.RotateToBegin(node);
}

void ZeroMsgGroup::MoveToEnd(ZeroID ObjID) {
    if (auto *node = _ObjectList.Find(ObjID))
        _ObjectList.RotateToEnd(node);
}

// Every member gets it until one captures it
ZeroMsgHandlerResult ZeroMsgGroup::HandleMsg(ZeroMsgBase &Msg) {
    ZeroMsgHandlerResult result = UNUSED_MSGRES;
    for (auto *node = _ObjectList.GetFirst(); node; node = node->next) {
        Msg._Info._Recipient = node->info;
        const ZeroMsgHandlerResult r = ZeroMsgManagerImp::Get().DispatchMsg(&Msg);
        if (r == NO_HANDLER_MSGRES || r == UNUSED_MSGRES)
            continue;
        if (r != PROCESSED_MSGRES)
            return r;
        result = r;
    }
    return result;
}

}  // namespace fswth
