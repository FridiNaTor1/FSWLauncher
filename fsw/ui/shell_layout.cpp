// PAL shell geometry, applied after importing the controls and before their
// Init messages. Preserve the installed actions, movies and text references.
#include "ui/ui_menu.h"
#include "ui/audio_menu.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "interface/crc.h"
#include "main/level.h"
#include "main/location.h"
#include "ui/online_menu.h"
#include "ui/controller_help.h"

namespace {
uint32_t id(const char* name) { return CalcStrCRC(name); }

void place(CUIControl& c, float x, float y, float w, float h = .07f) {
    c.xPos = x;
    c.yPos = y;
    c.SetPos(x, y);
    c.width = ui::ConvertWidth(w);
    c.height = ui::ConvertHeight(h);
    c.justify = ui::kJustifyCenter;
    c.fontScaleX = c.fontScaleY = 1;
}

void style(CUIButton& b) {
    b.font = id("OCRAEXT12");
    b.centerVert = 1;
    b.textVertOffset = 0;
    b.textColor = 0xffa5a5a5;
    b.textHighlightColor = 0xffffffff;
    b.image.Load("SHELL_Launch_Button.tga");
    b.highlightImage.Load("SHELL_Launch_Button_Selected.tga");
}

struct Layout {
    CUIMenu& page;
    std::vector<CUIControl*> rows;

    template<class T>
    T& control(const char* name, const char* type) {
        auto key = id(name);
        if (auto* c = dynamic_cast<T*>(page.FindControl(key))) return *c;
        auto p = std::make_unique<T>(id(type));
        p->crc = key;
        p->menu = &page;
        auto& c = *p;
        page.controls.emplace_back(key, std::move(p));
        return c;
    }

    CUIStaticControl& label(const char* name, float x, float y, float w, const char* key = nullptr) {
        auto& c = control<CUIStaticControl>(name, "CUIStaticControl");
        place(c, x, y, w, .1f);
        c.textColor = 0xffffffff;
        c.font = id("OCRAEXT12");
        if (key) c.textCRC = id(key);
        return c;
    }

    void header(const char* key = nullptr) {
        label("Header", 0, .2f, 1, key).font = id("OCRAEXT14");
    }

    void row(CUIControl& c, float x, float y, float width) {
        place(c, x, y, width);
        rows.push_back(&c);
    }

    void button(const char* name, float x, float y, float width) {
        if (auto* b = dynamic_cast<CUIButton*>(page.FindControl(id(name)))) {
            style(*b);
            row(*b, x, y, width);
        }
    }

    void link() {
        if (rows.empty()) return;
        page.defaultControl = rows.front()->crc;
        auto* previous = rows.back();
        for (auto* c : rows) {
            previous->downControl = c->crc;
            c->upControl = previous->crc;
            previous = c;
        }
    }

    void selector(const char* name, const char* data, float x, float y, float w, const char* action = nullptr) {
        auto& c = control<CUISelectorControl>(name, "CUISelectorControl");
        row(c, x, y, w);
        c.dataRef = id(data);
        c.activatedFunction = action ? id(action) : 0;
        c.font = id("OCRAEXT12");
        c.selTextColor = 0xffa5a5a5;
        c.selTextHighlight = 0xffffffff;
        c.centerVert = 1;
        c.text = 0;
        c.dataX = x;
        c.dataY = y;
        c.dataPos = c.pos;
        c.dataW = c.width;
        c.dataH = c.height;
        c.hasImage = true;
        c.selImage.Load("SHELL_Selector_Button.tga");
        c.selHighlight.Load("SHELL_Selector_Button_Selected.tga");
    }

    void option(const char* name, const char* key, float y) {
        auto& c = label(name, .19f, y + .012f, .1f, key);  // (level with the row's box)
        c.justify = ui::kJustifyLeft;
        c.height = ui::ConvertHeight(.07f);
    }

    void panel(float y, float height) {
        for (bool border : {false, true}) {
            auto& c = control<CUIImageControl>(border ? "ChapSelectHightlightImage" : "BUTTONPAD", "CUIImageControl");
            place(c, .13f, y, .74f, height);
            c.overrideHDTV = true;
            c.icon.Load(border ? "SHELL_DEPLOY_HIGHLIGHT.tga" : "SHELL_MM_BUTTON_PAD.tga");
        }
    }

    void controllerHelp();
    // The profile name and cheat code entry: the PAL page (PS2, Xbox) with the port's own keyboard panel; PC has a
    // text field page instead, which gets the PAL controls (NewProfileMenu.csv / CheatMenu.csv geometry; the profile
    // page's "TextHeigtht" is misspelt there, so its text height stays 0).
    void textEntry(const char* input, const char* header, float boxY, float textHeight);

