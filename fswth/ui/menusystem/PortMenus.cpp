#include "fswth/ui/menusystem/PortMenus.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/network/ad_hoc.h"
#include "fswth/network/CNetHandshake.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetStateFlow.h"
#include "fswth/runtime/settings.h"
#include "fswth/runtime/xhv.h"
#include "fswth/ui/menusystem/AccountMenu.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/ui/menusystem/ControlsMenu.h"
#include "fswth/ui/menusystem/DiscordMenu.h"
#include "fswth/ui/menusystem/DisplayMenu.h"
#include "fswth/ui/menusystem/HostGameMenu.h"
#include "fswth/ui/menusystem/LeaderboardMenu.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "fswth/ui/menusystem/NewsTicker.h"
#include "fswth/ui/menusystem/SplitScreenMenu.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/menusystem/UpdateFunctionRepository.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

CUIMenu *FindMenu(CRC name) {
    for (auto it = CUIMenuManager::Get()._Menus.GetHead(); it; ++it)
        if ((*it)->_nameCRC == name)
            return *it;
    return nullptr;
}

static void SetTexts(CUIControl *pControl, CRC key) {
    if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl))
        pText->SetKeyCRC(key);
    for (auto it = pControl->_ControlList.GetHead(); it; ++it)
        SetTexts(*it, key);
}

// Multiplayer: online | LAN | split screen, or the handhelds near by: a handheld's screen is too small for more than one.
static void AddThirdWay() {
    CUIMenu *pMenu = FindMenu(CRC("MultiplayerUI"));
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    if (!pList || pList->_ControlList.count != 2)
        return;
    CUIControl *pItem = new CUIControl;
    pList->GetChild(1)->Duplicate(pItem);
    SetTexts(pItem, ad_hoc::IsAvailable() ? CRC("ui.port.adhoc.heading") : CRC("ui.shell.multiplayer.splitscreen"));
    pItem->SetNameCRC(ad_hoc::IsAvailable() ? CRC("AdHoc") : CRC("SplitScreen"));
    pList->AddChild(pItem);
    for (int i = 0; i < 3; i++) {
        ZeroVector3 pos = pList->GetChild(i)->GetPosition();
        pos.x = static_cast<float>(i - 1) * 160.0f;
        pList->GetChild(i)->SetPosition(pos);
    }
}

