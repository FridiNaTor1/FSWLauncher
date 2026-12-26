#include "fswth/network/CNetVoicePacket.h"

#include <algorithm>
#include <cstring>

#include "fswth/network/CXHVVoiceManager.h"

// On the console two bytes for the encrypted part's length, the number of 10-byte pieces and these; here the codec's packet
namespace fswth {

CNetVoicePacket::CNetVoicePacket() : _pPayload(), _sizeBytes(0), _from() {}

CNetVoicePacket::CNetVoicePacket(const CXVoicePacketHelper &v) : CNetVoicePacket() {
    _sizeBytes = v.GetSize();
    std::memcpy(_pPayload, v._voicePackets[0]._data, _sizeBytes);
}

CNetVoicePacket::~CNetVoicePacket() = default;

void CNetVoicePacket::Process(CXHVVoiceManager &xhv) {
    xhv.SubmitIncomingVoicePacket(CXHVVoiceManager::XuidFromAddressAndPort(_from.sin_addr.S_un.S_addr, 0), _pPayload,
            _sizeBytes);
}

unsigned short CNetVoicePacket::GetSize() const {
    return _sizeBytes;  // inlined
}

unsigned short CNetVoicePacket::GetMaxSize() const {
    return sizeof _pPayload;  // inlined
}

}  // namespace fswth
