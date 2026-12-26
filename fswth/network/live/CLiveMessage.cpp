#include "fswth/network/live/CLiveMessage.h"

#include <algorithm>

#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/runtime/strings.h"

// STAND-IN: the letters and spoken messages between friends. WarriorSpy carries none, so there are none to read, and one
// that is sent fails. A friend request and an invitation go out without the letter that could be added to them.
namespace fswth {

CLiveMessage::CLiveMessage()
    : _MessageSummaries(), _NumMessages(0), _ControllerID(0xffffffff), _hMessage(nullptr), _hSendTask(nullptr),
      _hReceiveTask(nullptr), _hDownloadTask(nullptr), _hRevokeTask(nullptr), _SendMessageState(THREESTATE_NONE),
      _ReceiveMessageState(RECEIVEMESSAGESTATE_NONE), _RevokeMessageState(THREESTATE_NONE), _ToUser(), _MessageSummary(),
      _SendResult(), _MessageType(), _dwNumProperties(0), _dwPercentDone(0), _wszMessage(), _Language(0),
      _dwVoiceBufferSize(0), _pVoiceBuffer(nullptr), _bNewMessage(false), _bInvalidate(false) {
}

CLiveMessage::~CLiveMessage() {
}

bool CLiveMessage::Init(const uint32_t) {
    return false;
}

bool CLiveMessage::IsInviteReceivedFromFriend(const uint32_t) const {
    return false;
}

uint32_t CLiveMessage::GetMessageIndexFromFriendIndex(const uint32_t) {
    return 0xffffffff;
}

uint32_t CLiveMessage::GetSummary(const uint32_t, unsigned short *, const uint32_t) {
    return 0;
}

void CLiveMessage::Cancel() {
    _SendMessageState = THREESTATE_NONE;
    _ReceiveMessageState = RECEIVEMESSAGESTATE_NONE;
    _dwPercentDone = 0;
}

void CLiveMessage::Clear() {
    _bInvalidate = true;
    std::fill(std::begin(_wszMessage), std::end(_wszMessage), 0);
    _Language = 0;
}

void CLiveMessage::Revoke() {
}

bool CLiveMessage::ProcessRevokeMessage() {
    return false;
}

void CLiveMessage::Receive(const uint32_t) {
    Cancel();
    Clear();
    _ReceiveMessageState = RECEIVEMESSAGESTATE_FAILED;
}

bool CLiveMessage::IsReceived() const {
    return _ReceiveMessageState == RECEIVEMESSAGESTATE_SUCCESS;
}

bool CLiveMessage::IsReceiveFailed() const {
    return _ReceiveMessageState == RECEIVEMESSAGESTATE_FAILED;
}

float CLiveMessage::GetPercentDone() const {
    return 0.0f;
}

bool CLiveMessage::ProcessReceiveMessage() {
    return false;
}

void CLiveMessage::SetMessage(const _XUID &xuid, const emessagetype MessageType, const unsigned short *pwszMessage,
        uint32_t Language) {
    _ToUser = xuid;
    _MessageType = MessageType;
    _Language = Language;
    str::Copy(reinterpret_cast<wchar *>(_wszMessage), reinterpret_cast<const wchar *>(pwszMessage), 256);
}

emessagetype CLiveMessage::GetMessageType() const {
    return _MessageType;
}

const unsigned short *CLiveMessage::GetMessage() const {
    return _wszMessage;
}

const char *CLiveMessage::GetFrom() const {
    return _MessageSummary.szSenderName;
}

bool CLiveMessage::IsCrossGameInvite() const {
    return false;
}

void CLiveMessage::SendFriendRequest() {
    CNetUserID user;
    user._UniqueID = 0xffffffff;
    user._xuid = _ToUser;
    _SendMessageState = CLiveManager::Get().AddFriend(user) ? THREESTATE_SUCCESS : THREESTATE_FAILED;
}

void CLiveMessage::SendGameInvite() {
    CLiveManager &live = CLiveManager::Get();
    const uint32_t index = live.GetFriends().GetFriendIndex(_ToUser);
    _SendMessageState = index != 0xffffffff && live.SendGameInvite(index) ? THREESTATE_SUCCESS : THREESTATE_FAILED;
}

void CLiveMessage::SendMessage() {
    _SendMessageState = THREESTATE_FAILED;
}

void CLiveMessage::AttachMessage() {
}

void CLiveMessage::AttachVoiceMail() {
}

uint32_t CLiveMessage::GetNumVoiceProperties() const {
    return 0;
}

void CLiveMessage::Send() {
}

bool CLiveMessage::IsSent() const {
    return _SendMessageState == THREESTATE_SUCCESS;
}

bool CLiveMessage::IsSendFailed() const {
    return _SendMessageState == THREESTATE_FAILED;
}

void CLiveMessage::Delete(const uint32_t, const bool) {
}

bool CLiveMessage::ProcessSendMessage() {
    return false;
}

bool CLiveMessage::RecordVoiceMail() {
    return false;
}

void CLiveMessage::ReplayVoiceMail() {
}

void CLiveMessage::StopVoiceMail() {
}

void CLiveMessage::Update() {
}

uint32_t CLiveMessage::GetNumMessages() const {
    return _NumMessages;  // inlined
}

bool CLiveMessage::HasNewMessages() const {
    return false;  // inlined
}

bool CLiveMessage::HasMessages() const {
    return false;  // inlined
}

bool CLiveMessage::IsGameInvite() const {
    return false;  // inlined
}

bool CLiveMessage::IsFriendRequest() const {
    return false;  // inlined
}

bool CLiveMessage::IsVoiceMailAttached() const {
    return false;  // inlined
}

}  // namespace fswth