namespace port_menus {

CUIControl *Copy(CUIControl *pFrom, CUIControl *pTo) {
    pFrom->Duplicate(pTo);
    return pTo;
}

void Drop(CUIControl *pParent, CUIControl *pChild) {
    pParent->RemoveChild(pChild);
    delete pChild;
}

void Place(CUIControl *pControl, float x, float y) {
    ZeroVector3 pos(x, y, 0.0f);
    pControl->SetPosition(pos);
}

CUIStaticTextControl *AsText(CUIControl *pControl) {
    return static_cast<CUIStaticTextControl *>(pControl);
}

// Label and value of an entry, left and right of the middle
constexpr float LABEL_X = -20.0f, VALUE_X = 0.0f, VALUE_WIDTH = 210.0f, ROW = 30.0f;

// The copies have their check boxes and selectors on different pages: the first entry whose second part is one
static CUIControl *FindEntry(std::initializer_list<CRC> pages, bool (*isIt)(CUIControl *)) {
    const auto look = [isIt](CUIMenu *pMenu) -> CUIControl * {
        CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
        for (int i = 0; pList && i < pList->_ControlList.count; i++) {
            CUIControl *pItem = pList->GetChild(i);
            if (pItem->GetType() == 0 && pItem->_ControlList.count == 2 && pItem->GetChild(0)->GetType() == 1 && isIt(pItem->GetChild(1)))
                return pItem;
        }
        return nullptr;
    };
    for (const CRC page : pages)
        if (CUIControl *pItem = look(FindMenu(page)))
            return pItem;
    for (auto it = CUIMenuManager::Get()._Menus.GetHead(); it; ++it)
        if (CUIControl *pItem = look(*it))
            return pItem;
    return nullptr;
}

static bool IsPicture(CUIControl *pControl, const char *texture) {
    return pControl->GetType() == 2 && static_cast<CUIImageControl *>(pControl)->GetTextureCRC() == CRC(texture);
}

static CUIControl *GetCheckBox() {
    return FindEntry({CRC("VideoOptionsUI")}, [](CUIControl *pBox) {
        return pBox->_ControlList.count == 3 && IsPicture(pBox->GetChild(2), "SHL_CHECKBOX_CHECK");
    });
}

static CUIControl *GetSelector() {
    return FindEntry({CRC("ControllerOptionsUI"), CRC("VideoOptionsUI")}, [](CUIControl *pValue) {
        return pValue->_ControlList.count >= 3 && IsPicture(pValue->GetChild(0), "SHL_SELECTOR_TriangleLeft") &&
               pValue->GetChild(2)->GetType() == 1;
    });
}

CUIMenu *MakePage(CRC name, CRC heading, bool bPanel) {
    CUIMenu *pVideo = FindMenu(CRC("VideoOptionsUI")), *pDifficulty = FindMenu(CRC("DifficultyUI"));
    if (!pVideo || !GetCheckBox() || !GetSelector())
        return nullptr;
    auto *pMenu = new CUIMenu;
    pVideo->Duplicate(pMenu);
    pMenu->SetNameCRC(name);
    CUIControl *pBack = pMenu->GetChild(0);
    AsText(pBack->GetChild(0))->SetKeyCRC(heading);
    while (pBack->_ControlList.count > 1)
        Drop(pBack, pBack->GetChild(1));
    // Dark behind the entries; a mission's menus are without that page
    if (CUIControl *pDifficultyBack = bPanel && pDifficulty ? pDifficulty->GetChild(0) : nullptr) {
        CUIControl *pPanel = Copy(pDifficultyBack->GetChild(1), new CUIImageControl);
        pPanel->SetWidth(440.0f);
        pBack->AddChild(pPanel);
    }
    CUIMenuItemList *pList = pMenu->GetMenuItemList();
    pList->RemoveAllChildren();
    pList->SetChildOffset(ROW);
    Place(pList, 305.0f, 115.0f);
    pList->SetSelectedItem(0);
    pList->SetItemPlacementForScroll(false);
    return pMenu;
}

static CUIControl *MakeItem(CRC name, CRC label) {
    CUIControl *pItem = Copy(GetCheckBox(), new CUIControl);
    pItem->SetNameCRC(name);
    CUIStaticTextControl *pLabel = AsText(pItem->GetChild(0));
    pLabel->SetKeyCRC(label);
    Place(pLabel, LABEL_X, 0.0f);
    Place(pItem->GetChild(1), VALUE_X, 0.0f);
    return pItem;
}

CUIControl *MakeCheckBox(CRC name, CRC label, bool (*checked)(unsigned int, CUIControl *), Update update) {
    CUIControl *pItem = MakeItem(name, label);
    pItem->GetChild(1)->GetChild(2)->SetVisibleCallback(checked);
    pItem->GetChild(1)->SetUpdateCallback(update);
    return pItem;
}

CUIControl *MakeSelector(CRC name, CRC label, Text text, Update update) {
    CUIControl *pItem = MakeItem(name, label);
    Drop(pItem, pItem->GetChild(1));
    CUIControl *pValue = Copy(GetSelector()->GetChild(1), new CUIControl);  // left arrow, right arrow, two texts
    while (pValue->_ControlList.count > 3)
        Drop(pValue, pValue->GetChild(3));
    CUIStaticTextControl *pText = AsText(pValue->GetChild(2));
    pText->SetVisibleCRC(CRC("none"));
    pText->SetTextCallback(text);
    pText->SetHorizJustification(0);
    Place(pText, VALUE_WIDTH / 2 + 10.0f, 0.0f);  // the arrows stand right of their places
    Place(pValue->GetChild(0), 0.0f, 0.0f);
    Place(pValue->GetChild(1), VALUE_WIDTH, 0.0f);
    pItem->AddChild(pValue);
    Place(pValue, VALUE_X, 0.0f);
    pValue->SetUpdateCallback(update);
    return pItem;
}

CUIControl *MakeEntry(CRC name, CRC label) {
    CUIControl *pItem = MakeItem(name, label);
    Drop(pItem, pItem->GetChild(1));
    return pItem;
}

CUIStaticTextControl *MakeText(CRC key) {
    auto *pText = AsText(Copy(GetCheckBox()->GetChild(0), new CUIStaticTextControl));
    pText->SetKeyCRC(key);
    return pText;
}

}  // namespace port_menus

