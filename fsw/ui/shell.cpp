#include "dev_switch.h"
#include "main/cycle.h"
#include "platform/frame_profile.h"
// ShellHandler, the message boxes, CUIFunctionHelper / CProfileHelper and the CSV helper switches (see shell.h).
#include "ui/bind_menu.h"
#include "ui/display_menu.h"
#include "ui/audio_menu.h"
#include "managers/cheat_code_manager.h"
#include "ui/shell.h"
#include "game/players.h"
#include "game/input_map.h"
#include "game/kbm_bindings.h"
#include "network/account.h"
#include "network/session.h"
#include "network/sign_in.h"
#include "script/script.h"
#include "script/checkpoint.h"
#include "ui/online_menu.h"
#include "ui/live_menu.h"
#include "ui/friends_menu.h"
#include "ui/cross_save.h"
#include "ui/multiplayer.h"
#include "ui/map_zoom.h"
#include "import/pc/files.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <thread>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/controller_reconnect.h"
#include "main/mission_handler.h"
#include "main/level.h"
#include "main/location.h"
#include "main/settings.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "import/ps2/texture.h"
#include "render/display_list.h"
#include "render/frame_layout.h"
#include "sound/sound_engine.h"
#include "ui/profile.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"
#include "ui/ui_video.h"
#include "utility/zero_file.h"
#include "zero/input.h"

using namespace fsw::render;

void RefreshMainMenu();
void RefreshPlayMenu();

int Waiting = 1, Retry = 0, Yes = 0;  // 0x70e180 (gp-0x7970) / gp-0x796c / 0x7105c0
void DoReturn() { Waiting = Yes = Retry = 0; }
void DoRetry() { Waiting = 0, Retry = 1; }
void DoYes() { Waiting = 0, Yes = 1; }

bool HUDSubtitleManager = false;

namespace {

uint32_t Crc(const char* s) { return CalcStrCRC(s); }

CUIControl* Ctl(const char* name) { return MenuManager()->FindControl(Crc(name)); }

// CUIMenu::SetProperty on the current menu with a crc value (the original's CVariant::SetCRC + SetProperty)
void MenuCRC(const char* prop, uint32_t value) {
    if (CUIMenu* m = MenuManager()->GetCurrMenu()) {
        CVariant v;
        v.SetCRC(value);
        m->SetProperty(Crc(prop), v);
    }
}
void MenuFloat(const char* prop, float value) {
    if (CUIMenu* m = MenuManager()->GetCurrMenu()) {
        CVariant v;
        v.SetFloat(value);
        m->SetProperty(Crc(prop), v);
    }
}

void SetInt(CUIControl* c, const char* prop, int v) {
    if (c) c->SetProperty(Crc(prop), v);
}
void SetCrc(CUIControl* c, const char* prop, const char* name) { SetInt(c, prop, int(Crc(name))); }
// AppendItem / AddImage / AddString / AddMenu for one selector item
void AddSelectorItem(CUIControl* c, uint32_t item, uint32_t image, uint32_t string, uint32_t menu) {
    SetInt(c, "AppendItem", int(item));
    SetInt(c, "AddImage", int(image));
    SetInt(c, "AddString", int(string));
    SetInt(c, "AddMenu", int(menu));
}

// CInput::GetGamepadFromButton: the first pad (1..4) holding the button, 0 if none
int GamepadFromButton(int button) {
    for (int c = 0; c < 4; ++c) {
        const uint8_t* b = Input::ControllerButtons(c);
        if (b && b[button]) return c + 1;
    }
    return 0;
}

// ---- the message boxes (UIMessageBox.cpp) ----

struct MessageBox {           // 0x50 bytes at 0x724870
    uint32_t header = 0, text = 0, flags = 0;
    UIMBCallback update;      // +0x0c / +0x18
    UIMBCallback timeout;     // +0x24 / +0x28
    float timeoutSeconds = 0; // +0x2c
    float elapsed = 0;        // +0x30
    std::optional<uint32_t> partnerWaitStart;
    int buttons = 0;          // +0x34
    UIMBCallback cb[2];       // +0x38 / +0x40
    CUIControl* control[2] = {};  // +0x48
};
constexpr int kMaxBoxes = 6;
MessageBox gBoxes[kMaxBoxes];
int gBoxCount = 0;  // gp-0x765c

MessageBox* TopBox() { return gBoxCount > 0 ? &gBoxes[gBoxCount - 1] : nullptr; }

// CUIMessageBox::AddButton 0x490bb8
void AddButton(MessageBox& b, UIMBCallback cb, const char* text) {
    static const uint32_t kButtons[2] = {0x9297a8e8u /*TheButton1*/, 0x9fd48e31u /*TheButton2*/};  // 0x4fe178
    if (b.buttons == 2) return;
    CUIControl* c = MenuManager()->FindControl(kButtons[b.buttons]);
    if (!c) return;
    b.control[b.buttons] = c;
    b.cb[b.buttons] = std::move(cb);
    SetCrc(c, "Text", text);
    SetInt(c, "Hidden", 0);
    c->SetProperty(Crc("YPos"), (b.flags & 0x80) ? 2.0f : 0.68f);
    ++b.buttons;
}

// a button's callback: the box closes first unless flag 0x20 keeps it (the callback is copied: closing frees the slot)
void RunButton(MessageBox* b, int i) {
    UIMBCallback cb = b->cb[i];
    if (!cb) {
        UIMessageBoxClose();
        return;
    }
    if (!(b->flags & 0x20)) UIMessageBoxClose();
    cb();
}

// ---- ShellHandler state ----

std::shared_ptr<CSoundController> gShellMusic;  // gp-0x6500
bool gReturning = false;                         // gp-0x6507 (ShellHandler::Init's second argument)
bool gRebootPending = false;                     // launchFlag
bool gPlatformStopped = false;                   // MMI::WaitVSync returned false (window closed, --frames)
bool gDevDeploying = false;                      // dev only: FSW_DEV_DEPLOY confirms the profile's message boxes
bool gDevDeployRun = false;                      // dev only: this run was started by FSW_DEV_DEPLOY (its save prompts)
int gRebootReason = 0;
uint32_t gMenuNotice = 0;  // LeaveMission's text, until the menu shows it
char gRebootPath[0x800] = {};
int gPresetLanguage = 0;
int gSystemLanguage = 0;
bool gLanguageChosen = false;
bool gLanguageMenu = false;  // fsw.ini [developer] language_menu: the recorded routes' PS2 flow

// ---- CProfileHelper state ----

int ZoomDelay = 0x14, ZoomDelay2 = 0;  // gp-0x539c..
bool LastCard = false;
char gOldProfileName[0x10] = {};       // DAT_00722c60

// ---- the options menus (MenuHelper.cpp) ----

CGameOptions gOptionsStatic, gOptionsWork;  // gOMSavedOptionsStatic 0x7225d0 / gOMSavedOptionsWork 0x7225f8
int gOptionsSubMenu = 0;                    // gp-0x7808: 0 options, 2 controls
bool gOptionsMusicPaused = false;           // gp-0x7804

int gMapZoomCounter = 0;  // gp-0x7778
int gMapZoomReason = 0;   // gp-0x777c

}  // namespace

void SetPresetLanguage(int language) { gPresetLanguage = language; }
namespace {
std::string gDevDeploySpec;  // dev only: SetDevDeploy (fsw.ini [trace] deploy on the Vita)
}
void SetDevDeploy(const std::string& spec) { gDevDeploySpec = spec; }
void SetSystemLanguage(int language) { gSystemLanguage = language; }
void SetLanguageMenu(bool show) { gLanguageMenu = show; }
const char* ChosenLanguageCode() { return gLanguageChosen ? LanguageCode(gPresetLanguage) : ""; }

// ---- message boxes ----

// 0x1e66d8 (the first box over a running game takes the input: a button already held doesn't answer it. The recording
// is frozen by MissionHandler::Pause at the blocking tick)
void UIMessageBox(uint32_t header, uint32_t text, uint32_t flags, UIMBCallback cb1, UIMBCallback cb2,
                  UIMBCallback update, UIMBCallback timeout, float timeoutSeconds) {
    if (flags & 0x80) flags |= 3;
    if (gBoxCount == kMaxBoxes) return;
    fsw::MapZoom::Silence();
    // (cGpffff89a9, the online popup mode, forces flags 0x10: no network here)
    if (!CSettings::Get()->inShell && MenuManager()->GetMenuCount() == 0) {
        MenuManager()->ClearMenuStack();
        MenuManager()->SetFlags(3);
        UIInputManager()->FocusChange();
        MenuManager()->RefreshCurrMenu();
    }
    MenuManager()->LaunchMenu(Crc("MessageBoxMenu"), 0, 1, 1);
    CUIControl* h = Ctl("TheHeader");
    CUIControl* t = Ctl("TheText");
    CUIControl* b2 = Ctl("TheButton2");
    if (h) header ? SetInt(h, "Text", int(header)) : SetInt(h, "Hidden", 1);
    if (t) text ? SetInt(t, "Text", int(text)) : SetInt(t, "Hidden", 1);
    MessageBox& b = gBoxes[gBoxCount++];
    b = MessageBox();
    b.header = header, b.text = text, b.flags = flags;
    b.update = std::move(update);
    b.timeout = std::move(timeout);
    b.timeoutSeconds = timeoutSeconds;
    if (flags & 1) AddButton(b, cb1, (flags & 2) ? "menu.Globals.OK" : "menu.Globals.Continue");
    // 0x1e6ba8 also adds Cancel after OK. UIMB_Back needs both slots.
    if (b.flags & 2) AddButton(b, cb2, "menu.Globals.Cancel");
    if (b.flags & 4) AddButton(b, cb1, "menu.Globals.Yes");
    if (b.flags & 8) AddButton(b, cb2, "menu.Globals.No");
    if (b.buttons == 1 && b.control[0]) b.control[0]->SetProperty(Crc("XPos"), 0.375f);
    if ((b.flags & 0x40) && b.buttons == 2)
        if (CUIMenu* m = MenuManager()->GetCurrMenu()) m->SetFocusControl(b2);
    MenuCRC("GlobalButtonLegendOff", Crc("AB"));
}

bool UIMessageBoxIsSuppressing() {
    const auto* box = TopBox();
    return box && (box->flags & 0x100);
}

// 0x1e7240
void UIMessageBoxClose() {
    if (gBoxCount == 0) return;
    if (!CSettings::Get()->inShell && MenuManager()->GetMenuCount() == 1) {
        MenuManager()->LaunchMenu(0, 0, 0, 1);
        // The button that answered stays the box's until it is up: the HUD would take its release for the team's facing.
        UIInputManager()->FocusChange();
        MenuManager()->RefreshCurrMenu();
        MenuManager()->ClearMenuStack();
        return;
    }
    --gBoxCount;
    MenuManager()->GoBackAMenu(true);
}

void UIMessageBoxReduceCountBy(int n) { gBoxCount -= std::min(n, gBoxCount); }
void UIMessageBoxSysReset() { gBoxCount = 0; }

static bool gUnsaved = false, gUnsavedNews = false;

void UIOptionsSaved(bool saved) {
    gUnsavedNews = !saved && (gUnsavedNews || !gUnsaved);
    gUnsaved = !saved;
}

void UIOptionsUpdate() {
    if (!gUnsavedNews || !MenuManager()->GetCurrMenu() || MenuManager()->GetCurrentMenuCRC() == Crc("MessageBoxMenu"))
        return;
    gUnsavedNews = false;
    UIMessageBox(Crc("menu.Error.SaveFail"), Crc("menu.port.options.Unsaved"), 1);
}

// 0x1e7410 (the popup animation runs only with the GameSpy popup flag: not here; flag 0x200 waits for a memory
// card, which is always there)
void UIMB_SysUpdate(float dt) {
    MessageBox* b = TopBox();
    if (!b || MenuManager()->GetCurrentMenuCRC() != Crc("MessageBoxMenu")) return;
    const float t = b->elapsed;
    b->elapsed = t + dt;
    if (b->timeoutSeconds != 0.0f && b->timeoutSeconds < t + dt) {
        UIMBCallback cb = b->timeout;
        if (!cb) {
            UIMessageBoxClose();
            return;
        }
        if (!(b->flags & 0x20)) UIMessageBoxClose();
        cb();
        return;
    }
    if (b->update) {
        UIMBCallback cb = b->update;
        cb();
    }
}

void UIMB_Back() {
    MessageBox* b = TopBox();
    if (!b || b->buttons == 1 || !(b->flags & 0x80)) return;
    RunButton(b, 1);
}

void UIMB_Button1Pressed() {
    MessageBox* b = TopBox();
    if (!b || b->buttons == 0) return;
    RunButton(b, 0);
}

void UIMB_Button2Pressed() {
    MessageBox* b = TopBox();
    if (!b || b->buttons == 0) return;
    RunButton(b, (b->flags & 0x80) ? 0 : 1);
}

// ---- the menu loops ----

void ProcessMenuAndWait(bool zoom) {
    Waiting = 1;
    Retry = 0;
    const bool wasBlocking = MenuManager()->Flags() & 1;
    if (!wasBlocking) MenuManager()->SetFlags(1);
    // dev only: FSW_DEV_CONFIRM_SAVES=1 answers every question with its first button (a save point, the profile, what the
    // campaign unlocked), for scripted runs of several chapters
    const char* confirm = fsw::DevSwitch("FSW_DEV_CONFIRM_SAVES");
    if (fsw::cycle::shell || gDevDeploying || (confirm && *confirm == '1')) UIMB_Button1Pressed();
    auto* reconnect = ControllerReconnectManager::Get();
    const bool suppressed = reconnect->IsSupressed();
    if (Waiting) reconnect->SetSupressed(false);  // 0x168180
    {
        CUIMenuManager::NestedFrames nested;
        while (Waiting != 0)
            if (!ShellHandler::Process()) break;  // (the platform stopped: --frames / window closed)
    }
    reconnect->SetSupressed(suppressed);
    if (!wasBlocking) MenuManager()->ClearFlags(1);
    if (zoom) WaitForZoom();
}

void MMI_ProcessMenu(int frames) {
    const bool wasBlocking = MenuManager()->Flags() & 1;
    if (!wasBlocking) MenuManager()->SetFlags(1);
    auto* reconnect = ControllerReconnectManager::Get();
    const bool suppressed = reconnect->IsSupressed();
    if (frames > 1) reconnect->SetSupressed(true);  // 0x1682e0
    {
        CUIMenuManager::NestedFrames nested;
        for (; frames != 0; --frames)
            if (!ShellHandler::Process()) break;
    }
    reconnect->SetSupressed(suppressed);
    if (!wasBlocking) MenuManager()->ClearFlags(1);
}

void WaitForZoom() {
    do {
        MMI_ProcessMenu(1);
    } while (CUIIcon3D::Zooming() && !gRebootPending && MMI::BOLTVBlankCount != 0xffffffffu);
}

namespace {
// CBonusManager's table 0x4fe138, indexed by the low eight bits of profile +0x18.
struct BonusEntry { uint32_t title; const char* video; };
constexpr BonusEntry kBonuses[] = {
    {0x1086058e, "Training1.stream"}, {0x1dc52357, "Training2.stream"},
    {0x19043ee0, "Training3.stream"}, {0x07436ee5, "Training4.stream"},
    {0x03827352, "Training5.stream"}, {0x843ce429, "FSWCONCEPT.stream"},
    {0x6257de24, "FSWINTRO.stream"},  {0xbe30957a, "FSWOUTRO.stream"},
};
int selectedBonus = 0;

uint32_t& BonusMask() {
    auto* profiles = CProfileManager::Get();
    return profiles->Profile(profiles->GetCurrentProfileIdx()).field18;
}
// Rewards use PAL bit positions on every install. Region-specific
// promotional movies never consume a reward bit or a list row.
uint32_t VisibleBonuses() {
    return CCheatCodeManager::Get()->previewBonuses ? 0xff : BonusMask() & 0xff;
}
}  // namespace

bool UnlockBonus(unsigned index) {
    if (index >= std::size(kBonuses)) return false;
    const auto bit = 1u << index;
    auto& mask = BonusMask();
    if (mask & bit) return false;
    mask |= bit;
    return true;
}

uint32_t SelectedBonusVideo() {
    int row = 0;
    const auto bonuses = std::span{kBonuses};
    const auto visible = VisibleBonuses();
    for (unsigned i = 0; i < bonuses.size(); ++i)
        if ((visible & (1u << i)) && row++ == selectedBonus) return Crc(bonuses[i].video);
    return 0;
}

// ---- the options setters ----

void AdjustSoundType(int v) {
    ui::AudioOptions().publish(v);
    CSettings::Get()->soundType = v;  // (and _data_startbolt: the IOP sound driver's output mode)
}
void SetSubtitles(bool on) { CSettings::Get()->subtitles = on ? 1 : 0; }
void AdjustReplays(int v) { CSettings::Get()->saveReplays = v; }  // (MMI_SaveReplays)

// MissionHandler::ProcessSavepoints 0x174340. The second button is selected.
bool RequestCheckpointSave(Checkpoint point, const char* label) {
    if (point == Checkpoint::Training) {
        UIMessageBox(0, Crc("menu.InGame.saving.TrainingSaveWarning"), 0x4c, DoYes, DoReturn);
        Yes = 0;
        ProcessMenuAndWait(true);
        return Yes != 0;
    }
    const auto key = Crc("menu.InGame.SaveSitrep");
    UIMessageBox(key, Crc("menu.warnings.save.overwriteWarning2"), 0x4c, DoYes, DoReturn);
    std::u16string title = LocationGetString(key);
    if (const auto pos = title.find(u"%s"); pos != std::u16string::npos)
        title.replace(pos, 2, LocationGetString(Crc((std::string("script.savepoints.") +
            (label ? label : point == Checkpoint::Kilo ? "Kilo" : "Oscar")).c_str())));
    if (auto* header = Ctl("TheHeader")) header->SetPropertyW(Crc("Text"), title.c_str());
    Yes = 0;
    ProcessMenuAndWait(true);
    return Yes != 0;
}

