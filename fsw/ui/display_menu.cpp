#include "ui/display_menu.h"
#include "ui/our_art.h"
#include "network/voice.h"
#include "platform/vita_controls.h"
#include "platform/settings_ini.h"
#include <charconv>
#ifdef __vita__
#include "platform/vita_video.h"
#endif
#include "ui/audio_menu.h"
#include "ui/profile.h"
#include "ui/shell.h"
#include "sound/sound_engine.h"
#include "main/settings.h"
#include "main/location.h"
#include "mmi/controller.h"
#include "main/menu_text.h"
#include "interface/location_table.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "game/pc_options.h"
#include "game/players.h"
#include "interface/crc.h"
#include "main/level.h"
#include "render/display_list.h"
#include "ui/ui_menu.h"
#include "ui/ui_kbm.h"
#include "game/kbm_bindings.h"

namespace ui {
// The audio page owns the same device settings on desktop, Android and
// Vita. Omitted gains, subtitles and sound type still follow the profile.
void AudioSettings::load(const fsw::ini::Document& doc) {
    auto read = [&](const char* key, int fallback, int high) {
        const auto* text = doc.find("audio", key);
        if (!text) return fallback;
        int number;
        const auto end = text->data() + text->size();
        auto result = std::from_chars(text->data(), end, number);
        if (result.ec != std::errc{} || result.ptr != end) return fallback;
        return std::clamp(number, 0, high);
    };
    sound = read("sound", -1, 100);
    music = read("music", -1, 100);
    speech = read("speech", -1, 100);
    soundType = read("sound_type", -1, 2);
    subtitles = read("subtitles", -1, 1);
    quality = read("quality", 3, 3);
    mute = read("mute", 0, 1) != 0;
    voice = read("voice", 0, 2);
    const auto* key = doc.find("audio", "voice_key");
    voiceKey = key ? *key : "V";
    publish(soundType);
}

void AudioSettings::save(fsw::ini::Document& doc) const {
    auto write = [&](const char* key, int value) {
        if (value >= 0) doc.set("audio", key, std::to_string(value));
    };
    write("sound", sound);
    write("music", music);
    write("speech", speech);
    write("sound_type", soundType);
    write("subtitles", subtitles);
    write("quality", quality);
    write("mute", mute);
    write("voice", voice);
    doc.set("audio", "voice_key", voiceKey);
    if (*ChosenLanguageCode()) doc.set("game", "language", ChosenLanguageCode());
}

DisplaySettings& DisplayOptions() {
    static DisplaySettings settings;
    return settings;
}

#ifdef __vita__
namespace {
void touchMenu();
struct TouchButton : CUIFunctionalButton {
    explicit TouchButton(const CUIFunctionalButton& source) : CUIFunctionalButton(source) {}
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg != kMsgA) return CUIFunctionalButton::ProcessMessage(m);
        PlaySound(activatedSound);
        touchMenu();
        return true;
    }
};
}
#endif

void AddVideoEntry(CUIMenu& menu) {
    auto* controls = dynamic_cast<CUIFunctionalButton*>(menu.FindControl(CalcStrCRC("ControlsButton")));
    auto* audio = menu.FindControl(CalcStrCRC("AudioButton"));
    if (!controls || !audio || menu.FindControl(CalcStrCRC("VideoButton"))) return;
    auto* last = menu.FindControl(audio->upControl);
    if (!last) return;
    auto button = std::make_unique<CUIFunctionalButton>(*controls);
    button->crc = CalcStrCRC("VideoButton");
    button->function = CalcStrCRC("SETUP_VIDEO_MENU");
#ifdef __vita__
    button->caption = u"Vita settings";
#else
    button->caption = u"Video";
#endif
    button->focused = button->pressed = false;
    button->upControl = last->crc;
    button->downControl = audio->crc;
    last->downControl = audio->upControl = button->crc;
    button->yPos = last->yPos + controls->yPos - audio->yPos;
    button->SetPos(button->xPos, button->yPos);
#ifdef __vita__
    auto touch = std::make_unique<TouchButton>(*button);
    touch->crc = CalcStrCRC("TouchButton");
    touch->caption = u"Touch controls";
    touch->upControl = button->crc;
    button->downControl = audio->upControl = touch->crc;
    touch->yPos += controls->yPos - audio->yPos;
    touch->SetPos(touch->xPos, touch->yPos);
    menu.controls.emplace_back(touch->crc, std::move(touch));
#endif
    menu.controls.emplace_back(button->crc, std::move(button));
}

