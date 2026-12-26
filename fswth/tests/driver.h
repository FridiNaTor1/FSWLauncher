#pragma once
// For tests of the whole program: no window, no sound, 33 ms a frame, a user folder of their own; buttons, keys and the
// pointer are given frame by frame.
#include <SDL.h>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "engine/platform/fatal.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/InitHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/StandingScene.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/wire.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/gamepad.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/ui/menusystem/CStateUpdate.h"
#include "fswth/ui/menusystem/SplitScreenMenu.h"
#include "platform/input_frame.h"

namespace fswth::driver {

inline constexpr int UP = gamepad::UP << 8, DOWN = gamepad::DOWN << 8, LEFT = gamepad::LEFT << 8, RIGHT = gamepad::RIGHT << 8,
        START = gamepad::START << 8;

inline fsw::input::InputFrame g_Input;  // keyboard and mouse
inline bool g_Devices = false;          // before Start: SDL's controllers and events count, not g_Input
inline bool g_RealTime = false;         // before Start: several machines play together, faster or slower than the clock
inline bool g_Lan = false;          // before Start: the network's own port, for machines that are not all this one
inline unsigned g_SoundClock = 1;       // before Start: sound_output::Options::clock
inline gamepad::State g_Pad;            // what is held besides the button of Frame

// With several players: the page of the window whose turn it is, unless the machine has one that is for all
inline bool IsMachinePage() {
    const enetstate state = CNetState::_Flow[0]._State;
    return state != NETSTATE_SINGLEPLAYERLOOP && state != NETSTATE_MULTIPLAYERLOOP;
}

inline enetstate State() {
    return IsMachinePage() ? CNetState::_Flow[0]._State : CNetState::Get().GetState();
}

inline int Selected() {
    const local_players::Scope turn(IsMachinePage() ? 0 : local_players::Current(), IsMachinePage() ? 0 : local_players::CurrentShell());
    CUIMenu *menu = CStateUpdate::Get()._pCurrentMenu;
    return menu ? menu->GetSelectedControlIndex() : -1;
}

// Whether the arrows come from every entry that is shown to every other one. Looked at on each page that any test shows,
// again whenever it shows other entries; End() counts what was not reached.
inline int g_Unreached = 0;

inline std::vector<bool> ShownEntries(CUIMenuItemList &list) {
    std::vector<bool> shown;
    for (auto it = list._ControlList.GetHead(); it; ++it)
        shown.push_back(*it && (*it)->_bSelectable && (*it)->Visible(0, true));
    return shown;
}

// Whether the entry a press has led to stands where the arrow points (0 down, 1 up, 2 left, 3 right), in lists with columns;
// in others Up and Down go through all entries one after the other. Entries the list places itself all have the same place.
inline bool Follows(CUIMenuItemList &list, int from, int to, int way) {
    if (!list.GetItemPlacementForScrollFlag())
        return true;
    const ZeroVector3 a = list.GetChild(from)->GetPosition(), b = list.GetChild(to)->GetPosition();
    const float dx = b.x - a.x, dy = b.y - a.y;
    return way == 0 ? dy >= 0.0f : way == 1 ? dy <= 0.0f : dx == 0.0f ? dy == 0.0f : way == 2 ? dx < 0.0f : dx > 0.0f;
}

// ways[i]: the entries one press leads to from entry i. Returns the number of entries not reached from another one.
inline int CountUnreached(const char *how, const std::vector<bool> &shown, const std::vector<std::vector<int>> &ways) {
    int failures = 0;
    for (size_t from = 0; from < shown.size(); from++) {
        if (!shown[from])
            continue;
        std::vector<bool> reached(shown.size());
        std::vector<int> open{static_cast<int>(from)};
        reached[from] = true;
        for (size_t n = 0; n < open.size(); n++)
            for (int to : ways[static_cast<size_t>(open[n])])
                if (!reached.at(static_cast<size_t>(to))) {
                    reached[static_cast<size_t>(to)] = true;
                    open.push_back(to);
                }
        for (size_t to = 0; to < shown.size(); to++)
            if (shown[to] && !reached[to]) {
                std::printf("page %d, %s: entry %zu is not reached from entry %zu\n", State(), how, to, from);
                failures++;
            }
    }
    return failures;
}

// Whether Up or Down stays because the rest of the column is grey or hidden, though an entry stands further that way
inline bool StopsAtHidden(CUIMenuItemList &list, const std::vector<bool> &shown, int from, int to, bool down) {
    const int rows = list.GetItemsInColumn(), row = rows ? from % rows : 0, count = static_cast<int>(shown.size());
    if (to != from || !list.GetItemPlacementForScrollFlag() || !rows || (down ? row == rows - 1 || from == count - 1 : row == 0))
        return false;
    for (int i = 0; i < count; i++)
        if (const float way = list.GetChild(i)->GetPosition().y - list.GetChild(from)->GetPosition().y; shown[static_cast<size_t>(i)] && (down ? way > 0.5f : way < -0.5f))
            return true;
    return false;
}

inline int TryArrows(const char *how, CUIMenuItemList &list, const std::vector<bool> &shown) {
    const int before = list.GetSelectedItemIndex();
    int stops = 0;
    std::vector<std::vector<int>> ways(shown.size());
    for (size_t i = 0; i < ways.size(); i++)
        for (int way = 0; shown[i] && way < (list.GetItemPlacementForScrollFlag() ? 4 : 2); way++) {
            list.SetSelectedItem(static_cast<int>(i));
            way == 0 ? list.MoveDown() : way == 1 ? list.MoveUp() : way == 2 ? list.MoveLeft() : list.MoveRight();
            if (way < 2 && StopsAtHidden(list, shown, static_cast<int>(i), list.GetSelectedItemIndex(), way == 0)) {
                std::printf("page %d, %s: %s stops at entry %zu\n", State(), how, way ? "Up" : "Down", i);
                stops++;
            }
            if (const int to = list.GetSelectedItemIndex(); to >= 0 && Follows(list, static_cast<int>(i), to, way))
                ways[i].push_back(to);
        }
    list.SetSelectedItem(before);
    return stops + CountUnreached(how, shown, ways);
}

inline void WatchPages() {
    static std::vector<std::pair<CRC, std::vector<bool>>> s_Seen;
    static std::pair<CRC, std::vector<bool>> s_Last;
    if (frame::Count() % 8)
        return;
    const local_players::Scope turn(IsMachinePage() ? 0 : local_players::Current(), IsMachinePage() ? 0 : local_players::CurrentShell());
    CUIMenu *menu = CStateUpdate::Get()._pCurrentMenu;
    CUIMenuItemList *list = menu ? menu->GetMenuItemList() : nullptr;
    if (!list)
        return;
    const std::pair<CRC, std::vector<bool>> now{menu->_nameCRC, ShownEntries(*list)};
    const bool stays = s_Last == now;
    s_Last = now;
    if (!stays || std::ranges::find(s_Seen, now) != s_Seen.end())
        return;
    s_Seen.push_back(now);
    if (std::getenv("FSWTH_PAGES"))
        std::printf("page %d %08x: %d of %zu entries\n", State(), menu->_nameCRC.crc, static_cast<int>(std::ranges::count(now.second, true)), now.second.size());
    if (list->GetSelectedItemIndex() >= 0) {
        g_Unreached += TryArrows("arrows", *list, now.second);
    } else if (std::ranges::count(now.second, true) > 1) {  // the arrows lead from the one that is selected
        std::printf("page %d: none of its entries is selected\n", State());
        g_Unreached++;
    }
}

inline void Frame(int button = -1) {
    frame::SetInput(g_Input);
    frame::Begin();
    gamepad::State pad = g_Pad;
    pad.connected = true;
    if (button >= 0 && button < gamepad::ANALOG_COUNT)
        pad.analog[button] = 255;
    else if (button >= 0)
        pad.buttons = static_cast<uint16_t>(button >> 8);
    gamepad::Set(0, pad);
    CApplicationManager::Get().Run();
    WatchPages();
}

inline void Press(int button, int wait = 40) {
    for (int i = 0; i < 3; i++)
        Frame(button);
    for (int i = 0; i < wait; i++)
        Frame();
}

// Presses the button until the state is there. False: it does not come.
inline bool Reach(enetstate wanted, int button, int presses = 60) {
    for (int i = 0; i < presses && State() != wanted; i++) {
        for (int n = 0; n < 3 && State() != wanted; n++)
            Frame(button);
        for (int n = 0; n < 40 && State() != wanted; n++)
            Frame();
    }
    return State() == wanted;
}

// Keyboard and mouse: the pad is what the port makes of them
inline void Frames(int count) {
    for (int i = 0; i < count; i++) {
        frame::SetInput(g_Input);
        frame::Begin();
        CApplicationManager::Get().Run();
        WatchPages();
    }
}

inline void PointAt(int x, int y) {
    g_Input.kbm.mouseX = x;
    g_Input.kbm.mouseY = y;
    g_Input.kbm.hasMousePosition = true;
    Frames(3);
}

inline void Click(int x, int y, int button = SDL_BUTTON_LEFT) {
    PointAt(x, y);
    g_Input.kbm.mouseButtons = 1u << button;
    Frames(3);
    g_Input.kbm.mouseButtons = 0;
    Frames(30);
}

inline void Key(int key) {
    g_Input.kbm.setKey(key, true);
    Frames(3);
    g_Input.kbm.setKey(key, false);
    Frames(20);
}

inline void Type(const char *text) {
    for (; *text; text++)
        Key(*text == ' ' ? SDL_SCANCODE_SPACE : *text == '0' ? SDL_SCANCODE_0 :
                *text <= '9' ? SDL_SCANCODE_1 + *text - '1' : SDL_SCANCODE_A + *text - 'A');
}

inline std::string Narrow(const wchar *text) {
    std::string s;
    for (; text && *text; text++)
        s += static_cast<char>(*text);
    return s;
}

// The test's data, or the end of it with "skipped"
inline const char *Install() {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        std::exit(77);
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 1024);
    return install;
}

