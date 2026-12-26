#include "fswth/network/CNetStateXbox.h"

#include <algorithm>

#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/network/CLiveLogon.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetError.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetStateFlow.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/OS.h"

namespace fswth {

// The functions of this class for the base's table
#define XBOX(name)                                                      \
    static_cast<void (CNetState::*)()>(&CNetStateXbox::name##Init),     \
            static_cast<void (CNetState::*)(const enetstateevent, const uint32_t, const void *)>(&CNetStateXbox::name##Update)

// The states of the console on top of the base's
static const CNetState::StateEntry s_StatesXbox[] = {
    {NETSTATE_NETWORKERROR, XBOX(NetworkError), "NetworkErrorUI"},
    {NETSTATE_CREATEACCOUNT, XBOX(CreateAccount), "XBCreateAccountConfirmUI"},
    {NETSTATE_GAMESPY_LOGIN, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "AccountUI"},
    {NETSTATE_GAMESPY_REGISTRATION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "AccountTextUI"},
    {NETSTATE_DOWNLOADABLECONTENT, XBOX(DownloadableContent), "XBDownloadableContentUI"},
    {NETSTATE_CHOOSEACCOUNT, XBOX(ChooseAccount), "MPChooseAccountsUI"},
    {NETSTATE_PASSCODEENTRY, XBOX(PassCode), "XBPasscodeEntryUI"},
    {NETSTATE_PASSCODEINVALID, &CNetState::ConfirmInit, &CNetState::ConfirmUpdate, "XBPasscodeInvalidUI"},
    {NETSTATE_FACTIONSELECTION, XBOX(FactionSelection), "MPGameLobbyFactionUI"},
    {NETSTATE_FRIENDSLIST, XBOX(FriendsList), "FriendsListUI"},
    {NETSTATE_FRIENDSLISTEXIT, XBOX(FriendsListExit), nullptr},
    {NETSTATE_FRIENDSACTION, XBOX(FriendsList), "FriendsActionUI"},
    {NETSTATE_FRIENDSREMOVECONFIRM, XBOX(FriendsList), "FriendsRemoveConfirmUI"},
    {NETSTATE_FRIENDSBLOCKREQUEST, XBOX(FriendsList), "FriendsBlockConfirmUI"},
    {NETSTATE_FRIENDSLEAVEGAME, XBOX(FriendsLeaveGame), "MPMatchExitConfirmationUI"},
    {NETSTATE_CROSSINVITEDISCWARNING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate,
            "XBCrossGameInviteDiskWarningUI"},
    {NETSTATE_CROSSINVITEDISCINSERT, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate,
            "XBCrossGameInviteDiskInsertMsgUI"},
    {NETSTATE_RECENTPLAYERLIST, XBOX(FriendsList), "RecentPlayersListUI"},
    {NETSTATE_RECENTPLAYERACTION, XBOX(FriendsList), "RecentPlayersActionUI"},
    {NETSTATE_RECENTPLAYERFEEDBACK, XBOX(FriendsList), "RecentPlayersFeedbackUI"},
    {NETSTATE_RECENTPLAYERFEEDBACKCONFIRM, XBOX(FriendsList), "RPFeedbackConfirmationUI"},
    {NETSTATE_MESSAGEINBOX, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_MESSAGERECEIVE, XBOX(MessageReceive), "XBMessageReceivingUI"},
    {NETSTATE_MESSAGERECEIVEFAILED, &CNetState::WarningInit, &CNetState::WarningUpdate, "XBMessageReceivingFailedUI"},
    {NETSTATE_MESSAGEREPLAY, XBOX(MessageReplay), "FRPVoiceMsgRecordingUI"},
    {NETSTATE_MESSAGEWRITESUMMARY, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_MESSAGERECORD, XBOX(MessageRecord), "FRPVoiceMsgRecordingUI"},
    {NETSTATE_MESSAGESEND, XBOX(MessageSend), "XBMessageSendingUI"},
    {NETSTATE_MESSAGESENDFAILED, &CNetState::WarningInit, &CNetState::WarningUpdate, "XBMessageSendingFailedUI"},
    {NETSTATE_MESSAGEATTACH, XBOX(FriendsList), "FRPAttachMsgUI"},
    {NETSTATE_MESSAGERECORDER, XBOX(FriendsList), "FRPVoiceMsgRecorderUI"},
    {NETSTATE_MESSAGEPOSTRECORD, XBOX(MessagePostRecord), "FRPVoiceMessagePostRecordingUI"},
    {NETSTATE_MESSAGEREPLAYER, XBOX(FriendsList), "FRPVoiceMsgReplayerUI"},
    {NETSTATE_MESSAGEPLAYER, XBOX(MessageReplay), "FRPVoiceMsgPlayerUI"},
    {NETSTATE_MESSAGEFEEDBACK, XBOX(FriendsList), "MessageFeedback"},
    {NETSTATE_MESSAGEFEEDBACKCONFIRM, XBOX(FriendsList), "RPFeedbackConfirmationUI"},
    {NETSTATE_JOINGAMEFROMINVITE, XBOX(JoinGameFromInvite), nullptr},
    {NETSTATE_XBKIOSKMODE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_XBCACHING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "XBStartMenuUI"},
    {NETSTATE_XBSTARTMENU, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "XBStartMenuUI"},
    {NETSTATE_XBATTRACTMODE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_XBSILENTLOGIN, XBOX(SilentLogin), "XBSilentLoginUI"},
    {NETSTATE_XBRESTORELOGIN, XBOX(RestoreLogin), "XBSilentLoginUI"},
    {NETSTATE_XBCONTROLLERLOST, &CNetState::WarningInit, &CNetState::WarningUpdate, "XBControllerLostUI"},
    {NETSTATE_XBNETWORKCABLELOST, &CNetState::WarningInit, &CNetState::WarningUpdate, nullptr},
    {NETSTATE_XBDUPLICATESIGNIN, &CNetState::WarningInit, &CNetState::WarningUpdate, "XBDuplicateSignInUI"},
    {NETSTATE_XBCROSSINVITECHECK, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_XBCROSSINVITEMSG, XBOX(CrossInviteMessage), "XBCrossGameInviteMsgUI"},
    {NETSTATE_XBDISKSPACECHECK, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_XBDISKSPACEWARNING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "XBDiskspaceWarningUI"},
    {NETSTATE_STARTUPSPACEWARNING, &CNetState::WarningInit, &CNetState::WarningUpdate, "StartUpSpaceWarningUI"},
};
#undef XBOX

// Places the routine goes to by itself
static constexpr uint16_t ADDRESS_SHELL_LOADED = 0x08f, ADDRESS_INTERMEZZO = 0x123, ADDRESS_LEAVE_FRIENDS = 0x128,
        ADDRESS_LOST_HOST_LAN = 0x140, ADDRESS_LOST_HOST = 0x142, ADDRESS_SIGNED_OUT = 0x144, ADDRESS_TO_MAIN_MENU = 0x146;

static constexpr uint32_t NO_LAUNCH = 0xffffffff, USER_HAS_PASSCODE = 1;
static constexpr uint32_t LAUNCH_FROM_DOWNLOADER = 0x646c3031;  // "10ld"

static CLiveManager &Live() {
    return CLiveManager::Get();
}

// STAND-IN: the console's own settings and network pages; there is nothing to go to.
void BootToDash(uint32_t dwReason) {
    (void)dwReason;
}

CNetStateXbox::~CNetStateXbox() = default;

bool CNetStateXbox::HasReplyToInvite() const {
    return _bHasReplyToInvite;
}

bool CNetStateXbox::HasPendingMessage() const {
    return _bHasPendingMessage;
}

bool CNetStateXbox::IsSessionJoinable() const {
    return Live().IsSessionJoinable();
}

const CLiveFriends &CNetStateXbox::GetFriends() const {
    return Live().GetFriends();
}

bool CNetStateXbox::IsFriendPlaying(const uint32_t index, wchar *poutTitleName,
        const uint32_t TitleNameBufferSize) const {
    return Live().GetFriends().IsFriendPlaying(index, poutTitleName, TitleNameBufferSize);
}

bool CNetStateXbox::PlayingTogether(const uint32_t index) const {
    return Live().GetFriends().PlayingTogether(index);
}

bool CNetStateXbox::IsRequestSentToFriend(const CNetUserID &userID) const {
    return Live().GetFriends().IsRequestSentToFriend(userID);
}

bool CNetStateXbox::IsRequestSentToFriend(const uint32_t index) const {
    return Live().GetFriends().IsRequestSentToFriend(index);
}

bool CNetStateXbox::IsRequestReceivedFromFriend(const uint32_t index) const {
    return Live().GetFriends().IsRequestReceivedFromFriend(index);
}

bool CNetStateXbox::IsInviteAccepted(const uint32_t index) const {
    return Live().GetFriends().IsInviteAccepted(index);
}

bool CNetStateXbox::IsInviteRejected(const uint32_t index) const {
    return Live().GetFriends().IsInviteRejected(index);
}

bool CNetStateXbox::IsInviteReceivedFromFriend(const uint32_t index) const {
    return Live().GetFriends().IsInviteReceivedFromFriend(index);
}

// The table's first line for them, null without one. Every step of a mission asks, mostly for the same as the one before, and the
// table never changes: its 20 KB are gone through for another question only.
static const StateFlow *FindFlow(const uint16_t address, const enetstatestatus status) {
    static struct {
        int address = -1;
        enetstatestatus status;
        const StateFlow *flow;
    } last;
    if (last.address != address || last.status != status) {
        const StateFlow *flow = std::find_if(std::begin(STATE_FLOW), std::end(STATE_FLOW), [&](const StateFlow &f) {
            return f.at == address && (f.on == ANY || f.on == status);
        });
        last = {address, status, flow == std::end(STATE_FLOW) ? nullptr : flow};
    }
    return last.flow;
}

// Goes where the table sends the current result. A state that fails at once gives its result in the same call.
void CNetStateXbox::ProcessStates(const bool bIntermezzo, const uint32_t Branch) {
    if (bIntermezzo) {
        _Flow->_PreIntermezzoState[_Flow->_Intermezzo] = _Flow->_State;
        _Flow->_PreIntermezzoAddress[_Flow->_Intermezzo] = _Flow->_CurrentAddress;
        _Flow->_Intermezzo++;
        _Flow->_Status = static_cast<enetstatestatus>(NETSTATESTATUS_SUCCESS + Branch);
        _Flow->_CurrentAddress = ADDRESS_INTERMEZZO;
    }
    if (_Flow->_Interrupted != 0 && _Flow->_State != NETSTATE_LEVELLOADING && _Flow->_State != NETSTATE_SHELLLOAD) {
        _Flow->_Status = NETSTATESTATUS_UPDATE;
        const uint32_t reason = _Flow->_Interrupted;
        if (reason == 3)
            CNetService::Get().SignOut();
        if (reason >= 1 && reason <= 3) {
            CNetManager::Get().Reset();
            CNetManager::Get().Init();
        }
        switch (reason) {
        case 1:
            SetState(NETSTATE_MPLOSTHOST, 0);
            _Flow->_CurrentAddress = ADDRESS_LOST_HOST_LAN;
            break;
        case 2:
            SetState(NETSTATE_MPLOSTHOST, 0);
            _Flow->_CurrentAddress = ADDRESS_LOST_HOST;
            break;
        case 3:
            SetState(NETSTATE_IDLE, 0);
            _Flow->_CurrentAddress = ADDRESS_SIGNED_OUT;
            break;
        case 4:
            SetState(NETSTATE_SHELLLOAD, 0);
            _Flow->_CurrentAddress = ADDRESS_TO_MAIN_MENU;
            break;
        default:
            break;
        }
        _Flow->_Call = 0;
        _Flow->_Intermezzo = 0;
        _Flow->_Interrupted = 0;
        _Flow->_Status = NETSTATESTATUS_UPDATE;
    }
    if (_Flow->_CurrentAddress == ADDRESS_SHELL_LOADED)
        _Flow->_Call = 0;
    const uint16_t address = _Flow->_CurrentAddress;
    const StateFlow *flow = FindFlow(address, _Flow->_Status);
    if (!flow)
        return;
    if (flow->on == ANY)
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    if (address == ADDRESS_LEAVE_FRIENDS)
        _Flow->_Intermezzo--;
    if (flow->to == RETURN1 || flow->to == RETURN2) {
        _Flow->_Call--;
        const bool second = flow->to == RETURN2;
        _Flow->_CurrentAddress = second ? _Flow->_ReturnAddress2[_Flow->_Call] : _Flow->_ReturnAddress1[_Flow->_Call];
        SetState(second ? _Flow->_ReturnState2[_Flow->_Call] : _Flow->_ReturnState1[_Flow->_Call], 0);
    } else if (flow->to == RESUME) {
        _Flow->_Intermezzo--;
        _Flow->_CurrentAddress = _Flow->_PreIntermezzoAddress[_Flow->_Intermezzo];
        SetState(_Flow->_PreIntermezzoState[_Flow->_Intermezzo], 0);
    } else {
        if (flow->returnState1 != NETSTATE_LAST) {
            _Flow->_ReturnState1[_Flow->_Call] = flow->returnState1;
            _Flow->_ReturnAddress1[_Flow->_Call] = flow->returnAt1;
            _Flow->_ReturnState2[_Flow->_Call] = flow->returnState2;
            _Flow->_ReturnAddress2[_Flow->_Call] = flow->returnAt2;
            _Flow->_Call++;
        }
        _Flow->_CurrentAddress = flow->next;
        SetState(flow->to, flow->timeout);
    }
}

bool CNetStateXbox::IsInviteSentToFriend(const uint32_t index) const {
    return Live().GetFriends().IsInviteSentToFriend(index);
}

bool CNetStateXbox::IsCrossGameInvite(const uint32_t index) const {
    return Live().GetFriends().IsCrossGameInvite(index);
}

bool CNetStateXbox::IsFriendVoiceEnabled(const uint32_t index) const {
    return Live().GetFriends().IsFriendVoiceEnabled(index);
}

bool CNetStateXbox::IsCommunicatorInserted() const {
    return CNetManager::Get()._voice.IsVoicePuckIn();
}

bool CNetStateXbox::IsVoiceAllowed() const {
    return true;  // the account's right on Xbox Live
}

bool CNetStateXbox::WithdrawGameInvite(const uint32_t index) {
    CLiveFriends &friends = Live().GetFriends();
    return friends.RevokeGameInvite(CNetManager::Get()._game._key._xnHostKeyID, friends[index]);
}

bool CNetStateXbox::AcceptGameInvite(const uint32_t index) {
    CLiveFriends &friends = Live().GetFriends();
    _Friend = friends[index];
    if (_bJoinFriendsGame)
        return Live().IsLoggedIn();  // JoinGameFromInviteInit goes there
    return friends.AnswerGameInvite(friends[index], XONLINE_GAMEINVITE_ANSWER_TYPE(1));
}

bool CNetStateXbox::IsFriendsGameJoinable(const uint32_t index) {
    return Live().GetFriends()[index].dwFriendState & 0x10;
}

bool CNetStateXbox::JoinFriendsGame(const uint32_t index) {
    _Friend = Live().GetFriends()[index];
    _bJoinFriendsGame = true;
    return true;
}

bool CNetStateXbox::DeclineGameInvite(const uint32_t index) {
    CLiveFriends &friends = Live().GetFriends();
    return friends.AnswerGameInvite(friends[index], XONLINE_GAMEINVITE_ANSWER_TYPE(0));
}

bool CNetStateXbox::RemoveGameInvite(const uint32_t index) {
    CLiveFriends &friends = Live().GetFriends();
    return friends.AnswerGameInvite(friends[index], XONLINE_GAMEINVITE_ANSWER_TYPE(2));
}

bool CNetStateXbox::SendFeedback(const CNetUserID &rUserID, XONLINE_FEEDBACK_TYPE feedback) {
    return Live().SendFeedback(rUserID, feedback);
}

void CNetStateXbox::SetRecipient(const uint32_t index) {
    _Friend = Live().GetFriends()[index];
}

void CNetStateXbox::SetMessage(const emessagetype MessageType, const wchar *pwszMessage, uint32_t Language) {
    Live()._Messages.SetMessage(_Friend.xuid, MessageType, reinterpret_cast<const unsigned short *>(pwszMessage), Language);
}

bool CNetStateXbox::IsAutoLogonAllowed() const {
    return Live()._logon.IsAutoLogonAllowed();
}

bool CNetStateXbox::IsSilentLogon() const {
    return Live()._logon._bSilentLogon;
}

bool CNetStateXbox::IsSilentLogonError() const {
    return Live()._logon._bSilentLogonError;
}

bool CNetStateXbox::IsSilentPasscodeRequired() const {
    return Live()._logon._bSilentLogonPasscodeRequired;
}

bool CNetStateXbox::IsDisplayLiveError() const {
    return _bDisplayLiveError;
}

bool CNetStateXbox::IsMuted(const CNetUserID &UserID) {
    return Live().GetMuteList().IsMuted(UserID._xuid);
}

bool CNetStateXbox::SetMute(const CNetUserID &UserID, bool bMute) {
    Live().GetMuteList().SetMuted(UserID._xuid, bMute);
    return true;
}

void CNetStateXbox::CreateAccountInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::CreateAccountUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_OK)
        BootToDash(7);
    else if (Event == NETSTATEEVENT_CANCEL)
        _Flow->_Status = NETSTATESTATUS_FAILED;
}

void CNetStateXbox::DownloadableContentInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

// STAND-IN: the way back is OK here. CANCEL (X) started the console's download program, downloader.xbe.
void CNetStateXbox::DownloadableContentUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_OK)
        _Flow->_Status = NETSTATESTATUS_FAILED;
}

