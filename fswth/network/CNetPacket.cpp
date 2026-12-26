#include "fswth/network/CNetPacket.h"

#include "fswth/network/CNetCommandSet.h"

// One or two command sets, each as CNetCommandSet::MakePacket writes it, one after the other; a set of size 0 ends them.
namespace fswth {

CNetPacket::CNetPacket() {
    std::memset(_Payload, 0, sizeof _Payload);
}

CNetPacket::CNetPacket(const CNetCommandSet *pFirst, const CNetCommandSet *pSecond) : CNetPacket() {
    if (!pFirst)
        return;
    const uint32_t size = pFirst->MakePacket(_Payload, sizeof _Payload);
    if (pSecond && size)
        pSecond->MakePacket(_Payload + size, static_cast<uint32_t>(sizeof _Payload) - size);
}

static uint32_t SetSize(const unsigned char *pSet, uint32_t space) {
    const uint32_t size = space < CNetCommandSet::PACKET_HEADER_SIZE ? 0 : pSet[0] | pSet[1] << 8;
    return size && size + CNetCommandSet::PACKET_HEADER_SIZE <= space ? size + CNetCommandSet::PACKET_HEADER_SIZE : 0;
}

unsigned short CNetPacket::GetSize() {
    const uint32_t first = SetSize(_Payload, sizeof _Payload);
    return static_cast<unsigned short>(first ? first + SetSize(_Payload + first, sizeof _Payload - first) : 0);
}

uint32_t CNetPacket::GetCount() {
    const uint32_t first = SetSize(_Payload, sizeof _Payload);
    return first ? 1 + (SetSize(_Payload + first, sizeof _Payload - first) != 0) : 0;
}

// An empty set when there is none
void CNetPacket::GetCommandSet(uint32_t index, CNetCommandSet &set) {
    uint32_t at = 0;
    uint32_t size = SetSize(_Payload, sizeof _Payload);
    if (index && size) {
        at = size;
        size = index == 1 ? SetSize(_Payload + at, sizeof _Payload - at) : 0;
    }
    set.Clear();
    if (size)
        set.RestoreFromPacket(_Payload + at, size);
}

unsigned short CNetPacket::GetMaxSize() {
    return sizeof _Payload;  // inlined
}

}  // namespace fswth
