#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CNetPacket {
public:
    CNetPacket(const CNetPacket &) = default;
    CNetPacket(const CNetCommandSet *pFirst, const CNetCommandSet *pSecond);
    CNetPacket();
    unsigned short GetMaxSize();
    unsigned short GetSize();
    uint32_t GetCount();
    void GetCommandSet(uint32_t index, CNetCommandSet &set);
    CNetPacket &operator=(const CNetPacket &) = default;

    unsigned char _Payload[1304];
};

}  // namespace fswth
