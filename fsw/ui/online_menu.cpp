#include "dev_switch.h"
#include "ui/multiplayer.h"
#include "ui/our_art.h"
#include "ui/discord_menu.h"
#include "ui/ui_menu.h"
#include "ui/ui_kbm.h"
#include "ui/online_menu.h"
#include "main/level.h"
#include "main/location.h"
#include "main/content.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "bolt/mmifile.h"
#include "network/adhoc.h"
#include "network/compat.h"
#include "network/lan.h"

#include <cstdlib>
#include "network/net_platform.h"
#include "network/socket.h"
#include "network/way.h"
#include "mmi/system.h"
#include "render/stereo.h"
#include "main/menu_text.h"

#include "network/online_session.h"
#include "network/sign_in.h"
#include "ui/friends_menu.h"
#include "ui/news_ticker.h"
#include "network/news.h"
#include "network/account.h"
#include "network/session.h"
#include "network/turns.h"
#include "main/settings.h"
#include "ui/shell.h"
#include "ui/profile.h"
#include "utility/zero_file.h"

namespace ui {
using fsw::coop::OnlineSession;
using fsw::warriorspy::connectionLimits;
using fsw::warriorspy::marked;
using fsw::warriorspy::placeOf;
using fsw::warriorspy::Quality;
using fsw::warriorspy::qualityOf;
namespace {
using SignIn = fsw::warriorspy::SignIn;
using Action = std::function<void()>;

struct Choice final : CUIFunctionalButton {
    explicit Choice(const CUIFunctionalButton& entry, bool retainNavigation = false) : CUIFunctionalButton(entry) {
        function = 0;
        focused = pressed = false;
        if (!retainNavigation) upControl = downControl = leftControl = rightControl = 0;
    }
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Choice>(*this); }
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg == kMsgA) {
            if (enabled && action) {
                PlaySound(activatedSound);
                action();
            }
            return true;
        }
        return CUIFunctionalButton::ProcessMessage(m);
    }
    Action action;
};

void Back() { MenuManager()->GoBackAMenu(true); }

// Port (owner 2026-12-17): "Join our Discord!" (ui/discord_menu.h) a row below the page's last button, in its art,
// one row step further down; the rows' wrap-around goes through it. The account and lobby controls share one page,
// so each copy has its own name.
Choice* AddDiscordButton(CUIMenu& menu, Choice& last, const char* name) {
    const auto* above = menu.FindControl(last.upControl);
    const float step = above && above != &last ? last.yPos - above->yPos : last.height / kScreenH * 1.5f;
    auto button = std::make_unique<Choice>(last, true);
    auto* entry = button.get();
    entry->crc = CalcStrCRC(name);
    entry->caption = u"Join our Discord!";
    entry->textCRC = 0;
    entry->action = [entry] { discord::Open(*entry); };
    entry->SetProperty(CalcStrCRC("YPos"), last.yPos + step);
    entry->upControl = last.crc;
    entry->downControl = last.downControl;
    if (auto* first = menu.FindControl(last.downControl); first && first->upControl == last.crc)
        first->upControl = entry->crc;
    last.downControl = entry->crc;
    menu.controls.emplace_back(entry->crc, std::move(button));
    return entry;
}

struct Page {
    std::shared_ptr<CUIMenu> menu;
    CUIFunctionalButton style;
    std::vector<Choice*> buttons;

    Page(const char* name, const CUIFunctionalButton& source) :
        menu(std::make_shared<CUIMenu>(CalcStrCRC(name))), style(source) {
        menu->backMenu = MenuManager()->GetCurrentMenuCRC();
    }
    void add(std::unique_ptr<CUIControl> c, float x, float y) {
        c->menu = menu.get();
        c->crc = CalcStrCRC(("Row" + std::to_string(menu->controls.size())).c_str());
        c->xPos = x - c->width / (2 * kScreenW);
        c->yPos = y - c->height / (2 * kScreenH);
        c->SetPos(c->xPos, c->yPos);
        menu->controls.emplace_back(c->crc, std::move(c));
    }
    CUIStaticControl* line(const std::u16string& value, float y) {
        auto c = std::make_unique<CUIStaticControl>(0);
        c->wtext = value;
        c->font = style.font;
        c->justify = kJustifyCenter;
        c->textColor = 0xffffffff;
        c->width = kScreenW;
        c->height = style.height / 2;
        auto* result = c.get();
        add(std::move(c), 0.5f, y);
        return result;
    }
    Choice* button(const std::u16string& label, Action action, float y, float x = 0.5f, float w = 0.55f) {
        auto c = std::make_unique<Choice>(style);
        c->hidden = false;
        c->caption = label;
        c->action = std::move(action);
        c->width = w * kScreenW;
        c->enabled = bool(c->action);
        buttons.push_back(c.get());
        add(std::move(c), x, y);
        return buttons.back();
    }
    void launch(unsigned columns = 1) {
        const auto n = buttons.size();
        for (size_t i = 0; i < n; ++i) {
            auto* b = buttons[i];
            b->upControl = buttons[(i + n - columns) % n]->crc;
            b->downControl = buttons[(i + columns) % n]->crc;
            if (columns > 1) {
                b->leftControl = buttons[(i + n - 1) % n]->crc;
                b->rightControl = buttons[(i + 1) % n]->crc;
            }
            if (!menu->Focus() && b->enabled) {
                menu->defaultControl = b->crc;
                menu->SetFocusControl(b);
            }
        }
        MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
    }
};

std::u16string Wide(std::string_view s) { return {s.begin(), s.end()}; }

// What the connection says, cut to the page's width; translated as a whole when the tables have it.
std::u16string StatusLine(std::string_view s) {
    const char16_t* translated = fsw::menutext::Translate(s);
    return translated ? std::u16string(translated) : Wide(s.substr(0, 40));
}

// A chat line: its text comes from other players' keyboards.
std::u16string ChatLine(std::string_view s) { return LocationFromUtf8(s).substr(0, 40); }

void Edit(const CUIFunctionalButton& style, const std::u16string& title, size_t limit, bool mask,
          std::function<void(std::string)> accept) {
    Page page("WarriorSpyEditor", style);
    page.line(title, 0.12f);
    auto* preview = page.line(u"", 0.19f);
    page.menu->typeLine = preview->crc;
    auto text = std::make_shared<std::u16string>();
    constexpr std::string_view keys = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    const auto refresh = [preview, text, mask] {
        preview->wtext = mask ? std::u16string(text->size(), u'*') : *text;
    };
    for (size_t i = 0; i < 40; ++i) {
        const char key = i < keys.size() ? keys[i] : ' ';
        const auto label = i < keys.size() ? std::u16string(1, key) :
                           i == 36 ? u"." : i == 37 ? u"Space" : i == 38 ? u"Del" : u"OK";
        page.button(label, [=] {
            if (i == 39) {
                Back();
                accept(LocationToUtf8(text->c_str()));
                return;
            }
            if (i == 38) {
                if (!text->empty()) text->pop_back();
            } else if (text->size() < limit) {
                text->push_back(i == 36 ? '.' : key);
            }
            refresh();
        }, 0.275f + float(i / 8) * 0.105f, 0.15f + 0.1f * float(i % 8), 0.1f);
    }
    // QoL (touch): the legend's Select is OK here (the finger already pressed the key; Select would press it again)
    page.menu->touchAccept = [text, accept] {
        Back();
        accept(LocationToUtf8(text->c_str()));
    };
    // A keyboard types every character the page's font can draw; the key with it lights up.
    page.menu->typeKey = [=, menu = page.menu.get(), buttons = page.buttons, font = style.font](char32_t c) {
        size_t key = buttons.size();
        if (!c || c == U'\b') {
            if (!c) text->clear();
            else if (!text->empty()) text->pop_back();
            key = 38;
        } else {
            const auto face = FontSysGetFont(font);
            if (c > 0xffff || text->size() >= limit || (c != U' ' && face.font && !face.font->hasGlyph(c))) return;
            text->push_back(char16_t(c));
            const char upper = c >= U'a' && c <= U'z' ? char(c - U'a' + U'A') : c < 0x80 ? char(c) : '\0';
            if (const auto at = keys.find(upper); at != keys.npos) key = at;
            else if (c == U'.') key = 36;
            else if (c == U' ') key = 37;
        }
        refresh();
        if (key < buttons.size()) menu->SetFocusControl(buttons[key]);
        CUIButton::PlaySound(buttons[0]->activatedSound);
    };
    page.launch(8);
}

void PlaceOnline(CUIMenu& menu, const char* id, std::unique_ptr<CUIControl> control,
                 float x, float y, float w, float h) {
    control->menu = &menu;
    control->crc = CalcStrCRC(id);
    control->xPos = x;
    control->yPos = y;
    control->SetPos(x, y);
    control->width = ConvertWidth(w);
    control->height = ConvertHeight(h);
    control->justify = kJustifyCenter;
    menu.controls.emplace_back(control->crc, std::move(control));
}

struct LaunchAction { const char* id; const char* action; const char16_t* label; };

template<size_t N>
void LaunchButtons(CUIMenu& menu, const LaunchAction (&buttons)[N], float y, float step,
                   float width, uint32_t color) {
    menu.defaultControl = CalcStrCRC(buttons[0].id);
    for (size_t i = 0; i < N; ++i) {
        auto b = std::make_unique<CUIFunctionalButton>(CalcStrCRC("CUIFunctionalButton"));
        b->function = CalcStrCRC(buttons[i].action);
        b->caption = buttons[i].label;
        b->upControl = CalcStrCRC(buttons[(i + N - 1) % N].id);
        b->downControl = CalcStrCRC(buttons[(i + 1) % N].id);
        b->font = CalcStrCRC("OCRAEXT12");
        b->centerVert = 1;
        b->textColor = color;
        b->textHighlightColor = 0xffffffff;
        b->image.Load("SHELL_Launch_Button.tga");
        b->highlightImage.Load("SHELL_Launch_Button_Selected.tga");
        PlaceOnline(menu, buttons[i].id, std::move(b), (1 - width) / 2, y + i * step, width, .07f);
    }
}

// SetupPauseMenu(true) 0x1c9740. The loose shells lack the PAL lobby
// script. Keep the two status columns above the pause button stack.
void PauseStatus(CUIMenu& menu, bool staging) {
    menu.legend[0].x = .1f;
    menu.legend[1].x = .7f;
    menu.legend[2] = {.4f, .77f};
    auto line = [&](const char* id, const char* key, float x, float y, float width) {
        auto c = std::make_unique<CUIStaticControl>(CalcStrCRC("CUIStaticControl"));
        c->font = CalcStrCRC("OCRAEXT12");
        c->textColor = 0xffffffff;
        if (key) c->textCRC = CalcStrCRC(key);
        auto* result = c.get();
        PlaceOnline(menu, id, std::move(c), x, y, width, .1f);
        return result;
    };
    auto* header = line("Header", nullptr, .3f, .2f, .4f);
    header->font = CalcStrCRC("OCRAEXT14");
    // LiveLobby is missing on PC and names a different service on Xbox.
    if (staging) header->wtext = u"WarriorSpy LIVE LOBBY";
    else header->textCRC = CalcStrCRC("menu.InGame.PauseMenu.PauseMenu");
    line("TeammateText", "menu.InGame.PauseMenu.Teammate", .14f, .255f, .22f);
    line("TeammateText2", nullptr, .14f, .295f, .22f);
    // The PAL PauseMenu.csv's headset icons beside the teammate's name (shown by UpdatePauseMenu).
    if (!staging)
        for (const char* id : {"TeammateIcon2On", "TeammateIcon2Off"}) {
            auto icon = std::make_unique<CUIImageControl>(CalcStrCRC("CUIImageControl"));
            icon->SetProperty(CalcStrCRC("Image"), int(CalcStrCRC(id[14] == 'n' ? "voiceon.tga" : "voiceoff.tga")));
            icon->SetProperty(CalcStrCRC("Hidden"), 1);
            PlaceOnline(menu, id, std::move(icon), .085f, .3f, .03f, .03f);
        }
    line("LevelText", "menu.InGame.PauseMenu.Level", .7f, .255f, .22f);
    line("LevelText2", nullptr, .7f, .295f, .22f);
}

void StagingLayout(CUIMenu& menu) {
    PauseStatus(menu, true);
    static constexpr LaunchAction buttons[] = {
        {"ResumeButton", "DEPLOYPAUSE", u""},
        {"OptionsButton", "LOAD_OPTIONSMENU", u""},
        {"RedeployButton", "SETUP_REDEPLOY_MENU", u""},
        {"ReplayButton", "PLACEHOLDER", u""},
    };
    LaunchButtons(menu, buttons, .35f, .08f, .4f, 0xffaaaaaa);
    menu.FindControl(CalcStrCRC("OptionsButton"))->SetProperty(
        CalcStrCRC("Text"), int(CalcStrCRC("menu.InGame.PauseMenu.Options")));
}