// Removes a folder of this test, and those whose names go on after its, when the test has ended, however it ended
inline void RemoveAtEnd([[maybe_unused]] const std::filesystem::path &folder) {
#ifndef _WIN32
    int ends[2];
    if (pipe(ends))
        return;
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    if (fork()) {  // the other end is closed with this program
        close(ends[0]);
        return;
    }
    setsid();
    for (int file = 0; file < 1024; file++)
        if (file != ends[0])
            close(file);
    char nothing;
    while (read(ends[0], &nothing, 1) < 0 && errno == EINTR) {}
    std::error_code ignored;
    std::vector<std::filesystem::path> own;
    for (const auto &entry : std::filesystem::directory_iterator(folder.parent_path(), ignored))
        if (entry.path().filename().string().starts_with(folder.filename().string()))
            own.push_back(entry.path());
    for (const std::filesystem::path &path : own)
        std::filesystem::remove_all(path, ignored);
    _exit(0);
#endif
}

inline std::filesystem::path NewUserFolder() {
    const std::filesystem::path user = std::filesystem::temp_directory_path() / ("th_test_" + std::to_string(std::random_device()()) + "_");
    std::filesystem::create_directories(user);
    RemoveAtEnd(user);
    return user;
}

// The program's start. `pictures`: the names of pictures that TakePicture is asked for; `menu`: go on to the main menu;
// `level`: a level's pak to begin with in place of the title
inline bool Start(const std::filesystem::path &user, const std::filesystem::path &pictures = {}, bool menu = true,
        const char *level = nullptr) {
    // A port of this test's own: nobody else's game is to be in its list.
    if (!g_Lan)
        wire::SetTestPort(static_cast<uint16_t>(40000 + std::random_device{}() % 9000));
    fsw::fatal::watch();
    files::SetDataFolder(Install());
    files::SetUserFolder(user);
    SetUnportedQuiet(true);
    display::Options picture;
    picture.hidden = true;
    picture.screenshot = pictures;
    if (const char *between = std::getenv("SUBFRAMES")) {  // N:FIRST-LAST: of these steps N pictures each, for a look at the ways between two steps
        unsigned first = 0, last = 0;
        std::sscanf(between, "%d:%u-%u", &picture.subframes, &first, &last);
        for (unsigned i = first; i <= last; i++)
            picture.screenshotFrames.push_back(i);
    }
    if (const char *rate = std::getenv("PICTURE_EACH"); rate && !picture.pictures.Read(rate))  // runtime/display.h: 5:2, none, uneven
        return false;
    if (const char *size = std::getenv("SIZE"))  // of the pictures, 1920x1080
        std::sscanf(size, "%dx%d", &picture.width, &picture.height);
    if (const char *values = std::getenv("PICTURE")) {  // samples, anisotropy, render scale, FSR: 4,16,50,1
        display::Picture look;
        int fsr = 0;
        std::sscanf(values, "%d,%d,%d,%d", &look.samples, &look.anisotropy, &look.scale, &fsr);
        look.fsr = fsr != 0;
        display::SetPicture(look);
    }
    frame::Options options;
    options.hidden = true;
    options.devices = g_Devices;
    options.step = 33;
    options.realTime = g_RealTime;
    sound_output::Options sound;
    sound.device = false;
    sound.clock = g_SoundClock;
    if (const char *ways = std::getenv("PICTURE_WAYS"); ways && !picture::Set(ways))  // runtime/picture.h: occlusion=1,beside=1
        return false;
    // Every picture is drawn as ever, and what would be known from the ones before compared with it (End). KNOWN_DRAWS=0: not
    const char *check = std::getenv("KNOWN_DRAWS");
    XBKnownDraws::Get()._bCheck = !check || *check != '0';
    // The same with the answers that the game keeps from one step to the next. KEPT_ANSWERS=0: not, as in the game itself
    const char *answers = std::getenv("KEPT_ANSWERS");
    ZeroObject::s_bCheckSettled = CHavokUtils::s_bCheckBlocked = hkWorld::s_bCheckRays = CScriptManager::s_bCheckConditions =
            !answers || *answers != '0';
    if (!display::Init(picture) || !frame::Init(options))
        return false;
    sound_output::Init(sound);
    ApplicationInit();
    if (level)
        CSettings::Get().SetCommandLineLevel(level);
    CSettings::Get().LoadShell();
    CApplicationManager::Get().Init();
    CApplicationManager::Get().ContextSwitch("Shell");
    if (!menu)
        return true;
    return Reach(NETSTATE_MAINMENU, START, 20) || Reach(NETSTATE_MAINMENU, gamepad::A);
}

