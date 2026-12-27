#include "fswth/runtime/debug_menu.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <sstream>
#include <vector>

#include "engine/platform/debug_overlay.h"
#include "engine/platform/vk_display.h"
#include "engine/version.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/main/Settings.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/runtime/debug_commands.h"
#include "fswth/runtime/debug_console.h"
#include "fswth/runtime/debug_names.h"
#include "fswth/runtime/debug_overlays.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/debugmenu/CCoreDataFrame.h"
#include "fswth/script/debugmenu/CItemListFrame.h"
#include "fswth/script/debugmenu/CNavigationMenu.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/utility/CRealtimeTuner.h"
#include "imgui.h"
#include "platform/input_frame.h"
#include "platform/window.h"

namespace fswth::debug_menu {

static std::vector<std::string> g_Posted;
static std::vector<std::string> g_Output;  // the last lines, for the page "Commands"
static CNavigationMenu *g_pMenu;
static bool g_bOverlay;
static bool g_bStartedText;
// Our window, or one of the original's own over the whole picture
enum Look { LOOK_WINDOW, LOOK_LISTS, LOOK_CONSOLE, LOOK_TUNER };
static Look g_Look;
static bool g_bHeld;                       // after closing: the keys that are still down are not the game's
static std::string g_Page;                 // the page to go to

// ---- the original's menu ----

// The mission's lists, or nullptr outside of one
static CNavigationMenu *Menu() {
    if (!CSpawnManager::Get()._CoreList.GetCount())
        return nullptr;
    if (!g_pMenu) {
        debug_names::LearnLevel(CSettings::Get().GetPakFilePath().GetString());
        g_pMenu = new CNavigationMenu;
        g_pMenu->Update(0.0f);
    }
    return g_pMenu;
}

static void SetLook(Look look) {
    debug_console::Setup();
    g_Look = look;
    ZeroConsole::Get().SetActive(look == LOOK_CONSOLE);
    CRealtimeTuner &tuner = CRealtimeTuner::Get();
    tuner.SetActive(look == LOOK_TUNER);
    if (look == LOOK_TUNER) {
        tuner._bDirty = 1;
        tuner.Update(0.0f);
    }
}

void LeaveMission() {
    debug_console::Restore();
    if (g_Look == LOOK_TUNER)
        SetLook(LOOK_WINDOW);
    delete g_pMenu;
    g_pMenu = nullptr;
    g_Posted.clear();
}

static CCore *Selected() {
    CCore *pCore = g_pMenu ? g_pMenu->_pCoreDataDisplay->GetCore() : nullptr;
    return pCore && CSpawnManager::Get()._CoreList.Find(pCore) ? pCore : nullptr;
}

static void Press(unsigned char key) {
    if (g_pMenu && !Selected())
        g_pMenu->_pCoreDataDisplay->SetCore(nullptr);
    InputKeyEvent event{};
    event._Type = INPUT_KEY_EVENT_DOWN;
    event._VirtualKey = key;
    if (CNavigationMenu *pMenu = Menu()) {
        pMenu->HandleKeyEvent(event);
        pMenu->Update(0.0f);
    }
}

// The keys of the original's menu
static constexpr struct {
    const char *name;
    unsigned char original;
    SDL_Keycode key;
    uint16_t button;
} KEYS[] = {
    {"enter", 0x0d, SDLK_RETURN, fsw::input::kCross}, {"back", 0x08, SDLK_BACKSPACE, fsw::input::kCircle},
    {"enter", 0x0d, SDLK_RIGHT, fsw::input::kRight}, {"back", 0x08, SDLK_LEFT, fsw::input::kLeft},
    {"up", 0x26, SDLK_UP, fsw::input::kUp}, {"down", 0x28, SDLK_DOWN, fsw::input::kDown},
    {"page-up", 0x21, SDLK_PAGEUP, fsw::input::kL1}, {"page-down", 0x22, SDLK_PAGEDOWN, fsw::input::kR1}};

// The keys of its console and its tuner
static constexpr struct {
    const char *name;
    unsigned char original;
    SDL_Keycode key;
    uint16_t button;
} RAW_KEYS[] = {
    {"enter", 0x0d, SDLK_RETURN, fsw::input::kCross}, {"enter", 0x0d, SDLK_KP_ENTER, 0}, {"backspace", 0x08, SDLK_BACKSPACE, 0},
    {"tab", 0x09, SDLK_TAB, fsw::input::kTriangle}, {"escape", 0x1b, SDLK_ESCAPE, fsw::input::kCircle},
    {"page-up", 0x21, SDLK_PAGEUP, fsw::input::kL1}, {"page-down", 0x22, SDLK_PAGEDOWN, fsw::input::kR1},
    {"left", 0x25, SDLK_LEFT, fsw::input::kLeft}, {"up", 0x26, SDLK_UP, fsw::input::kUp}, {"right", 0x27, SDLK_RIGHT, fsw::input::kRight},
    {"down", 0x28, SDLK_DOWN, fsw::input::kDown}, {"delete", 0x2e, SDLK_DELETE, 0}, {"plus", 0x6b, SDLK_KP_PLUS, 0},
    {"minus", 0x6d, SDLK_KP_MINUS, 0}};

// To the console when the key goes down, to the tuner when it comes up, as they expect it
static void PressRaw(unsigned char key, unsigned char character) {
    InputKeyEvent event{};
    event._VirtualKey = key;
    event._Char = character;
    event._Type = g_Look == LOOK_TUNER ? INPUT_KEY_EVENT_UP : INPUT_KEY_EVENT_DOWN;
    event._bShift = (SDL_GetModState() & KMOD_SHIFT) != 0;
    if (g_Look == LOOK_TUNER)
        debug_console::Tune(event);
    else if (g_Look == LOOK_CONSOLE)
        ZeroConsole::Get().HandleKeyEvent(event);
}

static void Type(const std::string &text) {
    for (const char c : text)
        if (static_cast<unsigned char>(c) >= 0x20 && static_cast<unsigned char>(c) < 0x7f)
            PressRaw(0, static_cast<unsigned char>(c));
}

// ---- commands ----

static void Say(const std::string &text) {
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
        g_Output.push_back(line);
    if (g_Output.size() > 2000)
        g_Output.erase(g_Output.begin(), g_Output.end() - 1500);
}

static std::string Work(std::istringstream &words) {
    std::string what, value;
    words >> what;
    if (what == "type") {  // everything behind the one space, spaces too
        std::getline(words, value);
        Type(value.substr(std::min<size_t>(1, value.size())));
        return "";
    }
    words >> value;
    if (what == "open" || what == "close") {
        SetOpen(what == "open");
    } else if (what == "page") {
        g_Page = value;
    } else if (what == "original") {
        SetLook(value == "off" ? LOOK_WINDOW : value == "console" ? LOOK_CONSOLE : value == "tuner" ? LOOK_TUNER : LOOK_LISTS);
    } else if (what == "select") {
        if (CNavigationMenu *pMenu = Menu()) {
            const int row = std::atoi(value.c_str());
            pMenu->_pNavBar->SetSelectedIndex(row);
            pMenu->Update(0.0f);
        }
    } else if (what == "choose") {  // the row with this text, then enter
        std::string rest;
        std::getline(words, rest);
        CTextItemListNode item((value + rest).c_str());
        CNavigationMenu *pMenu = Menu();
        if (!pMenu || !pMenu->_pNavBar->SetSelectedItem(&item))
            return "no row is called " + value + rest;
        pMenu->Update(0.0f);
        Press(0x0d);
    } else if (what == "key" && (g_Look == LOOK_CONSOLE || g_Look == LOOK_TUNER)) {
        for (const auto &k : RAW_KEYS)
            if (value == k.name) {
                PressRaw(k.original, 0);
                break;
            }
    } else if (what == "key") {
        for (const auto &k : KEYS)
            if (value == k.name) {
                Press(k.original);
                break;
            }
    } else {
        return "menu open|close|page|key|type|select|choose|original";
    }
    return "";
}

static std::string RunLine(const std::string &line) {
    std::istringstream words(line);
    std::string command;
    words >> command;
    if (command == "menu")
        return Work(words);
    if (command == "picture") {  // as the display's page changes it: samples, anisotropy, scale; then the size, without a window
        display::Picture picture;
        int width = 0, height = 0;
        words >> picture.samples >> picture.anisotropy >> picture.scale >> width >> height;
        display::SetPicture(picture);
        if (width > 0 && height > 0)
            display::SetHiddenSize(width, height);
        return "";
    }
    return debug_commands::Run(line);
}

void Post(const std::string &line) {
    g_Posted.push_back(line);
}

void BeginStep() {
    debug_commands::CheckSwitches();
    std::vector<std::string> lines;
    lines.swap(g_Posted);
    for (const std::string &line : lines) {
        if (!line.starts_with("menu ")) {
            Say("> " + line);
            ZeroConsole::Get()._History.Prepend(ZeroStrT<256>(line.c_str()));
            ZeroConsole::Get()._HistoryMarker.ptr = nullptr;
        }
        Say(RunLine(line));
    }
    debug_commands::RunFile(RunLine);
    if (g_pMenu) {
        if (!Menu())
            LeaveMission();
        else
            g_pMenu->Update(0.0f);
    }
}

// ---- window ----

bool Init(const Options &options) {
    if (!options.commands.empty() && !debug_commands::ReadFile(options.commands))
        return false;
    SetOpen(options.open);
    return true;
}

void Shutdown() {
    LeaveMission();
    if (g_bOverlay)
        fsw::overlay::shutdown();
    g_bOverlay = false;
}

bool IsOpen() {
    return fsw::overlay::visible();
}

void SetOpen(bool bOpen) {
    if (bOpen == IsOpen())
        return;
    fsw::overlay::setVisible(bOpen);
    SetLook(LOOK_WINDOW);
    if (bOpen && fsw::window::handle() && !SDL_IsTextInputActive()) {
        SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
        SDL_StartTextInput();
        g_bStartedText = true;
    } else if (!bOpen && g_bStartedText) {
        SDL_StopTextInput();
        g_bStartedText = false;
    }
    g_bHeld = !bOpen;
}

bool HandleEvent(const SDL_Event &event) {
    if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F9) {
        if (!event.key.repeat)
            SetOpen(!IsOpen());
        return true;
    }
    // The original's key for its console
    if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_BACKQUOTE && event.key.keysym.mod & KMOD_CTRL) {
        const bool bOpen = !IsOpen() || g_Look != LOOK_CONSOLE;
        if (!event.key.repeat) {
            SetOpen(bOpen);
            if (bOpen)
                SetLook(LOOK_CONSOLE);
        }
        return true;
    }
    if (!IsOpen())
        return false;
    if (g_Look == LOOK_CONSOLE || g_Look == LOOK_TUNER) {
        if (event.type == SDL_KEYDOWN)
            for (const auto &k : RAW_KEYS)
                if (event.key.keysym.sym == k.key)
                    Post(std::string("menu key ") + k.name);
        if (event.type == SDL_TEXTINPUT)
            Post(std::string("menu type ") + event.text.text);
        return event.type != SDL_KEYUP && event.type != SDL_MOUSEBUTTONUP && event.type != SDL_WINDOWEVENT;
    }
    if (g_Look == LOOK_LISTS) {
        if (event.type == SDL_KEYDOWN)
            for (const auto &k : KEYS)
                if (event.key.keysym.sym == k.key)
                    Post(std::string("menu key ") + k.name);
        return event.type != SDL_KEYUP && event.type != SDL_MOUSEBUTTONUP && event.type != SDL_WINDOWEVENT;
    }
    int window = 0, windowHeight = 0, picture = 0, height = 0;
    SDL_GetWindowSize(fsw::window::handle(), &window, &windowHeight);
    fsw::vk::targetSize(&picture, &height);
    const fsw::vk::Part part = fsw::vk::picturePart();
    SDL_Event inPicture = event;
    if (event.type == SDL_MOUSEMOTION) {
        inPicture.motion.x -= static_cast<int>(part.x * static_cast<float>(window));
        inPicture.motion.y -= static_cast<int>(part.y * static_cast<float>(windowHeight));
    }
    fsw::overlay::handleEvent(inPicture, window > 0 ? static_cast<float>(picture) / (static_cast<float>(window) * part.width) : 1.0f);
    if (g_bOverlay && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)) {
        const SDL_Keycode key = event.key.keysym.sym;
        const ImGuiKey mapped = key == SDLK_SPACE ? ImGuiKey_Space : key == SDLK_DELETE ? ImGuiKey_Delete : ImGuiKey_None;
        if (mapped != ImGuiKey_None)
            ImGui::GetIO().AddKeyEvent(mapped, event.type == SDL_KEYDOWN);
    }
    switch (event.type) {
    case SDL_KEYDOWN:
    case SDL_TEXTINPUT:
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEWHEEL:
        return true;
    default:
        return false;
    }
}