// LoadCoopDeployMenu (0x1c5860). PC's CoopDeployMenu has server
// name and password fields instead of the public/private selector.
void HostLayout(CUIMenu& menu) {
    auto place = [&](const char* id, std::unique_ptr<CUIControl> c, float y,
                     const char* up, const char* down) {
        c->font = CalcStrCRC("OCRAEXT12");
        c->upControl = CalcStrCRC(up);
        c->downControl = CalcStrCRC(down);
        c->SetProperty(CalcStrCRC("TextColor"), int(0xffaaaaaa));
        c->SetProperty(CalcStrCRC("TextHighLightColor"), -1);
        c->SetProperty(CalcStrCRC("CenterVert"), 1);
        PlaceOnline(menu, id, std::move(c), .3f, y, .4f, .07f);
    };
    auto launch = [&](const char* id, const char* label, const char* action, float y,
                      const char* up, const char* down) {
        auto b = std::make_unique<CUIFunctionalButton>(CalcStrCRC("CUIFunctionalButton"));
        b->textCRC = CalcStrCRC(label);
        b->function = CalcStrCRC(action);
        b->image.Load("SHELL_Launch_Button.tga");
        b->highlightImage.Load("SHELL_Launch_Button_Selected.tga");
        place(id, std::move(b), y, up, down);
    };
    launch("DeployButton", "menu.Shell.General.DeployMenu.Deploy", "DEPLOY",
           .35f, "SessionControl", "ChapterButton");
    launch("ViewReplayButton", "menu.Shell.General.DeployMenu.LoadReplay", "VIEW_COOP_REPLAY",
           .59f, "TimeLine", "SessionControl");
    auto image = std::make_unique<CUIImageControl>(CalcStrCRC("CUIImageControl"));
    PlaceOnline(menu, "SnapshotImage", std::move(image), .38f, .12f, .24f, .22f);
    auto label = std::make_unique<CUIStaticControl>(CalcStrCRC("CUIStaticControl"));
    label->font = CalcStrCRC("OCRAEXT14");
    label->textColor = 0xffffffff;
    PlaceOnline(menu, "TimeLineText", std::move(label), .3f, .29f, .4f, .1f);
    auto slider = std::make_unique<CUISliderControl>(CalcStrCRC("CUISliderControl"));
    slider->maxValue = 1;
    slider->SetProperty(CalcStrCRC("LegendButtons"), int(CalcStrCRC("B")));
    place("TimeLine", std::move(slider), .51f, "ChapterButton", "ViewReplayButton");
    auto chapter = std::make_unique<CUIMultipleFunctionalButton>(CalcStrCRC("CUIMultipleFunctionalButton"));
    chapter->image.Load("SHELL_Selector_Button.tga");
    chapter->highlightImage.Load("SHELL_Selector_Button_Selected.tga");
    chapter->SetProperty(CalcStrCRC("LegendButtons"), int(CalcStrCRC("B")));
    place("ChapterButton", std::move(chapter), .43f, "DeployButton", "TimeLine");
    auto access = std::make_unique<CUISelectorControl>(CalcStrCRC("CUISelectorControl"));
    access->SetProperty(CalcStrCRC("LegendButtons"), int(CalcStrCRC("B")));
    access->SetProperty(CalcStrCRC("AppendItem"), int(CalcStrCRC("menu.shell.general.deploymenu.public")));
    access->SetProperty(CalcStrCRC("AppendItem"), int(CalcStrCRC("menu.shell.general.deploymenu.private")));
    access->SetProperty(CalcStrCRC("DataXPos"), .3f);
    access->SetProperty(CalcStrCRC("DataYPos"), .66f);
    access->SetProperty(CalcStrCRC("DataWidth"), .4f);
    access->SetProperty(CalcStrCRC("DataHeight"), .07f);
    access->selImage.Load("SHELL_Selector_Button.tga");
    access->selHighlight.Load("SHELL_Selector_Button_Selected.tga");
    access->hasImage = true;
    access->Initialise();
    place("SessionControl", std::move(access), .66f, "ViewReplayButton", "DeployButton");
}

// The PAL lobby offers OptiMatch. QUICK_MATCH (0xcc6af331) has no
// selector in its CSV and CLiveManager::QuickMatch 0x222260 returns false.
void LobbyLayout(CUIMenu& menu) {
    auto title = std::make_unique<CUIStaticControl>(CalcStrCRC("CUIStaticControl"));
    title->font = CalcStrCRC("OCRAEXT14");
    title->textColor = 0xffffffff;
    title->wtext = u"ONLINE";
    PlaceOnline(menu, "LobbyHeader", std::move(title), .3f, .22f, .4f, .1f);
    static constexpr LaunchAction buttons[] = {
        {"PlayButton", "LOAD_COOP", u"Create Game"},
        {"OptiMatchSelector", "OPTI_MATCH_SELECTOR_PRESSED", u"Join Game"},
        {"SignOutButton", "CONFIRM_SIGN_OUT", u"Logout"},
    };
    LaunchButtons(menu, buttons, .3f, .075f, .4f, 0xffaaaaaa);
}

// LogonLiveMenu on loose installs is absent or belongs to the console
// account service. Use the PAL control geometry and the shared shell art.
void AccountLayout(CUIMenu& menu) {
    menu.legend[1].x = .57f;
    auto title = std::make_unique<CUIStaticControl>(CalcStrCRC("CUIStaticControl"));
    title->font = CalcStrCRC("OCRAEXT14");
    title->textColor = 0xffffffff;
    title->wtext = u"WarriorSpy ACCOUNT";
    PlaceOnline(menu, "Header", std::move(title), .07f, .2f, .86f, .1f);
    static constexpr LaunchAction buttons[] = {
        {"CreateAcctButton", "CONFIRM_ACCOUNT_CREATION", u"Create WarriorSpy Account"},
        {"SelectGameAcctButton", "SELECT_ACCOUNT", u"Login To WarriorSpy Account"},
        {"TermNetworkButton", "TERM_NETWORK", u"Disconnect From Network"},
    };
    LaunchButtons(menu, buttons, .38f, .08f, .76f, 0xffa5a5a5);
    PlaceOnline(menu, "ServiceLogo", ServiceLogo(), .1f, .82f, menu.legend[0].x - .1f, .09f);
}

// PC lacks the keyboard and selection textures (SHELL_EDIT_GRID, SHELL_EDIT_GRID_SELECT), so every install shows the
// port's own panel (ui/our_art.h), labelled with the installed font at the actual input cells.
struct AccountGridArt final : CUIImageControl {
    explicit AccountGridArt(const CUITextEditControl& input)
        : CUIImageControl(CalcStrCRC("CUIImageControl")), grid(input) {
        icon.Load("OnlineEditGrid");
    }
    const CUITextEditControl& grid;
    std::unique_ptr<CUIControl> Clone() const override { return {}; }
    void Render() override {
        if (HiddenOrBlinkOff()) return;
        CUIImageControl::Render();
        const auto face = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
        if (!face.font) return;
        const float xs = ConvertPixelWidth(1), ys = ConvertPixelHeight(1);
        for (int r = 0; grid.KeyAt(0, r); ++r)
            for (int c = 0; const char ch = grid.KeyAt(c, r); ++c) {
                const char single[] = {ch, 0};
                const char* label = ch == '!' ? "<-" : ch == ',' ? "X" : uint8_t(ch) == 0xbd ? "OK" :
                                    ch == CUITextEditControl::kCaseKey ? (grid.Small() ? "ABC" : "abc") : single;
                float w, h;
                auto pt = grid.CellPoint(c, r, &w, &h);
                if (label != single) {
                    pt.x += w * .25f;
                    pt.y += h * .125f;
                }
                const float y = pt.y - ys * face.font->headerByte(5) / 2;
                DrawText(face, xs, ys, 0, pt.x - xs * TextWidth(*face.font, label) / 2, y, label,
                         std::char_traits<char>::length(label), 0xffffffff);
                if (ch != CUITextEditControl::kCaseKey || kbm::TouchMenus()) continue;
                // the button that does the same: L1 of the controller in use, its key, or its name in VR
                pt = grid.CellPoint(c + 1, r, &w, &h);
                if (fsw::stereo::enabled) {
                    const char16_t* name = kbm::VrLegend(4);
                    DrawText(face, xs, ys, 0, pt.x, y, name, std::char_traits<char16_t>::length(name), 0xffffffff);
                } else {
                    const float size = h * 1.2f;
                    kbm::DrawShoulderKey(false, {pt.x, pt.y + h * .125f - size / 2}, size / ys * xs, size, 0xffffffff);
                }
            }
    }
};

}  // namespace

// UpdateOptiMatch 0x1dcd30 marks unknown and poor connections.
// ConfirmJoinGame 0x1ddb58 only prompts for public rooms. For a private
// room GSCheckJoinPrivatePWD 0x1c3e40 calls JoinGame directly.
void ConfirmJoinGame(Quality quality, bool passwordRequired, std::function<void()> join) {
    const bool slow = quality.kind == Quality::Kind::Unknown || quality.place == int(connectionLimits.size());
    if (passwordRequired || !slow) return join();
    const auto key = CalcStrCRC("menu.xlive.game.warningbadconnection");
    UIMessageBox(0, key, 0x80, std::move(join));
    if (!LocationStringExists(key))
        if (auto* text = MenuManager()->FindControl(CalcStrCRC("TheText")))
            text->SetPropertyW(CalcStrCRC("Text"), u"The connection may be slow. Join anyway?");
}

std::unique_ptr<CUIControl> EditGridArt(const CUITextEditControl& input) {
    return std::make_unique<AccountGridArt>(input);
}

namespace {
void EditorLayout(CUIMenu& menu, const char16_t* title) {
    menu.legendOn = 7;
    auto heading = std::make_unique<CUIStaticControl>(CalcStrCRC("CUIStaticControl"));
    heading->font = CalcStrCRC("OCRAEXT14");
    heading->textColor = 0xffffffff;
    heading->wtext = title;
    PlaceOnline(menu, "Header", std::move(heading), .07f, .15f, .86f, .1f);
    auto box = std::make_unique<CUIImageControl>(CalcStrCRC("CUIImageControl"));
    box->overrideHDTV = true;
    box->icon.Load("SHELL_EDIT_BOX.tga");
    PlaceOnline(menu, "EDITBOXBACKGROUND", std::move(box), .24f, .71f, .52f, .07f);
    auto grid = std::make_unique<CUITextEditControl>(CalcStrCRC("CUITextEditControl"));
    grid->font = CalcStrCRC("OCRAEXT14");
    grid->textHighlight = 0xffffffff;
    grid->boxX = .265f;
    grid->boxY = .693f;
    grid->SetProperty(CalcStrCRC("TextWidth"), .07f);
    grid->SetProperty(CalcStrCRC("TextHeight"), .5f);
    auto* input = grid.get();
    PlaceOnline(menu, "EDITGRIDBACKGROUND", std::make_unique<AccountGridArt>(*input), .25f, .2f, .5f, .5f);
    PlaceOnline(menu, "GSUserText", std::move(grid), .25f, .2f, .5f, .5f);
    input->justify = kJustifyLeft;
    PlaceOnline(menu, "ServiceLogo", ServiceLogo(), .1f, .82f, menu.legend[0].x - .1f, .09f);
    menu.defaultControl = input->crc;
    menu.SetFocusControl(input);
}

// Editor capacities (characters + terminator, MAX_TEXT_SIZE). The original: GSCreateLogin / GSDoLogin /
// GSEnterPassword (0x1c3180) 0x11, GSCreatePassword / GSVerifyPassword 9 (8 characters for a new account), the
// private room editors (GSCreateDeployPrivatePWD 0x1c25d8, GSVerifyDeployPrivatePWD 0x1c2398) 9. WarriorSpy
// accounts take the server's 16 everywhere (the website and the server's commands set 8 to 16 letters and digits, the
// grid's characters), so a password made there can be typed here; the same field holds a 16-character name. Room
// passwords keep the original's 8.
// Account names and passwords have capitals and small letters (Letters::Typed: the grid's case key); room passwords
// and the browser's filter keep the original grid's capitals.
// New accounts (New Account only) need at least 8, like the website (owner 2026-12-15); Select Account and the
// cross-save prompt send whatever the server accepts, so older shorter accounts still sign in.
constexpr int kNameCapacity = 17, kAccountPasswordCapacity = 17, kRoomPasswordCapacity = 9;
constexpr size_t kAccountPasswordMinimum = 8;

// GSCreateLogin (0x1c33c0), GSCreatePassword (0x1c2138) and
// GSVerifyPassword (0x1c2890) share the GSUserText control.
enum class Letters { Capitals, Typed };
void AccountEdit(const char* name, int capacity, bool mask, Letters letters,
                 std::function<void(std::string)> accept, const char* header = nullptr) {
    const auto file = std::string(name) + ".csv";
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC(name));
    const bool imported = ZeroFile::FindMemFile(file.c_str());
    if (imported) {
        if (!menu->ReadCSVFile(file.c_str())) return;
    } else {
        const bool search = header && std::string_view(header) == "menu.XBoxLive.CreateMatch.Join.Filter";
        EditorLayout(*menu, search ? u"ENTER GAME SEARCH FILTER" : !mask ? u"ENTER USERNAME" :
                     menu->Crc() == CalcStrCRC("GSVerifyMenu") ? u"VERIFY PASSWORD" : u"ENTER PASSWORD");
    }
    auto* grid = dynamic_cast<CUITextEditControl*>(menu->FindControl(CalcStrCRC("GSUserText")));
    if (!grid) return;
    if (imported) {
        for (auto& [id, control] : menu->controls) {
            if (id != CalcStrCRC("EDITGRIDBACKGROUND")) continue;
            auto art = std::make_unique<AccountGridArt>(*grid);
            static_cast<CUIControl&>(*art) = *control;
            control = std::move(art);
            break;
        }
    }
    grid->selectedImage.Load("OnlineEditCursor");
    if (header && imported)
        if (auto* label = dynamic_cast<CUIStaticControl*>(menu->FindControl(CalcStrCRC("Header"))))
            label->textCRC = CalcStrID(header);
    menu->legendText[2] = CalcStrID("menu.Globals.Clear");
    menu->backMenu = MenuManager()->GetCurrentMenuCRC();
    menu->updateFunction = 0;
    auto buffer = std::make_shared<std::vector<char>>(capacity);
    grid->text = buffer->data();
    grid->capacity = capacity;
    grid->masked = mask;
    grid->capitals = letters == Letters::Capitals;
    grid->caseKey = letters == Letters::Typed;
    if (mask) {
        // QoL: "Show password" (Y; on touch its legend button), hidden at first
        menu->legendText[3] = CalcStrID("menu.port.online.ShowPassword");
        menu->legendOn |= 8;
        menu->legendOff &= uint8_t(~8);
        grid->reveal = false;
        grid->cbY = {true, [grid, page = menu.get()] {
            grid->reveal = !grid->reveal;
            page->legendText[3] = CalcStrID(grid->reveal ? "menu.port.online.HidePassword" : "menu.port.online.ShowPassword");
        }};
    }
    grid->cbA = {true, [buffer, accept = std::move(accept)] {
        Back();
        accept(buffer->data());
    }};
    MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
}