static std::u16string WithValue(CRC text, const std::u16string &value) {
    std::u16string sentence = LocationGetString(text);
    if (const size_t at = sentence.find(u"%1"); at != std::u16string::npos)
        sentence.replace(at, 2, value);
    return sentence;
}

// A profile that is there and can't be read now: once more, another one, or on without saving
static const wchar *UnreadText(CRC) {
    static std::u16string text;
    text = WithValue("ui.port.unread.profile", CProfileManager::Get()._unreadProfile.GetString());
    return text.c_str();
}

static void AddUnread() {
    using namespace port_menus;
    CUIMenu *pMenu = MakePage(CRC("ProfileUnreadUI"), CRC("ui.shell.mainmenu.profiles"));
    if (!pMenu)
        return;
    CUIStaticTextControl *pText = MakeText(CRC("text"));
    pText->SetTextCallback(UnreadText);
    pText->SetTextWrapFlag(true);
    pText->SetMaxPixelsOnALine(400);
    pText->SetHorizJustification(0);
    Place(pText, 320.0f, 130.0f);
    pMenu->AddChild(pText);
    CUIMenuItemList *pList = pMenu->GetMenuItemList();
    Place(pList, 320.0f, 222.0f);
    for (CUIControl *pEntry : {MakeEntry(CRC("Retry"), CRC("ui.globals.commands.retry")), MakeEntry(CRC("Play"), CRC("ui.port.unread.play"))}) {
        AsText(pEntry->GetChild(0))->SetHorizJustification(0);
        Place(pEntry->GetChild(0), 0.0f, 0.0f);
        pList->AddChild(pEntry);
    }
    pList->SetUpdateCallback(DestructiveActionUpdate);  // the first entry whenever it opens
    CUIMenuManager::Get().AddMenu(pMenu);
}

// Several players: whose the menu is that stops the game for all
static bool HasOwner(unsigned int, CUIControl *) {
    return local_players::Count() > 1;
}

static const wchar *OwnerText(CRC) {
    return split_screen_menu::GetName(static_cast<size_t>(mission_shells::GetOwner()));
}

// The page of a profile that can't be read is also the one that names the files of a good profile that were left out.
static const wchar *CorruptText(CRC) {
    static constexpr size_t SENTENCES = 2;
    const std::vector<LeftOutFile> files = CProfileManager::GetLeftOut();
    if (CProfileManager::Get()._bCurrentProfileCorrupt || files.empty())
        return LocationGetString("ui.shell.profilecorrupt.profilesettingscorrupt");
    static std::u16string text;
    text.clear();
    for (size_t i = 0; i < files.size() && i < SENTENCES; i++)
        text += WithValue(files[i].what, files[i].name.GetString()) + u" ";
    if (files.size() > SENTENCES) {
        const std::string count = std::to_string(files.size() - SENTENCES);
        text += WithValue("ui.port.leftout.more", {count.begin(), count.end()}) + u" ";
    }
    text += LocationGetString("ui.port.leftout.rest");
    return text.c_str();
}

static void AddCorruptText(CUIControl *pControl) {
    if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl);
            pText && pText->GetKeyCRC() == CRC("ui.shell.profilecorrupt.profilesettingscorrupt"))
        pText->SetTextCallback(CorruptText);
    for (auto it = pControl->_ControlList.GetHead(); it; ++it)
        AddCorruptText(*it);
}