namespace {
bool loadCheckpoint = false;
int reportSlot = -1;
std::vector<DeployPoint> timelinePoints;
// QoL (owner item 29): the deploy menu opened from the split screen menu (the mode is set when it deploys: the shell
// stays solo until then)
bool splitDeploy = false;
bool SplitChoice() { return fsw::coop::Split() || splitDeploy; }
// gp-0x784c: the selected save point. The menu set-ups and a chapter change select the latest (-1 here), the
// slider's ADJUST_TIMELINE keeps the player's choice, and RefreshChapterAndSavePoint shows it again.
int savePointSel = -1;
}
int SelectedReportSlot() { return loadCheckpoint ? reportSlot : -1; }
bool ConsumeCheckpointDeployment() {
    const bool requested = loadCheckpoint;
    loadCheckpoint = false;
    return requested;
}

void SaveProfileWithPrompt(uint32_t header) {
    for (;;) {
        Yes = 0;
        UIMessageBox(header, Crc("menu.warnings.WantSave"), 0x4c, DoYes, DoReturn);
        // dev only: a run started by FSW_DEV_DEPLOY confirms the profile's save prompts too (Chapter 1's first visit
        // asks to save the unlocked bonus before its movie), so it reaches the mission without input
        const bool deploying = gDevDeploying;
        const char* confirm = fsw::DevSwitch("FSW_DEV_CONFIRM_SAVES");  // (0: the question stays, for its picture and sound)
        gDevDeploying = deploying || (gDevDeployRun && !(confirm && *confirm == '0'));
        ProcessMenuAndWait(true);
        gDevDeploying = deploying;
        if (Yes == 0) return;
        if (CProfileManager::Get()->WriteProfileInfo(true)) return;  // WriteProfileAndCheckForCard
    }
}

// ---- CUIFunctionHelper / CProfileHelper ----

namespace {

void LaunchMainMenu();
void CreateNewProfile();
void LoadProfiles();
void LoadProfile();

void SelectLanguage(int lang) {
    MMI::BootLog("CUIFunctionHelper::SelectLanguage(%d) at VBlank %u", lang, unsigned(MMI::BOLTVBlankCount));
    Waiting = 0;
    CSettings::Get()->language = lang;
    CurrentLanguage = lang;
}

// CUIFunctionHelper::LanguageMenu 0x1d2c38 (only with SetLanguageMenu: see SetPresetLanguage)
void LanguageMenu() {
    MenuManager()->LaunchMenu(Crc("LocMenu"), 0, 0, 1);
    MenuCRC("GlobalButtonLegendOff", Crc("AB"));
    ProcessMenuAndWait(true);
}

int StartLanguage() {
    const int language = PickLanguage(gPresetLanguage, gSystemLanguage, AvailableLanguages());
    MMI::BootLog("language: setting %d, system %d -> %d (%s)", gPresetLanguage, gSystemLanguage, language,
                 LocationGetLanguageName(language));
    return language;
}

// CUIFunctionHelper::LoadLanguage 0x1d2e10
void LoadLanguage() {
    LocationLoadSettingsLanguage(CSettings::Get()->language);
    if (LocationCurrLanguage() != CSettings::Get()->language) SelectLanguage(LocationCurrLanguage());
    CUIMissionDataManager::Get()->ResolveNames();
}

// DisplayCopyrightScreen 0x16d7b8: MATERIALLIST::Load(mmivideo, 0x20001), material 0 with the decal shader on a
// 640 x 480 quad, two frames, then held for five seconds. The member's texture part of MATERIALLIST::LoadMaterials
// 0x3c7f68 is read here (the material / layer records after it only say "decal", which DisplayCopyrightScreen
// overrides anyway).
bool LoadMaterialTexture(uint32_t id, MMI::TEXTURE* tex, std::vector<uint8_t>* data) {
    if (!MMI::mmivideo_Ptr) return false;
    MMI::MMIFILE f(0x10000);
    if (!f.Open(MMI::mmivideo_Ptr, id)) return false;
    auto rd = [&](void* p, int n) { return f.Read(p, n) == n; };
    uint32_t tag = 0, n = 0;
    if (!rd(&tag, 4) || tag != 0x110018u || !rd(&n, 4) || n > 0x10000) return false;
    std::vector<char> names(n + 1, 0);
    uint32_t extra = 0;
    uint16_t materials = 0, layers = 0, textures = 0;
    if (!rd(names.data(), int(n)) || !rd(&extra, 4) || !rd(&materials, 2) || !rd(&layers, 2) || !rd(&textures, 2) ||
        textures < 1)
        return false;
    // the first name is the list's, the next one the first texture's
    const char* texName = names.data() + std::strlen(names.data()) + 1;
    uint8_t flags = 0, type = 0, alpha = 0x80, mips = 0, hasMips = 0;
    if (!rd(&tex->width, 2) || !rd(&tex->height, 2) || !rd(&flags, 1) || !rd(&type, 1)) return false;
    if (type != MMI::TT_T8 || !rd(&alpha, 1) || !rd(&mips, 1) || !rd(&hasMips, 1) || hasMips) return false;
    tex->flags = flags;
    tex->type = type;
    tex->alpha = alpha;
    tex->mips = mips;
    tex->name = texName;
    const size_t pixels = size_t(tex->width) * tex->height;
    tex->blocks = int16_t(pixels >> 8);
    data->resize(pixels + 0x400);
    if (!rd(data->data(), int(data->size()))) return false;
    tex->pixels = data->data();
    tex->pixelBytes = pixels;
    tex->clut = data->data() + pixels;
    tex->clutBytes = 0x400;
    MMI::FillPS2Fields(*tex);
    return true;
}

// Also the Japanese disc's DisplaySegaLogo (SLPM_662.63 0x16e050): member 0x20003 the same way for five seconds or
// until a button is pressed (its fade over the last second does nothing, the decal shader ignores vertex colours).
void DisplayPicture(const char* what, unsigned member, bool skip) {
    MMI::BootLog("%s at VBlank %u", what, unsigned(MMI::BOLTVBlankCount));
    MMI::TEXTURE tex;
    std::vector<uint8_t> data;
    TextureId id = 0;
    if (LoadMaterialTexture(MMI::BOLTId(2, member), &tex, &data)) {
        MMI::DecodedTexture d = MMI::DecodeTexture(tex);
        if (d.error.empty() && !d.levels.empty()) {
            id = Textures().createDynamic(d.levels[0].width, d.levels[0].height);
            Textures().update(id, d.levels[0].rgba.data());
        } else {
            MMI::BootLog("%s: %s does not decode: %s", what, tex.name.c_str(), d.error.c_str());
        }
    } else {
        MMI::BootLog("%s: mmivideo member 0x%x does not load", what, unsigned(MMI::BOLTId(2, member)));
    }
    Material2D m;
    m.texture = id;
    m.texWidth = tex.width, m.texHeight = tex.height;
    m.texFunc = TexFunc::Decal;  // gShader_Decal: TFX DECAL, TCC cleared
    m.texAlpha = false;
    m.blend.enable = false;
    const ui::QuadCorner q[4] = {{0, 0, 0, 0}, {0, 480, 0, 1}, {640, 480, 1, 1}, {640, 0, 1, 0}};
    Display& disp = GetDisplay();
    for (int frame = 0; frame < 2; ++frame) {
        disp.BeginFrame();
        ui::SetDrawList(&disp.list());
        ui::DrawSideBars(disp.list());  // Port: the side bars in dark gray
        if (id) ui::DrawQuad(&m, q, 0xffffffffu);
        disp.EndFrame();
        if (!MMI::WaitVSync()) {
            gPlatformStopped = true;
            break;
        }
    }
    // TimerGet + 5 seconds of Housekeeping / WaitVSync (250 VBlanks PAL, 300 NTSC)
    const uint32_t start = MMI::BOLTVBlankCount;
    bool released = false;
    while (MMI::BOLTVBlankCount - start < uint32_t(5 * MMI::VBlankRate())) {
        if (!MMI::WaitVSync()) {
            gPlatformStopped = true;
            break;
        }
        if (!skip) continue;
        Input::Update();
        const bool pressed = AnyControllerButton();
        if (pressed && released) break;
        released = released || !pressed;
    }
    if (id) Textures().destroy(id);
}

void DisplayCopyrightScreen() { DisplayPicture("DisplayCopyrightScreen", 1, false); }

void DisplayPublisherLogo() {
    // (only the Japanese archive has a third picture there; the others' next members are sounds)
    const auto* member = MMI::mmivideo_Ptr ? MMI::SetupMemberInfo(MMI::mmivideo_Ptr, MMI::BOLTId(2, 3)) : nullptr;
    if (member && member->entry.type == MMI::BOLT_StreamFile) DisplayPicture("DisplayPublisherLogo", 3, true);
}

// CUIFunctionHelper::BootupMemcardCheck 0x1d2e68 with the card present and formatted: CheckForDir(0) found or not,
// the save folder never runs short of space.
void BootupMemcardCheck() {
    Retry = 0;
}

// ---- the main / play / extras menus ----


void ConfirmedLaunchMainMenu() {
    MenuManager()->LaunchMenu(Crc("MainMenu"), 0, 0, 1);
    // (CRulesManager +0x34 = the difficulty: the mission rules)
    CProfileManager* pm = CProfileManager::Get();
    pm->SetCurrentProfileIdx(pm->GetCurrentProfileIdx());
    if (CUIControl* c = Ctl("ProfileText")) c->SetProperty(Crc("Text"), pm->Profile(pm->GetCurrentProfileIdx()).name);
    ::RefreshMainMenu();
}

void LaunchMainMenu() {
    MenuManager()->ClearMenuStack();
    ControllerReconnectManager::Get()->SetSupressed(false);  // 0x1c4f60
    gbHidePassword = false;
    if (CProfileManager::Get()->GetProfileCount() == 0) CreateNewProfile();
    // (not in the shell: LoadShellFromGame)
    ConfirmedLaunchMainMenu();
}

void RefreshPlayMenuImpl() {
    CProfileManager* pm = CProfileManager::Get();
    const bool trainingDone = pm->IsTrainingDone() || CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::Training);
    MenuManager()->SetEnable(Crc("BootCampButton"), pm->GetCurrentDifficulty() != 2);
    MenuManager()->SetEnable(Crc("SoloButton"), trainingDone || CUIMissionDataManager::Get()->Count() >= 0xf);
    if (trainingDone)
        if (CUIMenu* m = MenuManager()->GetCurrMenu()) m->SetFocusControl(Ctl("SoloButton"));
}

void LoadPlayMenu() {
    MenuManager()->LaunchMenu(Crc("PlayMenu"), 0, 0, 1);
    MenuManager()->Hide(Crc("LinkButton"), true);  // g_SystemLinkEnabled 0
    RefreshPlayMenuImpl();
}

// Keep the original Credits.dat roll and its timing separate.
void OpenPortCredits() {
    auto* header = dynamic_cast<CUIStaticControl*>(Ctl("Header"));
    auto* row = Ctl("ReplayButton");
    if (!header || !row) return;
    auto page = std::make_shared<CUIMenu>(Crc("PortCreditsMenu"));
    page->backMenu = Crc("ExtrasMenu");
    page->legendOn = 2;
    auto title = std::make_unique<CUIStaticControl>(*header);
    title->menu = page.get();
    title->wtext = u"PORT CREDITS";
    page->controls.emplace_back(title->crc, std::move(title));
    constexpr const char16_t* lines[] = {
        u"Native port   FridiNaTor1",
        u"WarriorSpy protocol reference   OpenSpy",
        u"SafeHouse   SDL2   SDL_GameControllerDB",
        u"Vulkan   FidelityFX FSR 1   FFmpeg",
        u"Dear ImGui   GLFW   glad   liblzma",
        u"stb_image   stb_image_write",
        u"Kenney Input Prompts   Black Ops One",
        u"Share Tech Mono   Atkinson Hyperlegible",
        u"Satellite pictures   NASA   USGS   USDA NAIP",
        u"Satellogic EarthView   CC BY 4.0   changed",
    };
    const float step = (page->legend[1].y - row->yPos) / std::size(lines);
    for (size_t i = 0; i < std::size(lines); ++i) {
        auto text = std::make_unique<CUIStaticControl>(*header);
        text->menu = page.get();
        text->crc = Crc(("PortCredit" + std::to_string(i)).c_str());
        text->font = row->font;
        text->wtext = lines[i];
        text->yPos = row->yPos + float(i) * step;
        text->SetPos(text->xPos, text->yPos);
        page->controls.emplace_back(text->crc, std::move(text));
    }
    MenuManager()->LaunchMenu(page->Crc(), 0, 0, 1, page);
}

void LoadExtrasMenu() {
    MenuManager()->LaunchMenu(Crc("ExtrasMenu"), 0, 0, 1);
    auto* menu = MenuManager()->GetCurrMenu();
    auto* credits = dynamic_cast<CUIFunctionalButton*>(Ctl("CreditsButton"));
    auto* bonus = Ctl("BonusButton");
    if (!menu || !credits || !bonus || Ctl("PortCreditsButton")) return;
    auto* next = menu->FindControl(credits->downControl);
    if (!next) return;
    auto port = std::make_unique<CUIFunctionalButton>(*credits);
    port->crc = Crc("PortCreditsButton");
    port->function = Crc("PORT_CREDITS");
    port->caption = u"Port Credits";
    port->focused = port->pressed = false;
    port->upControl = credits->crc;
    credits->downControl = next->upControl = port->crc;
    const float step = credits->yPos - bonus->yPos;
    port->yPos += step;
    port->SetPos(port->xPos, port->yPos);
    menu->controls.emplace_back(port->crc, std::move(port));
}

// ---- training ----

void Reboot(int reason) {
    // GameState::RebootAndLoad: CSettings::SaveSettings' level path; the shell loop ends (launchFlag)
    CSettings* s = CSettings::Get();
    if (s->saveType == 2)
        std::snprintf(gRebootPath, sizeof gRebootPath, "%s.replay", InvertCRC(s->levelCRC));
    else if (s->saveType == 3)
        std::snprintf(gRebootPath, sizeof gRebootPath, "%s_%d.training", InvertCRC(CSettings::s_TrainingCRC), s->missionIndex);
    else
        std::snprintf(gRebootPath, sizeof gRebootPath, "%s.pak", InvertCRC(s->levelCRC) ? InvertCRC(s->levelCRC) : "shell");
    gRebootReason = reason;
    gRebootPending = true;
    MMI::BootLog("CUIFunctionHelper::Reboot(%d): %s", reason, gRebootPath);
}

void ToMapZoomUpdate(int reason) {
    if (reason != 9) gMapZoomReason = reason;
    ControllerReconnectManager::Get()->SetSupressed(true);  // 0x1d2788
    gMapZoomCounter = std::min(gMapZoomCounter + 6, 0xff);
    MenuFloat("alpha", 0.0f);
    if (CUIControl* c = Ctl("ToMapZoomImage")) c->SetProperty(0x59d598fcu /*alpha*/, gMapZoomCounter);
    CSoundEngine::Get()->SetCategoryVolume(CSoundEngine::kMusic,
                                           CSettings::Get()->musicLevel * float(0xff - gMapZoomCounter) / 255.0f);
    if (gMapZoomCounter == 0xff && !gRebootPending) Reboot(gMapZoomReason);
}

void BeginTraining() {
    CSettings::Get()->saveType = 3;
    MenuManager()->LaunchMenu(Crc("DeployToMapZoomTrainingMenu"), 0, 0, 1);
    ToMapZoomUpdate(2);
}

// Solo campaign, CProfile::GetChaptersDone 0x165d18 and IsChapterUnlocked 0x1662c8.
// Completion bits unlock the next chapter only through the first gap.
bool ChapterUnlocked(unsigned index) {
    auto* profiles = CProfileManager::Get();
    if (CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::Chapters)) return true;
    if (!index) return profiles->IsTrainingDone();
    if (index >= 14) return true;
    const auto done = profiles->Profile(profiles->GetCurrentProfileIdx()).chaptersDone;
    const unsigned required = (1u << index) - 1;
    return (done & required) == required;
}

unsigned gChapter = 0;

// 0x1bf4a0 and 0x1bf540. The native save list excludes the implicit
// Beginning slot. Retail missions can have more reports than PAL intervals.
void RefreshChapter() {
    auto* missions = CUIMissionDataManager::Get();
    if (gChapter >= missions->Count()) return;
    const auto& mission = missions->At(gChapter);
    if (auto* button = dynamic_cast<CUIMultipleFunctionalButton*>(Ctl("ChapterButton")))
        button->label = mission.name;
    timelinePoints = CProfileManager::Get()->DeployPoints(gChapter);
    const int last = int(timelinePoints.size());
    if (savePointSel < 0 || savePointSel > last) savePointSel = last;
    if (auto* timeline = dynamic_cast<CUISliderControl*>(Ctl("TimeLine"))) {
        timeline->maxInterval = last;
        timeline->interval = savePointSel;
        timeline->intervals = std::max(missions->GetNumSavepoints(gChapter) - 1, last);
        timeline->activatedFunction = Crc("ADJUST_TIMELINE");
        timeline->hidden = false;
    }
    const char* name = savePointSel ? timelinePoints[size_t(savePointSel - 1)].label.c_str() : "Juliet";
    const auto text = Crc((std::string("script.savepoints.") + (savePointSel ? name : "beginning")).c_str());
    if (auto* label = Ctl("TimeLineText")) {
        label->SetProperty(Crc("Text"), int(text));
        label->hidden = false;
    }
    if (auto* button = dynamic_cast<CUIMultipleFunctionalButton*>(Ctl("SavePointButton"))) {
        button->enabled = last > 0;
        const char16_t* label = LocationGetString(text);
        button->label = label ? label : u"";
    }
    char image[48];
    std::snprintf(image, sizeof image, "%s%s", mission.imagePrefix, name);
    SetCrc(Ctl("SnapshotImage"), "Image", image);
}

