#pragma once
#include "engine/once.h"
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCircularBuffer.h"
#include "fswth/libraries/zero/ZeroHash.h"
#include "fswth/libraries/zero/ZeroHeap.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

enum ZeroMsgHandlerResult : int {
    ERROR_MSGRES = -1, NO_HANDLER_MSGRES = 1, UNUSED_MSGRES, PROCESSED_MSGRES, CAPTURED_MSGRES,
};

struct ZeroMsgInfo {
    ZeroMsgInfo(ZeroID Recipient = 0, ZeroID Sender = 0)
        : _Recipient(Recipient), _Sender(Sender), _DelayedDeliveryTime(0), _ExpirationDate(0), _Flags(0), _Timestamp(0) {}

    ZeroID _Recipient;
    ZeroID _Sender;
    unsigned int _DelayedDeliveryTime;
    unsigned int _ExpirationDate;
    unsigned int _Flags;
    unsigned int _Timestamp;
};

class ZeroMsgTypeInfo {
public:
    ZeroMsgTypeInfo() : _TypeID(0), _Size(0) {}
    ZeroMsgTypeInfo(int TypeID, int Size) : _TypeID(TypeID), _Size(Size) {}
    int GetTypeID() { return _TypeID; }
    unsigned int GetSize() { return _Size; }

    int _TypeID;
    unsigned int _Size;
};

struct ZeroMsgBase {
    ZeroMsgBase(ZeroMsgTypeInfo &TypeInfo, ZeroMsgInfo &Info) : _Info(Info), _MsgTypeInfo(TypeInfo) {}
    ZeroMsgBase(ZeroMsgTypeInfo &TypeInfo, ZeroID Recipient, ZeroID Sender)
        : _Info(Recipient, Sender), _MsgTypeInfo(TypeInfo) {}
    int GetTypeID() { return _MsgTypeInfo.GetTypeID(); }
    unsigned int GetSize() { return _MsgTypeInfo.GetSize(); }

    ZeroMsgInfo _Info;
    ZeroMsgTypeInfo &_MsgTypeInfo;
};

class ZeroMsgManager {
public:
    struct CInitData {
        unsigned int _InitialTime;
        unsigned int _ImmediateQueueSizeBytes;
        unsigned int _DelayedQueueMaxItems;
        unsigned int _MsgProcLimit;
        unsigned int _HandlerMapEntries;
    };

    virtual unsigned int QueryMemSize(const ZeroMsgManager::CInitData &) = 0;
    virtual bool Init(const ZeroMsgManager::CInitData &, void *, unsigned int) = 0;
    virtual void Cleanup() = 0;
    virtual void UpdateHandlers() = 0;
    virtual bool Update(unsigned int) = 0;
    virtual void RegisterHandler(ZeroMsgHandlerBase *, int) = 0;
    virtual void UnregisterHandler(ZeroMsgHandlerBase *, int) = 0;
    virtual void RegisterGroup(ZeroMsgGroupBase *, ZeroID) = 0;
    virtual void UnregisterGroup(ZeroID) = 0;
    virtual int CreateID() = 0;
    virtual void Send(ZeroMsgBase &) = 0;
    virtual void SendDelayed(ZeroMsgBase &) = 0;
    virtual void SendNet(ZeroMsgBase &) = 0;
    virtual ZeroMsgHandlerResult DispatchMsg(ZeroMsgBase *) = 0;
    virtual ZeroMsgGroupBase *FindGroup(ZeroID) const = 0;
    virtual ~ZeroMsgManager() {}
};

class ZeroMsgManagerImp : public ZeroMsgManager {
public:
    class CHandlerKey;
    class CHandlerData;
    struct CHandRegInfo;
    class CHandlerKey {
    public:
        CHandlerKey(ZeroID ObjID, int MsgID) : _ObjID(ObjID), _MsgID(MsgID) {}
        CHandlerKey() : _ObjID(0), _MsgID(0) {}
        unsigned int GetHash() const { return _MsgID * 0x10dcdu + _ObjID._ID * 0x1c587629u; }
        operator unsigned int() const { return GetHash(); }
        bool operator==(const CHandlerKey &o) const { return _ObjID == o._ObjID && _MsgID == o._MsgID; }
        bool operator!=(const CHandlerKey &o) const { return !(*this == o); }