namespace {
using namespace fsw::game;
using Change = std::function<std::string(int)>;

// The option controls: the PC shell's SHELL_PC_* buttons, selectors, sliders and check boxes (and its cpg fonts) are
// missing on both consoles, so every install shows the port's own (ui/our_art.h) with the shared OCR fonts.
enum class Art { Button, Selector, Track, Cursor, Box, Checked };
struct OptionIcon : CUIIcon3D {
    OptionIcon(Art art, bool focus) {
        m_surface = OurArtSurface(OurArt(int(OurArt::OptionButton) + 2 * int(art) + int(focus)));
    }
};

struct Option : CUIMultipleFunctionalButton {
    Option() : CUIMultipleFunctionalButton(CalcStrCRC("CUIMultipleFunctionalButton")) {}
    Change change;
    bool checkbox = false;
    void update(int dir) {
        const auto value = change(dir);
        if (checkbox) {
            const auto art = value == "On" ? Art::Checked : Art::Box;
            image = OptionIcon(art, false);
            highlightImage = OptionIcon(art, true);
        } else label = LocationFromUtf8(value);
    }
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg == kMsgRefresh) {
            update(0);
            return true;
        }
        if (m.msg != kMsgLeft && m.msg != kMsgRight && m.msg != kMsgA)
            return CUIMultipleFunctionalButton::ProcessMessage(m);
        update(m.msg == kMsgLeft ? -1 : 1);
        PlaySound(activatedSound);
        if (DisplayOptions().apply) DisplayOptions().apply();
        return true;
    }
};
struct Action : CUIFunctionalButton {
    Action() : CUIFunctionalButton(CalcStrCRC("CUIFunctionalButton")) {}
    std::function<void()> call;
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg != kMsgA) return CUIFunctionalButton::ProcessMessage(m);
        PlaySound(activatedSound);
        call();
        return true;
    }
};
struct Bar : CUISliderControl {
    Bar() : CUISliderControl(CalcStrCRC("CUISliderControl")) {}
    std::function<int(int)> adjust;
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg == kMsgRefresh) {
            interval = adjust(0);
            return true;
        }
        if (m.msg != kMsgLeft && m.msg != kMsgRight) return CUISliderControl::ProcessMessage(m);
        interval = adjust(m.msg == kMsgLeft ? -1 : 1);
        CUIButton::PlaySound(activatedSound);
        if (DisplayOptions().apply) DisplayOptions().apply();
        return true;
    }
};

// GOG VideoMenu, AdvancedVideoMenu and AudioMenu positions, with the
// bottom left column used for Apply so Back stays clear of the legend.
struct Page {
    std::shared_ptr<CUIMenu> owned;
    CUIMenu* menu;
    std::vector<CUIControl*> rows;
    template<class T, class... Args>
    T& put(const char* name, float x, float y, float w, float h, Args... args) {
        auto p = std::make_unique<T>(args...);
        auto& c = *p;
        c.menu = menu;
        c.crc = CalcStrCRC(name);
        c.xPos = x;
        c.yPos = y;
        c.SetPos(x, y);
        c.width = ConvertWidth(w);
        c.height = ConvertHeight(h);
        c.font = CalcStrCRC("OCRAEXT12");
        c.justify = kJustifyCenter;
        menu->controls.emplace_back(c.crc, std::move(p));
        return c;
    }
    Page(const char* name, const char16_t* title, float top, float height, CUIMenu* imported = nullptr)
        : owned(imported ? nullptr : std::make_shared<CUIMenu>(CalcStrCRC(name))),
          menu(imported ? imported : owned.get()) {
        if (owned) menu->backMenu = MenuManager()->GetCurrMenu()->Crc();
        menu->legend[0].y = menu->legend[1].y = top >= .2f ? .83f : .86f;
        for (bool border : {false, true}) {
            auto& c = put<CUIImageControl>(border ? "Border" : "ButtonPad", .15f, top, .7f, height,
                                          CalcStrCRC("CUIImageControl"));
            c.overrideHDTV = true;
            c.icon.Load(border ? "SHELL_DEPLOY_HIGHLIGHT.tga" : "SHELL_MM_BUTTON_PAD.tga");
        }
        auto& h = put<CUIStaticControl>("Header", 0, top - .075f, 1, .07f, CalcStrCRC("CUIStaticControl"));
        h.font = CalcStrCRC("OCRAEXT14");
        h.textColor = 0xffffffff;
        h.wtext = title;
    }
    void label(const char* name, float y) {
        auto& l = put<CUIStaticControl>((std::string(name) + "Static").c_str(), .19f, y + .012f, .33f, .07f,
                                        CalcStrCRC("CUIStaticControl"));
        l.justify = kJustifyLeft;
        l.text = name;
        l.textColor = 0xffffffff;
    }
    void style(CUIButton& b, Art art) {
        b.image = OptionIcon(art, false);
        b.highlightImage = OptionIcon(art, true);
        b.centerVert = 1;
        b.textColor = 0xffcecece;
        b.textHighlightColor = 0xffffffff;
        rows.push_back(&b);
    }
    void choice(const char* name, float y, Change change, bool box = false, float boxX = .53f) {
        label(name, y);
        auto& c = put<Option>(name, box ? boxX : .52f, y, box ? .04f : .30f, box ? .055f : .07f);
        style(c, Art::Selector);
        c.checkbox = box;
        c.change = std::move(change);
        c.update(0);
    }
    template<class T>
    void toggle(const char* name, float y, T& value, float boxX = .53f) {
        choice(name, y, [&value](int d) { if (d) value = !value; return value ? "On" : "Off"; }, true, boxX);
    }
    Bar& slider(const char* name, float y, int steps, std::function<int(int)> adjust) {
        label(name, y);
        auto& c = put<Bar>(name, .52f, y, .3f, .07f);
        c.image = OptionIcon(Art::Track, false);
        c.highlightImage = OptionIcon(Art::Track, true);
        c.cursor = OptionIcon(Art::Cursor, false);
        c.cursorHighlight = OptionIcon(Art::Cursor, true);
        c.intervals = c.maxInterval = steps;
        c.adjust = std::move(adjust);
        c.defaultInterval = c.interval = c.adjust(0);
        rows.push_back(&c);
        return c;
    }
    void button(const char* name, const char16_t* text, float y, std::function<void()> call, float x = .52f) {
        auto& c = put<Action>(name, x, y, .3f, .07f);
        style(c, Art::Button);
        c.caption = text;
        c.call = std::move(call);
    }
    void finish(float y, std::function<void()> defaults) {
        button("DefaultButton", u"Defaults", y, [defaults] {
            defaults();
            MenuManager()->RefreshCurrMenu();
            if (DisplayOptions().apply) DisplayOptions().apply();
        });
        button("ApplyButton", u"Apply", y + .08f, [] {
            if (DisplayOptions().apply) DisplayOptions().apply();
            MenuManager()->GoBackAMenu(true);
        }, .19f);
        button("BackButton", u"Back", y + .08f, [] { MenuManager()->GoBackAMenu(true); });
        auto* prev = rows.back();
        for (auto* row : rows) {
            row->upControl = prev->crc;
            prev->downControl = row->crc;
            prev = row;
        }
        for (auto* a : rows) {
            for (auto* b : rows) {
                if (a != b && a->yPos == b->yPos && dynamic_cast<Action*>(a))
                    a->leftControl = a->rightControl = b->crc;
            }
        }
        menu->defaultControl = rows.front()->crc;
        if (owned) {
            menu->SetFocusControl(rows.front());
            MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, owned);
        }
    }
};
template<class T, class Range>
void cycle(T& current, const Range& values, int dir) {
    if (!dir) return;
    const auto it = std::find(std::begin(values), std::end(values), current);
    const int n = int(std::size(values));
    int i = it == std::end(values) ? (dir > 0 ? -1 : 0) : int(it - std::begin(values));
    current = values[(i + n + dir) % n];
}

