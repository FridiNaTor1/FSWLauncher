#include "ui/vr_reference.h"
#include "platform/xr_preferences.h"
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
#include <array>
#include <cmath>
#include <string>

#include "game/pc_options.h"
#include "game/players.h"
#ifndef __vita__
#include "game/vr_instructor.h"
#endif
#include "interface/crc.h"
#include "main/level.h"
#include "render/display_list.h"
#include "ui/ui_menu.h"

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
    bool live = false;  // its value may change by itself
    void update(int dir) {
        const auto value = change(dir);
        if (checkbox) {
            const auto art = value == "On" ? Art::Checked : Art::Box;
            image = OptionIcon(art, false);
            highlightImage = OptionIcon(art, true);
        } else label = LocationFromUtf8(value);
    }
    void Render() override {
        if (live) update(0);
        CUIMultipleFunctionalButton::Render();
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
    float left = .15f, share = 1;  // a narrower page: where it begins, and how much of the usual width it has
    template<class T, class... Args>
    T& put(const char* name, float x, float y, float w, float h, Args... args) {
        if (share != 1) x = left + (x - .15f) * share, w *= share;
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
    Page(const char* name, const char16_t* title, float top, float height, CUIMenu* imported = nullptr, float from = .15f, float wide = 1)
        : owned(imported ? nullptr : std::make_shared<CUIMenu>(CalcStrCRC(name))),
          menu(imported ? imported : owned.get()), left(from), share(wide) {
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
    Option& choice(const char* name, float y, Change change, bool box = false, float boxX = .53f) {
        label(name, y);
        auto& c = put<Option>(name, box ? boxX : .52f, y, box ? .04f : .30f, box ? .055f : .07f);
        style(c, Art::Selector);
        if (box) c.width = ConvertWidth(.04f);
        c.checkbox = box;
        c.change = std::move(change);
        c.update(0);
        return c;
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
        if (!defaults) {
            button("BackButton", u"Back", y, [] { MenuManager()->GoBackAMenu(true); }, .35f);
        } else {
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
        }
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

// QoL: how far a level is drawn (Options > Video > Advanced; on the Vita PC extras)
void levelOptions(Page& p, float y, float step) {
    auto& o = Options();
    p.toggle("Level fog", y, o.levelFog);
    p.choice("Draw distance", y + step, labels(o.drawDistance, {"PS2", "PC"}));
}

void defaultLevelOptions() {
    Options().levelFog = PcOptions{}.levelFog;
    Options().drawDistance = PcOptions{}.drawDistance;
}

// QoL: the "PC extras" (fsw.ini [extras]): what the PC build has that the PS2 build left out, and the port's own
// additions on top, each switchable back to the PS2 original (notes/RE.md "PC vs PS2 feature diff")
// Faster AI awareness and the body limit are taken when a mission loads (both machines of a co-op game must agree:
// fsw::ContentVersion).
void extras() {
    auto& o = Options();
    Page p("ExtrasMenu", u"PC EXTRAS", .15f, .7f);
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
#ifdef __vita__
    constexpr float top = .185f, step = .05f, gap = 0;  // (no Advanced page there: the two level options are here)
    levelOptions(p, top + 8 * step, step);
#else
    constexpr float top = .19f, step = .0565f, gap = .015f;
#endif
    gameplay("Stressed voices", top, &PcOptions::stressedVoices);
    p.toggle("Lasting bullet holes", top + step, o.lastingBulletHoles, .76f);
    p.toggle("Visible flies", top + 2 * step, o.visibleFlies, .76f);
    p.toggle("Burning buildings", top + 3 * step, o.burningBuildings, .76f);
    gameplay("Faster AI awareness", top + 4 * step, &PcOptions::fasterAiAwareness);
    gameplay("Body limit", top + 5 * step, &PcOptions::bodyLimit);
    // the PC version's window reflections and scenery props on a PS2 install upgraded with the PC data
    // (Auto: on when the PC data is installed; notes/ASSETS.md section 10)
    p.choice("PC art", top + 6 * step + gap / 2, labels(o.pcArt, {"Auto", "On", "Off"}));
    p.choice("Start-up film", top + 7 * step + gap, labels(o.startFilm, {"New", "Original", "Off"}));
    p.finish(.69f, [] {
#ifdef __vita__
        defaultLevelOptions();
#endif
        PcOptions defaults;
        auto preferred = SavedOptions();
        preferred.stressedVoices = defaults.stressedVoices;
        preferred.lastingBulletHoles = defaults.lastingBulletHoles;
        preferred.visibleFlies = defaults.visibleFlies;
        preferred.burningBuildings = defaults.burningBuildings;
        preferred.fasterAiAwareness = defaults.fasterAiAwareness;
        preferred.bodyLimit = defaults.bodyLimit;
        preferred.pcArt = defaults.pcArt;
        preferred.startFilm = defaults.startFilm;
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
    constexpr float top = .165f, step = .0605f;
    p.choice("Texture detail", top, labels(o.textureDetail, {"Lowest", "Lower", "Normal"}));
    p.choice("Environment detail", top + step, labels(o.environmentHigh, {"Low", "High"}));
    p.choice("Character detail", top + 2 * step, [&o](int d) {
        constexpr CharacterDetail levels[] = {CharacterDetail::Low, CharacterDetail::High, CharacterDetail::Highest};
        cycle(o.characterDetail, levels, d);
        return o.characterDetail == CharacterDetail::Low ? "Low" :
               o.characterDetail == CharacterDetail::Highest ? "Highest" : "High";
    });
    p.choice("Shadows", top + 3 * step, [&o](int d) {
        constexpr ShadowDetail levels[] = {ShadowDetail::Off, ShadowDetail::Low, ShadowDetail::High};
        cycle(o.shadows, levels, d);
        return o.shadows == ShadowDetail::Off ? "Off" : o.shadows == ShadowDetail::Low ? "Low" : "High";
    });
    p.toggle("Bloom", top + 4 * step, o.bloom);
    p.toggle("Dynamic lights", top + 5 * step, o.dynamicLights);
    levelOptions(p, top + 6 * step, step);
    p.finish(.665f, [] {
        Options().setQuality(Quality::High);
        defaultLevelOptions();
    });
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

// What the row in focus does, a line of two below the rows
struct Explanation : CUIStaticControl {
    using Lines = std::array<const char*, 2>;
    Explanation() : CUIStaticControl(CalcStrCRC("CUIStaticControl")) {}
    int line = 0;
    std::vector<std::pair<const CUIControl*, std::function<Lines()>>> rows;
    void Render() override {
        const auto row = std::ranges::find_if(rows, [](const auto& r) { return r.first->focused; });
        if (row == rows.end()) return;
        text = row->second()[line];
        CUIStaticControl::Render();
    }
};

// The headset: how its player sits, turns and is warned, how often its display shows a picture, what gives way when its GPU does not keep up
void headset() {
    using fsw::xr::WideHands;
    using Lines = Explanation::Lines;
    auto& prefs = fsw::xr::preferences;
    struct Row {
        const char* name;
        Change change;
        std::function<Lines()> about;
        bool box = false, live = false;
    };
    std::vector<Row> rows;
    const auto add = [&rows](const char* name, Change change, const char* first, const char* second) {
        rows.push_back({name, std::move(change), [=] { return Lines{first, second}; }});
    };
    if (!fsw::xr::refreshRates.empty()) add("Refresh rate", [&prefs](int d) -> std::string {
        std::vector<int> choices{0};
        choices.insert(choices.end(), fsw::xr::refreshRates.begin(), fsw::xr::refreshRates.end());
        cycle(prefs.refresh, choices, d);
        return prefs.refresh ? std::to_string(prefs.refresh) + " Hz" : "Default";
    }, "How often the display shows a new picture.", "Default leaves that to the headset.");
    if (fsw::xr::dynamicEyesOffered) {
        add("Dynamic resolution", labels(prefs.dynamicEyes, {"Off", "On"}), "Less sharp, down to 75%, while the headset", "cannot keep up or gets too warm.");
        rows.back().box = true;
    }
    add("Posture", [&prefs](int d) {
        if (d) prefs.seated = !fsw::xr::seated(), fsw::xr::options.seated = false;
        return fsw::xr::seated() ? "Seated" : "Standing";
    }, "Seated: your eyes are as high as your", "soldier's, your equipment hangs higher.");
    add("Turning", [&prefs](int d) {
        if (d) prefs.smoothTurn = !fsw::xr::smoothTurn(), fsw::xr::options.smooth = false;
        return fsw::xr::smoothTurn() ? "Smooth" : "Snap";
    }, "What the right stick does. Snap: 30 degrees", "at a time. Smooth: as long as you hold it.");
    // Strong covers the view for one who stands all the time, too (xr_warning.h)
    add("Under-fire warning", [&prefs](int d) -> std::string {
        int now = !prefs.pinnedWarning ? 2 : prefs.pinnedVeil ? 1 : 0;
        if (d) now = (now + d + 3) % 3, prefs.pinnedWarning = now != 2, prefs.pinnedVeil = now == 1;
        return now == 2 ? "Off" : now ? "Strong" : "Light";
    }, "Warns you while your head is above the cover.", "Strong darkens the view even if you stand.");
    if (fsw::xr::wideHandsOffered) rows.push_back({"Hands out of view", [&prefs](int d) -> std::string {
        // (refused, the way on asks the headset again)
        if (d && !(d > 0 && fsw::xr::wideHands == WideHands::Refused)) prefs.wideHands = !prefs.wideHands;
        if (d) fsw::xr::wideHands = WideHands::Off;
        return !prefs.wideHands ? "Off" : fsw::xr::wideHands == WideHands::Refused ? "Not allowed" : "On";
    }, [] {
        return fsw::xr::wideHands == WideHands::Refused ? Lines{"The headset did not allow body tracking.", "Its settings for this app can change that."} :
                                                          Lines{"Keeps your hands when the cameras can't see", "them. Uses body tracking, stores nothing."};
    }, false, true});

    const float step = rows.size() > 7 ? .0515f : .0625f, height = step * float(rows.size()) + .236f, top = .5f - .5f * height;
    Page p("HeadsetMenu", u"HEADSET", top, height);
    float y = top + .01f;
    std::vector<std::pair<const CUIControl*, std::function<Lines()>>> about;
    for (auto& row : rows) {
        auto& option = p.choice(row.name, y, std::move(row.change), row.box, .76f);
        option.live = row.live;
        about.emplace_back(&option, std::move(row.about));
        y += step;
    }
    for (int line : {0, 1}) {
        auto& l = p.put<Explanation>(line ? "Second" : "First", .19f, y + .008f + .034f * float(line), .63f, .05f);
        l.justify = kJustifyLeft;
        l.textColor = 0xffcecece;
        l.fontScaleX = l.fontScaleY = .8f;
        l.line = line;
        l.rows = about;
    }
    p.finish(y + .076f, [&prefs] {
        const fsw::xr::Preferences usual;
        prefs.refresh = usual.refresh, prefs.dynamicEyes = usual.dynamicEyes, prefs.seated = usual.seated, prefs.smoothTurn = usual.smoothTurn;
        prefs.pinnedWarning = usual.pinnedWarning, prefs.pinnedVeil = usual.pinnedVeil, prefs.wideHands = usual.wideHands;
        fsw::xr::options.seated = fsw::xr::options.smooth = false;
    });
}

void display() {
    auto& s = DisplayOptions();
    auto& o = Options();
    Page p("DisplayMenu", u"DISPLAY", .15f, .7f);
    // An Android device uses the space of the two desktop controls for the remaining rows.
    const float first = fsw::Handheld() ? .19f : .27f, step = fsw::Handheld() ? .0625f : .0525f;
    if (!fsw::Handheld()) {
        p.choice("Window mode", .16f, labels(s.mode, {"Windowed", "Borderless", "Fullscreen"}));
        p.choice("Window size", .215f, [&s](int d) {
            std::pair size{s.width, s.height};
            if (d) cycle(size, s.screen.choices(s.aspect, true), d);
            s.width = size.first;
            s.height = size.second;
            return s.width ? fsw::display::dimensions(size) : "Default";
        });
    }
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
    if (fsw::stereo::enabled || !fsw::xr::refreshRates.empty()) p.button("HeadsetButton", u"Headset", .59f, headset);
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

#ifndef __vita__
namespace {
// A line that a longer translation makes narrower, not wider than its room
struct Fitted : CUIStaticControl {
    Fitted() : CUIStaticControl(CalcStrCRC("CUIStaticControl")) {}
    void Render() override {
        const auto f=FontSysGetFont(font);
        const auto words=LocationFromUtf8(text);
        fontScaleX=.86f;
        if (f.font) fontScaleX=std::min(fontScaleX,width/std::max(.001f,ui::ConvertPixelWidth(1)*float(ui::TextWidth(*f.font,fsw::menutext::Tr(words)))));
        CUIStaticControl::Render();
    }
};
// The instructor beside the page, who makes the sign that is chosen there
struct Teaches : CUIStaticControl {
    int prompt = -1;
    Teaches() : CUIStaticControl(CalcStrCRC("CUIStaticControl")) {}
    void Render() override {
        if (auto* list = ui::DrawList()) fsw::game::instructor::page(*list, prompt, .80f, 1.0f, .50f);
    }
};
struct Browse : Option {
    bool ProcessMessage(const CUIMessage& m) override {
        if (m.msg!=kMsgLeft && m.msg!=kMsgRight && m.msg!=kMsgA) return Option::ProcessMessage(m);
        update(m.msg==kMsgLeft ? -1 : 1);
        PlaySound(activatedSound);
        return true;
    }
};
}
#endif
void OpenVrReference(bool controllers) {
#ifndef __vita__
    if (!MenuManager()->GetCurrMenu()) return;
    using namespace reference;
    auto& prefs=fsw::xr::preferences;
    const bool taught=!controllers && fsw::game::instructor::there();
    Page p(controllers ? "VRControllers" : "VRSignals",controllers ? u"VR CONTROLLERS" : u"VR HAND SIGNALS",.15f,.7f,nullptr,taught ? .085f : .15f,taught ? .77f : 1);
    Teaches* teacher=nullptr;
    if (taught) {
        // (behind the page)
        teacher=&p.put<Teaches>("Instructor",0,0,0,0);
        auto& all=p.menu->controls;
        std::rotate(all.begin(),all.end()-1,all.end());
    }
    auto line=[&](const char* key,float y,uint32_t colour) -> CUIStaticControl& {
        auto& c=p.put<Fitted>(key,.21f,y,.60f,.05f);
        c.textColor=colour;
        return c;
    };
    auto& context=line("Context",.29f,0xff7ed9e1);
    auto& motion=line("Gesture",.36f,0xffffffff);
    auto& effect=line("Result",.43f,0xffffffff);
    auto& browse=p.put<Browse>("Command",.19f,.17f,.63f,.074f);
    p.style(browse,Art::Selector);
    if (!controllers) {
        // (a pinch that marks a place sends the team there as well)
        const float box=taught ? .74f : .53f;
        p.toggle("Quick orders",.54f,prefs.quickOrders,box);
        p.toggle("Rifle at the left",.61f,prefs.leftRifle,box);
    } else line("Profile",.55f,0xff7ed9e1).text=fsw::xr::indexButtons ? "Index" : "Touch";
    browse.change=[&context,&motion,&effect,&prefs,controllers,teacher,index=0](int d) mutable {
        const auto rows=entries(controllers);
        const int count=int(rows.size());
        index=(index+d+count)%count;
        const auto& e=rows[size_t(index)];
        context.text=e.context;
        if (teacher) teacher->prompt=e.prompt;
        // (a pinch that sends at once)
        const bool quick=!controllers && prefs.quickOrders;
        effect.text=quick && e.prompt==Mark ? "The team goes there" : quick && e.prompt==Target ? "The team opens fire" : e.effect;
        motion.text=controllers ? controller(e.prompt) : guides[e.prompt].hands;
        return std::to_string(index+1)+" / "+std::to_string(count)+"   "+name(e.title,LocationCurrLanguage());
    };
    browse.update(0);
    if (controllers) p.finish(.70f,{});
    else p.finish(.69f,[&prefs] { prefs.quickOrders=prefs.leftRifle=false; });
#else
    (void)controllers;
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
