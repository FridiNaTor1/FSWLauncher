// Every page of the front end: from the main menu each entry is chosen with the buttons, the page it leads to is noted and
// left again with B. The original's order of pages is in the table below. Before that keyboard and mouse.
//   th_menu_tests            compares with the table
//   th_menu_tests --input    keyboard, mouse and profile only
//   th_menu_tests --port-pages DIR  only the pages of the port's below, a picture of each in every language
//   th_menu_tests --walk DIR prints what is found and writes a picture of every page into DIR
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "engine/tests/unread_file.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/leaderboards.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/saves.h"
#include "fswth/runtime/settings.h"
#include "fswth/tests/driver.h"
#include "fswth/ui/manager/CBattleDrillsManager.h"
#include "fswth/ui/manager/CBonusManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"
#include "platform/display_modes.h"
#include "platform/discord_link.h"
#include "platform/settings_ini.h"

using namespace fswth;
using namespace fswth::driver;
using namespace fsw::tests;

static const char *g_Pictures;
static std::filesystem::path g_Install;

static constexpr int BACK = -1;
struct Edge {
    int from, item, to;
};

// Page, its first to its last entry, the page they lead to (the same page: a switch, a letter, an empty list)
static constexpr struct {
    enetstate from;
    int first, last;
    enetstate to;
} EXPECTED[] = {
    {NETSTATE_MAINMENU, 0, 0, NETSTATE_PLAYMENU},
    {NETSTATE_MAINMENU, 1, 1, NETSTATE_OPTIONS},
    {NETSTATE_MAINMENU, 2, 2, NETSTATE_BONUS},
    {NETSTATE_MAINMENU, 3, 3, NETSTATE_MULTIPLAYERUI},
    {NETSTATE_MAINMENU, 4, 4, NETSTATE_PROFILESELECTION},
    {NETSTATE_MAINMENU, BACK, BACK, NETSTATE_PROFILESELECTION},
    {NETSTATE_PLAYMENU, 0, 0, NETSTATE_DIFFICULTY},
    {NETSTATE_PLAYMENU, 1, 1, NETSTATE_MEDALS},
    {NETSTATE_PLAYMENU, 2, 2, NETSTATE_REPLAYSELECTION},
    {NETSTATE_PLAYMENU, 3, 3, NETSTATE_RESTART},
    {NETSTATE_PLAYMENU, BACK, BACK, NETSTATE_MAINMENU},
    {NETSTATE_OPTIONS, 0, 0, NETSTATE_AUDIOOPTIONS},
    {NETSTATE_OPTIONS, 1, 1, NETSTATE_VIDEOOPTIONS},
    {NETSTATE_OPTIONS, 2, 2, NETSTATE_CONTROLLEROPTIONS},
    {NETSTATE_OPTIONS, 3, 3, NETSTATE_VIDEOOPTIONSRESOLUTION},
    {NETSTATE_OPTIONS, BACK, BACK, NETSTATE_MAINMENU},
    {NETSTATE_BONUS, 0, 0, NETSTATE_CHEATS},
    {NETSTATE_BONUS, 1, 1, NETSTATE_CONCEPTART},
    {NETSTATE_BONUS, 2, 2, NETSTATE_BONUSMOVIES},
    {NETSTATE_BONUS, 3, 3, NETSTATE_BATTLEDRILLS},
    {NETSTATE_BONUS, 4, 4, NETSTATE_CREDITS},
    {NETSTATE_BONUS, BACK, BACK, NETSTATE_MAINMENU},
    {NETSTATE_MULTIPLAYERUI, 0, 0, NETSTATE_CHOOSEACCOUNT},
    {NETSTATE_MULTIPLAYERUI, 1, 1, NETSTATE_LANMENU},
    {NETSTATE_MULTIPLAYERUI, 2, 2, NETSTATE_SPLITSCREEN},
    {NETSTATE_MULTIPLAYERUI, BACK, BACK, NETSTATE_MAINMENU},
    {NETSTATE_SPLITSCREEN, 0, 0, NETSTATE_MPCAMPAIGNSELECTION},
    {NETSTATE_SPLITSCREEN, 1, 3, NETSTATE_SPLITSCREEN},
    {NETSTATE_SPLITSCREEN, BACK, BACK, NETSTATE_MULTIPLAYERUI},
    {NETSTATE_MPCAMPAIGNSELECTION, 1, 8, NETSTATE_SPLITSCREEN},
    {NETSTATE_MPCAMPAIGNSELECTION, 12, 12, NETSTATE_MPDIFFICULTYSELECTION},
    {NETSTATE_MPCAMPAIGNSELECTION, BACK, BACK, NETSTATE_SPLITSCREEN},
    {NETSTATE_MPDIFFICULTYSELECTION, 0, 2, NETSTATE_SPLITSCREEN},
    {NETSTATE_MPDIFFICULTYSELECTION, BACK, BACK, NETSTATE_SPLITSCREEN},
    {NETSTATE_PROFILESELECTION, 0, 0, NETSTATE_PROFILECREATE},
    {NETSTATE_PROFILESELECTION, 1, 1, NETSTATE_MAINMENU},
    {NETSTATE_PROFILESELECTION, BACK, BACK, NETSTATE_MAINMENU},
    {NETSTATE_MEDALS, 0, 0, NETSTATE_MEDALS},
    {NETSTATE_MEDALS, BACK, BACK, NETSTATE_PLAYMENU},
    {NETSTATE_REPLAYSELECTION, 0, 0, NETSTATE_PLAYMENU},
    {NETSTATE_REPLAYSELECTION, BACK, BACK, NETSTATE_PLAYMENU},
    {NETSTATE_RESTART, 2, 2, NETSTATE_DIFFICULTY},
    {NETSTATE_RESTART, BACK, BACK, NETSTATE_PLAYMENU},
    {NETSTATE_AUDIOOPTIONS, 0, 5, NETSTATE_AUDIOOPTIONS},
    {NETSTATE_AUDIOOPTIONS, BACK, BACK, NETSTATE_OPTIONS},
    {NETSTATE_VIDEOOPTIONS, 0, 2, NETSTATE_VIDEOOPTIONS},
    {NETSTATE_VIDEOOPTIONS, BACK, BACK, NETSTATE_OPTIONS},
    {NETSTATE_VIDEOOPTIONSRESOLUTION, 0, 5, NETSTATE_VIDEOOPTIONSRESOLUTION},
    {NETSTATE_VIDEOOPTIONSRESOLUTION, 6, 6, NETSTATE_VIDEOOPTIONSADVANCED},
    {NETSTATE_VIDEOOPTIONSRESOLUTION, BACK, BACK, NETSTATE_OPTIONS},
    {NETSTATE_VIDEOOPTIONSADVANCED, 0, 3, NETSTATE_VIDEOOPTIONSADVANCED},
    {NETSTATE_VIDEOOPTIONSADVANCED, 4, 4, NETSTATE_RENDERINGOPTIONS},
    {NETSTATE_VIDEOOPTIONSADVANCED, 5, 5, NETSTATE_DETAILOPTIONS},
    {NETSTATE_DETAILOPTIONS, 0, 3, NETSTATE_DETAILOPTIONS},
    {NETSTATE_DETAILOPTIONS, BACK, BACK, NETSTATE_VIDEOOPTIONSADVANCED},
    {NETSTATE_RENDERINGOPTIONS, 0, 5, NETSTATE_RENDERINGOPTIONS},
    {NETSTATE_RENDERINGOPTIONS, BACK, BACK, NETSTATE_VIDEOOPTIONSADVANCED},
    {NETSTATE_VIDEOOPTIONSADVANCED, BACK, BACK, NETSTATE_VIDEOOPTIONSRESOLUTION},
    {NETSTATE_CONTROLLEROPTIONS, 0, 0, NETSTATE_CONTROLLERSELECT},
    {NETSTATE_CONTROLLEROPTIONS, 1, 1, NETSTATE_KEYMAPPINGBASIC},  // this and the next the port's own pages
    {NETSTATE_CONTROLLEROPTIONS, 2, 2, NETSTATE_CONTROLLERSETUP},
    {NETSTATE_CONTROLLEROPTIONS, 3, 9, NETSTATE_CONTROLLEROPTIONS},
    {NETSTATE_CONTROLLEROPTIONS, BACK, BACK, NETSTATE_OPTIONS},
    {NETSTATE_CHEATS, 0, 0, NETSTATE_CHEATS},
    {NETSTATE_CHEATS, BACK, BACK, NETSTATE_BONUS},
    {NETSTATE_CONCEPTART, 0, 0, NETSTATE_BONUS},
    {NETSTATE_CONCEPTART, BACK, BACK, NETSTATE_BONUS},
    {NETSTATE_BONUSMOVIES, 0, 0, NETSTATE_BONUSMOVIES},
    {NETSTATE_BONUSMOVIES, BACK, BACK, NETSTATE_BONUS},
    {NETSTATE_BATTLEDRILLS, 0, 18, NETSTATE_BATTLEDRILLMOVIEPLAYER},
    {NETSTATE_BATTLEDRILLS, BACK, BACK, NETSTATE_BONUS},
    {NETSTATE_CREDITS, 0, 0, NETSTATE_CREDITS},
    {NETSTATE_CREDITS, BACK, BACK, NETSTATE_BONUS},
    {NETSTATE_CHOOSEACCOUNT, 0, 0, NETSTATE_GAMESPY_LOGIN},  // was CREATEACCOUNT
    {NETSTATE_CHOOSEACCOUNT, BACK, BACK, NETSTATE_MULTIPLAYERUI},
    {NETSTATE_LANMENU, 0, 0, NETSTATE_LANMENU},
    {NETSTATE_LANMENU, BACK, BACK, NETSTATE_MULTIPLAYERUI},
    {NETSTATE_PROFILECREATE, 0, 0, NETSTATE_PROFILECREATE},
    {NETSTATE_PROFILECREATE, BACK, BACK, NETSTATE_PROFILESELECTION},
    {NETSTATE_CONTROLLERSELECT, 0, 0, NETSTATE_CONTROLLERSELECT},
    {NETSTATE_CONTROLLERSELECT, BACK, BACK, NETSTATE_CONTROLLEROPTIONS},
    {NETSTATE_KEYMAPPINGBASIC, 0, 0, NETSTATE_KEYMAPPINGBASIC},
    {NETSTATE_KEYMAPPINGBASIC, BACK, BACK, NETSTATE_CONTROLLEROPTIONS},
    {NETSTATE_CONTROLLERSETUP, 0, 0, NETSTATE_CONTROLLERSETUP},
    {NETSTATE_CONTROLLERSETUP, BACK, BACK, NETSTATE_CONTROLLEROPTIONS},
    {NETSTATE_BATTLEDRILLMOVIEPLAYER, 0, 0, NETSTATE_BATTLEDRILLS},
    {NETSTATE_BATTLEDRILLMOVIEPLAYER, BACK, BACK, NETSTATE_BATTLEDRILLS},
    {NETSTATE_GAMESPY_LOGIN, 0, 1, NETSTATE_GAMESPY_REGISTRATION},  // name and password, the port's own pages
    {NETSTATE_GAMESPY_LOGIN, 2, 3, NETSTATE_GAMESPY_LOGIN},
    {NETSTATE_GAMESPY_LOGIN, 4, 4, NETSTATE_DISCORD},
    {NETSTATE_DISCORD, 0, 0, NETSTATE_DISCORD},
    {NETSTATE_DISCORD, 1, 1, NETSTATE_GAMESPY_LOGIN},
    {NETSTATE_DISCORD, BACK, BACK, NETSTATE_GAMESPY_LOGIN},
    {NETSTATE_GAMESPY_LOGIN, BACK, BACK, NETSTATE_CHOOSEACCOUNT},
    {NETSTATE_GAMESPY_REGISTRATION, 0, 0, NETSTATE_GAMESPY_REGISTRATION},
    {NETSTATE_GAMESPY_REGISTRATION, BACK, BACK, NETSTATE_GAMESPY_LOGIN},
};