template<class T>
Change labels(T& value, std::vector<std::string> names) {
    return [&value, names = std::move(names)](int d) {
        const int count = int(names.size());
        value = T((int(value) + count + d) % count);
        return names[int(value)];
    };
}

#ifdef __vita__
// QoL (owner 2026-12-17): the touch stand-ins (ui/vita_touch.h), each on by default: the GPS / REPORT icons in the
// screen's top corners (team view) and the rear touchpad's tap for Facing (move mode)
void touchMenu() {
    using namespace fsw::vita;
    Page p("TouchMenu", u"TOUCH CONTROLS", .19f, .64f);
    struct Row {
        const char* name;
        const char* hint;
        OurArt art;
        bool TouchOptions::*value;
    };
    static constexpr Row rows[] = {
        {"GPS / Report icons", "FrontHint", OurArt::VitaTouchFront, &TouchOptions::icons},
        {"Rear tap: Facing", "RearHint", OurArt::VitaTouchRear, &TouchOptions::rearFacing},
    };
    for (unsigned i = 0; i < std::size(rows); ++i) {
        const float y = .25f + i * .11f;
        auto& hint = p.put<CUIImageControl>(rows[i].hint, .555f, y, .07f, .06f, CalcStrCRC("CUIImageControl"));
        // the place on a front or rear view of the handheld (the port's own art, ui/our_art.h)
        hint.icon.SetSurface(OurArtSurface(rows[i].art));
        p.toggle(rows[i].name, y, touchOptions.*(rows[i].value), .66f);
    }
    p.finish(.61f, [] { touchOptions = {}; });
}
#endif

// QoL: the "PC extras" (fsw.ini [extras]): what the PC build has that the PS2 build left out, and the port's own
// additions on top, each switchable back to the PS2 original (notes/RE.md "PC vs PS2 feature diff")
// Faster AI awareness and the body limit are taken when a mission loads (both machines of a co-op game must agree:
// fsw::ContentVersion).
void extras() {
    auto& o = Options();
    Page p("ExtrasMenu", u"PC EXTRAS", .16f, .62f);
    auto gameplay = [&p](const char* name, float y, bool PcOptions::*field) {
        p.choice(name, y, [field](int d) {
            auto preferred = SavedOptions();
            if (d) {
                preferred.*field = !(preferred.*field);
                SetPreferredOptions(preferred, fsw::coop::Lockstep());
            }
            return preferred.*field ? "On" : "Off";
        }, true, .76f);
    };
    gameplay("Stressed voices", .21f, &PcOptions::stressedVoices);
    p.toggle("Lasting bullet holes", .27f, o.lastingBulletHoles, .76f);
    p.toggle("Visible flies", .33f, o.visibleFlies, .76f);
    p.toggle("Burning buildings", .39f, o.burningBuildings, .76f);
    gameplay("Faster AI awareness", .45f, &PcOptions::fasterAiAwareness);
    gameplay("Body limit", .51f, &PcOptions::bodyLimit);
    // the PC version's window reflections and scenery props on a PS2 install upgraded with the PC data
    // (Auto: on when the PC data is installed; notes/ASSETS.md section 10)
    p.choice("PC art", .57f, labels(o.pcArt, {"Auto", "On", "Off"}));
    p.finish(.65f, [] {
        PcOptions defaults;
        auto preferred = SavedOptions();
        preferred.stressedVoices = defaults.stressedVoices;
        preferred.lastingBulletHoles = defaults.lastingBulletHoles;
        preferred.visibleFlies = defaults.visibleFlies;
        preferred.burningBuildings = defaults.burningBuildings;
        preferred.fasterAiAwareness = defaults.fasterAiAwareness;
        preferred.bodyLimit = defaults.bodyLimit;
        preferred.pcArt = defaults.pcArt;
        SetPreferredOptions(preferred, fsw::coop::Lockstep());
    });
}