// PrevSavePoint / NextSavePoint / IncDecSavePoint 0x1bf408..0x1bf49f.
// The optional button wraps. The slider stops at its endpoints.
constexpr int NextSavePointIndex(int current, int direction, int last) {
    const int next = current + direction;
    return next < 0 ? last : next > last ? 0 : next;
}
static_assert(NextSavePointIndex(0, -1, 3) == 3 && NextSavePointIndex(3, 1, 3) == 0);
static_assert(NextSavePointIndex(2, -1, 3) == 1 && NextSavePointIndex(2, 1, 3) == 3);
static_assert(NextSavePointIndex(0, -1, 0) == 0 && NextSavePointIndex(0, 1, 0) == 0);

void StepSavePoint(int direction) {
    savePointSel = NextSavePointIndex(savePointSel, direction, int(timelinePoints.size()));
    RefreshChapter();
}

bool SelectableChapter(unsigned chapter) {
    if (!fsw::coop::Cooperative() && !splitDeploy) return ChapterUnlocked(chapter);
    return ui::OnlineMissionAvailable(CUIMissionDataManager::Get()->At(chapter).crc);
}

void StepChapter(int direction) {
    const unsigned count = CUIMissionDataManager::Get()->Count();
    if (!count) return;
    const unsigned start = gChapter;
    do {
        gChapter = (gChapter + (direction > 0 ? 1 : count - 1)) % count;
    } while (gChapter != start && !SelectableChapter(gChapter));
    savePointSel = -1;  // IncDecChapter 0x1bf310: the chapter's latest
    RefreshChapter();
}

// CUIFunctionHelper::LoadDeployMenu 0x1c5960 and SetupRedeployMenu 0x1cb808
void LoadDeployMenu(bool redeploy) {
    if (!redeploy) splitDeploy = false;
    auto* settings = CSettings::Get();
    if (!redeploy) settings->soloFlag = true;
    // PC LoadDeployMenu 0x1019c340 separates the solo and co-op templates.
    MenuManager()->LaunchMenu(Crc(ZeroFile::FindMemFile("SoloDeployMenu.csv") ? "SoloDeployMenu" :
                                 redeploy ? "RedeployMenu" : "DeployMenu"), 0, 0, 1);
    if (!redeploy) {
        MenuManager()->Hide(Crc("SessionControl"), true);
        // 0x1c5960 selects the checkpoint action for this copy of the shared menu.
        SetCrc(Ctl("ViewReplayButton"), "Function", "BEGIN_REPLAY");
    }
    gChapter = redeploy ? unsigned(settings->missionIndex1000) : 0;
    if (gChapter >= CUIMissionDataManager::Get()->Count() || !SelectableChapter(gChapter)) gChapter = 0;
    if (auto* point = dynamic_cast<CUIMultipleFunctionalButton*>(Ctl("SavePointButton"))) {
        point->cbLeft = {true, [] { StepSavePoint(-1); }};
        point->cbRight = {true, [] { StepSavePoint(1); }};
        point->refresh = RefreshChapter;
    }
    if (auto* button = dynamic_cast<CUIMultipleFunctionalButton*>(Ctl("ChapterButton"))) {
        button->cbLeft = {true, [] { StepChapter(-1); }};
        button->cbRight = {true, [] { StepChapter(1); }};
        button->refresh = RefreshChapter;
    }
    savePointSel = -1;  // LoadDeployMenu 0x1c5960 / SetupRedeployMenu 0x1cb808: TotalSavesInCurrentChapter - 1
    RefreshChapter();
}

// GoDeploy 0x1c2378, ConfirmDeploy 0x1c6490 and StartMission 0x1d2610.
void Deploy(int reason) {
    auto* missions = CUIMissionDataManager::Get();
    if (gChapter >= missions->Count()) return;
    if (SplitChoice()) {
        // QoL (owner item 29): split screen deploys from the chosen save as the solo campaign does (the profile's
        // checkpoints and reports, which the split screen mission writes like the online host's)
        const auto* timeline = dynamic_cast<CUISliderControl*>(Ctl("TimeLine"));
        loadCheckpoint = timeline && timeline->interval >= 1 && size_t(timeline->interval) <= timelinePoints.size();
        reportSlot = -1;
        if (loadCheckpoint && timelinePoints[timeline->interval - 1].kind == Checkpoint::Report)
            reportSlot = int(timelinePoints[timeline->interval - 1].slot);
        splitDeploy = false;
        fsw::coop::Configure(fsw::coop::Mode::Split);
        return DeployOnlineMission(missions->At(gChapter).crc);
    }
    if (fsw::coop::Active()) {
        const auto* slider = dynamic_cast<CUISliderControl*>(Ctl("TimeLine"));
        std::string save;
        if (slider && slider->interval > 0) {
            if (size_t(slider->interval) > timelinePoints.size()) return;
            const auto& point = timelinePoints[slider->interval - 1];
            save = CProfileManager::Get()->ReadCheckpoint(point.kind, gChapter, point.slot);
            if (save.empty()) return;
        }
        return fsw::coop::Redeploy(missions->At(gChapter).crc, std::move(save));
    }
    auto* settings = CSettings::Get();
    settings->saveType = 0;
    const auto* timeline = dynamic_cast<CUISliderControl*>(Ctl("TimeLine"));
    loadCheckpoint = timeline && timeline->interval >= 1;
    reportSlot = -1;
    if (loadCheckpoint && size_t(timeline->interval) <= timelinePoints.size()) {
        const auto& point = timelinePoints[timeline->interval - 1];
        if (point.kind == Checkpoint::Report) reportSlot = int(point.slot);
    }
    settings->levelCRC = missions->At(gChapter).crc;
    settings->missionIndex1000 = int(gChapter);
    if (!settings->inShell) return Reboot(reason);
    MenuManager()->LaunchMenu(Crc("DeployToMapZoomMenu"), 0, 0, 1);
    ToMapZoomUpdate(reason);
}

// ---- the options ----

void SaveOptions() {
    CProfileManager::Get()->SetCurrentGameOptions(SettingsGameOptions());
    WriteFlag = 0;
    MenuManager()->GoBackAMenu(true);
}

void SetOptionsMenuHandlers(bool multiplayerApply) {
    MenuCRC("BackFunction", Crc("RESTORE_OPTIONS_AND_GO_BACK"));
    MenuCRC("LegendTextX", Crc(multiplayerApply ? "menu.Globals.Apply" : "menu.Globals.Save"));
    MenuCRC("GlobalButtonLegend", Crc("AXYB"));
    MenuCRC("ClearGlobalButtonLegend", Crc("Y"));
    MenuCRC("ClearGlobalButtonLegend", Crc("A"));
    MenuCRC("UpdateFunction", Crc("UPDATE_OPTIONS_MENU"));
}

void LoadOptionsMenu() {
    MenuManager()->LaunchMenu(Crc("OptionsMenu"), 0, 0, 1);
    gOptionsStatic = gOptionsWork = SettingsGameOptions();
    gOptionsSubMenu = 0;
    if (MenuManager()->GetCurrMenu()) SetOptionsMenuHandlers(false);  // (IsMultiplayerGame: Apply)
    if (auto* menu = MenuManager()->GetCurrMenu()) ui::AddVideoEntry(*menu);
    CUIControl* r = Ctl("ReplaysButton");
    if (!CSettings::Get()->inShell) {
        SetInt(r, "Hidden", 1);
        SetInt(r, "Enabled", 0);
        SetInt(r, "AActive", 0);
    } else if (r) {
        AddSelectorItem(r, Crc("menu.Globals.ReplaysOff"), 0, 0, 0);
        AddSelectorItem(r, Crc("menu.Globals.ReplaysOn"), 0, 0, 0);
        r->SetValueInt(CSettings::Get()->saveReplays);
    }
}

void SetupAudioMenu() {
    MenuManager()->LaunchMenu(Crc("AudioMenu"), 0, 0, 1);
    gOptionsMusicPaused = true;
}

void SetupControlsMenu(bool launch) {
    CSettings* s = CSettings::Get();
    MenuManager()->ClearFlags(4);
    if (launch && !MenuManager()->LaunchMenu(Crc("ControlsMenu"), 0, 0, 1)) return;
    if (CUIControl* c = Ctl("CameraVButton")) c->SetValueInt(s->cameraV);
    if (CUIControl* c = Ctl("CameraHButton")) c->SetValueInt(s->cameraH);
    if (CUIControl* c = Ctl("RumbleButton")) {
        if (launch) {
            SetInt(c, "Text", 0);
            AddSelectorItem(c, Crc("menu.Globals.Off"), 0, 0, 0);
            AddSelectorItem(c, Crc("menu.Globals.On"), 0, 0, 0);
        }
        c->SetValueInt(s->rumble);
    }
    for (const char* name : {"CameraVButton", "CameraHButton"})
        if (CUIControl* c = Ctl(name)) {
            if (launch) {
                SetInt(c, "Text", 0);
                AddSelectorItem(c, Crc("menu.Shell.Options.ControlsMenu.Normal"), 0, 0, 0);
                AddSelectorItem(c, Crc("menu.Shell.Options.ControlsMenu.Inverted"), 0, 0, 0);
            }
            c->SetValueInt(name[6] == 'V' ? s->cameraV : s->cameraH);
        }
    // QoL: the touch screen's hints in the lessons, where the headset's pages are for everybody else
    if (CUIControl* hints = Ctl("TouchHintsButton")) {
        const bool touch = ui::touch::Active();
        for (auto [name, shown] : {std::pair{"TouchHintsButton", touch}, {"VRHandsButton", !touch}, {"VRPadButton", !touch}})
            if (CUIControl* c = Ctl(name)) SetInt(c, "Hidden", !shown), SetInt(c, "Enabled", shown), SetInt(c, "AActive", shown);
        static_cast<CUIFunctionalButton*>(hints)->caption =
            std::u16string(LocationGetString(Crc("menu.port.touchhints"))) + u": " +
            LocationGetString(Crc(fsw::game::Options().touchHints ? "menu.Globals.On" : "menu.Globals.Off"));
    }
    gOptionsSubMenu = 2;
    if (MenuManager()->GetCurrMenu()) SetOptionsMenuHandlers(true);
}

void ToggleTouchHints() {
    fsw::game::Options().touchHints = !fsw::game::Options().touchHints;
    if (ui::DisplayOptions().apply) ui::DisplayOptions().apply();  // (saved at once, as the rebinding pages)
    SetupControlsMenu(false);
}

void SetupVideoMenu(bool launch) {
    if (launch && !MenuManager()->LaunchMenu(Crc("VideoMenu"), 0, 0, 1)) return;
    Ctl("GammaButton");  // (the gamma value is not set: AdjustGammaLevel does nothing in this build)
}

void DefaultControlsMenu() {
    WriteFlag = 1;
    CSettings* s = CSettings::Get();
    s->cameraH = 0, s->cameraV = 0, s->rumble = 1;
    // QoL: the port's rebinding pages under Controls go back to their defaults too (the keyboard / mouse keys, both
    // split screen players' controller maps), saved at once as those pages save
    fsw::game::kbm::PlayerBindings(0).Reset();
    fsw::game::kbm::PlayerButtonMap(0) = {};
    fsw::game::kbm::PlayerButtonMap(1) = {};
    fsw::game::Options().touchHints = true;
    if (ui::DisplayOptions().apply) ui::DisplayOptions().apply();
    SetupControlsMenu(false);
}

void DefaultVideoMenu() { SetupVideoMenu(false); }  // AdjustGammaLevel(250): empty

void RestoreOptionsAndBack() {
    CSettings* s = CSettings::Get();
    if (gOptionsSubMenu == 2) {
        s->cameraH = gOptionsWork.cameraH;
        s->cameraV = gOptionsWork.cameraV;
        s->rumble = gOptionsWork.rumble;
        // Back discards this page. Only Save on the parent commits a profile.
        gOptionsSubMenu = 0;
        MenuManager()->GoBackAMenu(true);
        return;
    } else if (gOptionsSubMenu == 0) {
        SetGameOptions(gOptionsStatic);
    } else {
        return;
    }
    MenuManager()->GoBackAMenu(true);
}

void UpdateOptionsMenu() {
    CSettings* s = CSettings::Get();
    CSoundEngine* e = CSoundEngine::Get();
    if (!s->inShell) {
        bool keepPlaying = false;
        if (MenuManager()->GetCurrentMenuCRC() == Crc("AudioMenu"))
            if (CUIControl* c = Ctl("Music"); c && c->focused) {
                if (gOptionsMusicPaused) {
                    e->Resume(CSoundEngine::kMusic);
                    gOptionsMusicPaused = false;
                }
                keepPlaying = true;
            }
        if (!keepPlaying && !gOptionsMusicPaused) {
            e->Pause(CSoundEngine::kMusic);
            gOptionsMusicPaused = true;
        }
    }
}

// UpdateOptionsMenu 0x1c7210 takes Square. Use its menu message so the
// touch and mouse legend buttons and both local pads take the same path.
void ApplyOptionsMenu() {
    const auto page = MenuManager()->GetCurrentMenuCRC();
    if (page == Crc("ControlsMenu")) {
        const auto* s = CSettings::Get();
        gOptionsWork.cameraH = s->cameraH;
        gOptionsWork.cameraV = s->cameraV;
        gOptionsWork.rumble = s->rumble;
        gOptionsSubMenu = 0;
    } else if (page == Crc("OptionsMenu")) {
        return SaveOptions();
    } else if (page != Crc("AudioMenu")) {
        return;
    }
    // Audio edits already reached the mixer and fsw.ini.
    MenuManager()->GoBackAMenu(true);
}

// ---- extras ----

CLoadSaveManager gReplayFiles;

const char* ReplayProfile() {
    auto* pm = CProfileManager::Get();
    return pm->GetProfileCount() ? pm->GetCurrentProfile() : nullptr;
}

// NameReplay 0x1cf928. The edit grid borrows the buffer until the
// menu closes. Moving the cursor clears the suggested chapter name.
char gReplayName[0x100] = {};
std::string gSavedReplay;  // the file DispatchReplayMenu's Send Replay offers

// SaveReplay 0x1cf828 and CheckReplayName 0x1cfb18.
void SaveReplay(bool overwrite) {
    using Result = CLoadSaveManager::SaveResult;
    CLoadSaveFile file;
    if (!MissionHandler::CaptureReplay(file)) {
        UIMessageBox(0, Crc("menu.warnings.replay.noreplay"), 1);
        return;
    }
    std::string name = gReplayName;
    if (!name.starts_with("Replay-")) name.insert(0, "Replay-");
    // The edit grid uses single-byte glyphs. The host path is UTF-8.
    std::u16string wide;
    for (unsigned char c : name) wide.push_back(c);
    const auto result = gReplayFiles.SaveUserReplay(file.profile, LocationToUtf8(wide.c_str()), file, overwrite);
    if (result == Result::ConfirmOverwrite) {
        UIMessageBox(0, Crc("menu.warnings.replay.overwriteWarning"), 0x4c, [] { SaveReplay(true); });
    } else if (result == Result::Failed) {
        UIMessageBox(Crc("menu.Error.SaveFail"), Crc("menu.Error.SaveFailB"), 1);
    } else if (result == Result::Full) {
        // the PC's 64 named replays (AddToUserSaveList 0x1033f620): a new name needs one deleted first
        UIMessageBox(0, Crc("menu.port.replay.Full"), 1);
    } else {
        // ReplaySaveMessageBoxTimeout 0x1cf670, solo game.
        if (!MenuManager()->LaunchMenu(Crc("DispatchReplayMenu"), 0, 0, 1)) return;
        if (auto* header = Ctl("Header")) {
            const char16_t* args[] = {wide.c_str()};
            char16_t message[128];
            LocationFormatStringArray(message, 128, LocationGetString(Crc("menu.InGame.DispatchReplayMenu.ReplaySaved")),
                                      args, 1);
            header->SetPropertyW(Crc("Text"), message);
        }
        // Send Replay offers the file to the partner of a network game.
        if (auto* trade = Ctl("TradeButton")) {
            if (fsw::coop::Active()) gSavedReplay = LocationToUtf8(wide.c_str());
            else SetInt(trade, "Hidden", 1);
        }
    }
}

void NameReplay() {
    const auto* missions = CUIMissionDataManager::Get();
    const auto chapter = missions->GetMissionIndex(CSettings::Get()->levelCRC);
    if (chapter >= missions->Count()) return;
    gReplayFiles.UpdateUserSavedFileList(ReplayProfile());
    if (!MenuManager()->LaunchMenu(Crc("SaveReplayMenu"), 0, 0, 1)) return;
    std::string name = "Replay-";
    for (const auto c : missions->At(chapter).name) {
        if (!c) break;
        name += char(c);
    }
    std::snprintf(gReplayName, sizeof gReplayName, "%s", name.c_str());
    if (auto* edit = Ctl("ReplayEditText")) {
        if (auto* field = dynamic_cast<CUITextEditControl*>(edit)) field->anyText = true, field->refused = "/\\:";
        edit->SetProperty(Crc("Text"), static_cast<const char*>(gReplayName));
        SetInt(edit, "AActive", 1);
        edit->cbA.fn = [] {
            UIMessageBox(0, Crc("menu.warnings.WantSave"), 0x4c, [] { SaveReplay(false); });
        };
    }
}