static int Compare(const std::vector<Edge> &edges) {
    int failures = 0;
    size_t expected = 0;
    const auto entries = [](const char *page) { return FindMenu(CRC(page))->GetMenuItemList()->_ControlList.count; };
    for (const auto &row : EXPECTED) {
        int last = row.last;
        if (row.first == 0 && row.from == NETSTATE_AUDIOOPTIONS)  // these two are not the same in every copy
            last = entries("AudioOptionsUI") - 1;
        else if (row.first == 0 && row.from == NETSTATE_VIDEOOPTIONS)
            last = entries("VideoOptionsUI") - 1;
        for (int item = row.first; item <= last; item++, expected++) {
            const auto edge = std::ranges::find_if(edges, [&](const Edge &e) { return e.from == row.from && e.item == item; });
            if (edge == edges.end() || edge->to != row.to) {
                std::printf("page %d, entry %d: %d, expected %d\n", row.from, item, edge == edges.end() ? -1 : edge->to, row.to);
                failures++;
            }
        }
    }
    if (edges.size() != expected) {
        std::printf("%zu ways, expected %zu\n", edges.size(), expected);
        failures++;
    }
    return failures;
}

using Path = std::vector<std::pair<int, int>>;  // state, entry

// Presses until the selection stops, or is the one looked for
static bool Move(int button, int item) {
    for (int i = 0; i < 40 && Selected() != item; i++) {
        const int before = Selected();
        Press(button, 12);
        if (Selected() == before)
            break;
    }
    return Selected() == item;
}

static bool Select(int item) {
    if (Move(DOWN, item) || Move(UP, item) || Move(LEFT, item))
        return true;
    // column by column
    for (int before = -1; Selected() != before;) {
        before = Selected();
        if (Move(DOWN, item) || Move(UP, item))
            return true;
        Press(RIGHT, 12);
    }
    return Selected() == item;
}

static bool Home() {
    for (int i = 0; i < 12 && State() != NETSTATE_MAINMENU; i++)
        Press(State() == NETSTATE_PROFILESELECTION ? gamepad::A : gamepad::B);
    return State() == NETSTATE_MAINMENU;
}

static bool Go(const Path &path) {
    if (!Home())
        return false;
    for (const auto &[state, item] : path)
        if (State() != state || !Select(item)) {
            std::printf("page %d not reached, or not its entry %d: at %d, %d\n", state, item, State(), Selected());
            return false;
        } else
            Press(gamepad::A);
    return true;
}

// The entries the arrows reach
static std::vector<int> Entries() {
    std::vector<int> items;
    const auto add = [&] {
        const int item = Selected();
        if (item < 0 || std::ranges::find(items, item) != items.end())
            return false;
        items.push_back(item);
        return true;
    };
    add();
    for (int button : {DOWN, UP, LEFT, UP, DOWN, RIGHT, DOWN, UP, RIGHT, DOWN, UP})
        for (int i = 0; i < 20; i++) {
            const int before = Selected();
            Press(button, 12);
            add();
            if (Selected() == before || button == RIGHT || button == LEFT)
                break;
        }
    return items;
}

static void PrintTree(FILE *file, CUIControl *control, int depth) {
    const ZeroVector3 &pos = control->GetPosition();
    std::fprintf(file, "%*stype %d id %d name %08x at %g %g size %g %g flag %d visible %08x update %08x", depth * 2, "",
            control->_type, control->_ID, control->_nameCRC.crc, static_cast<double>(pos.x), static_cast<double>(pos.y),
            static_cast<double>(control->_width), static_cast<double>(control->_height), control->_visibleFlag,
            control->_visibleCallbackCRC.crc, control->_updateCallbackCRC.crc);
    if (auto *text = dynamic_cast<CUIStaticTextControl *>(control)) {
        std::fprintf(file, " text %08x \"", text->GetKeyCRC().crc);
        for (const wchar *c = LocationGetString(text->GetKeyCRC()); *c; c++)
            std::fputc(*c < 0x80 ? static_cast<char>(*c) : '?', file);
        std::fputc('"', file);
    }
    std::fputc('\n', file);
    for (auto *node = control->_ControlList.GetFirst(); node; node = node->GetNext())
        PrintTree(file, node->info, depth + 1);
}

// A copy may have its own letters, wider or narrower than ours: the option "sharp fonts" switches between them. Whatever
// fits its box, the screen and between its neighbours with ours has to with the copy's too, in every language.
struct Text {
    std::string text;
    float x, y;
    int width, height, boxWidth, boxHeight;

    bool leavesWidth() const { return boxWidth > 0 && width > boxWidth; }
    bool leavesHeight() const { return boxHeight > 0 && height > boxHeight; }
    bool leavesScreen() const { return !boxWidth && (x < 0.0f || x + static_cast<float>(width) > 640.0f || y + static_cast<float>(height) > 480.0f); }
    bool covers(const Text &other) const {
        return x + static_cast<float>(width) > other.x + 1.0f && other.x + static_cast<float>(other.width) > x + 1.0f &&
                y + static_cast<float>(height) > other.y + 2.0f && other.y + static_cast<float>(other.height) > y + 2.0f;
    }
};
static std::vector<Text> s_Boxes, s_Lines;
static int s_TextFailures = 0, s_ArrowFailures = 0;

static void TakeTexts() {
    for (int i = 0; i < 12; i++)
        Frame();
    s_Boxes.clear(), s_Lines.clear();
    CUIFont::s_pWatcher = [](const CUIFont &, const wchar *str, int len, float x, float y, int width, int height, int boxWidth, int boxHeight) {
        std::string text;
        for (int i = 0; i < len; i++)
            text += str[i] < 0x80 ? static_cast<char>(str[i]) : '?';
        if (text.find_first_not_of(" \n") != std::string::npos)
            (boxWidth ? s_Boxes : s_Lines).push_back({text, x, y, width, height, boxWidth, boxHeight});
    };
    Frame();
    // Shouts drift across the background, the credits roll: only what stands still counts.
    const std::vector<Text> lines = std::exchange(s_Lines, {}), boxes = std::exchange(s_Boxes, {});
    Frame();
    const auto keepStill = [](std::vector<Text> &all, const std::vector<Text> &before) {
        std::erase_if(all, [&](const Text &t) {
            return std::ranges::none_of(before, [&](const Text &b) { return b.text == t.text && b.x == t.x && b.y == t.y; });
        });
    };
    keepStill(s_Lines, lines);
    keepStill(s_Boxes, boxes);
    CUIFont::s_pWatcher = nullptr;
}

static void CompareTexts(int page) {
    static constexpr TLanguage languages[] = {LANGUAGE_ENGLISH, LANGUAGE_GERMAN, LANGUAGE_FRENCH, LANGUAGE_ITALIAN};
    const TLanguage before = LocationCurrLanguage();
    const auto report = [&](const char *what, const Text &text, const Text *other) {
        std::printf("page %d, language %d: \"%.60s\" %s%s%.40s: %d x %d at %g %g, box %d x %d\n", page, LocationCurrLanguage(),
                text.text.c_str(), what, other ? " " : "", other ? other->text.c_str() : "", text.width, text.height,
                static_cast<double>(text.x), static_cast<double>(text.y), text.boxWidth, text.boxHeight);
        s_TextFailures++;
    };
    for (TLanguage language : languages) {
        LocationSetLanguage(language);
        CUIFont::SetSharp(true);
        TakeTexts();
        const std::vector<Text> boxes = s_Boxes, lines = s_Lines;
        CUIFont::SetSharp(false);
        TakeTexts();
        if (boxes.size() != s_Boxes.size())
            std::printf("page %d, language %d: %zu texts, %zu with the copy's letters\n", page, language, boxes.size(), s_Boxes.size()), s_TextFailures++;
        for (size_t i = 0; i < std::min(boxes.size(), s_Boxes.size()); i++) {
            if (s_Boxes[i].leavesWidth() && !boxes[i].leavesWidth())
                report("is wider than its box", s_Boxes[i], nullptr);
            if (s_Boxes[i].leavesHeight() && !boxes[i].leavesHeight())
                report("is higher than its box", s_Boxes[i], nullptr);
        }
        const auto covered = [](const std::vector<Text> &all, const std::string &a, const std::string &b) {
            return std::ranges::any_of(all, [&](const Text &one) {
                return one.text == a && std::ranges::any_of(all, [&](const Text &two) { return &one != &two && two.text == b && one.covers(two); });
            });
        };
        for (size_t i = 0; i < s_Lines.size(); i++) {
            const Text &line = s_Lines[i];
            if (line.leavesScreen() && std::ranges::none_of(lines, [&](const Text &t) { return t.text == line.text && t.leavesScreen(); }))
                report("leaves the screen", line, nullptr);
            for (size_t k = i + 1; k < s_Lines.size(); k++)
                if (line.covers(s_Lines[k]) && line.text != s_Lines[k].text && !covered(lines, line.text, s_Lines[k].text) &&
                        !covered(lines, s_Lines[k].text, line.text))
                    report("covers", line, &s_Lines[k]);
        }
        if (g_Pictures && std::getenv("FSWTH_TEXT_PICTURES")) {
            display::TakePicture(std::filesystem::path(g_Pictures) / (std::to_string(page) + "-own-" + std::to_string(language) + ".png"));
            Frame();
        }
    }
    CUIFont::SetSharp(true);
    LocationSetLanguage(before);
    for (int i = 0; i < 4; i++)
        Frame();
}

// Every entry that is shown, by the arrow keys and by the pad: from each of them each arrow is pressed once
static int TestArrows(int state) {
    CUIMenu *const menu = CStateUpdate::Get()._pCurrentMenu;
    CUIMenuItemList *const list = menu ? menu->GetMenuItemList() : nullptr;
    if (!list || !list->AnyVisibleControl())
        return 0;
    static constexpr int KEYS[] = {SDL_SCANCODE_DOWN, SDL_SCANCODE_UP, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}, BUTTONS[] = {DOWN, UP, LEFT, RIGHT};
    const int before = list->GetSelectedItemIndex();
    int failures = 0;
    for (const bool keys : {true, false}) {
        const std::vector<bool> shown = ShownEntries(*list);
        std::vector<std::vector<int>> ways(shown.size());
        for (size_t i = 0; i < shown.size(); i++)
            for (int way = 0; shown[i] && way < (list->GetItemPlacementForScrollFlag() ? 4 : 2); way++) {
                list->SetSelectedItem(static_cast<int>(i));
                keys ? Key(KEYS[way]) : Press(BUTTONS[way], 12);
                if (State() != state || CStateUpdate::Get()._pCurrentMenu != menu) {
                    std::printf("page %d: an arrow leaves it at entry %zu, now %d\n", state, i, State());
                    return failures + 1;
                }
                if (const int to = list->GetSelectedItemIndex(); to >= 0 && Follows(*list, static_cast<int>(i), to, way))
                    ways[i].push_back(to);
            }
        failures += CountUnreached(keys ? "keys" : "pad", shown, ways);
        if (g_Pictures)
            std::printf("page %d: %d entries by %s\n", state, static_cast<int>(std::ranges::count(shown, true)), keys ? "keys" : "pad");
    }
    list->SetSelectedItem(before);
    return failures;
}

// The pages the walk does not come to as well, with the entries they would show now
static int TestAllMenus() {
    int failures = 0;
    for (auto it = CUIMenuManager::Get()._Menus.GetHead(); it; ++it)
        if (CUIMenuItemList *list = *it ? (*it)->GetMenuItemList() : nullptr) {
            const std::vector<bool> shown = ShownEntries(*list);
            const int count = TryArrows("all menus", *list, shown);
            if (count || g_Pictures)
                std::printf("menu %08x: %d of %zu entries, %d not reached\n", (*it)->_nameCRC.crc,
                        static_cast<int>(std::ranges::count(shown, true)), shown.size(), count);
            failures += count;
        }
    return failures;
}