// QoL: the camera's field of view (game/pc_options.h), one degree a step, the value beside the track
void fieldOfView(Page& p, float y) {
    auto& value = p.put<CUIStaticControl>("FieldOfViewValue", .77f, y + .012f, .07f, .07f, CalcStrCRC("CUIStaticControl"));
    value.justify = kJustifyLeft;
    value.textColor = 0xffffffff;
    auto* text = &value;
    auto& bar = p.slider("Field of view", y, PcOptions::kMaxFieldOfView - PcOptions::kMinFieldOfView, [text](int d) {
        auto& o = Options();
        o.fieldOfView = std::clamp(o.fieldOfView + d, PcOptions::kMinFieldOfView, PcOptions::kMaxFieldOfView);
        text->text = std::to_string(o.fieldOfView);
        return o.fieldOfView - PcOptions::kMinFieldOfView;
    });
    bar.width = ConvertWidth(.24f);
    bar.defaultInterval = PcOptions::kPcFieldOfView - PcOptions::kMinFieldOfView;
}

#ifndef __vita__
void advanced() {
    auto& o = Options();
    Page p("AdvancedVideoMenu", u"ADVANCED VIDEO", .15f, .7f);
    p.choice("Texture detail", .18f, labels(o.textureDetail, {"Lowest", "Lower", "Normal"}));
    p.choice("Environment detail", .26f, labels(o.environmentHigh, {"Low", "High"}));
    p.choice("Character detail", .34f, [&o](int d) {
        constexpr CharacterDetail levels[] = {CharacterDetail::Low, CharacterDetail::High, CharacterDetail::Highest};
        cycle(o.characterDetail, levels, d);
        return o.characterDetail == CharacterDetail::Low ? "Low" :
               o.characterDetail == CharacterDetail::Highest ? "Highest" : "High";
    });
    p.choice("Shadows", .42f, [&o](int d) {
        constexpr ShadowDetail levels[] = {ShadowDetail::Off, ShadowDetail::Low, ShadowDetail::High};
        cycle(o.shadows, levels, d);
        return o.shadows == ShadowDetail::Off ? "Off" : o.shadows == ShadowDetail::Low ? "Low" : "High";
    });
    p.toggle("Bloom", .50f, o.bloom);
    p.toggle("Dynamic lights", .58f, o.dynamicLights);
    p.finish(.66f, [] { Options().setQuality(Quality::High); });
}

void scaling() {
    auto& s = DisplayOptions();
    Page p("ScalingMenu", u"RENDERING", .15f, .7f);
    constexpr float y0 = .16f, step = .0575f;
    auto scalingMode = [&p](const char* name, float y, int& value) {
        p.choice(name, y, [&value](int d) {
            if (d) {
                value = !value;
                MenuManager()->RefreshCurrMenu();  // the Render scale label follows the active mode
            }
            return value ? "On" : "Off";
        }, true);
    };
    scalingMode("Dynamic resolution", y0, s.dynamic);
    p.choice("Target FPS", y0 + step, [&s](int d) {
        constexpr int values[] = {25, 30, 40, 50, 60, 90, 120};
        cycle(s.target, values, d);
        return std::to_string(s.target);
    });
    p.choice("Minimum scale", y0 + 2 * step, [&s](int d) {
        constexpr int values[] = {50, 60, 67, 75, 80, 90, 100};
        cycle(s.minimum, values, d);
        return std::to_string(s.minimum) + "%";
    });
    // QoL: a fixed share of the resolution, scaled up (tile GPUs at a phone's native size); FSR 1 and dynamic
    // resolution set their own
    p.choice("Render scale", y0 + 3 * step, [&s](int d) -> std::string {
        constexpr int values[] = {50, 60, 67, 75, 80, 90, 100};
        if (s.dynamic || s.fsr) return s.dynamic ? "Dynamic" : "FSR 1";
        cycle(s.renderScale, values, d);
        return std::to_string(s.renderScale) + "%";
    });
    scalingMode("FSR 1 upscaling", y0 + 4 * step, s.fsr);
    p.choice("Anisotropy", y0 + 5 * step, [&s](int d) {
        constexpr int values[] = {1, 2, 4, 8, 16};
        cycle(s.anisotropy, values, d);
        return std::to_string(s.anisotropy) + "x";
    });
    p.choice("Texture filter", y0 + 6 * step, labels(s.filter, {"Original", "Nearest", "Linear"}));
    p.choice("Anti-aliasing", y0 + 7 * step, [&s](int d) {
        constexpr int values[] = {0, 2, 4, 8};  // MSAA samples
        cycle(s.aa, values, d);
        return s.aa ? std::to_string(s.aa) + "x MSAA" : std::string("Off");
    });
    p.toggle("PS2 picture (16-bit dither)", y0 + 8 * step, s.ps2Picture, .76f);
    p.finish(.69f, [&s] {
        DisplaySettings defaults;
        s.dynamic = defaults.dynamic;
        s.target = defaults.target;
        s.minimum = defaults.minimum;
        s.renderScale = defaults.renderScale;
        s.fsr = defaults.fsr;
        s.anisotropy = defaults.anisotropy;
        s.filter = defaults.filter;
        s.aa = defaults.aa;
        s.ps2Picture = defaults.ps2Picture;
    });
}