void LaunchReplay(CLoadSaveFile file) {
    const auto* missions = CUIMissionDataManager::Get();
    const auto crc = file.missionCRC;
    const bool resumed = !file.replayStart.empty();
    const bool report = file.replayStart.starts_with("FSW-Report-1 ");
    const unsigned chapter = missions->GetMissionIndex(crc);
    if (!crc || chapter >= missions->Count() || chapter >= 0xe || !InvertCRC(crc) ||
        !MissionHandler::QueueReplay(std::move(file))) {
        UIMessageBox(0, Crc("menu.warnings.replay.noreplay"), 1);
        return;
    }
    auto* settings = CSettings::Get();
    settings->levelCRC = crc;
    settings->missionIndex1000 = int(chapter);
    settings->saveType = 2;
    gChapter = chapter;
    loadCheckpoint = resumed;
    reportSlot = report ? 0 : -1;
    MenuManager()->LaunchMenu(Crc("DeployToMapZoomMenu"), 0, 0, 1);
    ToMapZoomUpdate(3);
}

// ViewLastCoopReplay 0x1bff98 and ViewLastReplay 0x1c0168.
// Check the selected autosave again after the confirmation closes.
void ViewCheckpointReplay(bool cooperative) {
    const auto* slider = dynamic_cast<CUISliderControl*>(Ctl("TimeLine"));
    const size_t index = slider ? slider->interval : 0;
    const auto* missions = CUIMissionDataManager::Get();
    if (!index || index > timelinePoints.size() || gChapter >= missions->Count()) {
        UIMessageBox(0, Crc("menu.warnings.replay.noreplay"), 1);
        return;
    }
    const auto point = timelinePoints[index - 1];
    auto read = [point, chapter = gChapter, crc = missions->At(gChapter).crc] {
        CLoadSaveFile file;
        if (!ui::OnlineMissionAvailable(crc) ||
            CProfileManager::Get()->ReadCheckpoint(point.kind, chapter, point.slot, &file).empty() ||
            file.missionCRC != crc) return CLoadSaveFile{};
        // Discard the final snapshot. Keep the independent starting
        // snapshot for recordings made after a restore.
        file.save.clear();
        file.hasSave = false;
        return file;
    };
    // ViewLastReplay enters playback directly. Keep an unreadable
    // checkpoint available for manual recovery like named recordings.
    if (!cooperative) {
        LaunchReplay(read());
        return;
    }
    if (read().replay.empty()) {
        UIMessageBox(0, Crc("menu.warnings.replay.noreplay"), 1);
        return;
    }
    UIMessageBox(0, Crc("menu.warnings.coopreplay"), 0x4c, [read] { LaunchReplay(read()); });
    SetCrc(Ctl("TheButton1"), "Text", "menu.Globals.Continue");
    SetCrc(Ctl("TheButton2"), "Text", "menu.Globals.Cancel");
}

std::function<void(int)> gReplayPick;

void PopulateReplays() {
    auto* list = dynamic_cast<CUIListBoxControl*>(Ctl("ReplayListButton"));
    if (!list) return;
    SetInt(list, "DeleteItems", 1);
    for (const auto& name : gReplayFiles.UserReplays())
        list->SetProperty(Crc("AppendItem"), name.c_str());
    // StartUserReplayPlayBack2 0x1cf0e0 and FUN_001cf060. Keep
    // unsupported or damaged recordings available for manual deletion.
    list->cbA = {true, [list] {
        if (gReplayPick) {
            gReplayPick(list->selected);
            return;
        }
        CLoadSaveFile file;
        gReplayFiles.OpenUserReplay(ReplayProfile(), list->selected, file);
        LaunchReplay(std::move(file));
    }};
    list->cbX = {true, [list] {
        const int selected = list->selected;
        UIMessageBox(0, Crc("menu.warnings.replay.confirmDelete"), 0x4c, [selected] {
            // DeleteUserReplay 0x1cf230
            UIMessageBox(Crc("menu.warnings.Deleting"), Crc("menu.Globals.DontTurnOffConsole"), 0x100);
            MMI_ProcessMenu(0x3c);
            UIMessageBoxClose();
            if (!gReplayFiles.DeleteUserSave(ReplayProfile(), selected)) {
                UIMessageBox(Crc("menu.Error.DeleteFail"), Crc("menu.Error.DeleteFailB"), 1);
                return;
            }
            UIMessageBox(Crc("menu.General.DeleteSuccess"), 0, 0x100);
            MMI_ProcessMenu(0x3c);
            UIMessageBoxClose();
            gReplayFiles.UpdateUserSavedFileList(ReplayProfile());
            if (gReplayFiles.UserReplays().empty()) MenuManager()->GoBackAMenu(true);
            else PopulateReplays();
        });
    }};
}

// ListReplays 0x1cebe8
void ListReplays() {
    gReplayPick = {};
    gReplayFiles.UpdateUserSavedFileList(ReplayProfile());
    if (gReplayFiles.UserReplays().empty()) {
        UIMessageBox(0, Crc("menu.warnings.replay.noreplays"), 1);
        return;
    }
    if (!MenuManager()->LaunchMenu(Crc("SelectReplayMenu"), 0, 0, 1)) return;
    MenuCRC("LegendTextX", Crc("menu.globals.delete"));
    MenuCRC("LegendTextA", Crc("menu.globals.select"));
    MenuCRC("LegendTextB", Crc("menu.globals.back"));
    MenuCRC("GlobalButtonLegend", Crc("AXB"));
    // ExitMenuOnRemovedCard 0x1d0200 is unnecessary for a native save folder.
    PopulateReplays();
}

void LoadBonus() {
    if (!VisibleBonuses()) {
        UIMessageBox(0, Crc("menu.Shell.Extras.Bonus.NoBonus.SorryNoBonuses"), 1);
        return;
    }
    // LoadBonus 0x1d2248 lists only unlocked entries, in table order.
    selectedBonus = 0;
    MenuManager()->LaunchMenu(Crc("ShowBonuses"), 0, 0, 1);
    auto* list = dynamic_cast<CUIListBoxControl*>(Ctl("BonusListButton"));
    if (!list) return;
    SetCrc(list, "LegendButtons", "AB");
    SetInt(list, "DeleteItems", 1);
    const auto bonuses = std::span{kBonuses};
    const auto visible = VisibleBonuses();
    for (unsigned i = 0; i < bonuses.size(); ++i) {
        if (!(visible & (1u << i))) continue;
        std::string name;
        const auto* title = LocationGetString(bonuses[i].title);
        while (title && *title && name.size() < 32) name.push_back(char(*title++));
        list->SetProperty(Crc("AppendItem"), name.c_str());
    }
    SetInt(list, "CurrentSelectedItem", 0);
    list->cbA = {true, [list] {
        selectedBonus = list->selected;
        ShellHandler::StopMusic();
        auto* reconnect = ControllerReconnectManager::Get();
        reconnect->SetSupressed(true);  // LaunchBonus 0x1d6888
        if (!MenuManager()->LaunchMenu(Crc("PlayBonusMenu"), 0, 0, 1))
            reconnect->SetSupressed(false);
    }};
    if (auto* load = Ctl("LoadButton")) load->cbA = list->cbA;
}

char gCheatText[0x800] = {};  // CCheatCodeManager +0x14

void ApplyCheat() {
    // CUIFunctionHelper::ApplyCheat 0x1d2168
    const auto result = CCheatCodeManager::Get()->ApplyCheatStr(gCheatText);
    if (result == CCheatCodeManager::Result::UnlockBonuses) {
        BonusMask() = 0xffffffffu;
        SaveProfileWithPrompt(Crc("menu.InGame.UnlockBonus"));
    }
    if (result != CCheatCodeManager::Result::Invalid) {
        LoadExtrasMenu();
        return;
    }
    UIMessageBox(Crc("menu.Shell.Extras.Cheats.CheatFailed.InvalidCheat"),
                 Crc("menu.Shell.Extras.Cheats.CheatFailed.TryAgain"), 1);
}

void CheatCode() {
    std::memset(gCheatText, 0, sizeof gCheatText);
    MenuManager()->LaunchMenu(Crc("CheatMenu"), 0, 0, 1);
    if (!MenuManager()->GetCurrMenu()) return;
    MAX_TEXT_SIZE = 0x10;
    MenuCRC("LegendTextX", Crc("menu.Globals.Clear"));
    if (CUIControl* c = Ctl("CheatEditText")) {
        c->SetProperty(Crc("Text"), static_cast<const char*>(gCheatText));
        SetInt(c, "AActive", 1);
        c->cbA.fn = ApplyCheat;
    }
}

// the credits (LoadCreditsMenu 0x1be880 / UpdateCreditsMenu 0x1beb40): Credits.dat's lines scroll through sixteen
// static controls; a line starting with 0xa7 is a heading
std::vector<std::string> gCreditLines;
CUIStaticControl* gCreditControls[16] = {};
uint32_t gCreditsTime = 0;
float gCreditsPos = 0;

// UpdateCreditsMenu (0x1beb40) reseeds for each pass. The EE library
// stores the full word (srand 0x473768) and returns bits 0..30 (rand 0x473778).
constexpr int CreditsRand(uint32_t& state) {
    state = state * 1103515245u + 12345u;
    return int(state & 0x7fffffffu);
}
static_assert([] {
    uint32_t state = 1;
    return CreditsRand(state) == 1103527590 && CreditsRand(state) == 377401575 &&
           state == 2524885223u;
}());

void LoadCreditsMenu() {
    MenuManager()->LaunchMenu(Crc("CreditsMenu"), 0, 0, 1);
    if (gCreditLines.empty()) {
        ZeroFile f("Credits.dat", "rb");
        if (f.IsOpen()) {
            // 0x1be880 uses the final byte as a terminator. A trailing LF
            // ends the last line without adding a blank row to the loop.
            const char* data = reinterpret_cast<const char*>(f.Data());
            for (size_t start = 0; start + 1 < f.Size();) {
                size_t end = start;
                while (end + 1 < f.Size() && data[end] != '\n') ++end;
                size_t length = 0;
                while (start + length < end && data[start + length] && data[start + length] != '\r') ++length;
                gCreditLines.emplace_back(data + start, length);
                start = end + 1;
            }
        }
    }
    for (int i = 0; i < 16; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "CreditsText%02d", i);
        gCreditControls[i] = dynamic_cast<CUIStaticControl*>(Ctl(name));
        if (CUIStaticControl* c = gCreditControls[i]) {
            c->SetProperty(Crc("Width"), 1.0f);
            c->SetProperty(Crc("Height"), 0.07f);
            c->SetProperty(Crc("Justify"), int(ui::kJustifyCenter));
            c->SetProperty(Crc("XPos"), 0.0f);
        }
    }
    gCreditsTime = ui::SysClock();
    gCreditsPos = 0;
}

void UpdateCreditsMenu() {
    if (gCreditLines.empty()) return;
    const uint32_t now = ui::SysClock();
    const float dt = float(now - gCreditsTime) * 0.001f;
    gCreditsTime = now;
    const float pos = gCreditsPos + dt;
    gCreditsPos = pos;
    const float frac = std::fmod(pos, 1.0f);
    const int n = int(gCreditLines.size());
    int line = (int(pos) + n * 10000) % n;
    // the UI device's Up / Down (or the left stick past 0.6): back / faster
    bool up = false, down = false;
    for (int c = 0; c < 4; ++c) {
        const uint8_t* b = Input::ControllerButtons(c);
        const float y = MMI::gController[c].ly;
        if ((b && b[Input::kUp]) || y > 0.6f) up = true;
        if ((b && b[Input::kDown]) || y < -0.6f) down = true;
    }
    if (up && !down) gCreditsPos -= dt * 9.0f;
    else if (down && !up) gCreditsPos += dt * 8.0f;
    for (int i = 0; i < 16; ++i) {
        CUIStaticControl* c = gCreditControls[i];
        const auto seed = uint32_t(line);
        const std::string& src = gCreditLines[size_t(line)];
        line = (line + 1) % n;
        if (!c) continue;
        bool heading = false, has = false;
        std::string text;
        if (!src.empty()) {
            heading = uint8_t(src[0]) == 0xa7;
            text = heading ? src.substr(1) : src;
            if (text.size() > 0x100) text.resize(0x100);
            has = true;
        } else {
            c->SetProperty(Crc("Text"), 0);
            c->SetProperty(Crc("Text"), "");
        }
        const float y = float(i) * 0.067f - frac * 0.067f;
        float a = 1.0f;
        if (y > 0.82f) a = 1.0f - (y - 0.82f) / 0.03f;
        else if (y < 0.13f) a = 1.0f - (0.13f - y) / 0.03f;
        a = std::clamp(a, 0.0f, 1.0f);
        float sx = heading ? 1.1f : 1.0f;
        const float sy = heading ? 1.1f : 1.0f;
        if (y > 0.5f) sx /= std::clamp(a, 0.1f, 1.0f);
        c->wordWrap = false;  // 0x1beb40 keeps every credit on its own row
        c->fontScaleX = sx, c->fontScaleY = sy;
        if (has) {
            if (y <= 0.75f) {
                c->SetProperty(Crc("Text"), 0);
                c->SetProperty(Crc("Text"), text.c_str());
            } else {
                // the line leaving: random letters that settle into the text
                uint32_t state = seed + uint32_t(int(pos * 12.0f));
                const int len = int(text.size());
                const float k = std::clamp((y - 0.75f) / 0.110000014f, 0.0f, 1.0f);
                int keep = int(float(len) * (1.0f - k));
                std::string s(size_t(len), ' ');
                for (int j = 0; j < len; ++j) s[size_t(j)] = char(CreditsRand(state) % 26 + 'a');
                state = seed;
                while (len > 0 && keep > 0) {
                    int j = CreditsRand(state) % len;
                    for (int t = 0; t < len && s[size_t(j)] == text[size_t(j)]; ++t) j = (j + 1) % len;
                    s[size_t(j)] = text[size_t(j)];
                    --keep;
                }
                c->SetProperty(Crc("Text"), 0);
                c->SetProperty(Crc("Text"), s.c_str());
            }
        }
        c->SetProperty(Crc("YPos"), y);
        const uint32_t rgb = heading ? 0xffffffu : 0xd2d2a0u;
        c->SetProperty(Crc("TextColor"), int(uint32_t(int(a * 255.0f) & 0xff) << 24 | rgb));
    }
}

// ---- the start screens ----

void StartMenuUpdate() {
    if (MenuManager()->GetCurrentMenuCRC() == Crc("StartMenu")) ShellHandler::StartMusic();
}

void LaunchAttractMode() {
    ShellHandler::StopMusic();
    MenuManager()->LaunchMenu(Crc("AttractModeMenu"), 0, 0, 1);
}

// ---- profiles ----

void UpdateProfileInfo() {
    if (ZoomDelay == 0) {
        if (!LastCard) {
            // the card's presence changed (CheckForPS2Memcard: always there)
            LastCard = true;
            ZoomDelay = 0x14;
            return;
        }
    } else {
        // ZoomDelay 0x14: the card checks (present and formatted, never switched: nothing to do)
        if (ZoomDelay == 0x14) LastCard = true;
        --ZoomDelay;
    }
    CUIControl* c = Ctl("Difficulty");
    if (!c) return;
    CProfileManager* pm = CProfileManager::Get();
    if (pm->GetProfileCount() == 0) {
        SetCrc(c, "Text", "menu.Globals.Null");
        return;
    }
    switch (pm->GetCurrentDifficulty()) {
    case 0: SetCrc(c, "Text", "menu.Difficulty.Easy"); break;
    case 1: SetCrc(c, "Text", "menu.Difficulty.Hard"); break;
    case 2: SetCrc(c, "Text", "menu.Difficulty.Iron"); break;
    default: break;
    }
}

void LoadProfile() {
    if (CProfileManager::Get()->GetProfileCount() <= 0) return;
    NoBackUpToTitle = FirstProfileSelected = true;
    // (CSaveManager::Update, CLoadSaveManager::UpdateUserSavedFileList / UpdateTSaves: the mission saves)
    LaunchMainMenu();
    // (CGameHelper::InitialiseChapterAndSavepoint, CUIGameManager +0x740 / +0x744 = 0)
}

bool SameName(const char* a, const char* b) {
    for (; *a && *b; ++a, ++b)
        if (std::tolower(uint8_t(*a)) != std::tolower(uint8_t(*b))) return false;
    return *a == *b;
}

void CancelLoadProfile() {
    CProfileManager* pm = CProfileManager::Get();
    for (int i = 0; i < pm->GetProfileCount(); ++i)
        if (SameName(gOldProfileName, pm->Profile(i).name)) {
            pm->SetCurrentProfileIdx(i);
            LoadProfile();
            return;
        }
    UIMessageBox(0, Crc("menu.warnings.oldProfileNotFound"), 1, LoadProfiles);
}

void ConfirmLoadProfile() {
    if (FirstProfileSelected) {
        if (!SameName(gOldProfileName, CProfileManager::Get()->GetCurrentProfile())) {
            UIMessageBox(0, Crc("menu.warnings.ProfileChange"), 0x4c, LoadProfile, CancelLoadProfile);
            return;
        }
    }
    LoadProfile();
}

void DoDeleteProfile() {
    Waiting = 0;
    UIMessageBox(Crc("menu.warnings.Deleting"), Crc("menu.Globals.DontTurnOffConsole"), 0x100);
    MMI_ProcessMenu(0x1e);
    UIMessageBoxClose();
    CProfileManager* pm = CProfileManager::Get();
    // CLoadSaveManager::DeleteCurrentAutoSaves: the profile's memory-card save (the mission autosaves: not ported)
    const bool ok = pm->DeleteProfileFile();
    if (ok) {
        pm->DeleteProfile(pm->GetCurrentProfileIdx());
        UIMessageBox(Crc("menu.General.DeleteSuccess"), 0, 0x100);
        MMI_ProcessMenu(0x1e);
        UIMessageBoxClose();
    } else {
        UIMessageBox(Crc("menu.Error.DeleteFail"), Crc("menu.Error.DeleteFailB"), 0x4c, DoRetry, DoReturn);
        Retry = 0;
        ProcessMenuAndWait(true);
    }
    LoadProfiles();
}