    void list(bool profiles) {
        auto& c = control<CUIListBoxControl>(profiles ? "ProfileListButton" : "BonusListButton", "CUIListBoxControl");
        place(c, .25f, profiles ? .27f : .25f, .5f, profiles ? .35f : .45f);
        c.leftControl = c.rightControl = 0;
        c.font = id("OCRAEXT12");
        c.textColor = c.textHighlight = 0xffffffff;
        c.highlight.Load("SHELL_LISTBOX_GLOW.tga");
        c.cursor.Load("SHELL_LISTBOX_ITEM.tga");
        c.highlightCursor.Load("SHELL_LISTBOX_ITEM_SELECTED.tga");
        c.upArrow.Load("SHELL_LIST_UPARROW.tga");
        c.downArrow.Load("SHELL_LIST_DOWNARROW.tga");
        page.defaultControl = c.crc;
    }
};
void Layout::textEntry(const char* name, const char* header, float boxY, float textHeight) {
    auto* input = dynamic_cast<CUITextEditControl*>(page.FindControl(id(name)));
    if (!page.FindControl(id("EDITGRIDBACKGROUND")) || !input) {
        std::erase_if(page.controls, [](const auto& entry) { return entry.first != id("Header"); });
        label("Header", .07f, .15f, .86f, header).font = id("OCRAEXT14");
        auto& box = control<CUIImageControl>("EDITBOXBACKGROUND", "CUIImageControl");
        place(box, .34f, boxY, .32f);
        box.overrideHDTV = true;
        box.icon.Load("SHELL_EDIT_BOX.tga");
        control<CUIImageControl>("EDITGRIDBACKGROUND", "CUIImageControl");
        input = &control<CUITextEditControl>(name, "CUITextEditControl");
        place(*input, .25f, .2f, .5f, .5f);
        input->font = id("OCRAEXT14");
        input->textHighlight = 0xffffffff;
        input->boxX = .365f;
        input->boxY = .715f;
        input->SetProperty(id("TextWidth"), .07f);
        input->SetProperty(id("TextHeight"), textHeight);
        input->justify = ui::kJustifyLeft;
        page.defaultControl = input->crc;
    }
    for (auto& [key, c] : page.controls) {
        if (key != id("EDITGRIDBACKGROUND")) continue;
        auto art = ui::EditGridArt(*input);
        static_cast<CUIControl&>(*art) = *c;
        place(*art, .25f, .2f, .5f, .5f);
        c = std::move(art);
        break;
    }
    input->selectedImage.Load("OnlineEditCursor");
}

void Layout::controllerHelp() {
    ui::InstallControllerHelp(page);
    label("Header", 0, .15f, 1).font = id("OCRAEXT14");
    button("OkayButton", .35f, .7f, .3f);
}
}  // namespace

// These English keys have different wording or are absent on at least
// one release. Keep other translations and all shared keys in the LNG.
const char16_t* ui::ShellString(uint32_t key) {
    if (LocationCurrLanguage() == kLanguageEnglish || !LocationStringExists(key)) {
        static const struct { uint32_t key; const char16_t* text; } captions[] = {
            {id("menu.Globals.Save"), u"Save Changes and Exit"},
            {id("menu.Globals.Apply"), u"Apply Changes and Exit"},
            {id("menu.Globals.ReplaysOff"), u"Save Point Replays Off"},
            {id("menu.Globals.ReplaysOn"), u"Save Point Replays On"},
            {id("menu.Globals.Stereo"), u"Stereo 3D"},
            {id("menu.Globals.Dolby"), u"Dolby Pro Logic II"},
            {id("menu.Shell.Extras.Bonus.NoBonus.SorryNoBonuses"), u"Sorry No bonuses have been unlocked"},
            {id("menu.Profile.Add"), u"Create profile"},
            {id("menu.Shell.Extras.General.ExtrasMenu.Extras"), u"EXTRA CONTENT"},
            {id("menu.Shell.Extras.General.ExtrasMenu.SavedReplays"), u"Saved Replay"},
            {id("menu.Shell.Options.AudioMenu.AudioOptions"), u"AUDIO"},
            {id("menu.Shell.Options.AudioMenu.SoundType"), u"Sound Type"},
            {id("menu.Shell.Options.ControlsMenu.ControlOptions"), u"CONTROLS"},
            {id("menu.Shell.Options.ControlsMenu.CameraXAxis"), u"Camera Horizontal"},
            {id("menu.Shell.Options.ControlsMenu.CameraYAxis"), u"Camera Vertical"},
            {id("menu.Shell.Options.ControlsMenu.ViewController"), u"View Controls"},
        };
        for (auto& caption : captions)
            if (key == caption.key) return caption.text;
    }
    return LocationGetString(key);
}