static bool IsNeutral(const fsw::input::InputFrame &input) {
    return !input.pad[0].buttons && !input.kbm.mouseButtons &&
            std::ranges::all_of(input.kbm.keys, [](uint8_t bits) { return !bits; });
}

void TakeInput(fsw::input::InputFrame &input) {
    using namespace fsw::input;
    static uint32_t s_Since;  // both sticks are down
    const PadState &pad = input.pad[0];
    if ((pad.buttons & (kL3 | kR3)) != (kL3 | kR3)) {
        s_Since = 0;
    } else if (++s_Since == 30) {
        SetOpen(!IsOpen());
    }
    if (g_bHeld && IsNeutral(input))
        g_bHeld = false;
    if (!IsOpen() && !g_bHeld)
        return;
    if (g_Look != LOOK_WINDOW) {
        static uint16_t s_Last;
        const uint16_t pressed = pad.buttons & ~s_Last;
        s_Last = pad.buttons;
        const auto press = [pressed](const auto &keys) {
            for (const auto &k : keys)
                if (pressed & k.button)
                    Post(std::string("menu key ") + k.name);
        };
        g_Look == LOOK_LISTS ? press(KEYS) : press(RAW_KEYS);
    } else if (IsOpen() && g_bOverlay) {
        ImGuiIO &io = ImGui::GetIO();
        static constexpr struct { PadBit bit; ImGuiKey key; } PAD[] = {
            {kUp, ImGuiKey_GamepadDpadUp}, {kDown, ImGuiKey_GamepadDpadDown}, {kLeft, ImGuiKey_GamepadDpadLeft},
            {kRight, ImGuiKey_GamepadDpadRight}, {kCross, ImGuiKey_GamepadFaceDown}, {kCircle, ImGuiKey_GamepadFaceRight},
            {kSquare, ImGuiKey_GamepadFaceLeft}, {kTriangle, ImGuiKey_GamepadFaceUp}, {kL1, ImGuiKey_GamepadL1},
            {kR1, ImGuiKey_GamepadR1}};
        for (const auto &k : PAD)
            io.AddKeyEvent(k.key, (pad.buttons & k.bit) != 0);
        const auto stick = [&io](ImGuiKey less, ImGuiKey more, uint8_t at) {
            const float value = (static_cast<float>(at) - 128.0f) / 127.0f;
            io.AddKeyAnalogEvent(less, value < -0.3f, std::max(0.0f, -value));
            io.AddKeyAnalogEvent(more, value > 0.3f, std::max(0.0f, value));
        };
        stick(ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight, pad.lx);
        stick(ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown, pad.ly);
    }
    for (PadState &p : input.pad) {
        const bool bConnected = p.connected;
        p = {};
        p.connected = bConnected;
    }
    const KbmState old = input.kbm;
    input.kbm = {};
    input.kbm.mouseX = old.mouseX;
    input.kbm.mouseY = old.mouseY;
    input.kbm.hasMousePosition = old.hasMousePosition;
}