static std::vector<Edge> Walk(const std::vector<int> &closed) {
    if (g_Pictures)
        if (FILE *file = std::fopen((std::string(g_Pictures) + "/all.txt").c_str(), "w")) {
            for (auto it = CUIMenuManager::Get()._Menus.GetHead(); it; ++it)
                PrintTree(file, *it, 0);
            std::fclose(file);
        }
    std::vector<Edge> edges;
    std::map<int, Path> known{{NETSTATE_MAINMENU, {}}};
    std::vector<int> open{NETSTATE_MAINMENU};
    for (size_t n = 0; n < open.size(); n++) {
        const int state = open[n];
        const Path path = known[state];
        if (!Go(path) || State() != state) {
            std::printf("%d: not reached again, at %d\n", state, State());
            continue;
        }
        if (g_Pictures) {
            for (int i = 0; i < 40; i++)
                Frame();
            display::TakePicture(std::filesystem::path(g_Pictures) / (std::to_string(state) + ".png"));
            Frame();
            if (FILE *file = std::fopen((std::string(g_Pictures) + "/" + std::to_string(state) + ".txt").c_str(), "w")) {
                PrintTree(file, CStateUpdate::Get()._pCurrentMenu, 0);
                std::fclose(file);
            }
        }
        if (state != NETSTATE_BATTLEDRILLMOVIEPLAYER && state != NETSTATE_BONUSMOVIEPLAYER)  // subtitles go with the film
            CompareTexts(state);
        if (std::ranges::find(closed, state) != closed.end())
            continue;
        s_ArrowFailures += TestArrows(state);
        if (State() != state && !Go(path))
            continue;
        const std::vector<int> items = Entries();
        for (int item : items) {
            if (state == NETSTATE_MAINMENU && item == 5)  // quit
                continue;
            if (State() != state && !(Go(path) && State() == state))
                break;
            if (!Select(item)) {
                std::printf("%d: entry %d not selected again\n", state, item);
                continue;
            }
            Press(gamepad::A);
            const int to = State();
            edges.push_back({state, item, to});
            if (g_Pictures)
                std::printf("    {%d, %d, %d},\n", state, item, to);
            if (!known.count(to)) {
                Path next = path;
                next.push_back({state, item});
                known[to] = next;
                open.push_back(to);
            }
        }
        if (state == NETSTATE_VIDEOOPTIONSRESOLUTION)  // the arrows changed it; some pages show other entries with it
            LocationSetLanguage(LANGUAGE_ENGLISH);
        if (Go(path) && State() == state) {
            Press(gamepad::B);
            edges.push_back({state, -1, State()});
            if (g_Pictures)
                std::printf("    {%d, -1, %d},\n", state, State());
        }
    }
    return edges;
}

static int TestKeyboardAndMouse() {
    int failures = 0;
    const auto expect = [&](const char *what, int is, int wanted) {
        if (is == wanted)
            return;
        std::printf("%s: %d, expected %d\n", what, is, wanted);
        failures++;
    };
    if (!Home())
        return 1;
    Frames(3);
    PointAt(205, 355);
    expect("pointer on Options", Selected(), 1);
    PointAt(435, 330);
    expect("pointer on Multiplayer", Selected(), 3);
    PointAt(20, 20);
    expect("pointer beside the list", Selected(), 3);
    Click(20, 20);
    expect("click beside the list", State(), NETSTATE_MAINMENU);
    Click(205, 355);
    expect("click on Options", State(), NETSTATE_OPTIONS);
    Click(560, 430);
    expect("click on {B} BACK", State(), NETSTATE_MAINMENU);
    Click(435, 330);
    expect("click on Multiplayer", State(), NETSTATE_MULTIPLAYERUI);
    Click(480, 330);
    expect("click on Split Screen", State(), NETSTATE_SPLITSCREEN);
    Click(300, 200, SDL_BUTTON_RIGHT);
    expect("right button on its page", State(), NETSTATE_MULTIPLAYERUI);
    Click(320, 330);
    expect("click on LAN", State(), NETSTATE_LANMENU);
    Click(300, 200, SDL_BUTTON_RIGHT);
    expect("right button", State(), NETSTATE_MULTIPLAYERUI);
    Key(SDL_SCANCODE_ESCAPE);
    expect("Escape", State(), NETSTATE_MAINMENU);

    Home();
    Select(1);
    Key(SDL_SCANCODE_RETURN);
    expect("Enter", State(), NETSTATE_OPTIONS);
    Key(SDL_SCANCODE_DOWN);
    expect("arrow down", Selected(), 1);
    g_Input.kbm.wheel--;
    Frames(5);
    expect("wheel down", Selected(), 1);  // the end of the column
    g_Input.kbm.wheel++;
    Frames(8);
    expect("wheel up", Selected(), 0);

    Home();
    Select(4);
    Key(SDL_SCANCODE_DOWN);
    expect("down from Profiles", Selected(), 5);
    g_Input.kbm.setKey(SDL_SCANCODE_RETURN, true);
    for (int i = 0; i < 3 && !CApplicationManager::Get()._bAppQuit; i++)
        Frames(1);
    expect("Quit", CApplicationManager::Get()._bAppQuit, 1);
    CApplicationManager::Get()._bAppQuit = false;  // the test goes on
    g_Input.kbm.setKey(SDL_SCANCODE_RETURN, false);
    Frames(3);
    Home();
    return failures;
}

struct Failures {
    int count = 0;
    void operator()(const char *what, double is, double wanted, double most = 0.0) {
        if (std::fabs(is - wanted) <= most)
            return;
        std::printf("%s: %g, expected %g\n", what, is, wanted);
        count++;
    }
    void operator()(const char *what, const std::string &is, const std::string &wanted) {
        if (is == wanted)
            return;
        std::printf("%s: \"%s\", expected \"%s\"\n", what, is.c_str(), wanted.c_str());
        count++;
    }
};

// A new profile and its options, with keyboard and mouse
static int EntryOf(const char *page, const char *entry) {
    CUIMenu *pMenu = FindMenu(CRC(page));
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    for (int i = 0; pList && i < pList->_ControlList.count; i++)
        if (pList->GetChild(i)->_nameCRC == CRC(entry))
            return i;
    return -1;
}

// The box or the slider of an entry of the page that is open
static CUIControl *ValueOf(const char *entry) {
    CUIMenu *pMenu = CUIMenuManager::Get().GetTopMenu();
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    for (int i = 0; pList && i < pList->_ControlList.count; i++)
        if (pList->GetChild(i)->_nameCRC == CRC(entry))
            return pList->GetChild(i)->GetChild(1);
    return nullptr;
}

static int TestProfile() {
    Failures expect;
    const CProfileManager &profiles = CProfileManager::Get();
    if (!Go({{NETSTATE_MAINMENU, 4}, {NETSTATE_PROFILESELECTION, 0}}))
        return 1;
    expect("New Profile", State(), NETSTATE_PROFILECREATE);
    Type("JOEY 7");
    Key(SDL_SCANCODE_BACKSPACE);
    Type("9");
    expect("typed", Narrow(CProfileManager::GetNewProfileName()), "JOEY 9");
    Key(SDL_SCANCODE_RETURN);
    expect("Accept", State(), NETSTATE_CAMPAIGNSELECTION);
    Key(SDL_SCANCODE_RETURN);
    expect("Ten Hammers", State(), NETSTATE_PROFILECHANGEWARNING);
    Key(SDL_SCANCODE_RETURN);
    expect("Continue", State(), NETSTATE_MAINMENU);
    expect("the profile", Narrow(CProfileManager::Get().GetCurrentProfileName()._buf), "JOEY 9");
    // Every copy has its own pages: the PC's subtitles are with the sounds, the PS2 has no brightness.
    if (!Go({{NETSTATE_MAINMENU, 1}, {NETSTATE_OPTIONS, EntryOf("VideoOptionsUI", "subtitles") < 0 ? 0 : 1}}))
        return 1;
    if (const CUIControl *pBox = ValueOf("subtitles"))
        Click(static_cast<int>(pBox->_ModelToScreen.posit___.x) + 10, static_cast<int>(pBox->_ModelToScreen.posit___.y));
    expect("Subtitles", CUIVideoSettings::Get()._videoOptions._bSubtitles, 1);
    if (!Go({{NETSTATE_MAINMENU, 1}, {NETSTATE_OPTIONS, 1}}))
        return 1;
    if (CUIControl *pSlider = ValueOf("Brightness")) {
        ZeroVector3 from(1e7f, 1e7f, 0.0f), to(-1e7f, -1e7f, 0.0f);
        pSlider->GetChild(0)->GetChild(0)->GetExtents(from, to);
        const int left = static_cast<int>(std::lround(from.x)), y = static_cast<int>((from.y + to.y) / 2);
        PointAt(left + 65, y);
        Click(left + 65, y);
        g_Input.kbm.mouseButtons = 1u << SDL_BUTTON_LEFT;
        Frames(3);
        for (int x = 65; x > 30; x -= 5)
            PointAt(left + x, y);
        g_Input.kbm.mouseButtons = 0;
        Frames(20);
    }
    if (!Go({{NETSTATE_MAINMENU, 1}, {NETSTATE_OPTIONS, 0}}))
        return 1;
    Select(EntryOf("AudioOptionsUI", "music"));
    Key(SDL_SCANCODE_LEFT);
    Key(SDL_SCANCODE_LEFT);
    expect("Music", static_cast<double>(g_UIAudioSettings._audioOptions._musicVolume), 0.8, 0.001);
    Home();
    if (!Go({{NETSTATE_MAINMENU, 1}, {NETSTATE_OPTIONS, 2}, {NETSTATE_CONTROLLEROPTIONS, 3}}))
        return 1;
    expect("Vibration", profiles.GetControllerOptions()._bRumble, 1);
    Home();
    expect("Vibration afterwards", profiles.GetControllerOptions()._bRumble, 0);
    return expect.count;
}

// The port's DISPLAY page: what is chosen there is in force and in the file, with what else stood in it
static constexpr TLanguage s_Languages[] = {LANGUAGE_ENGLISH, LANGUAGE_GERMAN, LANGUAGE_FRENCH, LANGUAGE_ITALIAN};