        ZeroID _ObjID;
        int _MsgID;
    };
    class CHandlerData {
    public:
        CHandlerData(ZeroMsgHandlerBase *pHandler = nullptr) : _pHandler(pHandler) {}

        ZeroMsgHandlerBase *_pHandler;
    };
    struct CHandRegInfo {
        CHandRegInfo(ZeroMsgHandlerBase *pHandler = nullptr, int MsgID = 0) : _pHandler(pHandler), _MsgID(MsgID) {}
        bool operator==(const CHandRegInfo &o) const { return _pHandler == o._pHandler && _MsgID == o._MsgID; }

        ZeroMsgHandlerBase *_pHandler;
        int _MsgID;
    };
    typedef ZeroHashMap<ZeroMsgManagerImp::CHandlerKey,ZeroMsgManagerImp::CHandlerData,ZeroDoNothingHash<ZeroMsgManagerImp::CHandlerKey> > HandlerMapType;
    typedef ZeroTree<ZeroMsgGroupBase *,ZeroID> GroupMapType;
    typedef ZeroHeap<ZeroMsgBase *,unsigned int> DelayedQueueType;
    typedef ZeroList<ZeroMsgManagerImp::CHandRegInfo> HandRegListType;

    static ZeroMsgManagerImp &Get();
    virtual ~ZeroMsgManagerImp();
    virtual unsigned int QueryMemSize(const ZeroMsgManager::CInitData &InitData) override;
    virtual bool Init(const ZeroMsgManager::CInitData &InitData, void *pMem, unsigned int SizeBytes) override;
    virtual void Cleanup() override;
    virtual void UpdateHandlers() override;
    virtual bool Update(unsigned int Time) override;
    virtual void RegisterHandler(ZeroMsgHandlerBase *pHandler, int MsgID) override;
    virtual void UnregisterHandler(ZeroMsgHandlerBase *pHandler, int MsgID) override;
    virtual void RegisterGroup(ZeroMsgGroupBase *pGroup, ZeroID) override;
    virtual void UnregisterGroup(ZeroID) override;
    virtual int CreateID() override;
    virtual void Send(ZeroMsgBase &Msg) override;
    virtual void SendDelayed(ZeroMsgBase &Msg) override;
    virtual void SendNet(ZeroMsgBase &Msg) override;
    virtual ZeroMsgHandlerResult DispatchMsg(ZeroMsgBase *pMsg) override;
    virtual ZeroMsgGroupBase *FindGroup(ZeroID) const override;
    ZeroMsgManagerImp();
    bool DispatchImmediateQueue();
    bool DispatchNextDelayedMsg();

    ZeroHashMap<ZeroMsgManagerImp::CHandlerKey,ZeroMsgManagerImp::CHandlerData,ZeroDoNothingHash<ZeroMsgManagerImp::CHandlerKey> > _HandlerMap;
    ZeroTree<ZeroMsgGroupBase *,ZeroID> _GroupMap;
    ZeroHeap<ZeroMsgBase *,unsigned int> *_pDelayedQueue;
    ZeroList<ZeroMsgManagerImp::CHandRegInfo> _HandRegList;
    ZeroCircularBuffer _ImmediateQueue;
    bool _bInitialized;
    unsigned int _Time;
    unsigned int _MsgProcLimit;
};

class ZeroMsgHandlerBase {
public:
    virtual ~ZeroMsgHandlerBase() {}
    virtual ZeroMsgHandlerResult HandleMsg(ZeroMsgBase &) = 0;
    virtual void InitObjID() = 0;

    ZeroID _ObjID;
};

class ZeroMsgGroupBase {
public:
    ZeroID GetID() { return _ID; }
    virtual void Attach(ZeroID, bool) = 0;
    virtual void Detach(ZeroID) = 0;
    virtual void MoveToFront(ZeroID) = 0;
    virtual void MoveToEnd(ZeroID) = 0;
    virtual ZeroMsgHandlerResult HandleMsg(ZeroMsgBase &) = 0;
    ZeroMsgGroupBase(CRC Name) : _ID(ZeroID::CreateNamed(Name)) {}
    ZeroMsgGroupBase() : _ID(ZeroID::Create()) {}
    virtual ~ZeroMsgGroupBase() {}
    virtual void InitObjID() {}

