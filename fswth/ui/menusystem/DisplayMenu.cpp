#include "fswth/ui/menusystem/DisplayMenu.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "platform/display_modes.h"

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/settings.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/video/CStartFilm.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

using port_menus::AsText;
using port_menus::Copy;
using port_menus::Place;

namespace {

using fsw::window::Mode;
using settings::HUDShape;

constexpr TLanguage s_Languages[] = {LANGUAGE_ENGLISH, LANGUAGE_GERMAN, LANGUAGE_FRENCH, LANGUAGE_ITALIAN};

bool g_SizeChosen;  // but not used yet: a full screen changes its mode only when the choice is made

void Use(const settings::Display &display, bool bWindow) {
    settings::Change(display);
    display::SetRate(display.fps, display.vsync, display.smooth);
    display::SetShape(fsw::display::ratios[display.aspect]);
    if (bWindow)
        display::SetWindow(display.mode, display.width, display.height);
}

void UseSize() {
    if (g_SizeChosen)
        Use(settings::Current(), true);
    g_SizeChosen = false;
}

template <typename T, size_t N>
T Next(const T (&values)[N], T value, int step) {
    const auto at = std::find(std::begin(values), std::end(values), value);
    const int index = at == std::end(values) ? 0 : static_cast<int>(at - std::begin(values));
    return values[(index + step + static_cast<int>(N)) % static_cast<int>(N)];
}

const wchar *Text(const std::string &text) {
    static std::u16string line;
    line.assign(text.begin(), text.end());
    return line.c_str();
}

// Window
void ChangeMode(int step) {
    static constexpr Mode modes[] = {Mode::Windowed, Mode::Borderless, Mode::Fullscreen};
    settings::Display display = settings::Current();
    display.mode = Next(modes, display.mode, step);
    Use(display, true);
    g_SizeChosen = false;
}

const wchar *ModeText(CRC) {
    const Mode mode = settings::Current().mode;
    return LocationGetString(mode == Mode::Windowed ? "ui.port.display.windowed"
                    : mode == Mode::Borderless      ? "ui.port.display.borderless"
                                                    : "ui.port.display.fullscreen");
}

// The picture's shape; a size that was chosen for the window goes with it
void ChangeAspect(int step) {
    settings::Display display = settings::Current();
    constexpr int COUNT = static_cast<int>(std::size(fsw::display::ratios));
    display.aspect = (display.aspect + step + COUNT) % COUNT;
    const bool bSize = display.height && display.mode != Mode::Borderless;
    if (const auto sizes = display::GetSizes(display.aspect); bSize && sizes.size() > 1)
        std::tie(display.width, display.height) = *std::min_element(sizes.begin() + 1, sizes.end(), [&](const auto &a, const auto &b) {
            return std::abs(a.second - display.height) < std::abs(b.second - display.height);
        });
    Use(display, bSize);
    g_SizeChosen = false;
}

const wchar *AspectText(CRC) {
    const int aspect = settings::Current().aspect;
    return aspect ? Text(fsw::display::aspects[static_cast<size_t>(aspect)]) : LocationGetString("ui.port.display.wholescreen");
}

// Resolution; a window without a border always has the desktop's
bool HasSize() {
    return settings::Current().mode != Mode::Borderless;
}

void ChangeSize(int step) {
    if (!HasSize())
        return;
    settings::Display display = settings::Current();
    const std::vector<std::pair<int, int>> sizes = display::GetSizes(display.aspect);  // the first is 0 0
    const auto at = std::find(sizes.begin(), sizes.end(), std::pair(display.width, display.height));
    const int count = static_cast<int>(sizes.size()), index = at == sizes.end() ? 0 : static_cast<int>(at - sizes.begin());
    std::tie(display.width, display.height) = sizes[static_cast<size_t>((index + step + count) % count)];
    settings::Change(display);
    g_SizeChosen = true;
}

const wchar *SizeText(CRC) {
    const settings::Display &display = settings::Current();
    if (!HasSize() || !display.width)
        return LocationGetString(display.mode == Mode::Windowed ? "ui.port.display.standard" : "ui.port.display.desktop");
    return Text(std::to_string(display.width) + " x " + std::to_string(display.height));
}

// Pictures. What the file has besides (another limit, no vsync) counts as the nearest choice, as in the launcher
int RateIndex() {
    const settings::Display &display = settings::Current();
    return fsw::display::rateIndex(display.fps, display.vsync);
}

void ChangeRate(int step) {
    settings::Display display = settings::Current();
    constexpr int COUNT = static_cast<int>(std::size(fsw::display::rates));
    const auto &rate = fsw::display::rates[(RateIndex() + step + COUNT) % COUNT];
    display.fps = rate.fps;
    display.vsync = rate.vsync;
    Use(display, false);
}

const wchar *RateText(CRC) {
    const auto &rate = fsw::display::rates[RateIndex()];
    if (rate.fps)
        return Text(std::to_string(rate.fps));
    return LocationGetString(rate.vsync ? "ui.port.display.displayrate" : "ui.port.display.unlimited");
}

void ChangeSmooth(int) {
    settings::Display display = settings::Current();
    display.smooth = !display.smooth;
    Use(display, false);
}

bool SmoothVisible(unsigned int, CUIControl *) {
    return settings::Current().smooth;
}

// Language. The level's own texts were read with it, so it is only changed outside of a mission
void ChangeLanguage(int step) {
    if (CMenuSystem::Get().IsInGame())
        return;
    settings::Display display = settings::Current();
    display.language = Next(s_Languages, LocationCurrLanguage(), step);
    settings::Change(display);
    LocationSetLanguage(display.language);
    CBackGroundUI::RegisterStrings();  // the sign-in line stands on every page and is only looked up here
}

const wchar *LanguageText(CRC) {
    return LocationGetString("ui.port.display.thislanguage");
}

template <auto MEMBER>
void ChangeSwitch(int) {
    settings::Display display = settings::Current();
    display.*MEMBER = !(display.*MEMBER);
    settings::Change(display);
}

template <auto MEMBER>
bool SwitchVisible(unsigned int, CUIControl *) {
    return settings::Current().*MEMBER;
}

// The page of the picture
void ChangeHUD(int step) {
    static constexpr HUDShape shapes[] = {HUDShape::Ratio4x3, HUDShape::Ratio16x10, HUDShape::Ratio16x9, HUDShape::Screen};
    settings::Display display = settings::Current();
    display.hudShape = Next(shapes, display.hudShape, step);
    settings::Change(display);
}

const wchar *HUDText(CRC) {
    switch (settings::Current().hudShape) {
    case HUDShape::Ratio16x9: return Text("16:9");
    case HUDShape::Ratio16x10: return Text("16:10");
    case HUDShape::Screen: return LocationGetString("ui.port.display.wholescreen");
    default: return Text("4:3");
    }
}

void ChangeView(int step) {
    settings::Display display = settings::Current();
    display.fieldOfView = std::clamp(display.fieldOfView + step * 5, settings::kOriginalFieldOfView, settings::kWidestFieldOfView);
    settings::Change(display);
}

const wchar *ViewText(CRC) {
    return Text(std::to_string(settings::Current().fieldOfView));
}

void ChangeSamples(int step) {
    static constexpr int samples[] = {1, 2, 4, 8};
    settings::Display display = settings::Current();
    const int most = display::GetMaxSamples();
    do
        display.picture.samples = Next(samples, display.picture.samples, step);
    while (display.picture.samples > most);
    settings::Change(display);
}

const wchar *SamplesText(CRC) {
    const int samples = settings::Current().picture.samples;
    return samples > 1 ? Text(std::to_string(samples) + "x MSAA") : LocationGetString("ui.port.display.off");
}

// The page of the rendering. Dynamic resolution and FSR set the scale themselves, as in the first game
void ChangeFSR(int) {
    settings::Display display = settings::Current();
    display.picture.fsr = !display.picture.fsr;
    settings::Change(display);
}

bool FSRVisible(unsigned int, CUIControl *) {
    return settings::Current().picture.fsr;
}

void ChangeTarget(int step) {
    static constexpr int rates[] = {25, 30, 40, 50, 60, 90, 120};
    settings::Display display = settings::Current();
    display.targetFps = Next(rates, display.targetFps, step);
    settings::Change(display);
}

const wchar *TargetText(CRC) {
    return Text(std::to_string(settings::Current().targetFps));
}

constexpr int s_Scales[] = {50, 60, 67, 75, 80, 90, 100};

void ChangeMinimum(int step) {
    settings::Display display = settings::Current();
    display.picture.minimumScale = Next(s_Scales, display.picture.minimumScale, step);
    settings::Change(display);
}

const wchar *MinimumText(CRC) {
    return Text(std::to_string(settings::Current().picture.minimumScale) + "%");
}

void ChangeScale(int step) {
    settings::Display display = settings::Current();
    if (display.dynamic || display.picture.fsr)
        return;
    display.picture.scale = Next(s_Scales, display.picture.scale, step);
    settings::Change(display);
}

const wchar *ScaleText(CRC) {
    const settings::Display &display = settings::Current();
    return display.dynamic ? LocationGetString("ui.port.display.isdynamic")
           : display.picture.fsr ? Text("FSR 1") : Text(std::to_string(display.picture.scale) + "%");
}

void ChangeAnisotropy(int step) {
    static constexpr int values[] = {1, 2, 4, 8, 16};
    settings::Display display = settings::Current();
    display.picture.anisotropy = Next(values, display.picture.anisotropy, step);
    settings::Change(display);
}

const wchar *AnisotropyText(CRC) {
    return Text(std::to_string(settings::Current().picture.anisotropy) + "x");
}

template <auto MEMBER>
void ChangeDetail(int) {
    settings::Display display = settings::Current();
    display.details.*MEMBER = !(display.details.*MEMBER);
    settings::Change(display);
}

template <auto MEMBER>
bool DetailVisible(unsigned int, CUIControl *) {
    return settings::Current().details.*MEMBER;
}

// What comes before the title from the next start on
void ChangeStartFilm(int step) {
    settings::Display display = settings::Current();
    static constexpr fsw::StartFilm films[] = {fsw::StartFilm::New, fsw::StartFilm::Original, fsw::StartFilm::Off};
    display.startFilm = Next(films, display.startFilm, step);
    settings::Change(display);
}

const wchar *StartFilmText(CRC) {
    const fsw::StartFilm film = CStartFilm::Choice();
    return LocationGetString(film == fsw::StartFilm::New ? "ui.port.display.new"
                    : film == fsw::StartFilm::Original   ? "ui.port.display.original"
                                                         : "ui.port.display.off");
}

struct Item {
    const char *name, *label;
    void (*change)(int step);
    const wchar *(*text)(CRC);                      // a selector's value
    bool (*checked)(unsigned int, CUIControl *);    // or a check box
};

constexpr Item s_Items[] = {
    {"WindowMode", "ui.port.display.window", ChangeMode, ModeText, nullptr},
    {"AspectRatio", "ui.port.display.aspect", ChangeAspect, AspectText, nullptr},
    {"Resolution", "ui.port.display.resolution", ChangeSize, SizeText, nullptr},
    {"FrameRate", "ui.port.display.framerate", ChangeRate, RateText, nullptr},
    {"SmoothMotion", "ui.port.display.smooth", ChangeSmooth, nullptr, SmoothVisible},
    {"Language", "ui.port.display.language", ChangeLanguage, LanguageText, nullptr},
    {"Picture", "ui.port.display.picture", nullptr, nullptr, nullptr},  // another page
    {"SharpFonts", "ui.port.display.sharpfonts", ChangeSwitch<&settings::Display::sharpFonts>, nullptr,
            SwitchVisible<&settings::Display::sharpFonts>},
    {"HUDShape", "ui.port.display.hud", ChangeHUD, HUDText, nullptr},
    {"FieldOfView", "ui.port.display.view", ChangeView, ViewText, nullptr},
    {"AntiAliasing", "ui.port.display.antialiasing", ChangeSamples, SamplesText, nullptr},
    {"Rendering", "ui.port.display.rendering", nullptr, nullptr, nullptr},
    {"Details", "ui.port.display.details", nullptr, nullptr, nullptr},
    {"DynamicResolution", "ui.port.display.dynamic", ChangeSwitch<&settings::Display::dynamic>, nullptr,
            SwitchVisible<&settings::Display::dynamic>},
    {"TargetRate", "ui.port.display.target", ChangeTarget, TargetText, nullptr},
    {"MinimumScale", "ui.port.display.minimum", ChangeMinimum, MinimumText, nullptr},
    {"RenderScale", "ui.port.display.scale", ChangeScale, ScaleText, nullptr},
    {"FSR", "ui.port.display.fsr", ChangeFSR, nullptr, FSRVisible},
    {"Anisotropy", "ui.port.display.anisotropy", ChangeAnisotropy, AnisotropyText, nullptr},
    {"Shadows", "ui.port.display.shadows", ChangeDetail<&CSceneManager::Details::shadows>, nullptr,
            DetailVisible<&CSceneManager::Details::shadows>},
    {"Bloom", "ui.port.display.bloom", ChangeDetail<&CSceneManager::Details::bloom>, nullptr,
            DetailVisible<&CSceneManager::Details::bloom>},
    {"Specular", "ui.port.display.specular", ChangeDetail<&CSceneManager::Details::specular>, nullptr,
            DetailVisible<&CSceneManager::Details::specular>},
    {"StartFilm", "ui.port.display.startfilm", ChangeStartFilm, StartFilmText, nullptr},
};
// Where the pages begin; an item without a value opens another one
#ifdef __ANDROID__
constexpr size_t s_First = 3;  // no window there
#else
constexpr size_t s_First = 0;
#endif
constexpr size_t s_Pages[] = {s_First, 7, 13, 19, std::size(s_Items)};

template <size_t I>
void ItemUpdate(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (!bSelected) {
        if (s_Items[I].change == ChangeSize)
            UseSize();
        return;
    }
    CUIInputSystem &input = CUIInputSystem::Get();
    const bool bAccept = input.QueryAndClearEvent(CUIInputSystem::eAction) ||
            input.QueryAndClearEvent(CUIInputSystem::eStart);
    if (bAccept && g_SizeChosen)
        UseSize();
    else if (bAccept || input.QueryAndClearEvent(CUIInputSystem::eRight))
        s_Items[I].change(1);
    else if (input.QueryAndClearEvent(CUIInputSystem::eLeft))
        s_Items[I].change(-1);
}

constexpr bool HasChange(const auto &item) {
    return item.change != nullptr;
}

template <size_t I>
constexpr auto UpdateOf() {
    if constexpr (!HasChange(s_Items[I]))
        return static_cast<decltype(&ItemUpdate<0>)>(nullptr);
    else
        return ItemUpdate<I>;
}

template <size_t... I>
constexpr auto Updates(std::index_sequence<I...>) {
    return std::array{UpdateOf<I>()...};
}

const auto s_ItemUpdates = Updates(std::make_index_sequence<std::size(s_Items)>());

}  // namespace

