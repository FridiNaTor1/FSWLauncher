#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CNetVoicePacket {
public:
    CNetVoicePacket(const CXVoicePacketHelper &v);
    CNetVoicePacket();
    ~CNetVoicePacket();
    unsigned short GetSize() const;
    unsigned short GetMaxSize() const;
    void Process(CXHVVoiceManager &xhv);

    char _pPayload[1304];
    unsigned short _sizeBytes;
    sockaddr_in _from;
};

}  // namespace fswth