void CNetStateXbox::ChooseAccountInit() {
    _bNetworking = true;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::ChooseAccountUpdate(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    CLiveManager &live = Live();
    live.GetAccounts(false);
    _Flow->_pData = &live._accounts;
    if (Event == NETSTATEEVENT_OK) {
        _Flow->_Status = static_cast<enetstatestatus>(NETSTATESTATUS_SUCCESS + Branch);
        if (const auto *pUser = static_cast<const _XONLINE_USER *>(pData)) {
            if (!(pUser->dwUserOptions & USER_HAS_PASSCODE))
                live.Login(*pUser);
            else
                _User = *pUser;
        }
    } else if (Event == NETSTATEEVENT_CANCEL) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
    }
}

const CLiveAccounts *CNetStateXbox::ChooseAccountGetData() const {
    return static_cast<const CLiveAccounts *>(_Flow->_pData);
}

const _XONLINE_USER *CNetStateXbox::GetLoggedInUser() const {
    const CLiveLogon &logon = Live()._logon;
    return logon._state == CLiveLogon::LOGON_STATE_ESTABLISHED ? &logon._loggedInUser : nullptr;
}

void CNetStateXbox::PassCodeInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::PassCodeUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
    if (_Flow->_Status != NETSTATESTATUS_SUCCESS)
        return;
    if (_User.dwUserOptions & USER_HAS_PASSCODE && std::memcmp(globals._currentPassword, _User.passcode, 4) != 0)
        _Flow->_Status = NETSTATESTATUS_SUCCESS1;
    else
        Live().Login(_User);
}