// ---- pages ----

static ImVec4 Colour(const ZeroColor &c) {
    return ImVec4(static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f, static_cast<float>(c.b) / 255.0f, 1.0f);
}

static void Note(const char *pText) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.3f, 1.0f));
    ImGui::TextWrapped("%s", pText);
    ImGui::PopStyleColor();
}

static void Table(const char *pName, const debug_commands::Rows &rows) {
    if (!ImGui::BeginTable(pName, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
        return;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 110.0f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
    for (const auto &[name, value] : rows) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", name.c_str());
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", value.c_str());
    }
    ImGui::EndTable();
}

static void PeoplePage() {
    CNavigationMenu *pMenu = Menu();
    if (!pMenu) {
        ImGui::TextUnformatted("No mission is running.");
        return;
    }
    static const char *const TITLES[] = {"Lists", "Factions", "Slots", "Groups", "All cores", "Players", "Faction", "Slot",
            "Group", "Commands", "Player"};
    CItemListFrame &list = *pMenu->_pNavBar;
    const bool bRoot = pMenu->_eCurrentState == CNavigationMenu::NAV_CORE_LIST_ROOT;
    ImGui::BeginDisabled(bRoot);
    if (ImGui::Button("< Back"))
        Post("menu key back");
    ImGui::EndDisabled();
    ImGui::SameLine();
    std::string title = TITLES[pMenu->_eCurrentState];
    if (pMenu->_eCurrentState == CNavigationMenu::NAV_FACTION_CORE_LIST)
        title += std::string(": ") + debug_names::Text(pMenu->_cSelectedFaction);
    else if (pMenu->_eCurrentState == CNavigationMenu::NAV_SLOT_CORE_LIST)
        title += std::string(": ") + debug_names::Text(pMenu->_cSelectedSlot);
    else if (pMenu->_eCurrentState == CNavigationMenu::NAV_GROUP_CORE_LIST)
        title += std::string(": ") + debug_names::Text(pMenu->_cSelectedGroup);
    else if (pMenu->_eCurrentState == CNavigationMenu::NAV_CORE_COMMANDS && Selected())
        title += std::string(" for ") + debug_names::Text(Selected());
    ImGui::Text("%s (%d)", title.c_str(), list.GetItemCount());
    ImGui::BeginChild("list", ImVec2(ImGui::GetContentRegionAvail().x * 0.42f, 0), ImGuiChildFlags_Border);
    int row = 0;
    static int s_LastRow = -1, s_LastState = -1;
    for (auto *pNode = list._itemList.GetFirst(); pNode; pNode = pNode->next, row++) {
        CItemListNode *pItem = pNode->info;
        const bool bSelected = row == list.GetSelectedIndex();
        ImGui::PushID(row);
        ImGui::PushStyleColor(ImGuiCol_Text, Colour(bSelected ? pItem->_selectedColor : pItem->_color));
        if (ImGui::Selectable(pItem->GetText(), bSelected, ImGuiSelectableFlags_AllowDoubleClick)) {
            Post("menu select " + std::to_string(row));
            // lists open at the first click; a command and a man's commands ask for two, or for enter
            if (!pItem->GetCore() ? pMenu->_eCurrentState != CNavigationMenu::NAV_CORE_COMMANDS || ImGui::IsMouseDoubleClicked(0)
                                  : ImGui::IsMouseDoubleClicked(0))
                Post("menu key enter");
        }
        ImGui::PopStyleColor();
        if (bSelected && (row != s_LastRow || s_LastState != pMenu->_eCurrentState))
            ImGui::SetScrollHereY();
        ImGui::PopID();
    }
    s_LastRow = list.GetSelectedIndex();
    s_LastState = pMenu->_eCurrentState;
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("data");
    if (CCore *pCore = Selected()) {
        Table("core", debug_commands::CoreData(pCore));
        ImGui::BeginDisabled(!debug_commands::MayChange());
        const std::string who = " #" + [&] { char id[16]; std::snprintf(id, sizeof id, "%08x", pCore->_cCoreName.crc); return std::string(id); }();
        static constexpr struct { const char *label, *command; } BUTTONS[] = {
            {"Teleport to cursor", "teleport"}, {"Kill", "kill"}, {"Immobilize", "immobilize"}, {"Heal", "heal"},
            {"Spawn", "spawn"}, {"Run to despawn", "run-to-despawn"}, {"Despawn", "despawn"}, {"View", "view"},
            {"Kill script actions", "kill-script-actions"}, {"Kill AI actions", "kill-ai-actions"},
            {"Restart order", "restart-order"}, {"Refill", "refill"}, {"Revive", "revive"}};
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        for (const auto &button : BUTTONS) {
            const float width = ImGui::CalcTextSize(button.label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
            if (&button != BUTTONS && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width < right)
                ImGui::SameLine();
            if (ImGui::Button(button.label))
                Post(button.command + who);
        }
        ImGui::EndDisabled();
        if (ImGui::CollapsingHeader("Threats")) {
            std::istringstream lines(debug_commands::Run("list threats" + who));
            for (std::string line; std::getline(lines, line);)
                ImGui::TextUnformatted(line.c_str());
        }
    } else {
        ImGui::TextWrapped("Choose a list, then a man or a vehicle. Enter or a double click opens its commands, as in the original's menu.");
    }
    ImGui::EndChild();
}

static void GamePage() {
    ImGui::BeginDisabled(!debug_commands::MayChange());
    for (debug_commands::Switch &s : debug_commands::Switches()) {
        bool bOn = *s.value;
        if (ImGui::Checkbox(s.name, &bOn))
            Post(std::string("switch ") + s.name + (bOn ? " on" : " off"));
        ImGui::SameLine(240.0f);
        ImGui::TextDisabled("%s", s.what);
    }
    if (ImGui::Button("Refill the team"))
        Post("refill team");
    ImGui::SameLine();
    if (ImGui::Button("Revive all of ours"))
        for (const char *pTeam : {"alpha", "bravo", "charlie"})
            Post(std::string("revive ") + pTeam);
    ImGui::SameLine();
    if (ImGui::Button("Team to the cursor"))
        Post("teleport team");
    ImGui::SameLine();
    if (ImGui::Button("Restart the mission"))
        Post("restart");
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::TextUnformatted("The original's own, over the picture; F9 ends them:");
    if (ImGui::Button("Lists"))
        Post("menu original lists");
    ImGui::SameLine();
    ImGui::TextDisabled("arrows, enter, backspace");
    if (ImGui::Button("Console"))
        Post("menu original console");
    ImGui::SameLine();
    ImGui::TextDisabled("Ctrl+` from the game; tab completes, up and down: earlier lines, page up and down: scroll");
    if (ImGui::Button("Tuner"))
        Post("menu original tuner");
    ImGui::SameLine();
    ImGui::TextDisabled("how tanks drive: up and down, left and right change a value or open the group");
}

static void DrawPage() {
    ImGui::TextDisabled("Only drawn: the game goes on as without them.");
    ImGui::SeparatorText("The original's");
    bool bOriginal = true;
    for (debug_overlays::Overlay &o : debug_overlays::All()) {
        if (bOriginal && !o.original) {
            ImGui::SeparatorText("New");
            bOriginal = false;
        }
        bool bOn = *o.value;
        if (ImGui::Checkbox(o.name, &bOn))
            Post(std::string("draw ") + o.name + (bOn ? " on" : " off"));
        ImGui::SameLine(240.0f);
        ImGui::TextWrapped("%s", o.what);
    }
    if (ImGui::Button("All off"))
        for (const debug_overlays::Overlay &o : debug_overlays::All())
            if (*o.value)
                Post(std::string("draw ") + o.name + " off");
}

static void ScriptPage() {
    if (!ImGui::CollapsingHeader("Objectives", ImGuiTreeNodeFlags_DefaultOpen)) {
    } else {
        std::istringstream lines(debug_commands::Run("list objectives"));
        for (std::string line; std::getline(lines, line);)
            ImGui::TextUnformatted(line.c_str());
    }
    if (!ImGui::CollapsingHeader("Triggers", ImGuiTreeNodeFlags_DefaultOpen))
        return;
    static char s_Part[64];
    static bool s_bWaited = true;
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputText("name", s_Part, sizeof s_Part);
    ImGui::SameLine();
    ImGui::Checkbox("only what something waits for", &s_bWaited);
    ImGui::BeginChild("triggers", ImVec2(0, 0), ImGuiChildFlags_Border);
    for (auto *pNode = CScriptManager::Get()._ScriptTriggerList.GetFirst(); pNode; pNode = pNode->next) {
        CTriggerParser *pParser = pNode->info;
        CExpression *pTrigger = pParser->_pTrigger;
        const std::string name = debug_names::Text(pParser->_cName);
        if ((s_bWaited && !(pTrigger && pTrigger->GetActiveRef() > 0)) || name.find(s_Part) == std::string::npos)
            continue;
        const bool bSet = pTrigger && pTrigger->IsFlaged();
        ImGui::PushID(pParser);
        ImGui::BeginDisabled(!pTrigger || !debug_commands::MayChange());
        if (ImGui::SmallButton(bSet ? "clear" : " set "))
            Post("set-trigger " + name + (bSet ? " off" : " on"));
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextColored(bSet ? ImVec4(0.5f, 1.0f, 0.5f, 1.0f) : ImVec4(0.8f, 0.8f, 0.8f, 1.0f), "%s", name.c_str());
        if (ImGui::IsItemHovered() && pTrigger)
            ImGui::SetTooltip("%s", debug_commands::DescribeTrigger(pTrigger).c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
}

// Tab goes through the console's commands, up and down through the earlier lines
static std::string s_Completion;  // what the last tab made

static int EditLine(ImGuiInputTextCallbackData *pData) {
    ZeroConsole &console = ZeroConsole::Get();
    std::string line;
    if (pData->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        const ZeroStrT<256> *pLine = console.GetHistory(pData->EventKey == ImGuiKey_UpArrow);
        if (!pLine)
            return 0;
        line = pLine->GetString();
    } else {
        if (s_Completion.empty() || s_Completion != pData->Buf) {
            console._LastMatchString.Set(pData->Buf);
            console._LastCompletionKey.Set("");
        }
        ZeroStrT<256> match;
        if (!console.CompleteString(match, console._LastCompletionKey, console._LastMatchString, ImGui::GetIO().KeyShift))
            return 0;
        line = s_Completion = match.GetString();
    }
    pData->DeleteChars(0, pData->BufTextLen);
    pData->InsertChars(0, line.c_str());
    return 0;
}

static void CommandPage() {
    static char s_Line[256];
    ImGui::BeginChild("output", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Border, ImGuiWindowFlags_HorizontalScrollbar);
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(g_Output.size()));
    while (clipper.Step())
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            ImGui::TextUnformatted(g_Output[static_cast<size_t>(i)].c_str());
    static size_t s_Seen;
    if (s_Seen != g_Output.size())
        ImGui::SetScrollHereY(1.0f);
    s_Seen = g_Output.size();
    ImGui::EndChild();
    ImGui::SetNextItemWidth(-1.0f);
    debug_console::Setup();
    if (ImGui::InputTextWithHint("##line", "help", s_Line, sizeof s_Line, ImGuiInputTextFlags_EnterReturnsTrue |
            ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackHistory, EditLine)) {
        s_Completion.clear();
        Post(s_Line[0] ? s_Line : "help");
        s_Line[0] = 0;
        ImGui::SetKeyboardFocusHere(-1);
    }
}

static void UnportedPage() {
    const std::vector<const char *> calls = GetUnportedCalls();
    ImGui::Text("%d functions that are not ported were reached", static_cast<int>(calls.size()));
    ImGui::BeginChild("unported", ImVec2(0, 0), ImGuiChildFlags_Border);
    for (const char *pName : calls)
        ImGui::TextUnformatted(pName);
    ImGui::EndChild();
}

static constexpr struct { const char *name; void (*draw)(); } PAGES[] = {
    {"People", PeoplePage}, {"Game", GamePage}, {"Draw", DrawPage}, {"Script", ScriptPage}, {"Commands", CommandPage}, {"Unported", UnportedPage}};

static void Content(void *) {
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize(ImVec2(std::min(760.0f, screen.x - 24.0f), std::min(480.0f, screen.y - 24.0f)), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Ten Hammers debug (F9)")) {
        const auto perf = fsw::vk::timing();
        ImGui::Text("fswth %s | %.0f FPS | CPU %.2f GPU %.2f ms | frame %u | %.2f s", fsw::VersionLabel().c_str(), perf.fps, perf.cpuMs,
                perf.gpuMs, frame::Count(), static_cast<double>(ZeroTime::GetSimTime().GetTimeMs()) / 1000.0);
        if (debug_commands::WasUsed())
            Note("Changed by the debug menu: this mission's medals, scores and replays are not kept.");
        else if (!debug_commands::MayChange())
            Note("Online or in a replay: only looking.");
        if (ImGui::BeginTabBar("pages")) {
            for (const auto &page : PAGES)
                if (ImGui::BeginTabItem(page.name, nullptr, g_Page == page.name ? ImGuiTabItemFlags_SetSelected : 0)) {
                    page.draw();
                    ImGui::EndTabItem();
                }
            g_Page.clear();
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

ImDrawData *Build(int width, int height) {
    if (!IsOpen() || g_Look != LOOK_WINDOW)
        return nullptr;
    if (!g_bOverlay) {
        fsw::overlay::init();
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_HasGamepad;
        g_bOverlay = true;
    }
    using Clock = std::chrono::steady_clock;
    static Clock::time_point s_Last;
    const Clock::time_point now = Clock::now();
    const float dt = frame::FixedStep() ? static_cast<float>(frame::FixedStep()) / 1000.0f
                                        : std::clamp(std::chrono::duration<float>(now - s_Last).count(), 0.0001f, 0.1f);
    s_Last = now;
    return fsw::overlay::build(dt, width, height, Content, nullptr);
}

void Render(ZeroCamera *pCamera) {
    if (!IsOpen())
        return;
    if (g_Look == LOOK_LISTS && Menu())
        g_pMenu->Render(pCamera, GetIdentityMatrix());
    if (g_Look == LOOK_CONSOLE) {
        ZeroConsole::Get().Update(1.0f / 30.0f);
        ZeroConsole::Get().Render(pCamera);
    }
}

}  // namespace fswth::debug_menu