void DeleteProfile() {
    ZoomDelay = 0x13;
    if (CProfileManager::Get()->GetProfileCount() < 1) {
        UIMessageBox(Crc("menu.Shell.Profile.NoDelete"), 0, 0x100, {}, {}, {}, {}, 2.0f);
        return;
    }
    UIMessageBox(Crc("menu.Shell.Profile.ConfirmDeleteProfileMenu.ConfirmingProfileDeletion"),
                 Crc("menu.Shell.Profile.ConfirmDeleteProfileMenu.AllGamesLost"), 0x4c, DoDeleteProfile, DoReturn);
    Waiting = 1;
    if (fsw::cycle::shell) UIMB_Button1Pressed();
    CUIMenuManager::NestedFrames nested;  // (the profile list's X: its menu's code is still running)
    while (Waiting != 0)
        if (!ShellHandler::Process()) break;  // MMI_ProcessMenu(1) with the card watch (the card stays)
}

void AddProfileDoIt() {
    CProfileManager* pm = CProfileManager::Get();
    if (pm->AddProfile(pm->NewName(), pm->NewDifficulty(), 0)) {
        pm->SetCurrentProfileIdx(pm->GetProfileCount() - 1);
        LaunchMainMenu();  // (cGpffff8831: join a friend's online game: never)
        return;
    }
    if (pm->GetProfileCount() == CProfileManager::kMax)
        UIMessageBox(0, Crc("menu.profile.maxprofilereached"), 1, LoadProfiles);
}

void AddProfileHelper() {
    CProfileManager* pm = CProfileManager::Get();
    if (pm->FindProfile(pm->NewName()) == -1) {
        AddProfileDoIt();
        return;
    }
    MenuManager()->GoBackAMenu(true);
    UIMessageBox(0, Crc("menu.profile.AlreadyExists"), 1);
}

void ShowDifficultyMenu() {
    ZoomDelay2 = 0x14;
    CProfileManager* pm = CProfileManager::Get();
    if (pm->FindProfile(pm->NewName()) != -1) {
        UIMessageBox(0, Crc("menu.profile.AlreadyExists"), 1);
        return;
    }
    MenuManager()->LaunchMenu(Crc("NewProfileDifficultyMenu"), 0, 0, 1);
    if (!MenuManager()->GetCurrMenu()) return;
    MenuCRC("GlobalButtonLegendOff", Crc("LR"));
    MenuCRC("BackFunction", Crc("RESET_ZOOM_DELAY"));
    CUIControl* c = Ctl("DifficultyButton");
    if (!c) return;
    AddSelectorItem(c, Crc("menu.Difficulty.Easy"), Crc("SHELL_DIFF_A.tga"), Crc("menu.Difficulty.EasyDesc"), 0);
    AddSelectorItem(c, Crc("menu.Difficulty.Hard"), Crc("SHELL_DIFF_B.tga"), Crc("menu.Difficulty.HardDesc"), 0);
    if (pm->IsIronManUnlocked())
        AddSelectorItem(c, Crc("menu.Difficulty.Iron"), Crc("SHELL_DIFF_C.tga"), Crc("menu.Difficulty.IronDesc"), 0);
    SetInt(c, "AActive", 1);
    c->cbA.fn = AddProfileHelper;
}

void CreateNewProfile() {
    ZoomDelay = ZoomDelay2 = 0x13;
    // (the card checks: a full card with no game directory and profiles to delete: never here)
    if (MenuManager()->GetMenuCount() == 1 && MenuManager()->GetCurrentMenuCRC() == Crc("MessageBoxMenu"))
        MenuManager()->ClearMenuStack();
    MAX_TEXT_SIZE = 0x10;
    CProfileManager* pm = CProfileManager::Get();
    pm->InitialiseNewProfile();
    MenuManager()->LaunchMenu(Crc("NewProfileMenu"), 0, 0, 1);
    if (!MenuManager()->GetCurrMenu()) return;
    MenuCRC("LegendTextA", Crc("menu.Globals.Accept"));
    MenuCRC("LegendTextX", Crc("menu.Globals.Clear"));
    MenuCRC("GlobalButtonLegend", Crc("AX"));
    if (MenuManager()->GetMenuCount() > 1) {
        MenuCRC("GlobalButtonLegend", Crc("AXB"));
        MenuCRC("LegendTextB", Crc("menu.Globals.Back"));
    }
    if (CUIControl* c = Ctl("NameEditText")) {
        if (auto* field = dynamic_cast<CUITextEditControl*>(c)) field->anyText = true;
        c->SetProperty(Crc("Text"), static_cast<const char*>(pm->NewName()));
        SetInt(c, "AActive", 1);
        c->cbA.fn = ShowDifficultyMenu;
    }
}

// ---- Cross-save on WarriorSpy (the port's own: L1 uploads the selected profile, R1 downloads the account's) ----
namespace cloud {
using fsw::crosssave::Result;
namespace ws = fsw::warriorspy;

// What the requests carry as name and password (ws::RunAccount), memory only: the account signed in, with its device
// key, or the name and password this menu asked for.
std::string gNick, gPassword;

// profile names are the edit grid's single-byte glyphs (as SaveReplay widens them); the rest is ASCII
std::u16string Wide(const std::string& s) {
    std::u16string out;
    for (unsigned char c : s) out.push_back(c);
    return out;
}
std::u16string Text(const char* key) {
    const uint32_t crc = Crc(key);
    return LocationStringExists(crc) ? std::u16string(LocationGetString(crc)) : std::u16string();
}
std::u16string Format(const char* key, std::initializer_list<std::u16string> args) {
    std::vector<const char16_t*> a;
    for (const auto& x : args) a.push_back(x.c_str());
    char16_t out[640] = {};
    const std::u16string fmt = Text(key);
    if (fmt.empty() || !LocationFormatStringArray(out, 640, fmt.c_str(), a.data(), uint32_t(a.size()))) return fmt;
    return out;
}
// the top box's header and text
void SetBox(const std::u16string& text) {
    if (auto* h = Ctl("TheHeader")) {
        h->SetPropertyW(Crc("Text"), Text("menu.port.cloud.Title").c_str());
        SetInt(h, "Hidden", 0);
    }
    if (auto* t = Ctl("TheText")) {
        t->SetPropertyW(Crc("Text"), text.c_str());
        SetInt(t, "Hidden", 0);
    }
}
void Notice(const std::u16string& text, UIMBCallback then = LoadProfiles) {
    UIMessageBox(Crc("menu.port.cloud.Title"), Crc("menu.port.cloud.Title"), 1, std::move(then));
    SetBox(text);
}
void Forget() {
    gNick.clear(), gPassword.clear(), ws::forgetAccount();
}
void Failed(const Result& r) {
    if (r.status == ws::AccountStatus::Denied || r.status == ws::AccountStatus::Suspended) Forget();
    const char* key = !r.error.empty() ? "menu.port.cloud.Failed"
        : r.status == ws::AccountStatus::Denied ? "menu.port.cloud.Denied"
        : r.status == ws::AccountStatus::Limited ? "menu.port.cloud.Limited"
        : r.status == ws::AccountStatus::Full ? "menu.port.cloud.Full"
        : r.status == ws::AccountStatus::TooLarge ? "menu.port.cloud.TooLarge"
        : r.status == ws::AccountStatus::Empty ? "menu.port.cloud.Empty"
        : r.status == ws::AccountStatus::Disabled ? "menu.port.cloud.Disabled" : "menu.port.cloud.Failed";
    if (!r.error.empty()) MMI::BootLog("cross-save: %s", r.error.c_str());
    if (r.error.empty() && r.status == ws::AccountStatus::Suspended)  // disabled by a WarriorSpy admin
        return Notice(Wide(ws::accountMessage(r.status)));
    Notice(Text(key));
}

// A request on a worker thread behind a box without buttons; `then` runs on the menu thread with the result. The
// worker is detached and shares only this state with the box: whatever drops the box first (the box slot reused,
// the menus cleared, the game quitting) never ends the process for a std::thread still joinable.
struct Job {
    std::atomic<bool> done{false};
    bool taken = false;
    Result result;
};
void Run(const std::u16string& text, std::function<Result()> work, std::function<void(Result)> then) {
    auto job = std::make_shared<Job>();
    try {
        std::thread([job, work = std::move(work)] {
            Result r;
            try {
                r = work();
            } catch (...) {
                r.error = "WarriorSpy request failed";
            }
            job->result = std::move(r);
            job->done.store(true, std::memory_order_release);
        }).detach();
    } catch (const std::system_error& e) {
        job->result.error = e.what();
        job->done.store(true, std::memory_order_release);
    }
    UIMessageBox(Crc("menu.port.cloud.Title"), Crc("menu.port.cloud.Title"), 0x100, {}, {},
                 [job, then = std::move(then)] {
                     if (job->taken || !job->done.load(std::memory_order_acquire)) return;
                     job->taken = true;
                     UIMessageBoxClose();
                     then(std::move(job->result));
                 });
    SetBox(text);
}

// "ALPHA, saved 2026-12-15 21:04 on Linux" (the slot's profile, time and platform)
std::u16string Slot(const ws::CloudInfo& c) {
    return Format("menu.port.cloud.Slot", {Wide(c.profile), Wide(fsw::crosssave::FormatTime(c.saved)), Wide(c.platform)});
}
std::u16string Local(const char* name) {
    const int64_t t = CProfileManager::NewestFile(name);
    if (CProfileManager::Get()->FindProfile(name) < 0) return Text("menu.port.cloud.LocalNone");
    return Format("menu.port.cloud.Local", {Wide(name), Wide(fsw::crosssave::FormatTime(t))});
}

// With the account: the WarriorSpy slot's info, then `next` (asks for the account first if this run has none)
void WithInfo(std::function<void(Result)> next) {
    // `ask`: what follows a device key the server does not take any more.
    auto go = [next = std::move(next)](std::function<void()> ask) {
        Run(Text("menu.port.cloud.Connecting"),
            [nick = gNick, pass = gPassword] { return fsw::crosssave::Info(nick, pass); },
            [next, ask = std::move(ask)](Result r) {
                if (r.error.empty() && r.status == ws::AccountStatus::Denied && ask) {
                    ws::accountStore().keyEnded(ws::host, gPassword);
                    Forget();
                    return ask();
                }
                if (!r.ok()) return Failed(r);
                next(std::move(r));
            });
    };
    auto prompt = [go] {
        ui::PromptAccount([go](std::string nick, std::string password) {
            // The same sign-in as the online menus': from now on this device stays signed in.
            ws::SignIn::get().signIn(nick, password);
            gNick = std::move(nick), gPassword = std::move(password);
            LoadProfiles();
            go({});
        });
    };
    // Signed in to WarriorSpy in this run, or on this device before: no need to ask again.
    auto account = ws::rememberedAccount();
    if (!account)
        if (auto stored = ws::accountStore().automaticAccount(ws::host))
            account = ws::RunAccount{std::move(stored->nick), {}, std::move(stored->key)};
    if (!account) return prompt();
    gNick = account->requestName(), gPassword = account->requestSecret();
    go(account->key.empty() ? std::function<void()>() : prompt);
}

void Upload() {
    CProfileManager* pm = CProfileManager::Get();
    if (pm->GetProfileCount() < 1) return;
    const std::string name = pm->GetCurrentProfile();
    WithInfo([name](Result info) {
        const std::u16string text = Format("menu.port.cloud.ConfirmUpload",
            {Wide(name), Local(name.c_str()), info.present ? Slot(info.cloud) : Text("menu.port.cloud.SlotNone")});
        UIMessageBox(Crc("menu.port.cloud.Title"), Crc("menu.port.cloud.Title"), 0x4c, [name] {
            CProfileManager* pm = CProfileManager::Get();
            const int i = pm->FindProfile(name.c_str());
            int64_t saved = 0;
            auto bundle = i < 0 ? std::vector<uint8_t>{} : pm->PackProfile(i, &saved);
            if (bundle.empty()) return Notice(Text("menu.port.cloud.Failed"));
            Run(Format("menu.port.cloud.Uploading", {Wide(name)}),
                [nick = gNick, pass = gPassword, bundle = std::move(bundle), name, saved] {
                    return fsw::crosssave::Upload(nick, pass, bundle, name, saved);
                },
                [name](Result r) {
                    if (!r.ok()) return Failed(r);
                    Notice(Format("menu.port.cloud.Uploaded", {Wide(name)}));
                });
        }, LoadProfiles);
        SetBox(text);
    });
}

void Download() {
    WithInfo([](Result info) {
        if (!info.present) return Notice(Text("menu.port.cloud.Empty"));
        const std::string name = info.cloud.profile;
        const std::u16string text = Format("menu.port.cloud.ConfirmDownload",
            {Wide(name), Slot(info.cloud), Local(name.c_str())});
        UIMessageBox(Crc("menu.port.cloud.Title"), Crc("menu.port.cloud.Title"), 0x4c, [name] {
            Run(Format("menu.port.cloud.Downloading", {Wide(name)}),
                [nick = gNick, pass = gPassword] { return fsw::crosssave::Download(nick, pass); },
                [](Result r) {
                    if (!r.ok()) return Failed(r);
                    CProfile peek;
                    if (!CProfileManager::PeekBundle(r.bundle, &peek)) return Notice(Text("menu.port.cloud.Damaged"));
                    const int i = CProfileManager::Get()->InstallProfile(r.bundle);
                    if (i == -2) return Notice(Text("menu.port.cloud.NoRoom"));
                    if (i < 0) return Notice(Text("menu.port.cloud.Failed"));
                    // the downloaded profile is the selected one (gOldProfileName stays: Back restores the old)
                    Notice(Format("menu.port.cloud.Downloaded", {Wide(peek.name)}));
                });
        }, LoadProfiles);
        SetBox(text);
    });
}
}  // namespace cloud

void LoadProfiles() {
    ZoomDelay = 0x14;
    gbHidePassword = false;
    CProfileManager* pm = CProfileManager::Get();
    const int current = pm->GetCurrentProfileIdx();
    std::strncpy(gOldProfileName, pm->GetCurrentProfile(), 0xf);
    gOldProfileName[0xf] = 0;
    MenuManager()->LaunchMenu(Crc("LoadProfileMenu"), 0, 0, 1);
    if (!MenuManager()->GetCurrMenu()) return;
    MenuCRC("LegendTextA", Crc("menu.Globals.Select"));
    MenuCRC("LegendTextX", Crc("menu.Globals.Delete"));
    MenuCRC("LegendTextY", Crc("menu.Profile.Add"));
    MenuCRC("LegendTextB", Crc("menu.Globals.Back"));
    MenuCRC("GlobalButtonLegend", Crc("AXYB"));
    if (NoBackUpToTitle) MenuCRC("ClearGlobalButtonLegend", Crc("B"));  // DAT_0070e328
    if (CUIControl* c = Ctl("ProfileListButton")) {
        SetInt(c, "DeleteItems", 1);
        // the card is there and formatted, never switched: the profiles are read from it again
        pm->ReadProfileInfo(false);
        for (int i = 0; i < pm->GetProfileCount(); ++i) c->SetProperty(Crc("AppendItem"), static_cast<const char*>(pm->Profile(i).name));
        SetInt(c, "CurrentSelectedItem", current);
        c->cbX.fn = DeleteProfile;
        SetInt(c, "XActive", 1);
        c->cbA.fn = ConfirmLoadProfile;
        SetInt(c, "AActive", 1);
        c->cbY.fn = CreateNewProfile;
        SetInt(c, "YActive", 1);
        // the port's WarriorSpy cross-save: L1 uploads the selected profile, R1 downloads the account's
        c->cbL1 = {true, cloud::Upload};
        c->cbR1 = {true, cloud::Download};
        if (CUIMenu* m = MenuManager()->GetCurrMenu()) {
            m->shoulderText[0] = Crc("menu.port.cloud.LegendUpload");
            m->shoulderText[1] = Crc("menu.port.cloud.LegendDownload");
        }
        MenuCRC("UpdateFunction", Crc("UPDATE_PROFILE_INFO"));
        // Up / Down: CProfileHelper::SaveProfileInfo (the list box never calls them)
        c->cbUp.fn = c->cbDown.fn = [] { CProfileManager::Get()->WriteProfileInfo(true); };
        SetInt(c, "UpActive", 1);
        SetInt(c, "DownActive", 1);
    }
    if (NoBackUpToTitle) {
        MenuCRC("BackMenu", 0);
        // From Main, restore the previously active profile when cancelling.
        if (MenuManager()->IsMenuOnStack(Crc("MainMenu"))) {
            MenuCRC("BackFunction", 0xf82c19e3u);  // GoBackFromLoadProfiles
            MenuCRC("GlobalButtonLegend", Crc("B"));
        }
    }
    pm->SetCurrentProfileIdx(current);
}

void ResetZoomDelay() {
    ZoomDelay = 0x14;
    MenuManager()->GoBackAMenu(true);
}

void DeleteAll() {
    UIMessageBoxClose();
    CProfileManager::Get()->DeleteProfileFile();
    CreateNewProfile();
}

void StartFromStartMenu() { LoadProfiles(); }

// CUILoadGameMenus: the title's NextMenu "NewProfileMenu" (CUITimedVideoControl::LoadMenu)
void LaunchGameMenusImpl() {
    MenuManager()->ClearMenuStack();
    // LaunchGameMenus 0x1cbfe0. Native menus aggregate keyboard and
    // controllers, so use the scan path of GetGamepadFromButton 0x177fb0.
    if (!GamepadFromButton(Input::kStart) && !GamepadFromButton(Input::kCross)) return;
    ControllerReconnectManager::Get()->SetSupressed(false);
    CProfileManager* pm = CProfileManager::Get();
    if (pm->corrupt) {
        UIMessageBox(0, Crc("menu.Profile.Corrupt"), 0x21, DeleteAll);
        return;
    }
    if (pm->GetProfileCount() < 1) return;  // HandleCorruptProfiles: empty
    LoadProfile();
}

}  // namespace