// UpdateOptiMatch 0x1dcd30 assigns a localized rating and ZeroColor.
// (menu.xboxlive.CreateMatch.OptiMatchResultMenu.* Best, Good, Medium, Poor; Unknown)
struct Rating { uint32_t text, color; };
constexpr Rating kRatings[] = {{0x26b45908, 0xff00ff00}, {0x18749014, 0xff50a000}, {0xd015a05b, 0xffa05000},
                               {0xa575d51e, 0xffff0000}};
constexpr Rating kUnknownRating = {0xc809a72c, 0xff3232ff};
static_assert(std::size(kRatings) == connectionLimits.size() + 1);

// The word of a list or a room, with the mark that says how sure it is (network/way.h).
std::u16string RatingText(Quality quality) {
    return marked(quality.kind, LocationGetString(kRatings[quality.place].text), LocationGetString(kUnknownRating.text));
}

// The LAN lobby's Connection line: the transport, then the join list's rating of the measured round trip.
std::u16string LanConnectionLine(int pingMs) {
    std::u16string line = fsw::menutext::Tr(u"Connection: LAN");
    if (pingMs <= 0) return line;
    if (const int place = placeOf(pingMs); LocationStringExists(kRatings[place].text))
        line += u"  " + RatingText({Quality::Kind::Sure, place});
    line += u" (" + Wide(std::to_string(pingMs)) + u" ms)";
    return line.substr(0, 40);
}

std::u16string RoomChapter(const std::string& map) {
    const auto* data = CUIMissionDataManager::Get();
    const auto index = data->GetMissionIndex(AdvertisedMission(map));
    std::u16string result;
    if (index < data->Count()) {
        const auto& level = data->At(index);
        result = level.name;
        if (result.empty())
            for (auto c : level.shortName) if (c) result.push_back(c);
    }
    if (result.empty()) result = u"Unknown";
    return result;
}

// Loose releases either omit OptiMatchResultsMenu or use a different
// service. Reuse the same list renderer, callbacks and focus handling.
CUIListBoxControl* BrowserLayout(CUIMenu& menu) {
    menu.legend[0].x = menu.legend[2].x = .1f;
    menu.legendText[0] = CalcStrID("menu.Globals.Join");
    menu.legendText[1] = CalcStrID("menu.Globals.Back");
    menu.legendText[3] = CalcStrID("menu.Globals.Refresh");
    auto list = std::make_unique<CUIListBoxControl>(CalcStrCRC("CUIIconListBoxControl"));
    list->font = CalcStrCRC("OCRAEXT12");
    list->textHighlight = 0xffffffff;
    list->highlight.Load("SHELL_LISTBOX_GLOW.tga");
    list->cursor.Load("SHELL_LISTBOX_ITEM.tga");
    list->highlightCursor.Load("SHELL_LISTBOX_ITEM_SELECTED.tga");
    list->upArrow.Load("SHELL_LIST_UPARROW.tga");
    list->downArrow.Load("SHELL_LIST_DOWNARROW.tga");
    auto* focus = list.get();
    PlaceOnline(menu, "GamesListButton", std::move(list), .1f, .27f, .8f, .35f);
    auto title = std::make_unique<CUIStaticControl>(CalcStrCRC("CUIStaticControl"));
    title->font = CalcStrCRC("OCRAEXT14");
    title->textColor = 0xffffffff;
    title->textCRC = CalcStrCRC("menu.Shell.Online.JoinGame");
    PlaceOnline(menu, "Header", std::move(title), .3f, .2f, .364f, .1f);
    menu.defaultControl = CalcStrCRC("GamesListButton");
    menu.SetFocusControl(focus);
    return focus;
}

// CUIGameManager::UpdateOptiMatch (0x1dcd30) rebuilds GamesListButton
// after a query, preserving selection by host name.
struct BrowserResults final : CUIStaticControl {
    explicit BrowserResults(CUIListBoxControl& box, OnlineSession& worker)
        : CUIStaticControl(CalcStrCRC("BrowserResults")), list(box), session(worker) {
        font = list.font;
        justify = kJustifyCenter;
        textColor = list.textColor;
        width = list.width;
        SetPos(list.xPos, (list.yPos + list.height / kScreenH + list.menu->legend[2].y) / 2);
    }
    std::unique_ptr<CUIControl> Clone() const override { return {}; }
    CUIListBoxControl& list;
    OnlineSession& session;
    std::string filter;
    struct Result {
        OnlineSession::Game room;
        std::u16string_view restriction;
    };
    std::vector<Result> games;
    bool pending = false;

    static CUIListBoxControl::Match columns(const OnlineSession::Game& room) {
        const Quality quality = qualityOf(room);
        const uint32_t color = quality.kind == Quality::Kind::Unknown ? kUnknownRating.color : kRatings[quality.place].color;
        const auto comma = room.map.find(',');
        const bool headset = comma != std::string::npos && room.map.compare(comma + 1, 2, "1,") == 0;
        return {RoomChapter(room.map), RatingText(quality), color, room.passwordRequired, headset};
    }

    void search(std::string value) {
        filter = std::move(value);
        pending = true;
        session.request([](OnlineSession::Peer& peer, OnlineSession::State& state) {
            state.games.clear();
            state.games = peer.list();
        });
    }
    Result* selection() {
        return !pending && size_t(list.selected) < games.size() && games[list.selected].restriction.empty()
                   ? &games[list.selected] : nullptr;
    }
    void Update(uint32_t) override {
        const auto s = session.read();
        if (s.staging || !s.connected) {
            Back();
            return;
        }
        // dev (screenshots of the list's voice / private columns without a server): three sample rooms at once
        static const bool sample = fsw::DevSwitch("FSW_DEV_BROWSER_SAMPLE") != nullptr;
        if (pending && (!s.busy || sample)) {
            auto rooms = s.games;
            for (int i = 0; sample && i < 3; ++i) {
                OnlineSession::Game g;
                g.name = "Sample " + std::to_string(i + 1);
                g.map = std::string("0,") + (i == 1 ? "0" : "1") + ",1,0,Sample";
                g.players = 1, g.capacity = 2, g.passwordRequired = i > 0, g.pingMs = 40 + 60 * i;
                rooms.push_back(std::move(g));
            }
            const auto previous = size_t(list.selected) < games.size() ? games[list.selected].room.name : std::string{};
            games.clear();
            list.items.clear();
            list.matches.clear();
            list.first = list.selected = 0;
            OnlineSession::FilterRooms(rooms, filter, session.adhoc());
            for (const auto& room : rooms) {
                if (room.name == previous) list.selected = int(games.size());
                games.push_back({room, JoinRestriction(room.map)});
                list.items.push_back(room.name);
                list.matches.push_back(columns(room));
            }
            list.count = int(games.size());
            pending = false;
        }
        // The ways are measured while the list is open, those of the games in sight.
        if (const FontRef f = FontSysGetFont(list.font); f.font && !pending) {
            float rowH, margin;
            int rows;
            list.RowLayout(*f.font, &rowH, &rows, &margin);
            for (int i = std::max(list.first, 0); i < std::min(list.first + rows, int(games.size())); ++i)
                list.matches[size_t(i)] = columns(games[size_t(i)].room);
        }
        if (auto* header = dynamic_cast<CUIStaticControl*>(menu->FindControl(CalcStrCRC("Header"))))
            header->wtext = StatusLine(s.status);
        wtext.clear();
        if (!pending && size_t(list.selected) < games.size())
            wtext = games[list.selected].restriction;
        menu->legendOn = selection() && !s.busy ? 15 : 14;
    }
};

std::shared_ptr<OnlineSession> AdhocSession() {
    return std::make_shared<OnlineSession>([] {
        return std::unique_ptr<fsw::coop::Lobby>(std::make_unique<fsw::adhoc::Lobby>(fsw::adhoc::SystemRadio()));
    }, true);
}

// LAN (the original's system link, network/lan.h): no server and no account,
// the profile's name, the same lobby, host, join and staging menus.
std::shared_ptr<OnlineSession> LanSession() {
    return std::make_shared<OnlineSession>([] {
        return std::unique_ptr<fsw::coop::Lobby>(std::make_unique<fsw::lan::Lobby>());
    }, false, true);
}

// Ad hoc and LAN errors are port text keys (fsw/data/text/port-*.txt), shown
// in the game's message box under its network error header.
bool AdhocError(const std::string& status) {
    return status.starts_with("menu.port.adhoc.") || status.starts_with("menu.port.lan.");
}
// WarriorSpy's own messages that are port text keys (the version check, an announced restart): a message box too.
bool OnlineKeyError(const std::string& status) {
    return status == fsw::coop::updateRequiredKey || status == "menu.port.online.Restarting";
}
// The version check's "a newer version is available" notice: once per version and run.
std::string newerShown;

std::u16string PortText(const char* key) {
    const auto crc = CalcStrCRC(key);
    return LocationStringExists(crc) ? std::u16string(LocationGetString(crc)) : std::u16string();
}
// %1: a name.
std::u16string PortText(const char* key, const std::u16string& name) {
    char16_t out[400] = {};
    const char16_t* args[] = {name.c_str()};
    const auto text = PortText(key);
    if (text.empty() || !LocationFormatStringArray(out, 400, text.c_str(), args, 1)) return text;
    return out;
}
// How it stands with an automatic sign-in, for the online page's status line (empty: nothing to say). It never
// opens a box: the player did not ask for anything.
std::u16string SignInLine(const SignIn::View& v) {
    using Phase = SignIn::Phase;
    const char* key = v.phase == Phase::SigningIn ? "menu.port.accounts.SigningIn"
                    : v.phase == Phase::Waiting ? "menu.port.accounts.NoServer"
                    : v.phase == Phase::NeedsPassword ? "menu.port.accounts.Password"
                    : v.phase == Phase::InUse ? "menu.port.accounts.InUse"
                    : v.phase == Phase::Elsewhere ? "menu.port.accounts.Elsewhere"
                    : v.phase == Phase::UpdateRequired ? "menu.port.accounts.Update"
                    : !fsw::warriorspy::accountStore().reachable() ? "menu.port.accounts.Unreachable" : nullptr;
    return key ? PortText(key, Wide(v.nick)) : std::u16string();
}

// The navigation state belongs to this menu instance. The account password
// is never stored in a profile, data register or status line.
std::shared_ptr<OnlineSession> returning;
std::string returningNick;

// Friends (ui/friends_menu.h): the signed-in WarriorSpy session behind the friends menus (none on LAN and ad hoc),
// and a friend's room to join once the lobby is open (from the friends list; after a mission, when the lobby is back).
// The session of a LAN or ad hoc game while there is one.
std::weak_ptr<OnlineSession> localSession;
int panels = 0;  // the online pages alive
struct FriendJoin {
    std::string host, token;
    std::chrono::steady_clock::time_point since;
};
std::optional<FriendJoin> friendJoin;

