#include "network/compat.h"
#include "network/socket.h"
#include "network/account.h"
#include "mmi/system.h"
#include "managers/random_manager.h"
#include "managers/replay_manager.h"
#include "network/handshake.h"
#include "network/session.h"
#include "ui/live_menu.h"
#include "ui/friends_menu.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "network/turns.h"
#include "game/players.h"
#include "game/level_data.h"
#include "game/movement_cursor.h"
#include "script/checkpoint.h"
#include "main/settings.h"
#include "main/controller_reconnect.h"
#include "script/script.h"
#include "script/script_manager.h"
#include <future>
#include <fstream>
#include <filesystem>
// Drive the actual native controls against an isolated WarriorSpy instance.
#include "bolt/mmifile.h"
#include "interface/crc.h"
#include "main/level.h"
#include "network/peer.h"
#include "ui/multiplayer.h"
#include "ui/online_menu.h"
#include "ui/online_session.h"
#include "ui/ui_menu.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "platform/touch_input.h"
#include "ui/shell.h"
#include "ui/profile.h"
#include "utility/zero_file.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;
CUIMenu* current() { return MenuManager()->GetCurrMenu(); }

CUIButton* find(std::u16string_view label) {
    for (auto& [id, control] : current()->controls)
        if (auto* b = dynamic_cast<CUIButton*>(control.get()); b && !b->hidden && b->caption == label) return b;
    return nullptr;
}

void press(std::u16string_view label) {
    auto* b = find(label);
    if (!b || !b->enabled) throw std::runtime_error("Cannot press " + std::string(label.begin(), label.end()));
    current()->SetFocusControl(b);
    current()->ProcessMessage({1, kMsgA});
    current()->Update(20);
}

void enter(std::u16string_view text) {
    if (auto* grid = dynamic_cast<CUITextEditControl*>(current()->Focus())) {
        for (auto c : text) {
            const auto i = std::u16string_view(u"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789").find(c);
            if (i == std::u16string_view::npos) throw std::runtime_error("Missing grid character");
            grid->col = int(i % 6);
            grid->row = int(i / 6);
            current()->ProcessMessage({1, kMsgA});
        }
        grid->col = 2;
        grid->row = 6;
        current()->ProcessMessage({1, kMsgA});
        current()->Update(20);
        return;
    }
    for (auto c : text) press(std::u16string(1, c));
    press(u"OK");
}

// Text written straight into the focused account editor's buffer (a system keyboard, IME or paste), then OK.
void paste(const char* text) {
    auto* grid = dynamic_cast<CUITextEditControl*>(current()->Focus());
    if (!grid || !grid->text || !grid->capitals) throw std::runtime_error("No capitals-only account editor");
    std::strncpy(grid->text, text, size_t(grid->capacity - 1));
    grid->Render();  // shown in capitals as typed
    for (const char* c = grid->text; *c; ++c)
        if (*c >= 'a' && *c <= 'z') throw std::runtime_error("Account editor shows lower case");
    grid->col = 2;
    grid->row = 6;
    current()->ProcessMessage({1, kMsgA});
    current()->Update(20);
}

// One VBlank of fingers through the touch layer (ui/touch_ui.h) into the menus' pointer (ui_kbm.h), as the runtime
// does (a 640 x 480 window and output).
using TouchEvents = std::vector<fsw::touch::Event>;
void touchFrame(const TouchEvents& events) {
    fsw::input::InputFrame in;
    ui::touch::Frame(true, events, in, 640, 480, 640, 480, 0.02f);
    ui::kbm::SetFrame(in, 640, 480, 640, 480, fsw::input::ControllerFamily::PlayStation);
    ui::kbm::Update(current(), true);
}

// The window point of a menu-plane point (WindowToUi is a scale and an offset per axis).
std::pair<float, float> windowPoint(ui::Vec2 u) {
    const ui::Vec2 o = ui::kbm::WindowToUi(0, 0, 640, 480, 640, 480);
    const ui::Vec2 x = ui::kbm::WindowToUi(100, 0, 640, 480, 640, 480), y = ui::kbm::WindowToUi(0, 100, 640, 480, 640, 480);
    return {(u.x - o.x) * 100 / (x.x - o.x), (u.y - o.y) * 100 / (y.y - o.y)};
}

fsw::touch::Event finger(fsw::touch::Phase phase, int64_t id, ui::Vec2 at) {
    const auto [x, y] = windowPoint(at);
    return {phase, id, x, y};
}

ui::Vec2 keyPoint(char key) {
    auto* grid = dynamic_cast<CUITextEditControl*>(current()->Focus());
    if (!grid) throw std::runtime_error("No name grid");
    for (int r = 0; r < 7; ++r)
        for (int c = 0; c < 6; ++c)
            if (CTextEditGrid::GetChar(c, r) == key) {
                float w, h;
                return grid->CellPoint(c, r, &w, &h);
            }
    throw std::runtime_error("No such key");
}

ui::Vec2 legendPoint(int i) {
    float x, y, w, h;
    if (!current()->LegendRect(i, &x, &y, &w, &h)) throw std::runtime_error("Legend entry not shown");
    return {x + w / 2, y + h / 2};
}

// One VBlank of the mouse (the keyboard / mouse in use: the legend is buttons) at a menu-plane point.
void mouseFrame(ui::Vec2 at, bool left) {
    fsw::input::InputFrame in;
    const auto [x, y] = windowPoint(at);
    in.kbm.mouseX = int(x + 0.5f), in.kbm.mouseY = int(y + 0.5f);
    in.kbm.mouseButtons = left ? 1u << 1 : 0u;
    ui::kbm::SetFrame(in, 640, 480, 640, 480, fsw::input::ControllerFamily::Keyboard);
    ui::kbm::Update(current(), true);
}

// A left click: moved there, pressed, released.
void click(ui::Vec2 at) {
    mouseFrame(at, false);
    mouseFrame(at, true);
    mouseFrame(at, false);
}

// A whole tap: down in one VBlank, up in the next, then one empty VBlank.
void tap(ui::Vec2 at, int64_t id = 1) {
    using fsw::touch::Phase;
    touchFrame({finger(Phase::Down, id, at)});
    touchFrame({finger(Phase::Up, id, at)});
    touchFrame({});
}

// Follow the real D-pad links in both directions. A row may be enabled and still be covered
// by the next button, so check the drawn rectangles as well as the wrap and focus order.
void checkRows(const std::vector<const char*>& rows) {
    float bottom = 0;
    for (auto name : rows) {
        auto* row = current()->Focus();
        if (!row || row->crc != CalcStrCRC(name) || !row->enabled || row->HiddenOrBlinkOff())
            throw std::runtime_error(std::string("Expected focus on ") + name);
        if (row->GetPos().y < bottom - .001f)
            throw std::runtime_error(std::string("Overlapping menu button: ") + name);
        bottom = row->GetPos().y + row->height;
        current()->ProcessMessage({1, kMsgDown});
    }
    if (current()->Focus() != current()->FindControl(CalcStrCRC(rows.front())))
        throw std::runtime_error("D-pad did not wrap to the first row");
    for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
        current()->ProcessMessage({1, kMsgUp});
        if (current()->Focus() != current()->FindControl(CalcStrCRC(*it)))
            throw std::runtime_error(std::string("D-pad up missed ") + *it);
    }
}

// The menu plane is common to every output. Change the prompt family while the same room stays open.
void checkChatLayout() {
    using Family = fsw::input::ControllerFamily;
    for (int w : {960, 1280, 2560}) {
        for (int mode = 0; mode < 3; ++mode) {
            ui::kbm::SetTouchMenus(mode == 1);
            ui::kbm::SetFrame({}, w, 720, w, 720, mode == 0 ? Family::Keyboard : Family::PlayStation);
            current()->Update(20);
            float bottom = ui::kScreenH;
            for (int i = 0; i < 6; ++i) {
                float x, y, width, height;
                if (current()->LegendRect(i, &x, &y, &width, &height)) bottom = std::min(bottom, y);
            }
            auto* chat = find(u"Chat");
            if (!chat) throw std::runtime_error("Missing Chat button");
            float top = chat->GetPos().y + chat->height;
            int count = 0;
            for (auto& [id, control] : current()->controls) {
                auto* line = dynamic_cast<CUIStaticControl*>(control.get());
                if (!line || line->hidden || !line->wtext.starts_with(u"BRAVO: ")) continue;
                if (line->height <= 0 || line->GetPos().y < top - .001f ||
                    line->GetPos().y + line->height > bottom + .001f)
                    throw std::runtime_error("Lobby message outside its row above the legend");
                top = line->GetPos().y + line->height;
                ++count;
            }
            if (count != 3) throw std::runtime_error("Lost chat history when changing prompts");
        }
    }
}

constexpr std::u16string_view kAlphaPassword = u"FSWALPHA12345678";  // 16 characters

template<class F> void waitFor(F ready) {
    for (int i = 0; i < 200; ++i) {
        current()->Update(20);
        if (ready()) return;
        std::this_thread::sleep_for(10ms);
    }
    throw std::runtime_error("Timed out on " + std::string(InvertCRC(current()->Crc())));
}
}