// From the main menu to the Play menu with one of the twelve missions (0..11) of its page Restart; then gamepad::A begins it
inline bool ChooseMission(int mission) {
    // a page with two columns
    const auto select = [](int entry) {
        for (int i = 0; i < 8 && Selected() != entry; i++)
            Press(entry ? i & 1 ? RIGHT : DOWN : i & 1 ? LEFT : UP);
        return Selected() == entry;
    };
    CProfileManager::Get().SetAllChaptersDone();
    const auto open = [](enetstate page, int presses) {
        const bool is = Reach(page, gamepad::A, presses);
        Press(-1);  // until the page takes buttons
        return is;
    };
    if (!open(NETSTATE_PLAYMENU, 1) || !select(3) || !open(NETSTATE_RESTART, 1))
        return false;
    for (int i = 0; i < 12 && Selected() > 2; i++)  // the page stays where it was left; 2 is its first mission
        Press(UP);
    for (int i = 0; i < mission; i++)
        Press(DOWN);
    Press(gamepad::A);
    return open(NETSTATE_PLAYMENU, 3) && select(0);
}

// In lists of one or more columns
inline bool SelectEntry(int entry) {
    const auto move = [&](int button) {
        for (int before = -1; Selected() != entry && Selected() != before;) {
            before = Selected();
            Press(button, 12);
        }
        return Selected() == entry;
    };
    for (int column = 0; column < 4; column++) {
        if (move(DOWN) || move(UP) || (!column && move(LEFT)))
            return true;
        Press(RIGHT, 12);
    }
    return Selected() == entry;
}

