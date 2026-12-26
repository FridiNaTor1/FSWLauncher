#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CNetTimeStamp {
public:
    static CNetTimeStamp GetTickCount();
    static bool IsNetworkTurn(uint32_t time);
    CNetTimeStamp(uint32_t gameTime);
    CNetTimeStamp();
    uint32_t GetTime() const;
    void AddLag(uint32_t msec);
    bool operator==(const CNetTimeStamp &time) const;
    bool operator!=(const CNetTimeStamp &time) const;
    bool operator<(const CNetTimeStamp &time) const;
    bool operator>(const CNetTimeStamp &time) const;
    bool operator>=(const CNetTimeStamp &time) const;
    bool operator<=(const CNetTimeStamp &time) const;
    uint32_t operator-(const CNetTimeStamp &time) const;
    bool IsConsecutive(const CNetTimeStamp &time) const;

    uint32_t _netTime;
    static const uint32_t NETTIMESTAMP_DEFAULT;
};

class CNetTimeStampOffset {
public:
    CNetTimeStampOffset(const CNetTimeStamp &time = {}, const CNetTimeStamp &relative = {});
    CNetTimeStampOffset(CNetTimeStamp &time);
    CNetTimeStampOffset(short s);
    CNetTimeStamp GetTime(const CNetTimeStamp &relative) const;
    bool operator!=(short) const;
    bool operator==(short s) const;

    short _offset;
    static const short MIN_SIGNED_SHORT;
};

}  // namespace fswth