struct FriendsService final : friends::Backend {
    std::shared_ptr<OnlineSession> session() const {
        return localSession.expired() ? SignIn::get().current() : nullptr;
    }
    OnlineSession::FriendsView view() const {
        const auto s = session();
        return s ? s->friendsView() : OnlineSession::FriendsView{};
    }
    Availability availability() const override {
        const auto v = view();
        return !v.connected ? Availability::SignedOut : v.ready ? Availability::Ready : Availability::Guest;
    }
    std::vector<fsw::friends::Entry> list() const override {
        auto v = view();
        return v.connected && v.ready ? std::move(v.list) : std::vector<fsw::friends::Entry>{};
    }
    unsigned revision() const override {
        const auto s = session();
        return s ? s->friendsRevision() : 0;
    }
    void command(std::string line) override {
        if (auto s = session()) s->friendCommand(std::move(line));
    }
    std::vector<fsw::friends::Reply> takeReplies() override {
        const auto s = session();
        return s ? s->takeFriendReplies() : std::vector<fsw::friends::Reply>{};
    }
    std::vector<fsw::friends::Ticket> takeTickets() override {
        const auto s = session();
        return s ? s->takeFriendTickets() : std::vector<fsw::friends::Ticket>{};
    }
    void askName(std::function<void(std::string)> done) override {
        AccountEdit("GSUserMenu", kNameCapacity, false, Letters::Typed, std::move(done),
                    "menu.XBoxLive.RecentPlayers.RecentPlayersActionMenu.AddAsFriend");
    }
    bool inNetworkGame() const override { return fsw::coop::Active() || view().staging; }
    int playerCount() const override { return fsw::coop::Active() ? 2 : int(view().players); }
    void join(const std::string& host, const std::string& token) override {
        friendJoin = FriendJoin{host, token, std::chrono::steady_clock::now()};
        // From a solo mission: the lobby opens when the mission has ended, as after a co-op one (ResumeLobby).
        if (!CSettings::Get()->inShell && !returning) {
            returning = session();
            returningNick = SignIn::get().view().nick;
        }
    }
    bool muted(const std::string& name) const override { return fsw::coop::Muted(Wide(name)); }
};
FriendsService friendsService;
struct OnlinePanel final : CUIControl {
    using Peer = OnlineSession::Peer;
    using State = OnlineSession::State;
    enum class View { Account, Lobby, Host, Staging };
    View view = View::Account;
    std::shared_ptr<OnlineSession> connection;
    OnlineSession& session;
    bool launched = false;
    std::vector<Choice*> rows;
    std::vector<CUIControl*> logonControls;
    // The page's Select Account: it reads Accounts once this device knows one.
    Choice* chooseAccount = nullptr;
    uint32_t chooseText = 0;
    std::u16string chooseCaption;
    void bindLogon(CUIMenu& page) {
        page.SetFocusControl(nullptr);
        Choice* disconnect = nullptr;
        for (auto& [id, control] : page.controls) {
            if (auto* b = dynamic_cast<CUIFunctionalButton*>(control.get())) {
                auto button = std::make_unique<Choice>(*b, true);
                if (b->function == CalcStrCRC("TERM_NETWORK")) disconnect = button.get();
                if (b->function == CalcStrCRC("CONFIRM_ACCOUNT_CREATION"))
                    button->action = [this] {
                        nick.clear();
                        password.clear();
                        createAccount();
                    };
                else if (b->function == CalcStrCRC("SELECT_ACCOUNT"))
{
                    button->action = [this] { accounts(); };
                    chooseAccount = button.get();
                    chooseText = button->textCRC;
                    chooseCaption = button->caption;
                }
                else if (b->function == CalcStrCRC("TERM_NETWORK"))
                    button->action = [this] { cancel(); };
                else continue;
                control = std::move(button);
            }
            logonControls.push_back(control.get());
        }
        // WarriorSpy's account page (not LAN / ad hoc): Discord below Disconnect From Network.
        if (!adhoc && disconnect) logonControls.push_back(AddDiscordButton(page, *disconnect, "DiscordButton"));
    }
    // CUILogonManager::LoadMainMenu (0x1e0630). Both screens share the
    // shell backdrop. Keep the connection alive while changing controls.
    std::vector<CUIControl*> lobbyControls;
    CUIControl* lobbyFocus = nullptr;
    void bindLobby(CUIMenu& page) {
        CUIMenu lobby(CalcStrCRC("LiveMainMenu"));
        // Xbox has a different service menu under the same filename.
        if (!ZeroFile::FindMemFile("GSUserMenu.csv") || !ZeroFile::FindMemFile("LiveMainMenu.csv") ||
            !lobby.ReadCSVFile("LiveMainMenu.csv")) {
            lobby.SetFocusControl(nullptr);
            lobby.controls.clear();
            LobbyLayout(lobby);
        }
        lobby.SetFocusControl(nullptr);
        for (auto& [id, control] : lobby.controls) {
            if (control->hidden) continue;
            if (auto* title = dynamic_cast<CUIStaticControl*>(control.get());
                adhoc && title && !dynamic_cast<CUIButton*>(control.get()) && title->textCRC) {
                // The lobby's heading names the service.
                title->textCRC = CalcStrCRC(connection->portKey("Title").c_str());
            }
            if (auto* b = dynamic_cast<CUIFunctionalButton*>(control.get())) {
                auto button = std::make_unique<Choice>(*b, true);
                if (b->function == CalcStrCRC("CONFIRM_SIGN_OUT") && adhoc) {
                    // LinkMenu (PC / Xbox) has Host and Join only; its Back leaves.
                    button->caption = connection->lan() ? u"Back" : u"Disconnect";
                    button->action = [this] { cancel(); };
                } else if (b->function == CalcStrCRC("LOAD_COOP")) {
                    button->action = [this] { show(View::Host); };
                    if (connection->lan()) button->caption = u"Host Game";  // LinkMenu's HostLinkButton
                }
                else if (b->function == CalcStrCRC("OPTI_MATCH_SELECTOR_PRESSED")) {
                    button->action = [this] { browse(); };
                    if (adhoc) button->caption = u"Join Game";  // (no OptiMatch service nearby)
                }
                else if (b->function == CalcStrCRC("CONFIRM_SIGN_OUT"))
                    button->action = [this] { confirmSignOut(); };
                else return;
                control = std::move(button);
            }
        }
        if (!adhoc) addFriendsButton(lobby);
        // The signed-in lobby: Discord below Sign Out.
        if (auto* signOut = dynamic_cast<Choice*>(lobby.FindControl(CalcStrCRC("SignOutButton")));
            !adhoc && signOut && !signOut->hidden)
            AddDiscordButton(lobby, *signOut, "LobbyDiscordButton");  // (one page: names differ)
        auto* initial = lobby.FindControl(lobby.defaultControl);
        if (!initial || initial->hidden) return;
        lobbyFocus = initial;
        for (auto& [id, control] : lobby.controls) {
            if (control->hidden) continue;
            control->menu = &page;
            if (!adhoc && dynamic_cast<CUIFunctionalButton*>(control.get()))
                control->cbX = {true, [this] { accounts(); }};
            lobbyControls.push_back(control.get());
            page.controls.emplace_back(id, std::move(control));
        }
    }
    // Port: the lobby's Friends List button (MyLiveMenu's FRIENDS_LIST; LiveMainMenu has none) between Join and
    // Sign Out, in the lobby buttons' style; Sign Out moves down a row.
    void addFriendsButton(CUIMenu& lobby) {
        auto* join = dynamic_cast<Choice*>(lobby.FindControl(CalcStrCRC("OptiMatchSelector")));
        auto* signOut = dynamic_cast<Choice*>(lobby.FindControl(CalcStrCRC("SignOutButton")));
        if (!join || !signOut || join->hidden || signOut->hidden) return;
        auto button = std::make_unique<Choice>(*join);
        button->crc = CalcStrCRC("FriendsListButton");
        button->caption.clear();
        button->textCRC = CalcStrCRC("menu.XBoxLive.General.MyLiveMenu.FriendsList");
        button->action = [] { friends::GetFriendsList(); };
        // SetProperty (0x1b1ee8) stores the new row as well as positioning it. AddDiscordButton
        // measures the next step from these positions, so moving only the image would cover Logout.
        button->SetProperty(CalcStrCRC("XPos"), signOut->xPos);
        button->SetProperty(CalcStrCRC("YPos"), signOut->yPos);
        signOut->SetProperty(CalcStrCRC("YPos"), signOut->yPos + (signOut->yPos - join->yPos));
        button->upControl = join->crc;
        button->downControl = signOut->crc;
        join->downControl = button->crc;
        signOut->upControl = button->crc;
        lobby.controls.emplace_back(button->crc, std::move(button));
    }
    // LoadCoopDeployMenu 0x1c5860 calls LoadDeployMenu 0x1c5960
    // with SessionControl visible. Keep the chapter local to this panel.
    std::vector<CUIControl*> hostControls;
    CUIMenu::Legend accountSelect{}, accountBack{}, hostBack{}, stageSelect{}, stageBack{}, stageKick{};
    Choice* hostFocus = nullptr;
    CUISelectorControl* access = nullptr;
    std::vector<DeployPoint> points;
    std::string snapshot;
    void refreshHost() {
        auto* chapter = static_cast<CUIMultipleFunctionalButton*>(menu->FindControl(CalcStrCRC("ChapterButton")));
        if (missions.empty()) {
            points.clear();
            chapter->label = u"No missions installed";
            return;
        }
        const auto* data = CUIMissionDataManager::Get();
        const auto index = data->GetMissionIndex(missions[mission]);
        const auto& level = data->At(index);
        chapter->label = level.name;
        RefreshHostTimeline(index);
        points = CProfileManager::Get()->DeployPoints(index);
    }
    void bindHost(CUIMenu& page) {
        CUIMenu layout(CalcStrCRC("DeployMenu"));
        const bool imported = ZeroFile::FindMemFile("DeployMenu.csv") && layout.ReadCSVFile("DeployMenu.csv");
        layout.SetFocusControl(nullptr);
        auto find = [&](const char* id) { return layout.FindControl(CalcStrCRC(id)); };
        auto* selector = dynamic_cast<CUISelectorControl*>(find("SessionControl"));
        if (!imported || !selector || selector->itemCount != 2 ||
            !dynamic_cast<CUIMultipleFunctionalButton*>(find("ChapterButton")) ||
            !dynamic_cast<CUIFunctionalButton*>(find("DeployButton"))) {
            layout.controls.clear();
            HostLayout(layout);
        }
        auto* chapter = static_cast<CUIMultipleFunctionalButton*>(find("ChapterButton"));
        // LoadDeployMenu 0x1c5960 overrides the shared script's solo action.
        if (auto* replay = dynamic_cast<CUIFunctionalButton*>(find("ViewReplayButton")))
            replay->function = CalcStrCRC("VIEW_COOP_REPLAY");
        auto* start = static_cast<CUIFunctionalButton*>(find("DeployButton"));
        if (auto* bar = dynamic_cast<CUISliderControl*>(find("TimeLine"))) {
            // the checkpoint timeline (the PAL timeline_* pictures; PC lacks them): the remade pictures (ui/our_art.h
            // RemadeArt), which an install without the originals shows even with "Original menu textures"
            bar->image.Load("timeline_noselect.tga");
            bar->highlightImage.Load("timeline_select.tga");
            bar->cursor.Load("timeline_cursor_noselect.tga");
            bar->cursorHighlight.Load("timeline_cursor_select.tga");
        }
        hostBack = layout.legend[1];
        access = static_cast<CUISelectorControl*>(find("SessionControl"));
        access->SetProperty(CalcStrCRC("Text"), 0);
        access->SetProperty(CalcStrCRC("TextColor"), int(0xffaaaaaa));
        chapter->cbLeft = {true, [this] {
            if (!missions.empty()) mission = mission ? mission - 1 : missions.size() - 1;
            refreshHost();
        }};
        chapter->cbRight = {true, [this] {
            if (!missions.empty()) mission = (mission + 1) % missions.size();
            refreshHost();
        }};
        for (auto& [id, control] : layout.controls) {
            if (control.get() == start) {
                auto button = std::make_unique<Choice>(*start, true);
                button->action = [this] {
                    privateRoom = !adhoc && access->GetValueInt() == 1;
                    difficulty = CProfileManager::Get()->GetCurrentDifficulty();
                    deploy();
                };
                hostFocus = button.get();
                control = std::move(button);
            }
            control->menu = &page;
            hostControls.push_back(control.get());
            page.controls.emplace_back(id, std::move(control));
        }
    }
    // LaunchGameLobby (0x1de548) uses SetupPauseMenu(true) (0x1c9740).
    // Keep the Options action and navigation from the installed pause menu.
    std::vector<CUIControl*> stageControls;
    CUIFunctionalButton* stageOptions = nullptr;
    Choice *stageDeploy = nullptr, *stageReady = nullptr, *stageChat = nullptr;
    CUIStaticControl *teammate = nullptr, *levelName = nullptr, *squads = nullptr;
    void bindStaging(Page& page) {
        CUIMenu layout(CalcStrCRC("PauseMenu"));
        const bool imported = ZeroFile::FindMemFile("GSUserMenu.csv") &&
            ZeroFile::FindMemFile("PauseMenu.csv") && layout.ReadCSVFile("PauseMenu.csv");
        layout.SetFocusControl(nullptr);
        auto button = [&](const char* name) {
            return dynamic_cast<CUIFunctionalButton*>(layout.FindControl(CalcStrCRC(name)));
        };
        auto line = [&](const char* name) {
            return dynamic_cast<CUIStaticControl*>(layout.FindControl(CalcStrCRC(name)));
        };
        if (imported && button("ResumeButton") && button("OptionsButton") && button("RedeployButton") &&
            button("ReplayButton") && line("Header") && line("TeammateText2") && line("LevelText2")) {
            line("Header")->textCRC = CalcStrCRC("menu.InGame.PauseMenu.LiveLobby");
        } else {
            layout.controls.clear();
            StagingLayout(layout);
        }
        if (auto* header = line("Header"); header && adhoc) {
            header->textCRC = CalcStrCRC(connection->portKey("Lobby").c_str());
        }
        accountSelect = page.menu->legend[0];
        accountBack = page.menu->legend[1];
        stageSelect = layout.legend[0];
        stageBack = layout.legend[1];
        stageKick = layout.legend[2];
        page.menu->legendText[2] = CalcStrID("menu.Globals.BootPlayer");
        teammate = line("TeammateText2");
        teammate->text.clear();
        levelName = line("LevelText2");
        levelName->text.clear();
        stageOptions = button("OptionsButton");
        for (auto& [id, control] : layout.controls) {
            if (id == CalcStrCRC("ResumeButton") || id == CalcStrCRC("RedeployButton") ||
                id == CalcStrCRC("ReplayButton")) {
                auto choice = std::make_unique<Choice>(static_cast<CUIFunctionalButton&>(*control), true);
                if (id == CalcStrCRC("ResumeButton")) {
                    stageDeploy = choice.get();
                    stageDeploy->textCRC = CalcStrCRC("menu.InGame.PauseMenu.Deploy");
                    stageDeploy->upControl = CalcStrCRC("ReplayButton");
                } else if (id == CalcStrCRC("RedeployButton")) {
                    stageReady = choice.get();
                } else {
                    stageChat = choice.get();
                    stageChat->caption = u"Chat";
                    stageChat->downControl = CalcStrCRC("ResumeButton");
                    stageChat->action = [this] { chat(); };
                }
                control = std::move(choice);
            } else if (control.get() != stageOptions && id != CalcStrCRC("Header") &&
                       id != CalcStrCRC("LevelText") && id != CalcStrCRC("TeammateText") &&
                       control.get() != teammate && control.get() != levelName) continue;
            if (dynamic_cast<CUIFunctionalButton*>(control.get()))
                control->cbX = {true, [this] { stagingX(); }};
            control->menu = page.menu.get();
            stageControls.push_back(control.get());
            page.menu->controls.emplace_back(id, std::move(control));
        }
        // WarriorSpy adds explicit squad ownership and text chat below Options.
        squads = page.line(u"", 0);
        stageControls.push_back(squads);
    }
    // CUIMenu::Render (0x1e25c0) draws the legend last. Reserve its actual hit rectangles: X can sit
    // beside the pad prompts, but keyboard and touch stack a second row above Select and Back.
    void layoutTranscript() {
        const float top = stageChat->GetPos().y + stageChat->height;
        auto legendTop = [&] {
            float bottom = kScreenH;
            for (int i = 0; i < 6; ++i) {
                float x, y, w, h;
                if (menu->LegendRect(i, &x, &y, &w, &h)) bottom = std::min(bottom, y);
            }
            return bottom;
        };
        // Use the pause menu's status font and its line advance, with DrawText's outline at both ends.
        // Let the clickable rows use the spare bottom margin before shrinking the text. LegendRect
        // caps them at the safe edge, and is also what the pointer and renderer will see.
        const auto face = FontSysGetFont(teammate->font);
        const float count = float(1 + chatLines.size());
        float room = legendTop() - top;
        const float lineH = face.font ? ConvertPixelHeight(face.font->headerByte(5)) : room / count;
        const float outline = ConvertPixelHeight(2);
        const float needed = count * lineH + 2 * outline;
        if (kbm::ButtonLegend() && needed > room) {
            menu->legend[0].y += (needed - room) / kScreenH;
            menu->legend[1].y += (needed - room) / kScreenH;
            room = legendTop() - top;
        }
        const float scale = std::min(1.f, room / needed);
        const float step = (room - 2 * outline * scale) / count;
        auto place = [&](CUIStaticControl* line, size_t row) {
            line->font = teammate->font;
            line->wordWrap = false;
            line->height = lineH * scale;
            line->fontScaleX = line->fontScaleY = scale;
            line->yPos = (top + outline * scale + step * (float(row) + .5f) - line->height * .5f) / kScreenH;
            line->SetPos(line->xPos, line->yPos);
        };
        place(squads, 0);
        for (size_t i = 0; i < chatLines.size(); ++i) place(chatLines[i], i + 1);
    }
    // X in the staging room: the host boots the other player; alone in a WarriorSpy room, the friends list (to
    // invite a friend: the original's pause menu MyLive -> Friends List).
    void stagingX() {
        const auto s = session.read();
        if (s.players.size() == 2) return bootPlayer();
        if (!adhoc && s.staging && !s.busy) friends::GetFriendsList();
    }
    // CUIGameManager::BootPlayer 0x1de1c0. Keep the named target
    // across confirmation so a new arrival cannot inherit the kick.
    void bootPlayer() {
        const auto s = session.read();
        if (!s.staging || !s.hosting || s.busy || s.players.size() != 2) return;
        const auto player = s.players.front() == nick ? s.players.back() : s.players.front();
        UIMessageBox(0, CalcStrCRC("menu.warnings.kick"), 0x4c, [this, player] {
            session.request([player](Peer& peer, State& next) {
                if (next.hosting && next.staging) peer.kick(player);
            });
        });
        auto* text = MenuManager()->GetCurrMenu()->FindControl(CalcStrCRC("TheText"));
        if (!text) return;
        const auto name = Wide(player);
        const char16_t* args[] = {name.c_str()};
        char16_t message[256] = {};
        const auto key = CalcStrCRC("menu.warnings.kick");
        if (LocationStringExists(key))
            LocationFormatStringArray(message, 256, LocationGetString(key), args, 1);
        const auto fallback = u"Remove " + name + u" from the game?";
        text->SetPropertyW(CalcStrCRC("Text"), *message ? message : fallback.c_str());
    }
    // ConfirmSignOut 0x1e0848 defaults to No. SignOut 0x1dff58
    // reopens the account menu after the service has disconnected.
    void confirmSignOut() {
        const auto prompt = CalcStrCRC("menu.Shell.Online.Logout");
        UIMessageBox(LocationStringExists(prompt) ? prompt :
                     CalcStrCRC("menu.XBoxLive.XBoxLiveLogin.ConfirmSignOutMenu.ConfirmSignOut"),
                     0, 0x4c, [this] {
            SignIn::get().signOut();  // (cross-save asks again after an explicit sign-out)
        });
    }
    CUIStaticControl *heading = nullptr, *detail = nullptr, *notice = nullptr;
    std::array<CUIStaticControl*, State::chatRows> chatLines{};
    std::string nick, password;
    std::vector<uint32_t> missions;
    bool hostMissionLost = false;
    size_t mission = 0;
    int difficulty = 0;
    bool privateRoom = false;
    bool resetFocus = true;
    int passwordAsked = 0;