namespace {

// CUITrainingDataManager (ReadData 0x1d4bb0 / ReadTrainingData 0x1d4cf8): TrainingData.csv, one entry per
// "Begin_Data" line: the next line is "name,image,description,function", the one after it "End_Data"
struct TrainingEntry { uint32_t name, desc, image, function; };  // +0 / +4 / +8 / +0xc
std::vector<TrainingEntry>* TrainingData() {
    static std::vector<TrainingEntry>* data = nullptr;
    if (data) return data;
    data = new std::vector<TrainingEntry>();
    ZeroFile f("TrainingData.csv", "rt");
    char line[0x400];
    while (f.IsOpen() && f.Gets(line, sizeof line)) {
        if (std::strncmp(line, "Begin_Data", 10) != 0) continue;
        if (!f.Gets(line, sizeof line)) break;
        TrainingEntry e = {};
        uint32_t* fields[4] = {&e.name, &e.image, &e.desc, &e.function};
        bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) {
            const char* tok = std::strtok(i == 0 ? line : nullptr, ",");
            ok = tok && *tok && (*fields[i] = Crc(tok)) != 0;
        }
        if (!ok || !f.Gets(line, sizeof line)) break;
        const char* end = std::strtok(line, ",");
        if (!end || std::strncmp(end, "End_Data", 8) != 0) break;
        data->push_back(e);
    }
    return data;
}

// ---- the in-game pause menu ----

// The solo replay stream only records local input. A mission begun
// with a partner still contains remote orders after a departure.
bool PauseReplayAvailable() {
    return !fsw::coop::Cooperative() && !fsw::coop::ContinuingSolo() &&
           CSettings::Get()->levelCRC != CSettings::s_TrainingCRC;
}

// CUIFunctionHelper::SetupPauseMenu 0x1c9740 (in a mission, not the shell: CSettings +0x1019 clear)
void SetupPauseMenuImpl(bool launch) {
    const bool inMission = !CSettings::Get()->inShell;
    // g_IsInShell (gp-0x7c10) = 1: Input::Update then reads the face buttons in the shell's order, so Triangle
    // is Back (msg 7) while the pause menu is up (PCSX2: Triangle closes it, Circle does not)
    g_IsInShell = 1;
    MenuManager()->processGameOnce = true;  // +4: one more ProcessGame draws the frame under the menu
    if (inMission) {
        MenuManager()->ClearMenuStack();
        MenuManager()->SetFlags(fsw::coop::Cooperative() ? 2 : 3);
        // MissionHandler::Pause freezes the recording at the next blocking tick.
    }
    auto layout = launch && fsw::coop::Active() ? ui::OnlinePauseLayout() : nullptr;
    if (!launch || MenuManager()->LaunchMenu(Crc("PauseMenu"), 0, 0, 1, std::move(layout))) {
        if (inMission) UIInputManager()->FocusChange();
        if (CUIControl* c = Ctl("ReplayButton")) {
            const bool playing = MissionHandler::PlayingReplay();
            SetCrc(c, "Function", playing ? "JUMP_INTO_REPLAY" : "NAME_REPLAY");
            if (fsw::coop::Active()) {
                const auto label = Crc("menu.InGame.PauseMenu.CreateReplay");
                if (LocationStringExists(label)) SetInt(c, "Text", int(label));
                else if (auto* button = dynamic_cast<CUIButton*>(c)) button->caption = u"Create Replay";
            } else {
                SetCrc(c, "Text", playing ? "menu.InGame.PauseMenu.JumpIntoReplay" : "menu.InGame.PauseMenu.SaveReplay");
            }
        }
        MenuCRC("ClearGlobalButtonLegend", Crc("Y"));
        if (CUIControl* c = Ctl("TeammateText2")) SetCrc(c, "Text", "menu.Globals.None");
        ui::live::AddMyLiveButton();
    }
    if (!PauseReplayAvailable())
        if (CUIControl* c = Ctl("ReplayButton")) SetInt(c, "Enabled", 0);
    if (CUIControl* c = Ctl("RedeployButton")) {
        const bool open = CProfileManager::Get()->IsTrainingDone() || CUIMissionDataManager::Get()->Count() > 0xe ||
                          CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::Chapters) ||
                          CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::Training);
        const bool host = fsw::coop::Split() || (fsw::coop::Active() && fsw::coop::Hosting());
        SetInt(c, "Enabled", fsw::coop::Cooperative() ? host : open);
    }
    MenuManager()->SetFocus(Crc("ResumeButton"));
    fsw::game::CInputMapManager::Get()->SetRumblePlayMode(true);
}

// CUIFunctionHelper::UpdatePauseMenu 0x1ca2c0 (the menu's update helper)
void UpdatePauseMenuImpl() {
    CUIMenu* menu = MenuManager()->GetCurrMenu();
    if (!menu || menu->Crc() != Crc("PauseMenu")) return;
    // QoL: Options stays open in co-op. The original greys it out with a partner (PAL OptionsButton Enabled 0), but the
    // picture, sound and keys are each machine's own, and the simulation keeps the agreed values (SetPreferredOptions).
    MenuCRC("ClearGlobalButtonLegend", Crc("X"));
    MenuCRC("ClearGlobalButtonLegend", Crc("Y"));
    if (CUIControl* c = Ctl("ReplayButton")) {
        if (PauseReplayAvailable()) {
            SetInt(c, "Enabled", 1);
        } else {
            SetInt(c, "Enabled", 0);
            if (c->focused) menu->SetFocusControl(Ctl("RetreatButton"));
        }
    }
    // PAL hides both. The port shows the partner's headset as the PC
    // listbox does: voiceon.tga with voice on, voiceoff.tga when muted.
    const int voice = fsw::coop::Active() ? fsw::coop::PartnerVoice() : 0;
    if (CUIControl* c = Ctl("TeammateIcon2On")) SetInt(c, "Hidden", voice != 1);
    if (CUIControl* c = Ctl("TeammateIcon2Off")) SetInt(c, "Hidden", voice != 2);
    CUIControl* teammate = Ctl("TeammateText2");
    if (!teammate) return;
    if (fsw::coop::Active()) teammate->SetPropertyW(Crc("Text"),
        (std::u16string(fsw::coop::PartnerVR() ? u"[VR] " : u"")+fsw::coop::Teammate()).c_str());
    else if (fsw::coop::Split()) teammate->SetPropertyW(Crc("Text"), u"Alpha / Bravo");
    else SetCrc(teammate, "Text", "menu.Globals.None");
    CUIControl* level = Ctl("LevelText2");
    if (CSettings::Get()->levelCRC == CSettings::s_TrainingCRC) {
        const int i = CSettings::Get()->missionIndex;
        const std::vector<TrainingEntry>& d = *TrainingData();
        if (level) SetInt(level, "Text", i >= 0 && size_t(i) < d.size() ? int(d[size_t(i)].name) : 0);
    } else if (CSettings::Get()->levelCRC != Crc("Shell")) {
        const auto* missions = CUIMissionDataManager::Get();
        const auto chapter = missions->GetMissionIndex(CSettings::Get()->levelCRC);
        if (level && chapter < missions->Count()) level->SetPropertyW(Crc("Text"), missions->At(chapter).name);
    }
}

// CUIFunctionHelper::ExitPauseMenu 0x1cb148
void ExitPauseMenuImpl() {
    g_IsInShell = 0;
    MMI::BootLog("ExitPauseMenu at VBlank %u", unsigned(MMI::BOLTVBlankCount));
    g_PauseBackground = 0;  // (and XBVideo::FreeSnapshot: the port keeps no snapshot)
    if (CSettings::Get()->inShell) {
        LaunchMainMenu();
        return;
    }
    MenuManager()->ClearMenuStack();
    MenuManager()->LaunchMenu(0, 0, 0, 1);  // BackToGame 0x1d2b40
    // MissionHandler::Pause resumes recording when the menu stops blocking.
    UIInputManager()->FocusChange();
    fsw::game::CInputMapManager::Get()->SetRumblePlayMode(false);
}

// CUIFunctionHelper::ExitMission 0x1cb350 -> ExitMissionCallback 0x1cb428: GameState::SetQuickLoad, CSettings::
// LoadShell, DeleteSavePointFile, GameState::RebootAndLoad(state, 1): back to the shell's main menu
void ExitMissionImpl() {
    // (the network game's lobby / trades: not in a solo game; DeleteSavePointFile: the save task)
    CSettings::Get()->saveType = 0;
    CSettings::Get()->levelCRC = Crc("shell");
    std::snprintf(gRebootPath, sizeof gRebootPath, "shell.pak");
    gRebootReason = 1;
    gRebootPending = true;
    MMI::BootLog("CUIFunctionHelper::ExitMission: reboot into %s", gRebootPath);
}

// LoadChangeMissionMenu 0x1c5f20 / ChangeMissionBack 0x1c6168.
// Both transitions stay on the same menu.
void ChangeMissionSelection(bool selecting) {
    auto* menus = MenuManager();
    if (!selecting) menus->SetFocus(Crc("ChangeMissionButton"));
    menus->Hide(Crc("AButton"), selecting);
    menus->Hide(Crc("AcceptText"), selecting);
    if (selecting) menus->SetFocus(Crc("ChapterButton"));
    MenuCRC("BackFunction", Crc(selecting ? "CHANGE_MISSION_BACK" : "GO_BACK"));
    MenuCRC("LegendTextA", Crc(selecting ? "menu.Shell.General.DeployMenu.Deploy" : "menu.globals.Select"));
    menus->Hide(Crc("ChapSelectHightlightImage"), !selecting);
}

// ---- the CSV function switches ----

using Handler = void (*)();
const std::unordered_map<uint32_t, Handler>& FunctionalButtons() {
    static const std::unordered_map<uint32_t, Handler> map = [] {
        std::unordered_map<uint32_t, Handler> m;
        auto add = [&](const char* name, Handler h) { m[Crc(name)] = h; };
        auto online = [](const char* name) {
            MMI::BootLog("CUIFunctionalButton: %s: online only (no network adapter)", name);
        };
        (void)online;
        add("LOAD_PLAYMENU", LoadPlayMenu);
        add("EXIT_GAME", [] {
            UIMessageBox(0, Crc("menu.InGame.ConfirmQuit.SureQuit"), 0x4c, [] { gPlatformStopped = true; });
        });
        add("RESTORE_VIDEO_DEFAULTS", [] { WriteFlag = 1; DefaultVideoMenu(); });
        add("SET_ENGLISH", [] { SelectLanguage(1); });
        add("SET_GERMAN", [] { SelectLanguage(3); });
        add("SET_FRENCH", [] { SelectLanguage(4); });
        add("SET_SPANISH", [] { SelectLanguage(5); });
        add("SET_ITALIAN", [] { SelectLanguage(6); });
        add("MSGBOX_BUTTON1", UIMB_Button1Pressed);
        add("MSGBOX_BUTTON2", UIMB_Button2Pressed);
        add("TRAINING_SELECTOR_PRESSED", BeginTraining);
        add("BEGIN_TRAINING", BeginTraining);
        add("SETUP_VIDEO_MENU", [] { ui::OpenDisplayMenu(); });
        add("SETUP_AUDIO_MENU", SetupAudioMenu);
        add("SETUP_CONTROLS_MENU", [] { SetupControlsMenu(true); });
        add("TOGGLE_TOUCH_HINTS", ToggleTouchHints);
        add("RESTORE_CONTROLS_DEFAULTS", DefaultControlsMenu);
        add("SETUP_KEYBOARD_MENU", [] { ui::OpenKeyboardMenu(); });
        add("SETUP_VR_SIGNALS", [] { ui::OpenVrReference(false); });
        add("SETUP_VR_CONTROLLERS", [] { ui::OpenVrReference(true); });
        add("SETUP_PAD_MENU", [] { ui::OpenControllerMenu(); });
        add("CONFIRM_QUIT", [] {
            UIMessageBox(Crc("menu.InGame.ConfirmQuit.SureQuit"), Crc("menu.Globals.UnsavedLost"), 0x4c,
                         [] { ExitMissionImpl(); });
        });
        add("LOAD_PROFILES", LoadProfiles);
        add("GO_BACK", [] { MenuManager()->GoBackAMenu(true); });
        add("SAVE_OPTIONS", SaveOptions);
        add("BACK_TO_MAIN", LaunchMainMenu);
        add("LOAD_BONUS", LoadBonus);
        add("OPEN_WARRIORSPY", ui::OpenWarriorSpy);
        add("OPEN_ADHOC", ui::OpenAdhoc);
        add("OPEN_LAN", ui::OpenLan);
        add("LOAD_EXTRAS", LoadExtrasMenu);
        add("LOAD_CREDITS_MENU", LoadCreditsMenu);
        add("PORT_CREDITS", OpenPortCredits);
        add("CHEAT_CODE", CheatCode);
        add("LOAD_OPTIONSMENU", LoadOptionsMenu);
        add("LIST_REPLAYS", ListReplays);
        add("NAME_REPLAY", NameReplay);
        add("TRADESAVEDREPLAY", [] { ui::live::TradeSavedReplay(gSavedReplay); });
        add("TRADE", ui::live::Trade);
        add("CANCEL_TRADE", ui::live::CancelTrade);
        add("LOAD_MYLIVE", ui::live::LoadMyLive);
        add("RECENTPLAYERS_LIST", ui::live::RecentPlayersList);
        add("FRIENDS_LIST", ui::friends::GetFriendsList);  // CUILiveManager::GetFriendsList 0x1df730
        add("JUMP_INTO_REPLAY", [] {  // 0x1cf5d8
            ExitPauseMenuImpl();
            MissionHandler::JumpIntoReplay();
        });
        add("LOAD_SOLO", [] { LoadDeployMenu(false); });
        add("SETUP_REDEPLOY_MENU", [] { LoadDeployMenu(true); });
        add("CHANGE_MISSION", [] { ChangeMissionSelection(true); });
        add("CHANGE_MISSION_DONE", [] { Deploy(2); });  // 0x1c6398
        add("DEPLOY", [] { Deploy(2); });
        add("CONFIRM_REDEPLOY", [] {
            UIMessageBox(Crc("menu.InGame.RedeployMenu.Redeploy"), Crc("menu.Globals.UnsavedLost"), 0x4c,
                         [] { Deploy(4); });
        });
        add("BEGIN_REPLAY", [] { ViewCheckpointReplay(false); });
        add("VIEW_COOP_REPLAY", [] { ViewCheckpointReplay(true); });
        // 0x985e416c (its name is not in the binary): LaunchMainMenu
        m[0x985e416cu] = LaunchMainMenu;
        // replay playback and the in-game pause menu
        for (const char* name : {"CONFIRM_EXITDEMO"})
            m[Crc(name)] = nullptr;
        m[0xd6cc1828u] = m.at(Crc("BEGIN_REPLAY"));  // 0x1b4530 shares the solo action
        // CUIFunctionalButton::ProcessMessage: 0x9a589152 ExitPauseMenu, 0x138b746d SetupPauseMenu(true)
        m[0x9a589152u] = ExitPauseMenuImpl;
        // 0xe5354623 (DEPLOYPAUSE, the pause menu's Resume) DeployPauseMenu 0x1cae88: the network game's host with
        // players starts the game (CUIGameManager::StartGame(2)); otherwise ExitPauseMenu
        m[0xe5354623u] = ExitPauseMenuImpl;
        m[0x138b746du] = [] { SetupPauseMenuImpl(true); };
        // the online / co-op entries: with no network adapter (MMI::Dev9Devices 0) they never get a menu
        for (const char* name : {"LOAD_COOP", "TERM_NETWORK", "RESTORE_ONLINE_DEFAULTS", "OPTI_MATCH_SELECTOR_PRESSED",
                                 "GET_NETCFG", "GOOD_ATTITUDE", "LOAD_JOIN_LINK",
                                 "CONFIRM_ACCOUNT_CREATION", "SELECT_ACCOUNT", "SETUP_ONLINE_MENU",
                                 "LOAD_HOST_LINK"})
            m[Crc(name)] = nullptr;
        m[0x51d05901u] = nullptr;  // LoadLink (the system link menu: g_SystemLinkEnabled 0)
        return m;
    }();
    return map;
}

}  // namespace

const char* SelectedReplayProfile() { return ReplayProfile(); }
CLoadSaveManager& UserReplayFiles() { return gReplayFiles; }

void ListReplaysFor(std::function<void(int)> select) {
    ListReplays();
    gReplayPick = std::move(select);
}

// ---- the hooks ui_menu / ui_controls call ----

void RefreshMainMenu() { ControllerReconnectManager::Get()->SetSupressed(false); }  // 0x1c5228
void RefreshPlayMenu() { RefreshPlayMenuImpl(); }

bool CallFunctionalButton(uint32_t crc, CUIFunctionalButton* b) {
    // 0x1b3c40 plays the activation sound before dispatching a recognized
    // action. Unknown actions fall through to CUIButton, which plays its own.
#ifndef __vita__
    if (b && crc == Crc("OPEN_SPLIT")) {
        CUIButton::PlaySound(b->activatedSound);
        ui::OpenSplit(*b);
        return true;
    }
    if (b && crc == Crc("SPLIT_DEPLOY")) {
        const auto mission = ui::SelectSplitMission();
        if (!mission) return false;
        CUIButton::PlaySound(b->activatedSound);
        // QoL (owner item 29): the deploy menu (chapter, the save timeline with its snapshot) as in the campaign
        LoadDeployMenu(false);
        splitDeploy = true;
        savePointSel = -1;  // use the selected mission's latest, independent of the initial solo chapter
        gChapter = CUIMissionDataManager::Get()->GetMissionIndex(mission);
        RefreshChapter();
        return true;
    }
#endif
    if (b && crc == Crc("LOAD_LIVEMENUS")) {
        CUIButton::PlaySound(b->activatedSound);
        ui::OpenMultiplayer(*b);
        return true;
    }
    const auto& map = FunctionalButtons();
    const auto it = map.find(crc);
    if (it == map.end()) return false;
    if (b) CUIButton::PlaySound(b->activatedSound);
    if (it->second) it->second();
    else MMI::BootLog("CUIFunctionalButton: %s (0x%08x): not ported (replays / pause / online)", InvertCRC(crc) ? InvertCRC(crc) : "?", crc);
    return true;
}

