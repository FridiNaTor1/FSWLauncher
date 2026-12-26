#include "fswth/ui/menusystem/CStateUpdateXbox.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CDiskSpaceManager.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CacheManager.h"
#include "fswth/network/CLiveFeedback.h"
#include "fswth/network/CLiveLogon.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/unported.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/AccountMenu.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/ui/menusystem/ControlsMenu.h"
#include "fswth/ui/menusystem/DiscordMenu.h"
#include "fswth/ui/menusystem/DisplayMenu.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/OS.h"
#include "platform/discord_link.h"

namespace fswth {

[[maybe_unused]] static int g_CurrentAttract = -1;
// The original's two by turns, begun with either; the first one only with gore. Of those that there are
static int NextAttract(int current) {
    std::vector<int> films = files::GetAttractFilms();
    if (!g_defaultGore)
        std::erase(films, 1);
    if (films.empty())
        return 1;
    if (current == -1)
        return films[static_cast<size_t>(rand()) % films.size()] - 1;
    const auto next = std::find_if(films.begin(), films.end(), [&](int film) { return film - 1 > current; });
    return (next == films.end() ? films.front() : *next) - 1;
}
bool g_bCacheOnce = true;
emessagetype g_msgType = MESSAGETYPE_NONE;
CNetData g_EventData;
float g_XBCachingProgress;

namespace {

// Logical buttons, one of each for the four pads
constexpr int START_BUTTON = 0x16, SKIP_BUTTON = 0x1a, PAD_COUNT = 4;

constexpr int CACHE_TIME = 14000;
int iCacheTimeLeft;
unsigned int size0;

struct UpdateEntry {
    enetstate state;
    void (CStateUpdateXbox::*update)();
    TLegendType legend;
};

const UpdateEntry s_Updates[] = {
    {NETSTATE_THQLOGO, &CStateUpdateXbox::VideoUpdate, eNoLegend},
    {NETSTATE_PANDEMICLOGO, &CStateUpdateXbox::VideoUpdate, eNoLegend},
    {NETSTATE_PROFILECREATE, &CStateUpdateXbox::ProfileCreateUpdate, eYXAB},
    {NETSTATE_AUDIOOPTIONS, &CStateUpdateXbox::AudioOptionsUpdate, eYXB},
    {NETSTATE_VIDEOOPTIONS, &CStateUpdateXbox::VideoOptionsUpdate, eYXB},
    {NETSTATE_VIDEOOPTIONSRESOLUTION, &CStateUpdateXbox::DisplayOptionsUpdate, eYXB},
    {NETSTATE_VIDEOOPTIONSADVANCED, &CStateUpdateXbox::PictureOptionsUpdate, eYXB},
    {NETSTATE_RENDERINGOPTIONS, &CStateUpdateXbox::RenderingOptionsUpdate, eYXB},
    {NETSTATE_DETAILOPTIONS, &CStateUpdateXbox::DetailOptionsUpdate, eYXB},
    {NETSTATE_CONTROLLEROPTIONS, &CStateUpdateXbox::ControllerOptionsUpdate, eYXB},
    {NETSTATE_CONTROLLERSELECT, &CStateUpdateXbox::MoveBack, eBack},
    {NETSTATE_CONTROLLERSETUP, &CStateUpdateXbox::MoveBack, eAcceptAndBack},
    {NETSTATE_KEYMAPPINGBASIC, &CStateUpdateXbox::MoveBack, eXAB},
    {NETSTATE_CHEATS, &CStateUpdateXbox::CheatsUpdate, eYXAB},
    {NETSTATE_REPLAYNAMESELECTION, &CStateUpdateXbox::ReplayNameSelectionUpdate, eYXAB},
    {NETSTATE_CREATEACCOUNT, &CStateUpdateXbox::CreateAccountUpdate, eProceedAndBack},
    {NETSTATE_GAMESPY_LOGIN, &CStateUpdateXbox::AccountUpdate, eProceedAndBack},
    {NETSTATE_DISCORD, &CStateUpdateXbox::DiscordUpdate, eAcceptAndBack},
    {NETSTATE_CLOUDSAVE, &CStateUpdateXbox::CloudSaveUpdate, eBack},
    {NETSTATE_GAMESPY_REGISTRATION, &CStateUpdateXbox::AccountTextUpdate, eXAB},
    {NETSTATE_DOWNLOADABLECONTENT, &CStateUpdateXbox::DownloadableContentUpdate, eAcceptAndBack},
    {NETSTATE_CHOOSEACCOUNT, &CStateUpdateXbox::ChooseAccountUpdate, eXAB},
    {NETSTATE_PASSCODEENTRY, &CStateUpdateXbox::XboxPasscodeEntryUpdate, eNoLegend},
    {NETSTATE_PASSCODEINVALID, &CStateUpdateXbox::PasscodeInvalidUpdate, eAcceptAndBack},
    {NETSTATE_GAMENAMECREATE, &CStateUpdateXbox::MPGameNameCreateUpdate, eProceedAndBack},
    {NETSTATE_PLAYERSLIST, &CStateUpdateXbox::PlayerListUpdate, eNoLegend},
    {NETSTATE_FRIENDSLIST, &CStateUpdateXbox::FriendsListUpdate, eFriendsLegends},
    {NETSTATE_FRIENDSLISTEXIT, &CStateUpdateXbox::IdleUpdate, eNoLegend},
    {NETSTATE_FRIENDSACTION, &CStateUpdateXbox::FriendsActionUpdate, eProceedAndBack},
    {NETSTATE_FRIENDSREMOVECONFIRM, &CStateUpdateXbox::FriendsRemoveConfirmationUpdate, eProceedAndBack},
    {NETSTATE_FRIENDSBLOCKREQUEST, &CStateUpdateXbox::FriendsBlockRequestConfirmationUpdate, eProceedAndBack},
    {NETSTATE_CROSSINVITEDISCWARNING, &CStateUpdateXbox::CrossInviteDiscWarningUpdate, eProceedAndBack},
    {NETSTATE_CROSSINVITEDISCINSERT, &CStateUpdateXbox::MoveBack, eBack},
    {NETSTATE_RECENTPLAYERFEEDBACK, &CStateUpdateXbox::RecentPlayerFeedbackUpdate, eNoLegend},
    {NETSTATE_RECENTPLAYERFEEDBACKCONFIRM, &CStateUpdateXbox::RecentPlayerFeedbackConfirmationUpdate, eNoLegend},
    {NETSTATE_MESSAGEINBOX, &CStateUpdateXbox::MoveNext, eNoLegend},
    {NETSTATE_MESSAGERECEIVE, &CStateUpdateXbox::IdleUpdate, eNoLegend},
    {NETSTATE_MESSAGERECEIVEFAILED, &CStateUpdateXbox::MoveNext, eNoLegend},
    {NETSTATE_MESSAGEREPLAY, &CStateUpdateXbox::MessageReplayUpdate, eNoLegend},
    {NETSTATE_MESSAGEWRITESUMMARY, &CStateUpdateXbox::MsgSummaryWriteUpdate, eRecordBack},
    {NETSTATE_MESSAGERECORD, &CStateUpdateXbox::MessageRecordingUpdate, eProceedAndBack},
    {NETSTATE_MESSAGESEND, &CStateUpdateXbox::IdleUpdate, eNoLegend},
    {NETSTATE_MESSAGESENDFAILED, &CStateUpdateXbox::MoveNext, eNoLegend},
    {NETSTATE_MESSAGEATTACH, &CStateUpdateXbox::MessageAttachUpdate, eProceedAndBack},
    {NETSTATE_MESSAGERECORDER, &CStateUpdateXbox::MessageRecorderUpdate, eProceedAndBack},
    {NETSTATE_MESSAGEPOSTRECORD, &CStateUpdateXbox::MessagePostRecordingUpdate, eProceedAndBack},
    {NETSTATE_MESSAGEREPLAYER, &CStateUpdateXbox::MessageReplayerUpdate, eProceedAndBack},
    {NETSTATE_MESSAGEPLAYER, &CStateUpdateXbox::MessagePlayerUpdate, eProceedAndBack},
    {NETSTATE_MESSAGEFEEDBACK, &CStateUpdateXbox::MessageFeedbackUpdate, eProceedAndBack},
    {NETSTATE_MESSAGEFEEDBACKCONFIRM, &CStateUpdateXbox::MessageFeedbackConfirmUpdate, eProceedAndBack},
    {NETSTATE_JOINGAMEFROMINVITE, &CStateUpdateXbox::IdleUpdate, eNoLegend},
    {NETSTATE_XBCACHING, &CStateUpdateXbox::XBCachingUpdate, eNoLegend},
    {NETSTATE_XBSTARTMENU, &CStateUpdateXbox::XBStartMenuUpdate, eNoLegend},
    {NETSTATE_XBATTRACTMODE, &CStateUpdateXbox::VideoUpdate, eNoLegend},
    {NETSTATE_XBSILENTLOGIN, &CStateUpdateXbox::IdleUpdate, eNoLegend},
    {NETSTATE_XBRESTORELOGIN, &CStateUpdateXbox::IdleUpdate, eNoLegend},
    {NETSTATE_XBCONTROLLERLOST, &CStateUpdateXbox::XBControllerLostUpdate, eNoLegend},
    {NETSTATE_XBNETWORKCABLELOST, &CStateUpdateXbox::XBNetworkCableLostUpdate, eNoLegend},
    {NETSTATE_XBDUPLICATESIGNIN, &CStateUpdateXbox::XBDuplicateSignInUpdate, eNoLegend},
    {NETSTATE_XBCROSSINVITECHECK, &CStateUpdateXbox::XBCrossGameInviteCheckUpdate, eNoLegend},
    {NETSTATE_XBCROSSINVITEMSG, &CStateUpdateXbox::XBCrossGameInviteMsgUpdate, eAccept},
    {NETSTATE_XBDISKSPACECHECK, &CStateUpdateXbox::XBDiskSpaceCheckUpdate, eNoLegend},
    {NETSTATE_XBDISKSPACEWARNING, &CStateUpdateXbox::XBDiskSpaceWarningUpdate, eProceedAndBack},
    {NETSTATE_STARTUPSPACEWARNING, &CStateUpdateXbox::StartUpWarningUpdate, eAccept},
};

bool Query(CUIInputSystem::TEvents type) {
    return CMenuSystem::Get().QueryAndClearEvent(type, CMenuSystem::eNone);
}

// A or Start
bool Accept() {
    return Query(CUIInputSystem::eAction) || Query(CUIInputSystem::eStart);
}

// Back or B
bool Back() {
    return Query(CUIInputSystem::eBack) || Query(CUIInputSystem::eBButton);
}

CNetStateXbox &NetState() {
    return static_cast<CNetStateXbox &>(CNetState::Get());
}

uint32_t SelectedFriend() {
    return CNetService::Get().GetFriendIndex(globals._selectedFriendUserID);
}

const _XONLINE_FRIEND &Friend(uint32_t index) {
    return CLiveManager::Get().GetFriends()._friendsArray[std::min(index, 99u)];
}

unsigned int BytesToCache() {
    const CCacheManager &cache = CCacheManager::Get();
    return cache.GetSizeTotal() - cache.GetSizeDone();
}

// The console went to its dashboard to free disk space; here that is the way out to the desktop.
void LeaveForDiskSpace() {
    CApplicationManager::Get()._bAppQuit = true;
}

}  // namespace

CStateUpdateXbox::CStateUpdateXbox() {
    for (const UpdateEntry &entry : s_Updates) {
        _fnUpdate[entry.state] = {this, entry.update};
        _legends[entry.state] = entry.legend;
    }
}

bool CStateUpdateXbox::XBControllerLost() {
    static const enetstate IGNORED[] = {
        NETSTATE_XBCONTROLLERLOST, NETSTATE_SHELLLOAD, NETSTATE_SHELLLOADFADEOUT, NETSTATE_LEVELLOADING,
        NETSTATE_INTROMOVIE, NETSTATE_OUTROMOVIE, NETSTATE_GAMEFAILEDMOVIE, NETSTATE_THQLOGO, NETSTATE_PANDEMICLOGO,
        NETSTATE_BATTLEDRILLMOVIEPLAYER, NETSTATE_BONUSMOVIEPLAYER, NETSTATE_CONCEPTART, NETSTATE_SAVESAVING,
        NETSTATE_GAMESEARCH, NETSTATE_JOINGAMEFROMINVITE, NETSTATE_XBSILENTLOGIN, NETSTATE_XBRESTORELOGIN,
        NETSTATE_IDLE, NETSTATE_CREATINGMATCH,
    };
    const enetstate state = CNetState::Get()._Flow->_State;
    if (std::find(std::begin(IGNORED), std::end(IGNORED), state) != std::end(IGNORED))
        return false;
    if (!g_InputSysPort->IsControllerDisconnected())
        return false;
    if (state == NETSTATE_GAMELOBBY) {
        CNetState::Get().Update(NETSTATEEVENT_CANCEL, 0, nullptr);
        return false;
    }
    EnterInGameInterrupt(state, CMenuSystem::REQUEST_CONTROLLERLOST_MENU);
    _event = NETSTATEEVENT_INTERMEZZO;
    _branchID = 1;
    return true;
}

bool CStateUpdateXbox::XBNetworkCableLost() {
    return false;
}

bool CStateUpdateXbox::XBDuplicateSignIn() {
    return false;
}

// The movies of the start, of the wait on the title and of the bonus pages
void CStateUpdateXbox::VideoUpdate() {
    CBackGroundUI::SetBackGroundActive(false, false);
    const enetstate state = CNetState::Get()._Flow->_State;
    bool done = globals._bVideoDone;
    const bool canSkip =
            state == NETSTATE_PANDEMICLOGO ? CCacheManager::Get().IsDone(nullptr) : state != NETSTATE_THQLOGO;
    if (canSkip && !done)
        done = g_InputSysManager->_LogicalDigital._pData[SKIP_BUTTON]._bLogical;
    if (!done)
        return;
    globals._video.Cleanup();
    globals.SetVideoDone(true);
    g_InputSysManager->_PrimaryCaptureQueue.ResetFocus();
    _event = NETSTATEEVENT_OK;
    if (state == NETSTATE_XBATTRACTMODE)
        g_CurrentAttract = NextAttract(g_CurrentAttract);
    if (state == NETSTATE_XBATTRACTMODE || state == NETSTATE_BONUSMOVIEPLAYER
            || state == NETSTATE_BATTLEDRILLMOVIEPLAYER)
        CBackGroundUI::SetBackGroundActive(true, false);
    if (state == NETSTATE_PANDEMICLOGO) {
        _branchID = BytesToCache() < 0x500001;
        CBackGroundUI::SetBackGroundActive(true, false);
    }
}

void CStateUpdateXbox::XBCachingUpdate() {
    CCacheManager &cache = CCacheManager::Get();
    if (g_bCacheOnce) {
        iCacheTimeLeft = CACHE_TIME;
        size0 = BytesToCache();
        StartLoadingBar(true);
        g_bCacheOnce = false;
    }
    const int left = static_cast<int>(BytesToCache()), done = static_cast<int>(size0) - left;
    const int time = CACHE_TIME - iCacheTimeLeft;
    float progress = 0.0f;
    if (done > 0x400) {
        // MulDiv: rounded to the nearest number
        const int rest = std::min(iCacheTimeLeft, static_cast<int>((static_cast<int64_t>(left) * time + done / 2) / done));
        progress = static_cast<float>(time) * 100.0f / static_cast<float>(rest + time);
    }
    if (done <= 0x400 || progress > g_XBCachingProgress)
        g_XBCachingProgress = progress;
    cache.Update();
    if (iCacheTimeLeft > 0)
        iCacheTimeLeft -= ZeroTime::GetVisTime()._lCurrentStep;
    if (!cache.IsDone(nullptr) && iCacheTimeLeft > 0)
        return;
    _branchID = 0;
    _event = NETSTATEEVENT_OK;
    StopLoadingBar();
    for (int i = 0; i < PAD_COUNT; i++)
        g_InputSysManager->_LogicalDigital._pData[START_BUTTON + i]._bLogical = false;
}

// "Press START": the pad that does is the player's.
void CStateUpdateXbox::XBStartMenuUpdate() {
    g_pShellHandler.StartMusic();
    CBackGroundUI::SetBackGroundActive(true, false);
    if (g_CurrentAttract == -1)
        g_CurrentAttract = NextAttract(-1);
    ZeroStrT<64> movie;
    movie.Printf("%sVideo\\Attract%d.bik", g_DataPath, g_CurrentAttract + 1);
    globals._szMovieName = movie;
    for (int i = 0; i < PAD_COUNT; i++) {
        if (!g_InputSysManager->_LogicalDigital._pData[START_BUTTON + i]._bLogical)
            continue;
        g_InputSysPort->SetPrimaryPort(i);
        g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&CMenuSystem::Get()._AttractModeCapture);
        _branchID = XGetAutoLogonFlag() ? 0 : 1;
        _event = NETSTATEEVENT_OK;
        if (!g_pShellHandler.InitShell()) {
            uint32_t shortby = 0;
            CDiskSpaceManager::Get().HasStartUpSpace(shortby);
            globals.SetStartupSpaceWarning(shortby);
            _branchID = 3;
        }
    }
}