    const bool adhoc;
    std::string shownError;
    std::shared_ptr<fsw::warriorspy::NewsFeed> news;  // WarriorSpy's (none on LAN and ad hoc)
    explicit OnlinePanel(std::shared_ptr<OnlineSession> fresh) : CUIControl(0), connection(returning ?
        std::exchange(returning, {}) : std::move(fresh)), session(*connection), adhoc(connection->adhoc()) {
        if (!returningNick.empty()) nick = std::exchange(returningNick, {});
        localSession = adhoc ? connection : nullptr;
        if (!adhoc) news = fsw::warriorspy::SharedNewsFeed();
        ++panels;
        friends::SetBackend(&friendsService);
    }
    ~OnlinePanel() override {
        if (!--panels) SignIn::get().setLobby(false, false);
    }
    // Ad hoc mode needs no account: join the local network at once and
    // use the system nickname (FSW_DEV_ADHOC_NICK on desktop).
    void startAdhoc() {
        if (!adhoc || session.read().connected) return;
        // LAN: the profile's name (PC CNetManager's player name); ad hoc: the system nickname.
        std::string name;
        if (connection->lan()) name = CProfileManager::Get()->GetCurrentProfile();
        session.request([name](Peer& peer, State& s) {
            peer.login(name, {});
            s.nick = peer.nickname();
            s.connected = true;
        });
    }
    // The game's message box with the network error header. Leave the
    // menus for the Multiplayer menu when ad hoc mode itself failed.
    void adhocError(const std::string& key, bool fatal) {
        UIMessageBox(CalcStrCRC("menu.warnings.networkerror"), CalcStrCRC(key.c_str()), 1, [fatal] {
            if (fatal) MenuManager()->GoBackToOneOf(CalcStrCRC("MultiplayerMenu"), 0, 0, 0);
        });
    }
    // WarriorSpy's version check: a newer release exists (one OK box). This one may still play, perhaps only for a
    // while.
    void newerNotice(const std::string& version) {
        auto message = UpdateNotice();
        if (message.empty()) message = PortText("menu.port.online.NewerVersion", Wide(version));
        if (message.empty()) message = u"A newer version (" + Wide(version) + u") is available.";
        UIMessageBox(0, CalcStrCRC("menu.port.online.NewerVersion"), 1);
        if (auto* text = MenuManager()->GetCurrMenu()->FindControl(CalcStrCRC("TheText")))
            text->SetPropertyW(CalcStrCRC("Text"), message.c_str());
    }
    // It did not take this build any more: a sign-in, or a game to host or join.
    void updateRequired() {
        refusals = fsw::warriorspy::Refusals();
        const auto key = CalcStrCRC(fsw::coop::updateRequiredKey);
        UIMessageBox(CalcStrCRC("menu.warnings.networkerror"), key, 1);
        if (auto* text = MenuManager()->GetCurrMenu()->FindControl(CalcStrCRC("TheText")))
            text->SetPropertyW(CalcStrCRC("Text"), UpdateRequired().c_str());
    }
    unsigned refusals = fsw::warriorspy::Refusals();  // those the player has read of
    // A live connection cannot be copied into a control template.
    std::unique_ptr<CUIControl> Clone() const override { return {}; }
    void show(View next) {
        hostMissionLost = false;
        if (next == View::Host) {
            // Browser results and the last host visit may predate an
            // install change. Keep the selected chapter by ID, not slot.
            const auto previous = mission < missions.size() ? missions[mission] : 0;
            missions = HostMissions();
            const auto it = std::find(missions.begin(), missions.end(), previous);
            mission = it == missions.end() ? 0 : size_t(it - missions.begin());
        }
        view = next;
        resetFocus = true;
    }
    // CGameHelper::LeaveLobby (0x1bfcd8). Only a voluntary departure
    // needs confirmation. A failed handshake must still unwind directly.
    void back() {
        if (view != View::Staging) return cancel();
        if (session.read().busy) return;
        UIMessageBox(0, CalcStrCRC("menu.xlive.game.gamelobbyquitconfirmation"), 0x4c,
                     [this] { cancel(); });
    }
    void cancel() {
        const auto state = session.read();
        if (state.busy && !state.quiet) return;
        if (view == View::Staging) {
            session.leaveRoom();
        } else if (view == View::Host) {
            show(View::Lobby);
        } else {
            MenuManager()->GoBackToOneOf(CalcStrCRC("MultiplayerMenu"), 0, 0, 0);
        }
    }
    void signIn() {
        AccountEdit("GSUserMenu", kNameCapacity, false, Letters::Typed, [this](std::string name) {
            nick = std::move(name);
            AccountEdit("GSPWDMenu", kAccountPasswordCapacity, true, Letters::Typed, [this](std::string pass) {
                password = std::move(pass);
                login(false);
            });
        });
    }
    void createAccount() {
        if (nick.empty()) {
            AccountEdit("GSUserMenu", kNameCapacity, false, Letters::Typed, [this](std::string v) {
                if (v.empty()) return;
                if (!fsw::warriorspy::validNewName(v)) {
                    UIMessageBox(CalcStrCRC("menu.port.online.NameRule"), 0, 0x110, {}, {}, {},
                                 [this] { createAccount(); }, 4);
                    return;
                }
                nick = std::move(v);
                createAccount();
            });
        } else if (password.size() < kAccountPasswordMinimum || password.size() >= size_t(kAccountPasswordCapacity)) {
            AccountEdit("GSPWDMenu", kAccountPasswordCapacity, true, Letters::Typed, [this](std::string v) {
                if (v.empty()) return;
                if (v.size() < kAccountPasswordMinimum) {
                    // Owner (2026-12-15): new accounts take the website's 8 to 16. The original's timed box (as
                    // menu.Shell.Online.NoMatch), then the password editor again.
                    UIMessageBox(CalcStrCRC("menu.port.online.PasswordLength"), 0, 0x110, {}, {}, {},
                                 [this] { createAccount(); }, 3);
                    return;
                }
                password = std::move(v);
                createAccount();
            });
        } else {
            AccountEdit("GSVerifyMenu", kAccountPasswordCapacity, true, Letters::Typed, [this](std::string v) {
                if (password == v) return login(true);
                password.clear();
                UIMessageBox(CalcStrCRC("menu.Shell.Online.NoMatch"), 0, 0x110, {}, {}, {}, {}, 3);
            });
        }
    }
    static bool Visible() {
        auto* profiles = CProfileManager::Get();
        return profiles->Profile(profiles->GetCurrentProfileIdx()).online.appearOnline != 0;
    }
    void login(bool create) {
        SignIn::get().signIn(nick, password, create);
        password.clear();
    }
    // An account that signed in here before needs its password again.
    void askPassword(const std::string& name) {
        AccountEdit("GSPWDMenu", kAccountPasswordCapacity, true, Letters::Typed, [this, name](std::string pass) {
            if (pass.empty()) return;
            nick = name;
            password = std::move(pass);
            login(false);
        });
    }
    // The page's Select Account: the accounts of this device, or the name and password while there is none.
    void accounts();
    // SetupOpimatchMenu 0x1dd830 and GSJoinFilter 0x1c2be8.
    void browse() {
        const char* file = "OptiMatchResultsMenu.csv";
        auto browser = std::make_shared<CUIMenu>(CalcStrCRC("OptiMatchResultsMenu"));
        CUIListBoxControl* list = nullptr;
        if (ZeroFile::FindMemFile("GSUserMenu.csv") && ZeroFile::FindMemFile(file) && browser->ReadCSVFile(file))
            list = dynamic_cast<CUIListBoxControl*>(browser->FindControl(CalcStrCRC("GamesListButton")));
        if (!list) {
            browser = std::make_shared<CUIMenu>(CalcStrCRC("OptiMatchResultsMenu"));
            list = BrowserLayout(*browser);
        }
        auto driver = std::make_unique<BrowserResults>(*list, session);
        auto* results = driver.get();
        results->crc = CalcStrCRC("BrowserResults");
        results->menu = browser.get();
        browser->controls.emplace_back(results->crc, std::move(driver));
        if (!adhoc) AddNewsTicker(*browser, fsw::warriorspy::SharedNewsFeed());
        browser->backMenu = menu->Crc();
        browser->legendText[2] = CalcStrID("menu.XBoxLive.CreateMatch.OptiMatchResultMenu.FindHost");
        browser->legendOn = 14; // B, X and Y until a host is available
        list->legendBits = 0;
        list->cbA = {true, [this, results] {
            if (!session.read().busy) join(*results);
        }};
        list->cbX = {true, [this, results] {
            if (session.read().busy) return;
            AccountEdit("GSUserMenu", kNameCapacity, false, Letters::Capitals,
                        [results](std::string filter) { results->search(std::move(filter)); },
                        "menu.XBoxLive.CreateMatch.Join.Filter");
        }};
        list->cbY = {true, [this, results] {
            if (!session.read().busy) results->search({});
        }};
        results->search({});
        MenuManager()->LaunchMenu(browser->Crc(), 0, 0, 1, browser);
    }
    void chat() {
        Edit(*rows.front(), u"Message", 30, false, [this, room = view == View::Staging](std::string message) {
            if (message.empty() || room != session.read().staging) return;
            session.request([message, room, you = LocationToUtf8(fsw::menutext::Tr(u"You"))](Peer& peer, State& s) {
                // A room can disappear while the editor is open. Never
                // redirect a private draft into the public channel.
                if (room != s.staging || (room && !peer.inRoom())) return;
                peer.say(message);
                s.appendChat(you, message);
            });
        });
    }
    void missingHostMission() {
        // Never implicitly deploy a different chapter or reuse its checkpoint.
        snapshot.clear();
        show(View::Lobby);
        hostMissionLost = true;
    }
    // GSCreateDeployPrivatePWD 0x1c25d8, GSVerifyDeployPrivatePWD
    // 0x1c2398. Keep the room credential separate from account sign-in.
    void deploy() {
        if (mission >= missions.size()) return;
        if (!OnlineMissionAvailable(missions[mission])) return missingHostMission();
        snapshot.clear();
        auto* slider = dynamic_cast<CUISliderControl*>(menu->FindControl(CalcStrCRC("TimeLine")));
        const size_t index = slider ? slider->interval : 0;
        if (index) {
            if (index > points.size()) return;
            const auto& point = points[index - 1];
            const auto chapter = CUIMissionDataManager::Get()->GetMissionIndex(missions[mission]);
            snapshot = CProfileManager::Get()->ReadCheckpoint(point.kind, chapter, point.slot);
            if (snapshot.empty()) {
                session.request([](Peer&, State& s) { s.status = "Checkpoint unavailable"; });
                return;
            }
        }
        if (!privateRoom) return host({});
        AccountEdit("GSPWDMenu", kRoomPasswordCapacity, true, Letters::Capitals, [this](std::string pass) {
            if (pass.empty()) return;
            AccountEdit("GSVerifyMenu", kRoomPasswordCapacity, true, Letters::Capitals, [this, pass](std::string check) {
                if (check == pass) return host(pass);
                UIMessageBox(CalcStrCRC("menu.Shell.Online.NoMatch"), 0, 0x110, {}, {}, {}, {}, 3);
            });
        });
    }
    void host(const std::string& pass) {
        if (mission >= missions.size()) return;
        const auto crc = missions[mission];
        // A private room may have spent time in both password editors.
        if (!OnlineMissionAvailable(crc)) return missingHostMission();
        const auto version = fsw::MissionContentVersion(InvertCRC(crc));
        if (!version) {
            session.request([](Peer&, State& s) { s.status = "Mission unavailable"; });
            return;
        }
        // Preserve the signed mission, headset, difficulty and private flag.
        // (",go=": the host's gameplay options, which the guest plays with: ui::AdvertisedGameplay)
        const auto map = std::to_string(int32_t(crc)) + ",0," + std::to_string(difficulty) + ",0," + nick +
                         GameplayField() + ",cv=" + std::to_string(*version);
        session.request([map, pass](Peer& peer, State& s) {
            peer.hostGame(map, pass);
            s.map = map;
            s.hosting = true;
            s.departure = State::Departure::None;
            s.staging = true;
            s.chat = {};
        });
    }
    void join(BrowserResults& browser, const std::string& pass = {}) {
        auto* result = browser.selection();
        if (!result) return;
        const auto& room = result->room;
        // Keep failed checks on this listing until the next query. Another
        // host in the same list may have a compatible copy of the chapter.
        if (const auto restriction = JoinRestriction(room.map); !restriction.empty()) {
            result->restriction = restriction;
            return;
        }
        // counted with the host's gameplay options (the guest takes them at the start: TakeRoomGameplay)
        const auto gameplay = AdvertisedGameplay(room.map);
        const auto version = fsw::MissionContentVersion(InvertCRC(AdvertisedMission(room.map)),
                                                        gameplay ? &*gameplay : nullptr);
        const bool unknownOptions = !gameplay && room.map.find(",go=") != std::string::npos;  // a newer build's
        if (unknownOptions || !version || !room.map.ends_with(",cv=" + std::to_string(*version))) {
            result->restriction = u"Mission version mismatch";
            return;
        }
        if (room.passwordRequired && pass.empty()) {
            // GSCreateJoinPrivatePWD 0x1c3c10.
            AccountEdit("GSPWDMenu", kRoomPasswordCapacity, true, Letters::Capitals, [this, &browser, result](std::string value) {
                if (!value.empty() && browser.selection() == result) join(browser, value);
            });
            return;
        }
        auto enter = [this, room, pass] { enterRoom(room, pass); };
        // The separate system link and handheld browsers have no OptiMatch prompt.
        if (adhoc) enter();
        else ConfirmJoinGame(qualityOf(room), room.passwordRequired, std::move(enter));
    }
    void enterRoom(const OnlineSession::Game& room, const std::string& pass) {
        session.request([room, pass, local = adhoc](Peer& peer, State& s) {
            peer.join(room, pass);
            if (local) s.nick = peer.nickname();
            s.map = room.map;
            s.hosting = false;
            s.departure = State::Departure::None;
            s.staging = true;
            s.chat = {};
        });
    }
    // CLiveManager::JoinFriendsGame: the friend's room from the master listing (its host name is the friend's),
    // the same mission checks as the join list, then the room with the invite's token as its password. The
    // friends menus confirmed already. A staging room is left first (the original ends the network game).
    std::optional<FriendJoin> friendLookup;
    void joinFriend(const State& s) {
        if (friendJoin && std::chrono::steady_clock::now() - friendJoin->since > std::chrono::minutes(2)) {
            friendJoin.reset();  // the connection did not come back in time
            UIMessageBox(0, CalcStrCRC("menu.warnings.xlive.friendsGameNotFound"), 1);
            return;
        }
        if (adhoc || launched || !s.connected || s.busy) return;
        if (friendJoin && !friendLookup) {
            if (s.staging) return session.leaveRoom();
            friendLookup = std::exchange(friendJoin, std::nullopt);
            MMI::BootLog("Friends: looking up %s's room", friendLookup->host.c_str());
            session.request([](Peer& peer, State& next) { next.games = peer.list(); });
            return;
        }
        if (!friendLookup || s.staging) return;
        const auto want = *std::exchange(friendLookup, std::nullopt);
        const auto room = std::find_if(s.games.begin(), s.games.end(),
                                       [&](const auto& g) { return g.name == want.host; });
        const char* problem = nullptr;
        if (room == s.games.end() || (room->passwordRequired && want.token.empty()) || room->players >= room->capacity)
            problem = "menu.warnings.xlive.friendsGameNotFound";
        else if (AdvertisedProtocol(room->map) != fsw::coop::protocolVersion)
            problem = "menu.port.online.Version";
        else if (!CanJoinMission(room->map))
            problem = "Menu.Error.FailedJoinFriendsGame";
        else if (const auto gameplay = AdvertisedGameplay(room->map);
                 !gameplay && room->map.find(",go=") != std::string::npos)
            problem = "Menu.Error.FailedJoinFriendsGame";
        else if (const auto version = fsw::MissionContentVersion(InvertCRC(AdvertisedMission(room->map)),
                                                                 gameplay ? &*gameplay : nullptr);
                 !version || !room->map.ends_with(",cv=" + std::to_string(*version)))
            problem = "Menu.Error.FailedJoinFriendsGame";
        if (problem) {
            MMI::BootLog("Friends: %s's room unavailable (%s)", want.host.c_str(), problem);
            UIMessageBox(0, CalcStrCRC(problem), 1);
            return;
        }
        MMI::BootLog("Friends: joining %s's room", want.host.c_str());
        enterRoom(*room, want.token);
    }
    void stage(const State& s) try {
        using namespace fsw::coop;
        if (launched || s.busy || !s.staging || s.players.size() != 2 || s.ready.size() != 2) return;
        if (!s.link && !CanJoinMission(s.map)) {
            session.request([](Peer& peer, State& next) {
                peer.setReady(false);
                next.status = "Mission unavailable";
            });
            return;
        }
        if (!s.link) {
            const char* transport = connection->lan() ? "LAN" : adhoc ? "Ad Hoc" : "WarriorSpy";
            session.request([transport, local = adhoc](Peer& peer, State& next) {
                if (!peer.allReady()) return;
                try {
                    auto socket = peer.negotiate();
                    // WarriorSpy: Direct, UPnP (the host's router mapping) or Relay. LAN and ad hoc have one
                    // path each (direct UDP, the ad hoc link): the line names the transport.
                    const std::string route = socket->route();
                    if (route.empty()) MMI::BootLog("%s: partner connected", transport);
                    else MMI::BootLog("%s: partner connected, route %s", transport, route.c_str());
                    next.status = std::string("Connection: ") + (local ? transport : route.c_str());
                    next.link = std::make_shared<OnlineSession::Link>(std::move(socket), Handshake(next.hosting));
                } catch (...) {
                    peer.setReady(false);
                    throw;
                }
            });
            return;
        }
        if (!s.link->socket) return;
        auto& h = s.link->handshake;
        auto& socket = *s.link->socket;
        const auto now = Handshake::Clock::now();
        h.update(socket, now);
        for (int n = 0; n < 64 && socket.ready(0); ++n)
            h.receive(socket, socket.read(), now);
        if (h.phase() == Handshake::Phase::Staging || h.phase() == Handshake::Phase::Transferring) return;
        if (h.phase() != Handshake::Phase::Loading) return cancel();
        const auto crc = AdvertisedMission(s.map);
        if (!CanJoinMission(s.map)) return cancel();
        const auto remote = std::find_if(s.players.begin(), s.players.end(), [&](const auto& name) { return name != nick; });
        if (remote == s.players.end()) return cancel();
        // Both players can edit preferences in staging. The mission must
        // still start with the gameplay values advertised when the room opened.
        TakeRoomGameplay(s.map);
        Start({std::move(s.link->socket), s.hosting, crc, AdvertisedDifficulty(s.map)}, std::move(h), Wide(*remote));
        launched = true;
        if (!adhoc) connection->setPresence({true, int32_t(crc), false, Visible()});
        returning = connection;
        returningNick = nick;
        DeployOnlineMission(crc);
    } catch (const std::runtime_error&) {
        cancel();
    }
    void Update(uint32_t) override {
        SignIn& service = SignIn::get();
        if (!adhoc) {
            service.setLobby(true, Visible());
            service.tick();
        }
        auto s = session.read();
        // A sign-in that goes by itself keeps nobody waiting.
        s.busy = s.busy && !s.quiet;
        // The server returns the account's current name (the website can change
        // it, and the game types names in capitals): use its spelling. Ad hoc:
        // the system nickname, renamed on a clash with the host's.
        if (s.connected && !s.nick.empty()) nick = s.nick;
        stage(s);
        if (launched) return;
        if (!adhoc) {
            // What friends see: the staging room's mission (the server knows the room), not in a mission.
            connection->setPresence({false, s.staging ? int32_t(AdvertisedMission(s.map)) : 0, false, Visible()});
            joinFriend(s);
        }
        if (adhoc) {
            const bool fatal = session.broken() || (!s.connected && !s.busy && AdhocError(s.status));
            if (AdhocError(s.status) && s.status != shownError && MenuManager()->GetCurrMenu() == menu) {
                shownError = s.status;
                return adhocError(s.status, fatal);
            }
            if (!AdhocError(s.status)) shownError.clear();
        } else if (MenuManager()->GetCurrMenu() == menu) {
            // Update required / the server restarted: the translated text in the network error box; the account
            // menu stays open for the next sign-in.
            const auto account = service.view();
            if (fsw::warriorspy::Refusals() != refusals &&
                (s.status == fsw::coop::updateRequiredKey ||
                 (account.phase == SignIn::Phase::UpdateRequired && account.chosen))) {
                shownError = s.status;
                return updateRequired();
            }
            if (OnlineKeyError(s.status) && s.status != shownError) {
                shownError = s.status;
                return adhocError(s.status, false);
            }
            if (!OnlineKeyError(s.status)) shownError.clear();
            // (the news know for how long this build may go on)
            if (s.connected && !s.newer.empty() && s.newer != newerShown && (!news || news->answers() || !news->error().empty())) {
                newerShown = s.newer;
                return newerNotice(s.newer);
            }
        }
        // ConfirmRemotePlayerHasNotLeftGame 0x1cbc68 puts the kick
        // notice in the header and a host departure in the body.
        if (view == View::Staging && !s.staging && s.departure != State::Departure::None) {
            const bool kicked = s.departure == State::Departure::Kicked;
            const auto key = CalcStrCRC(kicked ? "menu.xBoxLive.playerLeftGame.ClientKicked" :
                                                 "menu.XBoxLive.PlayerLeftLobby");
            show(View::Lobby);
            UIMessageBox(kicked ? key : 0, kicked ? 0 : key, 1);
            if (!LocationStringExists(key)) {
                auto* box = MenuManager()->GetCurrMenu();
                if (auto* line = box->FindControl(CalcStrCRC(kicked ? "TheHeader" : "TheText")))
                    line->SetPropertyW(CalcStrCRC("Text"), kicked ? u"The host removed you from the game." :
                                                                   u"The host left the game.");
            }
            return;
        }
        if (s.staging && view != View::Staging) show(View::Staging);
        if (s.connected && (view == View::Account || (!s.staging && view == View::Staging))) show(View::Lobby);
        if (!s.connected && view != View::Account) show(View::Account);
        size_t count = 0;
        auto option = [&](std::u16string label, Action fn) {
            Choice* button = rows.at(count++);
            button->caption = std::move(label);
            button->action = std::move(fn);
            button->enabled = bool(button->action) && !s.busy;
            button->hidden = false;
        };
        detail->wtext.clear();
        notice->wtext = s.busy ? u"Please wait..." : AdhocError(s.status) || OnlineKeyError(s.status) ? u"" :
                        StatusLine(s.status);
        if (hostMissionLost) notice->wtext = u"Mission unavailable";
        const auto& store = fsw::warriorspy::accountStore();
        const bool known = !adhoc && !store.list(fsw::warriorspy::host).empty();
        if (known && view == View::Lobby && notice->wtext.empty())
            notice->wtext = store.reachable() ? PortText("menu.port.accounts.As", Wide(nick))
                                              : PortText("menu.port.accounts.Unreachable");
        if (!adhoc && !s.connected) {
            const auto account = service.view();
            if (notice->wtext.empty() || s.busy)
                if (auto line = SignInLine(account); !line.empty()) notice->wtext = std::move(line);
            if (chooseAccount) {
                chooseAccount->caption = known ? PortText("menu.port.accounts.Title") : chooseCaption;
                chooseAccount->textCRC = known && !chooseAccount->caption.empty() ? 0 : chooseText;
            }
            // The key of the account the player chose has ended: its password next.
            if (account.phase == SignIn::Phase::NeedsPassword && account.chosen && account.account != passwordAsked &&
                MenuManager()->GetCurrMenu() == menu) {
                passwordAsked = account.account;
                return askPassword(account.nick);
            }
        } else {
            passwordAsked = 0;
        }
        const bool logon = view == View::Account && !logonControls.empty() && !adhoc;
        for (auto* c : logonControls) {
            c->hidden = !logon;
            c->enabled = logon && !s.busy;
        }
        const bool lobby = view == View::Lobby && lobbyFocus;
        for (auto* c : lobbyControls) {
            c->hidden = !lobby;
            c->enabled = lobby && !s.busy;
        }
        const bool hosting = view == View::Host;
        for (auto* c : hostControls) {
            const bool preview = c->crc == CalcStrCRC("SnapshotImage") || c->crc == CalcStrCRC("TimeLine") ||
                                 c->crc == CalcStrCRC("TimeLineText");
            c->hidden = !hosting || (preview && missions.empty()) || (adhoc && c == access);
            c->enabled = !c->hidden && !s.busy && (c != hostFocus || !missions.empty());
        }
        if (hosting && resetFocus) refreshHost();
        heading->hidden = detail->hidden = logon || lobby || hosting;
        // Ad hoc: the service logo belongs to WarriorSpy.
        if (adhoc)
            for (auto& [id, c] : menu->controls)
                if (id == CalcStrCRC("GAMESPYLOGO") || id == CalcStrCRC("ServiceLogo")) c->hidden = true;
        const bool staging = view == View::Staging;
        menu->legendOn &= ~4;
        menu->legend[0] = staging ? stageSelect : accountSelect;
        menu->legend[1] = staging ? stageBack : hosting ? hostBack : accountBack;
        for (auto* c : stageControls) {
            c->hidden = !staging;
            c->enabled = staging && !s.busy;
        }
        if (staging) heading->hidden = detail->hidden = true;
        for (size_t i = 0; i < chatLines.size(); ++i) {
            chatLines[i]->hidden = !staging;
            if (staging) chatLines[i]->wtext = ChatLine(s.chat[i]);
        }
        notice->hidden = staging;
        if (staging) detail->wtext = notice->wtext;
        if (!logonControls.empty() || lobbyFocus) {
            menu->legendText[1] = CalcStrID(logon || lobby ? "menu.Globals.MainMenu" : "menu.Globals.Back");
            menu->backFunction = CalcStrCRC(logon || lobby ? "BACK_TO_MAIN" : "ONLINE_BACK");
        }
        switch (view) {
        case View::Account:
            if (adhoc) heading->wtext = fsw::menutext::Tr(connection->lan() ? u"LAN" : u"Ad Hoc");
            break;
        case View::Lobby:
            if (!adhoc && lobby) {
                menu->legendOn |= 4;
                menu->legendText[2] = CalcStrID("menu.port.accounts.Title");
            }
            detail->wtext = ChatLine(s.chat.back());
            if (lobby) break;
            heading->wtext = (adhoc ? std::u16string(fsw::menutext::Tr(connection->lan() ? u"LAN" : u"Ad Hoc")) :
                              u"WarriorSpy") + u"   /   " + Wide(nick);
            option(u"Browse games", [this] { browse(); });
            option(u"Host game", [this] { show(View::Host); });
            if (s.publicChat) option(u"Chat", [this] { chat(); });
            option(connection->lan() ? u"Back" : adhoc ? u"Disconnect" : u"Sign out", [this] { cancel(); });
            break;
        case View::Host:
            break;
        case View::Staging: {
            // The room roster can arrive in either order. Keep each squad
            // in its own slot even when the other player leaves.
            const auto other = std::find_if(s.players.begin(), s.players.end(),
                                            [&](const auto& player) { return player != nick; });
            const auto ready = [&](const std::string& name) {
                return std::find(s.ready.begin(), s.ready.end(), name) != s.ready.end();
            };
            const auto label = [&](const std::string& name) {
                const bool vr = std::find(s.vr.begin(),s.vr.end(),name)!=s.vr.end();
                return (vr ? u"[VR] " : u"") + Wide(name) + (ready(name) ? fsw::menutext::Tr(u"   Ready") : u"");
            };
            const auto remote = other == s.players.end() ? u"—" : label(*other);
            auto alpha = std::u16string(fsw::menutext::Tr(u"Alpha")) + u"   " + (s.hosting ? label(nick) : remote);
            auto bravo = std::u16string(fsw::menutext::Tr(u"Bravo")) + u"   " + (s.hosting ? remote : label(nick));
            const auto toggle = ready(nick) ? u"Unready" : u"Ready";
            auto setReady = [this, value = !ready(nick)] {
                session.request([value](Peer& peer, State&) { peer.setReady(value); });
            };
            Action start;
            if (s.hosting && s.link && s.ready.size() == 2) {
                start = [this, link = s.link] {
                    try { link->handshake.begin(*link->socket, fsw::coop::Handshake::Clock::now(), snapshot); }
                    catch (const std::runtime_error&) { cancel(); }
                };
            }
            const bool paired = other != s.players.end();
            teammate->textCRC = paired ? 0 : CalcStrCRC("menu.InGame.PauseMenu.Waiting");
            teammate->wtext = paired ? Wide(*other) : u"";
            levelName->textCRC = 0;
            levelName->wtext = RoomChapter(s.map);
            stageDeploy->enabled = !s.busy && bool(start);
            stageDeploy->action = std::move(start);
            stageReady->hidden = stageChat->hidden = !paired;
            stageReady->enabled = stageChat->enabled = paired && !s.busy;
            stageReady->caption = toggle;
            stageReady->action = std::move(setReady);
            squads->wtext = paired ? alpha + u"    " + bravo : u"";
            // Long player names need two lines. Keep the newest chat
            // visible and reuse the oldest line for the second squad.
            const bool twoLines = squads->wtext.size() > 46;
            if (twoLines) {
                squads->wtext = alpha;
                chatLines.front()->wtext = bravo;
            }
            // The last row: the status, or on the LAN the partner's measured connection in the join list's
            // words. The newest chat lines move up a row so none is covered.
            std::u16string last = s.status.empty() ? u"" : notice->wtext;
            if (connection->lan() && paired && (s.status.empty() || s.status.starts_with("Connection:")))
                last = LanConnectionLine(s.pingMs);
            if (!last.empty()) {
                const size_t first = twoLines ? 1 : 0, rows = chatLines.size() - 1 - first;
                for (size_t i = 0; i < rows; ++i)
                    chatLines[first + i]->wtext = ChatLine(s.chat[s.chat.size() - rows + i]);
                chatLines.back()->wtext = std::move(last);
            }
            menu->legendText[2] = CalcStrID(paired ? "menu.Globals.BootPlayer" :
                                                     "menu.XBoxLive.General.MyLiveMenu.FriendsList");
            if ((paired && s.hosting) || (!paired && !adhoc)) {
                menu->legendOn |= 4;
                menu->legend[2] = stageKick;
                // The native transcript can occupy the PAL kick legend row.
                if (!chatLines.back()->wtext.empty()) menu->legend[2].y = stageSelect.y;
            }
            break;
        }
        }
        for (size_t i = count; i < rows.size(); ++i) {
            rows[i]->enabled = false;
            rows[i]->hidden = true;
            rows[i]->action = {};
        }
        if (!s.busy && (resetFocus || !menu->Focus() || !menu->Focus()->enabled)) {
            if (logon) menu->SetFocusControl(known && chooseAccount ? chooseAccount : menu->FindControl(menu->defaultControl));
            else if (lobby) menu->SetFocusControl(lobbyFocus);
            else if (staging) menu->SetFocusControl(stageOptions);
            else if (hosting) {
                // With no chapters, Deploy is disabled and LAN / ad hoc also hide the privacy selector.
                if (hostFocus->enabled) menu->SetFocusControl(hostFocus);
                else if (access->enabled) menu->SetFocusControl(access);
                else menu->SetFocusControl(menu->FindControl(CalcStrCRC("ChapterButton")));
            } else for (auto* b : rows) if (b->enabled) {
                menu->SetFocusControl(b);
                break;
            }
            resetFocus = false;
        }
        if (staging) layoutTranscript();
    }
};

