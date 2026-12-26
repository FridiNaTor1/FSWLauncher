#include "fswth/ui/menusystem/SplitScreenMenu.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/Settings.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/local_session.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/gamepad.h"
#include "fswth/runtime/settings.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/ui/menusystem/MenuKeyboard.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

using port_menus::AsText;
using port_menus::Place;

namespace split_screen_menu {

static std::vector<Player> g_Players;
static CRC g_cLevel;                                 // the sides are those of this one
static CRC g_cSaved;                                 // the mission of the save, if there is one
static bool g_bStart;                                // as soon as the page is there again
static std::array<gamepad::State, gamepad::PORTS> g_Last;  // the other players' buttons one step before

static const CCampaign &GetCampaign() {
    CCampaignManager &campaigns = CCampaignManager::Get();
    return campaigns.GetCampaign(campaigns.GetCampaignFromLevel(CNetState::Get()._crcLevel));
}

static const CamLevel &GetLevel() {
    return GetCampaign().GetLevel(CNetState::Get()._crcLevel);
}

bool IsCoop() {
    return !GetCampaign()._bMultiplayer;
}

// Of the mission that is chosen; with a versus map the one of the game itself
static CRC GetSavedCampaign() {
    return IsCoop() ? GetCampaign()._DisplayName : CRC_DEFAULT_SPCAMPAIGN;
}

// Who has a side has one of its squads at least
static int GetPlaces(int side) {
    return GetLevel().factions[side].count;
}

static int GetMaxPlayers() {
    const CamLevel &level = GetLevel();
    return std::min(IsCoop() ? level.GetSinglePlayerFaction().count : level.GetMaxPlayers(), local_players::kMax);
}

static int Count(int side) {
    return static_cast<int>(std::count_if(g_Players.begin(), g_Players.end(), [&](const Player &p) { return p.side == side; }));
}

// The side with the fewest players of those with a place left
static int FindSide() {
    const CamLevel &level = GetLevel();
    if (IsCoop())
        return level.GetFactionIndex(level.spFaction);
    int best = -1;
    for (int side = 0; side < level.count; side++)
        if (Count(side) < GetPlaces(side) && (best < 0 || Count(side) < Count(best)))
            best = side;
    return best;
}

static void ChangeSide(Player &player, int step) {
    if (IsCoop())
        return;
    const int count = GetLevel().count;
    for (int i = 1; i < count; i++) {
        const int side = ((player.side + i * step) % count + count) % count;
        if (Count(side) < GetPlaces(side)) {
            player.side = side;
            return;
        }
    }
}

static void UseDevices() {
    std::vector<player_devices::Device> devices;
    for (const Player &player : g_Players)
        devices.push_back(player.device);
    player_devices::Set(devices);
}

bool Join(const player_devices::Device &device) {
    if (static_cast<int>(g_Players.size()) >= GetMaxPlayers())
        return false;
    const int side = FindSide();
    if (side < 0)
        return false;
    g_Last[g_Players.size()] = gamepad::Get(static_cast<int>(g_Players.size()));
    g_Players.push_back({device, side});
    UseDevices();
    return true;
}

static void Remove(size_t index) {
    g_Players.erase(g_Players.begin() + static_cast<std::ptrdiff_t>(index));
    // Each one behind has another port now
    for (size_t i = index; i + 1 < g_Last.size(); i++)
        g_Last[i] = g_Last[i + 1];
    UseDevices();
}

const std::vector<Player> &GetPlayers() {
    return g_Players;
}

// Another level: other sides, and maybe fewer places
static void TakeLevel() {
    const CRC level = CNetState::Get()._crcLevel;
    if (level == g_cLevel)
        return;
    g_cLevel = level;
    std::vector<Player> players;
    players.swap(g_Players);
    for (const Player &player : players)
        if (static_cast<int>(g_Players.size()) < GetMaxPlayers())
            g_Players.push_back({player.device, std::max(FindSide(), 0)});
    UseDevices();
}

// The one that was chosen last; the first mission is not for two
static void ChooseLast() {
    CCampaignManager &campaigns = CCampaignManager::Get();
    const CProfileManager &profiles = CProfileManager::Get();
    const CRC campaignName = profiles.GetLastMPCampaign();
    const CCampaign &campaign = campaigns.GetCampaign(campaignName);
    const CamLevel &last = campaign.GetLevel(profiles.GetLastMPLevel());
    const CRC level = campaign._bMultiplayer || last.IsCoopPlayable() ? last.displayName : campaign.GetLevel(1).displayName;
    CSettings &settings = CSettings::Get();
    settings.SetCurrentCampaign(campaignName);
    settings._currentLevel = level;
    CUIGlobals::Get()._SelectedlevelName = level;
    CNetState::Get()._crcLevel = level;
}

void Open() {
    local_session::End();
    ChooseLast();
    TakeLevel();
    g_cSaved = coop_save::GetLevel(GetSavedCampaign());
    // To go on, if that is what the page shows
    if (CUIMenu *pMenu = FindMenu(CRC("SplitScreenUI")))
        pMenu->GetMenuItemList()->SetSelectedItem(g_cSaved != CRC() && g_cSaved == g_cLevel ? 4 : 3);
    if (g_Players.empty()) {
        const int32_t controller = menu_keyboard::IsInUse() ? -1 : player_devices::GetFirst();
        Join({controller < 0, controller});
    }
    for (int port = 0; port < gamepad::PORTS; port++)
        g_Last[static_cast<size_t>(port)] = gamepad::Get(port);
}

void Update() {
    TakeLevel();
    player_devices::Device device;
    if (player_devices::HasJoined(device, frame::GetKeys()))
        Join(device);
    for (size_t i = g_Players.size(); i-- > 1;) {
        const gamepad::State &pad = gamepad::Get(static_cast<int>(i)), last = std::exchange(g_Last[i], pad);
        const auto pressed = [&](gamepad::Button button) { return pad.buttons & button && !(last.buttons & button); };
        if (pressed(gamepad::LEFT))
            ChangeSide(g_Players[i], -1);
        if (pressed(gamepad::RIGHT))
            ChangeSide(g_Players[i], 1);
        if (player_devices::IsLost(static_cast<int>(i)) || (pad.analog[gamepad::B] && !last.analog[gamepad::B]))
            Remove(i);
    }
}

bool IsOpen() {
    return !g_Players.empty();
}

void Close() {
    if (!IsOpen())
        return;
    g_Players.clear();
    g_bStart = false;
    player_devices::Set({});
    local_session::End();
    split_screen::SetPlayers({0});
}

// Every side that a player has to lead has one
bool CanBegin() {
    if (g_Players.size() < 2)
        return false;
    if (IsCoop())
        return true;
    const CamLevel &level = GetLevel();
    for (int side = 0; side < level.count; side++)
        if (level.factions[side].GetRequiredSlots() && !Count(side))
            return false;
    return true;
}

const wchar *GetName(size_t index) {
    if (!index)
        return CProfileManager::Get().GetCurrentProfileName()._buf;
    static std::u16string name;
    name = LocationGetString("ui.port.split.player");
    if (const size_t at = name.find(u"%1"); at != std::u16string::npos)
        name.replace(at, 2, 1, static_cast<char16_t>(u'1' + index));
    return name.c_str();
}

bool Begin() {
    if (!CanBegin())
        return false;
    const CamLevel &level = GetLevel();
    std::vector<local_session::LocalPlayer> players;
    std::vector<int> ports;
    for (size_t i = 0; i < g_Players.size(); i++) {
        local_session::LocalPlayer player;
        for (const wchar *p = GetName(i); *p; p++)
            player.name += *p < 0x80 ? static_cast<char>(*p) : '?';
        player.faction = level.factions[g_Players[i].side].name;
        players.push_back(player);
        ports.push_back(static_cast<int>(i));
    }
    if (!local_session::Start(level.displayName, players))
        return false;
    CNetManager::Get()._game._Difficulty = static_cast<uint32_t>(CUIGameSettings::Get()._gameSettings._mpDifficulty) & 3;
    split_screen::SetPlayers(ports);
    return true;
}

bool Continue() {
    if (g_cSaved == CRC())
        return false;
    const CRC campaign = GetSavedCampaign(), level = g_cSaved;
    CProfileManager::Get().SetLastMPCampaign(campaign, false);
    CProfileManager::Get().SetLastMPLevel(level, true);
    ChooseLast();
    TakeLevel();
    if (!Begin())
        return false;
    if (coop_save::Load(campaign))
        return true;
    local_session::End();
    return false;
}

bool IsSaveInTheWay() {
    return IsCoop() && CanBegin() && coop_save::Exists(GetSavedCampaign());
}

void Overwrite() {
    coop_save::Delete(GetSavedCampaign());
    g_bStart = true;
}

bool TakeStart() {
    return std::exchange(g_bStart, false);
}

namespace {

// Map or mission: a page of its own to choose it
const wchar *LevelText(CRC) {
    return GetCampaign().GetString(GetLevel().displayName);
}

const wchar *SideText(size_t index) {
    return GetCampaign().GetString(GetLevel().factions[g_Players[index].side].displayName);
}

const wchar *OwnSideText(CRC) {
    return g_Players.empty() ? u"" : SideText(0);
}

bool HasSides(unsigned int, CUIControl *) {
    return !IsCoop();
}

// With the mission it was made in
const wchar *ContinueText(CRC) {
    static std::u16string text;
    CCampaignManager &campaigns = CCampaignManager::Get();
    text = LocationGetString("ui.port.split.continue");
    text += u": ";
    text += campaigns.GetCampaign(campaigns.GetCampaignFromLevel(g_cSaved)).GetString(g_cSaved);
    return text.c_str();
}

bool CanContinue(unsigned int, CUIControl *) {
    return g_cSaved != CRC();
}

// The ways to divide the display for as many as there are
struct Layout {
    split_screen::Options options;
    const char *text;
};

std::vector<Layout> GetLayouts() {
    using split_screen::Pair;
    const split_screen::Options now = split_screen::GetOptions();
    std::vector<Layout> layouts;
    const auto add = [&](const char *text, auto... change) {
        split_screen::Options options = now;
        (change(options), ...);
        layouts.push_back({options, text});
    };
    int width, height;
    display::TargetSize(width, height);
    const size_t count = std::max<size_t>(g_Players.size(), 2);
    if (count == 2) {
        add("ui.port.split.automatic", [](auto &o) { o.pair = Pair::AUTOMATIC; });
        add("ui.port.split.beside", [](auto &o) { o.pair = Pair::SIDE_BY_SIDE; });
        add("ui.port.split.above", [](auto &o) { o.pair = Pair::ABOVE; });
        return layouts;
    }
    add("ui.port.split.quarters", [](auto &o) { o.row = o.wide = false; });
    if (count == 3)
        add("ui.port.split.wide", [](auto &o) { o.row = false; o.wide = true; });
    if (split_screen::CanBeRow(width, height))
        add("ui.port.split.row", [](auto &o) { o.row = true; });
    return layouts;
}

size_t FindLayout(const std::vector<Layout> &layouts) {
    const split_screen::Options now = split_screen::GetOptions();
    const auto it = std::find_if(layouts.begin(), layouts.end(), [&](const Layout &l) {
        return l.options.pair == now.pair && l.options.row == now.row && (now.row || l.options.wide == now.wide);
    });
    return it == layouts.end() ? 0 : static_cast<size_t>(it - layouts.begin());
}

const wchar *LayoutText(CRC) {
    const std::vector<Layout> layouts = GetLayouts();
    return LocationGetString(layouts[FindLayout(layouts)].text);
}

void ChangeLayout(int step) {
    const std::vector<Layout> layouts = GetLayouts();
    const size_t count = layouts.size();
    split_screen::SetOptions(layouts[(FindLayout(layouts) + count + static_cast<size_t>(step + static_cast<int>(count))) % count].options);
    settings::Save();
}

// Left and right for the first player; what A does is up to the page (CStateUpdate::SplitScreenUpdate)
int GetStep(bool bSelected) {
    if (!bSelected)
        return 0;
    CUIInputSystem &input = CUIInputSystem::Get();
    return input.QueryAndClearEvent(CUIInputSystem::eRight) - input.QueryAndClearEvent(CUIInputSystem::eLeft);
}

void SideUpdate(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (const int step = GetStep(bSelected); step && !g_Players.empty())
        ChangeSide(g_Players[0], step);
}

void LayoutUpdate(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (const int step = GetStep(bSelected))
        ChangeLayout(step);
}

// The players' lines: who, with what, on which side
enum Column { NAME, DEVICE, SIDE };

template <size_t PLAYER, Column COLUMN>
const wchar *PlayerText(CRC) {
    if (PLAYER >= g_Players.size())
        return COLUMN == NAME && PLAYER == g_Players.size() && static_cast<int>(PLAYER) < GetMaxPlayers() ? LocationGetString("ui.port.split.join") : u"";
    switch (COLUMN) {
    case NAME: return GetName(PLAYER);
    case DEVICE: return LocationGetString(g_Players[PLAYER].device.keyboard ? "ui.port.split.keyboard" : "ui.port.split.controller");
    case SIDE: return SideText(PLAYER);
    }
    return u"";
}

template <size_t PLAYER>
void PlayerUpdate(unsigned int, CUIControl *pRow, bool, unsigned int) {
    const bool bHere = PLAYER < g_Players.size();
    for (int i = 0; i < 3; i++)
        pRow->GetChild(i)->SetAlpha(bHere ? 255 : 90);
    // What the others are asked to do stands a little apart from those who have done it.
    Place(pRow, 0.0f, static_cast<float>(PLAYER) * 18.0f + (bHere ? 0.0f : 7.0f));
}

template <size_t PLAYER>
CUIControl *MakePlayer() {
    static constexpr struct { const wchar *(*text)(CRC); float x; unsigned char justify; } COLUMNS[] = {
            {PlayerText<PLAYER, NAME>, -205.0f, 1}, {PlayerText<PLAYER, DEVICE>, -110.0f, 1}, {PlayerText<PLAYER, SIDE>, 205.0f, 2}};
    auto *pRow = new CUIControl;
    for (const auto &column : COLUMNS) {
        CUIStaticTextControl *pText = port_menus::MakeText(CRC("text"));
        pText->SetTextCallback(column.text);
        pText->SetHorizJustification(column.justify);
        Place(pText, column.x, 0.0f);
        pRow->AddChild(pText);
    }
    pRow->SetUpdateCallback(PlayerUpdate<PLAYER>);
    return pRow;
}

template <size_t... I>
void AddPlayers(CUIControl *pList, std::index_sequence<I...>) {
    (pList->AddChild(MakePlayer<I>()), ...);
}

}  // namespace

}  // namespace split_screen_menu