void CUIMenu::ApplyShellLayout() {
    auto is = [&](const char* name) { return Crc() == id(name); };
    auto omit = [&](std::initializer_list<const char*> names) {
        std::erase_if(controls, [&](const auto& entry) {
            for (auto name : names) if (entry.first == id(name)) return true;
            return false;
        });
    };
    Layout layout{*this, {}};
    if (is("MainMenu")) {
        omit({"ExitButton"});
        // The PC and Xbox launch buttons skip LoadOptionsMenu, including
        // the callbacks, replay selector population and Video extension.
        if (auto* launch = dynamic_cast<CUILaunchMenuButton*>(FindControl(id("OptionsButton")))) {
            const auto text = launch->textCRC;
            omit({"OptionsButton"});
            auto& options = layout.control<CUIFunctionalButton>("OptionsButton", "CUIFunctionalButton");
            options.function = id("LOAD_OPTIONSMENU");
            options.textCRC = text;
        }
        auto& live = layout.control<CUIFunctionalButton>("XBoxLiveButton", "CUIFunctionalButton");
        live.function = id("LOAD_LIVEMENUS");
        live.caption = u"Multiplayer";
        float y = .35f;
        for (auto name : {"PlayButton", "XBoxLiveButton", "OptionsButton", "ProfileButton", "ExtraContentButton"}) {
            layout.button(name, .38f, y, .24f);
            y += .08f;
        }
        if (auto* profile = dynamic_cast<CUIButton*>(FindControl(id("ProfileButton"))))
            profile->textCRC = id("menu.Shell.Profile.LoadProfileMenu.Profiles");
        layout.label("ProfileText", .07f, .8f, .86f).font = id("OCRAEXT14");
    } else if (is("PlayMenu")) {
        omit({"CoopButton", "CoopHostButton", "CoopJoinButton", "CoopJoinSpecificButton", "BackButton"});
        layout.header();
        layout.button("BootCampButton", .3f, .35f, .4f);
        layout.button("SoloButton", .3f, .43f, .4f);
    } else if (is("ExtrasMenu")) {
        // RefreshExtrasMenu 0x1c55d0 only touches DownloadedButton. PAL has no such row.
        // Keep its four original choices on Xbox installs too, without the Xbox download service.
        omit({"DownloadedButton", "BackButton"});
        layout.header();
        float y = .35f;
        for (auto name : {"ReplayButton", "CheatCodeButton", "BonusButton", "CreditsButton"}) {
            layout.button(name, .3f, y, .4f);
            y += .08f;
        }
    } else if (is("LoadProfileMenu")) {
        omit({"LoadButton", "DeleteButton", "NewButton", "BackButton"});
        layout.header();
        layout.list(true);
        layout.label("StaticDifficulty", .3f, .65f, .2f, "menu.Shell.Profile.PlayerProfileInfoMenu.Difficulty");
        layout.label("Difficulty", .5f, .65f, .3f);
        legend[0].x = legend[2].x = .2f;
        legend[1].x = legend[3].x = .5f;
        legendOn = 15;
    } else if (is("ShowBonuses")) {
        omit({"LoadButton", "BackButton"});
        layout.header();
        layout.list(false);
        backFunction = id("GO_BACK");
        updateFunction = id("BONUS_MENU_UPDATE");
    } else if (is("CreditsMenu")) {
        omit({"BackButton"});
        defaultControl = backMenu = 0;
        legendOn = 2;
        for (auto& [key, c] : controls) c->font = id("OCRAEXT14");
    } else if (is("MessageBoxMenu")) {
        for (auto name : {"TheButton1", "TheButton2"}) {
            if (auto* b = dynamic_cast<CUIButton*>(FindControl(id(name)))) {
                style(*b);
                place(*b, b->crc == id("TheButton1") ? .2f : .55f, .6f, .25f, .1f);
            }
        }
        layout.label("TheHeader", .3f, .3f, .364f).font = id("OCRAEXT14");
        layout.label("TheText", .3f, .4f, .364f).textColor = 0xffdcdcdc;
    } else if (is("ControllerHelp")) {
        layout.controllerHelp();
    } else if (is("NewProfileMenu")) {
        layout.textEntry("NameEditText", "menu.Shell.Profile.NewProfileMenu.InputProfileName", .72f, 0);
    } else if (is("CheatMenu")) {
        layout.textEntry("CheatEditText", "menu.Shell.Extras.Cheats.CheatMenu.InputCheatConfirm", .73f, .3f);
    } else if (is("AudioMenu")) {
        ui::LayoutAudioMenu(*this);
        return;
    } else if (is("OptionsMenu") || is("ControlsMenu")) {
        legend[0].x = legend[2].x = .15f;
        legend[1].x = .5f;
        if (is("OptionsMenu")) {
            // Replace the console options page (0x1c6748) with native display and
            // co-op audio settings. Keep the original online preferences in profiles.
            omit({"VideoButton", "OnlineOptionsButton", "BackButton"});
            layout.header();
            layout.button("AudioButton", .28f, .35f, .45f);
            layout.button("ControlsButton", .28f, .43f, .45f);
            layout.selector("ReplaysButton", "SaveReplays", .05f, .51f, .91f, "ADJUST_REPLAYS");
        } else {
            controls.clear();
#ifdef __vita__
            layout.panel(.32f, .45f);
            constexpr float rowY[] = {.35f, .43f, .51f, .59f, .67f};
#else
            layout.panel(.30f, .47f);
            constexpr float rowY[] = {.315f, .39f, .465f, .54f, .615f, .69f};
#endif
            layout.header("menu.Shell.Options.ControlsMenu.ControlOptions");
            layout.option("VibrationStatic", "menu.Shell.Options.ControlsMenu.Vibration", rowY[0]);
            layout.option("CameraYStatic", "menu.Shell.Options.ControlsMenu.CameraYAxis", rowY[1]);
            layout.option("CameraXStatic", "menu.Shell.Options.ControlsMenu.CameraXAxis", rowY[2]);
            layout.selector("RumbleButton", "RumbleData", .52f, rowY[0], .35f, "ADJUST_RUMBLE");
            layout.selector("CameraVButton", "CameraVData", .52f, rowY[1], .35f);
            layout.selector("CameraHButton", "CameraHData", .52f, rowY[2], .35f);
            auto& help = layout.control<CUILaunchMenuButton>("ControllerButton", "CUILaunchMenuButton");
            help.menuCRC = id("ControllerHelp");
            help.textCRC = id("menu.Shell.Options.ControlsMenu.ViewController");
#ifndef __vita__
            // QoL (owner item 26): the rebinding pages (ui/display_menu.h) in the free left column, beside View
            // Controls and Restore Defaults
            auto rebind = [&](const char* name, const char* function, const char16_t* caption, float y, float x=.15f) {
                auto& b = layout.control<CUIFunctionalButton>(name, "CUIFunctionalButton");
                b.function = id(function);
                b.caption = caption;
                style(b);
                layout.row(b, x, y, .35f);
                return &b;
            };
            auto* keyboard = rebind("KeyboardButton", "SETUP_KEYBOARD_MENU", u"Keyboard / mouse", rowY[3]);
#endif
            layout.button("ControllerButton", .52f, rowY[3], .35f);
#ifndef __vita__
            auto* pad = rebind("PadButton", "SETUP_PAD_MENU", u"Controller", rowY[4]);
#endif
            auto& reset = layout.control<CUIFunctionalButton>("DefaultButton", "CUIFunctionalButton");
            reset.function = id("RESTORE_CONTROLS_DEFAULTS");
            reset.textCRC = id("menu.port.bind.defaults");
            layout.button("DefaultButton", .52f, rowY[4], .35f);
#ifndef __vita__
            // (with the touch screen in place of the two for the headset: SetupControlsMenu)
            auto& hints = layout.control<CUIFunctionalButton>("TouchHintsButton", "CUIFunctionalButton");
            hints.function = id("TOGGLE_TOUCH_HINTS");
            style(hints);
            place(hints, .15f, rowY[5], .72f);
            hints.hidden = true;
            auto* hands = rebind("VRHandsButton", "SETUP_VR_SIGNALS", u"VR hand signals", rowY[5]);
            rebind("VRPadButton", "SETUP_VR_CONTROLLERS", u"VR controllers", rowY[5], .52f);
            for (auto [left, right] : {std::pair{hands, FindControl(id("VRPadButton"))},
                                       std::pair{keyboard, FindControl(id("ControllerButton"))},
                                       std::pair{pad, FindControl(id("DefaultButton"))}}) {
                if (!right) continue;
                left->leftControl = left->rightControl = right->crc;
                right->leftControl = right->rightControl = left->crc;
            }
#endif
        }
    }
    layout.link();
}