// The Accounts page (the port's own): the accounts this device knows, the one used last on top; A signs in with one,
// X takes it off the device. Below them another account of the player's, a new one, and whether the last one signs in
// by itself. In the account page's own art, row by row.
struct AccountsPage final : CUIControl {
    static constexpr size_t most = fsw::warriorspy::AccountStore::most;
    OnlinePanel& panel;
    std::array<Choice*, most> accounts{};
    std::array<Choice*, 3> actions{};  // Add an account, New account, Sign in automatically
    CUIStaticControl* line = nullptr;
    size_t shown = most + 1;

    explicit AccountsPage(OnlinePanel& owner) : CUIControl(0), panel(owner) {}
    std::unique_ptr<CUIControl> Clone() const override { return {}; }

    static std::vector<fsw::warriorspy::StoredAccount> List() {
        return fsw::warriorspy::accountStore().list(fsw::warriorspy::host);
    }
    // Every choice leaves this page first: what follows belongs to the account page below it.
    void choose(size_t row) {
        const auto list = List();
        if (row >= list.size()) return;
        const auto account = list[row];
        auto& below = panel;
        const auto now = SignIn::get().view();
        Back();
        if (now.phase == SignIn::Phase::Online && now.account == account.id) return;
        if (!SignIn::get().choose(account.id)) below.askPassword(account.nick);
    }
    void remove(size_t row) {
        const auto list = List();
        if (row >= list.size()) return;
        UIMessageBox(0, CalcStrCRC("menu.port.accounts.ConfirmRemove"), 0x4c, [this, id = list[row].id] {
            SignIn::get().remove(id);
            if (List().empty()) Back();
        });
        if (auto* text = MenuManager()->GetCurrMenu()->FindControl(CalcStrCRC("TheText")))
            text->SetPropertyW(CalcStrCRC("Text"),
                               PortText("menu.port.accounts.ConfirmRemove", Wide(list[row].nick)).c_str());
    }
    void arrange(size_t count) {
        shown = count;
        const size_t rows = count + actions.size();
        constexpr float top = .29f, bottom = .74f, gap = .015f;
        const float step = std::min(.08f, (bottom - top - gap) / float(rows));
        std::vector<Choice*> order(accounts.begin(), accounts.begin() + ptrdiff_t(count));
        order.insert(order.end(), actions.begin(), actions.end());
        for (size_t i = 0; i < rows; ++i) {
            auto* b = order[i];
            b->height = std::min(b->height, step * .94f * kScreenH);
            b->yPos = top + step * float(i) + (i < count ? 0 : gap);
            b->SetPos(b->xPos, b->yPos);
            b->upControl = order[(i + rows - 1) % rows]->crc;
            b->downControl = order[(i + 1) % rows]->crc;
        }
        for (size_t i = 0; i < most; ++i) {
            accounts[i]->hidden = i >= count;
            accounts[i]->enabled = i < count;
        }
        if (!menu->Focus() || menu->Focus()->hidden) menu->SetFocusControl(order.front());
    }
    void Update(uint32_t) override {
        const auto list = List();
        const size_t count = std::min(list.size(), most);
        const auto now = SignIn::get().view();
        using Phase = SignIn::Phase;
        size_t focused = most;
        for (size_t i = 0; i < count; ++i) {
            const auto& a = list[i];
            const bool current = now.account == a.id;
            const char* state = current && now.phase == Phase::Online ? "menu.port.accounts.SignedIn"
                              : a.key.empty() ? "menu.port.accounts.NeedsPassword"
                              : i == 0 ? "menu.port.accounts.LastUsed" : nullptr;
            accounts[i]->caption = Wide(a.nick) + (state ? u"   (" + PortText(state) + u")" : u"");
            if (menu->Focus() == accounts[i]) focused = i;
        }
        actions[0]->caption = PortText("menu.port.accounts.Add");
        actions[1]->caption = PortText("menu.port.accounts.New");
        actions[2]->caption = PortText(fsw::warriorspy::accountStore().automatic() ? "menu.port.accounts.AutomaticOn"
                                                                                   : "menu.port.accounts.AutomaticOff");
        if (count != shown) arrange(count);
        line->wtext = SignInLine(now);
        if (focused < most) menu->legendOn |= 4;
        else menu->legendOn &= uint8_t(~4);
    }
};