static CUIMenu *MakePage(CRC name, CRC heading, DisplayPage page) {
    CUIMenu *pMenu = port_menus::MakePage(name, heading);
    if (!pMenu)
        return nullptr;
    CUIMenuItemList *pList = pMenu->GetMenuItemList();
    for (size_t i = s_Pages[static_cast<size_t>(page)]; i < s_Pages[static_cast<size_t>(page) + 1]; i++) {
        const Item &item = s_Items[i];
        const CRC itemName(item.name), label(item.label);
        pList->AddChild(!item.change ? port_menus::MakeEntry(itemName, label)
                        : item.text  ? port_menus::MakeSelector(itemName, label, item.text, s_ItemUpdates[i])
                                     : port_menus::MakeCheckBox(itemName, label, item.checked, s_ItemUpdates[i]));
    }
    if (s_Pages[static_cast<size_t>(page) + 1] - s_Pages[static_cast<size_t>(page)] > 6)
        pList->SetChildOffset(26.0f);  // seven in the room of six
    pList->SetSelectedItem(0);
    CUIMenuManager::Get().AddMenu(pMenu);
    return pMenu;
}

int PageBehind(DisplayPage page, int selected) {
    const size_t first = s_Pages[static_cast<size_t>(page)], end = s_Pages[static_cast<size_t>(page) + 1];
    const size_t at = first + static_cast<size_t>(std::max(selected, 0));
    if (at >= end || s_Items[at].change)
        return 0;
    return 1 + static_cast<int>(std::count_if(s_Items + first, s_Items + at, [](const Item &item) { return !item.change; }));
}

