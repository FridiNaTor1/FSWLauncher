#include "fswth/network/CLiveFriends.h"

#include <algorithm>

#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"

// The friends of the account: WarriorSpy keeps the list (fsw/network/friends.h), whose flags are Xbox Live's.
namespace fswth {

using fsw::friends::Flag;

static bool Has(const CLiveFriends &friends, uint32_t index, uint32_t flag) {
    return friends[index].dwFriendState & flag;
}

// What Xbox Live was asked for; the server answers with the new list.
static bool Command(const std::string &line) {
    if (!CLiveManager::Get().IsLoggedIn() || line.empty())
        return false;
    live_service::FriendCommand(line);
    return true;
}

static bool CommandFor(const char *op, const _XONLINE_FRIEND &Friend) {
    return Command(fsw::friends::IdCommand(op, static_cast<int>(Friend.xuid.qwUserID)));
}

const _XONLINE_FRIEND &CLiveFriends::operator[](const uint32_t index) const {
    return _friendsArray[std::min(index, 99u)];
}

CNetUserID CLiveFriends::GetFriendUserID(const uint32_t index) const {
    CNetUserID id;
    id._UniqueID = 0xffffffff;
    id._xuid = (*this)[index].xuid;
    return id;
}

uint32_t CLiveFriends::GetFriendIndex(const _XUID &xuid) const {
    for (uint32_t i = 0; i < _count; i++)
        if (_friendsArray[i].xuid.qwUserID == xuid.qwUserID && !((_friendsArray[i].xuid.dwUserFlags ^ xuid.dwUserFlags) & 3))
            return i;
    return 0xffffffff;
}

uint32_t CLiveFriends::GetFriendIndex(const CNetUserID &UserID) const {
    return GetFriendIndex(UserID._xuid);
}

const _XONLINE_FRIEND *CLiveFriends::GetFriend(const _XUID &xuid) const {
    const uint32_t index = GetFriendIndex(xuid);
    return index == 0xffffffff ? nullptr : &_friendsArray[index];
}

bool CLiveFriends::IsAlreadyFriend(const CNetUserID &UserID) const {
    return GetFriendIndex(UserID) != 0xffffffff;
}

bool CLiveFriends::IsFriendOnline(const uint32_t index) const {
    return Has(*this, index, Flag::Online);
}

// The other games of the server are not named in the list, so nobody is said to play one.
bool CLiveFriends::IsFriendPlaying(const uint32_t index, wchar *poutTitleName, const uint32_t TitleNameBufferSize) const {
    if (IsFriendOnline(index) && poutTitleName && TitleNameBufferSize)
        str::Copy(poutTitleName, "Full Spectrum Warrior", static_cast<int>(TitleNameBufferSize));
    return Has(*this, index, Flag::Playing);
}

bool CLiveFriends::PlayingTogether(const uint32_t index) const {
    const _XUID &xuid = (*this)[index].xuid;
    const CNetGame &game = CNetManager::Get()._game;
    return std::any_of(std::begin(game._Player), std::end(game._Player), [&](const CNetPlayer &player) {
        return !player._bEmpty && xuid.qwUserID && player._UserID._xuid.qwUserID == xuid.qwUserID;
    });
}

bool CLiveFriends::IsRequestSentToFriend(const CNetUserID &userID) const {
    const _XONLINE_FRIEND *const pFriend = GetFriend(userID._xuid);
    return pFriend && pFriend->dwFriendState & Flag::SentRequest;
}

bool CLiveFriends::IsRequestSentToFriend(const uint32_t index) const {
    return Has(*this, index, Flag::SentRequest);
}

bool CLiveFriends::IsRequestReceivedFromFriend(const uint32_t index) const {
    return Has(*this, index, Flag::ReceivedRequest);
}

bool CLiveFriends::IsInviteAccepted(const uint32_t index) const {
    return Has(*this, index, Flag::InviteAccepted);
}

bool CLiveFriends::IsInviteRejected(const uint32_t index) const {
    return Has(*this, index, Flag::InviteRejected);
}

bool CLiveFriends::IsInviteReceivedFromFriend(const uint32_t index) const {
    return Has(*this, index, Flag::ReceivedInvite);
}

bool CLiveFriends::IsInviteSentToFriend(const uint32_t index) const {
    return Has(*this, index, Flag::SentInvite);
}

bool CLiveFriends::IsCrossGameInvite(const uint32_t) const {
    return false;
}

bool CLiveFriends::IsFriendVoiceEnabled(const uint32_t index) const {
    return Has(*this, index, Flag::Voice);
}

bool CLiveFriends::Init(const int32_t controllerID) {
    _controllerID = controllerID;
    _isInit = true;
    return Update();
}

void CLiveFriends::Kill() {
    _isInit = false;
    _count = 0;
    _controllerID = -1;
}

// The original asked only while a page needed the list; the server sends every change here, so it is always there.
bool CLiveFriends::Update() {
    if (_isInit && _seen == live_service::GetFriendsRevision())
        return true;
    _isInit = true;
    _seen = live_service::GetFriendsRevision();
    _count = 0;
    for (const fsw::friends::Entry &entry : live_service::GetFriends()) {
        if (_count == 100)
            break;
        _XONLINE_FRIEND &added = _friendsArray[_count++];
        added = {};
        added.xuid.qwUserID = static_cast<uint64_t>(entry.id);
        str::Copy(added.szGamertag, entry.name.c_str(), kNameSize);
        added.dwFriendState = entry.flags;
    }
    return true;
}

bool CLiveFriends::Release() {
    return true;
}

// By name, as the server wants it: he is in this game or was in one of the last.
bool CLiveFriends::AddFriend(const CNetUserID &UserID) {
    if (!UserID._xuid.qwUserID)
        return false;
    for (const CNetPlayer &player : CNetManager::Get()._game._Player)
        if (!player._bEmpty && player._UserID._xuid.qwUserID == UserID._xuid.qwUserID)
            return Command(fsw::friends::AddCommand(player._szPlayerName));
    const CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    for (int i = 0; i < static_cast<int>(recent._playerCount); i++)
        if (recent._players[i]._UserID._xuid.qwUserID == UserID._xuid.qwUserID)
            return Command(fsw::friends::AddCommand(recent._players[i]._szGamertag));
    return false;
}

bool CLiveFriends::Reply(const _XONLINE_FRIEND &Friend, XONLINE_REQUEST_ANSWER_TYPE reply) {
    static const char *const OPS[] = {"REJECT", "ACCEPT", "BLOCK"};
    return static_cast<unsigned>(reply) < 3 && CommandFor(OPS[static_cast<int>(reply)], Friend);
}

bool CLiveFriends::RemoveFriend(const _XONLINE_FRIEND &Friend) {
    return CommandFor("REMOVE", Friend);
}

bool CLiveFriends::AcceptRequest(const _XONLINE_FRIEND &Friend) {
    return CommandFor("ACCEPT", Friend);
}

bool CLiveFriends::RejectRequest(const _XONLINE_FRIEND &Friend, bool block) {
    return CommandFor(block ? "BLOCK" : "REJECT", Friend);
}

bool CLiveFriends::WithdrawRequest(const _XONLINE_FRIEND &Friend) {
    return CommandFor("REMOVE", Friend);
}

bool CLiveFriends::JoinFriendsGame(const _XONLINE_FRIEND &Friend, bool) {
    return CLiveManager::Get().JoinFromGameInvite(&Friend);
}

bool CLiveFriends::GameInvite(const XNKID &, const _XONLINE_FRIEND &Friend) {
    return CommandFor("INVITE", Friend);
}

// A yes is given with the way into the game (live_service::JoinFriend).
bool CLiveFriends::AnswerGameInvite(const _XONLINE_FRIEND &Friend, XONLINE_GAMEINVITE_ANSWER_TYPE answer) {
    if (static_cast<int>(answer) == 1)
        return CLiveManager::Get().IsLoggedIn();
    return Command(fsw::friends::AnswerCommand(static_cast<int>(Friend.xuid.qwUserID), false));
}

bool CLiveFriends::RevokeGameInvite(const XNKID &, const _XONLINE_FRIEND &Friend) {
    return CommandFor("UNINVITE", Friend);
}

bool CLiveFriends::RevokeAllInvites(const XNKID &sessionID) {
    bool bAll = true;
    for (uint32_t i = 0; i < _count; i++)
        if (IsInviteSentToFriend(i))
            bAll &= RevokeGameInvite(sessionID, _friendsArray[i]);
    return bAll;
}

CLiveFriends::CLiveFriends() : _friendsArray(), _hEnumerate(nullptr), _count(0), _controllerID(-1), _isInit(false), _seen(0) {
}

CLiveFriends::~CLiveFriends() = default;

bool CLiveFriends::IsInit() const {
    return _isInit;  // inlined
}

uint32_t CLiveFriends::GetCount() const {
    return _count;  // inlined
}

}  // namespace fswth