void OnlinePanel::accounts() {
    if (const auto s = session.read(); s.busy && !s.quiet) return;
    if (AccountsPage::List().empty() || !chooseAccount) return signIn();
    Page page("WarriorSpyAccounts", *chooseAccount);
    std::copy(std::begin(menu->legend), std::end(menu->legend), std::begin(page.menu->legend));
    page.menu->legendText[2] = CalcStrID("menu.port.accounts.Remove");
    // The account page's heading and logo.
    for (auto* c : logonControls) {
        if (dynamic_cast<CUIButton*>(c)) continue;
        auto copy = c->Clone();
        if (!copy) continue;
        copy->menu = page.menu.get();
        copy->hidden = false;
        if (auto* title = dynamic_cast<CUIStaticControl*>(copy.get()); title && c->crc == CalcStrCRC("Header")) {
            title->textCRC = 0;
            title->text.clear();
            title->wtext = PortText("menu.port.accounts.Header");
        }
        page.menu->controls.emplace_back(c->crc, std::move(copy));
    }
    auto driver = std::make_unique<AccountsPage>(*this);
    auto* accounts = driver.get();
    auto row = [&](Action action) {
        auto button = std::make_unique<Choice>(*chooseAccount);
        auto* entry = button.get();
        entry->menu = page.menu.get();
        entry->crc = CalcStrCRC(("Account" + std::to_string(page.menu->controls.size())).c_str());
        entry->hidden = false;
        entry->enabled = true;
        entry->textCRC = 0;
        entry->action = std::move(action);
        page.menu->controls.emplace_back(entry->crc, std::move(button));
        return entry;
    };
    for (size_t i = 0; i < AccountsPage::most; ++i) {
        accounts->accounts[i] = row([accounts, i] { accounts->choose(i); });
        accounts->accounts[i]->cbX = {true, [accounts, i] { accounts->remove(i); }};
    }
    accounts->actions[0] = row([this] {
        auto* below = this;
        Back();
        below->signIn();
    });
    accounts->actions[1] = row([this] {
        auto* below = this;
        Back();
        below->nick.clear();
        below->password.clear();
        below->createAccount();
    });
    accounts->actions[2] = row([] {
        auto& store = fsw::warriorspy::accountStore();
        store.setAutomatic(!store.automatic());
    });
    accounts->line = page.line(u"", .78f);
    page.add(std::move(driver), 0, 0);
    AddNewsTicker(*page.menu, fsw::warriorspy::SharedNewsFeed());
    accounts->Update(0);
    page.menu->defaultControl = accounts->accounts[0]->crc;
    page.menu->SetFocusControl(accounts->accounts[0]);
    MenuManager()->LaunchMenu(page.menu->Crc(), 0, 0, 1, page.menu);
}
}

