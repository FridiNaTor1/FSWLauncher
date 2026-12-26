#include "fswth/network/CNetSessionKey.h"

#include "fswth/network/wire.h"

// The console's keys for its encrypted packets and the translation of its secure addresses. Here the way to the other
// machines is the wire's; what stays of it is whether a session is set up.
namespace fswth {

CNetSessionKey::CNetSessionKey() {
    Clear();
}

CNetSessionKey::~CNetSessionKey() {
    Clear();
}

void CNetSessionKey::Clear() {
    _bRegistered = false;
    _xnHostKeyID = {};
    _xnHostKeyExchange = {};
    _xnHostAddr = {};
}

bool CNetSessionKey::Create() {
    _bRegistered = wire::Open();
    return _bRegistered;
}

bool CNetSessionKey::LookupLocalAddress() {
    return wire::IsOpen();
}

bool CNetSessionKey::RegisterWithHost() {
    _bRegistered = wire::IsOpen();
    return _bRegistered;
}

bool CNetSessionKey::GetHostAddress(in_addr &hostAddr) const {
    hostAddr.S_un.S_addr = wire::Self();
    return wire::IsOpen();
}

bool CNetSessionKey::IsRegistered() const {
    return _bRegistered;  // inlined
}

void CNetSessionKey::ClearRegistered() {
    _bRegistered = false;  // inlined
}

const XNKID &CNetSessionKey::GetXNKID() const {
    return _xnHostKeyID;  // inlined
}

const XNKEY &CNetSessionKey::GetXNKEY() const {
    return _xnHostKeyExchange;  // inlined
}

const XNADDR &CNetSessionKey::GetXNADDR() const {
    return _xnHostAddr;  // inlined
}

}  // namespace fswth
