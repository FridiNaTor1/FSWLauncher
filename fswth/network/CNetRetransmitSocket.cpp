#include "fswth/network/CNetRetransmitSocket.h"

#include <algorithm>
#include <vector>

#include "fswth/network/CNetManager.h"
#include "fswth/network/net_encoding.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/unported.h"

namespace fswth {

CNetRetransmitSocket::CNetRetransmitSocket() : _timer(150) {
}

void CNetRetransmitSocket::Cleanup() {
    _duplicates.RemoveAll();
    _history.RemoveAll();
    _timer.Restart();
}

void CNetRetransmitSocket::Clear() {
    Cleanup();
}

void CNetRetransmitSocket::Reset() {
    Close();
    Cleanup();
}

bool CNetRetransmitSocket::Setup(CNetSocket::SOCKET_TYPE type, unsigned short port) {
    return CNetSocket::Setup(type, port);
}

// Every 150 ms the first open handshake of every address once more. The original took only the very first one, so one
// console that was away held up what the others were waiting for.
void CNetRetransmitSocket::Update() {
    if (!_timer.IsFinished())
        return;
    _timer.Restart();
    const uint64_t now = frame::TimeMs();
    std::vector<uint32_t> done;
    for (auto *pNode = _history.first; pNode;) {
        HandshakeAddrPair &pair = pNode->info;
        auto *const pNext = pNode->next;
        const uint32_t address = pair._addr.sin_addr.S_un.S_addr;
        if (pair._expires && now >= pair._expires) {
            _history.Remove(pNode);
        } else if (std::find(done.begin(), done.end(), address) == done.end()) {
            done.push_back(address);
            CNetSocket::SendTo(pair._handshake, pair._addr);
        }
        pNode = pNext;
    }
}

bool CNetRetransmitSocket::RecvFrom(CNetHandshake &handshake, sockaddr_in &addr) {
    while (CNetSocket::RecvFrom(handshake, addr)) {
        if (handshake._type == 1) {
            Forget(handshake._seqNum, addr);
            continue;
        }
        Ack(handshake._seqNum, addr);
        if (!IsDuplicate(handshake._seqNum, handshake._type, addr))
            return true;
    }
    return false;
}

bool CNetRetransmitSocket::SendToHost(const CNetHandshake &handshake) {
    const CNetPlayer *pHost = CNetManager::Get()._game.GetHostPlayer();
    return pHost && SendTo(handshake, *pHost);
}

bool CNetRetransmitSocket::SendTo(const CNetHandshake &handshake, sockaddr_in &address) {
    if (_history.count >= static_cast<int>(GetHistoryMaxSize()))
        return false;
    Remember(handshake, address);
    CNetSocket::SendTo(handshake, address);
    return true;
}

bool CNetRetransmitSocket::SendTo(const CNetHandshake &rHandshake, const CNetPlayer &rPlayer) {
    sockaddr_in address{};
    address.sin_family = 2;
    address.sin_port = _port;
    address.sin_addr = rPlayer._inAddr;
    return SendTo(rHandshake, address);
}

bool CNetRetransmitSocket::IsComplete(unsigned char type) const {
    for (auto *pNode = _history.first; pNode; pNode = pNode->next)
        if (pNode->info._handshake._type == type)
            return false;
    return true;
}

uint32_t CNetRetransmitSocket::GetHistoryMaxSize() const {
    return 100;
}

uint32_t CNetRetransmitSocket::GetHistorySize() const {
    return _history.count;
}

bool CNetRetransmitSocket::Ack(uint32_t seqNum, sockaddr_in &addr) {
    CNetHandshake ack(1);
    ack._seqNum = seqNum;
    return CNetSocket::SendTo(ack, addr);
}

bool CNetRetransmitSocket::IsDuplicate(uint32_t seqNum, unsigned char type, const sockaddr_in &addr) {
    for (auto *pNode = _duplicates.first; pNode; pNode = pNode->next)
        if (pNode->info.seqNum == seqNum && pNode->info.address == addr.sin_addr.S_un.S_addr)
            return true;
    // The original kept 100: with eight players and a bad line too few.
    if (_duplicates.count >= 1000)
        _duplicates.RemoveFirst();
    _duplicates.Append({seqNum, type, addr.sin_addr.S_un.S_addr});
    return false;
}

bool CNetRetransmitSocket::DuplicateExistsOfType(unsigned char type) {
    for (auto *pNode = _duplicates.first; pNode; pNode = pNode->next)
        if (pNode->info.type == type)
            return true;
    return false;
}

// One handshake goes to several machines under one number; the original took anybody's receipt for it.
void CNetRetransmitSocket::Forget(uint32_t seqNum, const sockaddr_in &addr) {
    for (auto *pNode = _history.first; pNode; pNode = pNode->next)
        if (pNode->info._handshake._seqNum == seqNum
                && wire::MachineOf(pNode->info._addr.sin_addr.S_un.S_addr) == wire::MachineOf(addr.sin_addr.S_un.S_addr)) {
            _history.Remove(pNode);
            return;
        }
}

void CNetRetransmitSocket::Remember(const CNetHandshake &handshake, sockaddr_in &addr) {
    HandshakeAddrPair pair;
    pair._handshake = handshake;
    pair._addr = addr;
    _history.Append(pair);
}

CNetFileRetransmitSocket::CNetFileRetransmitSocket() {
    UNPORTED("CNetFileRetransmitSocket::CNetFileRetransmitSocket");  // no caller in the original
}

void CNetFileRetransmitSocket::Clear() {
    UNPORTED("CNetFileRetransmitSocket::Clear");  // no caller in the original
}

void CNetFileRetransmitSocket::Reset() {
    UNPORTED("CNetFileRetransmitSocket::Reset");  // no caller in the original
}

bool CNetFileRetransmitSocket::Setup(CNetSocket::SOCKET_TYPE type, unsigned short port) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::Setup", bool);  // no caller in the original
}

