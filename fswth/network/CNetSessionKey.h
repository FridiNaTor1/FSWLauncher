#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CNetSessionKey {
public:
    CNetSessionKey();
    ~CNetSessionKey();
    void Clear();
    bool Create();
    bool LookupLocalAddress();
    bool RegisterWithHost();
    bool GetHostAddress(in_addr &hostAddr) const;
    bool IsRegistered() const;
    void ClearRegistered();
    const XNKID &GetXNKID() const;
    const XNKEY &GetXNKEY() const;
    const XNADDR &GetXNADDR() const;

    bool _bRegistered;
    XNKID _xnHostKeyID;
    XNKEY _xnHostKeyExchange;
    XNADDR _xnHostAddr;
};

}  // namespace fswth