void CNetStateXbox::SilentLoginInit() {
    CLiveManager &live = Live();
    if (live._logon._state != CLiveLogon::LOGON_STATE_NONE)
        return;
    if (live._isInit) {
        live._primaryGamepadIndex = g_InputSysPort->_PrimaryPort;
        live._logon.SilentLogon(g_InputSysPort->_PrimaryPort);
    }
    SetTimeOut(1500);
}

// The original held the start for up to 30 s and gave up then. The sign-in goes on behind the menus here, so the start
// only waits as long as a good connection takes.
void CNetStateXbox::SilentLoginUpdate(const enetstateevent, const uint32_t, const void *) {
    CLiveManager &live = Live();
    if (live.IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
        CBackGroundUI::SetGamerTag(live._logon._loggedInUser.szGamertag);
        return;
    }
    live.Update();
    if (live._logon._state != CLiveLogon::LOGON_STATE_NONE && !IsTimedOut())
        return;
    const bool bGoesOn = live._logon._state != CLiveLogon::LOGON_STATE_NONE;
    if (!bGoesOn)
        live.SignOut();
    _Flow->_Status = NETSTATESTATUS_FAILED;
    if (_bShowCrossGameInviteNotice) {
        _bShowCrossGameInviteNotice = false;
        if (const _XONLINE_USER *pUser = live.GetLatestAcceptedUser()) {
            _User = *pUser;
            _Flow->_Status = NETSTATESTATUS_SUCCESS1;
        }
    }
    CBackGroundUI::SetShowSilentLoginFailedMsg(!bGoesOn && live._logon._bSilentLogonError);
}