// From the main menu through MULTIPLAYER, SPLIT SCREEN into this mission or map with so many players
inline bool ChooseTogether(CRC level, int players) {
    CProfileManager::Get().SetAllChaptersDone();
    const auto open = [](enetstate page, int entry) {
        return SelectEntry(entry) && Reach(page, gamepad::A, 1) && (Press(-1), true);
    };
    if (!open(NETSTATE_MULTIPLAYERUI, 3) || !open(NETSTATE_SPLITSCREEN, 2) || !open(NETSTATE_MPCAMPAIGNSELECTION, 0))
        return false;
    CCampaignManager &campaigns = CCampaignManager::Get();
    const bool versus = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(level))._bMultiplayer;
    const auto isThere = [&] {
        CUIMenuItemList *list = CStateUpdate::Get()._pCurrentMenu->GetMenuItemList();
        CUIControl *entry = list->GetChild(list->GetSelectedItemIndex());
        return entry && entry->_dataID == level.crc;
    };
    for (int i = 0; i < 80 && !isThere(); i++)
        Press(i < 40 ? UP : DOWN, 10);
    if (!isThere())
        return false;
    if (!versus && (!Reach(NETSTATE_MPDIFFICULTYSELECTION, gamepad::A, 1) || (Press(-1), false)))
        return false;
    if (!Reach(NETSTATE_SPLITSCREEN, gamepad::A, 1))
        return false;
    for (int i = 1; i < players; i++)
        if (!split_screen_menu::Join({true, -1}))
            return false;
    Press(-1);
    return SelectEntry(3);
}

// Without the original's destructors, which would run in an order it never has
[[noreturn]] inline void End(int failures, const std::filesystem::path &user) {
    files::Settle();
    failures += g_Unreached;
    std::error_code ignored;
    if (!user.empty())
        std::filesystem::remove_all(user, ignored);
    failures += !XBKnownDraws::Get().Report();
    failures += !StandingScene::Get().Report() + !StandingScene::GetMirrored().Report();
    failures += !ZeroObject::ReportSettled();
    failures += !CHavokUtils::ReportBlocked();
    failures += !CScriptManager::ReportConditions();
    std::printf("%d failures, %u frames\n", failures, frame::Count());
    std::fflush(nullptr);
    std::_Exit(failures != 0);
}

}  // namespace fswth::driver