void CNetFileRetransmitSocket::Update() {
    UNPORTED("CNetFileRetransmitSocket::Update");  // the exchange of files between machines: nothing starts one
}

bool CNetFileRetransmitSocket::RecvFrom(CNetHandshake &handshake, sockaddr_in &addr) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::RecvFrom", bool);  // no caller in the original
}

bool CNetFileRetransmitSocket::SendToHost(const CNetHandshake &handshake) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::SendToHost", bool);  // no caller in the original
}

bool CNetFileRetransmitSocket::SendTo(const CNetHandshake &handshake, sockaddr_in &address) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::SendTo", bool);  // the exchange of files between machines: nothing starts one
}

bool CNetFileRetransmitSocket::SendTo(const CNetHandshake &rHandshake, const CNetPlayer &rPlayer) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::SendTo", bool);  // the exchange of files between machines: nothing starts one
}

bool CNetFileRetransmitSocket::IsComplete(unsigned char type) const {
    UNPORTED_RETURN("CNetFileRetransmitSocket::IsComplete", bool);  // no caller in the original
}

uint32_t CNetFileRetransmitSocket::GetHistoryMaxSize() const {
    return 8;
}

uint32_t CNetFileRetransmitSocket::GetHistorySize() const {
    return _history.count;
}

bool CNetFileRetransmitSocket::Ack(uint32_t seqNum, sockaddr_in &addr) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::Ack", bool);  // the exchange of files between machines: nothing starts one
}

bool CNetFileRetransmitSocket::IsDuplicate(uint32_t seqNum) {
    UNPORTED_RETURN("CNetFileRetransmitSocket::IsDuplicate", bool);  // the exchange of files between machines: nothing starts one
}

void CNetFileRetransmitSocket::Forget(uint32_t seqNum) {
    UNPORTED("CNetFileRetransmitSocket::Forget");  // the exchange of files between machines: nothing starts one
}

void CNetFileRetransmitSocket::Remember(const CNetHandshake &handshake, sockaddr_in &addr) {
    UNPORTED("CNetFileRetransmitSocket::Remember");  // the exchange of files between machines: nothing starts one
}

CNetFileRetransmitSocket::HandshakeAddrPair::HandshakeAddrPair() : _handshake(0), _addr{}, _timeStamp(0) {
}

bool CNetFileRetransmitSocket::HandshakeAddrPair::operator==(const CNetFileRetransmitSocket::HandshakeAddrPair &o) const {
    return _handshake._seqNum == o._handshake._seqNum && !std::memcmp(&_addr, &o._addr, sizeof _addr);
}

CNetRetransmitSocket::HandshakeAddrPair::HandshakeAddrPair() : _handshake(0), _addr{}, _expires(0) {
}

bool CNetRetransmitSocket::HandshakeAddrPair::operator==(const CNetRetransmitSocket::HandshakeAddrPair &o) const {
    return _handshake._seqNum == o._handshake._seqNum && !std::memcmp(&_addr, &o._addr, sizeof _addr);
}

void CNetRetransmitSocket::Expire(const in_addr &machine) {
    for (auto *pNode = _history.first; pNode; pNode = pNode->next)
        if (pNode->info._addr.sin_addr.S_un.S_addr == machine.S_un.S_addr && !pNode->info._expires)
            pNode->info._expires = frame::TimeMs() + 5000;
}

void CNetRetransmitSocket::Linger() {
    for (auto *pNode = _history.first; pNode; pNode = pNode->next)
        wire::Linger(wire::Channel::Handshake, wire::Self(), pNode->info._addr.sin_addr.S_un.S_addr,
                net_encoding::Encode(pNode->info._handshake));
}

}  // namespace fswth