static int TestDisplay(const std::filesystem::path &file) {
    Failures expect;
    settings::Load(file);
    const settings::Display &now = settings::Current();
    if (!Go({{NETSTATE_MAINMENU, 1}, {NETSTATE_OPTIONS, 3}}))
        return 1;
    expect("Display", State(), NETSTATE_VIDEOOPTIONSRESOLUTION);
    Key(SDL_SCANCODE_LEFT);
    expect("window", static_cast<int>(now.mode), static_cast<int>(fsw::window::Mode::Windowed));
    // The picture's shape: as large as fits
    int width, height, wide, tall;
    display::TargetSize(width, height);
    Select(1);
    for (const double shape : {4.0 / 3, 16.0 / 9, 16.0 / 10, 21.0 / 9, 32.0 / 9, static_cast<double>(width) / height}) {
        Key(SDL_SCANCODE_RIGHT);
        Frame();
        display::TargetSize(wide, tall);
        const int most = static_cast<int>(std::lround(height * shape));
        if (g_Pictures) {  // else there is no device and no picture
            expect("wide", wide, std::min(width, most));
            expect("tall", tall, std::min(height, static_cast<int>(std::lround(width / shape))));
        }
        expect("shape", fsw::display::ratios[now.aspect], now.aspect ? shape : 0.0);
        if (g_Pictures && now.aspect) {
            for (int k = 0; k < 40; k++)
                Frame();
            display::TakePicture(std::filesystem::path(g_Pictures) / ("display-shape-" + std::to_string(now.aspect) + ".png"));
            Frame();
        }
    }
    expect("the display's own shape", now.aspect, 0);
    Select(2);
    Key(SDL_SCANCODE_RIGHT);
    Key(SDL_SCANCODE_RIGHT);
    const auto sizes = display::GetSizes();
    expect("width", now.width, sizes[2 % sizes.size()].first);
    expect("height", now.height, sizes[2 % sizes.size()].second);
    Select(3);
    Key(SDL_SCANCODE_LEFT);
    expect("unlocked", now.fps + (now.vsync ? 1000 : 0), 0);
    Key(SDL_SCANCODE_LEFT);
    expect("240 a second", now.fps + (now.vsync ? 1000 : 0), 1240);
    Key(SDL_SCANCODE_LEFT);
    expect("165 a second", now.fps + (now.vsync ? 1000 : 0), 1165);
    Select(4);
    Key(SDL_SCANCODE_RETURN);
    expect("smooth motion", now.smooth, 0);
    Select(5);
    Key(SDL_SCANCODE_RIGHT);
    expect("language", LocationCurrLanguage(), LANGUAGE_GERMAN);
    expect("the sign-in line too", Narrow(CUIDataRegistry::Get().GetUnicodeString("NotLoggedIn")), Narrow(LocationGetString("UI.BKGD.NotSignedIn")));
    expect("heading", Narrow(LocationGetString("ui.port.display.heading")), "ANZEIGEOPTIONEN");
    for (int i = 0; g_Pictures && i < 4; i++) {  // the four languages
        for (int k = 0; k < 40; k++)
            Frame();
        display::TakePicture(std::filesystem::path(g_Pictures) / ("display-" + std::to_string(i) + ".png"));
        Key(SDL_SCANCODE_RIGHT);
    }
    // The page behind the last entry
    Select(6);
    Key(SDL_SCANCODE_RETURN);
    expect("Picture", State(), NETSTATE_VIDEOOPTIONSADVANCED);
    const int letters = CUIFont::GetFont(CRC("MyriadWebBold12"))->GetWidth("SINGLE PLAYER", false, -1);
    Key(SDL_SCANCODE_RETURN);
    expect("sharp fonts", now.sharpFonts || CUIFont::IsSharp(), 0);
    // Ours are as wide as the Xbox's, which the PC has too; the PS2's own are wider
    expect("our letters", letters, 103);
    const bool bPs2 = std::filesystem::exists(g_Install / "BOLT");
    expect("the copy's letters", CUIFont::GetFont(CRC("MyriadWebBold12"))->GetWidth("SINGLE PLAYER", false, -1), bPs2 ? 117 : 103);
    Select(1);
    Key(SDL_SCANCODE_LEFT);
    expect("HUD", static_cast<int>(now.hudShape), static_cast<int>(settings::HUDShape::Screen));
    Select(2);
    for (int i = 0; i < 7; i++)
        Key(SDL_SCANCODE_RIGHT);
    expect("field of view", now.fieldOfView, settings::kWidestFieldOfView);
    if (g_Pictures)
        display::TakePicture(std::filesystem::path(g_Pictures) / "display-picture.png");
    Select(3);
    Key(SDL_SCANCODE_RIGHT);
    expect("anti-aliasing", now.picture.samples, display::GetMaxSamples() > 1 ? 2 : 1);
    // And the one behind that: dynamic resolution, rate, least scale, scale, FSR, anisotropy
    Select(4);
    Key(SDL_SCANCODE_RETURN);
    expect("Rendering", State(), NETSTATE_RENDERINGOPTIONS);
    Select(3);
    Key(SDL_SCANCODE_LEFT);
    expect("scale", display::SceneScale(), 90);
    Select(4);
    Key(SDL_SCANCODE_RETURN);
    expect("FSR", display::SceneIsSharp() ? display::SceneScale() : 0, 67);
    Select(3);
    Key(SDL_SCANCODE_LEFT);
    expect("FSR has its own scale", now.picture.scale, 90);
    Select(0);
    Key(SDL_SCANCODE_RETURN);
    expect("dynamic", now.picture.targetFps, 50);
    Select(1);
    Key(SDL_SCANCODE_RIGHT);
    expect("rate", now.picture.targetFps, 60);
    Select(2);
    Key(SDL_SCANCODE_LEFT);
    expect("least scale", now.picture.minimumScale, 50);
    Select(5);
    Key(SDL_SCANCODE_RIGHT);
    expect("anisotropy", now.picture.anisotropy, 2);
    for (int i = 0; g_Pictures && i < 4; i++) {
        LocationSetLanguage(s_Languages[i]);
        for (int k = 0; k < 20; k++)
            Frame();
        display::TakePicture(std::filesystem::path(g_Pictures) / ("display-rendering-" + std::to_string(i) + ".png"));
        Frame();
    }
    LocationSetLanguage(LANGUAGE_GERMAN);
    Key(SDL_SCANCODE_ESCAPE);
    expect("back from the rendering", State(), NETSTATE_VIDEOOPTIONSADVANCED);
    Select(5);
    Key(SDL_SCANCODE_RETURN);
    expect("Details", State(), NETSTATE_DETAILOPTIONS);
    for (int i = 0; i < 3; i++) {
        Select(i);
        Key(SDL_SCANCODE_RETURN);
    }
    const CSceneManager::Details &drawn = CSceneManager::_Details;
    expect("no shadows, bloom, shine", drawn.shadows || drawn.bloom || drawn.specular, 0);
    Select(3);
    Key(SDL_SCANCODE_RIGHT);
    expect("start-up film", static_cast<int>(now.startFilm), static_cast<int>(fsw::StartFilm::Original));
    Key(SDL_SCANCODE_RIGHT);
    expect("start-up film", static_cast<int>(now.startFilm), static_cast<int>(fsw::StartFilm::Off));
    for (int i = 0; g_Pictures && i < 4; i++) {
        LocationSetLanguage(s_Languages[i]);
        for (int k = 0; k < 20; k++)
            Frame();
        display::TakePicture(std::filesystem::path(g_Pictures) / ("display-details-" + std::to_string(i) + ".png"));
        Frame();
    }
    LocationSetLanguage(LANGUAGE_GERMAN);
    Frame();
    Frame();
    Key(SDL_SCANCODE_ESCAPE);
    Key(SDL_SCANCODE_ESCAPE);
    expect("back from it", State(), NETSTATE_VIDEOOPTIONSRESOLUTION);
    Key(SDL_SCANCODE_ESCAPE);
    expect("back", State(), NETSTATE_OPTIONS);
    const settings::Display chosen = now;
    settings::Load(file);
    expect("read again", now.width == chosen.width && now.height == chosen.height && now.mode == chosen.mode && now.aspect == chosen.aspect && now.fps == chosen.fps &&
            now.vsync == chosen.vsync && now.smooth == chosen.smooth && !now.sharpFonts &&
            now.hudShape == chosen.hudShape && now.fieldOfView == chosen.fieldOfView && now.language == LANGUAGE_GERMAN, 1);
    expect("the rendering too", now.picture == chosen.picture && now.details == chosen.details && now.dynamic && now.targetFps == 60 &&
            now.startFilm == fsw::StartFilm::Off, 1);
    Select(3);
    Key(SDL_SCANCODE_RETURN);
    Key(SDL_SCANCODE_DELETE);
    expect("restored", now.mode == fsw::window::Mode::Borderless && !now.width && !now.fps && now.vsync && now.smooth, 1);
    expect("the picture is not of this page", now.sharpFonts, 0);
    Select(6);
    Key(SDL_SCANCODE_RETURN);
    Key(SDL_SCANCODE_DELETE);
    expect("the picture restored", now.sharpFonts && now.hudShape == settings::HUDShape::Ratio4x3 && now.fieldOfView == 80 &&
            now.picture.samples == 1, 1);
    expect("but not the rendering", now.dynamic, 1);
    Select(4);
    Key(SDL_SCANCODE_RETURN);
    Key(SDL_SCANCODE_DELETE);
    expect("the rendering restored", now.picture == display::Picture() && !now.dynamic && now.targetFps == 50, 1);
    Key(SDL_SCANCODE_ESCAPE);
    Select(5);
    Key(SDL_SCANCODE_RETURN);
    Key(SDL_SCANCODE_DELETE);
    expect("the details restored", now.details == CSceneManager::Details() && now.startFilm == fsw::StartFilm::New, 1);
    Key(SDL_SCANCODE_ESCAPE);
    Key(SDL_SCANCODE_ESCAPE);
    Select(5);
    Key(SDL_SCANCODE_LEFT);
    expect("English", LocationCurrLanguage(), LANGUAGE_ENGLISH);
    expect("the sign-in line again", Narrow(CUIDataRegistry::Get().GetUnicodeString("NotLoggedIn")), Narrow(LocationGetString("UI.BKGD.NotSignedIn")));
    Home();
    return expect.count;
}

// The line a list's lines are made after stands beside the list: it is there for the selected only, so for nobody. And the
// words of the lobby's pages before and after are shown whatever the copy.
static int TestExamples() {
    Failures expect;
    int examples = 0, words = 0;
    const auto look = [&](const auto &self, CUIControl *control) -> void {
        const uint32_t name = control->_nameCRC.crc;
        if (name == 0x69881f93 || name == 0xcb5fd812 || name == 0xb09e9a9a) {
            examples++;
            expect("an example line that is always shown", control->_visibleFlag == 0, false);
        }
        if (name == 0xbc3b837a || name == 0xb178a5a3) {
            words++;
            expect("a console's words in the lobby", control->_visibleCallbackCRC == CRC("XboxVisible"), false);
        }
        for (auto *node = control->_ControlList.GetFirst(); node; node = node->GetNext())
            self(self, node->info);
    };
    for (auto it = CUIMenuManager::Get()._Menus.GetHead(); it; ++it)
        look(look, *it);
    expect("example lines", examples >= 5, true);
    expect("the words of the lobby", words >= 8, true);
    return expect.count;
}

// ---- The lists ----
// Their lines are made while the page is open, after an example line of the page. Every list is filled here with no, one and
// more entries than fit, and read as it is drawn, in every language: each line is there, in its order, reached by Down and
// Up, and nothing else is there that the empty page does not have.
static std::string Shown(const wchar *text) {
    std::string s;
    for (; text && *text; text++)
        s += *text < 0x80 ? static_cast<char>(*text) : '?';
    return s;
}

struct List {
    const char *name;
    enetstate state;
    std::vector<int> counts;
    std::function<void(int)> before;                   // before the page opens
    std::function<void(int)> fill;                     // again before every look, for what the game asks for all the time
    std::function<std::vector<std::string>(int)> rows;  // what a player reads, line by line
    std::vector<std::string> beside = {};              // further texts of a line
    float bottom = 460.0f;                             // below it the page says more about the line that is chosen
    size_t fit = 8;
    bool centred = false;                              // the lines are, and what stands at a line's arrows is not
};

static std::vector<Text> Drawn() {
    static std::vector<Text> s_All;
    s_All.clear();
    CUIFont::s_pWatcher = [](const CUIFont &, const wchar *str, int len, float x, float y, int width, int height, int, int) {
        std::string text;
        for (int i = 0; i < len; i++)
            text += str[i] < 0x80 ? static_cast<char>(str[i]) : '?';
        if (text.find_first_not_of(" \n") != std::string::npos)
            s_All.push_back({text, x, y, width, height, 0, 0});
    };
    Frame();
    CUIFont::s_pWatcher = nullptr;
    return s_All;
}

// The pages are opened from the main menu without the way to them, which would need others in the network.
static CProfile s_Before;  // what a list was given leaves with the next

static void OpenList(const List &list, int count) {
    if (CNetManager::Get()._state == MULTIPLAYER_GAME_STATE_IN_LOBBY) {
        list.before(count);
        CNetState::Get().SetState(NETSTATE_HOSTOPTIONS, 0);
        Frames(6);
        CNetState::Get().SetState(list.state, 0);
        return;
    }
    CProfileManager::Get()._currentProfile = s_Before;
    if (State() != NETSTATE_MAINMENU)
        CNetState::Get().SetState(NETSTATE_MAINMENU, 0);
    Frames(6);
    if (list.before)
        list.before(count);
    CNetState::Get().SetState(list.state, 0);
}

