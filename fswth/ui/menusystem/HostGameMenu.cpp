#include "fswth/ui/menusystem/HostGameMenu.h"

#include <string>
#include <utility>

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/as_original.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

namespace host_game_menu {

static CRC g_cSaved;  // the mission of the save, if there is one
static bool g_bReadable;
static bool g_bUnread;  // there is one, but nobody can tell now what of
static bool g_bStart, g_bAsking;

static const CCampaign &GetCampaign() {
    CCampaignManager &campaigns = CCampaignManager::Get();
    return campaigns.GetCampaign(campaigns.GetCampaignFromLevel(CNetState::Get()._crcLevel));
}

// Of the mission that is chosen; with a versus map the one of the game itself
static CRC GetSavedCampaign() {
    return GetCampaign()._bMultiplayer ? CRC_DEFAULT_SPCAMPAIGN : GetCampaign()._DisplayName;
}

static bool HasSaved(unsigned int, CUIControl *) {
    return g_cSaved != CRC() || g_bUnread;
}

int Open(bool &bStart) {
    g_cSaved = AsOriginal() ? CRC() : coop_save::GetLevel(GetSavedCampaign());
    g_bReadable = !AsOriginal() && coop_save::IsReadable(GetSavedCampaign()) && g_cSaved != CRC();
    g_bUnread = !AsOriginal() && g_cSaved == CRC() && CLoadSaveManager::s_Last == CLoadSaveManager::UNREADABLE;
    bStart = std::exchange(g_bStart, false);
    g_bAsking = false;
    return g_bReadable && g_cSaved == CNetState::Get()._crcLevel ? kContinue : kBegin;
}

bool IsSaveInTheWay() {
    return g_bAsking = HasSaved(0, nullptr) && !GetCampaign()._bMultiplayer;
}

bool IsAsking() {
    return g_bAsking;
}

void Overwrite() {
    coop_save::Delete(GetSavedCampaign());
    g_bStart = true;
}

void Begin() {
    CNetState::Get()._bContinue = false;
}

bool Continue() {
    if (!g_bReadable)
        return false;
    const CRC campaign = GetSavedCampaign();
    CProfileManager::Get().SetLastMPCampaign(campaign, false);
    CProfileManager::Get().SetLastMPLevel(g_cSaved, true);
    CSettings::Get().SetCurrentCampaign(campaign);
    CSettings::Get().SetCurrentLevel(g_cSaved);
    CNetState::Get()._crcLevel = g_cSaved;
    CNetState::Get()._bContinue = true;
    return true;
}

static const wchar *NameOf(CRC level) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    return campaigns.GetCampaign(campaigns.GetCampaignFromLevel(level)).GetString(level);
}

static const wchar *SavedText(CRC) {
    static std::u16string text;
    text = LocationGetString("ui.port.net.saved");
    text += u": ";
    text += g_bReadable ? NameOf(g_cSaved) : LocationGetString(GetRefusal());
    return text.c_str();
}

// "Continue" beside a saved game would not say which of the two begins anew.
static const wchar *BeginText(CRC key) {
    return LocationGetString(HasSaved(0, nullptr) ? CRC("ui.port.net.new") : key);
}

static const wchar *MissionText(CRC) {
    static std::u16string text;
    const CNetGame &game = CNetManager::Get()._game;
    if (game._bSavepoint) {
        text = LocationGetString("ui.port.net.saved");
        text += u": ";
    } else {
        text.clear();
    }
    text += NameOf(game._crcLevel);
    return text.c_str();
}

static void AddMission(CRC menu) {
    CUIMenu *pMenu = FindMenu(menu);
    if (!pMenu)
        return;
    CUIStaticTextControl *pText = port_menus::MakeText(CRC("text"));
    pText->SetTextCallback(MissionText);
    pText->SetHorizJustification(0);
    port_menus::Place(pText, 320.0f, 318.0f);
    pMenu->AddChild(pText);
}

}  // namespace host_game_menu

void AddHostGameMenu() {
    using namespace host_game_menu;
    CUIMenu *pMenu = FindMenu(CRC("MPCreateMatchSettingsUI"));
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    if (!pList || pList->_ControlList.count != kContinue)
        return;
    auto *pContinue = new CUIStaticTextControl;
    port_menus::Copy(pList->GetChild(kBegin), pContinue);
    pContinue->SetNameCRC(CRC("Saved"));
    pContinue->SetTextCallback(SavedText);
    pContinue->SetVisibleCallback(HasSaved);
    pContinue->SetVisibleFlag(1);
    port_menus::AsText(pList->GetChild(kBegin))->SetTextCallback(BeginText);
    const ZeroVector3 place = pList->GetChild(kBegin)->GetPosition();
    port_menus::Place(pContinue, place.x, place.y + 23.0f);
    pList->AddChild(pContinue);
    AddMission(CRC("MPGameLobbyFactionUI"));
    AddMission(CRC("MPGameLobbyUI"));
}

}  // namespace fswth