static void AddOwner(CRC menu) {
    CUIMenu *pMenu = FindMenu(menu);
    if (!pMenu)
        return;
    CUIStaticTextControl *pText = port_menus::MakeText(CRC("text"));
    pText->SetTextCallback(OwnerText);
    pText->SetVisibleCallback(HasOwner);
    pText->SetVisibleFlag(1);
    pText->SetHorizJustification(0);
    port_menus::Place(pText, 320.0f, 48.0f);
    pMenu->AddChild(pText);
}

// The voices of the other players, on the page of the volumes and in the place of the headset's switch (in the ear or
// through the television): a computer's sound goes one way.
static const wchar *VoiceModeText() {
    switch (voice_chat::GetMode()) {
    case voice_chat::Mode::OpenMicrophone: return LocationGetString("ui.port.voice.open");
    case voice_chat::Mode::PushToTalk: return LocationGetString("ui.port.voice.talk");
    default: return LocationGetString("ui.port.voice.off");
    }
}

static const wchar *VoiceValue(CRC) {
    static std::u16string text;
    text = VoiceModeText();
    if (const size_t at = text.find(u"%1"); at != std::u16string::npos) {
        const std::string &key = voice_chat::GetTalkKey();
        text.replace(at, 2, std::u16string(key.begin(), key.end()));
    }
    return text.c_str();
}

static void SetVoice(voice_chat::Mode mode) {
    voice_chat::SetMode(mode);
    SaveSettings();
}

void SwitchVoice() {
    static voice_chat::Mode s_Before = voice_chat::Mode::OpenMicrophone;
    const voice_chat::Mode mode = voice_chat::GetMode();
    if (mode != voice_chat::Mode::Off)
        s_Before = mode;
    SetVoice(mode == voice_chat::Mode::Off ? s_Before : voice_chat::Mode::Off);
}

static bool IsVoiceOn(unsigned int, CUIControl *) {
    return voice_chat::GetMode() != voice_chat::Mode::Off;
}

static void VoiceUpdate(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (!bSelected)
        return;
    CUIInputSystem &input = CUIInputSystem::Get();
    if (const int step = input.QueryAndClearEvent(CUIInputSystem::eRight) - input.QueryAndClearEvent(CUIInputSystem::eLeft))
        SetVoice(static_cast<voice_chat::Mode>((static_cast<int>(voice_chat::GetMode()) + 3 + step) % 3));
}

static void AddVoice() {
    using namespace port_menus;
    CUIMenu *pAudio = FindMenu(CRC("AudioOptionsUI")), *pOptions = FindMenu(CRC("MPOptionsUI"));
    if (!voice_chat::IsAvailable() || !pAudio || !pOptions || !GetCheckBox() || !GetSelector())
        return;
    CUIMenuItemList *pList = pAudio->GetMenuItemList();
    CUIControl *pVoice = MakeSelector(CRC("VoiceChat"), CRC("ui.port.voice.chat"), VoiceValue, VoiceUpdate);
    Place(pVoice, 154.0f, 50.0f);  // the free place of the right column, which is narrower than a page of its own
    CUIControl *pFirst = pList->GetChild(0), *pLast = pList->GetChild(pList->_ControlList.count - 1);
    if (pFirst != pLast && pFirst->GetXPosition() == pLast->GetXPosition()) {  // the PC has them in one column
        Place(pVoice, pLast->GetXPosition(), pLast->GetYPosition() + 25.0f);
        CUIControl *pLabel = pVoice->GetChild(0);
        pLabel->SetHorizJustification(pLast->GetChild(0)->GetHorizJustification());
        pLabel->SetPosition(pLast->GetChild(0)->GetPosition());
        pVoice->GetChild(1)->SetPosition(pLast->GetChild(1)->GetPosition());
    }
    CUIControl *pValue = pVoice->GetChild(1);
    Place(pValue->GetChild(1), 170.0f, 0.0f);
    Place(pValue->GetChild(2), 95.0f, 0.0f);
    pList->AddChild(pVoice);
    pList->_itemsInColumn = std::max(pList->_itemsInColumn, pList->_ControlList.count);
    CUIControl *pSwitch = pOptions->GetMenuItemList()->GetChild(3);
    if (!pSwitch || pSwitch->_ControlList.count < 2)  // the PS2 hasn't the switch
        return;
    AsText(pSwitch->GetChild(0))->SetKeyCRC(CRC("ui.port.voice.chat"));
    pSwitch->GetChild(1)->GetChild(2)->SetVisibleCallback(IsVoiceOn);
}