// Once a frame, in the menus and in the missions: the connection signs in, comes back and shows friends what the
// player does (while an online page is open, it does that).
void TickOnline() {
    static const bool once = (friends::SetBackend(&friendsService), true);
    (void)once;
    auto& service = SignIn::get();
    const auto local = localSession.lock();
    service.hold(local && !local->lan());
    service.tick();
    const auto session = service.current();
    if (!session || panels || fsw::coop::Active()) return;
    const bool mission = !CSettings::Get()->inShell;
    session->setPresence({mission, mission ? int32_t(CSettings::Get()->levelCRC) : 0, false, OnlinePanel::Visible()});
}

// PC omits the status columns and Xbox inserts a service-specific
// button. Use the PAL PauseMenu controls and navigation on both.
std::shared_ptr<CUIMenu> OnlinePauseLayout() {
    if (ZeroFile::FindMemFile("GSUserMenu.csv")) return {};
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC("PauseMenu"));
    menu->startFunction = menu->backFunction = CalcStrCRC("EXIT_PAUSEMENU");
    menu->updateFunction = CalcStrCRC("UPDATE_PAUSEMENU");
    PauseStatus(*menu, false);
    static constexpr LaunchAction buttons[] = {
        {"ResumeButton", "DEPLOYPAUSE", u""},
        {"OptionsButton", "LOAD_OPTIONSMENU", u""},
        {"RedeployButton", "SETUP_REDEPLOY_MENU", u""},
        {"ReplayButton", "NAME_REPLAY", u""},
        {"RetreatButton", "CONFIRM_QUIT", u""},
    };
    LaunchButtons(*menu, buttons, .35f, .08f, .4f, 0xffaaaaaa);
    auto label = [&](const char* id, const char* key) {
        menu->FindControl(CalcStrCRC(id))->SetProperty(CalcStrCRC("Text"), int(CalcStrCRC(key)));
    };
    label("ResumeButton", "menu.InGame.PauseMenu.ResumeGame");
    label("OptionsButton", "menu.InGame.PauseMenu.Options");
    label("RedeployButton", "menu.InGame.PauseMenu.Redeploy");
    label("RetreatButton", "menu.InGame.PauseMenu.Retreat");
    return menu;
}

void OpenOnlineAccount(const CUIFunctionalButton& style, bool adhoc, bool lan) {
    // ConfirmedLoadLiveMenus 0x1c5670 opens the account menu when offline.
    // Port: the system's network check first (the PS2's network configuration screens are cut; a Vita without Wi-Fi
    // gets the system's advice instead of a failed sign-in). Ad hoc needs no access point: the system's own ad hoc
    // connection dialog runs when the session starts.
    if (!adhoc && !fsw::warriorspy::net::connected()) {  // (LAN: the same check)
        UIMessageBox(0, 0, 1);
        if (auto* line = MenuManager()->GetCurrMenu()->FindControl(CalcStrCRC("TheText")))
            line->SetPropertyW(CalcStrCRC("Text"), fsw::warriorspy::net::unavailableText);
        return;
    }
    Page page("LogonLiveMenu", style);
    auto panel = std::make_unique<OnlinePanel>(returning ? nullptr : lan ? LanSession() :
                                               adhoc ? AdhocSession() : SignIn::get().session());
    auto* driver = panel.get();
    if (!ZeroFile::FindMemFile("GSUserMenu.csv") || !ZeroFile::FindMemFile("LogonLiveMenu.csv") ||
        !page.menu->ReadCSVFile("LogonLiveMenu.csv")) {
        page.menu->SetFocusControl(nullptr);
        page.menu->controls.clear();
        AccountLayout(*page.menu);
    }
    driver->bindLogon(*page.menu);
    driver->bindLobby(*page.menu);
    driver->bindHost(*page.menu);
    driver->bindStaging(page);
    page.menu->backFunction = CalcStrCRC("ONLINE_BACK");
    driver->heading = page.line(lan ? fsw::menutext::Tr(u"LAN") : driver->adhoc ? fsw::menutext::Tr(u"Ad Hoc") :
                                u"WarriorSpy", 0.15f);
    driver->detail = page.line(u"", 0.22f);
    driver->notice = page.line(u"", 0.74f);
    // WarriorSpy transcript. PAL UpdatePauseMenu (0x1ca2c0) shows
    // teammate and voice state but has no text chat control.
    for (size_t i = 0; i < driver->chatLines.size(); ++i)
        driver->chatLines[i] = page.line(u"", 0);
    for (int i = 0; i < 5; ++i)
        driver->rows.push_back(page.button(u"", {}, 0.31f + float(i) * 0.085f, 0.5f, 0.65f));
    page.add(std::move(panel), 0, 0);
    // The WarriorSpy server's news along the top edge (LAN and ad hoc have no server).
    if (!driver->adhoc) AddNewsTicker(*page.menu, fsw::warriorspy::SharedNewsFeed());
    if (!driver->adhoc) SignIn::get().hurry();
    driver->startAdhoc();
    driver->Update(0);
    page.launch();
}

void LeaveRoom() {
    if (returning) returning->leaveRoom();
}

void ResumeLobby() {
    // A session refused at the load barrier (another game version or other content): say why over the lobby.
    const char* refusal = fsw::coop::TakeRefusal();
    auto explain = [refusal] { if (refusal) UIMessageBox(0, CalcStrCRC(refusal), 1); };
    if (!returning) return explain();
    CSettings::Get()->soloFlag = true;
    LeaveRoom();
    if (auto* menu = MenuManager()->GetCurrMenu())
        for (auto& [id, c] : menu->controls)
            if (auto* button = dynamic_cast<CUIFunctionalButton*>(c.get());
                button && button->function == CalcStrCRC("LOAD_LIVEMENUS")) {
                OpenMultiplayer(*button);
                OpenOnlineAccount(*button);
                return explain();
            }
    explain();
    returning.reset();
    returningNick.clear();
}

void CancelOnline() {
    if (auto* menu = MenuManager()->GetCurrMenu())
        for (auto& [id, c] : menu->controls)
            if (auto* panel = dynamic_cast<OnlinePanel*>(c.get())) {
                panel->back();
                return;
            }
}

// The account sign-in editors (GSUserMenu, GSPWDMenu) for requests outside the online menus (cross-save).
void PromptAccount(std::function<void(std::string, std::string)> done) {
    AccountEdit("GSUserMenu", kNameCapacity, false, Letters::Typed, [done = std::move(done)](std::string nick) mutable {
        if (nick.empty()) return;
        AccountEdit("GSPWDMenu", kAccountPasswordCapacity, true, Letters::Typed, [done = std::move(done), nick](std::string password) {
            if (!password.empty()) done(nick, std::move(password));
        });
    });
}
}