int main(int argc, char** argv) try {
    if (argc != 3 && argc != 4) return 1;
    // CHUDLiveMessageIndicator::Render 0x201f20 reads the phase without advancing it.
    ui::live::TradeBlink blink;
    blink.Update(.4f, true);
    if (blink.Visible()) throw std::runtime_error("Trade blink at half period");
    blink.Update(.4f, true);
    if (!blink.Visible()) throw std::runtime_error("Trade blink at full period");
    blink.Update(.6f, true);
    blink.Update(.02f, false);
    blink.Update(.02f, true);
    if (!blink.Visible()) throw std::runtime_error("New trade did not reset the indicator");
    using namespace fsw::warriorspy;
    host = argv[1];
    if (auto install = std::getenv("FSW_TEST_INSTALL")) MMI::SetBOLTPath(install);
    CUIFunctionalButton style(0);
    style.height = 32;
    style.width = 160;
    ui::OpenMultiplayer(style);
    std::vector<const char*> modes{"Online", "Splitscreen", "Lan"};
    if (current()->FindControl(CalcStrCRC("AdHoc"))) modes.push_back("AdHoc");
    modes.push_back("Back");
    checkRows(modes);
    const bool installed = !ui::HostMissions().empty();
    ui::OpenSplit(style);
    if (installed) checkRows({"SplitMission", "SplitPads", "SplitLayout", "SplitStart", "SplitBack"});
    else checkRows({"SplitPads", "SplitLayout", "SplitBack"});
    current()->ProcessMessage({1, kMsgBack});
    ui::OpenLan();
    waitFor([] { return find(u"Host Game") && find(u"Host Game")->enabled; });
    checkRows({"PlayButton", "OptiMatchSelector", "SignOutButton"});
    press(u"Host Game");
    if (installed) checkRows({"DeployButton", "ChapterButton", "TimeLine", "ViewReplayButton"});
    else checkRows({"ChapterButton", "ViewReplayButton"});
    current()->ProcessMessage({1, kMsgBack});
    current()->Update(20);
    press(u"Back");
    ui::OpenWarriorSpy();
    if (current()->Crc() != CalcStrCRC("LogonLiveMenu")) return 1;
    if (current()->Focus() != current()->FindControl(CalcStrCRC("CreateAcctButton")) ||
        !current()->FindControl(CalcStrCRC("ServiceLogo"))) return 1;
    checkRows({"CreateAcctButton", "SelectGameAcctButton", "TermNetworkButton", "DiscordButton"});
    // The port's "Join our Discord!" below Disconnect From Network (ui/discord_menu.h): the rows wrap through it, it
    // opens the Discord screen, and its Back (and the back button) return here.
    current()->ProcessMessage({1, kMsgUp});
    auto* discord = dynamic_cast<CUIButton*>(current()->FindControl(CalcStrCRC("DiscordButton")));
    if (!discord || current()->Focus() != discord || discord->hidden || !discord->enabled ||
        discord->caption != u"Join our Discord!")
        throw std::runtime_error("No Join our Discord! row below Disconnect From Network");
    auto* logonPage = current();
    current()->ProcessMessage({1, kMsgA});
    if (current()->Crc() != CalcStrCRC("DiscordMenu") || !current()->FindControl(CalcStrCRC("DiscordCard")))
        throw std::runtime_error("Join our Discord! did not open the Discord screen");
    press(u"Back");
    if (current() != logonPage || current()->Focus() != discord) throw std::runtime_error("Discord Back");
    current()->ProcessMessage({1, kMsgA});
    current()->ProcessMessage({1, kMsgBack});
    if (current() != logonPage) throw std::runtime_error("Discord screen's back button");
    current()->ProcessMessage({1, kMsgUp});
    if (current()->Focus() != current()->FindControl(CalcStrCRC("TermNetworkButton"))) return 1;
    current()->ProcessMessage({1, kMsgDown});
    current()->ProcessMessage({1, kMsgDown});
    current()->ProcessMessage({1, kMsgA});
    if (current()->legendText[2] != CalcStrID("menu.Globals.Clear")) return 1;
    auto* input = dynamic_cast<CUITextEditControl*>(current()->Focus());
    if (!input || input->masked || input->capacity != 17 || !input->selectedImage.HasImage() ||
        !current()->FindControl(CalcStrCRC("EDITGRIDBACKGROUND")) || current()->legendOn != 7) return 1;
    static constexpr char box[] =
        "$Begin\nBEGIN_HEADER\nEND_HEADER\nBEGIN_CONTROL\n,TheButton1,NoData,\n"
        ",BEGIN_BUTTON,CUIFunctionalButton,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,TheHeader,NoData,\n,BEGIN_BUTTON,CUIStaticControl,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,TheText,NoData,\n,BEGIN_BUTTON,CUIStaticControl,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,TheButton2,NoData,\n,BEGIN_BUTTON,CUIFunctionalButton,\n"
        ",END_BUTTON,\nEND_CONTROL\n$End\n";
    ZeroFile::AddMemFiles({{CalcLowerCRC("MessageBoxMenu.csv"),
        reinterpret_cast<const uint8_t*>(box), sizeof box}}, box);
    enter(u"ALPHA");
    // WarriorSpy account passwords: the server's 16 characters in Create, Verify and sign-in (the original: 8).
    auto* secret = dynamic_cast<CUITextEditControl*>(current()->Focus());
    if (!secret || !secret->masked || secret->capacity != 17) return 1;
    secret->col = secret->row = 0;
    for (int i = 0; i < 17; ++i) current()->ProcessMessage({1, kMsgA});  // A, 17 times
    if (std::strlen(secret->text) != 16) throw std::runtime_error("Password field does not hold 16 characters");
    current()->ProcessMessage({1, kMsgX});
    if (*secret->text) return 1;
    // New accounts need 8 (owner): a shorter one shows the timed box, then the password editor again.
    enter(u"SHORT7X");
    if (current()->Crc() != CalcStrCRC("MessageBoxMenu")) throw std::runtime_error("No short password message");
    if (auto* line = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheHeader")));
        !line || line->hidden || line->textCRC != CalcStrCRC("menu.port.online.PasswordLength"))
        throw std::runtime_error("Short password message text");
    UIMB_SysUpdate(3.1f);
    current()->Update(20);
    secret = dynamic_cast<CUITextEditControl*>(current()->Focus());
    if (current()->Crc() != CalcStrCRC("GSPWDMenu") || !secret || secret->capacity != 17 || *secret->text)
        throw std::runtime_error("Password editor not reopened after the short password message (" +
                                 std::string(InvertCRC(current()->Crc())) + ")");
    enter(kAlphaPassword);
    auto* verify = dynamic_cast<CUITextEditControl*>(current()->Focus());
    if (!verify || !verify->masked || verify->capacity != 17) return 1;
    enter(kAlphaPassword);
    waitFor([] { return find(u"Join Game"); });
    if (find(u"Chat") || current()->Focus() != find(u"Create Game")) return 1;
    checkRows({"PlayButton", "OptiMatchSelector", "FriendsListButton", "SignOutButton", "LobbyDiscordButton"});
    // Cross-save reuses this run's sign-in (memory only).
    if (auto run = fsw::warriorspy::rememberedAccount(); !run || run->nick != "ALPHA" || run->password != "FSWALPHA12345678") return 1;
    if (current()->FindControl(CalcStrCRC("OptiMatchSelector")) != find(u"Join Game") ||
        current()->FindControl(CalcStrCRC("QuickMatchSelector"))) return 1;
    current()->ProcessMessage({1, kMsgUp});
    if (current()->Focus() != find(u"Join our Discord!")) throw std::runtime_error("No Discord row below Logout");
    current()->ProcessMessage({1, kMsgUp});
    if (current()->Focus() != find(u"Logout")) return 1;
    // The port's Friends List button between Join Game and Logout.
    current()->ProcessMessage({1, kMsgUp});
    if (!current()->Focus() || current()->Focus() != current()->FindControl(CalcStrCRC("FriendsListButton"))) return 1;
    current()->ProcessMessage({1, kMsgUp});
    if (current()->Focus() != find(u"Join Game")) return 1;
    {
        int joins = 0;
        auto join = [&] { ++joins; };
        auto* lobbyPage = current();
        ui::ConfirmJoinGame(1, false, join);
        ui::ConfirmJoinGame(75, false, join);
        ui::ConfirmJoinGame(0, true, join);
        ui::ConfirmJoinGame(76, true, join);
        if (joins != 4 || current() != lobbyPage) return 1;
        for (int ping : {0, 76}) {
            ui::ConfirmJoinGame(ping, false, join);
            auto* body = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
            if (joins != 4 || !body || body->textCRC != 0x11f8962b) return 1;
            if (ping) UIMB_Button1Pressed();
            else UIMB_Back();
            if (current() != lobbyPage || joins != (ping ? 5 : 4)) return 1;
        }
    }
    {
        auto* page = current();
        UIMessageBox(0xac78657d, 0, 0x80, DoReturn, DoYes);
        UIMB_Back();  // Triangle
        if (!Yes || current() != page) return 1;
        UIMessageBox(0, CalcStrCRC("menu.warnings.WantSave"), 0x24c, DoYes, DoReturn);
        if (current()->Focus() != current()->FindControl(CalcStrCRC("TheButton2"))) return 1;
        UIMB_Button2Pressed();
        if (Yes || current() != page) return 1;
        UIMessageBox(0xac78657d, 0, 0x80, DoReturn, DoYes);
        UIMB_Button1Pressed();  // Cross
        if (Yes || current() != page) return 1;
    }
    {
        auto* reconnect = ControllerReconnectManager::Get();
        for (int flags : {0x100, 0x110, 0x24c, 1}) {
            UIMessageBox(0, 0, flags);
            if (reconnect->IsReallySupressed() != bool(flags & 0x100)) return 1;
            UIMessageBoxClose();
            if (reconnect->IsReallySupressed()) return 1;
        }
        const bool wasShell = CSettings::Get()->inShell;
        CSettings::Get()->inShell = true;
        auto* parent = current();
        for (const char* name : {"ShowBonuses", "PlayBonusMenu"}) {
            auto page = std::make_shared<CUIMenu>(CalcStrCRC(name));
            if (!MenuManager()->LaunchMenu(page->Crc(), 0, 0, 1, page)) return 1;
        }
        reconnect->SetSupressed(true);
        if (!reconnect->IsReallySupressed()) return 1;
        UIMessageBox(0, 0, 1);
        if (reconnect->IsReallySupressed()) return 1;
        UIMessageBoxClose();
        if (!reconnect->IsReallySupressed()) return 1;
        CUITimedVideoControl bonus(0);
        bonus.nextMenu = CalcStrCRC("ShowBonuses");
        bonus.LoadMenu();
        if (reconnect->IsSupressed() || current()->Crc() != bonus.nextMenu) return 1;
        MenuManager()->GoBackAMenu(true);
        if (current() != parent) return 1;
        CSettings::Get()->inShell = wasShell;
    }
    auto signOut = [] {
        press(u"Logout");
        if (current()->Crc() != CalcStrCRC("MessageBoxMenu")) throw std::runtime_error("Missing logout prompt");
        UIMB_Button1Pressed();
        waitFor([] { return find(u"Disconnect From Network"); });
        press(u"Disconnect From Network");
    };
    std::cout << "Account creation and login passed\n";
    {
        // The cross-save account prompt (profile menu L1 / R1 without a run sign-in): the same 16-character fields.
        auto* lobby = current();
        std::string gotNick, gotPassword;
        ui::PromptAccount([&](std::string n, std::string p) { gotNick = std::move(n), gotPassword = std::move(p); });
        auto* name = dynamic_cast<CUITextEditControl*>(current()->Focus());
        if (!name || name->masked || name->capacity != 17) return 1;
        enter(u"ALPHA");
        auto* field = dynamic_cast<CUITextEditControl*>(current()->Focus());
        if (!field || !field->masked || field->capacity != 17) return 1;
        enter(kAlphaPassword);
        if (gotNick != "ALPHA" || gotPassword != "FSWALPHA12345678" || current() != lobby) return 1;
        ui::PromptAccount([&](std::string n, std::string p) { gotNick = std::move(n), gotPassword = std::move(p); });
        enter(u"BRAVO");
        enter(u"TEST");  // no minimum here: older short accounts
        if (gotNick != "BRAVO" || gotPassword != "TEST" || current() != lobby)
            throw std::runtime_error("Cross-save prompt refused a short password");
        std::cout << "Cross-save account prompt takes 16-character passwords\n";
        // Account names and passwords are capitals only, whatever wrote them (the server's passwords are capitals).
        ui::PromptAccount([&](std::string n, std::string p) { gotNick = std::move(n), gotPassword = std::move(p); });
        paste("Bravo");
        paste("fswBravo12");
        if (gotNick != "BRAVO" || gotPassword != "FSWBRAVO12" || current() != lobby)
            throw std::runtime_error("Account prompt kept lower case");
        std::cout << "Account editors keep capitals only\n";
        // Touch (Android): every tap types exactly one key, overlapping taps of two thumbs and a lift and the next
        // landing in one VBlank included; a tap off the keys types nothing; the legend's Select finishes the entry.
        using fsw::touch::Phase;
        ui::PromptAccount([&](std::string n, std::string p) { gotNick = std::move(n), gotPassword = std::move(p); });
        name = dynamic_cast<CUITextEditControl*>(current()->Focus());
        if (!name) return 1;
        touchFrame({});  // the runtime's frames before the first touch
        tap(keyPoint('A'));
        tap(keyPoint('B'));
        touchFrame({finger(Phase::Down, 2, keyPoint('C'))});
        touchFrame({finger(Phase::Down, 3, keyPoint('D'))});  // the second thumb before the first lifts
        touchFrame({finger(Phase::Up, 2, keyPoint('C'))});
        touchFrame({finger(Phase::Up, 3, keyPoint('D'))});
        touchFrame({});
        touchFrame({finger(Phase::Down, 4, keyPoint('E'))});
        touchFrame({finger(Phase::Up, 4, keyPoint('E')), finger(Phase::Down, 5, keyPoint('E'))});  // a double letter
        touchFrame({finger(Phase::Up, 5, keyPoint('E'))});
        touchFrame({});
        touchFrame({});
        float cw, ch;
        tap(name->CellPoint(4, 6, &cw, &ch));  // inside the grid's frame, no key there
        if (std::string(name->text) != "ABCDEE")
            throw std::runtime_error("Touch typing gave \"" + std::string(name->text) + "\"");
        tap(legendPoint(0));  // Select: finishes, types nothing
        auto* password = dynamic_cast<CUITextEditControl*>(current()->Focus());
        if (!password || !password->masked || password == name) throw std::runtime_error("Select did not finish the name");
        for (char c : std::string("XY7")) tap(keyPoint(c));
        // Show password (the legend's Y; a button on touch): shown in clear, then hidden again
        if (password->reveal || current()->legendText[3] != CalcStrID("menu.port.online.ShowPassword"))
            throw std::runtime_error("Password not hidden at first");
        tap(legendPoint(3));
        if (!password->reveal || current()->legendText[3] != CalcStrID("menu.port.online.HidePassword"))
            throw std::runtime_error("Show password did not show it");
        current()->ProcessMessage({1, kMsgY});  // the pad's / keyboard's Y
        if (password->reveal) throw std::runtime_error("Y did not hide the password");
        tap(legendPoint(0));
        if (gotNick != "ABCDEE" || gotPassword != "XY7" || current() != lobby)
            throw std::runtime_error("Touch sign-in sent " + gotNick + " / " + gotPassword);
        // the editor opens hidden again
        ui::PromptAccount([&](std::string n, std::string p) { gotNick = std::move(n), gotPassword = std::move(p); });
        enter(u"ABC");
        if (auto* again = dynamic_cast<CUITextEditControl*>(current()->Focus()); !again || again->reveal) return 1;
        enter(u"DEF");
        fsw::input::InputFrame idle;
        ui::touch::Frame(false, {}, idle, 640, 480, 640, 480, 0.02f);  // touch no longer in use
        std::cout << "Touch typing: one key per tap, Select finishes, Show password\n";
        // The mouse (the legend as buttons while the keyboard / mouse are in use): a click types one key, Select and
        // Show password are buttons, Select finishes without typing the last key again.
        ui::PromptAccount([&](std::string n, std::string p) { gotNick = std::move(n), gotPassword = std::move(p); });
        name = dynamic_cast<CUITextEditControl*>(current()->Focus());
        if (!name) return 1;
        mouseFrame({0, 0}, false);
        if (!ui::kbm::ButtonLegend()) throw std::runtime_error("No legend buttons for the mouse");
        for (char c : std::string("MOUSE")) click(keyPoint(c));
        if (std::string(name->text) != "MOUSE")
            throw std::runtime_error("Mouse typing gave \"" + std::string(name->text) + "\"");
        click(legendPoint(0));
        password = dynamic_cast<CUITextEditControl*>(current()->Focus());
        if (!password || !password->masked || password == name) throw std::runtime_error("Select button (mouse)");
        for (char c : std::string("K9")) click(keyPoint(c));
        click(legendPoint(3));
        if (!password->reveal) throw std::runtime_error("Show password button (mouse)");
        click(legendPoint(3));
        if (password->reveal) throw std::runtime_error("Hide password button (mouse)");
        click(legendPoint(0));
        if (gotNick != "MOUSE" || gotPassword != "K9" || current() != lobby)
            throw std::runtime_error("Mouse sign-in sent " + gotNick + " / " + gotPassword);
        // a controller: the glyph legend again
        ui::kbm::SetFrame({}, 640, 480, 640, 480, fsw::input::ControllerFamily::PlayStation);
        if (ui::kbm::ButtonLegend()) throw std::runtime_error("Legend buttons with a controller");
        std::cout << "Mouse: one key per click, Select and Show password buttons\n";
    }
    // Minimal input fixture exercises the imported control and its callbacks
    // without requiring a rendered shell or shipping any menu data.
    static constexpr char grid[] =
        "$Begin\nBEGIN_HEADER\nEND_HEADER\nBEGIN_CONTROL\n,GSUserText,NoData,\n"
        ",BEGIN_BUTTON,CUITextEditControl,\n,END_BUTTON,\nEND_CONTROL\n$End\n";
    for (auto file : {"GSUserMenu.csv", "GSPWDMenu.csv", "GSVerifyMenu.csv"})
        ZeroFile::AddMemFiles({{CalcLowerCRC(file), reinterpret_cast<const uint8_t*>(grid), sizeof grid}}, grid);
    {
        std::vector<ui::OnlineSession::Game> rooms(102);
        for (size_t i = 0; i < rooms.size(); ++i) {
            rooms[i].name = "Host" + std::to_string(i);
            rooms[i].capacity = 2;
            rooms[i].players = 1;
        }
        rooms[0].name = "Elsewhere";
        rooms[1].players = 2;
        auto local = rooms;
        ui::OnlineSession::FilterRooms(rooms, "oST", false);
        if (rooms.size() != 99 || rooms.front().name != "Host2" || rooms.back().name != "Host100") return 1;
        ui::OnlineSession::FilterRooms(local, "oST", true);
        if (local.size() != 100 || local.back().name != "Host101") return 1;
    }
    Peer other(argv[2]);
    other.createAccount("BRAVO", "TEST");
    other.login("BRAVO", "TEST");
    static constexpr char browser[] =
        "$Begin\nBEGIN_HEADER\n,,DefaultControl,crc,GamesListButton,\nEND_HEADER\n"
        "BEGIN_CONTROL\n,GamesListButton,NoData,\n,BEGIN_BUTTON,CUIIconListBoxControl,\n"
        ",END_BUTTON,\nEND_CONTROL\n$End\n";
    auto installBrowser = [] {
        ZeroFile::AddMemFiles({{CalcLowerCRC("OptiMatchResultsMenu.csv"),
            reinterpret_cast<const uint8_t*>(browser), sizeof browser}}, browser);
    };
    other.hostGame("0,0,1,0,unknown,pv=" + std::to_string(fsw::coop::protocolVersion));
    waitFor([&] { other.poll(); return !other.list().empty(); });
    press(u"Join Game");
    auto* list = dynamic_cast<CUIListBoxControl*>(current()->Focus());
    if (!list || current()->Crc() != CalcStrCRC("OptiMatchResultsMenu")) return 1;
    if (list->crc != CalcStrCRC("GamesListButton") || list->font != CalcStrCRC("OCRAEXT12") ||
        current()->legendText[3] != CalcStrID("menu.Globals.Refresh")) return 1;
    waitFor([&] { return list->count == 1; });
    auto summary = [] {
        auto* control = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("BrowserResults")));
        return control ? control->wtext : std::u16string{};
    };
    if (list->matches.size() != 1 || list->matches.front().chapter != u"Unknown" ||
        list->matches.front().headset || list->matches.front().privateRoom ||
        list->matches.front().connection != 0x26b45908 || summary() != u"Mission unavailable") return 1;
    if ((current()->legendOn & 1) || list->items.front() != "BRAVO") return 1;
    current()->ProcessMessage({1, kMsgA});
    current()->ProcessMessage({1, kMsgX});
    if (current()->Crc() != CalcStrCRC("GSUserMenu")) return 1;
    enter(u"ZZ");
    waitFor([&] { return list->count == 0; });
    if (!list->matches.empty() || !summary().empty()) return 1;
    current()->ProcessMessage({1, kMsgX});
    enter(u"RAV");
    waitFor([&] { return list->count == 1; });
    current()->ProcessMessage({1, kMsgX});
    enter(u"ZZ");
    waitFor([&] { return list->count == 0; });
    current()->ProcessMessage({1, kMsgY});
    waitFor([&] { return list->count == 1; });
    current()->ProcessMessage({1, kMsgBack});
    other.leave();
    // Both peers reuse the same loopback QR port. Observe a lobby message
    // sent after PART before opening another staging room at that address.
    waitFor([&] { return other.list().empty(); });
    other.say("LEFT");
    waitFor([] {
        for (auto& [id, control] : current()->controls)
            if (auto* line = dynamic_cast<CUIStaticControl*>(control.get()); line && line->wtext == u"BRAVO: LEFT")
                return true;
        return false;
    });
    std::cout << "Unavailable game visible and disabled\n";
    auto hostInput = [](int msg) {
        current()->ProcessMessage({1, msg});
        current()->Update(20);
    };
    auto* hostChapter = dynamic_cast<CUIMultipleFunctionalButton*>(current()->FindControl(CalcStrCRC("ChapterButton")));
    auto* privacy = dynamic_cast<CUISelectorControl*>(current()->FindControl(CalcStrCRC("SessionControl")));
    auto* submit = current()->FindControl(CalcStrCRC("DeployButton"));
    auto* timeline = dynamic_cast<CUISliderControl*>(current()->FindControl(CalcStrCRC("TimeLine")));
    if (!hostChapter || !privacy || !submit || !timeline || !timeline->image.HasImage() ||
        !timeline->cursorHighlight.HasImage()) return 1;
    if (argc == 4) {
        // Use the isolated server fixture's scratch directory. Change the
        // available chapters while the same account remains signed in.
        const auto original = MMI::GetBOLTPath();
        const auto root = std::filesystem::path(argv[3]).parent_path() / "loose";
        const auto chapters = root / "Chapters";
        std::filesystem::create_directories(chapters);
        for (auto file : {"Shell.pak", "DL1.pak", "DL2.pak"})
            std::ofstream(chapters / file).put('1');
        MMI::SetBOLTPath(root);
        press(u"Create Game");
        if (current()->Focus() != submit || hostChapter->label != u"Epilogue 1") return 1;
        hostInput(kMsgDown);
        hostInput(kMsgRight);
        if (hostChapter->label != u"Epilogue 2") return 1;
        hostInput(kMsgDown);
        if (current()->Focus() != timeline || timeline->hidden) return 1;
        hostInput(kMsgDown);
        auto* replay = current()->FindControl(CalcStrCRC("ViewReplayButton"));
        if (!replay || current()->Focus() != replay) return 1;
        hostInput(kMsgA);
        auto* message = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
        if (!message || message->textCRC != CalcStrCRC("menu.warnings.replay.noreplay")) return 1;
        UIMB_Button1Pressed();
        if (current()->Focus() != replay || hostChapter->label != u"Epilogue 2") return 1;
        std::cout << "Empty co-op replay returned to the selected chapter\n";
        hostInput(kMsgBack);
        const auto previousRoot = CProfileManager::SaveRoot();
        CProfileManager::SetSaveRoot(root / "saves");
        auto* profile = CProfileManager::Get();
        MMI::SetVSyncHook([] { return false; });
        const bool added = profile->AddProfile("Timeline", 0, 0);
        MMI::SetVSyncHook(nullptr);
        UIMB_Button2Pressed();  // dismiss the profile save question after stopping the menu loop
        CLoadSaveFile file;
        CRandomManager random;
        CReplayManager writer;
        writer.StartRecording(random);
        if (!added || !writer.UpdateRecord(20, 20, random) || !writer.RecordInput({}, true, true)) return 1;
        writer.Freeze();
        file.replay = writer.Save(20);
        file.missionCRC = CalcStrCRC("Epilogue2");
        const auto chapter = CUIMissionDataManager::Get()->GetMissionIndex(file.missionCRC);
        if (!profile->WriteCheckpoint(Checkpoint::Oscar, "FSW-Oscar-1 1", chapter, 0, &file)) return 1;
        press(u"Create Game");
        auto* label = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TimeLineText")));
        if (!label || timeline->interval != 1 || timeline->activatedFunction != CalcStrCRC("ADJUST_TIMELINE")) return 1;
        label->hidden = true;
        timeline->ProcessMessage({1, kMsgLeft});
        if (timeline->interval || label->hidden || label->textCRC != CalcStrCRC("script.savepoints.beginning")) return 1;
        timeline->ProcessMessage({1, kMsgLeft});
        if (timeline->interval) return 1;
        timeline->ProcessMessage({1, kMsgRight});
        if (timeline->interval != 1 || label->textCRC != CalcStrCRC("script.savepoints.Oscar")) return 1;
        CUISliderControl redeploy(0);
        redeploy.function = CalcStrCRC("CONFIRM_REDEPLOY");
        if (!redeploy.ProcessMessage({1, kMsgA})) return 1;
        message = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
        if (!message || message->textCRC != CalcStrCRC("menu.Globals.UnsavedLost")) return 1;
        UIMB_Button2Pressed();
        if (timeline->interval != 1 || current()->Focus() != submit) return 1;
        hostInput(kMsgUp);
        hostInput(kMsgUp);
        hostInput(kMsgA);
        message = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
        if (!message || message->textCRC != CalcStrCRC("menu.warnings.coopreplay") ||
            current()->Focus() != current()->FindControl(CalcStrCRC("TheButton2"))) return 1;
        UIMB_Button2Pressed();
        if (current()->Focus() != replay || timeline->interval != 1) return 1;
        hostInput(kMsgA);
        if (!profile->WriteCheckpoint(Checkpoint::Oscar, "FSW-Oscar-1 2", chapter)) return 1;
        UIMB_Button1Pressed();
        message = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
        if (!message || message->textCRC != CalcStrCRC("menu.warnings.replay.noreplay")) return 1;
        UIMB_Button1Pressed();
        // The solo aliases read this slot directly, without the co-op
        // confirmation or the list of separately named recordings.
        for (uint32_t action : {CalcStrCRC("BEGIN_REPLAY"), 0xd6cc1828u}) {
            if (!CallFunctionalButton(action, nullptr)) return 1;
            message = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
            if (!message || message->textCRC != 0xaeaf3cc1u) return 1;
            UIMB_Button1Pressed();
            if (timeline->interval != 1 || current()->Focus() != replay) return 1;
        }
        if (profile->ReadCheckpoint(Checkpoint::Oscar, chapter).empty()) return 1;
        hostInput(kMsgBack);
        CProfileManager::SetSaveRoot(previousRoot);
        std::cout << "Checkpoint replay confirmation, cancel and overwrite passed\n";
        std::filesystem::remove(chapters / "DL1.pak");
        press(u"Create Game");
        if (hostChapter->label != u"Epilogue 2") return 1;
        hostInput(kMsgUp);
        if (current()->Focus() != privacy || privacy->GetValueInt() != 0) return 1;
        hostInput(kMsgRight);
        if (privacy->GetValueInt() != 1) return 1;
        hostInput(kMsgDown);
        std::filesystem::remove(chapters / "DL2.pak");
        if (current()->Focus() != submit) return 1;
        hostInput(kMsgA);
        waitFor([] { return find(u"Join Game"); });
        auto unavailable = [] {
            for (auto& [id, c] : current()->controls)
                if (auto* line = dynamic_cast<CUIStaticControl*>(c.get());
                    line && !line->hidden && line->wtext == u"Mission unavailable") return true;
            return false;
        };
        if (!unavailable() || !other.list().empty()) return 1;
        std::ofstream(chapters / "DL2.pak").put('1');
        press(u"Create Game");
        if (unavailable() || hostChapter->label != u"Epilogue 2") return 1;
        if (current()->Focus() != submit) return 1;
        hostInput(kMsgA);
        enter(u"ROOM");
        std::filesystem::remove(chapters / "DL2.pak");
        enter(u"ROOM");
        waitFor(unavailable);
        if (!find(u"Join Game") || !other.list().empty()) return 1;
        press(u"Create Game");
        if (hostChapter->label != u"No missions installed" || submit->enabled || !timeline->hidden ||
            current()->Focus() != privacy) return 1;
        hostInput(kMsgLeft);
        hostInput(kMsgBack);
        MMI::SetBOLTPath(original);
        std::cout << "Host refreshed optional missions and refused a removed chapter before and during password entry\n";
    }
    if (std::getenv("FSW_TEST_INSTALL")) {
        press(u"Create Game");
        hostInput(kMsgUp);
        if (current()->Focus() != privacy || privacy->GetValueInt() != 0) return 1;
        hostInput(kMsgRight);
        if (privacy->GetValueInt() != 1) return 1;
        hostInput(kMsgDown);
        if (current()->Focus() != submit) return 1;
        hostInput(kMsgA);
        enter(u"ROOM");
        enter(u"ROOM");
        auto* options = current()->FindControl(CalcStrCRC("OptionsButton"));
        auto* deploy = current()->FindControl(CalcStrCRC("ResumeButton"));
        auto* mate = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TeammateText2")));
        if (!options || !deploy || !mate) return 1;
        waitFor([&] { return current()->Focus() == options; });
        checkRows({"OptionsButton"});
        if (current()->legend[0].x != .1f || current()->legend[1].x != .7f) return 1;
        if (deploy->enabled || find(u"Ready") || find(u"Chat")) return 1;
        auto roster = [](std::u16string_view expected) {
            for (auto& [id, c] : current()->controls)
                if (auto* line = dynamic_cast<CUIStaticControl*>(c.get());
                    line && !line->hidden && line->wtext == expected) return true;
            return false;
        };
        std::vector<Game> games;
        waitFor([&] {
            games = other.list();
            return games.size() == 1 && games.front().name == "ALPHA" && games.front().players == 1 &&
                   games.front().capacity == 2;
        });
        if (!ui::CanJoinMission(games.front().map)) return 1;
        if (!games.front().passwordRequired) return 1;
        other.join(games.front(), "ROOM");
        waitFor([&] { return roster(u"Alpha   ALPHA    Bravo   BRAVO"); });
        checkRows({"OptionsButton", "RedeployButton", "ReplayButton"});
        current()->ProcessMessage({1, kMsgDown});
        if (current()->Focus() != find(u"Ready") || mate->wtext != u"BRAVO") return 1;
        if (!(current()->legendOn & 4) || current()->legend[2].y >= current()->legend[0].y) return 1;
        try {
            other.kick("ALPHA");
            return 1;
        } catch (const std::runtime_error&) {}
        press(u"Ready");
        other.setReady(true);
        auto negotiated = std::async(std::launch::async, [&] { return other.negotiate(); });
        waitFor([&] {
            return deploy->enabled && roster(u"Alpha   ALPHA   Ready    Bravo   BRAVO   Ready");
        });
        auto link = negotiated.get();
        other.poll();
        if (!other.allReady()) return 1;
        current()->ProcessMessage({1, kMsgBack});
        if (!current()->Focus() || current()->Focus() != current()->FindControl(CalcStrCRC("TheButton2"))) return 1;
        UIMB_Button2Pressed();
        other.poll();
        if (!deploy->enabled || !other.allReady() || other.players().size() != 2) return 1;
        press(u"Unready");
        waitFor([&] { other.poll(); return !other.allReady() && find(u"Ready"); });
        press(u"Chat");
        enter(u"HELLO");
        waitFor([&] {
            for (auto& message : other.poll()) if (message.text == "HELLO") return true;
            return false;
        });
        auto transcript = [] {
            std::vector<std::u16string> lines;
            for (auto& [id, control] : current()->controls)
                if (auto* line = dynamic_cast<CUIStaticControl*>(control.get());
                    line && !line->hidden && line->wtext.find(u": ") != std::u16string::npos)
                    lines.push_back(line->wtext);
            return lines;
        };
        other.say("ONE");
        other.say("TWO");
        waitFor([&] { return transcript() == std::vector<std::u16string>{u"You: HELLO", u"BRAVO: ONE", u"BRAVO: TWO"}; });
        other.say("THREE");
        waitFor([&] { return transcript() == std::vector<std::u16string>{u"BRAVO: ONE", u"BRAVO: TWO", u"BRAVO: THREE"}; });
        checkChatLayout();
        other.leave();
        waitFor([&] { return mate->wtext.empty() && !find(u"Chat"); });
        other.say("LOBBY");
        // JOIN follows the lobby message on the same connection. Once
        // Bravo reappears, the earlier message has also been processed.
        other.join(games.front(), "ROOM");
        waitFor([&] { return roster(u"Alpha   ALPHA    Bravo   BRAVO"); });
        if (transcript() != std::vector<std::u16string>{u"BRAVO: ONE", u"BRAVO: TWO", u"BRAVO: THREE"}) return 1;
        if (!(current()->legendOn & 4) || current()->legend[2].y != current()->legend[0].y) return 1;
        current()->ProcessMessage({1, kMsgX});
        auto* prompt = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
        if (!prompt || prompt->wtext.find(u"BRAVO") == std::u16string::npos ||
            current()->Focus() != current()->FindControl(CalcStrCRC("TheButton2"))) return 1;
        UIMB_Button2Pressed();
        if (!find(u"Chat")) return 1;
        current()->ProcessMessage({1, kMsgX});
        UIMB_Button1Pressed();
        waitFor([&] { other.poll(); return !other.inRoom() && mate->wtext.empty() && !find(u"Chat"); });
        // Alone in the room: X is the friends list (to invite a friend), no longer the kick.
        if (!(current()->legendOn & 4) ||
            current()->legendText[2] != CalcStrID("menu.XBoxLive.General.MyLiveMenu.FriendsList") ||
            !other.players().empty()) return 1;
        other.join(games.front(), "ROOM");
        waitFor([&] { return mate->wtext == u"BRAVO"; });
        other.leave();
        waitFor([&] { return mate->wtext.empty() && !find(u"Chat"); });
        std::cout << "Host kick, cancel and rejoin passed\n";
        current()->ProcessMessage({1, kMsgBack});
        if (current()->Crc() != CalcStrCRC("MessageBoxMenu")) return 1;
        UIMB_Button1Pressed();
        waitFor([] { auto* join = find(u"Join Game"); return join && join->enabled; });
        if (current()->legend[0].x != .28f || current()->legend[1].x != .57f) return 1;
        auto map = games.front().map;
        if (map.find(",cv=") == std::string::npos) return 1;
        // Drive the friends controls over the same private server as the room browser.
        // The test has no shell loaded, so supply the two menus' control definitions.
        static constexpr char friendsList[] =
            "$Begin\nBEGIN_HEADER\n,,DefaultControl,crc,FriendsList,\nEND_HEADER\n"
            "BEGIN_CONTROL\n,FriendsList,NoData,\n,BEGIN_BUTTON,CUIIconListBoxControl,\n"
            ",END_BUTTON,\nEND_CONTROL\n$End\n";
        static constexpr char actions[] =
            "$Begin\nBEGIN_HEADER\n,,DefaultControl,crc,Button1,\nEND_HEADER\n"
            "BEGIN_CONTROL\n,Button1,NoData,\n,BEGIN_BUTTON,CUILaunchMenuButton,\n,END_BUTTON,\nEND_CONTROL\n"
            "BEGIN_CONTROL\n,Button2,NoData,\n,BEGIN_BUTTON,CUILaunchMenuButton,\n,END_BUTTON,\nEND_CONTROL\n$End\n";
        ZeroFile::AddMemFiles({
            {CalcLowerCRC("FriendsListMenu.csv"), reinterpret_cast<const uint8_t*>(friendsList), sizeof friendsList},
            {CalcLowerCRC("FriendsActionMenu.csv"), reinterpret_cast<const uint8_t*>(actions), sizeof actions}},
            friendsList);
        fsw::menutext::Setup(kLanguageEnglish);
        namespace fr = fsw::friends;
        auto awaitFlags = [&](uint32_t mask, uint32_t expected) {
            waitFor([&] {
                other.poll();
                ui::friends::Update();
                return (ui::friends::StateOf("BRAVO") & mask) == expected;
            });
        };
        other.friendCommand(fr::AddCommand("ALPHA"));
        awaitFlags(fr::ReceivedRequest, fr::ReceivedRequest);
        ui::friends::GetBackend()->command(fr::IdCommand("ACCEPT", other.profile()));
        awaitFlags(fr::ReceivedRequest | fr::Online, fr::Online);
        auto action = [](const char* key, const char* button = "Button1") {
            ui::friends::GetFriendsList();
            current()->ProcessMessage({1, kMsgA});
            auto* row = dynamic_cast<CUIButton*>(current()->FindControl(CalcStrCRC(button)));
            if (!row || row->hidden || row->textCRC != CalcStrCRC(key))
                throw std::runtime_error("Missing friend action " + std::string(key));
            current()->SetFocusControl(row);
            current()->ProcessMessage({1, kMsgA});
            auto* body = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
            if (!body || body->hidden || current()->Focus() != current()->FindControl(CalcStrCRC("TheButton2")) ||
                (std::string_view(button) == "Button1" && body->wtext != u"Do you really want to join BRAVO?"))
                throw std::runtime_error("Missing friend confirmation or unsafe default focus");
        };
        auto openJoin = [&](const std::string& advertised) {
            other.hostGame(advertised);
            awaitFlags(fr::Joinable, fr::Joinable);
            action("menu.xlive.friends.JoinGame");
        };
        auto unavailable = [](const char* key) {
            waitFor([] { return current()->Crc() == CalcStrCRC("MessageBoxMenu"); });
            auto* body = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
            if (!body || body->hidden || body->textCRC != CalcStrCRC(key))
                throw std::runtime_error("Missing friend join error");
            UIMB_Button1Pressed();
            if (current()->Crc() != CalcStrCRC("LogonLiveMenu"))
                MenuManager()->GoBackToOneOf(CalcStrCRC("LogonLiveMenu"), 0, 0, 0);
        };
        openJoin(map);
        UIMB_Button2Pressed();
        if (current()->Crc() != CalcStrCRC("FriendsActionMenu")) return 1;
        current()->ProcessMessage({1, kMsgA});
        other.leave();
        awaitFlags(fr::Joinable, 0);
        UIMB_Button1Pressed();
        unavailable("menu.warnings.xlive.friendsGameNotFound");
        // The room can fill while the confirmation is still on screen.
        openJoin(map);
        {
            Peer partner(argv[2]);
            partner.login({}, {});
            waitFor([&] { other.poll(); return !partner.list().empty(); });
            partner.join(partner.list().front());
            awaitFlags(fr::Joinable, 0);
            UIMB_Button1Pressed();
            unavailable("menu.warnings.xlive.friendsGameNotFound");
            partner.leave();
        }
        other.leave();
        waitFor([&] { return other.list().empty(); });
        openJoin(map + "0");
        UIMB_Button1Pressed();
        unavailable("Menu.Error.FailedJoinFriendsGame");
        other.leave();
        awaitFlags(fr::Joinable, 0);
        openJoin(map.substr(0, map.find(",pv=")));
        UIMB_Button1Pressed();
        unavailable("menu.port.online.Version");
        other.leave();
        awaitFlags(fr::Joinable, 0);
        auto joined = [&] {
            UIMB_Button1Pressed();
            waitFor([&] {
                other.poll();
                ui::friends::Update();
                return other.players().size() == 2 && roster(u"Alpha   BRAVO    Bravo   ALPHA");
            });
            other.leave();
            waitFor([] { return current()->Crc() == CalcStrCRC("MessageBoxMenu"); });
            UIMB_Button1Pressed();
            waitFor([] { return find(u"Join Game") && find(u"Join Game")->enabled; });
        };
        openJoin(map);
        joined();
        other.hostGame(map, "SECRET");
        auto invite = [&] {
            const auto* entries = other.friendsList();
            if (!entries || entries->size() != 1) throw std::runtime_error("Missing friend");
            other.friendCommand(fr::IdCommand("INVITE", entries->front().id));
            awaitFlags(fr::ReceivedInvite, fr::ReceivedInvite);
        };
        invite();
        action("menu.xlive.friends.NoToInvite", "Button2");
        UIMB_Button1Pressed();
        awaitFlags(fr::ReceivedInvite, 0);
        MenuManager()->GoBackToOneOf(CalcStrCRC("LogonLiveMenu"), 0, 0, 0);
        invite();
        action("menu.xlive.friends.YesToInvite");
        joined();
        ZeroFile::DelMemFiles(friendsList);
        fsw::menutext::Clear();
        std::cout << "Friends confirmations, host departure, incompatible games, public and invited joins passed\n";
        other.hostGame(map + "0", "SECRET");
        waitFor([&] {
            other.poll();
            const auto listed = other.list();
            return listed.size() == 1 && listed.front().map == map + "0";
        });
        Peer compatible(argv[2]);
        compatible.createAccount("DELTA", "TEST");
        compatible.login("DELTA", "TEST");
        compatible.hostGame(map, "SECRET");
        waitFor([&] {
            other.poll();
            compatible.poll();
            return other.list().size() == 2;
        });
        installBrowser();
        press(u"Join Game");
        list = dynamic_cast<CUIListBoxControl*>(current()->Focus());
        if (!list) return 1;
        waitFor([&] { return list->count == 2; });
        auto selectHost = [&](const char* name) {
            if (list->items[list->selected] != name)
                current()->ProcessMessage({1, list->selected ? kMsgUp : kMsgDown});
            current()->Update(20);
            return list->items[list->selected] == name;
        };
        if (!selectHost("BRAVO")) return 1;
        current()->ProcessMessage({1, kMsgA});
        waitFor([&] { return summary() == u"Mission version mismatch"; });
        if (other.players().size() != 1) return 1;
        if (!selectHost("DELTA") || !summary().empty() || !(current()->legendOn & 1))
            throw std::runtime_error("Version error followed selection to a compatible host");
        if (!selectHost("BRAVO") || summary() != u"Mission version mismatch" || (current()->legendOn & 1))
            throw std::runtime_error("Mismatched listing still offers Join");
        compatible.leave();
        compatible.logout();
        current()->ProcessMessage({1, kMsgBack});
        ZeroFile::DelMemFiles(browser);
        other.leave();
        waitFor([&] { return other.list().empty(); });
        std::cout << "Rejected mismatched mission before password prompt\n";
        map.at(map.find(',') + 1) = '1'; // advertise a headset
        other.hostGame(map, "SECRET");
        waitFor([&] {
            other.poll();
            const auto listed = other.list();
            return listed.size() == 1 && listed.front().name == "BRAVO";
        });
        installBrowser();
        press(u"Join Game");
        list = dynamic_cast<CUIListBoxControl*>(current()->Focus());
        if (!list) return 1;
        waitFor([&] { return list->count == 1; });
        if (list->matches.size() != 1 || list->matches.front().chapter.starts_with(u"Unknown") ||
            !list->matches.front().privateRoom || !list->matches.front().headset || !summary().empty()) return 1;
        if (!(current()->legendOn & 1) || list->items.front() != "BRAVO") return 1;
        current()->ProcessMessage({1, kMsgA});
        enter(u"BAD");
        waitFor([&] {
            current()->ProcessMessage({1, kMsgA});
            return current()->Crc() == CalcStrCRC("GSPWDMenu");
        });
        enter(u"SECRET");
        waitFor([&] {
            other.poll();
            return roster(u"Alpha   BRAVO    Bravo   ALPHA") && !deploy->enabled && other.players().size() == 2;
        });
        ZeroFile::DelMemFiles(browser);
        if (!transcript().empty() || (current()->legendOn & 4)) return 1;
        for (auto message : {"ONE", "TWO", "ABCDEFGHIJKLMNOPQRSTUVWXYZ1234"}) other.say(message);
        waitFor([&] { return transcript().size() == 3; });
        checkChatLayout();
        current()->ProcessMessage({1, kMsgX});
        if (current()->Crc() == CalcStrCRC("MessageBoxMenu")) return 1;
        auto departure = [](bool kicked) {
            waitFor([] { return current()->Crc() == CalcStrCRC("MessageBoxMenu"); });
            auto* line = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC(kicked ? "TheHeader" : "TheText")));
            if (!line || line->hidden || line->wtext.empty()) throw std::runtime_error("Missing guest notice");
            UIMB_Button1Pressed();
        };
        press(u"Chat");
        other.kick("ALPHA");
        waitFor([&] { other.poll(); return other.players().size() == 1; });
        enter(u"DRAFT");
        departure(true);
        waitFor([] { auto* join = find(u"Join Game"); return join && join->enabled; });
        std::cout << "Guest removal returned to the lobby\n";
        auto rejoin = [&] {
            installBrowser();
            press(u"Join Game");
            list = dynamic_cast<CUIListBoxControl*>(current()->Focus());
            waitFor([&] { return list && list->count == 1; });
            current()->ProcessMessage({1, kMsgA});
            enter(u"SECRET");
            // JOIN follows any earlier message from the editor.
            waitFor([&] {
                for (const auto& message : other.poll())
                    if (message.text == "DRAFT") throw std::runtime_error("Room draft escaped to public chat");
                return other.players().size() == 2 && find(u"Chat");
            });
            ZeroFile::DelMemFiles(browser);
        };
        rejoin();
        current()->ProcessMessage({1, kMsgBack});
        if (current()->Crc() != CalcStrCRC("MessageBoxMenu")) return 1;
        UIMB_Button1Pressed();
        waitFor([] { auto* join = find(u"Join Game"); return join && join->enabled; });
        waitFor([&] { other.poll(); return other.players().size() == 1; });
        rejoin();
        other.leave();
        departure(false);
        waitFor([] { return find(u"Join Game"); });
        std::cout << "Host departure returned guest to the lobby\n";
        std::cout << "Hosting, joining, staging and chat passed\n";
    }
    signOut();
    if (fsw::warriorspy::rememberedAccount()) return 1;
    MenuManager()->CollectGarbage();
    if (current()->Crc() != CalcStrCRC("MultiplayerMenu")) return 1;
    auto* profiles = CProfileManager::Get();
    auto& online = profiles->Profile(profiles->GetCurrentProfileIdx()).online;
    online.appearOnline = 0;
    other.createAccount("CHARLIE", "TEST");  // an older short account: Select Account still signs it in
    ui::OpenWarriorSpy();
    current()->ProcessMessage({1, kMsgDown});
    if (current()->Focus() != current()->FindControl(CalcStrCRC("SelectGameAcctButton"))) return 1;
    current()->ProcessMessage({1, kMsgA});
    paste("charlie");  // lower case from a system keyboard: signs in as the capitals the account has
    if (auto* field = dynamic_cast<CUITextEditControl*>(current()->Focus()); !field || field->capacity != 17) return 1;
    paste("test");
    waitFor([] { return find(u"Join Game"); });
    if (find(u"Chat") || !find(u"Create Game")) return 1;
    if (auto run = fsw::warriorspy::rememberedAccount(); !run || run->nick != "CHARLIE" || run->password != "TEST")
        return 1;
    signOut();
    if (fsw::warriorspy::rememberedAccount()) return 1;  // an explicit sign-out forgets it
    MenuManager()->CollectGarbage();
    ZeroFile::DelMemFiles(box);
    online.appearOnline = 1;
    std::cout << "Profile public chat opt-out passed\n";
    static constexpr char logon[] =
        "$Begin\nBEGIN_HEADER\n,,DefaultControl,crc,Login,\nEND_HEADER\nBEGIN_CONTROL\n,Login,NoData,\n"
        ",BEGIN_BUTTON,CUIFunctionalButton,\n,,Function,crc,SELECT_ACCOUNT,\n"
        ",END_BUTTON,\nEND_CONTROL\n$End\n";
    static constexpr char lobby[] =
        "$Begin\nBEGIN_HEADER\n,,DefaultControl,crc,Create,\nEND_HEADER\n"
        "BEGIN_CONTROL\n,Create,NoData,\n,BEGIN_BUTTON,CUIFunctionalButton,\n"
        ",,Function,crc,LOAD_COOP,\n,,DownControl,crc,Search,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,Search,NoData,\n,BEGIN_BUTTON,CUIFunctionalButton,\n"
        ",,Function,crc,OPTI_MATCH_SELECTOR_PRESSED,\n,END_BUTTON,\nEND_CONTROL\n$End\n";
    static constexpr char deploy[] =
        "$Begin\nBEGIN_HEADER\nEND_HEADER\nBEGIN_CONTROL\n,DeployButton,NoData,\n"
        ",BEGIN_BUTTON,CUIFunctionalButton,\n,,UpControl,crc,SessionControl,\n"
        ",,DownControl,crc,ChapterButton,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,ViewReplayButton,NoData,\n,BEGIN_BUTTON,CUIFunctionalButton,\n"
        ",,Function,crc,BEGIN_REPLAY,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,ChapterButton,NoData,\n,BEGIN_BUTTON,CUIMultipleFunctionalButton,\n"
        ",,UpControl,crc,DeployButton,\n,END_BUTTON,\nEND_CONTROL\n"
        "BEGIN_CONTROL\n,SessionControl,NoData,\n,BEGIN_BUTTON,CUISelectorControl,\n"
        ",,AppendItem,crc,Public,\n,,AppendItem,crc,Private,\n,,DownControl,crc,DeployButton,\n"
        ",END_BUTTON,\nEND_CONTROL\n$End\n";
    ZeroFile::AddMemFiles({{CalcLowerCRC("DeployMenu.csv"), reinterpret_cast<const uint8_t*>(deploy), sizeof deploy}}, deploy);
    ZeroFile::AddMemFiles({{CalcLowerCRC("LiveMainMenu.csv"), reinterpret_cast<const uint8_t*>(lobby), sizeof lobby}}, lobby);
    ZeroFile::AddMemFiles({{CalcLowerCRC("LogonLiveMenu.csv"), reinterpret_cast<const uint8_t*>(logon), sizeof logon}}, logon);
    std::string pause = "$Begin\nBEGIN_HEADER\nEND_HEADER\n";
    for (auto name : {"Header", "TeammateText2", "LevelText2", "ResumeButton", "OptionsButton",
                      "RedeployButton", "ReplayButton"}) {
        pause += std::string("BEGIN_CONTROL\n,") + name + ",NoData,\n,BEGIN_BUTTON,";
        pause += std::string_view(name).ends_with("Button") ? "CUIFunctionalButton" : "CUIStaticControl";
        pause += ",\n,,Text,string,placeholder,\n,END_BUTTON,\nEND_CONTROL\n";
    }
    pause += "$End\n";
    ZeroFile::AddMemFiles({{CalcLowerCRC("PauseMenu.csv"),
        reinterpret_cast<const uint8_t*>(pause.c_str()), uint32_t(pause.size() + 1)}}, pause.c_str());
    ui::OpenWarriorSpy();
    if (current()->Crc() != CalcStrCRC("LogonLiveMenu")) return 1;
    auto* create = current()->FindControl(CalcStrCRC("Create"));
    if (!create || !create->hidden) return 1;
    current()->ProcessMessage({1, kMsgA});
    enter(u"ALPHA");
    enter(kAlphaPassword);
    waitFor([&] { return current()->Focus() == create; });
    if (!current()->FindControl(CalcStrCRC("Login"))->hidden ||
        current()->legendText[1] != CalcStrID("menu.Globals.MainMenu")) return 1;
    current()->ProcessMessage({1, kMsgA});
    current()->Update(20);
    auto* access = dynamic_cast<CUISelectorControl*>(current()->FindControl(CalcStrCRC("SessionControl")));
    auto* replay = dynamic_cast<CUIFunctionalButton*>(current()->FindControl(CalcStrCRC("ViewReplayButton")));
    if (!replay || replay->function != CalcStrCRC("VIEW_COOP_REPLAY")) return 1;
    if (!access || access->hidden || !create->hidden || access->GetValueInt() != 0) return 1;
    if (std::getenv("FSW_TEST_INSTALL")) {
        if (current()->Focus() != current()->FindControl(CalcStrCRC("DeployButton"))) return 1;
        current()->ProcessMessage({1, kMsgDown});
        auto* chapter = dynamic_cast<CUIMultipleFunctionalButton*>(current()->Focus());
        if (!chapter) return 1;
        const auto first = chapter->label;
        current()->ProcessMessage({1, kMsgLeft});
        current()->ProcessMessage({1, kMsgRight});
        if (chapter->label != first) return 1;
        current()->ProcessMessage({1, kMsgUp});
        current()->ProcessMessage({1, kMsgUp});
    }
    if (current()->Focus() != access) return 1;
    current()->ProcessMessage({1, kMsgRight});
    if (access->GetValueInt() != 1) return 1;
    current()->ProcessMessage({1, kMsgBack});
    current()->Update(20);
    if (!access->hidden) return 1;
    ZeroFile::DelMemFiles(deploy);
    if (current()->Focus() != create) return 1;
    current()->ProcessMessage({1, kMsgDown});
    if (current()->Focus() != current()->FindControl(CalcStrCRC("Search"))) return 1;
    current()->ProcessMessage({1, kMsgA});
    if (!dynamic_cast<CUIListBoxControl*>(current()->Focus()) || !(current()->legendOn & 8)) return 1;
    current()->ProcessMessage({1, kMsgBack});
    waitFor([&] { return create->enabled; });
    if (current()->Focus() != current()->FindControl(CalcStrCRC("Search"))) return 1;
    current()->SetFocusControl(create);
    if (std::getenv("FSW_TEST_INSTALL")) {
        other.leave();
        waitFor([&] { return other.list().empty(); });
        current()->ProcessMessage({1, kMsgA});
        current()->Update(20);
        if (access->GetValueInt()) {
            current()->ProcessMessage({1, kMsgUp});
            current()->ProcessMessage({1, kMsgLeft});
            current()->ProcessMessage({1, kMsgDown});
        }
        current()->ProcessMessage({1, kMsgA});
        auto* options = current()->FindControl(CalcStrCRC("OptionsButton"));
        waitFor([&] { return options && current()->Focus() == options; });
        auto* start = current()->FindControl(CalcStrCRC("ResumeButton"));
        auto* mate = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TeammateText2")));
        auto* level = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("LevelText2")));
        if (!start || start->enabled || find(u"Chat") || !mate || !level || !level->text.empty() ||
            level->wtext.empty() || mate->textCRC != CalcStrCRC("menu.InGame.PauseMenu.Waiting")) return 1;
        std::vector<Game> listed;
        waitFor([&] { listed = other.list(); return listed.size() == 1; });
        other.join(listed.front());
        waitFor([] { return find(u"Ready") && find(u"Chat"); });
        if (mate->wtext != u"BRAVO" || !mate->text.empty() || start->enabled) return 1;
        other.leave();
        waitFor([] { return !find(u"Chat"); });
        if (!mate->wtext.empty() || current()->Focus() != options) return 1;
        std::cout << "Staging controls and partner arrival and departure passed\n";
        // Deploy from a real room, then exercise the final chapter's shell
        // transition without loading a level or running the simulation.
        other.join(listed.front());
        waitFor([] { return find(u"Ready"); });
        press(u"Ready");
        other.setReady(true);
        auto negotiated = std::async(std::launch::async, [&] { return other.negotiate(); });
        waitFor([&] { return start->enabled; });
        auto link = negotiated.get();
        namespace coop = fsw::coop;
        coop::Handshake guest(false);
        auto receive = [&] {
            if (link->ready(10)) guest.receive(*link, link->read(), coop::Handshake::Clock::now());
        };
        current()->SetFocusControl(start);
        current()->ProcessMessage({1, kMsgA});
        waitFor([&] { receive(); return coop::Active(); });
        char path[64]{};
        int reason = 0;
        if (!TakeRebootRequest(path, sizeof path, &reason) || CSettings::Get()->soloFlag) return 1;
        MenuManager()->ClearMenuStack();
        MenuManager()->CollectGarbage();
        LoadNextCampaignMission(CalcStrCRC("none"));
        if (!TakeRebootRequest(path, sizeof path, &reason) || std::string_view(path) != "shell.pak") return 1;
        auto ack = std::async(std::launch::async, [&] {
            for (int i = 0; i < 200 && guest.phase() != coop::Handshake::Phase::Closed; ++i) receive();
        });
        coop::Finish();
        ack.get();
        if (guest.phase() != coop::Handshake::Phase::Closed) return 1;
        auto main = std::make_shared<CUIMenu>(CalcStrCRC("TestShell"));
        auto entry = std::make_unique<CUIFunctionalButton>(style);
        entry->function = CalcStrCRC("LOAD_LIVEMENUS");
        entry->menu = main.get();
        main->controls.emplace_back(CalcStrCRC("XBoxLiveButton"), std::move(entry));
        if (!MenuManager()->LaunchMenu(main->Crc(), 0, 0, 1, main)) return 1;
        ui::ResumeLobby();
        create = current()->FindControl(CalcStrCRC("Create"));
        if (!CSettings::Get()->soloFlag || !create || create->hidden || find(u"Unready"))
            throw std::runtime_error("Final chapter did not return directly to the lobby");
        waitFor([&] { return current()->Focus() == create && create->enabled && other.list().empty(); });
        other.leave();
        std::cout << "Final chapter returned to signed-in lobby and removed the room\n";
    }
    if (argc == 4) {
        std::ofstream(argv[3]).close();
        auto* login = current()->FindControl(CalcStrCRC("Login"));
        waitFor([&] {
            return !std::filesystem::exists(argv[3]) && current()->Focus() == login && login->enabled;
        });
        if (!create->hidden || find(u"Ready") || find(u"Chat")) return 1;
        current()->ProcessMessage({1, kMsgA});
        enter(u"ALPHA");
        enter(kAlphaPassword);
        waitFor([&] { return current()->Focus() == create; });
        std::cout << "Reconnected from the same account menu after server restart\n";
    }
    ZeroFile::DelMemFiles(lobby);
    std::cout << "Existing account login and lobby navigation passed\n";
    ZeroFile::DelMemFiles(logon);
    ZeroFile::DelMemFiles(grid);
    MenuManager()->ClearMenuStack();
    MenuManager()->CollectGarbage();

    // Losing the other player must not strand a script waiting for a
    // movie control that the departure prompt just removed.
    struct Movie : fsw::script::CScript {
        const char* Name() const override { return "MovieTest"; }
        int completed = 0;
        void OnMovieDone() override { ++completed; }
    };
    auto movie = std::make_unique<Movie>();
    auto* owner = movie.get();
    owner->crc = CalcStrCRC(owner->Name());
    fsw::script::CScriptManager::Get()->AttachScript(std::move(movie));
    ZeroFile::AddMemFiles({{CalcLowerCRC("MessageBoxMenu.csv"),
        reinterpret_cast<const uint8_t*>(box), sizeof box},
        {CalcLowerCRC("OutroMovieMenu.csv"), reinterpret_cast<const uint8_t*>(box), sizeof box}}, box);
    namespace coop = fsw::coop;
    CSettings::Get()->inShell = false;
    {
        const auto mission = CalcStrCRC("Chapter1_1");
        auto client = std::make_unique<Socket>(SOCK_DGRAM);
        Socket server("localhost", ntohs(client->local().sin_port), SOCK_DGRAM);
        client->connectPeer("localhost", ntohs(server.local().sin_port));
        coop::Handshake host(true), guest(false);
        auto now = coop::Handshake::Clock::now();
        auto pump = [&](Socket& socket, coop::Handshake& side) {
            if (!socket.ready(1000) || !side.receive(socket, socket.read(), now))
                throw std::runtime_error("Movie handshake failed");
        };
        host.begin(server, now);
        pump(*client, guest);
        pump(server, host);
        host.loaded(now, 123);
        guest.loaded(now, 123);
        now += 4s;
        guest.update(*client, now);
        pump(server, host);
        pump(*client, guest);
        pump(*client, guest);
        pump(server, host);
        coop::Start({std::move(client), false, mission, 0}, std::move(guest), u"Alpha");
        owner->StartMovie("D:\\Movies\\FSWINTRO.stream");
        if (owner->MovieStream() != CalcStrCRC("FSWINTRO.stream")) return 1;
        // A guest cannot close the movie locally.
        CUITimedVideoControl video(0);
        video.interrupt = true;
        video.nextMenu = CalcStrCRC("OUTRO_MOVIE_DONE");
        if (!video.ProcessMessage({1, kMsgA}) || !video.ProcessMessage({1, kMsgStart}) ||
            !owner->IsMoviePlaying()) throw std::runtime_error("Guest skipped the movie");
        // No simulation time elapses while the movie menu is blocking.
        video.stopAtEnd = false;
        video.timer = 3000;
        for (int frame = 0; frame < 5; ++frame) {
            if (frame == 4) host.skipCinematic(server, now);
            if (coop::Advance(0, 0) != coop::Frame::Advance)
                throw std::runtime_error("Movie held for a 66 ms simulation step");
            video.Update(20);
            if (owner->IsMoviePlaying() != (frame < 4))
                throw std::runtime_error("Host skip did not reach guest on movie update");
        }
        coop::ContinueSolo();
        coop::Finish();
        owner->StartMovie("Movies/FSWINTRO.stream");
        if (owner->MovieStream() != CalcStrCRC("FSWINTRO.stream")) return 1;
        owner->completed = 0;
        if (!video.ProcessMessage({1, kMsgA}) || owner->IsMoviePlaying() || owner->completed != 1)
            throw std::runtime_error("Solo movie skip failed");
        owner->completed = 0;
    }

    fsw::game::LevelTriggerBox saveArea{};
    saveArea.nameCrc = CalcStrCRC("SaveArea");
    fsw::script::CScriptManager::Get()->AddTriggerBox(saveArea);
    auto* cursor = fsw::game::CMovementCursor::Get();
    for (bool timeout : {false, true}) for (bool finale : {false, true}) {
        const auto mission = CalcStrCRC(finale ? "Chapter6_2" : "Chapter1_1");
        CSettings::Get()->levelCRC = mission;
        coop::Start({std::make_unique<Socket>("localhost", 1, SOCK_DGRAM), true, mission, 0},
                    coop::Handshake(true), u"Bravo");
        if (!timeout && !finale) {
            fsw::script::RegisterSavePoint(owner, saveArea.nameCrc, Checkpoint::Kilo);
            if (!cursor->SavePointBox()) throw std::runtime_error("Missing initial save point");
        }
        owner->StartMovie(finale ? "FSWOUTRO.stream" : "FSWINTRO.stream");
        const bool locked = !ChapterCRCUnlocked(mission);
        OnlinePartnerLeft(timeout);
        if (!finale) {
            if (cursor->SavePointBox()) throw std::runtime_error("Stale save point after partner left");
            fsw::script::RegisterSavePoint(owner, saveArea.nameCrc, Checkpoint::Oscar);
            if (cursor->SavePointBox()) throw std::runtime_error("Save point re-enabled after partner left");
        }
        if (coop::Active() || !coop::ContinuingSolo() || CurrentChapterUnlocked() ||
            !MenuManager()->IsBlocking() || !current() || current()->Crc() != CalcStrCRC("MessageBoxMenu")) return 1;
        auto* body = dynamic_cast<CUIStaticControl*>(current()->FindControl(CalcStrCRC("TheText")));
        if (!body || body->textCRC != CalcStrCRC(finale ? "menu.error.live.partnerleftatend" :
                                                  timeout ? "menu.error.live.failedrestorenetsession" :
                                                            "menu.XBoxLive.PlayerLeftGame.PlayerLeft")) return 1;
        UIMB_Button1Pressed();
        if (timeout && locked && !finale) {
            if (!MenuManager()->IsBlocking()) throw std::runtime_error("Missing save warning");
            UIMB_Button1Pressed();
        }
        if (MenuManager()->IsBlocking() || owner->MovieStream() ||
            owner->completed != (timeout ? 2 : 0) + (finale ? 2 : 1)) return 1;
        coop::Finish();
    }
    {
        const auto mission = CalcStrCRC("Chapter1_1");
        CSettings::Get()->levelCRC = mission;
        coop::Start({std::make_unique<Socket>("localhost", 1, SOCK_DGRAM), true, mission, 0},
                    coop::Handshake(true), u"Bravo");
        auto button = [] {
            return dynamic_cast<CUIButton*>(current()->FindControl(CalcStrCRC("TheButton1")));
        };
        UpdatePartnerWait(true, 999);
        if (!button() || button()->textCRC != 0xd113435c) return 1;
        UIMB_Button1Pressed();
        UpdatePartnerWait(true, 1000);
        if (!button() || button()->textCRC != 0xb7cdacbd) return 1;
        UpdatePartnerWait(false, 0);
        if (!coop::Active() || MenuManager()->IsBlocking()) return 1;
        UpdatePartnerWait(true, 2000);
        for (auto ms : {11000u, 12999u}) {
            UpdatePartnerWait(true, ms);
            if (!coop::Active() || !button() || button()->textCRC != 0x13ddcd7d) return 1;
        }
        UpdatePartnerWait(true, 13000);
        if (!coop::ContinuingSolo() || !button() || button()->caption != u"Continue solo") return 1;
        UIMB_Button1Pressed();
        if (MenuManager()->IsBlocking()) return 1;
        coop::Finish();
    }
    for (bool host : {true, false}) {
        const auto mission = CalcStrCRC("Chapter1_1");
        CSettings::Get()->levelCRC = mission;
        const auto partner = host ? u"Bravo" : u"Alpha";
        coop::Start({std::make_unique<Socket>("localhost", 1, SOCK_DGRAM), host, mission, 0},
                    coop::Handshake(host), partner);
        SetupPauseMenu(true);
        if (!CallMenuHelper(CalcStrCRC("UPDATE_PAUSEMENU")) || MenuManager()->IsBlocking()) return 1;
        auto control = [](const char* name) { return current()->FindControl(CalcStrCRC(name)); };
        auto* mateText = dynamic_cast<CUIStaticControl*>(control("TeammateText2"));
        auto* button = dynamic_cast<CUIButton*>(control("ReplayButton"));
        if (!mateText || mateText->wtext != partner || !button || button->enabled ||
            (button->textCRC != CalcStrCRC("menu.InGame.PauseMenu.CreateReplay") && button->caption != u"Create Replay") ||
            control("OptionsButton")->enabled || control("RedeployButton")->enabled != host ||
            current()->Focus() != control("ResumeButton")) return 1;
        current()->ProcessMessage({1, kMsgDown});
        if (current()->Focus() != control(host ? "RedeployButton" : "RetreatButton")) return 1;
        OnlinePartnerLeft();
        UIMB_Button1Pressed();
        SetupPauseMenu(true);
        if (control("ReplayButton")->enabled || !MenuManager()->IsBlocking()) return 1;
        CallMenuHelper(CalcStrCRC("UPDATE_PAUSEMENU"));
        if (control("ReplayButton")->enabled) return 1;
        ExitPauseMenu();
        if (host) ReloadFailedMission();
        else LoadNextCampaignMission(CalcStrCRC("Chapter1_2"));
        char path[64]{};
        int reason = 0;
        if (!TakeRebootRequest(path, sizeof path, &reason) || std::string_view(path) != "shell.pak" ||
            reason != 1 || CSettings::Get()->saveType != 0) return 1;
        coop::Finish();
        CSettings::Get()->levelCRC = mission;
        SetupPauseMenu(true);
        CallMenuHelper(CalcStrCRC("UPDATE_PAUSEMENU"));
        if (!control("ReplayButton")->enabled) return 1;
        ExitPauseMenu();
    }
    ZeroFile::DelMemFiles(pause.c_str());
    std::cout << "Online pause, continuation, failure and victory exits passed\n";
    ZeroFile::DelMemFiles(box);
    std::cout << "Partner departure during intro and finale released the movie script once each\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