void display() {
    auto& s = DisplayOptions();
    auto& o = Options();
    Page p("DisplayMenu", u"DISPLAY", .15f, .7f);
#ifdef __ANDROID__
    // Use the space of the two desktop controls for the remaining rows.
    constexpr float first = .19f, step = .0625f;
#else
    constexpr float first = .27f, step = .0525f;
    p.choice("Window mode", .16f, labels(s.mode, {"Windowed", "Borderless", "Fullscreen"}));
    p.choice("Window size", .215f, [&s](int d) {
        std::pair size{s.width, s.height};
        if (d) cycle(size, s.screen.choices(s.aspect, true), d);
        s.width = size.first;
        s.height = size.second;
        return s.width ? fsw::display::dimensions(size) : "Default";
    });
#endif
    p.choice("Aspect ratio", first, [&s](int d) {
        auto name = labels(s.aspect, fsw::display::aspects)(d);
        if (d) {
            const auto size = s.screen.nearest(s.aspect, s.height, true);
            s.width = size.first;
            s.height = size.second;
            s.internalHeight = s.screen.nearest(s.aspect, s.internalHeight, false).second;
            MenuManager()->RefreshCurrMenu();
        }
        return name;
    });
    p.choice("Resolution", first + step, [&s](int d) -> std::string {
        if (s.dynamic || s.fsr) return s.dynamic ? "Dynamic" : "FSR 1";
        auto size = s.screen.nearest(s.aspect, s.internalHeight, false);
        if (d) {
            cycle(size, s.screen.choices(s.aspect, false), d);
            s.internalHeight = size.second;
        }
        return size.second ? fsw::display::dimensions(size) : "Native";
    });
    p.choice("HUD aspect", first + 2 * step, labels(o.hudAspect, {"4:3", "16:9", "16:10", "Screen"}));
    p.toggle("V-sync", first + 3 * step, s.vsync);
    // (the game's speed never follows it: above the 60 Hz tick, smooth motion fills the frames between ticks)
    p.choice("Frame cap", first + 4 * step, [&s](int d) {
        cycle(s.fps, fsw::display::frameCaps, d);
        return s.fps ? std::to_string(s.fps) : "Unlocked";
    });
    p.choice("Colours", first + 5 * step, labels(s.tone, {"Port", "PS2", "PC"}));
    p.toggle("Sharp fonts", first + 6 * step, s.sharpFonts);
    // QoL (owner 2026-12-15): the installs' own menu pictures instead of the remade crisp ones (ui/our_art.h)
    p.toggle("Original menu textures", first + 7 * step, o.originalMenuArt, .76f);
    p.finish(.69f, [&s, &o] {
        DisplaySettings defaults;
        s.internalHeight = s.defaultHeight(s.screen.native.second);
        s.width = defaults.width;
        s.height = defaults.height;
        s.mode = defaults.mode;
        s.aspect = defaults.aspect;
        s.fps = defaults.fps;
        s.vsync = defaults.vsync;
        s.tone = defaults.tone;
        s.sharpFonts = defaults.sharpFonts;
        o.hudAspect = PcOptions{}.hudAspect;
        o.originalMenuArt = PcOptions{}.originalMenuArt;
    });
}

// QoL (owner item 26): the rebinding pages of Options > Controls. Keyboard and mouse: the PC's commands
// (game/kbm_bindings.h, three keys each, the PC's KeyMap slots); Controller: the pad buttons by position
// (input::ButtonMap). Both are kept in fsw.ini ([controls], [pad]) by options_page::Save.
namespace kbmpage = fsw::game::kbm;
using Family = fsw::input::ControllerFamily;

struct Capture {
    int kind = 0;  // 1 a key for the keyboard page's row, 2 a button for the controller page's row
    int row = 0;
    std::string message;
} gCapture;
int gKeySlot = 0, gFirstCommand = 0;
int gPadPlayer = 0;  // the controller page's player (split screen: each has a map of their own)
Family gPadFamily = Family::PlayStation;
constexpr int kKeyRows = 5;
constexpr int kKeyListRows = kbmpage::kCommandCount;

Family padFamily() {
    const Family f = ui::kbm::PromptFamily();
    if (f != Family::Keyboard) gPadFamily = f;
    return gPadFamily;
}

std::string padLabel(uint16_t bit) {
    // the same names as the text's button tokens (ui_kbm.h)
    return LocationToUtf8(ui::kbm::PadButtonLabel(padFamily(), bit).c_str());
}

// Translate fragments before combining them with bound keys in the status line.
std::string caption(const char* text) {
    if (const auto* translated = fsw::menutext::Translate(text)) return LocationToUtf8(translated);
    return text;
}

std::string keyLabel(int key) {
    if (key == kbmpage::kNoKey) return "-";
    if (key >= kbmpage::kMouseBase + 1 && key <= kbmpage::kMouseBase + 8) {
        static constexpr const char* names[] = {"LMB", "MMB", "RMB", "M4", "M5", "M6", "M7", "M8"};
        return caption(names[key - kbmpage::kMouseBase - 1]);
    }
    if (key == kbmpage::kWheelUp) return caption("Wheel up");
    if (key == kbmpage::kWheelDown) return caption("Wheel down");
    return kbmpage::KeyLabel(key);
}

constexpr const char* kPadFunctions[fsw::input::ButtonMap::kCount] = {
    "Action", "Cancel", "Target cursor", "Switch teams", "Zoom", "Soldier View", "Radio report", "GPS",
    "Formation turn", "Face direction", "Pause", "Select"};
CUIStaticControl* gStatus = nullptr;
CUIStaticControl* gKeyLabels[kKeyRows] = {};

void showStatus() {
    if (gStatus) gStatus->text = gCapture.message;
}

void refreshKeyLabels() {
    for (int i = 0; i < kKeyRows; ++i)
        if (auto* row = gKeyLabels[i]) {
            const int command = gFirstCommand + i;
            row->textCRC = command == kbmpage::kSoldierView ? CalcStrCRC("menu.InGame.ControllerHelp.SoldierView") : 0;
            row->text = kbmpage::Info(command).label;
        }
}