static int ReadList(const List &list, int count) {
    int failures = 0;
    const auto fail = [&](const std::string &what) {
        std::printf("%s, %d entries, language %d: %s\n", list.name, count, LocationCurrLanguage(), what.c_str());
        failures++;
    };
    const auto step = [&](int key) {
        if (list.fill)
            list.fill(count);
        key ? Key(key) : Frames(6);
        if (list.fill)
            list.fill(count);
    };
    OpenList(list, count);
    for (int i = 0; i < 4; i++)
        step(0);
    if (State() != list.state) {
        fail("the page does not stay, now " + std::to_string(State()));
        return failures;
    }
    const std::vector<std::string> rows = list.rows(count);
    std::vector<bool> seen(rows.size());
    // The lines on the screen are neighbours in the list. Returns the first of them.
    const auto look = [&] {
        std::vector<Text> drawn = Drawn();
        std::erase_if(drawn, [&](const Text &t) { return t.y > list.bottom || std::ranges::find(rows, t.text) == rows.end(); });
        if (list.centred)
            std::erase_if(drawn, [](const Text &t) { return std::fabs(t.x + static_cast<float>(t.width) * 0.5f - 320.0f) > 4.0f; });
        std::ranges::stable_sort(drawn, {}, &Text::y);
        // one line's shadow, or a line drawn twice for the light on it
        const auto same = std::ranges::unique(drawn, [](const Text &a, const Text &b) { return a.text == b.text && std::fabs(a.y - b.y) < 3.0f; });
        drawn.erase(same.begin(), same.end());
        for (const Text &t : drawn)
            if (t.x < 0.0f || t.x + static_cast<float>(t.width) > 640.0f || t.y < 0.0f)
                fail("\"" + t.text + "\" leaves the screen");
        const size_t wanted = std::min(rows.size(), list.fit);
        for (size_t first = 0; first + drawn.size() <= rows.size() && drawn.size() == wanted; first++)
            if (const int selected = Selected(); (selected < 0 || !wanted || selected >= static_cast<int>(rows.size()) || (selected >= static_cast<int>(first) && selected < static_cast<int>(first + wanted))) &&
                    std::ranges::equal(drawn, std::span(rows).subspan(first, wanted), {}, &Text::text)) {
                std::fill_n(seen.begin() + static_cast<std::ptrdiff_t>(first), wanted, true);
                return static_cast<int>(first);
            }
        std::string all;
        for (const Text &t : drawn)
            all += " \"" + t.text + "\" at " + std::to_string(static_cast<int>(t.y));
        if (drawn.empty())  // everything there is
            for (const Text &t : Drawn())
                all += " \"" + t.text + "\"";
        fail(std::to_string(drawn.size()) + " lines, expected " + std::to_string(wanted) + ":" + all);
        return -1;
    };
    if (look() < 0)
        return failures;
    if (g_Pictures && LocationCurrLanguage() == LANGUAGE_ENGLISH) {
        display::TakePicture(std::filesystem::path(g_Pictures) / ("list-" + std::string(list.name) + "-" + std::to_string(count) + ".png"));
        Frame();
    }
    if (count) {
        for (int way : {SDL_SCANCODE_DOWN, SDL_SCANCODE_UP}) {
            int last = -1;
            for (size_t i = 0; i < rows.size() + 2 && Selected() != last; i++) {
                last = Selected();
                step(way);
                if (look() < 0)
                    return failures;
                if (Selected() < 0)
                    fail("nothing is selected");
            }
        }
        const std::vector<Text> top = Drawn();
        if (std::ranges::find(top, rows[0], &Text::text) == top.end())
            fail("Up does not come back to the first line");
    }
    for (size_t i = 0; i < rows.size(); i++)
        if (!seen[i])
            fail("\"" + rows[i] + "\" is never seen");
    return failures;
}

// What the page shows that belongs to no line: the same with entries as without
static int ReadStrangers(const List &list, const std::vector<int> &counts) {
    int failures = 0;
    std::vector<std::string> empty;
    for (int count : counts) {
        OpenList(list, count);
        for (int i = 0; i < 6; i++) {
            if (list.fill)
                list.fill(count);
            Frames(6);
        }
        if (list.fill)
            list.fill(count);
        TakeTexts();
        std::vector<std::string> texts;
        for (const auto *all : {&s_Lines, &s_Boxes})
            for (const Text &t : *all)
                texts.push_back(t.text);
        if (count == counts[0])
            empty = texts;
        const std::vector<std::string> rows = list.rows(count);
        for (const std::string &text : texts) {
            if (std::ranges::none_of(text, [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }))
                continue;  // numbers
            if (g_Pictures && count == counts[0])
                std::printf("%s, empty: \"%s\"\n", list.name, text.c_str());
            if (std::ranges::find(rows, text) == rows.end() && std::ranges::find(empty, text) == empty.end() &&
                    std::ranges::find(list.beside, text) == list.beside.end()) {
                std::printf("%s, %d entries: \"%s\" belongs to no line\n", list.name, count, text.c_str());
                failures++;
            }
        }
    }
    return failures;
}

static std::string LevelName(CRC level) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    return Shown(campaigns.GetCampaign(campaigns.GetCampaignFromLevel(level)).GetString(level));
}

static std::vector<std::string> Names(const char *format, int count) {
    std::vector<std::string> names;
    for (int i = 0; i < count; i++) {
        char name[32];
        std::snprintf(name, sizeof name, format, i + 1);
        names.push_back(name);
    }
    return names;
}

// The missions with their campaigns and chapters above them, as the campaign files have them
static void AddMissions(std::vector<std::string> &rows, int available, bool together) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    for (int i = 0; i < campaigns.GetSinglePlayerCampaignCount(); i++) {
        const CCampaign &campaign = campaigns.GetCoopCampaign(i);
        rows.push_back(Shown(together ? campaign.GetString(campaign._DisplayName) : campaign.GetDisplayName()));
        int level = 0;
        for (int c = 0; c < campaign._ChapterCount && level < available; c++) {
            rows.push_back(Shown(campaign.GetString(campaign.GetChapter(c).displayName)));
            for (int l = 0; l < campaign.GetChapter(c).levelCount && level < available; l++, level++)
                if (!together || !(campaign.GetLevel(level).flags & CamLevel::FLAG_NOCOOP))
                    rows.push_back(Shown(campaign.GetString(campaign.GetLevel(level).displayName)));
        }
    }
}

static void SetFoundGames(int count) {
    CNetGameSearch &search = CNetManager::Get()._GameSearch;
    search.Reset();
    CCampaignManager &campaigns = CCampaignManager::Get();
    const std::vector<std::string> names = Names("GAME %d OF A LONG NAME", count);
    for (int i = 0; i < count; i++) {
        CNetGame game;
        str::Copy(game._wszGameName, names[static_cast<size_t>(i)].c_str(), 32);
        game._NumPlayers = 1;
        game._MaxPlayers = 8;
        game._crcLevel = campaigns.GetVersusCampaign(i % campaigns.GetMultiplayerCampaignCount())._Levels->displayName;
        game._HostIndex = 0;
        game._Player[0]._inAddr.S_un.S_addr = 0x7f000001u + static_cast<uint32_t>(i);
        search.AddLAN(game, static_cast<uint32_t>(i % 4) * 90 + 60);
    }
}

// The word for the way to a host: measured on the local network and by the service, "?" where nobody has measured it
static int TestQuality() {
    int failures = 0;
    CNetState::Get().SetState(NETSTATE_MAINMENU, 0);
    Frames(6);
    CNetState::Get()._bLAN = true;
    CNetState::Get().SetState(NETSTATE_OPTIMATCH, 0);
    Frames(20);
    const auto word = [](const char *key) { return Shown(LocationGetString(CRC(("UI.Shell.XBox.OptimatchSettings." + std::string(key)).c_str()))); };
    CNetGameSearch &search = CNetManager::Get()._GameSearch;
    const auto expect = [&](const char *what, const std::vector<std::string> &words) {
        std::vector<Text> drawn = Drawn();
        std::erase_if(drawn, [](const Text &t) { return t.x < 305.0f || t.x > 360.0f || t.y < 105.0f || t.y > 300.0f; });
        std::ranges::stable_sort(drawn, {}, &Text::y);
        if (!std::ranges::equal(drawn, words, {}, &Text::text)) {
            std::printf("%s: wrong words for the way:", what);
            for (const Text &t : drawn)
                std::printf(" \"%s\" at %.0f %.0f", t.text.c_str(), static_cast<double>(t.x), static_cast<double>(t.y));
            std::puts("");
            failures++;
        }
    };
    SetFoundGames(4);  // 60, 150, 240 and 330 ms
    Frame();
    expect("local network", {word("Great"), word("Good"), word("Fair"), word("Poor")});
    // A host that has once answered soon is near, however long another answer took.
    SetFoundGames(1);
    CNetGame game;
    game._Player[0]._inAddr.S_un.S_addr = 0x7f000001u;
    game._crcLevel = search._Result[0]._crcLevel;
    search.AddLAN(game, 900);
    Frame();
    expect("a late answer", {word("Great")});
    static constexpr unsigned short ways[] = {1, 100, 250, 400, 0};
    COptiMatchResult results[5] = {};
    XNQOSINFO measured[5] = {};
    search.Reset();
    for (int i = 0; i < 5; i++) {
        measured[i].wRttMinInMsecs = measured[i].wRttMedInMsecs = ways[i];
        results[i].pQosInfo = &measured[i];
        reinterpret_cast<unsigned char &>(results[i].SessionID) = static_cast<unsigned char>(i + 1);
        search.AddMatch(&results[i]);
        search._Result[i]._silent.Start(5000);
    }
    Frame();
    expect("online", {word("Great"), word("Good"), word("Fair"), word("Poor"), "?"});
    // Known only by way of the server: or better, probably, and nothing at all
    using Kind = fsw::warriorspy::Quality::Kind;
    search._Result[1]._sure = Kind::AtLeast;
    search._Result[2]._sure = Kind::Likely;
    search._Result[3]._sure = Kind::Unknown;
    Frame();
    expect("before joining", {word("Great"), word("Good") + "+", "~" + word("Fair"), "?", "?"});
    search.Reset();
    CNetState::Get()._bLAN = false;
    CNetManager::Get().Reset();
    CNetManager::Get().Init();
    CNetState::Get().SetState(NETSTATE_MAINMENU, 0);
    Frames(6);
    return failures;
}