void AddDisplayMenu() {
    CUIMenu *pOptions = FindMenu(CRC("OptionsUI"));
    if (!pOptions || FindMenu(CRC("VideoOptionsResolutionUI")))
        return;
    if (!MakePage(CRC("VideoOptionsResolutionUI"), CRC("ui.port.display.heading"), DisplayPage::Window))
        return;
    MakePage(CRC("VideoOptionsAdvancedUI"), CRC("ui.port.display.pictureheading"), DisplayPage::Picture);
    MakePage(CRC("RenderingOptionsUI"), CRC("ui.port.display.renderingheading"), DisplayPage::Rendering);
    MakePage(CRC("DetailOptionsUI"), CRC("ui.port.display.detailsheading"), DisplayPage::Details);

    // Options: audio, video | controls, display
    CUIMenuItemList *pEntries = pOptions->GetMenuItemList();
    CUIControl *pItem = Copy(pEntries->GetChild(1), CUIMenuManager::CreateControl(pEntries->GetChild(1)->GetType()));
    pItem->SetNameCRC(CRC("Display"));
    AsText(pItem)->SetKeyCRC(CRC("ui.port.display.entry"));
    pEntries->AddChild(pItem);
    pEntries->SetChildOffset(0.0f);
    pEntries->SetItemPlacementForScroll(true);
    pEntries->SetItemsInColumn(2);
    for (int i = 0; i < 4; i++)
        Place(pEntries->GetChild(i), i < 2 ? -70.0f : 70.0f, i % 2 ? 25.0f : 0.0f);
}