static const wchar *OutdatedText(CRC) {
    static wchar text[256];
    str::Copy(text, news_ticker::UpdateRequired().c_str(), 256);
    return text;
}

// Why the chosen game could not be joined; the original only said that it could not.
static void JoinDeniedUpdate(unsigned int, CUIControl *pControl, bool, unsigned int times) {
    if (times != 0)
        return;
    const auto key = [] {
        switch (CNetManager::Get()._denied) {
        case CNetHandshakeDenyJoin::FULL: return "ui.port.net.denied.full";
        case CNetHandshakeDenyJoin::LOCKED: return "ui.port.net.denied.locked";
        case CNetHandshakeDenyJoin::RUNNING: {
            CCampaignManager &campaigns = CCampaignManager::Get();
            const bool bVersus = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(CNetManager::Get()._game._crcLevel))._bMultiplayer;
            return bVersus ? "ui.port.net.denied.round" : "ui.port.net.denied.running";
        }
        case CNetHandshakeDenyJoin::OTHER_VERSION: return "ui.port.net.denied.version";
        case CNetHandshakeDenyJoin::BANNED: return "ui.port.net.denied.banned";
        case CNetHandshakeDenyJoin::OTHER_CONTENT: return "ui.port.net.denied.content";
        default: return "ui.port.net.denied.noanswer";
        }
    };
    CUIStaticTextControl *const pText = port_menus::AsText(pControl);
    const bool bOutdated = CNetManager::Get()._denied == CNetHandshakeDenyJoin::OUTDATED;
    pText->SetTextCallback(bOutdated ? OutdatedText : nullptr);
    if (!bOutdated)
        pText->SetKeyCRC(CRC(key()));
}

// "Unable to join the selected game", which a game that couldn't be hosted wasn't
static bool IsNotOutdated(unsigned int, CUIControl *) {
    return CNetManager::Get()._denied != CNetHandshakeDenyJoin::OUTDATED;
}

static void AddJoinDenied() {
    CUIMenu *pMenu = FindMenu(CRC("MPJoinDeniedUI"));
    if (!pMenu)
        return;
    CUIControl *const pPicture = pMenu->GetChild(0);
    if (CUIControl *const pOwn = pPicture ? pPicture->GetChild(0) : nullptr) {
        pOwn->SetVisibleCallback(IsNotOutdated);
        pOwn->SetVisibleFlag(1);
    }
    CUIStaticTextControl *pText = port_menus::MakeText(CRC("text"));
    pText->SetUpdateCallback(JoinDeniedUpdate);
    pText->SetTextWrapFlag(true);
    pText->SetMaxPixelsOnALine(420);
    pText->SetHorizJustification(0);
    port_menus::Place(pText, 320.0f, 352.0f);
    pMenu->AddChild(pText);
}

CRC GetRefusal() {
    switch (CLoadSaveManager::s_Last) {
    case CLoadSaveManager::OLDER: return CRC("ui.port.save.older");
    case CLoadSaveManager::NEWER: return CRC("ui.port.save.newer");
    case CLoadSaveManager::UNREADABLE: return CRC("ui.port.unread.file");
    default: return CRC("ui.shell.savecorrupt.heading");
    }
}