// The lobby of a game made here on the local network, with others that only the lists know
static int TestLobby() {
    int failures = 0;
    CNetManager &manager = CNetManager::Get();
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (!Go({{NETSTATE_MAINMENU, 3}, {NETSTATE_MULTIPLAYERUI, 1}}) || State() != NETSTATE_LANMENU)
        return 1;
    Key(SDL_SCANCODE_DELETE);
    const CCampaign *pMost = &campaigns.GetVersusCampaign(0);
    for (int i = 0; i < campaigns.GetMultiplayerCampaignCount(); i++)
        if (campaigns.GetVersusCampaign(i)._Levels->count > pMost->_Levels->count)
            pMost = &campaigns.GetVersusCampaign(i);
    const CamLevel &level = *pMost->_Levels;
    CNetState::Get().SetLevel(level.displayName);
    CSettings::Get().SetCurrentCampaign(campaigns.GetCampaignFromLevel(level.displayName));
    CSettings::Get()._currentLevel = level.displayName;
    CNetState::Get().Update(NETSTATEEVENT_OK, 0, nullptr);
    for (int i = 0; i < 400 && State() != NETSTATE_FACTIONSELECTION; i++)
        Frame();
    if (State() != NETSTATE_FACTIONSELECTION) {
        std::printf("no lobby, at %d\n", State());
        return failures + 1;
    }
    const auto others = [&](int count) {
        for (int i = 1; i < 8; i++) {
            CNetPlayer &player = manager._game._Player[i];
            player.Clear();
            if (i >= count)
                continue;
            player = manager._game._Player[0];
            player._bLocal = player._bHost = player._bReady = false;
            player._Index = static_cast<uint32_t>(i);
            player._UserID._UniqueID = manager._game._Player[0]._UserID._UniqueID + static_cast<uint32_t>(i);
            player.SetPlayerName(("PLAYER" + std::to_string(i + 1)).c_str());
            manager._keepAliveDropTimer[i].Start(60000);
        }
        manager._game._NumPlayers = static_cast<uint32_t>(count);
    };
    const auto choose = [&](int count) {
        others(count);
        CUIPlayerManager::Get().SetMyFactionName(level.factions[0].name);
    };
    const List lists[] = {
        {"lobbyplayers", NETSTATE_PLAYERS, {1, 2, 8}, others, others, [&](int count) {
            std::vector<std::string> rows{manager._game._Player[0].GetPlayerName()};
            for (int i = 1; i < count; i++)
                rows.push_back("PLAYER" + std::to_string(i + 1));
            return rows;
        }},
        {"factions", NETSTATE_FACTIONSELECTION, {1}, others, others, [&](int) {
            std::vector<std::string> rows;
            for (int i = 0; i < level.count; i++)
                rows.push_back(Shown(pMost->GetString(level.factions[i].displayName)));
            return rows;
        }},
        {"slots", NETSTATE_SLOTSELECTION, {1}, choose, others, [&](int) {
            std::vector<std::string> rows;
            for (int i = 0; i < level.factions[0].count; i++)
                rows.push_back(Shown(pMost->GetString(level.factions[0].slots[i].displayName)));
            return rows;
        }},
        {"priority", NETSTATE_PRIORITYSELECTION, {1}, [&](int count) {
            choose(count);
            CFactionPriority &priority = CUIGameSettings::Get()._factionPriority;
            CUIGameSettings::Get()._factionPriorityCRC = level.factions[0].name;
            priority._slotCount = static_cast<uint32_t>(level.factions[0].count);
            for (int i = 0; i < level.factions[0].count; i++)
                priority._slotCRC[i] = level.factions[0].slots[i].name;
        }, others, [&](int) {
            std::vector<std::string> rows;
            for (int i = 0; i < level.factions[0].count; i++)
                rows.push_back(Shown(pMost->GetString(level.factions[0].slots[i].displayName)));
            return rows;
        }, {}, 460.0f, 8, true},
        {"settings", NETSTATE_SETTINGS, {1}, others, others, [&](int) {
            std::vector<std::string> rows;
            for (int i = 0; i < pMost->_Chapters[0].paramCount; i++)
                if (pMost->_Chapters[0].params[i].count > 0)
                    rows.push_back(Shown(pMost->GetString(pMost->_Chapters[0].params[i].displayName)));
            return rows;
        }},
        {"briefing", NETSTATE_BRIEFING, {1}, choose, others, [&](int) {
            // as the page breaks it, 250 wide; that no word is lost is seen by the lines being neighbours
            std::vector<std::string> rows;
            CUIControl *pLines = FindMenu(CRC("MPGameLobbyBriefingUI"))->GetMenuItemList();
            for (int i = 0; i < pLines->_ControlList.count; i++) {
                const auto *pLine = static_cast<CUIVariableTextControl *>(pLines->GetChild(i));
                rows.push_back(Shown(CUIDataRegistry::Get().GetUnicodeString(pLine->_dataKeyCRC)).substr(0, static_cast<size_t>(pLine->_length)));
            }
            std::string all;
            for (const std::string &row : rows)
                all += row;
            std::string text = Shown(pMost->GetString(level.factions[0].briefingKey));
            for (std::string *one : {&all, &text})
                std::erase_if(*one, [](char c) { return c == ' ' || c == '\n'; });
            if (all != text || rows.empty())
                std::printf("the briefing: \"%s\", expected \"%s\"\n", all.c_str(), text.c_str()), failures++;
            return rows;
        }},
    };
    for (const List &list : lists) {
        for (const TLanguage language : s_Languages) {
            LocationSetLanguage(language);
            for (int count : list.counts)
                failures += ReadList(list, count);
        }
        LocationSetLanguage(LANGUAGE_ENGLISH);
    }
    others(1);
    CNetState::Get().SetState(NETSTATE_FACTIONSELECTION, 0);
    Frames(6);
    for (int i = 0; i < 8 && manager._state == MULTIPLAYER_GAME_STATE_IN_LOBBY; i++)
        if (State() == NETSTATE_LEAVEGAME) {  // asks, and stands on no
            Key(SDL_SCANCODE_RIGHT);
            Press(gamepad::A);
        } else {
            Press(gamepad::B);
        }
    if (!Home()) {
        std::printf("the lobby is not left, at %d\n", State());
        failures++;
    }
    return failures;
}

static int TestLists() {
    int failures = 0;
    CProfileManager &profiles = CProfileManager::Get();
    CLiveManager &live = CLiveManager::Get();
    const auto signIn = [&](int) { live._logon._state = CLiveLogon::LOGON_STATE_ESTABLISHED; };
    const auto games = [](int count) { return Names("GAME %d OF A LONG NAME", count); };
    const auto open = [](int count) {
        CNetState::Get()._bLAN = true;  // both pages search the same way then
        SetFoundGames(count);
    };
    std::vector<std::string> beside;
    for (const char *key : {"Poor", "Fair", "Good", "Great"})
        beside.push_back(Shown(LocationGetString(CRC((std::string("UI.Shell.XBox.OptimatchSettings.") + key).c_str()))));
    for (int i = 0; i < CCampaignManager::Get().GetMultiplayerCampaignCount(); i++)
        beside.push_back(LevelName(CCampaignManager::Get().GetVersusCampaign(i)._Levels->displayName));
    auto &lines = const_cast<std::vector<leaderboards::BoardLine> &>(leaderboards::GetLines());
    s_Before = profiles._currentProfile;

    const std::vector<List> lists = {
        {"lan", NETSTATE_LANMENU, {0, 1, 3, 8, 16}, open, SetFoundGames, games, beside},
        {"online", NETSTATE_OPTIMATCH, {0, 1, 3, 8, 16}, open, SetFoundGames, games, beside},
        {"friends", NETSTATE_FRIENDSLIST, {0, 1, 8, 20}, signIn, [&](int count) {
            signIn(0);
            live._friends._isInit = true;
            live._friends._seen = live_service::GetFriendsRevision();
            live._friends._count = static_cast<uint32_t>(count);
            const std::vector<std::string> names = Names("FRIEND%d", count);
            for (size_t i = 0; i < names.size(); i++) {
                live._friends._friendsArray[i] = {};
                live._friends._friendsArray[i].xuid.qwUserID = i + 1;
                str::Copy(live._friends._friendsArray[i].szGamertag, names[i].c_str(), kNameSize);
            }
        }, [](int count) { return Names("FRIEND%d", count); }, {"FRIENDS", "FRIEND1 IS OFFLINE"}},
        {"recent", NETSTATE_RECENTPLAYERLIST, {0, 1, 8, 16}, signIn, [&](int count) {
            signIn(0);
            CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
            recent._playerCount = count;
            const std::vector<std::string> names = Names("PLAYER%d", count);
            for (size_t i = 0; i < names.size(); i++)
                str::Copy(recent._players[i]._szGamertag, names[i].c_str(), kNameSize);
        }, [](int count) { return Names("PLAYER%d", count); }},
        {"profiles", NETSTATE_PROFILESELECTION, {2, 17}, [&](int count) {
            for (int i = count; count == 2 && i < 17; i++)
                profiles.DeleteProfile(ZeroWideStrT<17>(("SOLDIER " + std::to_string(i)).c_str()));
            for (int i = static_cast<int>(profiles._profileCount); i < count; i++) {
                profiles._newProfile = s_Before;
                profiles._newProfile._name.Set(("SOLDIER " + std::to_string(i)).c_str());
                profiles.AddNewProfile(true);
            }
        }, nullptr, [&](int count) {
            std::vector<std::string> rows{Shown(LocationGetString(CRC(0xc928213a))), "Default", "JOEY 9"};
            for (int i = 2; i < count; i++)
                rows.push_back("SOLDIER " + std::to_string(i));
            std::sort(rows.begin() + 3, rows.end());
            return rows;
        }},
        {"replays", NETSTATE_REPLAYSELECTION, {0, 1, 8}, nullptr, [&](int count) {
            profiles._currentProfile._ReplayCount = static_cast<uint32_t>(count);
            const std::vector<std::string> names = Names("REPLAY %d", count);
            for (size_t i = 0; i < names.size(); i++)
                str::Copy(profiles._currentProfile._replays[i]._name, names[i].c_str(), 64);
        }, [](int count) { return Names("REPLAY %d", count); }, {"SELECT A REPLAY", "{X} DELETE"}},
        {"missions", NETSTATE_RESTART, {1, 12}, [&](int count) {
            if (count == 12)
                profiles.SetAllChaptersDone();
            // with one: the last one chosen is not in the list
            const CCampaign &campaign = CCampaignManager::Get().GetCoopCampaign(0);
            CUIGlobals::Get()._SelectedlevelName = campaign.GetLevel(count == 12 ? 0 : 11).displayName;
        }, nullptr, [](int count) {
            std::vector<std::string> rows;
            AddMissions(rows, count, false);
            return rows;
        }, {}, 310.0f},
        {"levels", NETSTATE_MPCAMPAIGNSELECTION, {12}, [&](int) { profiles.SetAllChaptersDone(); }, nullptr, [](int count) {
            std::vector<std::string> rows{Shown(LocationGetString("UI.Shell.MPLevelSelection.Versus"))};
            for (int i = 0; i < CCampaignManager::Get().GetMultiplayerCampaignCount(); i++)
                rows.push_back(LevelName(CCampaignManager::Get().GetVersusCampaign(i)._Levels->displayName));
            rows.push_back(Shown(LocationGetString("UI.Shell.MPLevelSelection.Coop")));
            AddMissions(rows, count, true);
            return rows;
        }},
        {"searchlevels", NETSTATE_MPOPTIMATCHLEVELSELECTION, {12}, nullptr, nullptr, [](int count) {
            std::vector<std::string> rows{Shown(LocationGetString("UI.Shell.XBox.OptimatchSettings.Any")),
                Shown(LocationGetString("UI.Shell.MPLevelSelection.Versus"))};
            for (int i = 0; i < CCampaignManager::Get().GetMultiplayerCampaignCount(); i++)
                rows.push_back(LevelName(CCampaignManager::Get().GetVersusCampaign(i)._Levels->displayName));
            rows.push_back(Shown(LocationGetString("UI.Shell.MPLevelSelection.Coop")));
            AddMissions(rows, count, true);
            return rows;
        }},
        {"boards", NETSTATE_LEADERBOARDCAMPAIGNSELECTION, {CCampaignManager::Get()._campaignCount}, signIn, nullptr, [](int) {
            std::vector<std::string> rows;
            for (int i = 0; i < CCampaignManager::Get()._campaignCount; i++)
                rows.push_back(Shown(CCampaignManager::Get()._campaigns[i].GetString(CCampaignManager::Get()._campaigns[i]._DisplayName)));
            return rows;
        }},
        {"leaders", NETSTATE_LEADERBOARDDISPLAY, {0, 1, 8, 16}, [&](int count) {
            signIn(0);
            lines.clear();
            const std::vector<std::string> names = Names("LEADER%d", count);
            for (int i = 0; i < count; i++)
                lines.push_back({i + 1, i + 1, names[static_cast<size_t>(i)], 1, 100 - i, {90 - i, 1, 2, 3, 4, 5}, std::vector<int64_t>(32, 1)});
            live._NumStatSpecs = live._LeaderboardSize = static_cast<uint32_t>(count);
            CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
            board._leaderboardType = eLRanks;
            board._listType = eLTop;
            board._bResetToPivot = true;
            board._pivot = board._selectedPlayerIndex = 0;
            board._numEntries = 16;
            board._campaignName = CCampaignManager::Get()._campaigns[0]._DisplayName;
        }, signIn, [](int count) { return Names("LEADER%d", count); }, {"PLAYER", "PERF."}},
        {"drills", NETSTATE_BATTLEDRILLS, {static_cast<int>(g_battledrillsManager._count)}, nullptr, nullptr, [](int count) {
            std::vector<std::string> rows;
            for (int i = 0; i < count; i++)
                rows.push_back(Shown(LocationGetString(g_battledrillsManager._battleDrills[i]._diplayName)));
            return rows;
        }},
        {"films", NETSTATE_BONUSMOVIES, {0, 1, static_cast<int>(CBonusManager::Get()._count)}, [&](int count) {
            profiles._currentProfile._unlockedBonuses = static_cast<unsigned int>((1ull << count) - 1);
        }, nullptr, [](int count) {
            std::vector<std::string> rows;
            for (int i = 0; i < count; i++)
                rows.push_back(Shown(LocationGetString(CBonusManager::Get()._bonus[i]._diplayName)));
            return rows;
        }, {Shown(LocationGetString(CBonusManager::Get()._bonus[0]._displayDescription)), "{A} ACCEPT"}},
    };
    const char *only = std::getenv("ONLY_LIST");
    for (const List &list : lists) {
        if (only && std::string(only) != list.name)
            continue;
        for (const TLanguage language : s_Languages) {
            LocationSetLanguage(language);
            for (int count : list.counts)
                failures += ReadList(list, count);
        }
        LocationSetLanguage(LANGUAGE_ENGLISH);
        failures += ReadStrangers(list, list.counts);
        profiles._currentProfile = s_Before;
        if (list.state == NETSTATE_PROFILESELECTION) {
            list.before(2);
            profiles.SetSelectedProfile(u"JOEY 9");
            profiles.SaveGlobalSettings();
        }
        live._friends._count = 0;
        CUIRecentPlayerManager::Get()._playerCount = 0;
        lines.clear();
        live._NumStatSpecs = live._LeaderboardSize = 0;
        live._logon._state = CLiveLogon::LOGON_STATE_NONE;
        CNetState::Get()._bLAN = false;
        CNetManager::Get().Reset();
        CNetManager::Get().Init();
        CNetState::Get().SetState(NETSTATE_MAINMENU, 0);
        Frames(6);
    }
    return failures;
}