// CUIMenu::CallHelperFunction 0x48b6f8
bool CallMenuHelper(uint32_t crc) {
    if (crc == Crc("ONLINE_BACK")) {
        ui::CancelOnline();
        return true;
    }
    static const std::unordered_map<uint32_t, Handler> map = [] {
        std::unordered_map<uint32_t, Handler> m;
        auto add = [&](const char* name, Handler h) { m[Crc(name)] = h; };
        add("CHANGE_MISSION_BACK", [] { ChangeMissionSelection(false); });
        add("BACK_TO_MAIN", LaunchMainMenu);
        m[0xb334204bu] = LaunchMainMenu;
        add("UPDATE_OPTIONS_MENU", UpdateOptionsMenu);
        add("APPLY_OPTIONS_MENU", ApplyOptionsMenu);
        add("SAVE_OPTIONS", SaveOptions);
        add("CREDITS_UPDATE", UpdateCreditsMenu);
        add("GO_BACK", [] { MenuManager()->GoBackAMenu(true); });
        add("UPDATE_PROFILE_INFO", UpdateProfileInfo);
        add("UPDATE_CREATE_PROFILE", [] {});
        add("RESET_ZOOM_DELAY", ResetZoomDelay);
        add("BONUS_MENU_UPDATE", [] {
            if (MenuManager()->GetCurrentMenuCRC() == Crc("ShowBonuses")) ShellHandler::StartMusic();
        });
        add("EXIT_PAUSEMENU", ExitPauseMenuImpl);
        add("GO_BACK_FROM_DEPLOY", [] {
            CSettings::Get()->soloFlag = true;
            MenuManager()->GoBackToOneOf(Crc("MainMenu"), Crc("LiveMainMenu"), Crc("PlayMenu"), 0);
        });
        add("START_MENU_UPDATE", StartMenuUpdate);
        add("MSGBOX_BACK", UIMB_Back);
        add("START_MENU_DONE", [] {
            CSoundEngine::Get()->Play(0x520454e7u);  // menu::poc_confirmbeep
            StartFromStartMenu();
        });
        add("RESTORE_OPTIONS_AND_GO_BACK", RestoreOptionsAndBack);
        add("START_SCREEN_TIMEOUT", LaunchAttractMode);
        m[0xf82c19e3u] = CancelLoadProfile;  // GoBackFromLoadProfiles
        add("MAPZOOMSTART_UPDATE", [] { ToMapZoomUpdate(9); });
        add("MAPZOOMSTART_TRAINING_UPDATE", [] { ToMapZoomUpdate(9); });
        // the deploy menu and the in-game pause menu
        add("DEPLOY_UPDATE", [] {});
        add("REDEPLOY_UPDATE", [] {});
        add("UPDATE_PAUSEMENU", UpdatePauseMenuImpl);
        add("UPDATE_TRADE_BUTTON", ui::live::UpdateTradeButton);
        m[0x138b746du] = [] { SetupPauseMenuImpl(true); };
        return m;
    }();
    const auto it = map.find(crc);
    if (it == map.end()) return false;
    it->second();
    return true;
}

// CUIControl::CallHelperFunction 0x48d430
bool CallControlHelper(uint32_t crc, CUIControl* c) {
    CSettings* s = CSettings::Get();
    if (crc == Crc("ADJUST_SUBTITLES")) HUDSubtitleManager = s->subtitles != 0;
    else if (crc == 0x24075895u) {}  // AdjustVoiceLevel: empty
    else if (crc == Crc("ADJUST_SPEECH_LEVEL") || crc == 0x21d5ed05u) AdjustSpeechLevel(c->GetValueFloat());
    else if (crc == Crc("ADJUST_REPLAYS")) AdjustReplays(c->GetValueInt());
    else if (crc == Crc("ADJUST_GAMMA_LEVEL")) {}  // AdjustGammaLevel(min + max - value): empty in this build
    else if (crc == Crc("ADJUST_RUMBLE")) {
        // AdjustRumbleLevel 0x1c7e48 uses the options channel only on enabling.
        if (c->GetValueInt() > 0) {
            auto* map = fsw::game::CInputMapManager::Get();
            map->SetRumbleModifyMode(true);
            map->StartLinearFallofRumble(1, 1, 1, 1);
            map->SetRumbleModifyMode(false);
        }
    }
    else if (crc == Crc("ADJUST_TIMELINE")) {
        // CGameHelper::AdjustTimeline 0x1bf3e8 stores the interval before refreshing the menu.
        savePointSel = c->GetValueInt();
        RefreshChapter();
    }
    else if (crc == Crc("ADJUST_SOUND_LEVEL")) AdjustSoundLevel(c->GetValueFloat());
    else if (crc == Crc("ADJUST_MUSIC_LEVEL")) AdjustMusicLevel(c->GetValueFloat());
    else if (crc == Crc("ADJUST_SOUNDTYPE")) AdjustSoundType(c->GetValueInt());
    else {
        WriteFlag = 0;
        return false;
    }
    WriteFlag = 1;
    return true;
}

// CUITrainingDataManager::AddTrainingData 0x1d4860 (the training is done in this build: every lesson is listed)
void AddTrainingData(CUIControl* c) {
    if (!c) return;
    const std::vector<TrainingEntry>& data = *TrainingData();
    SetInt(c, "DeleteItems", 1);
    SetInt(c, "Text", 0);
    for (const TrainingEntry& e : data) AddSelectorItem(c, e.name, e.image, 0, e.function);
    CSettings::Get()->missionIndex = 0;
    SetInt(c, "CurrentSelectedItem", 0);
    if (MenuManager()->GetCurrentMenuCRC() == Crc("BasicTrainingMenu")) MenuCRC("GlobalButtonLegendOff", Crc("LR"));
}

// CUIMenuManagerImplement::LaunchMenu's MainMenu checks: false when there is no profile (the checks did the rest)
bool LaunchMainMenuChecks() {
    CProfileManager* pm = CProfileManager::Get();
    if (pm->GetProfileCount() >= 1) return true;
    MenuManager()->ClearMenuStack();
    if (pm->corrupt) {
        UIMessageBox(0, Crc("menu.Profile.Corrupt"), 0x21, DeleteAll);
        return false;
    }
    if (pm->GetProfileCount() > 0) LoadProfile();  // (HandleCorruptProfiles otherwise: empty)
    return false;
}

void LaunchGameMenus() { LaunchGameMenusImpl(); }

// ---- ShellHandler ----

namespace ShellHandler {

// 0x3169c8 InitSettings: the data registers the menus' DataRef columns name
static void InitSettings() {
    CSettings* s = CSettings::Get();
    CUIDataRegister* r = DataRegistry();
    CProfileManager::Get()->RegisterData();
    r->UIRegisterInt("TrainingSelected", &s->missionIndex);
    r->UIRegisterInt("MissionsData", &s->missionIndex1000);
    r->UIRegisterInt("SelectedBonus", &selectedBonus);
    r->UIRegisterInt("RumbleData", &s->rumble);
    r->UIRegisterInt("CameraVData", &s->cameraV);
    r->UIRegisterInt("CameraHData", &s->cameraH);
    r->UIRegisterInt("SubtitlesData", &s->subtitles);
    r->UIRegisterInt("SoundType", &s->soundType);
    r->UIRegisterInt("SaveReplays", &s->saveReplays);
}

void Init(bool inShell, bool returning) {
    (void)inShell;
    InitSettings();
    gShellMusic.reset();
    gMapZoomCounter = gMapZoomReason = 0;
    gReturning = returning;
    gRebootPending = false;
    gPlatformStopped = false;
}

void Enter() { MenuManager()->ShellInit(gReturning); }

bool Process() {
    if (gRebootPending || gPlatformStopped) return false;
    const uint32_t ms = MMI::VBlankStepMs();
    const float step = float(double(ms) / 1000.0);
    // ProcessBegin 0x316778: ZeroTime::Update (the measured frame: one VBlank, 20 ms PAL, 16 / 17 ms NTSC), the
    // music variable, CSoundEngine::Update(GetStep); ProcessInput / ProcessUpdateAndRender pass the same step.
    {
        fsw::profile::Scope timer(fsw::profile::Tick);
        ui::AdvanceClock(ms);
        CSoundEngine* e = CSoundEngine::Get();
        e->SetVariable(1, 10000);
        { fsw::profile::Scope audio(fsw::profile::Audio); e->Update(step); }
        const bool zoom = CUIIcon3D::Zooming();
        if (!zoom) {
            Input::Update();
            fsw::game::CInput::Update(step);  // ProcessInput 0x31686c, including the options motors
            UIInputManager()->Update(step);
            MenuManager()->ShellUpdate(ms);
        }
    }
    {
        fsw::profile::Scope timer(fsw::profile::List);
        Display& d = GetDisplay();
        // Menu controls advance zoom and launch helpers during submission.
        // Keep that traversal on every tick, with no drawing target when capped.
        const bool draw = MMI::WillPresent();
        if (draw) d.BeginFrame();
        ui::SetDrawList(draw ? &d.list() : nullptr);
        // Port: the 4:3 pages' side bars in dark gray; a full-screen movie (the menu that shows only its movie,
        // CUIMenu::Render's test) keeps them black, and so does a message box's darkening overlay, which then covers
        // the whole width like the page's own black.
        if (draw && !fsw::script::CScript::IsMoviePlaying() && VideoDecoderCount() != 1 &&
            !MenuManager()->PopupOverlayShown() && !MenuManager()->WideBackdropShown())
            ui::DrawSideBars(d.list());
        MenuManager()->ShellProcess();
        // ProcessUpdateAndRender 0x3168a0 checks the pad after the menus, even during map zoom.
        auto* reconnect = ControllerReconnectManager::Get();
        reconnect->Update(step);
        if (draw && reconnect->Displaying()) {
            int w, h;
            ui::kbm::OutputSize(&w, &h);
            if (w <= 0 || h <= 0) w = int(kFrameWidth), h = int(kFrameHeight);
            reconnect->Render(d.list(), ComputeFrameLayout(w, h));
        }
#ifdef __vita__
        if (fsw::cycle::panel) fsw::cycle::panel();
#endif
        ui::SetDrawList(nullptr);
        if (draw) d.EndFrame();
    }
    if (!MMI::WaitVSync()) gPlatformStopped = true;
    return !gRebootPending && !gPlatformStopped;
}

void Exit() {
    StopMusic();
    // (ReadSettings: the reboot's GameState; ShellExit: the menus' textures, freed with the level)
    MenuManager()->ClearMenuStack();
}

void StartMusic() {
    if (gShellMusic) return;
    CSoundEngine* e = CSoundEngine::Get();
    e->SetVariable(1, 10000);
    gShellMusic = e->PlayControlledMultichannel(CalcLowerCRC("music::shell_music"), -1.0f, true);
}

void StopMusic() {
    if (!gShellMusic) return;
    gShellMusic->Stop(true);
    gShellMusic.reset();
}

}  // namespace ShellHandler

void ChangeLanguage(int language) {
    if (language <= 0 || language == CSettings::Get()->language) return;
    MMI::BootLog("language: changed in game to %d (%s)", language, LocationGetLanguageName(language));
    gPresetLanguage = language;
    gLanguageChosen = true;
    LocationSwitchLanguage(language);
    CSettings::Get()->language = CurrentLanguage = LocationCurrLanguage();
    CUIMissionDataManager::Get()->ResolveNames();
}

namespace {
// dev only (no counterpart in the original): FSW_DEV_DEPLOY=<mission>[:<point>] deploys straight from the first
// shell start, as the Deploy menu would: mission L1..L5 (the lessons), 1..11 or C1..C11 (the chapters), E1..E3
// (the epilogues); point = a save point of the profile "Dev" in --saves (1-based, the Deploy timeline's order: Kilo /
// Oscar first, then the reports; "last" = the latest). FSW_DEV_DEPLOY_DIFFICULTY=0|1|2 for a new profile (0).
// The profile's message boxes are confirmed. notes/ROUTES.md.
bool DevDeploy() {
    const char* spec = fsw::DevSwitch("FSW_DEV_DEPLOY");
    if (!spec || !*spec) spec = gDevDeploySpec.c_str();
    if (!*spec) return false;
    std::string s = spec, point;
    if (const auto colon = s.find(':'); colon != std::string::npos) point = s.substr(colon + 1), s.resize(colon);
    int lesson = -1;
    unsigned chapter = 0;
    const auto number = [](const std::string& t) { return t.empty() ? -1 : std::atoi(t.c_str()); };
    const char kind = s.empty() ? 0 : char(std::toupper(static_cast<unsigned char>(s[0])));
    if (kind == 'L' && number(s.substr(1)) >= 1 && number(s.substr(1)) <= 5) lesson = number(s.substr(1)) - 1;
    else if (kind == 'E' && number(s.substr(1)) >= 1 && number(s.substr(1)) <= 3) chapter = unsigned(10 + number(s.substr(1)));
    else if (const int n = number(kind == 'C' ? s.substr(1) : s); n >= 1 && n <= 11) chapter = unsigned(n - 1);
    else {
        MMI::BootLog("FSW_DEV_DEPLOY: malformed (%s), ignored", spec);
        return false;
    }
    auto* missions = CUIMissionDataManager::Get();
    if (lesson < 0 && chapter >= missions->Count()) {
        MMI::BootLog("FSW_DEV_DEPLOY: chapter %u not in this install", chapter + 1);
        return false;
    }
    gDevDeploying = true;
    SelectLanguage(StartLanguage());
    LoadLanguage();
    auto* profiles = CProfileManager::Get();
    profiles->ReadProfileInfo(false);
    const char* difficulty = fsw::DevSwitch("FSW_DEV_DEPLOY_DIFFICULTY");
    profiles->AddProfile("Dev", difficulty ? std::atoi(difficulty) : 0, 0);
    profiles->ReadProfileInfo(true);  // the profile's game options
    gDevDeploying = false;
    fsw::cycle::Deploy(lesson, chapter, false);
    // FSW_DEV_DEPLOY_ZOOM=1: with the map zoom, as the Deploy menu starts it (ToMapZoomUpdate); else the quick load
    if (const char* zoom = fsw::DevSwitch("FSW_DEV_DEPLOY_ZOOM"); zoom && *zoom == '1') gRebootReason = 3;
    if (lesson < 0 && !point.empty()) {
        const auto points = profiles->DeployPoints(chapter);
        const int index = point == "last" ? int(points.size()) : number(point);
        if (index < 1 || size_t(index) > points.size()) {
            MMI::BootLog("FSW_DEV_DEPLOY: no save point %s in chapter %u (%zu saved)", point.c_str(), chapter + 1,
                         points.size());
        } else {
            const auto& p = points[size_t(index - 1)];
            loadCheckpoint = true;
            reportSlot = p.kind == Checkpoint::Report ? int(p.slot) : -1;
            MMI::BootLog("FSW_DEV_DEPLOY: save point %d %s", index, p.label.c_str());
        }
    }
    MMI::BootLog("FSW_DEV_DEPLOY: %s (lesson %d, chapter %u)", spec, lesson, chapter + 1);
    gDevDeployRun = true;
    return true;
}
}  // namespace

// CUIMenuManagerImplement::ShellInit 0x490580
void CUIMenuManager::ShellInit(bool returning) {
    if (returning) ControllerReconnectManager::Get()->SetSupressed(false);  // 0x4905f0
    fsw::game::CInputMapManager::Get()->SetRumblePlayMode(true);  // 0x49059c
    SetFlags(1);
    static bool devDeployed = false;
    if (!returning && !devDeployed && !fsw::cycle::shell) {
        devDeployed = true;
        if (DevDeploy()) return;
    }
    if (fsw::cycle::shell && !returning) {
        SelectLanguage(1);
        LoadLanguage();
        CProfileManager::Get()->AddProfile("Cycle", 1, 0);
        returning = true;
    }
    // PC ShellInit 0x10196830 uses the configured language and opens THQMenu directly.
    if (fsw::pc::installed()) {
        SelectLanguage(StartLanguage());
        LoadLanguage();
        if (!returning) {
            LaunchMenu(Crc("THQMenu"), 0, 0, 1);
            return;
        }
    }
    if (returning) {
        ShellHandler::StartMusic();
        if (gRebootReason == 8) LaunchMenu(Crc("StartMenu"), 0, 0, 1);
        else {
            LaunchMainMenu();
            ui::ResumeLobby();
        }
        if (const uint32_t notice = std::exchange(gMenuNotice, 0)) UIMessageBox(0, notice, 1);
        return;
    }
    // (CUIInputManager::SetDevice(1)) wait for controller 1
    while (!(MMI::BOLTActiveControllers & 1) && MMI::BOLTVBlankCount != 0xffffffffu) {
        MMI_ProcessMenu(1);
        if (gRebootPending) return;
    }
    if (gLanguageMenu && ZeroFile::FindMemFile("LocMenu.csv")) LanguageMenu();
    else SelectLanguage(StartLanguage());  // QoL: no language menu (single-language discs omit LocMenu anyway)
    if (gPlatformStopped) return;
    LoadLanguage();
    UIMessageBox(0, 0, 0);
    BootupMemcardCheck();
    DisplayCopyrightScreen();
    if (gPlatformStopped) return;
    DisplayPublisherLogo();
    if (gPlatformStopped) return;
    LaunchMenu(Crc("THQMenu"), 0, 0, 1);
}