void AddSplitScreenMenu() {
    using namespace split_screen_menu;
    if (FindMenu(CRC("SplitScreenUI")))
        return;
    CUIMenu *pMenu = port_menus::MakePage(CRC("SplitScreenUI"), CRC("ui.shell.multiplayer.splitscreen"));
    if (!pMenu)
        return;
    CUIMenuItemList *pList = pMenu->GetMenuItemList();
    pList->AddChild(port_menus::MakeSelector(CRC("Level"), CRC("ui.port.split.level"), LevelText, nullptr));
    pList->AddChild(port_menus::MakeSelector(CRC("Side"), CRC("ui.port.split.side"), OwnSideText, SideUpdate));
    pList->GetChild(1)->SetVisibleCallback(HasSides);
    pList->GetChild(1)->SetVisibleFlag(1);
    // Five entries where the page has room for four
    pList->SetChildOffset(22.0f);
    const ZeroVector3 place = pList->GetPosition();
    Place(pList, place.x, place.y - 8.0f);
    pList->AddChild(port_menus::MakeSelector(CRC("Layout"), CRC("ui.port.split.windows"), LayoutText, LayoutUpdate));
    pList->AddChild(port_menus::MakeEntry(CRC("Begin"), CRC("ui.port.split.begin")));
    CUIControl *pContinue = port_menus::MakeEntry(CRC("Continue"), CRC("ui.port.split.continue"));
    AsText(pContinue->GetChild(0))->SetTextCallback(ContinueText);
    pContinue->SetVisibleCallback(CanContinue);
    pContinue->SetVisibleFlag(1);
    pList->AddChild(pContinue);
    pList->SetSelectedItem(3);
    auto *pPlayers = new CUIControl;
    AddPlayers(pPlayers, std::make_index_sequence<local_players::kMax>());
    Place(pPlayers, 320.0f, 222.0f);
    pMenu->AddChild(pPlayers);
    CUIMenuManager::Get().AddMenu(pMenu);
}

}  // namespace fswth