// A picture of the page in every language, for people
static void TakePictures(const std::string &name) {
    if (!g_Pictures)
        return;
    for (const TLanguage language : s_Languages) {
        LocationSetLanguage(language);
        Frames(12);
        display::TakePicture(std::filesystem::path(g_Pictures) / (name + "-" + std::to_string(language) + ".png"));
        Frames(2);
    }
    LocationSetLanguage(LANGUAGE_ENGLISH);
    Frames(4);
}

// The account line runs through the picture and comes in again only once all of it is out, also where the picture shows more
// beside the menus (needs a device)
static int TestAccountLine(const char *key) {
    Failures expect;
    int width = 0, height = 0;
    display::TargetSize(width, height);
    CUIControl &line = *g_BackGround->LiveStatus;
    const auto speak = [](TLanguage language) {
        LocationSetLanguage(language);
        CBackGroundUI::RegisterStrings();
    };
    for (const auto &[across, down] : {std::pair(640, 480), std::pair(960, 544)}) {
        display::SetHiddenSize(across, down);
        Frames(2);
        const float side = 320.0f * (XBVideo::GetVideo()->GetWide() - 1.0f);
        if (across == 960 && side == 0.0f)
            break;
        for (const TLanguage language : s_Languages) {
            speak(language);
            ZeroVector3 place(40.0f, 0.0f, 0.0f);
            line.SetPosition(place);
            const std::vector<Text> drawn = Drawn();
            const auto text = std::ranges::find_if(drawn, [&](const Text &t) { return t.y >= 300.0f && t.text == Shown(LocationGetString(key)); });
            expect("the account line", text != drawn.end(), true);
            if (text == drawn.end())
                continue;
            if (g_Pictures)
                display::TakePicture(std::filesystem::path(g_Pictures) / ("line-" + std::to_string(across) + "-" + std::to_string(language) + ".png"));
            float x = 0.0f, end = 0.0f;
            for (int i = 0; i < 1000 && (x = line._mat.posit___.x) <= 40.0f; i++, Frame())
                end = x + static_cast<float>(text->width);
            expect("it leaves the picture as a whole", end <= -side && end > -side - 3.0f, true);
            expect("it comes in at the other side", x > 637.0f + side, true);
        }
    }
    display::SetHiddenSize(width, height);
    speak(LANGUAGE_ENGLISH);
    Frames(4);
    return expect.count;
}

