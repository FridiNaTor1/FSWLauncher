#include "import/menu_pages.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>

#include "import/menu.h"
#include "interface/crc.h"

namespace fswth::import {
namespace {
using C = MenuControl;
using List = std::vector<MenuControl>;

constexpr const char *kTitleFont = "BookAntiguaBold12", *kEntryFont = "MyriadWebBold12";
constexpr float kMiddle = 320, kTitleY = 69, kEntriesY = 330, kMessageWidth = 420;
constexpr uint32_t kQuiet = 0x8cffffff, kHalf = 0xc8ffffff;  // an entry that is not selected; a message
constexpr uint32_t kState = 0x260;                           // selectable, drag select, place to be worked out
enum Side : uint8_t { kCentre, kLeft, kRight };              // horizontal; vertical: centre, top, bottom

// Names without a word: only their numbers are in the files
constexpr uint32_t kEntries = 0x3032c630, kBackdrop = 0x9b82b517, kLegends = 0x5b2590f8, kNetworkCable = 0x30b1db89, kNoPlayers = 0x1f83cf6c, kRecentPlayers = 0x9a3ebcce,
    kStartLogo = 0x8bd0bd9f, kListBox = 0x751a0b1f, kScrollBar = 0x19fda771, kScrollBarQuiet = 0xbaf7793e, kArrowUp = 0xf1aaf351, kArrowDown = 0x7641fc59,
    kArrowLeft = 0xf6c73a93, kArrowRight = 0x3d6ccc38, kProfiles = 0xa6e7e372, kEntryText = 0x7faff5ae, kCampaignEntry = 0x504e595,
    kBoardEntry = 0xcb5fd812, kGameEntry = 0x69881f93, kGameLock = 0x70b3be8b, kGamePlayers = 0x107867d0, kGameText = 0xeb6de4e6,
    kLobbyPlayer = 0x7d1c314e, kMedalBox = 0x45b75299, kMedalText = 0xb09e9a9a, kRibbonColour = 0xbf33f9b1, kMedalMission = 0xc70c8528, kFeedback = 0xade37441,
    kPageBefore = 0xbc3b837a, kPageAfter = 0xb178a5a3;

uint32_t Name(const char* s) { return s ? CalcLowerCRC(s) : C::kNone; }
uint32_t Key(const std::string& s) { return CalcStrCRC(s.c_str()); }

C Make(C::Type type, uint32_t name, float x = 0, float y = 0, Side h = kLeft, Side v = kLeft) {
    C c;
    c.type = type;
    for (size_t i = 0; i < 4; ++i) c.matrix[i * 5] = 1;
    c.matrix[12] = x, c.matrix[13] = y;
    constexpr const char* kTypes[] = {"control", "text", "image", "menu", "", "MenuItemList", "variable", "", "", "", "", "", ""};
    c.typeName = type == C::TextEntry ? 0xfc1b3d51 : Name(kTypes[type]), c.name = name;
    c.color = 0xffffffff;
    c.visibleCallback = c.updateCallback = c.renderCallback = C::kNone;
    c.backMenu = c.nextMenu = c.enterCallback = C::kNone;
    c.flags = kState;
    c.horizJustification = h, c.vertJustification = v;
    return c;
}
C With(C c, List children) {
    for (C& k : children) c.children.push_back(std::move(k));
    return c;
}
C Sized(C c, float w, float h) { return c.width = w, c.height = h, c; }
C Tinted(C c, uint32_t color) { return c.color = color, c; }
C Updated(C c, const char* update) { return c.updateCallback = Name(update), c; }
C Shown(C c, const char* when, uint8_t flag = 1) { return c.visibleCallback = Name(when), c.visibleFlag = flag, c; }

C Text(uint32_t name, float x, float y, const std::string& key, const char* font = kEntryFont, Side h = kCentre, Side v = kCentre) {
    C c = Tinted(Make(C::StaticText, name, x, y, h, v), kQuiet);
    c.font = font, c.textKey = Key(key), c.maxPixelsOnALine = 50;
    return c;
}
C Wrapped(C c, int width) { return c.textFlags = 2, c.maxPixelsOnALine = width, c; }
C Variable(uint32_t name, float x, float y, const char* data, const char* font, Side h = kCentre, Side v = kCentre) {
    C c = Make(C::VariableText, name, x, y, h, v);
    c.font = font, c.textKey = 0, c.dataType = 2, c.dataKey = Name(data), c.maxPixelsOnALine = 50;
    return c;
}
C Image(uint32_t name, float x, float y, float w, float h, const char* texture, Side sideways = kCentre, Side v = kCentre) {
    C c = Sized(Make(C::Image, name, x, y, sideways, v), w, h);
    c.texture = texture, c.useDimensions = true;
    return c;
}
C Group(uint32_t name, float x, float y, List children, Side h = kCentre) { return With(Make(C::Control, name, x, y, h, kCentre), std::move(children)); }
C Entries(float x, float y, int inColumn, bool own, float down, List children) {
    C c = With(Make(C::MenuItemList, kEntries, x, y, kCentre, kCentre), std::move(children));
    c.itemsInColumn = inColumn, c.useItemPlacementForScroll = own, c.childOffset = down;
    return c;
}

// A page with its background and, near the top, the title
C Page(uint32_t name, const std::string& title, List onBackground = {}, List more = {}) {
    C back = Image(Name("background"), 0, 0, 640, 480, "SHL_BACKGROUND", kLeft, kLeft);
    if (!title.empty()) back.children.push_back(Tinted(Text(Name("heading"), kMiddle, kTitleY, title, kTitleFont), 0xffffffff));
    C page = Sized(Make(C::Menu, name), 640, 480);
    page.backMenu = Name("DONOTHING");
    page.children.push_back(With(std::move(back), std::move(onBackground)));
    return With(std::move(page), std::move(more));
}
// One sentence where the entries are
C Message(uint32_t name, const std::string& key) {
    return Page(name, "", {Tinted(Wrapped(Text(Name("heading"), kMiddle, kEntriesY, key, kTitleFont), int(kMessageWidth)), kHalf)});
}
C MessageOf(uint32_t name, const char* data) {
    return Page(name, "", {Tinted(Wrapped(Variable(Name("heading"), kMiddle, kEntriesY, data, kTitleFont), int(kMessageWidth)), kHalf)});
}

// ---- The parts of the options

C CheckBox(const char* update, const char* checked, float x) {
    constexpr float kSize = 20;
    return Updated(Group(Name("Toggle"), x, 0, {
        Shown(Image(0xe0593e9e, 0, 0, kSize, kSize, "SHL_CHECKBOX_OUTLINE_SELECTED", kLeft), "CheckBoxSelectedVisible"),
        Shown(Image(Name("Checkbox"), 0, 0, kSize, kSize, "SHL_CHECKBOX_OUTLINE", kLeft), "CheckBoxUnSelectedVisible"),
        Shown(Image(Name("CHECK"), 0, 0, kSize, kSize, "SHL_CHECKBOX_CHECK", kLeft), checked),
    }, kLeft), update);
}
C Slider(const char* update, float x) {
    const auto part = [](uint32_t name, float w, const char* texture, const char* when, Side side) {
        return Shown(Image(name, 0, 0, w, 16, texture, side), when);
    };
    return Group(Name("slider"), x, 0, {
        Group(Name("background"), 0, 0, {part(0xa8177fbe, 128, "SHL_Slider_Selected", "SelectedSoundVisible", kLeft),
                                         part(0xcbc1a339, 128, "SHL_Slider", "UnSelectedSoundVisible", kLeft)}),
        Updated(Group(Name("cursor"), 0, 0, {part(0x128323b2, 8, "SHL_Slider_Cursor_Selected", "SelectedSoundVisible", kCentre),
                                             part(0x65b944fc, 8, "SHL_Slider_Cursor", "UnSelectedSoundVisible", kCentre)}), update),
    });
}
// The label ends at the gap, the value begins behind it
C Option(uint32_t name, float x, float y, const std::string& label, float labelX, C value) {
    C text = Text(Name("text"), labelX, 0, label, kTitleFont, kRight);
    text.textFlags = 4;  // not underlined
    return Group(name, x, y, {std::move(text), std::move(value)});
}
C Option(const char* name, float x, float y, const std::string& label, float labelX, C value) {
    return Option(Name(name), x, y, label, labelX, std::move(value));
}

const std::string kGeneral = "ui.general.options.", kShell = "ui.shell.", kPause = "ui.ingameshell.pausemenu.";

C VideoOptions() {
    const std::string key = kGeneral + "videooptions.";
    return Page(Name("VideoOptionsUI"), key + "heading", {}, {Entries(kMiddle, kEntriesY, 3, false, 30, {
        Option("Brightness", 0, 0, key + "brightness", -20, Slider("BrightnessSliderUpdate", 20)),
        Option("subtitles", 0, 0, key + "subtitles", -20, CheckBox("SubTitlesUpdate", "SubTitleVisible", 20)),
        Shown(Option("GORE", 0, 0, key + "gore", -20, CheckBox("GoreUpdate", "GoreVisible", 20)), "GoreOptionVisible"),
    })});
}
C AudioOptions() {
    const std::string key = kGeneral + "audiooptions.";
    constexpr float kColumn = 134, kRow = 25;
    const auto volume = [&](const char* name, float x, int row, const char* label, const char* update) {
        return Option(name, x, kRow * float(row), key + label, 0, Slider(update, 8));
    };
    return Page(Name("AudioOptionsUI"), key + "heading", {}, {Entries(291, kEntriesY, 3, false, 0, {
        volume("sound", -kColumn, 0, "soundfx", "SoundSliderUpdate"), volume("music", -kColumn, 1, "music", "MusicSliderUpdate"),
        Shown(Option("PROFANITY", -kColumn, kRow * 2, key + "profanity", 0, CheckBox("ProfanityUpdate", "ProfanityVisible", 11)), "ProfanityOptionVisible"),
        volume("voice", kColumn, 0, "voice", "VoiceSliderUpdate"), volume("Movies", kColumn, 1, "movies", "MoviesSliderUpdate"),
    })});
}
C ControllerOptions() {
    const std::string key = kGeneral + "controlleroptions.";
    const auto way = [&](const char* name, const char* label, const char* when) { return Shown(Text(Name(name), 0, 0, key + label), when); };
    return Page(Name("ControllerOptionsUI"), key + "heading", {}, {Entries(kMiddle, kEntriesY, 1, false, 25, {
        Group(Name("CONTROLLERSETUP"), 0, 0, {Text(Name("text"), 0, 0, key + "setup")}),
        Option(0x3def150f, 0, 0, key + "vibrate", 25, CheckBox("VibrateUpdate", "VibrateVisible", 40)),
        Option(0x32dcccbd, 0, 0, key + "cts", 0, Updated(Group(Name("Toggle"), 120, 0, {
            Image(Name("left"), -120, 0, 20, 20, "SHL_SELECTOR_TriangleLeft", kLeft),
            Image(Name("right"), 100, 0, 20, 20, "SHL_SELECTOR_TriangleRIGHT", kLeft),
            way("selectcentered", "selectcentered", "CTSVisible"), way("Toggle", "toggleab", "ToggleABVisible"),
        }), "ToggleABUpdate")),
    })});
}
C ControllerSetUp() {
    const std::string key = kGeneral + "controlleroptions.";
    List parts = {Image(Name("overlay"), kMiddle, 190, 640, 218, "SHL_LISTBOX_BACKGROUND")};
    C pad = Image(Name("controller"), kMiddle, 185, 256, 256, "SHL_XboxController");
    pad.useDimensions = false;
    parts.push_back(std::move(pad));
    // What each button does, around the picture: on its right from there on, on its left up to there
    constexpr struct { const char* button; float x, y; } kHelp[] = {
        {"ahelp", 444, 165}, {"bhelp", 444, 148}, {"xhelp", 444, 111}, {"yhelp", 444, 131}, {"blackhelp", 444, 181}, {"whitehelp", 444, 199},
        {"rhelp", 444, 81}, {"ranaloghelp", 444, 276}, {"lhelp", 189, 80}, {"lanaloghelp", 189, 127}, {"backhelp", 189, 172},
        {"starthelp", 189, 189}, {"dpadhelp", 328, 283},
    };
    for (const auto& h : kHelp) {
        C text = Text(Name(h.button), h.x, h.y, key + h.button, kTitleFont, h.x < 400 ? kRight : kLeft, kLeft);
        parts.push_back(h.y == 127 ? Wrapped(std::move(text), 136) : std::move(text));
    }
    C jewel = Shown(Image(Name("jewel"), 289, 122, 64, 64, "SHL_XBOXController2", kLeft, kLeft), "AsianJewelVisible");
    jewel.useDimensions = false;
    parts.push_back(std::move(jewel));
    return Page(Name("ControllerSetUpUI"), key + "setup", std::move(parts));
}

// ---- Pages with entries

C Words(const char* name, float x, float y, const std::string& key) { return Text(Name(name), x, y, key); }
C Item(const char* name, float x, float y, const std::string& key) { return Group(Name(name), x, y, {Words("text", 0, 0, key)}); }

C MainMenu() {
    const std::string key = kShell + "mainmenu.";
    C entries = Entries(kMiddle, kEntriesY, 3, true, 0, {
        Text(0x4f91c6a8, -115, 0, key + "singleplayercampaign"), Words("options", -115, 25, key + "options"),
        Words("BONUS", -115, 50, key + "bonusmaterial"), Words("multiplayer", 115, 0, key + "multiplayer"),
        Words("profiles", 115, 25, key + "profiles"), Shown(Words("BATTLEDRILLS", 115, 50, key + "battledrills"), "XboxVisible"),
        Shown(Words("quit", 115, 50, kPause + "quit"), "PCVisible"),
    });
    entries.name = Name("BATTLEDRILLS");
    return Page(Name("MainMenuUI"), key + "heading", {}, {std::move(entries)});
}
C Options() {
    return Page(Name("OptionsUI"), kGeneral + "options", {}, {Entries(kMiddle, kEntriesY, 3, false, 25, {
        Words("audio", 0, 0, kGeneral + "audio"), Words("video", 0, 0, kGeneral + "video"), Words("controls", 0, 0, kGeneral + "controller"),
    })});
}
C OnlineMenu() {
    const std::string key = kShell + "xbox.mainmenu.";
    constexpr float kColumn = 110, kUp = -100;  // four rows of 25 up again
    const auto quick = [&](uint32_t name, const char* label) { return Group(name, -kColumn, 0, {Words("text", 0, 0, key + label)}); };
    return Page(Name("MPMainMenuUI"), key + "heading", {}, {Entries(kMiddle, kEntriesY, 4, true, 25, {
        quick(0x28e5e7ee, "vquickmatch"), quick(0x90faa79a, "cquickmatch"), quick(Name("OPTIMATCH"), "optimatch"), quick(0xc427fe75, "creatematch"),
        Item("options", kColumn, kUp, key + "options"), Item("LEADERBOARDS", kColumn, kUp, kShell + "leaderboards.heading"),
        Item("DOWNLOADABLECONTENT", kColumn, kUp, key + "downloadablecontent"),
    })});
}
C OnlineOptions() {
    const std::string key = kShell + "xboptions.";
    const auto entry = [](C text) { return text.horizJustification = kRight, text; };
    const auto option = [&](uint32_t name, uint32_t update, const char* label, const char* checked) {
        C box = CheckBox(nullptr, checked, 26);
        for (C& k : box.children)
            if (k.visibleCallback != Name(checked)) k.visibleCallback = C::kNone, k.visibleFlag = k.name == Name("Checkbox") ? 0 : 2;
        C c = Group(name, 0, 0, {entry(Words("text", 0, 0, key + label)), std::move(box)});
        return c.updateCallback = update, c;
    };
    return Page(Name("MPOptionsUI"), key + "heading", {}, {Entries(360, kEntriesY, 3, false, 20, {
        entry(Text(kRecentPlayers, 0, 0, kShell + "recentplayerslist.heading")), entry(Words("SignOut", 0, 0, kShell + "xbox.mainmenu.signout")),
        option(0xe0b2bb39, 0xb7de6727, "appearoffline", "AppearOfflineVisible"), option(0x276c1adc, 0xcf73213f, "usespeakers", "UseSpeakersVisible"),
    })});
}
C PauseMenu() {
    C page = Page(Name("PauseMenuUI"), "", {}, {
        Tinted(Text(Name("heading"), kMiddle, kTitleY, kPause + "heading", kTitleFont), 0xffffffff),
        Entries(kMiddle, kEntriesY, 2, true, 0, {
            Words("resume", -110, 0, kPause + "resume"), Words("SaveReplay", -110, 25, kPause + "savereplay"),
            Words("options", 110, 0, kGeneral + "options"), Words("quit", 110, 25, kPause + "quit"),
            Shown(Words("save", 238, 0, kPause + "save"), "IsDebug"),
        }),
    });
    page.children.erase(page.children.begin());  // the game is seen behind it
    page.backMenu = Name("CLEAR_STACK");
    return Updated(std::move(page), "PauseMenuUpdate");
}
C LobbyInMission() {
    constexpr float kColumn = 115;
    C page = Updated(Page(Name("MPInGameLobbyUI"), kShell + "mpgamelobby.heading", {}, {Entries(kMiddle, kEntriesY, 3, true, 0, {
        Words("resume", -kColumn, 0, kPause + "resume"), Words("Save Replay", -kColumn, 25, kPause + "savereplay"),
        Shown(Text(0x3a487aa, -kColumn, 50, kShell + "recentplayerslist.heading"), "GameLobbyFriendsVisible"),
        Words("quit", kColumn, 0, kPause + "quit"), Words("options", kColumn, 25, kGeneral + "options"),
        Shown(Words("MATCHSETTINGS", kColumn, 50, kShell + "mpcreatematchsettings.heading"), "VersusVisible"),
    })}), "MPInGameLobbyUpdate");
    page.children[0].color = 0x64ffffff;
    return page;
}

// ---- Pages where a name is made from letters

struct NamePage {
    const char* page;
    std::string title, question;
    const char *data, *update, *enter;
    int length;
};
C NameEntry(const NamePage& p) {
    C entry = Tinted(Sized(Make(C::TextEntry, Name("letters"), kMiddle, 350, kCentre, kCentre), 385, 88), kQuiet);
    entry.dataKey = Name(p.data), entry.enterCallback = Name(p.enter), entry.dataLength = p.length, entry.columns = 12;
    entry.font = kEntryFont, entry.texture = entry.texture2 = "SHL_BACKGROUND";
    const std::string_view box = "SHL_LISTBOX_BACKGROUND";
    return Page(Name(p.page), p.title, {
        Image(Name("band"), kMiddle, 300, 640, 56, box.data(), kCentre, kRight),
        Text(Name("question"), kMiddle, 286, p.question, kTitleFont),
        Image(Name("box"), kMiddle, 252, p.length > 16 ? 500 : 300, 20, box.data(), kCentre, kLeft),
        Variable(Name(p.data), kMiddle, 252, p.data, kTitleFont, kCentre, kLeft),
    }, {Entries(0, 10, 0, false, 0, {Updated(std::move(entry), p.update)})});
}

C StartMenu() {
    C logo = Image(Name("image"), kMiddle, 190, 512, 128, "SHL_STARTMENU_LOGO");
    logo.useDimensions = false;
    C start = Tinted(Text(Name("start"), kMiddle, 325, kShell + "startmenu.pressstart"), 0xffffffff);
    start.textFlags = 1;
    C waiting = Shown(Updated(Variable(Name("waiting"), kMiddle, 325, "CacheLoadingEllipsis", "BookAntiguaBold14", kCentre, kLeft), "CacheLoadingUpdate"),
        "CacheLoadingVisible");
    C page = Page(Name("XBStartMenuUI"), "", {std::move(logo), std::move(waiting)},
        {Entries(0, 0, 3, false, 0, {Shown(std::move(start), "StartButtonVisible")})});
    return page.renderCallback = Name("StartMenuRender"), page;
}
C Login() {
    C page = Updated(Message(Name("XBSilentLoginUI"), kShell + "xbox.silentlogin.heading"), "LoginUpdate");
    return page.renderCallback = Name("LoginRender"), page;
}

// ---- What is changed in the pages that stay

// ---- The pages all machines have: what they place or call differently is put right in all of them

bool Is(const C& c, uint32_t name) { return c.name == name; }
C* Child(C* in, uint32_t name) {
    if (!in) return nullptr;
    const auto found = std::ranges::find(in->children, name, &C::name);
    return found == in->children.end() ? nullptr : &*found;
}
void EveryControl(C& c, auto&& call) {
    call(c);
    for (C& k : c.children) EveryControl(k, call);
}

// Legends of the buttons and the other machines' own controls go: the port has its legend, and its own settings
void Clean(C& page) {
    std::erase_if(page.children, [](const C& k) { return k.font == "Console" || Is(k, kStartLogo); });
    for (C& k : page.children)
        if (Is(k, Name("background"))) std::erase_if(k.children, [](const C& t) { return t.font == "Console"; });
    page.matrix[12] = page.matrix[13] = 0, page.horizJustification = page.vertJustification = kLeft;
    if (page.visibleCallback == Name("PCVisible")) page.visibleCallback = C::kNone, page.visibleFlag = 0;
    EveryControl(page, [](C& c) {
        // What only the PC or only a console shows stays: the port answers as the PC (PCVisible, XboxVisible)
        std::erase_if(c.children, [](const C& k) { return Is(k, kBackdrop) || Is(k, kLegends); });
        // The lobby's {L} PLAYERS and BRIEFING {R} the PC shows nowhere: here they are a key's or a pad's as well
        if ((Is(c, kPageBefore) || Is(c, kPageAfter)) && c.visibleCallback == Name("XboxVisible")) c.visibleCallback = C::kNone, c.visibleFlag = 0;
        c.textFlags &= 0xf;
        c.flags = (c.flags & 0x61) | 0x200;  // the rest is worked out in every picture
        if (Is(c, Name("background")) && c.type == C::Image && c.width == 640 && c.height == 480)
            c.matrix[12] = c.matrix[13] = 0, c.horizJustification = c.vertJustification = kLeft;
        // The arrows can be clicked
        if (Is(c, kScrollBar))
            for (C& k : c.children) k.updateCallback = Name(Is(k, kArrowUp) ? "ScrollBarUpUpdate" : "ScrollBarDownUpdate");
        if (Is(c, kArrowLeft)) c.updateCallback = Name("SelectorLeftUpdate");
        if (Is(c, kArrowRight)) c.updateCallback = Name("SelectorRightUpdate");
    });
}

// A list's box with the bar at its right edge
void ListBox(C* page, float x, float width, float listX) {
    C* box = Child(Child(page, Name("background")), kListBox);
    if (!box) return;
    box->matrix[12] = x, box->width = width;
    for (C& bar : box->children) bar.matrix[12] = width, bar.horizJustification = kRight;
    if (C* list = Child(page, kEntries)) list->matrix[12] = listX;
}
// Entries that scroll are not chosen by moving the mouse over them
void NotByMouse(C* c) {
    if (c) EveryControl(*c, [](C& k) { k.flags &= ~0x40u; });
}

void Settle(MenuFile& file) {
    const auto page = [&](const char* name) -> C* {
        const auto found = std::ranges::find(file.menus, Name(name), &C::name);
        return found == file.menus.end() ? nullptr : &*found;
    };
    const auto x = [](C* c, float at) { if (c) c->matrix[12] = at; };
    ListBox(page("ProfileSelectionUI"), kMiddle, 300, kMiddle);
    ListBox(page("RestartUI"), 195, 290, 55);
    for (const char* name : {"MPLevelSelectionUI", "MPOptimatchLevelSelectionUI"}) ListBox(page(name), kMiddle, 320, 180);
    ListBox(page("LeaderBoardsCampaignSelectionUI"), 180, 260, 70);
    for (const char* name : {"ProfileSelectionUI", "RestartUI", "MPLevelSelectionUI", "MPOptimatchLevelSelectionUI", "MPGameLobbyBriefingUI"})
        if (C* p = page(name)) {
            NotByMouse(Child(p, kEntries)), NotByMouse(Child(p, kProfiles));
            NotByMouse(Child(p, kEntryText));
        }
    NotByMouse(Child(Child(page("LeaderBoardsDisplayListUI"), Name("background")), kBoardEntry));

    for (const char* name : {"MPLANGameUI", "MPOptimatchSelectionUI"}) {
        C* const entry = Child(page(name), kGameEntry);
        NotByMouse(entry);
        x(Child(entry, kGameLock), 20), x(Child(entry, kGamePlayers), 45), x(Child(entry, Name("Quality")), 90);
        x(Child(entry, Name("levelName")), 130), x(Child(entry, kGameText), 32);
        C* const heads = Child(page(name), Name("headings"));
        x(Child(heads, Name("PLAYERS")), 280), x(Child(heads, Name("Quality")), 340), x(Child(heads, Name("level")), 430);
        if (C* list = Child(page(name), kEntries)) list->itemsInColumn = 3, list->useItemPlacementForScroll = Name(name) == Name("MPLANGameUI");
    }
    for (C& p : file.menus)
        for (const char* lobby : {"MPGameLobbyUI", "MPGameLobbyFactionUI", "MPGameLobbySlotUI"})
            if (Is(p, Name(lobby))) EveryControl(p, [](C& c) {
                if (Is(c, Name("NAME")) || c.name == kLobbyPlayer)
                    EveryControl(c, [](C& t) { if (t.type == C::StaticText || t.type == C::VariableText) t.shadow = 1; });
            });
    if (C* map = Child(Child(page("MPGameLobbyUI"), Name("background")), Name("image"))) map->matrix[13] = 78;

    for (const char* name : {"ScoreOverviewUI", "ScorePerformanceUI", "ScoreMedalsUI"})
        if (C* image = Child(Child(page(name), Name("background")), Name("image"))) {
            image->color = 0x64ffffff;
            if (Name(name) == Name("ScoreOverviewUI")) x(Child(image, Name("RIBBONS")), 395);
        }
    if (C* medals = page("MedalsUI")) {
        C* const back = Child(medals, Name("background"));
        x(Child(back, Name("playerName")), 110);
        NotByMouse(Child(back, kMedalText));
        if (C* heading = Child(Child(back, kMedalBox), Name("heading"))) heading->matrix[12] = 0, heading->maxPixelsOnALine = 150;
        EveryControl(*medals, [](C& c) {
            if (Is(c, kRibbonColour)) c.color = 0xffc62127;
            if (Is(c, kMedalMission) || Is(c, 0xc3cd989f)) c.horizJustification = kCentre;
        });
    }
    for (const auto& [name, control] : {std::pair{"ObjectivesUI", "objective"}, std::pair{"ReportingUI", "report"}}) {
        C* const text = Child(page(name), Name(control));
        x(Child(text, Name("left")), -170), x(Child(text, Name("right")), 170);
        if (C* words = Child(text, kGameText); words && words->maxPixelsOnALine > 50) words->maxPixelsOnALine = 280;
    }
    if (C* heading = Child(Child(page("RestartOverwriteMsgUI"), Name("background")), Name("heading"))) heading->color = kHalf;
    // Texts and entries that are missing in one
    if (C* back = Child(page("ScoreOverviewUI"), Name("background"))) {
        const auto add = [&](uint32_t name, float at, const char* key, Side side) {
            if (!Child(back, name)) back->children.push_back(Tinted(Text(name, at, 400, std::string("ui.score.general.") + key, kEntryFont, side), 0xffffffff));
        };
        add(0x4755c56e, 550, "performanceright", kRight), add(0x4394d8d9, 90, "decorationsleft", kLeft);
    }
    if (C* list = Child(page("RecentPlayersActionUI"), kEntries); list && !Child(list, kFeedback))
        list->children.push_back(Group(kFeedback, 0, 0, {Text(Name("text"), 0, 20, kShell + "recentplayersaction.feedback")}));
    if (C* list = Child(page("MPChooseAccountsUI"), kEntries))
        std::erase_if(list->children, [&](const C& item) {
            return &item != &list->children[0] && std::ranges::any_of(item.children, [](const C& t) { return t.type == C::StaticText; });
        });
    if (C* back = Child(page("MPChooseAccountsUI"), Name("background")))
        std::erase_if(back->children, [](const C& t) { return t.type == C::StaticText && !Is(t, Name("heading")); });
    if (C* back = Child(page("CheatConfirmationUI"), Name("background")))
        for (C& text : back->children) text.matrix[13] = kEntriesY, text.color = kHalf;
    if (C* hint = page("HintUI")) {
        if (C* text = Child(hint, Name("HintText"))) text->matrix[13] = 55, text->shadow = 1;
        for (uint32_t picture : {0x3877d15u, 0xec45bccu, 0xa05467bu})
            if (C* c = Child(hint, picture)) c->matrix[13] = 64;
    }
}

C CampaignSelection() {
    const auto bar = [](uint32_t name, const char* up, const char* down) {
        const auto arrow = [&](uint32_t arrowName, float y, const char* texture, const char* visible, const char* update) {
            const C c = Image(arrowName, 0, y, 16, 16, texture, kLeft, kLeft);
            return visible ? Updated(Shown(c, visible), update) : Tinted(c, 0x64ffffff);
        };
        C c = Image(name, 300, 110, 16, 220, "SHL_LISTBOX_SCROLLBAR", kRight);
        return With(std::move(c), {arrow(kArrowUp, 0, "SHL_LISTBOX_TriangleUp", up, "ScrollBarUpUpdate"),
                                   arrow(kArrowDown, 204, "SHL_LISTBOX_TriangleDown", down, "ScrollBarDownUpdate")});
    };
    C name = Tinted(Variable(kEntryText, 0, 0, nullptr, kEntryFont), kQuiet);
    name.dataKey = 0x390e0f6d;  // the campaign's name; the page's code makes the entries from this one
    C page = Page(Name("CampaignSelectionUI"), kShell + "campaignselection.heading", {
        With(Image(kListBox, kMiddle, 80, 300, 220, "SHL_LISTBOX_BACKGROUND", kCentre, kLeft),
             {bar(kScrollBarQuiet, nullptr, nullptr), bar(kScrollBar, "SPCampaignUpVisible", "SPCampaignDownVisible")}),
        Shown(Group(kCampaignEntry, 0, 0, {std::move(name)}), "CampaignVisible", 2),
    }, {Updated(Entries(kMiddle, 110, 2, false, 25, {}), "CampaignSelectorUpdate")});
    return Updated(std::move(page), "CampaignSelectionUpdate");
}
}  // namespace

void StandardPages(MenuFile& file, bool mission) {
    std::erase_if(file.menus, [](const C& page) {  // the PC's settings; the port makes its own
        return page.name == Name("VideoOptionsAdvancedUI") || page.name == Name("VideoOptionsResolutionUI");
    });
    for (C& page : file.menus) Clean(page);
    Settle(file);
    const auto set = [&](C page) {
        const auto same = std::ranges::find(file.menus, page.name, &C::name);  // the PC has one of them twice
        if (same == file.menus.end()) return file.menus.push_back(std::move(page));
        file.menus.erase(std::remove_if(same + 1, file.menus.end(), [&](const C& other) { return other.name == page.name; }), file.menus.end());
        *same = std::move(page);
    };
    for (C (*page)() : {VideoOptions, AudioOptions, ControllerOptions, ControllerSetUp, Options}) set(page());
    set(Message(Name("XBDuplicateSignInUI"), "ui.general.xboxduplicatesignin.heading1"));
    set(Updated(MessageOf(Name("XBControllerLostUI"), "ControllerLost"), "ControllerLostUpdate"));
    set(Message(kNetworkCable, "ui.general.networkcablelost.heading1"));
    set(Message(Name("SaveDiskSpaceWarningUI"), kShell + "diskspacewarning.savewarning"));
    set(Message(Name("ReplayDiskSpaceWarningUI"), kShell + "diskspacewarning.replaywarning"));
    C ended = Message(kNoPlayers, kShell + "mpgameend.noplayers");
    ended.children[0].children[0].updateCallback = Name("MPGameEndUpdate");
    set(std::move(ended));
    if (mission) {
        const std::string replay = "ui.ingameshell.replay.";
        for (C (*page)() : {PauseMenu, LobbyInMission}) set(page());
        set(NameEntry({"ReplayNameSelectionUI", replay + "replayname.heading", replay + "replayname.heading1", "CurrentReplayName",
            "ReplayNameSelectorUpdate", "AddReplay", 16}));
        set(Message(Name("ReplayOverwriteConfirmUI"), replay + "overwrite.heading"));
        set(Updated(Message(Name("ReplaySavingUI"), replay + "saving.heading"), "ReplaySavingUpdate"));
        return;
    }
    for (C (*page)() : {StartMenu, Login, MainMenu, OnlineMenu, OnlineOptions, CampaignSelection}) set(page());
    set(Updated(NameEntry({"ProfileCreationUI", kShell + "profilecreate.heading1", kShell + "profilecreate.heading2", "CurrentProfile",
        "ProfileNameSelectorUpdate", "AddProfile", 15}), "NewProfileMenuUpdate"));
    set(NameEntry({"CheatsUI", kShell + "cheats.heading", kShell + "cheats.heading2", "CurrentCheat", "CheatCodeSelectorUpdate", "ApplyCheat", 32}));
    set(NameEntry({"MPGameNameCreateUI", kShell + "mpgamenamecreate.heading", kShell + "lancreateserver.heading1", "CreateMatchGameName",
        "MPGameNameSelectorUpdate", "SaveGameName", 32}));
    for (const char* page : {"XBDiskspaceWarningUI", "SaveSpaceWarningUI"}) set(MessageOf(Name(page), "DiskSpaceMsg"));
    set(MessageOf(Name("StartUpSpaceWarningUI"), "StartupSpaceMsg"));
    set(Message(Name("ProfileDiskSpaceWarningUI"), kShell + "diskspacewarning.profilewarning"));
    set(Message(Name("ReplayOverwriteMsgUI"), "ui.ingameshell.replay.overwrite.heading"));
    set(Updated(MessageOf(Name("DownloadedCamFileCorruptUI"), "DownloadedCamFileCorrupt"), "DownloadedCamFileCorruptUpdate"));
}
}  // namespace fswth::import