void RestorePictureDefaults() {
    const settings::Display standard = settings::Standard();
    settings::Display display = settings::Current();
    display.sharpFonts = standard.sharpFonts;
    display.hudShape = standard.hudShape;
    display.fieldOfView = standard.fieldOfView;
    display.picture.samples = standard.picture.samples;
    settings::Change(display);
}

void RestoreRenderingDefaults() {
    const settings::Display standard = settings::Standard();
    settings::Display display = settings::Current();
    const int samples = display.picture.samples;
    display.picture = standard.picture;
    display.picture.samples = samples;
    display.dynamic = standard.dynamic;
    display.targetFps = standard.targetFps;
    settings::Change(display);
}

void RestoreDetailDefaults() {
    settings::Display display = settings::Current();
    display.details = {};
    display.startFilm = settings::Standard().startFilm;
    settings::Change(display);
}

void RestoreDisplayDefaults() {
    const settings::Display standard = settings::Standard();
    settings::Display display = settings::Current();
    display.width = standard.width;
    display.height = standard.height;
    display.mode = standard.mode;
    display.aspect = standard.aspect;
    display.vsync = standard.vsync;
    display.fps = standard.fps;
    display.smooth = standard.smooth;
    g_SizeChosen = false;
    Use(display, true);
}

void LeaveDisplayMenu() {
    UseSize();
    SaveSettings();
}

}  // namespace fswth