// Only at the program's start: is this the way back from the console's download program? It never is here.
void CNetStateXbox::RestoreLoginInit() {
    static bool bOnce = true;
    _Flow->_Status = NETSTATESTATUS_FAILED;
    if (bOnce) {
        bOnce = false;
        _bShowCrossGameInviteNotice = Live()._bAcceptedCrossGameInvite;
        uint32_t magic;
        std::memcpy(&magic, g_LaunchData.Data, sizeof(magic));
        if (Live()._logon._state != CLiveLogon::LOGON_STATE_NONE || g_LaunchDataType != 0 || magic != LAUNCH_FROM_DOWNLOADER)
            return;
        g_InputSysPort->SetPrimaryPort(g_LaunchData.Data[8]);
        SetTimeOut(30000);
        g_BackGround->bActive = true;
        if (g_BackGround->BlackImage1)
            g_BackGround->BlackImage1->SetHeight(0.0f);
        if (g_BackGround->BlackImage2)
            g_BackGround->BlackImage2->SetHeight(0.0f);
        g_pShellHandler.RestoreShell();
    }
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::RestoreLoginUpdate(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    if (Live()._logon._state == CLiveLogon::LOGON_STATE_NONE)
        Live().RestoreLogin();
    SilentLoginUpdate(Event, Branch, pData);
    if (_Flow->_Status != NETSTATESTATUS_UPDATE)
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::CrossInviteMessageInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::CrossInviteMessageUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
    if (_Flow->_Status != NETSTATESTATUS_UPDATE)
        _bShowCrossGameInviteNotice = false;
    if (_Flow->_Status != NETSTATESTATUS_SUCCESS)
        return;
    _Flow->_Status = NETSTATESTATUS_SUCCESS2;
    if (Live().IsLoggedIn())
        return;
    if (const _XONLINE_USER *pUser = Live().GetLatestAcceptedUser()) {
        _User = *pUser;
        _Flow->_Status = IsSilentLogonError() ? NETSTATESTATUS_SUCCESS3 : NETSTATESTATUS_SUCCESS1;
    }
}

void CNetStateXbox::FriendsListInit() {
    _bFriendsList = true;
    _Flow->_Status = NETSTATESTATUS_FAILED;
    if (!Live().IsLoggedIn())
        return;
    Live().GetFriends().Update();
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::FriendsListUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    _bNotificationClear = true;
    ChoiceUpdate(Event, Branch, nullptr);
    if (!Live().IsLoggedIn())
        _Flow->_Status = NETSTATESTATUS_FAILED;
}

void CNetStateXbox::FriendsListExitInit() {
    if (_bJoinFriendsGame)
        _bNetworking = true;
    Live().ReleaseFriends();
}

void CNetStateXbox::FriendsListExitUpdate(const enetstateevent, const uint32_t, const void *) {
    _bFriendsList = false;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::FriendsLeaveGameInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::FriendsLeaveGameUpdate(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    if (Live().IsLoggedIn() && Event != NETSTATEEVENT_CANCEL) {
        if (Event != NETSTATEEVENT_OK)
            return;
        LeaveGameUpdate(Event, Branch, pData);
        _bDisplayLiveError = true;
    } else {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        _bJoinFriendsGame = false;
    }
}

void CNetStateXbox::MessageSendInit() {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    CLiveMessage &message = Live()._Messages;
    message.Cancel();
    if (message._MessageType == MESSAGETYPE_FRIENDREQUEST)
        message.SendFriendRequest();
    else if (message._MessageType == MESSAGETYPE_GAMEINVITE)
        message.SendGameInvite();
    else
        message.SendMessage();
}

void CNetStateXbox::MessageSendUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    CLiveMessage &message = Live()._Messages;
    message.Update();
    if (Event == NETSTATEEVENT_CANCEL) {
        message.Cancel();
        _Flow->_Status = NETSTATESTATUS_INTERRUPTED;
    } else if (message.IsSent()) {
        message.Clear();
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    } else if (message.IsSendFailed()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
    }
}

void CNetStateXbox::MessageReceiveInit() {
    if (Live().IsLoggedIn()) {
        Live()._Messages.Receive(0);
        if (!Live()._Messages.IsReceived())
            return;
    }
    _Flow->_Status = NETSTATESTATUS_FAILED;
}

void CNetStateXbox::MessageReceiveUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    CLiveMessage &message = Live()._Messages;
    message.Update();
    if (Event == NETSTATEEVENT_CANCEL) {
        message.Cancel();
        _Flow->_Status = NETSTATESTATUS_INTERRUPTED;
    } else if (message.IsReceived()) {
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    } else if (message.IsReceiveFailed()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
    }
}

