#include "fswth/network/CNetSocket.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "fswth/network/CNetCommandSet.h"
#include "fswth/network/CNetHandshake.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPacket.h"
#include "fswth/network/CNetVoicePacket.h"
#include "fswth/network/net_encoding.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CShellHandler.h"

// The original opened one UDP socket per use here: 1000 for the commands, 1001 for the handshakes, 1002 for the search
// on the local network. Here these are channels of one way (wire.h); what a socket does stays the same.
namespace fswth {

bool sIsNetworkStackInitialized;

static constexpr unsigned int kNoSocket = 0xffffffff;

static sockaddr_in MakeAddress(wire::Address address, unsigned short port) {
    sockaddr_in in{};
    in.sin_family = 2;
    in.sin_port = port;
    in.sin_addr.S_un.S_addr = address;
    return in;
}

// STAND-IN: XNetGetEthernetLinkStatus, the console's cable. A computer is not asked: without a network the sockets fail.
bool CNetSocket::IsLinkStatusOK() {
    return true;
}

// XNetStartup, WSAStartup and the link's state: the systems need none of that before the first socket (wire::Open).
bool CNetSocket::InitNetworkStack() {
    sIsNetworkStackInitialized = true;
    return true;
}

bool CNetSocket::DestroyNetworkStack() {
    if (sIsNetworkStackInitialized)
        wire::Close();
    sIsNetworkStackInitialized = false;
    return true;
}

CNetSocket::CNetSocket() : _socket(kNoSocket), _port(0), _type(SOCKET_TYPE_INVALID) {}

CNetSocket::~CNetSocket() {
    Close();
}

void CNetSocket::Reset() {
    Close();
}

bool CNetSocket::Setup(CNetSocket::SOCKET_TYPE type, unsigned short port) {
    if (type != SOCKET_TYPE_UDP_DIRECT && type != SOCKET_TYPE_UDP_BROADCAST && type != SOCKET_TYPE_VDP)
        return false;
    _type = type;
    _port = port;
    _socket = port;
    return true;
}

// As host the answer to the one who asked last, else a search; both to everybody on the local network in the original
bool CNetSocket::Broadcast(const CNetHandshake &handshake) {
    return _socket != kNoSocket && wire::Search(net_encoding::Encode(handshake));
}

bool CNetSocket::RecvBroadcast(CNetHandshake &handshake, sockaddr_in &addr) {
    if (_socket == kNoSocket || !wire::IsOpen())
        return false;
    std::string bytes;
    wire::Address from;
    while (CNetManager::Get()._isHost ? wire::ReceiveQuestion(bytes, from) : wire::ReceiveAnswer(bytes, from)) {
        if (!net_encoding::Decode(bytes, handshake))
            continue;
        addr = MakeAddress(from, _port);
        return true;
    }
    return false;
}

bool CNetSocket::RecvFrom(CNetHandshake &handshake, sockaddr_in &addr) {
    if (_socket == kNoSocket || !wire::IsOpen())
        return false;
    std::string bytes;
    wire::Address from;
    while (wire::Receive(wire::Channel::Handshake, bytes, from)) {
        if (!net_encoding::Decode(bytes, handshake))
            continue;
        addr = MakeAddress(from, _port);
        return true;
    }
    return false;
}

bool CNetSocket::SendTo(const CNetHandshake &handshake, sockaddr_in &address) {
    return _socket != kNoSocket && wire::Send(wire::Channel::Handshake, wire::Self(), address.sin_addr.S_un.S_addr,
            net_encoding::Encode(handshake));
}

bool CNetSocket::SendTo(const CNetHandshake &rHandshake, CNetPlayer &rPlayer) {
    sockaddr_in address = MakeAddress(rPlayer._inAddr.S_un.S_addr, _port);
    return SendTo(rHandshake, address);
}

static void PutWord(std::string &out, uint32_t value) {
    for (int i = 0; i < 4; i++)
        out += static_cast<char>(value >> (8 * i));
}

static uint32_t TakeWord(const std::string &in, size_t at) {
    uint32_t value = 0;
    for (int i = 0; i < 4; i++)
        value |= static_cast<uint32_t>(static_cast<uint8_t>(in[at + i])) << (8 * i);
    return value;
}

// Before the two sets: the mission they are for (CNetManager::_epoch) and whose commands they are. The original knew
// the player by the address alone, and commands of an ended mission could reach the next one.
std::string CNetSocket::MakeDatagram(const CNetCommandSet *pCurrent, const CNetCommandSet *pPrevious) {
    std::string datagram;
    PutWord(datagram, CNetManager::Get()._epoch);
    PutWord(datagram, pCurrent->_UniqueID);
    CNetPacket packet(pCurrent, pPrevious);
    datagram.append(reinterpret_cast<const char *>(packet._Payload), packet.GetSize());
    return datagram;
}

bool CNetSocket::SendToPeers(const CNetCommandSet *pCurrent, const CNetCommandSet *pPrevious) {
    return _socket != kNoSocket && pCurrent && wire::Send(wire::Channel::Commands, wire::Self(), wire::kEveryone,
            MakeDatagram(pCurrent, pPrevious));
}

bool CNetSocket::RecvFromPeers(CNetCommandSet &current, CNetCommandSet &previous) {
    if (_socket == kNoSocket || !wire::IsOpen())
        return false;
    const CNetManager &manager = CNetManager::Get();
    std::string datagram;
    wire::Address from;
    while (wire::Receive(wire::Channel::Commands, datagram, from)) {
        CNetPacket packet;
        if (datagram.size() <= 8 || datagram.size() - 8 > sizeof packet._Payload || TakeWord(datagram, 0) != manager._epoch)
            continue;
        const uint32_t uniqueID = TakeWord(datagram, 4);
        if (!AuthPacket(uniqueID, from))
            continue;
        std::memcpy(packet._Payload, datagram.data() + 8, datagram.size() - 8);
        packet.GetCommandSet(0, current);
        packet.GetCommandSet(1, previous);
        current._UniqueID = previous._UniqueID = uniqueID;
        if (!current.IsEmpty())
            return true;
    }
    return false;
}

// In a mission the sides don't hear each other. Spectators hear both; who plays doesn't hear them.
static bool IsVoiceHeard(const CNetPlayer &speaker, const CNetPlayer &listener) {
    if (g_pShellHandler._bShellRunning)
        return true;
    if (!speaker.IsSpectator() && listener.IsSpectator())
        return true;
    CPlayerManager &players = CPlayerManager::Get();
    const CPlayer *const pListener = players.GetPlayer(&listener);
    const CPlayer *const pSpeaker = players.GetPlayer(&speaker);
    return !pListener || (pSpeaker && pListener->_cFactionName == pSpeaker->_cFactionName);
}

bool CNetSocket::SendVoiceToAllPlayers(const CNetVoicePacket &voicePacket, const CNetPlayer &from) {
    if (_socket == kNoSocket || _type != SOCKET_TYPE_VDP)
        return false;
    CNetGame &game = CNetManager::Get()._game;
    std::vector<wire::Address> sent;  // several players at one machine: once
    for (uint32_t i = 0; i < game.GetNumPlayers(); i++) {
        const CNetPlayer *const pPlayer = game.GetPlayerByIndex(i);
        if (!pPlayer || pPlayer->_bLocal || pPlayer->IsMuted() || !IsVoiceHeard(from, *pPlayer))
            continue;
        const wire::Address machine = wire::FirstAt(pPlayer->_inAddr.S_un.S_addr);
        if (std::find(sent.begin(), sent.end(), machine) != sent.end())
            continue;
        sent.push_back(machine);
        wire::Send(wire::Channel::Voice, wire::Self(), machine, {voicePacket._pPayload, voicePacket.GetSize()});
    }
    return true;
}

// The listener checks once more: the speaker may know less of who is on which side by now.
bool CNetSocket::RecvVoice(CNetVoicePacket &voicePacket) {
    if (_socket == kNoSocket || _type != SOCKET_TYPE_VDP || !wire::IsOpen())
        return false;
    CNetGame &game = CNetManager::Get()._game;
    std::string bytes;
    wire::Address from;
    while (wire::Receive(wire::Channel::Voice, bytes, from)) {
        if (bytes.empty() || bytes.size() > voicePacket.GetMaxSize())
            continue;
        const CNetPlayer *pSpeaker = nullptr;
        for (uint32_t i = 0; i < game.GetNumPlayers() && !pSpeaker; i++)
            if (const CNetPlayer *pPlayer = game.GetPlayerByIndex(i);
                    pPlayer && !pPlayer->_bLocal && wire::FirstAt(pPlayer->_inAddr.S_un.S_addr) == wire::FirstAt(from))
                pSpeaker = pPlayer;
        if (!pSpeaker || pSpeaker->IsMuted())
            continue;
        bool bHeard = false;
        for (int i = 0; i < local_players::Count(); i++)
            if (const CNetPlayer *pLocal = game.GetLocalPlayer(i))
                bHeard |= pLocal->IsSpectator() || IsVoiceHeard(*pSpeaker, *pLocal);
        if (!bHeard)
            continue;
        std::memcpy(voicePacket._pPayload, bytes.data(), bytes.size());
        voicePacket._sizeBytes = static_cast<unsigned short>(bytes.size());
        voicePacket._from = MakeAddress(wire::FirstAt(from), _port);
        return true;
    }
    return false;
}

// Commands count only from the machine of the player they are for; the host repeats those of one who left.
bool CNetSocket::AuthPacket(uint32_t uniqueID, uint32_t from) {
    CNetGame &game = CNetManager::Get()._game;
    const CNetPlayer *const pPlayer = game.GetPlayerByUniqueID(uniqueID);
    const CNetPlayer *const pHost = game.GetHostPlayer();
    return pPlayer && !pPlayer->_bLocal && (wire::MachineOf(pPlayer->_inAddr.S_un.S_addr) == wire::MachineOf(from)
            || (pHost && wire::MachineOf(pHost->_inAddr.S_un.S_addr) == wire::MachineOf(from)));
}

void CNetSocket::Close() {
    if (_socket != kNoSocket && _type == SOCKET_TYPE_UDP_DIRECT)
        wire::Close();
    _socket = kNoSocket;
}

void CNetSocket::HandleError() {}

}  // namespace fswth
