#pragma once
#include <string>

#include "fswth/fwd.h"

namespace fswth {

struct WSAData {
    unsigned short wVersion;
    unsigned short wHighVersion;
    char szDescription[257];
    char szSystemStatus[129];
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char *lpVendorInfo;
};

class CNetSocket {
public:
    enum SOCKET_TYPE : int {
        SOCKET_TYPE_INVALID, SOCKET_TYPE_TCP, SOCKET_TYPE_UDP_DIRECT, SOCKET_TYPE_UDP_BROADCAST, SOCKET_TYPE_VDP,
    };

    static bool IsLinkStatusOK();
    static bool InitNetworkStack();
    static bool DestroyNetworkStack();
    CNetSocket(const CNetSocket &) = default;
    CNetSocket();
    ~CNetSocket();
    void Reset();
    bool Setup(CNetSocket::SOCKET_TYPE type, unsigned short port);
    bool Broadcast(const CNetHandshake &handshake);
    bool RecvBroadcast(CNetHandshake &handshake, sockaddr_in &addr);
    bool RecvFrom(CNetHandshake &handshake, sockaddr_in &addr);
    bool SendTo(const CNetHandshake &rHandshake, CNetPlayer &rPlayer);
    bool SendTo(const CNetHandshake &handshake, sockaddr_in &address);
    bool SendToPeers(const CNetCommandSet *pCurrent, const CNetCommandSet *pPrevious);
    bool RecvFromPeers(CNetCommandSet &current, CNetCommandSet &previous);
    bool SendVoiceToAllPlayers(const CNetVoicePacket &voicePacket, const CNetPlayer &from);
    bool RecvVoice(CNetVoicePacket &voicePacket);
    static std::string MakeDatagram(const CNetCommandSet *pCurrent, const CNetCommandSet *pPrevious);
    bool AuthPacket(uint32_t uniqueID, uint32_t from);
    void Close();
    void HandleError();
    CNetSocket &operator=(const CNetSocket &) = default;

    unsigned int _socket;
    unsigned short _port;
    CNetSocket::SOCKET_TYPE _type;
};

extern bool sIsNetworkStackInitialized;

}  // namespace fswth