void CNetStateXbox::MessageRecordInit() {
    _Flow->_Status = NETSTATESTATUS_FAILED;
    if (!Live().IsLoggedIn() || !Live()._Messages.RecordVoiceMail())
        return;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
    _Flow->_Timer.Start(15000);
}

void CNetStateXbox::MessageRecordUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    if (Event == NETSTATEEVENT_CANCEL) {
        Live()._Messages.StopVoiceMail();
        _Flow->_Status = NETSTATESTATUS_FAILED;
    } else {
        // Until the button or the end of the recording
        if (Event == NETSTATEEVENT_OK)
            Live()._Messages.StopVoiceMail();
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    }
}

void CNetStateXbox::MessagePostRecordInit() {
    _Flow->_Status = Live().IsLoggedIn() ? NETSTATESTATUS_SUCCESS : NETSTATESTATUS_FAILED;
}

void CNetStateXbox::MessagePostRecordUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    if (Event == NETSTATEEVENT_OK)
        _Flow->_Status = static_cast<enetstatestatus>(NETSTATESTATUS_SUCCESS + Branch);
    else if (Event == NETSTATEEVENT_CANCEL)
        _Flow->_Status = NETSTATESTATUS_FAILED;
    if (_Flow->_Status == NETSTATESTATUS_FAILED)
        Live()._Messages.Clear();
}