// One visible row of the keyboard list: Left / Right pick the slot, Cross waits for a key; at the list's ends Up /
// Down scroll it.
struct KeyRow : Option {
    int index = 0;
    bool ProcessMessage(const CUIMessage& m) override {
        if (gCapture.kind) return true;
        if (m.msg == kMsgUp && index == 0 && gFirstCommand > 0) {
            --gFirstCommand;
            refreshKeyLabels();
            MenuManager()->RefreshCurrMenu();
            return true;
        }
        if (m.msg == kMsgDown && index == kKeyRows - 1 && gFirstCommand + kKeyRows < kKeyListRows) {
            ++gFirstCommand;
            refreshKeyLabels();
            MenuManager()->RefreshCurrMenu();
            return true;
        }
        if (m.msg == kMsgA) {
            PlaySound(activatedSound);
            gCapture = {1, gFirstCommand + index, "Press a key or mouse button (Esc cancels, Delete clears)"};
            showStatus();
            update(0);
            return true;
        }
        if (m.msg == kMsgLeft || m.msg == kMsgRight) {
            gKeySlot = (gKeySlot + (m.msg == kMsgLeft ? -1 : 1) + kbmpage::kSlots) % kbmpage::kSlots;
            PlaySound(activatedSound);
            MenuManager()->RefreshCurrMenu();
            return true;
        }
        return Option::ProcessMessage(m);
    }
};

struct PadRow : Option {
    int index = 0;
    bool ProcessMessage(const CUIMessage& m) override {
        if (gCapture.kind) return true;
        if (m.msg == kMsgA) {
            PlaySound(activatedSound);
            gCapture = {2, index, "Press a controller button (Esc cancels)"};
            showStatus();
            update(0);
            return true;
        }
        return Option::ProcessMessage(m);
    }
};

void keyboardMenu() {
    gCapture = {};
    gFirstCommand = gKeySlot = 0;
    Page p("KeyboardMenu", u"KEYBOARD AND MOUSE", .15f, .7f);
    for (int i = 0; i < int(std::size(kbmpage::kMouseOptions)); ++i)
        p.choice(kbmpage::kMouseOptions[i], .155f + .065f * i, [i](int d) {
            return kbmpage::AdjustMouse(kbmpage::PlayerBindings(), i, d);
        });
    for (int i = 0; i < kKeyRows; ++i) {
        const float y = .355f + i * .055f;
        const std::string name = "KeyRow" + std::to_string(i);
        auto& l = p.put<CUIStaticControl>((name + "Static").c_str(), .17f, y + .006f, .32f, .058f,
                                          CalcStrCRC("CUIStaticControl"));
        l.justify = kJustifyLeft;
        l.textColor = 0xffffffff;
        gKeyLabels[i] = &l;
        auto& c = p.put<KeyRow>(name.c_str(), .49f, y, .34f, .052f);
        p.style(c, Art::Selector);
        c.index = i;
        c.change = [i](int) {
            const int command = gFirstCommand + i;
            if (gCapture.kind == 1 && gCapture.row == command) return std::string("Press a key");
            std::string text;
            for (int slot = 0; slot < kbmpage::kSlots; ++slot) {
                const std::string key = keyLabel(kbmpage::PlayerBindings(0).keys[command][slot]);
                if (slot) text += "  ";
                text += slot == gKeySlot ? "[" + key + "]" : key;
            }
            return text;
        };
        c.update(0);
    }
    refreshKeyLabels();
    gStatus = &p.put<CUIStaticControl>("BindStatus", .17f, .635f, .66f, .05f, CalcStrCRC("CUIStaticControl"));
    gStatus->textColor = 0xff7ed9e1;
    gStatus->text = "Left / Right: key slot. Select: change.";
    p.finish(.69f, [] {
        kbmpage::PlayerBindings(0).Reset();
        gCapture.message = "Keyboard and mouse defaults restored";
        showStatus();
    });
}

void controllerMenu() {
    using fsw::input::ButtonMap;
    gCapture = {};
    gPadPlayer = 0;
    Page p("PadMenu", u"CONTROLLER", .15f, .7f);
    for (int i = 0; i < ButtonMap::kCount; ++i) {
        const float y = .155f + i * .04f;
        const std::string name = std::string("PadRow") + std::to_string(i);
        auto& l = p.put<CUIStaticControl>((name + "Static").c_str(), .17f, y + .004f, .30f, .04f,
                                          CalcStrCRC("CUIStaticControl"));
        l.justify = kJustifyLeft;
        l.textColor = 0xffffffff;
        l.text = kPadFunctions[i];
        if (ButtonMap::kBits[i] == fsw::input::kR1) l.textCRC = CalcStrCRC("menu.InGame.ControllerHelp.SoldierView");
        auto& c = p.put<PadRow>(name.c_str(), .52f, y, .30f, .037f);
        p.style(c, Art::Selector);
        c.index = i;
        c.change = [i](int d) {
            auto& map = kbmpage::PlayerButtonMap(gPadPlayer);
            if (d) {
                // Left / Right: the next physical button (the row that had it takes this one's)
                int at = 0;
                while (at < ButtonMap::kCount && ButtonMap::kBits[at] != map.source[i]) ++at;
                map.bind(i, ButtonMap::kBits[(at + ButtonMap::kCount + d) % ButtonMap::kCount]);
                MenuManager()->RefreshCurrMenu();
            }
            if (gCapture.kind == 2 && gCapture.row == i) return std::string("Press a button");
            return padLabel(map.source[i]);
        };
        c.update(0);
    }
    gStatus = &p.put<CUIStaticControl>("BindStatus", .17f, .637f, .66f, .03f, CalcStrCRC("CUIStaticControl"));
    gStatus->textColor = 0xff7ed9e1;
    gStatus->text = "";
    // whose map the rows show: player 1 (also the single player) or split screen player 2
    auto& who = p.put<Option>("PadPlayer", .19f, .69f, .30f, .07f);
    p.style(who, Art::Selector);
    who.change = [](int d) {
        if (d && !gCapture.kind) {
            gPadPlayer ^= 1;
            MenuManager()->RefreshCurrMenu();
        }
        return std::string(gPadPlayer ? "Player 2" : "Player 1");
    };
    who.update(0);
    p.finish(.69f, [] {
        kbmpage::PlayerButtonMap(gPadPlayer) = {};
        gCapture.message = std::string(gPadPlayer ? "Player 2" : "Player 1") + " controller defaults restored";
        showStatus();
    });
}
#endif
}  // namespace