    ZeroID _ID;
};

class ZeroMsgGroup : public ZeroMsgGroupBase {
public:
    typedef ZeroList<ZeroID> ObjectListType;

    virtual void Attach(ZeroID ObjID, bool bAddToFront) override;
    virtual void Detach(ZeroID ObjID) override;
    virtual void MoveToFront(ZeroID ObjID) override;
    virtual void MoveToEnd(ZeroID ObjID) override;
    virtual ZeroMsgHandlerResult HandleMsg(ZeroMsgBase &Msg) override;

    ZeroList<ZeroID> _ObjectList;
};

ZeroMsgManager &MsgManager();

inline int gZeroNextMessageID = 1;  // types are numbered in the order of their first use: never save or send them

// A message of type M (a plain struct) with its header. Messages are copied into the queues byte by byte.
template <typename M>
struct ZeroMsg : public ZeroMsgBase {
    ZeroMsg(M Data, ZeroMsgInfo &Info) : ZeroMsgBase(GetMsgTypeInfo(), Info), _Data(Data) {}
    ZeroMsg(M Data, ZeroID Recipient, ZeroID Sender) : ZeroMsgBase(GetMsgTypeInfo(), Recipient, Sender), _Data(Data) {}
    // Numbered when it is first asked for: handlers register from static data too, in an order that is each compiler's own
    static ZeroMsgTypeInfo &GetMsgTypeInfo() {
        return fsw::Once([]() -> auto & {
            static ZeroMsgTypeInfo info(gZeroNextMessageID++, static_cast<int>(sizeof(ZeroMsg)));
            return info;
        });
    }
    static int GetTypeID() { return GetMsgTypeInfo().GetTypeID(); }

    M _Data;
};

// Connects C::HandleMsg(M &) with the messages sent to C's ID.
template <typename C, typename M>
class ZeroMsgHandler : public ZeroMsgHandlerBase {
public:
    ZeroMsgHandler() : _pObj(nullptr) {}
    ZeroMsgHandler(const ZeroMsgHandler &) = delete;
    ZeroMsgHandler &operator=(const ZeroMsgHandler &) = delete;
    ~ZeroMsgHandler() override { ZeroMsgManagerImp::Get().UnregisterHandler(this, ZeroMsg<M>::GetTypeID()); }
    void Init(C &obj) {
        _pObj = &obj;
        ZeroMsgManagerImp::Get().RegisterHandler(this, ZeroMsg<M>::GetTypeID());
    }
    ZeroMsgHandlerResult HandleMsg(ZeroMsgBase &Msg) override {
        if (Msg.GetTypeID() != ZeroMsg<M>::GetTypeID())
            return ERROR_MSGRES;
        M &data = static_cast<ZeroMsg<M> &>(Msg)._Data;
        if constexpr (requires { _pObj->HandleMsg(data, Msg._Info); })
            return _pObj->HandleMsg(data, Msg._Info);
        else
            return _pObj->HandleMsg(data);
    }
    void InitObjID() override {
        if (_pObj)
            _ObjID = _pObj->GetID();
    }

    C *_pObj;
};

// Queues a message; handlers run in ZeroMsgManager::Update.
template <typename M>
void SendMsg(const M &Msg, ZeroID Recipient, ZeroID Sender) {
    ZeroMsg<M> m(Msg, Recipient, Sender);
    ZeroMsgManagerImp::Get().Send(m);
}

// Runs the handlers now; they may change Msg.
template <typename M>
ZeroMsgHandlerResult DispatchMsg(M &Msg, ZeroID Recipient, ZeroID Sender) {
    ZeroMsg<M> m(Msg, Recipient, Sender);
    ZeroMsgHandlerResult result = ZeroMsgManagerImp::Get().DispatchMsg(&m);
    Msg = m._Data;
    return result;
}

}  // namespace fswth