void CNetStateXbox::MessageReplayInit() {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    Live()._Messages.ReplayVoiceMail();
    _Flow->_Timer.Start(15000);
}

void CNetStateXbox::MessageReplayUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    if (!Live().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        return;
    }
    Live()._Messages.StopVoiceMail();
    if (Event == NETSTATEEVENT_OK)
        _Flow->_Status = static_cast<enetstatestatus>(NETSTATESTATUS_SUCCESS + Branch);
    else
        _Flow->_Status = Event == NETSTATEEVENT_CANCEL ? NETSTATESTATUS_FAILED : NETSTATESTATUS_SUCCESS;
}

void CNetStateXbox::JoinGameFromInviteInit() {
    _bJoinFriendsGame = false;
    CNetManager &manager = CNetManager::Get();
    if (_bNetworking
            && (manager._state == MULTIPLAYER_GAME_STATE_IN_GAME || manager._state == MULTIPLAYER_GAME_STATE_IN_LOBBY))
        manager.LeaveGame();
    _bVerify = true;
    _bNetworking = true;
    _bDisplayLiveError = false;
    Live().JoinFromGameInvite(&_Friend);
}

void CNetStateXbox::JoinGameFromInviteUpdate(const enetstateevent, const uint32_t, const void *) {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

// What the error means for the message, the running game and the login
void CNetStateXbox::NetworkErrorPreInit() {
    if (_bNetworkErrorInit)
        return;
    _bNetworkErrorInit = true;
    _bTitleUpdate = false;
    _bNetworkErrorProceed = false;
    _dwLaunchReason = NO_LAUNCH;
    _NetworkErrorInterrupted = 0;
    _NetworkErrorPreInitStatus = NETSTATESTATUS_SUCCESS;
    bool signOut = true;
    switch (static_cast<uint32_t>(CNetError::GetLastError())) {
    case XONLINE_E_LOGON_NO_NETWORK_CONNECTION:
    case XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE:
    case XONLINE_E_LOGON_CONNECTION_LOST:
        _dwLaunchReason = 6;
        break;
    case XONLINE_E_LOGON_UPDATE_REQUIRED:
        _bTitleUpdate = true;
        break;
    case XONLINE_E_LOGON_SERVERS_TOO_BUSY:
    case NET_E_CABLE_LOST:
    case NET_E_CABLE_LOST_ONLINE:
        break;
    case XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON:
        _bNetworkErrorProceed = _bLAN;
        break;
    case XONLINE_E_LOGON_INVALID_USER:
    case XONLINE_E_SILENT_LOGON_DISABLED:
        _dwLaunchReason = 8;
        signOut = false;
        break;
    case XONLINE_S_LOGON_USER_HAS_MESSAGE:
        _dwLaunchReason = 8;
        _bNetworkErrorProceed = true;
        break;
    default:
        _bNetworkErrorProceed = true;
        _bNetworkErrorInit = false;
        CNetError::ClearError();
        _NetworkErrorPreInitStatus = NETSTATESTATUS_FAILED;
        break;
    }
    if (!_bNetworkErrorProceed) {
        if (IsMultiplayer() || _bNetworking || _bDisplayLiveError)
            _NetworkErrorInterrupted = 3;
        if (signOut)
            CNetService::Get().SignOut();
        CNetManager::Get().Reset();
        CNetManager::Get().Init();
    }
    _bDisplayLiveError = false;
}

void CNetStateXbox::NetworkErrorInit() {
    NetworkErrorPreInit();
    _Flow->_Status = _NetworkErrorPreInitStatus;
    if (_Flow->_Status == NETSTATESTATUS_FAILED || g_pShellHandler._bShellRunning)
        return;
    MissionHandler &mission = MissionHandler::Get();
    _bGamePaused = mission._bPaused;
    _bShellActive = CMenuSystem::Get()._bShellActive;
    mission.Pause(true);
    CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_NETWORKCABLELOST_MENU;
    CMenuSystem::Get().ActivateInGameShell(true, true);
}

void CNetStateXbox::NetworkErrorUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event != NETSTATEEVENT_OK && Event != NETSTATEEVENT_CANCEL)
        return;
    _bNetworkErrorInit = false;
    if (!g_pShellHandler._bShellRunning) {
        MissionHandler::Get().Pause(_bGamePaused);
        CMenuSystem::Get().ActivateInGameShell(_bShellActive, true);
    }
    CNetError::ClearError();
    ChoiceUpdate(Event, 0, nullptr);
    if (_NetworkErrorInterrupted != 0)
        _Flow->_Interrupted = _NetworkErrorInterrupted;
    if (Event == NETSTATEEVENT_OK && !_bTitleUpdate && _dwLaunchReason != NO_LAUNCH)
        BootToDash(_dwLaunchReason);
}