static const wchar *RefusalText(CRC) {
    return LocationGetString(GetRefusal());
}

static const wchar *ReplayRefusalText(CRC) {
    const bool bUnread = CLoadSaveManager::s_Last == CLoadSaveManager::UNREADABLE;
    return LocationGetString(bUnread ? CRC("ui.port.unread.file") : CRC("ui.shell.replaycorrupt.heading"));
}

// Also the page for a level that can't be loaded, by its damaged data or for want of memory
static const wchar *LevelFailureText(CRC) {
    const uint16_t at = CNetState::Get()._Flow->_CurrentAddress;
    const bool bMemory = (at == ADDRESS_LEVEL_FAILED || at == ADDRESS_NET_LEVEL_FAILED) && GetLevelFailure() == LevelFailure::MEMORY;
    return LocationGetString(bMemory ? CRC("ui.port.level.memory") : CRC("ui.shell.downloadablemenus.levelcorrupt"));
}

static void SetText(CUIControl *pControl, CRC key, port_menus::Text text) {
    if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl); pText && pText->GetKeyCRC() == key)
        pText->SetTextCallback(text);
    for (auto it = pControl->_ControlList.GetHead(); it; ++it)
        SetText(*it, key, text);
}

// Why a save or a level can't be loaded: the original has the one line for all.
static void AddRefusal() {
    if (CUIMenu *pMenu = FindMenu(CRC("SaveCorruptMsgUI")))
        SetText(pMenu, CRC("ui.shell.savecorrupt.heading"), RefusalText);
    if (CUIMenu *pMenu = FindMenu(CRC("ReplayCorruptMsgUI")))
        SetText(pMenu, CRC("ui.shell.replaycorrupt.heading"), ReplayRefusalText);
    if (CUIMenu *pMenu = FindMenu(CRC("DownloadedLevelCorruptUI")))
        SetText(pMenu, CRC("ui.shell.downloadablemenus.levelcorrupt"), LevelFailureText);
}

// The main menu's data has the battle drills, which only the console shows there, before the PC's QUIT on the same place.
// With an entry that is never seen between them, Down stopped above QUIT: only Right on MULTIPLAYER came to it, or the mouse.
static void PutQuitInReach() {
    CUIMenu *pMain = FindMenu(CRC("MainMenuUI"));
    CUIMenuItemList *pList = pMain ? pMain->GetMenuItemList() : nullptr;
    for (int i = 0; pList && i + 1 < pList->_ControlList.count; i++)
        if (CUIControl *pDrills = pList->GetChild(i); pDrills->_nameCRC == CRC("BATTLEDRILLS")) {
            pList->_ControlList.Remove(pDrills);
            pList->_ControlList.Append(pDrills);
            break;
        }
}

// The page of the games on the local network has columns of three lines: with that, Down ended at the third game.
static void PutGamesInOneColumn() {
    if (CUIMenu *pMenu = FindMenu(CRC("MPLANGameUI")))
        if (CUIMenuItemList *pList = pMenu->GetMenuItemList())
            pList->SetItemPlacementForScroll(false);
}

// The page of the films has one column of 16 lines, the game 18 films: with all of them unlocked the last two could not be
// chosen.
static void AddFilmLines() {
    CUIMenu *pMenu = FindMenu(CRC("BonusMoviesUI"));
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    const int most = static_cast<int>(std::size(CUIGlobals::Get()._bonusMovies));
    for (int i = pList ? pList->_ControlList.count : most; i > 0 && i < most; i++) {
        CUIControl *pItem = new CUIControl;
        pList->GetChild(i - 1)->Duplicate(pItem);
        pItem->SetSelected(false, 0, 0);
        if (auto *pText = dynamic_cast<CUIVariableTextControl *>(pItem->GetChild(0)))
            pText->SetDataKey(CRC(("BonusMovieName" + std::to_string(i + 1)).c_str()));
        pList->AddChild(pItem);
    }
    if (pList)
        pList->SetItemPlacementForScroll(false);
}