// The page with the card: from the online menu and from the account page, with a browser that opens, one that doesn't, none
static int TestDiscord() {
    Failures expect;
    std::string asked;
    bool bOpens = false;
    const auto failed = [] {
        const std::vector<Text> drawn = Drawn();
        return std::ranges::any_of(drawn, [](const Text &t) { return t.text.find("could not") != std::string::npos; });
    };
    fsw::discord::SetLinkOpener([&](const char *url) { return asked = url, bOpens; }, true);
    CLiveManager::Get()._logon._state = CLiveLogon::LOGON_STATE_ESTABLISHED;
    CNetState::Get().SetState(NETSTATE_MPMAINMENU, 0);
    CNetState::Get()._Flow->_CurrentAddress = 0x06e;
    Frames(20);
    TakePictures("online");
    expect("the entry", Select(7), true);
    Press(gamepad::A);
    expect("the page", State(), NETSTATE_DISCORD);
    TakePictures("discord");
    expect("no message yet", failed(), false);
    expect("its first entry", Selected(), 0);
    Press(gamepad::A);
    fsw::discord::Finish();
    Frames(4);
    expect("the link", asked, fsw::discord::kUrl);
    expect("the message", failed(), true);
    TakePictures("discord-failed");
    expect("Back", Select(1), true);
    Press(gamepad::A);
    expect("the online menu again", State(), NETSTATE_MPMAINMENU);
    Select(7);
    Press(gamepad::A);
    expect("the message is gone", failed(), false);
    bOpens = true;
    asked.clear();
    Key(SDL_SCANCODE_RETURN);
    fsw::discord::Finish();
    Frames(4);
    expect("the link once more", asked, fsw::discord::kUrl);
    expect("no message", failed(), false);
    Key(SDL_SCANCODE_ESCAPE);
    expect("Escape", State(), NETSTATE_MPMAINMENU);
    CLiveManager::Get()._logon._state = CLiveLogon::LOGON_STATE_NONE;
    CNetState::Get().SetState(NETSTATE_MAINMENU, 0);
    CNetState::Get()._Flow->_CurrentAddress = 0x01a;
    Frames(20);

    // Without an account; no way to open a link: BACK alone
    fsw::discord::SetLinkOpener({}, false);
    if (!Go({{NETSTATE_MAINMENU, 3}, {NETSTATE_MULTIPLAYERUI, 0}, {NETSTATE_CHOOSEACCOUNT, 0}}))
        return expect.count + 1;
    TakePictures("account");

    // The accounts' file is there, but it can't be read: said on the page and in the line below it
    const auto answers = [] {
        Frames(4);
        std::set<int> heights;  // the page's text wraps: the watcher gets it as a whole and by lines
        for (const Text &text : Drawn())
            if (text.text == "The accounts cannot be opened now. None is lost.")
                heights.insert(static_cast<int>(text.y));
        return static_cast<int>(heights.size());
    };
    expect("nothing to say about the accounts", answers(), 0);
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("th-menu-accounts-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(folder);
    live_service::Begin(folder);
    expect("the accounts can't be read", answers(), 2);
    for (const TLanguage language : s_Languages) {
        LocationSetLanguage(language);
        Frames(4);
        const std::vector<Text> drawn = Drawn();
        const auto at = [&, line = 300.0f](const char *key) {
            return std::ranges::find_if(drawn, [&](const Text &t) { return t.y < line && t.text == Shown(LocationGetString(key)); });
        };
        const auto entry = at("ui.port.discord.join"), answer = at("ui.port.account.unreachable");
        expect("the answer lies between the last entry and the line below", entry != drawn.end() && answer != drawn.end() &&
                answer->y >= entry->y + static_cast<float>(entry->height) && answer->y + static_cast<float>(answer->height) < 300.0f &&
                answer->x > 40.0f && answer->x + static_cast<float>(answer->width) < 600.0f, true);
    }
    LocationSetLanguage(LANGUAGE_ENGLISH);
    TakePictures("accounts-unreachable");
    expect.count += TestAccountLine("ui.port.account.unreachable");
    std::filesystem::remove(folder);
    live_service::Hurry();
    expect("they can be read again", answers(), 0);
    live_service::End();

    Select(4);
    Press(gamepad::A);
    expect("from the account page", State(), NETSTATE_DISCORD);
    expect("BACK alone", Selected(), 1);
    const std::vector<Text> drawn = Drawn();
    expect("no OPEN LINK", std::ranges::any_of(drawn, [](const Text &t) { return t.text == "OPEN LINK"; }), false);
    Press(gamepad::A);
    expect("the account page again", State(), NETSTATE_GAMESPY_LOGIN);
    fsw::discord::SetLinkOpener([](const char *) { return false; }, true);  // for the walk
    Home();
    return expect.count;
}

// The page of the cloud save with every text it has, in every language: nothing reaches the entries or leaves the screen
static int TestCloudPages() {
    Failures expect;
    CNetState::Get().SetState(NETSTATE_PROFILESELECTION, 0);
    CNetState::Get()._Flow->_CurrentAddress = 0x011;
    Frames(20);
    Select(1);
    TakePictures("profiles");
    if (!g_Pictures) {  // without an account both lead to the sign-in and back; keys, buttons and the pointer on the legend
        const std::pair<const char *, std::function<void()>> ways[] = {{"PageUp", [] { Key(SDL_SCANCODE_PAGEUP); }},
                {"PageDown", [] { Key(SDL_SCANCODE_PAGEDOWN); }}, {"L", [] { Press(gamepad::LEFT_TRIGGER); }},
                {"R", [] { Press(gamepad::RIGHT_TRIGGER); }}, {"UPLOAD", [] { Click(110, 390); }}, {"DOWNLOAD", [] { Click(535, 390); }}};
        for (const auto &[name, go] : ways) {
            Select(1);
            go();
            expect(name, State(), NETSTATE_CHOOSEACCOUNT);
            Reach(NETSTATE_PROFILESELECTION, gamepad::B, 1);
            Press(-1);
            expect("back", State(), NETSTATE_PROFILESELECTION);
        }
        Select(0);
        Key(SDL_SCANCODE_PAGEUP);
        Click(110, 390);
        expect("a new profile can't be uploaded", State(), NETSTATE_PROFILESELECTION);
    }
    CNetState::Get().SetState(NETSTATE_CLOUDSAVE, 0);
    CNetState::Get()._Flow->_CurrentAddress = 0x15d;
    Frames(20);
    expect("without an account it doesn't ask", cloud_menu::GetLegend(), eProceed);
    for (const char *name : {"confirmupload", "confirmreplace", "confirmdownload", "confirmbackup", "uploaded", "downloaded", "empty", "denied",
                 "limited", "full", "toolarge", "unavailable", "suspended", "failed", "damaged", "newer", "older", "noroom", "notwritten",
                 "unreadable", "foreign"}) {
        const bool bQuestion = !std::strncmp(name, "confirm", 7);
        for (const TLanguage language : s_Languages) {
            LocationSetLanguage(language);
            cloud_menu::ShowExample((std::string("ui.port.cloud.") + name).c_str(), !std::strstr(name, "down") && !std::strstr(name, "backup"));
            Frames(8);
            const std::vector<Text> drawn = Drawn();
            const auto text = std::ranges::min_element(drawn, {}, [](const Text &t) { return std::fabs(t.y - 100.0f); });
            const float bottom = text == drawn.end() ? 999.0f : text->y + static_cast<float>(text->height);
            if (bottom > (bQuestion ? 250.0f : 290.0f) || text->x < 60.0f || text->x + static_cast<float>(text->width) > 580.0f) {
                std::printf("%s, language %d: %g to %g, down to %g\n", name, language, text->x, text->x + static_cast<float>(text->width), bottom);
                expect("a text in its place", false, true);
            }
            const bool bEntries = std::ranges::any_of(drawn, [](const Text &t) { return t.text == Shown(LocationGetString("ui.globals.commands.cancel")); });
            expect("the entries are there for a question alone", bEntries, bQuestion);
            if (g_Pictures && (bQuestion || !std::strcmp(name, "unavailable") || !std::strcmp(name, "toolarge"))) {
                display::TakePicture(std::filesystem::path(g_Pictures) / ("cloud-" + std::string(name) + "-" + std::to_string(language) + ".png"));
                Frames(2);
            }
        }
    }
    LocationSetLanguage(LANGUAGE_ENGLISH);
    cloud_menu::ShowExample("ui.port.cloud.confirmupload", true);
    Frames(8);
    expect("the question's first entry", Selected(), 1);
    Key(SDL_SCANCODE_UP);
    expect("Up", Selected(), 0);
    Key(SDL_SCANCODE_RETURN);
    expect("Cancel", State(), NETSTATE_PROFILESELECTION);
    Home();
    return expect.count;
}

// A text of the page that is up in its place, above `lowest`; all that is drawn
static std::vector<Text> Look(Failures &expect, const std::string &name, const wchar *beginning, float lowest) {
    Frames(8);
    const std::vector<Text> drawn = Drawn();
    const std::string wanted = Shown(beginning).substr(0, 8);
    const auto text = std::ranges::find_if(drawn, [&](const Text &t) { return t.text.starts_with(wanted); });
    const float bottom = text == drawn.end() ? 999.0f : text->y + static_cast<float>(text->height);
    if (bottom > lowest || text->x < 60.0f || text->x + static_cast<float>(text->width) > 580.0f) {
        std::printf("%s: down to %g\n", name.c_str(), bottom);
        expect("a text in its place", false, true);
    }
    if (g_Pictures) {
        display::TakePicture(std::filesystem::path(g_Pictures) / ("unread-" + name + ".png"));
        Frames(2);
    }
    return drawn;
}

// What is there and can't be read now: a profile, whose page has two entries; a part of one; a saved game; a replay. Each
// text in every language in its place, above the entries or the buttons
static int TestUnreadPages() {
    Failures expect;
    CProfileManager &profiles = CProfileManager::Get();
    CNetState::Get().SetState(NETSTATE_PROFILEUNREAD, 0);
    CNetState::Get()._Flow->_CurrentAddress = 0x163;
    for (const wchar *profile : {u"Default", u"WWWWWWWWWWWWWWW"})
        for (const TLanguage language : s_Languages) {
            LocationSetLanguage(language);
            profiles._unreadProfile.Set(profile);
            const std::vector<Text> drawn = Look(expect, Narrow(profile).substr(0, 1) + std::to_string(language), LocationGetString("ui.port.unread.profile"), 215.0f);
            for (const char *key : {"ui.globals.commands.retry", "ui.port.unread.play"})
                expect(key, std::ranges::any_of(drawn, [&](const Text &t) { return t.text == Shown(LocationGetString(key)); }), true);
        }
    LocationSetLanguage(LANGUAGE_ENGLISH);
    expect("at first", Selected(), 0);
    Key(SDL_SCANCODE_DOWN);
    expect("Down", Selected(), 1);
    Key(SDL_SCANCODE_ESCAPE);
    expect("Back", State(), NETSTATE_PROFILESELECTION);
    const auto everywhere = [&](const char *name, enetstate page, uint16_t address, const char *key, enetstate after) {
        CNetState::Get().SetState(page, 0);
        CNetState::Get()._Flow->_CurrentAddress = address;
        for (const TLanguage language : s_Languages) {
            LocationSetLanguage(language);
            Look(expect, name + std::to_string(language), LocationGetString(key), 410.0f);
        }
        LocationSetLanguage(LANGUAGE_ENGLISH);
        Key(SDL_SCANCODE_RETURN);
        expect(name, State(), after);
    };
    CLoadSaveManager::s_Last = CLoadSaveManager::UNREADABLE;
    everywhere("save", NETSTATE_SAVECORRUPTMSG, 0x02b, "ui.port.unread.file", NETSTATE_PLAYMENU);
    everywhere("replay", NETSTATE_REPLAYCORRUPTMSG, 0x031, "ui.port.unread.file", NETSTATE_REPLAYSELECTION);
    CLoadSaveManager::s_Last = CLoadSaveManager::READABLE;
#ifndef _WIN32
    {
        const UnreadFile priority(saves::Path(profiles._currentProfile._name.GetString()) / "Priority", Unread::LOOK);
        profiles.SetSelectedProfile(std::u16string(profiles._currentProfile._name.GetString()).c_str());
        everywhere("part", NETSTATE_PROFILECORRUPT, 0x018, "ui.port.unread.part", NETSTATE_MAINMENU);
    }
    profiles.SetSelectedProfile(std::u16string(profiles._currentProfile._name.GetString()).c_str());
#endif
    Home();
    return expect.count;
}

// The options' file while it can't be read. The game has the standard ones and says once that a change won't be kept;
// nobody writes the file; and once it can be read again, what the player has changed goes into it and nothing else
static int TestUnreadOptions([[maybe_unused]] const std::filesystem::path &file) {
    Failures expect;
#ifndef _WIN32
    const settings::Display &now = settings::Current();
    const auto read = [&] {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto change = [&](int entry) {  // (-1: only there and back)
        if (Go({{NETSTATE_MAINMENU, 1}, {NETSTATE_OPTIONS, 3}}) && entry >= 0 && Select(entry))
            Key(SDL_SCANCODE_RETURN);
        Key(SDL_SCANCODE_ESCAPE);
        Frames(4);
    };
    const std::string before = read();
    const std::string own = "[display]\nvsync = 0\nfps_limit = 60\nsmooth_motion = 1\n\n[controls]\ncamera_sensitivity = 77\n\n[own]\nkept = a b\n";
    for (const Unread how : {Unread::LOOK, Unread::READ}) {
        std::ofstream(file, std::ios::binary) << own;
        auto unread = std::make_optional<UnreadFile>(file, how);
        settings::Load(file);
        expect("the standard rate", now.vsync && !now.fps, true);
        change(4);
        expect("smooth motion", now.smooth, false);
        expect("it says so", State(), NETSTATE_OPTIONSUNSAVED);
        for (const TLanguage language : s_Languages) {
            LocationSetLanguage(language);
            Look(expect, "options" + std::to_string(language), LocationGetString("ui.port.unread.options"), 410.0f);
        }
        LocationSetLanguage(LANGUAGE_ENGLISH);
        Key(SDL_SCANCODE_RETURN);
        expect("on", State(), NETSTATE_OPTIONS);
        change(4);
        change(4);
        expect("only once", State(), NETSTATE_OPTIONS);
        expect("nobody has written it", unread->IsUntouched(), true);
        unread.reset();
        expect("as it was", read() == own, true);
        change(-1);
        const std::string is = read();
        const size_t at = is.find("[display]"), changed = own.find("smooth_motion = 1");
        expect("only the player's change", at != std::string::npos && is.substr(at) == std::string(own).replace(changed, 17, "smooth_motion = 0"), true);
        unread.emplace(file, how);
        change(4);
        expect("it says so again", State(), NETSTATE_OPTIONSUNSAVED);
        Key(SDL_SCANCODE_RETURN);
        expect("on again", State(), NETSTATE_OPTIONS);
        unread.reset();
        change(-1);
    }
    // A damaged one: what it still says counts, the rest is standard, and the next save makes it whole
    std::ofstream(file, std::ios::binary) << "[own]\nkept = a b\n\n[controls]\ncamera_sensitivity = 77\n\n[display]\nvsync = 0\nfps_li";
    settings::Load(file);
    expect("what a damaged one says", !now.vsync && !now.fps, true);
    change(4);
    expect("no word about it", State(), NETSTATE_OPTIONS);
    const fsw::ini::Document whole = fsw::ini::parse(read());
    for (const auto &[section, key, value] : {std::array{"own", "kept", "a b"}, {"controls", "camera_sensitivity", "77"}, {"display", "vsync", "0"},
                 {"display", "fps_limit", "0"}, {"display", "smooth_motion", "0"}})
        expect(key, whole.find(section, key) ? *whole.find(section, key) : "nothing", value);
    std::ofstream(file, std::ios::binary) << before;
    settings::Load(file);
    Home();
#endif
    return expect.count;
}

// The next start of the game: what is still there
static int TestNextStart() {
    Failures expect;
    const CProfileManager &profiles = CProfileManager::Get();
    const CVideoOptions &video = profiles.GetVideoOptions();
    expect("profiles", CProfileManager::Get().GetProfileCount(), 2);
    expect("the profile", Narrow(CProfileManager::Get().GetCurrentProfileName()._buf), "JOEY 9");
    expect("Subtitles", video._bSubtitles, 1);
    if (EntryOf("VideoOptionsUI", "Brightness") >= 0)
        expect("Brightness", video._gamma, 224);
    expect("Music", static_cast<double>(profiles.GetAudioOptions()._musicVolume), 0.8, 0.001);
    expect("Vibration", profiles.GetControllerOptions()._bRumble, 0);
    // away with it
    if (!Go({{NETSTATE_MAINMENU, 4}}))
        return 1;
    Select(2);
    expect("the second of the list", Narrow(CProfileManager::Get().GetProfileName(1)), "JOEY 9");
    Key(SDL_SCANCODE_DELETE);
    expect("Delete", State(), NETSTATE_PROFILEDELETECONFIRM);
    Select(1);
    Key(SDL_SCANCODE_RETURN);
    expect("Yes", State(), NETSTATE_PROFILESELECTION);
    expect("profiles left", CProfileManager::Get().GetProfileCount(), 1);
    return expect.count;
}

int main(int argc, char **argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    g_Install = Install();
    if (mode == "--walk" || mode == "--port-pages")
        g_Pictures = argv[2];
    const bool bNextStart = mode == "--next-start";
    const std::filesystem::path user = bNextStart ? std::filesystem::path(argv[2]) : NewUserFolder();
    int failures = 0;
    if (!Start(user, g_Pictures ? std::filesystem::path(g_Pictures) / "page" : std::filesystem::path())) {
        std::printf("no main menu, state %d\n", State());
        failures++;
    } else if (bNextStart) {
        failures += TestNextStart();
    } else if (mode == "--port-pages") {
        failures += TestDiscord() + TestCloudPages() + TestUnreadPages() + TestUnreadOptions(user / "fswth.ini");
    } else {
        failures += TestKeyboardAndMouse();
        failures += TestProfile();
        failures += TestDisplay(user / "fswth.ini");
        failures += TestExamples();
        failures += TestQuality() + TestLists() + TestLobby() + TestDiscord() + TestCloudPages() + TestUnreadPages() + TestUnreadOptions(user / "fswth.ini");
        std::string next = "\"" + std::string(argv[0]) + "\" --next-start \"" + user.string() + "\"";
#ifdef _WIN32
        next = "\"" + next + "\"";  // cmd takes the outer pair away
#endif
        failures += std::system(next.c_str()) != 0;
        if (mode != "--input")
            failures += TestAllMenus() + Compare(Walk({NETSTATE_DIFFICULTY, NETSTATE_LEVELLOADING, NETSTATE_NETWORKERROR})) + s_TextFailures + s_ArrowFailures;
    }
    End(failures, bNextStart ? std::filesystem::path() : user);
}
