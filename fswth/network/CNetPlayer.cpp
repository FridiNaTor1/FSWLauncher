#include "fswth/network/CNetPlayer.h"

#include "fswth/loadsave/CProfileManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CNetUserID::CNetUserID() : _UniqueID(0xffffffff), _xuid{} {
}

bool CNetUserID::operator==(const CNetUserID &rhs) const {
    return _UniqueID == rhs._UniqueID;
}

bool CNetUserID::AreUsersIdentical(const CNetUserID &rhs) const {
    return _xuid.qwUserID == rhs._xuid.qwUserID && !((_xuid.dwUserFlags ^ rhs._xuid.dwUserFlags) & 3);
}

void CNetUserID::SetXUID(const _XUID &xuid) {
    _xuid = xuid;
}

void CNetUserID::Save(CBitStream *pStream) {
    pStream->WriteI32(_UniqueID);
}

void CNetUserID::Load(CBitStream *pStream) {
    _UniqueID = pStream->ReadI32();
}

CNetPlayer::CNetPlayer() {
    Clear();
}

CNetPlayer::~CNetPlayer() {
    Clear();
}

void CNetPlayer::Clear() {
    _inAddr = {};
    _xnAddr = {};
    std::fill(std::begin(_szPlayerName), std::end(_szPlayerName), '\0');
    _Index = 0xffffffff;
    _Rank = 0xffffffff;
    _UserID._UniqueID = 0xffffffff;
    _bSynced = false;
    _bPlaying = false;
    _bHost = false;
    _bLocal = false;
    _bEmpty = true;
    _bReady = false;
    _bCaptureObject = false;
    _bSpectator = false;
    _bVoicePuckIn = true;
    _bVoiceThroughSpeakers = false;
    _bConnected = false;
    _bGore = false;
    std::fill(std::begin(_SlotID), std::end(_SlotID), 0xff);
    std::fill(std::begin(_SlorPriorities), std::end(_SlorPriorities), 0xff);
}

bool CNetPlayer::operator==(const CNetPlayer &rhs) const {
    return _UserID._UniqueID == rhs._UserID._UniqueID && !std::memcmp(&_inAddr, &rhs._inAddr, sizeof _inAddr);
}

// None: the account's name, or the profile's without one
void CNetPlayer::SetPlayerName(const char *pszName) {
    if (!pszName) {
        if (CNetService::Get().IsLoggedIn()) {
            pszName = CLiveManager::Get()._logon._loggedInUser.szGamertag;
        } else {
            str::Copy(_szPlayerName, CProfileManager::Get().GetCurrentProfileName().GetString(), kNameSize);
            return;
        }
    }
    if (pszName != _szPlayerName)
        str::Copy(_szPlayerName, pszName, kNameSize);
}

bool CNetPlayer::IsVoiceBanned() const {
    return _UserID._xuid.dwUserFlags >> 16 & 1;
}

bool CNetPlayer::IsConnected() const {
    return _bLocal || !wire::IsLost(_inAddr.S_un.S_addr);
}

void CNetPlayer::SetSlotID(const uint32_t index, const unsigned char id) {
    _SlotID[index] = id;
}

unsigned char CNetPlayer::GetSlotID(const uint32_t index) const {
    return _SlotID[index];
}

void CNetPlayer::SetSlotPriority(const uint32_t index, const unsigned char priority) {
    _SlorPriorities[index] = priority;
}

unsigned char CNetPlayer::GetSlotPriority(const uint32_t index) const {
    return _SlorPriorities[index];
}

void CNetPlayer::SetMute(const bool bMute) {
    CNetManager &manager = CNetManager::Get();
    if (manager._bLAN)
        manager._voice._xhv.SetMute(CXHVVoiceManager::XuidFromAddressAndPort(wire::FirstAt(_inAddr.S_un.S_addr), 0), 0, bMute);
    else
        CLiveManager::Get().GetMuteList().SetMuted(_UserID._xuid, bMute);
}

bool CNetPlayer::IsMuted() const {
    const CNetManager &manager = CNetManager::Get();
    if (manager._bLAN)
        return manager._voice._xhv.IsMuted(
                CXHVVoiceManager::XuidFromAddressAndPort(wire::FirstAt(_inAddr.S_un.S_addr), 0), 0);
    return CLiveManager::Get().GetMuteList().IsMuted(_UserID._xuid);
}

bool CNetPlayer::IsVoicePuckIn() const {
    return _bVoicePuckIn;  // inlined
}

