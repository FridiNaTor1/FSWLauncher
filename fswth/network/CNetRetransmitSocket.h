#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/network/CNetHandshake.h"
#include "fswth/network/CNetSocket.h"
#include "fswth/network/CNetTimer.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CNetRetransmitSocket : public CNetSocket {
public:
    struct HandshakeAddrPair;
    struct Dupe;
    struct HandshakeAddrPair {
        HandshakeAddrPair(const CNetRetransmitSocket::HandshakeAddrPair &h) = default;
        HandshakeAddrPair();
        bool operator==(const CNetRetransmitSocket::HandshakeAddrPair &) const;
        HandshakeAddrPair &operator=(const HandshakeAddrPair &) = default;

        CNetHandshake _handshake;
        sockaddr_in _addr;
        uint64_t _expires;  // in ms, 0: never
    };
    struct Dupe {
        uint32_t seqNum;
        unsigned char type;
        uint32_t address;
    };
    typedef ZeroOnlineList<CNetRetransmitSocket::Dupe> tduplicateslist;
    typedef ZeroOnlineList<CNetRetransmitSocket::HandshakeAddrPair> thistorylist;

    CNetRetransmitSocket(const CNetRetransmitSocket &) = default;
    CNetRetransmitSocket();
    void Cleanup();
    void Clear();
    void Reset();
    bool Setup(CNetSocket::SOCKET_TYPE type, unsigned short port);
    void Update();
    bool RecvFrom(CNetHandshake &handshake, sockaddr_in &addr);
    bool SendToHost(const CNetHandshake &handshake);
    bool SendTo(const CNetHandshake &rHandshake, const CNetPlayer &rPlayer);
    bool SendTo(const CNetHandshake &handshake, sockaddr_in &address);
    bool DuplicateExistsOfType(unsigned char type);
    bool IsComplete(unsigned char type) const;
    uint32_t GetHistoryMaxSize() const;
    uint32_t GetHistorySize() const;
    bool Ack(uint32_t seqNum, sockaddr_in &addr);
    bool IsDuplicate(uint32_t seqNum, unsigned char type, const sockaddr_in &addr);
    void Forget(uint32_t seqNum, const sockaddr_in &addr);
    void Remember(const CNetHandshake &handshake, sockaddr_in &addr);
    void Expire(const in_addr &machine);  // not in the original: nobody there any more, or soon nobody
    void Linger();                        // not in the original: repeats what is open while a level loads
    CNetRetransmitSocket &operator=(const CNetRetransmitSocket &) = default;

    ZeroOnlineList<CNetRetransmitSocket::Dupe> _duplicates;
    ZeroOnlineList<CNetRetransmitSocket::HandshakeAddrPair> _history;
    CNetTimer _timer;
};

class CNetFileRetransmitSocket : public CNetSocket {
public:
    struct HandshakeAddrPair {
        HandshakeAddrPair(const CNetFileRetransmitSocket::HandshakeAddrPair &h) = default;
        HandshakeAddrPair();
        bool operator==(const CNetFileRetransmitSocket::HandshakeAddrPair &) const;
        HandshakeAddrPair &operator=(const HandshakeAddrPair &) = default;

        CNetHandshake _handshake;
        sockaddr_in _addr;
        uint32_t _timeStamp;
    };
    typedef ZeroOnlineList<uint32_t> tduplicateslist;
    typedef ZeroOnlineList<CNetFileRetransmitSocket::HandshakeAddrPair> thistorylist;

    CNetFileRetransmitSocket(const CNetFileRetransmitSocket &) = default;
    CNetFileRetransmitSocket();
    void Clear();
    void Reset();
    bool Setup(CNetSocket::SOCKET_TYPE type, unsigned short port);
    void Update();
    bool RecvFrom(CNetHandshake &handshake, sockaddr_in &addr);
    bool SendToHost(const CNetHandshake &handshake);
    bool SendTo(const CNetHandshake &rHandshake, const CNetPlayer &rPlayer);
    bool SendTo(const CNetHandshake &handshake, sockaddr_in &address);
    bool IsComplete(unsigned char type) const;
    uint32_t GetHistoryMaxSize() const;
    uint32_t GetHistorySize() const;
    bool Ack(uint32_t seqNum, sockaddr_in &addr);
    bool IsDuplicate(uint32_t seqNum);
    void Forget(uint32_t seqNum);
    void Remember(const CNetHandshake &handshake, sockaddr_in &addr);
    CNetFileRetransmitSocket &operator=(const CNetFileRetransmitSocket &) = default;

    ZeroOnlineList<uint32_t> _duplicates;
    ZeroOnlineList<CNetFileRetransmitSocket::HandshakeAddrPair> _history;
};

}  // namespace fswth