void OpenDisplayMenu() {
    if (!MenuManager()->GetCurrMenu()) return;
    auto& s = DisplayOptions();
#ifdef __vita__
    Page p("VideoMenu", u"VITA SETTINGS", .20f, .61f);
    p.choice("Resolution", .23f, [&s](int d) {
        constexpr int sizes[] = {544, 450, 408, 368};
        cycle(s.internalHeight, sizes, d);
        if (d && s.internalHeight != 544) s.ps2Picture = 0;
        if (s.internalHeight == 450) return "800 x 450";
        return s.internalHeight == 408 ? "720 x 408" : s.internalHeight == 368 ? "640 x 368" : "960 x 544";
    });
    p.choice("Frame rate", .29f, [&s](int d) {
        if (d) s.fps = s.fps ? 0 : fsw::vita::defaultCap;
        if (!s.fps) return "Unlocked";
        return MMI::VBlankRate() == 50 ? "25 (locked)" : "30 (locked)";
    });
    p.slider("Brightness", .35f, 20, [&s](int d) {
        s.brightness = std::clamp(s.brightness + d * 5, 50, 150);
        return (s.brightness - 50) / 5;
    });
    fieldOfView(p, .41f);
    p.choice("Colours", .47f, labels(s.tone, {"Port", "PS2", "PC"}));
    p.toggle("Sharp fonts", .53f, s.sharpFonts);
    p.toggle("Original menu textures", .59f, fsw::game::Options().originalMenuArt, .76f);
    p.button("ExtrasButton", u"PC extras", .66f, extras, .19f);
    p.finish(.66f, [&s] {
        fsw::game::Options().originalMenuArt = PcOptions{}.originalMenuArt;
        fsw::game::Options().fieldOfView = PcOptions{}.fieldOfView;
        s.internalHeight = 544;
        s.fps = fsw::vita::defaultCap;
        s.brightness = 100;
        s.tone = DisplaySettings{}.tone;
        s.ps2Picture = 0;
        s.sharpFonts = DisplaySettings{}.sharpFonts;
    });
#else
    Page p("VideoMenu", u"VIDEO OPTIONS", .25f, .58f);
    p.slider("Brightness", .30f, 20, [&s](int d) {
        s.brightness = std::clamp(s.brightness + d * 5, 50, 150);
        return (s.brightness - 50) / 5;
    });
    fieldOfView(p, .37f);
    p.choice("Quality", .44f, [](int d) {
        auto& o = Options();
        const int current = int(o.quality());
        if (d) {
            if ((current == 2 && d > 0) || (current == 0 && d < 0)) advanced();
            else o.setQuality(Quality((current + 3 + d) % 3));
        }
        constexpr const char* names[] = {"Low", "Medium", "High", "Custom"};
        return names[int(o.quality())];
    });
    p.button("DisplayButton", u"Display", .515f, display, .19f);
    p.button("AdvancedButton", u"Advanced", .515f, advanced);
    p.button("ScalingButton", u"Rendering", .59f, scaling, .19f);
    p.button("ExtrasButton", u"PC extras", .665f, extras, .19f);
    p.finish(.665f, [&s] {
        DisplaySettings defaults;
        defaults.internalHeight = defaults.defaultHeight(s.screen.native.second);
        defaults.screen = std::move(s.screen);
        defaults.apply = std::move(s.apply);
        s = std::move(defaults);
        SetPreferredOptions({}, fsw::coop::Lockstep());
    });
#endif
}

void OpenKeyboardMenu() {
#ifndef __vita__
    if (MenuManager()->GetCurrMenu()) keyboardMenu();
#endif
}

void OpenControllerMenu() {
#ifndef __vita__
    if (MenuManager()->GetCurrMenu()) controllerMenu();
#endif
}

int RebindWaiting() {
#ifndef __vita__
    return gCapture.kind;
#else
    return 0;
#endif
}

void FinishRebind(int value, bool cancel) {
#ifndef __vita__
    if (!gCapture.kind) return;
    const int kind = gCapture.kind, row = gCapture.row;
    gCapture.kind = 0;
    if (cancel) {
        gCapture.message.clear();
    } else if (kind == 1) {
        const int moved = kbmpage::PlayerBindings(0).Bind(row, gKeySlot, value);
        const std::string command = caption(kbmpage::Info(row).label);
        gCapture.message = value == kbmpage::kNoKey ? command + caption(": cleared") :
                           moved >= 0 ? keyLabel(value) + caption(" moved from") + " " + caption(kbmpage::Info(moved).label) :
                                        command + ": " + keyLabel(value);
    } else {
        auto& map = kbmpage::PlayerButtonMap(gPadPlayer);
        const int moved = map.bind(row, uint16_t(value));
        gCapture.message = caption(kPadFunctions[row]) + ": " + padLabel(map.source[row]);
        if (moved >= 0) gCapture.message += ", " + caption(kPadFunctions[moved]) + ": " + padLabel(map.source[moved]);
    }
    showStatus();
    MenuManager()->RefreshCurrMenu();
    if (DisplayOptions().apply) DisplayOptions().apply();  // (saves fsw.ini)
#else
    (void)value;
    (void)cancel;
#endif
}