void CNetStateXbox::FactionSelectionInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
    CNetManager::Get()._game._bLocked = false;
    if (_bLAN)
        return;
    Live().SetStateFlag(1, !_bAppearOffline);
    Live().SetJoinableStateFlag(true);
    Live().SetPlayingStateFlag(true);
}

void CNetStateXbox::FactionSelectionUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
}

void CNetStateXbox::Update(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    if (local_players::CurrentShell()) {
        UpdateWindow(Event, Branch, pData);
        return;
    }
    if (!CNetError::HasErrorOccured() && CNetService::Get().IsLoggedIn()) {
        CLiveManager &live = Live();
        const CLiveFriends &friends = live.GetFriends();
        bool bRequest = false, bInvite = false;
        for (uint32_t i = 0; i < friends._count; i++) {
            bRequest |= friends.IsRequestReceivedFromFriend(i);
            bInvite |= friends.IsInviteReceivedFromFriend(i);
        }
        if (bRequest || bInvite)
            _NotificationTimer.Restart();
        _bHasFriendRequest |= bRequest;
        _bHasNewGameInvite |= bInvite;
        if (_NotificationTimer.IsFinished() && _bNotificationClear) {
            _bNotificationClear = false;
            _bHasFriendRequest = false;
            _bHasNewGameInvite = false;
        }
        _bHasPendingMessage = live._Messages._bNewMessage;
    } else {
        _bHasFriendRequest = false;
        _bHasNewGameInvite = false;
        _bHasReplyToInvite = false;
        _bHasPendingMessage = false;
    }
    CNetState::Update(Event, Branch, pData);
}

CNetStateXbox::CNetStateXbox()
    : _bHasReplyToInvite(false), _bHasPendingMessage(false), _bTitleUpdate(false), _bNetworkErrorProceed(false),
      _bGamePaused(false), _bShellActive(false), _bJoinFriendsGame(false), _bDisplayLiveError(false),
      _bNetworkErrorInit(false), _bShowCrossGameInviteNotice(false), _bNotificationClear(false), _bFriendsList(false),
      _NotificationTimer(3000), _NetworkErrorPreInitStatus(NETSTATESTATUS_SUCCESS), _NetworkErrorInterrupted(0),
      _Friend(), _User(), _dwLaunchReason(NO_LAUNCH) {
    for (const StateEntry &entry : s_StatesXbox)
        SetEntry(entry);
}

bool CNetStateXbox::IsAcceptedCrossGameInvite() const {
    return Live().IsAcceptedCrossGameInvite();  // inlined
}

bool CNetStateXbox::IsShowCrossGameInviteNotice() const {
    return _bShowCrossGameInviteNotice;  // inlined
}

}  // namespace fswth