bool CNetPlayer::IsVoiceThroughSpeakers() const {
    return _bVoiceThroughSpeakers;  // inlined
}

bool CNetPlayer::IsEmpty() const {
    return _bEmpty;  // inlined
}

void CNetPlayer::SetSynced(const bool value) {
    _bSynced = value;  // inlined
}

bool CNetPlayer::IsSynced() const {
    return _bSynced;  // inlined
}

bool CNetPlayer::IsSpectator() const {
    return _bSpectator;  // inlined
}

const in_addr &CNetPlayer::GetInAddr() const {
    return _inAddr;  // inlined
}

void CNetPlayer::SetInAddr(const in_addr &value) {
    _inAddr = value;  // inlined
}

void CNetPlayer::SetInAddr(const sockaddr_in &value) {
    _inAddr = value.sin_addr;  // inlined
}

const CNetUserID &CNetPlayer::GetUserID() const {
    return _UserID;  // inlined
}

int CNetPlayer::SetUserID(const CNetUserID &value) {
    _UserID = value;  // inlined
    return 0;
}

const XNADDR &CNetPlayer::GetXnAddr() const {
    return _xnAddr;  // inlined
}

void CNetPlayer::SetXnAddr(const XNADDR &value) {
    _xnAddr = value;  // inlined
}

const char *CNetPlayer::GetPlayerName() const {
    return _szPlayerName;
}

void CNetPlayer::SetPlaying(bool value) {
    _bPlaying = value;  // inlined
}

bool CNetPlayer::IsPlaying() const {
    return _bPlaying;  // inlined
}

void CNetPlayer::SetHost(bool value) {
    _bHost = value;  // inlined
}

bool CNetPlayer::IsHost() const {
    return _bHost;  // inlined
}

void CNetPlayer::SetLocal(bool value) {
    _bLocal = value;  // inlined
}

bool CNetPlayer::IsLocal() const {
    return _bLocal;  // inlined
}

void CNetPlayer::SetReady(bool value) {
    _bReady = value;  // inlined
}

bool CNetPlayer::IsReady() const {
    return _bReady;  // inlined
}

void CNetPlayer::SetIndex(const uint32_t value) {
    _Index = value;  // inlined
}

uint32_t CNetPlayer::GetIndex() const {
    return _Index;  // inlined
}

void CNetPlayer::SetCaptureObject(bool value) {
    _bCaptureObject = value;  // inlined
}

bool CNetPlayer::IsCaptureObject() const {
    return _bCaptureObject;  // inlined
}

void CNetPlayer::SetSpectatorFlag(bool value) {
    _bEmpty = false;  // inlined
    _bSpectator = value;
}

bool CNetPlayer::IsSpectatorFlag() const {
    return _bSpectator;  // inlined
}

void CNetPlayer::SetRank(const uint32_t value) {
    _Rank = value;  // inlined
}

uint32_t CNetPlayer::GetRank() const {
    return _Rank;  // inlined
}

void CNetPlayer::SetConnectedToAllPeers(const bool value) {
    _bConnected = value;  // inlined
}

bool CNetPlayer::IsConnectedToAllPeers() const {
    return _bConnected;  // inlined
}

void CNetPlayer::SetGore(const bool value) {
    _bGore = value;  // inlined
}

bool CNetPlayer::IsGore() const {
    return _bGore;  // inlined
}

uint32_t CNetPlayer::GetUniqueID() const {
    return _UserID._UniqueID;  // inlined
}

void CNetPlayer::SetVoicePuckIn(const bool value) {
    _bVoicePuckIn = value;  // inlined
}

void CNetPlayer::SetVoiceThroughSpeakers(const bool value) {
    _bVoiceThroughSpeakers = value;  // inlined
}

void CNetPlayer::SetUniqueID(const uint32_t value) {
    _UserID._UniqueID = value;  // inlined
}

const _XUID &CNetPlayer::GetXUID() const {
    return _UserID._xuid;  // inlined
}

void CNetPlayer::SetXUID(const _XUID &xuid) {
    _UserID._xuid = xuid;  // inlined
}

CNetUserID::~CNetUserID() = default;

uint32_t CNetUserID::GetUniqueID() const {
    return _UniqueID;  // inlined
}

void CNetUserID::SetUniqueID(const uint32_t value) {
    _UniqueID = value;  // inlined
}

const _XUID &CNetUserID::GetXUID() const {
    return _xuid;  // inlined
}

}  // namespace fswth