// The games near by are on the pages of LAN games; the system's own page stands over the first of these two.
static const wchar *GamesHeading(CRC) {
    return LocationGetString(ad_hoc::GetState() == ad_hoc::State::ON ? "ui.port.adhoc.heading" : "ui.shell.langames.heading");
}

static void SetGamesHeading(CUIControl *pControl) {
    if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl); pText && pText->GetKeyCRC() == CRC("ui.shell.langames.heading"))
        pText->SetTextCallback(GamesHeading);
    for (auto it = pControl->_ControlList.GetHead(); it; ++it)
        SetGamesHeading(*it);
}

// A page that only says something
static void AddMessage(CRC name, CRC heading, CRC text) {
    CUIMenu *pMenu = port_menus::MakePage(name, heading);
    if (!pMenu)
        return;
    CUIStaticTextControl *pText = port_menus::MakeText(text);
    pText->SetTextWrapFlag(true);
    pText->SetMaxPixelsOnALine(420);
    pText->SetHorizJustification(0);
    port_menus::Place(pText, 320.0f, 200.0f);
    pMenu->AddChild(pText);
    CUIMenuManager::Get().AddMenu(pMenu);
}

static void AddAdHoc() {
    if (!ad_hoc::IsAvailable())
        return;
    if (CUIMenu *pMenu = FindMenu(CRC("MPLANGameUI")))
        SetGamesHeading(pMenu);
    AddMessage(CRC("AdHocUI"), CRC("ui.port.adhoc.heading"), CRC("ui.port.adhoc.connecting"));
    AddMessage(CRC("AdHocFailedUI"), CRC("ui.port.adhoc.heading"), CRC("ui.port.adhoc.failed"));
}

static bool g_bUnsaved, g_bUnsavedNews;

void SaveSettings() {
    const bool bSaved = settings::Save();
    g_bUnsavedNews = !bSaved && (g_bUnsavedNews || !g_bUnsaved);
    g_bUnsaved = !bSaved;
}

bool IsUnsavedNews() {
    return std::exchange(g_bUnsavedNews, false);
}

// The last entry of the online menu, below the others of its second column
static void AddDiscord() {
    CUIMenu *pOnline = FindMenu(CRC("MPMainMenuUI"));
    CUIMenuItemList *pList = pOnline ? pOnline->GetMenuItemList() : nullptr;
    if (!pList || pList->_ControlList.count != 7)
        return;
    CUIControl *pLast = pList->GetChild(6);
    CUIControl *pItem = port_menus::Copy(pLast, CUIMenuManager::CreateControl(pLast->GetType()));
    pItem->SetNameCRC(CRC("Discord"));
    SetTexts(pItem, CRC("ui.port.discord.join"));
    pItem->SetVisibleCRC(CRC("none"));
    pItem->SetVisibleFlag(1);
    pList->AddChild(pItem);
}

void AddPortMenus() {
    PutQuitInReach();
    PutGamesInOneColumn();
    AddFilmLines();
    if (CUIMenu *pCorrupt = FindMenu(CRC("ProfileCorruptUI")))
        AddCorruptText(pCorrupt);
    AddUnread();
    AddRefusal();
    AddJoinDenied();
    AddOwner(CRC("PauseMenuUI"));
    AddOwner(CRC("MPInGameLobbyUI"));
    AddThirdWay();
    AddSplitScreenMenu();
    AddAdHoc();
    AddMessage(CRC("OptionsUnsavedUI"), CRC("ui.shell.options.heading"), CRC("ui.port.unread.options"));
    AddHostGameMenu();
    AddLeaderboardMenu();
    AddDisplayMenu();
    account_menu::AddMenus();
    AddDiscord();
    discord_menu::AddMenu();
    cloud_menu::AddMenu();
    AddVoice();
    controls_menu::AddMenus();  // last: the others take rows of the page it replaces
    AddOwner(CRC("ControllerOptionsUI"));
}

}  // namespace fswth