void CStateUpdateXbox::XBControllerLostUpdate() {
    if (g_InputSysPort->IsControllerDisconnected() || !Query(CUIInputSystem::eStart))
        return;
    ExitInGameInterrupt();
    _event = NETSTATEEVENT_OK;
}

void CStateUpdateXbox::XBNetworkCableLostUpdate() {
    if (!Accept() && !Query(CUIInputSystem::eBack))
        return;
    ExitInGameInterrupt();
    _event = NETSTATEEVENT_OK;
}

void CStateUpdateXbox::XBDuplicateSignInUpdate() {
    if (!Accept())
        Query(CUIInputSystem::eBack);
    _event = NETSTATEEVENT_OK;
}

void CStateUpdateXbox::XBCrossGameInviteCheckUpdate() {
    _branchID = !NetState()._bShowCrossGameInviteNotice;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdateXbox::XBCrossGameInviteMsgUpdate() {
    if (!Accept())
        return;
    if (_pCurrentMenu->GetSelectedControlIndex() != 0) {
        globals._bCrossGameInviteAccept = false;
        _event = NETSTATEEVENT_CANCEL;
        return;
    }
    globals._bCrossGameInviteAccept = true;
    _branchID = 0;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdateXbox::XBDiskSpaceCheckUpdate() {
    CProfileManager &profiles = CProfileManager::Get();
    CSettings &settings = CSettings::Get();
    uint32_t shortby;
    if (CDiskSpaceManager::Get().HasSpaceForProfile(shortby)) {
        _branchID = 0;
        if (profiles._bextraProfilesFound && !settings._bShownExcessProfilesMsg) {
            settings._bShownExcessProfilesMsg = true;
            _branchID = 3;
        }
        if (profiles._bGlobalSettingsCorrupt)
            _branchID = 1;
    } else {
        globals.SetDiskSpaceMessage(shortby);
        _branchID = 2;
    }
    _event = NETSTATEEVENT_OK;
}

void CStateUpdateXbox::XBDiskSpaceWarningUpdate() {
    if (Accept()) {
        CProfileManager &profiles = CProfileManager::Get();
        CSettings &settings = CSettings::Get();
        _branchID = 0;
        if (profiles._bextraProfilesFound && !settings._bShownExcessProfilesMsg) {
            settings._bShownExcessProfilesMsg = true;
            _branchID = 2;
        }
        if (g_pShellHandler._bShellRunning && profiles._bGlobalSettingsCorrupt)
            _branchID = 1;
        _event = NETSTATEEVENT_OK;
    }
    if (Back())
        LeaveForDiskSpace();
}

void CStateUpdateXbox::StartUpWarningUpdate() {
    if (Accept())
        LeaveForDiskSpace();
}

void CStateUpdateXbox::ProfileCreateUpdate() {
    CProfileManager &profiles = CProfileManager::Get();
    if (profiles._bAddNewProfileFlag) {
        profiles._bAddNewProfileFlag = false;
        if (profiles.ProfileExists()) {
            _branchID = 0;
        } else {
            profiles.AddNewProfile(false);
            _branchID = 1;
        }
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::ReplayNameSelectionUpdate() {
    CReplaySaveManager &replays = CReplaySaveManager::Get();
    if (replays._bReplaySavingFlag) {
        if (replays.ReplayExists()) {
            _branchID = 0;
        } else {
            replays._bReplaySavingFlag = false;
            _branchID = 1;
        }
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::CheatsUpdate() {
    if (CCheatCodeManager::Get().HaveCheatPending()) {
        _event = NETSTATEEVENT_OK;
        CCheatCodeManager::Get().ClearPendingCheat();
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::CreateAccountUpdate() {
    if (Accept())
        _event = NETSTATEEVENT_OK;
    else if (Back())
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdateXbox::ChooseAccountUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        _event = NETSTATEEVENT_OK;
        const auto &accounts = *static_cast<const CLiveAccounts *>(CNetState::Get()._Flow->_pData);
        if (selected == 0 || accounts._Users[selected - 1].hr != 0) {  // another one, or one without a key here
            account_menu::Start(selected == 0 ? "" : accounts._Users[selected - 1].szGamertag);
            _branchID = 0;
            return;
        }
        globals.SetCurrentUser(accounts._Users[selected - 1]);
        g_EventData._User = accounts._Users[selected - 1];
        globals.ClearPassword();
        CBackGroundUI::SetGamerTag(g_EventData._User.szGamertag);
        _pData = &g_EventData;
        _branchID = globals.IsPasswordNeeded() ? 2 : 1;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Query(CUIInputSystem::eDelete)) {
        // The port's own: off this device's list. It is signed in with its password again.
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        const auto &accounts = *static_cast<const CLiveAccounts *>(CNetState::Get()._Flow->_pData);
        if (selected > 0 && selected <= static_cast<int>(accounts._usersCount)) {
            live_service::Remove(static_cast<int>(accounts._Users[selected - 1].xuid.qwUserID));
            CLiveManager::Get().GetAccounts(true);
        }
    }
}

// The port's pages for an account's name and password
void CStateUpdateXbox::AccountUpdate() {
    using account_menu::Next;
    Next next = account_menu::Wait();
    if (Back()) {
        account_menu::Leave();
        _event = NETSTATEEVENT_CANCEL;
        return;
    }
    if (next == Next::Stay && Accept())
        next = account_menu::Choose(_pCurrentMenu->GetSelectedControlIndex());
    if (next != Next::Stay) {
        _event = NETSTATEEVENT_OK;
        _branchID = next == Next::Discord ? 2 : next == Next::Done ? 1 : 0;
    }
}

void CStateUpdateXbox::AccountTextUpdate() {
    if (account_menu::IsEntered()) {
        _event = NETSTATEEVENT_OK;
        _branchID = 0;
    } else if (Back()) {
        account_menu::Restore();
        _event = NETSTATEEVENT_CANCEL;
    } else if (Query(CUIInputSystem::eYButton)) {
        account_menu::ChangeCase();
    }
}

void CStateUpdateXbox::DiscordUpdate() {
    const int selected = _pCurrentMenu->GetSelectedControlIndex();
    if (Back() || (selected == discord_menu::BACK && Accept()))
        _event = NETSTATEEVENT_CANCEL;
    else if (selected == discord_menu::OPEN && Accept())
        fsw::discord::OpenLink();
}

void CStateUpdateXbox::CloudSaveUpdate() {
    using cloud_menu::Next;
    const bool bBack = Back(), bAccept = Accept();
    const Next next = cloud_menu::Update(bAccept, bBack, _pCurrentMenu->GetSelectedControlIndex());
    _legends[NETSTATE_CLOUDSAVE] = cloud_menu::GetLegend();
    if (next == Next::Stay)
        return;
    _event = next == Next::SignIn ? NETSTATEEVENT_OK : NETSTATEEVENT_CANCEL;
    _branchID = 0;
}

void CStateUpdateXbox::FriendsListUpdate() {
    const uint32_t count = CLiveManager::Get().GetFriends()._count;
    if (count) {
        const uint32_t selected = _pCurrentMenu->GetSelectedControlIndex();
        globals._selectedFriendIndex = selected;
        std::snprintf(globals._selectedFriend, sizeof globals._selectedFriend, "%s", Friend(selected).szGamertag);
        globals._selectedFriendUserID = CNetState::Get().GetFriendUserID(selected);
    }
    if (Accept()) {
        if (count) {
            NetState().SetRecipient(SelectedFriend());
            _event = NETSTATEEVENT_OK;
        } else {
            _event = NETSTATEEVENT_CANCEL;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (CNetState::Get()._Flow->_Intermezzo && Query(CUIInputSystem::eLeftTrigger)) {
        _branchID = 3;
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdateXbox::FriendsActionUpdate() {
    CNetService &service = CNetService::Get();
    CNetStateXbox &state = NetState();
    const uint32_t index = SelectedFriend();
    if (index == 0xffffffff) {
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
    }
    if (!Accept()) {
        if (Back()) {
            _branchID = 0;
            _event = NETSTATEEVENT_OK;
        }
        return;
    }
    _event = NETSTATEEVENT_OK;
    switch (_pCurrentMenu->GetSelectedControlIndex()) {
    case 0:
        service.WithdrawRequest(index);
        _branchID = 0;
        break;
    case 1:
        service.AcceptRequest(index);
        _branchID = 0;
        break;
    case 2:
        service.RejectRequest(index, false);
        _branchID = 0;
        break;
    case 3:
        _branchID = 8;
        break;
    case 4:
        if (state.IsCrossGameInvite(index)) {
            _branchID = 3;
            break;
        }
        state.AcceptGameInvite(index);
        _branchID = g_pShellHandler._bShellRunning && !state.IsMultiplayer() ? 6 : 2;
        break;
    case 5:
        state.DeclineGameInvite(index);
        _branchID = 0;
        break;
    case 6:
        if (state.IsCommunicatorInserted() && state.IsVoiceAllowed()) {
            g_msgType = MESSAGETYPE_GAMEINVITE;
            _branchID = 4;
            break;
        }
        service.SendGameInvite(SelectedFriend());
        _branchID = 0;
        break;
    case 7:
        state.WithdrawGameInvite(index);
        _branchID = 0;
        break;
    case 8:
        _branchID = 7;
        break;
    case 9:
        if (g_pShellHandler._bShellRunning)
            CCampaignManager::Get().InitLevelAnimations(0, 0, false);
        if (state.IsCrossGameInvite(index))
            _branchID = 3;
        else
            _branchID = !g_pShellHandler._bShellRunning || state.IsMultiplayer() ? 2 : 6;
        state.JoinFriendsGame(index);
        break;
    case 10:
        globals.SetFriendName(Friend(SelectedFriend()).szGamertag);
        _branchID = 5;
        break;
    default:
        _event = index == 0xffffffff ? NETSTATEEVENT_OK : NETSTATEEVENT_NONE;
        break;
    }
}

void CStateUpdateXbox::FriendsBlockRequestConfirmationUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _event = NETSTATEEVENT_CANCEL;
        } else if (selected == 1) {
            CNetService::Get().RejectRequest(SelectedFriend(), true);
            _event = NETSTATEEVENT_OK;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::FriendsRemoveConfirmationUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _event = NETSTATEEVENT_CANCEL;
        } else if (selected == 1) {
            CNetService::Get().RemoveFriend(SelectedFriend());
            _event = NETSTATEEVENT_OK;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::CrossInviteDiscWarningUpdate() {
    if (Accept()) {
        if (_pCurrentMenu->GetSelectedControlIndex() == 0) {
            NetState().AcceptGameInvite(SelectedFriend());
            _event = NETSTATEEVENT_OK;
        } else {
            _event = NETSTATEEVENT_CANCEL;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::MessageFeedbackUpdate() {
    if (Accept()) {
        if (_pCurrentMenu->GetSelectedControlIndex() == 0)
            _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::MessageFeedbackConfirmUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _event = NETSTATEEVENT_CANCEL;
        } else if (selected == 1) {
            CLiveManager::Get().SendFeedback(globals._selectedFriendUserID, XONLINE_FEEDBACK_NEG_MESSAGE_INAPPROPRIATE);
            _event = NETSTATEEVENT_OK;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::MessageAttachUpdate() {
    if (!NetState().IsCommunicatorInserted()) {
        _event = NETSTATEEVENT_CANCEL;
        return;
    }
    if (!Accept()) {
        if (Back())
            _event = NETSTATEEVENT_CANCEL;
        return;
    }
    if (_pCurrentMenu->GetSelectedControlIndex() != 1) {
        if (g_msgType == MESSAGETYPE_GAMEINVITE)
            globals.SetFriendName(Friend(SelectedFriend()).szGamertag);
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
        return;
    }
    if (g_msgType == MESSAGETYPE_GAMEINVITE) {
        CNetService::Get().SendGameInvite(SelectedFriend());
    } else if (g_msgType == MESSAGETYPE_FRIENDREQUEST) {
        CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
        CNetService::Get().AddFriend(recent._players[recent._currentIndex].GetUserID());
    }
    _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdateXbox::MessageRecorderUpdate() {
    if (!NetState().IsCommunicatorInserted())
        _event = NETSTATEEVENT_CANCEL;
    else if (Accept())
        _event = _pCurrentMenu->GetSelectedControlIndex() == 0 ? NETSTATEEVENT_OK : NETSTATEEVENT_NONE;
    else if (Back())
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdateXbox::MessageRecordingUpdate() {
    if (!NetState().IsCommunicatorInserted())
        _event = NETSTATEEVENT_CANCEL;
    else if (Accept())
        _event = _pCurrentMenu->GetSelectedControlIndex() == 0 ? NETSTATEEVENT_OK : NETSTATEEVENT_NONE;
    else if (Back())
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdateXbox::MessagePostRecordingUpdate() {
    if (!NetState().IsCommunicatorInserted()) {
        _event = NETSTATEEVENT_CANCEL;
        return;
    }
    if (!Accept()) {
        if (Back())
            _event = NETSTATEEVENT_CANCEL;
        return;
    }
    switch (_pCurrentMenu->GetSelectedControlIndex()) {
    case 0:
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
        break;
    case 1:
        _branchID = 2;
        _event = NETSTATEEVENT_OK;
        break;
    case 2:
        _branchID = 0;
        NetState().SetRecipient(SelectedFriend());
        NetState().SetMessage(g_msgType, u"", 1);
        _event = NETSTATEEVENT_OK;
        break;
    case 3:
        _event = NETSTATEEVENT_CANCEL;
        break;
    default:
        break;
    }
}

void CStateUpdateXbox::MessageReplayUpdate() {
    if (NetState().IsCommunicatorInserted())
        MoveNextAndBack();
    else
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdateXbox::MessageReplayerUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected != 0 && selected != 1)
            return;
        _branchID = selected;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::MessagePlayerUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected != 0 && selected != 1)
            return;
        _branchID = selected;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::RecentPlayerFeedbackUpdate() {
    if (!_pCurrentMenu)
        return;
    if (Accept()) {
        CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        recent._currentFeedback = static_cast<CUIRecentPlayerManager::TFeedback>(selected);
        _event = NETSTATEEVENT_OK;
        // Praise goes out at once, a complaint is asked about first.
        if (selected != CUIRecentPlayerManager::eGreatSession && selected != CUIRecentPlayerManager::eGoodAttitude) {
            _branchID = 1;
            return;
        }
        _branchID = 0;
        CLiveManager::Get().SendFeedback(recent._players[recent._currentIndex].GetUserID(),
                selected == CUIRecentPlayerManager::eGreatSession ? XONLINE_FEEDBACK_POS_SESSION
                                                                  : XONLINE_FEEDBACK_POS_ATTITUDE);
    } else if (Back()) {
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdateXbox::RecentPlayerFeedbackConfirmationUpdate() {
    if (!Accept()) {
        if (Back())
            _event = NETSTATEEVENT_CANCEL;
        return;
    }
    const int selected = _pCurrentMenu->GetSelectedControlIndex();
    if (selected == 0)
        _event = NETSTATEEVENT_CANCEL;
    if (selected != 1)
        return;
    _event = NETSTATEEVENT_OK;
    CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    XONLINE_FEEDBACK_TYPE feedback;
    switch (recent._currentFeedback) {
    case CUIRecentPlayerManager::eBadName:
        feedback = XONLINE_FEEDBACK_NEG_NICKNAME;
        break;
    case CUIRecentPlayerManager::eCursing:
        feedback = XONLINE_FEEDBACK_NEG_LEWDNESS;
        break;
    case CUIRecentPlayerManager::eScreaming:
        feedback = XONLINE_FEEDBACK_NEG_SCREAMING;
        break;
    case CUIRecentPlayerManager::eCheating:
        feedback = XONLINE_FEEDBACK_NEG_GAMEPLAY;
        break;
    case CUIRecentPlayerManager::eThreat:
        feedback = XONLINE_FEEDBACK_NEG_HARASSMENT;
        break;
    default:
        return;
    }
    NetState().SendFeedback(recent._players[recent._currentIndex].GetUserID(), feedback);
}

void CStateUpdateXbox::PlayerListUpdate() {
    if (Back() || Accept()) {
        _event = NETSTATEEVENT_OK;
    } else if (CNetState::Get()._Flow->_Intermezzo) {
        if (Query(CUIInputSystem::eLeft)) {
            _branchID = 3;
            _event = NETSTATEEVENT_OK;
        } else if (Query(CUIInputSystem::eRight)) {
            _branchID = 2;
            _event = NETSTATEEVENT_OK;
        }
    }
}

void CStateUpdateXbox::XboxPasscodeEntryUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _branchID = 0;
            _event = NETSTATEEVENT_OK;
        } else if (selected == 1) {
            _event = NETSTATEEVENT_CANCEL;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::PasscodeInvalidUpdate() {
    CBackGroundUI::SetShowSilentLoginFailedMsg(true);
    MoveNextAndBack();
}

void CStateUpdateXbox::MsgSummaryWriteUpdate() {
    if (globals._bMessageSend) {
        globals._bMessageSend = false;
        NetState().SetRecipient(SelectedFriend());
        NetState().SetMessage(g_msgType, globals._msgSummary, 1);
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Query(CUIInputSystem::eDelete)) {
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
    } else if (Query(CUIInputSystem::eYButton)) {
        _branchID = 2;
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdateXbox::MPGameNameCreateUpdate() {
    if (globals._bCreateServer) {
        globals._bCreateServer = false;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdateXbox::VideoOptionsUpdate() {
    CUIVideoSettings &settings = CUIVideoSettings::Get();
    if (Query(CUIInputSystem::eDelete)) {
        settings.RestoreDefault();
    } else if (Back()) {
        CProfileManager::Get().SetVideoOptions(settings._videoOptions);
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

// The port's page (DisplayMenu.cpp)
void CStateUpdateXbox::DisplayOptionsUpdate() {
    if (PageBehind(DisplayPage::Window, _pCurrentMenu->GetSelectedControlIndex()) && Accept()) {
        LeaveDisplayMenu();
        _event = NETSTATEEVENT_OK;
    } else if (Query(CUIInputSystem::eDelete)) {
        RestoreDisplayDefaults();
    } else if (Back()) {
        LeaveDisplayMenu();
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::PictureOptionsUpdate() {
    const int page = PageBehind(DisplayPage::Picture, _pCurrentMenu->GetSelectedControlIndex());
    if (page && Accept()) {
        LeaveDisplayMenu();
        _branchID = page - 1;
        _event = NETSTATEEVENT_OK;
    } else if (Query(CUIInputSystem::eDelete)) {
        RestorePictureDefaults();
    } else if (Back()) {
        LeaveDisplayMenu();
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::RenderingOptionsUpdate() {
    if (Query(CUIInputSystem::eDelete)) {
        RestoreRenderingDefaults();
    } else if (Back()) {
        LeaveDisplayMenu();
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::DetailOptionsUpdate() {
    if (Query(CUIInputSystem::eDelete)) {
        RestoreDetailDefaults();
    } else if (Back()) {
        LeaveDisplayMenu();
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::AudioOptionsUpdate() {
    CUIAudioSettings &settings = CUIAudioSettings::Get();
    if (Query(CUIInputSystem::eDelete)) {
        settings.RestoreDefault();
    } else if (Back()) {
        CProfileManager::Get().SetAudioOptions(settings._audioOptions);
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::ControllerOptionsUpdate() {
    CUIControllerSettings &settings = CUIControllerSettings::Get();
    // The port's pages (ControlsMenu.cpp): what the controls do, the keys, the buttons
    static constexpr int BRANCHES[] = {0, 3, 1};
    if (const int selected = _pCurrentMenu->GetSelectedControlIndex();
            selected >= 0 && selected < static_cast<int>(std::size(BRANCHES)) && Accept()) {
        _branchID = BRANCHES[selected];
        _event = NETSTATEEVENT_OK;
    } else if (Query(CUIInputSystem::eDelete)) {
        settings.RestoreDefault(CUIControllerSettings::eControllerSetupUI);
        controls_menu::RestoreDefaults();
    } else if (Back()) {
        settings.SaveChanges();
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdateXbox::DownloadableContentUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0)
            _event = NETSTATEEVENT_OK;
        else if (selected == 1)
            _event = NETSTATEEVENT_CANCEL;
    } else if (Back()) {
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdateXbox::LiveMenuUpdate() {
    UNPORTED("CStateUpdateXbox::LiveMenuUpdate");  // inlined
}

void CStateUpdateXbox::ControllerLostUpdate() {
    UNPORTED("CStateUpdateXbox::ControllerLostUpdate");  // inlined
}

void CStateUpdateXbox::NetworkCableLostUpdate() {
    UNPORTED("CStateUpdateXbox::NetworkCableLostUpdate");  // inlined
}

void CStateUpdateXbox::XboxDuplicateSignInUpdate() {
    UNPORTED("CStateUpdateXbox::XboxDuplicateSignInUpdate");  // inlined
}

void CStateUpdateXbox::XBOptionsUpdate() {
    UNPORTED("CStateUpdateXbox::XBOptionsUpdate");  // inlined
}

CStateUpdateXbox::~CStateUpdateXbox() = default;

}  // namespace fswth