void SetupPauseMenu(bool launch) { SetupPauseMenuImpl(launch); }
void ExitPauseMenu() { ExitPauseMenuImpl(); }
// CUIFunctionHelper::IsInPauseMenu 0x1c9668 (a movie playing over a second menu is not ported: no in-mission movies)
bool IsInPauseMenu() {
    if (CSettings::Get()->inShell) return false;
    const int n = MenuManager()->GetMenuCount();
    if (n <= 0) return false;
    if (n >= 2) return true;
    const CUIMenu* m = MenuManager()->GetCurrMenu();
    return m && m->Crc() == Crc("PauseMenu");
}
// CUIFunctionHelper::LoadTrainingFromGame 0x1d29e0, called by the lesson movie callback.
void ReloadTrainingLesson(bool resume) {
    loadCheckpoint = resume;
    reportSlot = -1;
    CSettings::Get()->saveType = 3;
    Reboot(4);
}

void RefreshHostTimeline(unsigned chapter) {
    gChapter = chapter;
    savePointSel = -1;  // the host panel's chapter change, as IncDecChapter 0x1bf310
    RefreshChapter();
}

// CProfileManager::IsChapterCRCUnlocked 0x166388 (crc, false): a level outside the mission list counts as unlocked
bool ChapterCRCUnlocked(uint32_t levelCRC) {
    const auto* missions = CUIMissionDataManager::Get();
    const auto index = missions->GetMissionIndex(levelCRC);
    return index >= missions->Count() || ChapterUnlocked(index);
}

bool CurrentChapterUnlocked() {
    if (fsw::coop::ContinuingSolo()) return false;
    const auto* missions = CUIMissionDataManager::Get();
    const auto index = missions->GetMissionIndex(CSettings::Get()->levelCRC);
    return index < missions->Count() && (fsw::coop::Cooperative() || ChapterUnlocked(index));
}

// CMissionScript::OnStop 0x2e3cb8 and LoadLastSave 0x1cfe38; false: no reload, the level goes on.
bool ReloadFromSavePoint(int slot, Checkpoint point) {
    if (gRebootPending || fsw::coop::ContinuingSolo()) return false;
    if (fsw::coop::Active()) {
        if (!fsw::coop::TakeRebootForSaves()) return false;
        if (fsw::coop::Hosting()) {
            const auto mission = CSettings::Get()->levelCRC;
            const auto chapter = CUIMissionDataManager::Get()->GetMissionIndex(mission);
            auto save = slot >= 0 ? CProfileManager::Get()->ReadCheckpoint(Checkpoint::Report, chapter, unsigned(slot))
                                  : CProfileManager::Get()->ReadCheckpoint(point, chapter, 0);
            if (save.empty()) return false;
            fsw::coop::Redeploy(mission, std::move(save), false);
        }
        return true;
    }
    if (fsw::coop::Split()) {
        // MissionHandler::ProcessSavepoints 0x174340 reboots after every save point, also with two players: split
        // screen redeploys the mission with both players from the save just written (as ReloadFailedMission)
        loadCheckpoint = true;
        reportSlot = slot;
        CSettings::Get()->saveType = 0;
        DeployOnlineMission(CSettings::Get()->levelCRC);
        return true;
    }
    // MissionHandler::SavingScreenCallback 0x175200: alone, the game reboots and loads the save only with Save
    // Replays on (MMI_SaveReplays, the replay then starts at the save); otherwise the mission goes on as it is
    if (!CSettings::Get()->saveReplays) return false;
    if (point == Checkpoint::Training) {
        ReloadTrainingLesson(true);
        return true;
    }
    loadCheckpoint = true;
    reportSlot = slot;
    CSettings::Get()->saveType = 0;
    Reboot(1);
    return true;
}

void RequestReboot(int reason) { Reboot(reason); }

void ReloadFailedMission() {
    if (fsw::coop::ContinuingSolo()) return ExitMissionImpl();
    if (fsw::coop::Active()) {
        if (!fsw::coop::Hosting()) return;
        const auto mission = CSettings::Get()->levelCRC;
        const auto chapter = CUIMissionDataManager::Get()->GetMissionIndex(mission);
        const auto points = CProfileManager::Get()->DeployPoints(chapter);
        std::string save;
        if (!points.empty()) {
            const auto& last = points.back();
            save = CProfileManager::Get()->ReadCheckpoint(last.kind, chapter, last.slot);
        }
        return fsw::coop::Redeploy(mission, std::move(save), true);
    }
    if (fsw::coop::Split()) {
        // QoL (owner item 29): as the online host (above): the mission again from its last save
        if (gRebootPending) return;
        const auto chapter = CUIMissionDataManager::Get()->GetMissionIndex(CSettings::Get()->levelCRC);
        const auto points = CProfileManager::Get()->DeployPoints(chapter);
        loadCheckpoint = !points.empty();
        reportSlot = loadCheckpoint && points.back().kind == Checkpoint::Report ? int(points.back().slot) : -1;
        fsw::cycle::retryOrders = fsw::cycle::scriptedOrders;
        return DeployOnlineMission(CSettings::Get()->levelCRC);
    }
    if (gRebootPending) return;
    auto* settings = CSettings::Get();
    const auto chapter = CUIMissionDataManager::Get()->GetMissionIndex(settings->levelCRC);
    if (chapter >= CUIMissionDataManager::Get()->Count()) return;
    const auto point = chapter ? Checkpoint::Oscar : Checkpoint::Kilo;
    const auto reports = CProfileManager::Get()->ReportLabels(chapter);
    const bool saved = !reports.empty() || CProfileManager::Get()->ReadCheckpoint(point, chapter).starts_with(
        chapter ? "FSW-Oscar-1 " : "FSW-Kilo-1 ");
    // OnStop 0x2e3cb8 switches to shell input. Cross retries, Triangle
    // (Back) asks to save and watch the attempt. No returns to the choice.
    g_IsInShell = 1;
    const bool offer = settings->saveReplays && !MissionHandler::PlayingReplay();
    for (;;) {
        if (offer) UIMessageBox(0xac78657d, 0, 0x80, DoReturn, DoYes);
        else {
            UIMessageBox(saved ? 0xd4c0bb68 : 0xd001a6df, 0, 1, DoReturn);
            if (auto* button = Ctl("TheButton1")) button->SetProperty(Crc("YPos"), 2.0f);
        }
        Yes = 0;
        ProcessMenuAndWait(true);
        if (gPlatformStopped || !Yes) break;
        UIMessageBox(0, Crc("menu.warnings.WantSave"), 0x24c, DoYes, DoReturn);
        Yes = 0;
        ProcessMenuAndWait(true);
        if (gPlatformStopped) break;
        if (!Yes) continue;

        // LoadLastReplay 0x1d0078 goes directly to the replay reboot.
        CLoadSaveFile file;
        if (MissionHandler::CaptureReplay(file, true) && CProfileManager::Get()->SaveFailedReplay(chapter, file)) {
            const bool resumed = !file.replayStart.empty();
            const bool report = file.replayStart.starts_with("FSW-Report-1 ");
            if (MissionHandler::QueueReplay(std::move(file))) {
                loadCheckpoint = resumed;
                reportSlot = report ? 0 : -1;
                settings->saveType = 2;
                g_IsInShell = 0;
                return Reboot(5);
            }
        }
        auto key = Crc("menu.ingame.savegameinstead");
        if (!LocationStringExists(key)) key = Crc("menu.Error.SaveFailB");
        UIMessageBox(0, key, 1, DoReturn);
        ProcessMenuAndWait(true);
        break;
    }
    g_IsInShell = 0;
    if (gPlatformStopped) return;
    fsw::cycle::retryOrders = fsw::cycle::scriptedOrders;
    loadCheckpoint = saved;
    reportSlot = int(reports.size()) - 1;
    settings->saveType = 0;
    Reboot(1);
}

void DeployOnlineMission(uint32_t mission) {
    gChapter = CUIMissionDataManager::Get()->GetMissionIndex(mission);
    auto* settings = CSettings::Get();
    settings->soloFlag = false;
    settings->levelCRC = mission;
    settings->missionIndex1000 = int(gChapter);
    settings->saveType = 0;
    if (!fsw::coop::Split()) {
        loadCheckpoint = fsw::coop::Active() && !fsw::coop::Snapshot().empty();
        reportSlot = loadCheckpoint && fsw::coop::Snapshot().starts_with("FSW-Report-1 ") ? 0 : -1;
    }
    Reboot(1);
}

// ConfirmDropRemotePlayer 0x1cb5d8 and UpdateRemotePlayer 0x1cb688.
// The countdown follows whole system seconds even when ZeroTime is frozen.
void UpdatePartnerWait(bool waiting, uint32_t clockMs, uint32_t seconds) {
    auto* box = TopBox();
    if (!waiting) {
        // CancelDropPlayer 0x21d308. The turn arrived while the box was up.
        if (box && box->partnerWaitStart) UIMessageBoxClose();
        return;
    }
    const auto second = clockMs / 1000;
    if (!box || !box->partnerWaitStart) {
        const auto key = Crc("menu.XBoxLive.DropPlayer.NewWaitingText");
        // DropRemotePlayer 0x1cb660 ignores presses before expiry.
        if (gBoxCount == kMaxBoxes) return;
        UIMessageBox(0, key, 0x24, [] {});
        box = TopBox();
        box->partnerWaitStart = second;
        if (!LocationStringExists(key))
            if (auto* text = Ctl("TheText"))
                text->SetPropertyW(Crc("Text"), u"Waiting for your teammate to reconnect.");
    }
    const uint32_t elapsed = second - *box->partnerWaitStart;
    if (elapsed >= seconds) return OnlinePartnerLeft();
    // s_Countdown 0x4fe0c8, localized 10 through 1. Hold 1 for the last second.
    static constexpr uint32_t labels[] = {
        0xd113435c, 0xb7cdacbd, 0xa4048f02, 0x729bd3ee, 0x4de3f0f0,
        0xd43eecf6, 0xf050d342, 0xfc23cf3f, 0x65715bf7, 0x13ddcd7d
    };
    if (auto* button = dynamic_cast<CUIButton*>(box->control[0])) {
        if (const uint32_t left = seconds - elapsed; left > 11) {
            // before the original's countdown: plain numbers
            const auto text = std::to_string(left - 1);
            SetInt(button, "Text", 0);
            button->caption.assign(text.begin(), text.end());
            return;
        }
        const auto index = std::min(elapsed + 11 - seconds, 9u);
        button->caption.clear();
        SetInt(button, "Text", int(labels[index]));
        if (!LocationStringExists(labels[index]))
            button->caption = index ? std::u16string(1, char16_t(u'0' + 10 - index)) : u"10";
    }
}

// ConfirmRemotePlayerHasNotLeftGame 0x1cbc68, mission branch.
void OnlinePartnerLeft(bool movieTimeout) {
    const bool dropped = TopBox() && TopBox()->partnerWaitStart.has_value();
    auto* profiles = CProfileManager::Get();
    const int index = profiles->GetCurrentProfileIdx();
    const auto* missions = CUIMissionDataManager::Get();
    const auto chapter = missions->GetMissionIndex(CSettings::Get()->levelCRC);
    const bool locked = (movieTimeout || !fsw::coop::Hosting()) &&
        (index < 0 || index >= profiles->GetProfileCount() || chapter >= missions->Count() ||
         !ChapterUnlocked(chapter));
    fsw::coop::ContinueSolo();
    ui::LeaveRoom();
    MenuManager()->ClearMenuStack();
    MenuManager()->processGameOnce = false;
    g_IsInShell = 1;
    // CNetManager::UpdateFMV 0x22ab78 also checks mission index 10.
    // Removing the movie menu interrupts playback. Finish its script
    // on acknowledgement, just as when the player skips the movie.
    const bool movie = fsw::script::CScript::MovieStream() != 0;
    const bool finale = movie && chapter == 10;
    auto resume = [movie] {
        g_IsInShell = 0;
        g_PauseBackground = 0;
        UIInputManager()->FocusChange();
        if (movie) fsw::script::CScript::MovieDone();
    };
    if (finale) {
        const auto key = Crc("menu.error.live.partnerleftatend");
        UIMessageBox(0, key, 1, resume);
        if (!LocationStringExists(key))
            if (auto* text = Ctl("TheText"))
                text->SetPropertyW(Crc("Text"), u"Mission complete. The session has ended.");
        if (fsw::cycle::shell) UIMB_Button1Pressed();  // dev cycler: acknowledge (its menu presses may be off)
        return;
    }
    // 0x1cbdac removes the active marker and blocks later script registrations.
    fsw::script::DisableSavePoints();
    // UpdateFMV calls HandleRestoreFailure 0x22c9d8 on timeout.
    // ConfirmSoloPlayNoSaves 0x22c940 warns again for a locked chapter.
    const auto key = Crc(movieTimeout ? "menu.error.live.failedrestorenetsession" :
                         locked ? "menu.XBoxLive.PlayerLeftGame.PlayerLeft2" :
                                  "menu.XBoxLive.PlayerLeftGame.PlayerLeft");
    UIMessageBox(0, key, 1, [resume, movieTimeout, locked] {
        resume();
        if (movieTimeout && locked) UIMessageBox(0, Crc("menu.warnings.general.SavesDisabled"), 1);
    });
    if (!LocationStringExists(key))
        if (auto* text = Ctl("TheText"))
            text->SetPropertyW(Crc("Text"), movieTimeout ?
                u"Connection lost. You can continue offline without saving." : locked ?
                u"Your teammate left. This chapter is locked at this difficulty. You can continue without saving." :
                u"Your teammate left. You can continue offline without saving.");
    if (auto* button = dynamic_cast<CUIButton*>(Ctl("TheButton1"))) {
        const auto label = Crc(dropped ? "menu.XBoxLive.DropPlayer.DropButton" :
                                         "menu.XBoxLive.PlayerLeftGame.Continue");
        if (LocationStringExists(label)) SetInt(button, "Text", int(label));
        else button->caption = u"Continue solo";
    }
    if (fsw::cycle::shell) UIMB_Button1Pressed();  // dev cycler: acknowledge (its menu presses may be off)
}

void ExitOnlineMission() { ExitMissionImpl(); }
void LeaveMission(const char* notice) {
    gMenuNotice = Crc(notice);
    ExitMissionImpl();
}

// CMissionScript::LoadNewMission 0x2e51b8, GameState::SetNextLevel
// 0x168918. SetChapterDone 0x165d50 uses a one-based chapter number.
void LoadNextCampaignMission(uint32_t nextLevel) {
    if (fsw::coop::Active() && nextLevel != Crc("none") && ui::OnlineMissionAvailable(nextLevel)) {
        if (fsw::coop::Hosting()) fsw::coop::Redeploy(nextLevel);
        return;
    }
    if (fsw::coop::Cooperative() || fsw::coop::ContinuingSolo()) return ExitMissionImpl();
    auto* settings = CSettings::Get();
    auto* missions = CUIMissionDataManager::Get();
    const auto current = missions->GetMissionIndex(settings->levelCRC);
    if (current >= missions->Count() || gRebootPending) return;
    // CWinBehavior::OnStop (0x2d8f20) sends "none" straight to LoadShellFromGame(1).
    if (nextLevel == Crc("none")) return ExitMissionImpl();
    const auto next = missions->GetMissionIndex(nextLevel);
    if (next >= missions->Count()) return;
    if (!ChapterUnlocked(current)) {
        ExitMissionImpl();
        return;
    }
    auto* profiles = CProfileManager::Get();
    const int index = profiles->GetCurrentProfileIdx();
    if (index >= 0 && index < profiles->GetProfileCount()) {
        if (current < 14) profiles->Profile(index).chaptersDone |= 1u << current;
        SaveProfileWithPrompt(Crc("menu.Shell.Profile.SaveProfile"));
    }
    settings->saveType = 0;
    settings->levelCRC = nextLevel;
    settings->missionIndex1000 = int(next);
    gChapter = next;
    loadCheckpoint = false;
    Reboot(1);
}

void LoadNextTrainingLesson() {
    auto* settings = CSettings::Get();
    if (settings->missionIndex < 4) {
        ++settings->missionIndex;
        ReloadTrainingLesson();
    } else {
        // LessonBase::OnMovieDone 0x1e176f0 and CMissionScript::LoadNewMission 0x2e51b8.
        CProfileManager::Get()->SetTrainingDone(5);
        SaveProfileWithPrompt(0);
        settings->saveType = 0;
        settings->levelCRC = Crc("Chapter1_1");
        settings->missionIndex1000 = 0;
        loadCheckpoint = false;
        Reboot(1);
    }
}

bool RebootPending() { return gRebootPending; }

bool TakeRebootRequest(char* pakPath, size_t n, int* reason) {
    if (!gRebootPending) return false;
    std::snprintf(pakPath, n, "%s", gRebootPath);
    if (reason) *reason = gRebootReason;
    gRebootPending = false;
    return true;
}

void fsw::cycle::Deploy(int lesson, unsigned chapter, bool resume) {
    auto* settings = CSettings::Get();
    settings->soloFlag = !coop::Cooperative();
    settings->saveType = lesson >= 0 ? 3 : 0;
    settings->missionIndex = lesson;
    settings->missionIndex1000 = int(chapter);
    settings->levelCRC = lesson >= 0 ? CSettings::s_TrainingCRC : CUIMissionDataManager::Get()->At(chapter).crc;
    loadCheckpoint = resume;
    reportSlot = -1;
    Reboot(1);
}

void RunShell() {
    ShellHandler::Enter();
    while (ShellHandler::Process()) {
        if (fsw::cycle::shell && !fsw::cycle::shell()) break;
    }
    ShellHandler::Exit();
}