// GOG AudioMenu.csv. Sound type comes from the PAL selector.
void LayoutAudioMenu(CUIMenu& menu) {
    menu.controls.clear();
    menu.backFunction = menu.startFunction = 0;
    menu.backMenu = CalcStrCRC("OptionsMenu");
    menu.legendOn = 0;
    auto& a = AudioOptions();
    Page p("AudioMenu", u"AUDIO", .15f, .79f, &menu);
    p.menu->legendOff = 0;
    p.menu->legend[0] = {.28f, .88f};
    p.menu->legend[1] = {.61f, .88f};
    p.menu->updateFunction = CalcStrCRC("UPDATE_OPTIONS_MENU");
    p.choice("Disable sound", .18f, [&a](int d) {
        if (d) {
            a.mute = !a.mute;
            a.publish(CSettings::Get()->soundType);
        }
        return a.mute ? "On" : "Off";
    }, true);
    p.slider("Quality level", .248f, 3, [&a](int d) {
        if (d) {
            a.quality = std::clamp(a.quality + d, 0, 3);
            a.publish(CSettings::Get()->soundType);
        }
        return a.quality;
    });
    auto volume = [&](const char* name, float y, int& field, float CSettings::*member, void (*apply)(float)) {
        return &p.slider(name, y, 10, [&field, member, apply](int d) {
            int value = int(std::lround(CSettings::Get()->*member * 100));
            if (d) {
                field = value = std::clamp(value + 10 * d, 0, 100);
                apply(float(value) / 100);
            }
            return (value + 5) / 10;
        });
    };
    volume("Sound effects", .316f, a.sound, &CSettings::soundLevel, AdjustSoundLevel);
    volume("Music", .384f, a.music, &CSettings::musicLevel, AdjustMusicLevel);
    auto* speech = volume("Speech", .452f, a.speech, &CSettings::speechLevel, AdjustSpeechLevel);
    speech->activatedSound = CalcStrCRC("menu::volumesoundtest");
    p.choice("Sound type", .52f, [&a](int d) {
        // The original Dolby encoder was tied to the console driver.
        const bool stereo = CSettings::Get()->soundType != 0;
        if (d) AdjustSoundType(a.soundType = !stereo);
        return (d ? !stereo : stereo) ? "Stereo 3D" : "Mono";
    });
    p.choice("Subtitles", .588f, [&a](int d) {
        if (d) {
            HUDSubtitleManager = !HUDSubtitleManager;
            a.subtitles = HUDSubtitleManager;
            SetSubtitles(HUDSubtitleManager);
        }
        return HUDSubtitleManager ? "On" : "Off";
    });
    // QoL (replaces the PS2 language menu): the install's text languages; the choice is kept in fsw.ini.
    p.choice("Language", .656f, [](int d) {
        static const std::vector<int> languages = AvailableLanguages();
        int current = CSettings::Get()->language;
        if (d && !languages.empty()) {
            cycle(current, languages, d);
            ChangeLanguage(current);
            MenuManager()->RefreshCurrMenu();
        }
        return LanguageDisplayName(CSettings::Get()->language);
    });
    // QoL (PC VoiceEnabled): the co-op voice chat, in the left column of the
    // Defaults row where GOG's AudioMenu has DisableMultiplayerSound.
    if (fsw::coop::Voice::available()) {
        auto& voice = p.put<Option>("DisableMultiplayerSound", .19f, .73f, .30f, .07f);
        p.style(voice, Art::Selector);
        voice.change = [&a](int d) {
            if (d) {
                const int was = a.voice;
                // (no push-to-talk key on the Vita: Off / Open mic only)
                const int modes = fsw::coop::voiceDevice.pushToTalk ? 3 : 2;
                a.voice = (std::min(a.voice, modes - 1) + modes + d) % modes;
                // Android asks for the microphone here, when the player turns voice on, not at start-up.
                if (!was && a.voice && fsw::coop::voiceDevice.request) fsw::coop::voiceDevice.request();
            }
            static const char* names[] = {"Co-op voice: Off", "Co-op voice: Open mic", "Co-op voice: Push to talk"};
            return names[std::clamp(a.voice, 0, 2)];
        };
        voice.update(0);
    } else {
        auto& voice = p.put<CUIStaticControl>("DisableMultiplayerSound", .19f, .745f, .30f, .07f,
                                             CalcStrCRC("CUIStaticControl"));
        voice.justify = kJustifyLeft;
        voice.textColor = 0xffa5a5a5;
        voice.text = "Co-op voice: N/A";
    }
    p.finish(.73f, [&a] {
        a.sound = a.music = a.speech = 100;
        a.subtitles = DefaultSubtitles();  // DefaultAudioMenu: HUDSubtitleManager on in the retail build
        a.soundType = 1;
        a.mute = false;
        a.voice = 0;
        a.quality = 3;
        SetGameOptions(SettingsGameOptions());
    });
}
}  // namespace ui
