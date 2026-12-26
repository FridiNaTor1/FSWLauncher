#pragma once
// The front end's menu system (C:/FSW/FSW/UI, SLES_531.14):
//   CUIControl (UIControl.cpp 0x1b2000..: properties, navigation GetNextControl 0x1b2b20, PadText, positional
//     animation, blink), CUIButton (UIButton.cpp), CUIStaticControl (UIStaticControl.cpp 0x1bb620..),
//     CUIImageControl (0x1b4ce0..), CUIFunctionalButton (UIFunctionalButton.cpp: the Function switch),
//     CUILaunchMenuButton (0x1b5078..), CUISelectorControl (0x1b89a0..), CUIListBoxControl (0x1b5548..),
//     CUITextEditControl (0x1bbff8.., CTextEditGrid 0x1d4670..), CUIVideoControl (0x1be270..),
//     CUITimedVideoControl (0x1bd278..)
//   CUIMenu (UIMenu.cpp: ReadCSVFile with ControlTemplate.csv's prototypes, SetPropertyFromCSVString, ProcessMessage,
//     Update, Render 0x1e25c0 with the button legends and the focus blink, CallHelperFunction 0x1e19d0)
//   CUIMenuManagerImplement (UIMenuManager.cpp: the menu stack, LaunchMenu, GoBackAMenu, RefreshCurrMenu, Submit)
//   CUIInputManagerImp (UIInputManager.cpp: the pad -> menu message table 0x4fe340)
//   CUIDataRegister (the "DataRef" column: named ints / strings of the game the controls read and write)
// The helpers the CSVs name (Function / UpdateFunction / ... CRCs) live in ui/shell.cpp.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <array>

#include "ui/ui_core.h"

class CUIMenu;
class CVideoPlayer;

struct CUIMessage {
    int cls = 1;          // 1: input / menu, 2: control notification, 8: broadcast
    int msg = 0;          // +0x10
    uint32_t param = 0;
};

// Message numbers (CUIInputManagerImp's table and the menu code)
enum : int {
    kMsgUp = 1, kMsgDown = 2, kMsgLeft = 3, kMsgRight = 4, kMsgA = 5, kMsgAUp = 6, kMsgBack = 7, kMsgBackUp = 8,
    kMsgX = 9, kMsgXUp = 10, kMsgY = 11, kMsgYUp = 12, kMsgL2 = 13, kMsgL2Up = 14, kMsgStart = 15, kMsgStartUp = 16,
    kMsgBack2 = 0x11, kMsgL1 = 0x17, kMsgR1 = 0x19,
    kMsgInit = 0x1b, kMsgFocus = 0x1c, kMsgUnfocus = 0x1d, kMsgSetFocus = 0x1f, kMsgRefresh = 0x33, kMsgReset = 0x34,
};

// CUIDataRegister: DataRef names -> the game's variables.
class CUIDataRegister {
public:
    void UIRegisterInt(const char* name, int* value);
    void UIRegisterString(const char* name, char* value);
    int* GetInt(uint32_t crc) const;
    const char* GetString(uint32_t crc) const;
    void UIRegisterDefault(uint32_t crc, int v) { m_default[crc] = v; }
    int GetDefault(uint32_t crc) const;

private:
    std::map<uint32_t, int*> m_ints;
    std::map<uint32_t, char*> m_strings;
    std::map<uint32_t, int> m_default;
};
CUIDataRegister* DataRegistry();
// The UI's WriteFlag (set when a selector writes a data register: the options changed)
extern int WriteFlag;

class CUIControl {
public:
    explicit CUIControl(uint32_t classCRC);
    CUIControl(const CUIControl& other);
    CUIControl& operator=(const CUIControl&) = default;
    virtual ~CUIControl() = default;
    virtual std::unique_ptr<CUIControl> Clone() const = 0;

    // SetProperty(const char*): "Name,type,value" (leading commas skipped)
    int SetPropertyCSV(const char* line);
    virtual int SetProperty(uint32_t name, int value);
    virtual int SetProperty(uint32_t name, float value);
    virtual int SetProperty(uint32_t name, const char* value) { (void)name, (void)value; return 2; }
    virtual int SetPropertyW(uint32_t name, const char16_t* value) { (void)name, (void)value; return 2; }
    virtual bool GetPropertyInt(uint32_t name, uint32_t* out) const;

    virtual bool ProcessMessage(const CUIMessage& m);
    virtual void Render() {}
    virtual void Update(uint32_t ms);
    virtual bool ShouldBlink() const { return focused; }
    virtual void CancelSelection() {}
    virtual void Resume() { animRunning = true; }
    virtual void ResetPositionalAnimation() { animTime = 0; }
    virtual void FreeControl() {}
    // the value interface (vtable +0x138.. / +0x160..: GetValueInt / Float / Bool, SetValueInt / Float / Bool,
    // GetMin / MaxValueFloat); the base does nothing
    virtual int GetValueInt() const { return 0; }
    virtual float GetValueFloat() const { return 0; }
    virtual float GetMinValueFloat() const { return 0; }
    virtual float GetMaxValueFloat() const { return 0; }
    virtual void SetValueInt(int) {}
    virtual void SetValueFloat(float) {}
    virtual void SetValueBool(bool) {}
    // QoL (ui_kbm.h): a control with places of its own under the mouse / finger answers these itself: the pointer over
    // it, its press (a tap: the release), a drag since `from`, the wheel's notches (up > 0). False: the usual way.
    virtual bool PointerOver(ui::Vec2) { return false; }
    virtual bool PointerDown(ui::Vec2) { return false; }
    virtual bool PointerDrag(ui::Vec2 from, ui::Vec2 to) { (void)from, (void)to; return false; }
    virtual bool PointerScroll(int) { return false; }

    bool HiddenOrBlinkOff() const;  // the test every Render starts with
    ui::Vec2 GetPos() const { return pos; }
    void SetPos(float x, float y);
    void CallHelperFunction(uint32_t crc);
    uint32_t ButtonLegendBits() const { return legendBits; }

    uint32_t crc = 0;           // +4 the control's name
    uint32_t classCRC = 0;
    bool focused = false;       // +0x14
    float alpha = 1.0f;         // +0x118
    // callbacks (Set?CallBack) and their enables (?Active): A +0xd0, X +0xd8, Y +0xe0, Left +0xe8, Right +0xf0,
    // Up +0xf8, Down +0x100
    struct Callback { bool active = false; std::function<void()> fn; };
    Callback cbA, cbX, cbY, cbLeft, cbRight, cbUp, cbDown;
    Callback cbL1, cbR1;  // the port's own (list boxes: the profile menu's WarriorSpy cross-save)
    uint32_t upControl = 0, downControl = 0, leftControl = 0, rightControl = 0;  // +0x108..+0x114
    uint32_t activatedFunction = 0;  // +0x11c
    uint32_t updateFunction = 0;     // +0x120
    float xPos = 0, yPos = 0;   // +0x124 / +0x128 (fractions)
    float width = 0, height = 0;  // +0x12c / +0x130 (UI units)
    ui::Vec2 pos;               // +0x134 Convert(xPos, yPos)
    uint32_t font = 0;          // +0x140 (CRC of the font's name)
    uint32_t justify = ui::kJustifyLeft;  // +0x144
    uint32_t dataRef = 0;       // +0x148
    bool enabled = true;        // +0x14c
    bool hidden = false;        // +0x14d
    uint32_t legendBits = 0;    // +0x154 LegendButtons
    float fontScaleX = 1, fontScaleY = 1;  // +0x158 / +0x15c
    // PosAnimation: from Start to Dest (fractions) over PositionalAnimationTime ms
    float startX = 0, startY = 0, destX = 0, destY = 0;  // +0x160..+0x16c
    float animTime = 0, animLength = 0;  // +0x170 / +0x174
    bool posAnimation = false, animRunning = false;  // +0x178 / +0x179
    float blinkTime = 0, blinkInterval = 0;  // +0x17c / +0x180
    CUIMenu* menu = nullptr;
};

class CUIStaticControl : public CUIControl {
public:
    explicit CUIStaticControl(uint32_t c);
    std::unique_ptr<CUIControl> Clone() const override;
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIControl::SetProperty(name, value); }
    int SetProperty(uint32_t name, const char* value) override;
    int SetPropertyW(uint32_t name, const char16_t* value) override;
    void Render() override;
    uint32_t textCRC = 0;       // +0x290
    std::string text;           // +0x294
    std::u16string wtext;       // +0x426
    uint32_t textColor = 0xff3c4d1fu;  // +0x748
    uint32_t bitmap = 0;        // +0x74c
    int outline = 1;            // +0x75c
    bool wordWrap = true;       // +0x760
    CUIIcon3D icon;             // +0x1a0
};

class CUIImageControl : public CUIControl {
public:
    explicit CUIImageControl(uint32_t c) : CUIControl(c) {}
    // 0x1b4d38 constructs a fresh icon and clears the HDTV override.
    CUIImageControl(const CUIImageControl& o) : CUIControl(o) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUIImageControl>(*this); }
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIControl::SetProperty(name, value); }
    void Render() override;
    bool ShouldBlink() const override { return false; }
    CUIIcon3D icon;             // +0x190
    bool overrideHDTV = false;  // +0x280
};

// CUITimedImageControl 0x1bcf90/0x1bcff0. Clones restart the timer
// and take the transition properties from the new control's CSV.
class CUITimedImageControl : public CUIImageControl {
public:
    explicit CUITimedImageControl(uint32_t c) : CUIImageControl(c) {}
    CUITimedImageControl(const CUITimedImageControl& o) : CUIImageControl(o) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUITimedImageControl>(*this); }
    using CUIImageControl::SetProperty;
    int SetProperty(uint32_t name, int value) override;
    bool ProcessMessage(const CUIMessage& m) override;
    void Update(uint32_t ms) override;

private:
    void LoadMenu();
    uint32_t elapsed = 0, nextMenu = 0;
    int timer = 0;
    bool interrupt = true;
};

class CUIButton : public CUIControl {
public:
    explicit CUIButton(uint32_t c);
    CUIButton(const CUIButton& other);
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIControl::SetProperty(name, value); }
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    void RenderLabel(const char16_t* label);
    static void PlaySound(uint32_t cue);
    uint32_t focusSound, activatedSound;  // +0x190 / +0x194
    std::u16string caption;  // native additions without a language-table entry
    uint32_t textCRC = 0;                // +0x198
    uint32_t textColor = 0xff3c4d1fu;    // +0x19c
    uint32_t textHighlightColor = 0xfff0f0a0u;  // +0x1a0
    uint32_t disabledColor = 0xff7d7d7du;  // +0x1a4
    int textVertOffset = 0;              // +0x1a8
    int centerVert = 0;                  // +0x1ac
    CUIIcon3D image, highlightImage;     // +0x1b0 / +0x2a0
    bool pressed = false;                // +0x390
};

class CUIFunctionalButton : public CUIButton {
public:
    explicit CUIFunctionalButton(uint32_t c) : CUIButton(c) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUIFunctionalButton>(*this); }
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIButton::SetProperty(name, value); }
    bool ProcessMessage(const CUIMessage& m) override;
    uint32_t function = 0;  // +0x3a0
};

// Chapter selectors in DeployMenu and RedeployMenu have a wide label from
// CUIMissionDataManager, independent of the text CRC supplied by the CSV.
class CUIMultipleFunctionalButton : public CUIFunctionalButton {
public:
    using CUIFunctionalButton::CUIFunctionalButton;
    std::unique_ptr<CUIControl> Clone() const override;
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    std::u16string label;
    std::function<void()> refresh;
};

class CUILaunchMenuButton : public CUIButton {
public:
    explicit CUILaunchMenuButton(uint32_t c) : CUIButton(c) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUILaunchMenuButton>(*this); }
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIButton::SetProperty(name, value); }
    bool ProcessMessage(const CUIMessage& m) override;
    uint32_t menuCRC = 0;  // +0x3a0
};

class CUISelectorControl : public CUIFunctionalButton {
public:
    explicit CUISelectorControl(uint32_t c);
    std::unique_ptr<CUIControl> Clone() const override;
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override;
    int SetPropertyW(uint32_t name, const char16_t* value) override;
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    void CancelSelection() override { selected = committed; }
    int GetValueInt() const override { return selected; }
    void SetValueInt(int v) override { selected = v, current = items[std::clamp(v, 0, kMax - 1)]; }
    void Initialise();
    void Step(int dir);
    static constexpr int kMax = 32;
    uint32_t menus[kMax] = {};     // +0x3b8 AddMenu
    int menuCount = 0;             // +0x438
    uint32_t stringRef = 0;        // +0x43c (a data register written with the item's string)
    uint32_t strings[kMax] = {};   // +0x440 AddString
    int stringCount = 0;           // +0x4c0
    uint32_t text = 0;             // +0x4c4 (shown above the data: the item's string)
    uint32_t selTextColor = 0xff3c4d1fu, selTextHighlight = 0xffc8c878u;  // +0x4c8 / +0x4cc
    float imageX = 0, imageY = 0;  // +0x4d0 / +0x4d4
    ui::Vec2 imagePos;             // +0x4d8
    float imageW = 0, imageH = 0;  // +0x4e4 / +0x4e8
    bool hasImage = false;         // +0x4ec
    CUIIcon3D selImage, selHighlight;  // +0x4f0 / +0x5e0
    float dataX = 0, dataY = 0;    // +0x6d0 / +0x6d4
    ui::Vec2 dataPos;              // +0x6d8
    float dataW = 0, dataH = 0;    // +0x6e4 / +0x6e8
    uint32_t dataJustify = ui::kJustifyLeft;  // +0x6ec
    uint32_t items[kMax] = {};     // +0x6f0 AppendItem (string keys)
    std::u16string witems[kMax];   // +0x770 AppendItem (wide text)
    int selected = 0, committed = 0;  // +0x7f0 / +0x7f4
    int itemCount = 0;             // +0x7f8
    bool hasDefault = false, initialised = false;  // +0x7fc / +0x7fd
    uint32_t current = 0x5dea1bfdu;  // +0x800 the shown item's key
    int imageIndex = 0;            // +0x804
    CUIIcon3D images[kMax];        // +0x810 AddImage
    int imageCount = 0;            // +0x2610
    bool imageActive = false, menuActive = false;  // +0x2614 / +0x2615
};

class CUISliderControl : public CUIControl {
public:
    explicit CUISliderControl(uint32_t c);
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUISliderControl>(*this); }
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override;
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    float GetValueFloat() const override { return float(interval) / float(intervals) * (maxValue - minValue) + minValue; }
    void SetValueFloat(float v) override { interval = int((v + 0.05f - minValue) / (maxValue - minValue) * float(intervals)); }
    float GetMinValueFloat() const override { return minValue; }
    float GetMaxValueFloat() const override { return maxValue; }
    int GetValueInt() const override { return interval; }
    void SetValueInt(int v) override { interval = v; }
    void WriteData(int value);
    uint32_t focusSound, activatedSound;   // +0x190 / +0x194
    uint32_t textColor = 0xff3c4d1fu, textHighlight = 0xffc8c878u;  // +0x198 / +0x19c
    float minValue = 0, maxValue = 10;     // +0x1a0 / +0x1a4
    int intervals = 10, maxInterval = 10;  // +0x1a8 / +0x1ac
    int interval = 0, defaultInterval = 0; // +0x1b0 / +0x1b4
    uint32_t function = 0;                 // +0x1b8
    CUIIcon3D image, highlightImage, cursor, cursorHighlight;  // +0x1c0 / +0x2b0 / +0x3a0 / +0x490
};

class CUIListBoxControl : public CUIControl {
public:
    explicit CUIListBoxControl(uint32_t c);
    std::unique_ptr<CUIControl> Clone() const override;
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIControl::SetProperty(name, value); }
    int SetProperty(uint32_t name, const char* value) override;
    bool GetPropertyInt(uint32_t name, uint32_t* out) const override;
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    static uint32_t ArrowTint(uint32_t tint, uint32_t ms);
    // Render's row layout: the row height, the rows shown, the margin above the first
    void RowLayout(const Font& f, float* rowH, int* rows, float* margin) const;
    int ItemAt(float y) const;  // the item drawn at UI y, -1 for none (the mouse, ui_kbm.h)
    uint32_t focusSound, activatedSound;  // +0x190 / +0x194
    uint32_t menuCRC = 0;                 // +0x19c
    uint32_t textColor = 0xffffffffu, textHighlight = 0xff000000u;  // +0x1a0 / +0x1a4
    int count = 0, selected = 0, first = 0;  // +0x1a8 / +0x1ac / +0x1b0
    CUIIcon3D highlight, cursor, highlightCursor, upArrow, downArrow;  // +0x1c0 / +0x2b0 / +0x3a0 / +0x490 / +0x580
    std::vector<std::string> items;  // +0x678 per 0x18-byte item
    struct Match {
        std::u16string chapter, connection;  // the word itself, with its mark (network/way.h); +0x680 was its text key
        uint32_t color;                      // +0x684
        bool privateRoom, headset;
    };
    CUIIcon3D headsetIcon, lockIcon, voiceOffIcon;
    std::array<CUIIcon3D, 5> friendIcons;  // the icon table's 2..6 (friends list rows)
    std::vector<Match> matches;  // empty for ordinary lists
    std::vector<std::array<int, 2>> icons;  // SetIcon / SetIcon2 per item
};

class CUITextEditControl : public CUIControl {
public:
    explicit CUITextEditControl(uint32_t c);
    std::unique_ptr<CUIControl> Clone() const override;
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override;
    int SetProperty(uint32_t name, const char* value) override;
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    void ProcessAButtonMsg();
    // the grid cell (c, r): its point (the cursor is drawn a quarter cell up / left of it) and the cell size
    ui::Vec2 CellPoint(int c, int r, float* cellW, float* cellH) const;
    void Clear();
    void Accept();
    void Capitalize();  // QoL: `capitals` applied to the buffer
    int col, row;              // +0x190 / +0x194
    char* text = nullptr;      // +0x198 (the caller's buffer, MAX_TEXT_SIZE)
    int capacity = 0;  // including terminator, zero uses the profile editor default
    bool masked = false;
    // QoL: a masked field shown in clear while set (the password editors' "Show password", the legend's Y: cbY
    // toggles it); hidden again whenever an editor opens
    bool reveal = false;
    // QoL: the room editors keep the buffer in capitals whatever writes it (the grid types only capitals, like the
    // original's StdGrid; a system keyboard, IME or paste must not add lower case). Shown and accepted in capitals.
    bool capitals = false;
    // QoL: account names and passwords have small letters too. The key after OK ("abc" / "ABC"), L1 or Caps Lock
    // changes the grid's letters, Shift does while it is held. The grid opens with capitals, as in the original.
    bool caseKey = false;
    bool small = false, shift = false;
    bool Small() const { return caseKey && small != shift; }
    void ToggleCase();
    void HoldShift(bool held) { shift = held; }
    // QoL: a keyboard types what the grid has, its letters as capitals without the case key. `anyText`: every
    // printable ASCII character but `refused` (profile and replay names, as the Vita's system keyboard).
    bool anyText = false;
    std::string_view refused;
    void Type(char32_t c);     // a character or Backspace: written, and its key in the grid lit
    // QoL: the page's title in its empty text line while a screen keyboard hides the page above it (ui_kbm.h SetScreenKeyboard)
    void RenderPrompt(const FontRef& f, ui::Vec2 at) const;
    static constexpr char kCaseKey = 1;
    char KeyAt(int c, int r) const;  // the character the cell types now (kCaseKey: the case key), 0 = no key
    bool edited = false;       // +0x19c
    uint32_t activatedSound, focusSound;  // +0x1a0 / +0x1a4
    uint32_t textColor = 0, textHighlight = 0;  // +0x1a8 / +0x1ac
    float boxX = 0, boxY = 0, textHeight = 0, textWidth = 0;  // +0x1b0..+0x1bc
    CUIIcon3D selectedImage;   // +0x1c0
};
// CTextEditGrid (StdGrid "A..Z0..9!,\xbd", 6 wide, the last row 3 short)
namespace CTextEditGrid {
bool IsValidPos(int x, int y);
char GetChar(int x, int y);
}
extern int MAX_TEXT_SIZE;
extern bool gbHidePassword;

class CUIVideoControl : public CUIControl {
public:
    explicit CUIVideoControl(uint32_t c);
    ~CUIVideoControl() override;
    CUIVideoControl(const CUIVideoControl& o);
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUIVideoControl>(*this); }
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIControl::SetProperty(name, value); }
    bool ProcessMessage(const CUIMessage& m) override;
    void Render() override;
    void Update(uint32_t ms) override;
    bool ShouldBlink() const override { return false; }
    void FreeControl() override;
    void Load(uint32_t video);
    uint32_t video = 0;        // +0x190
    bool stopAtEnd = false;    // +0x2a0
    bool ended = false;        // +0x2a1
    std::unique_ptr<CVideoPlayer> player;  // CVideoObject +0x1a0
};

class CUITimedVideoControl : public CUIVideoControl {
public:
    explicit CUITimedVideoControl(uint32_t c) : CUIVideoControl(c) {}
    CUITimedVideoControl(const CUITimedVideoControl& o) : CUIVideoControl(o) {}  // 0x1bd2d8
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUITimedVideoControl>(*this); }
    int SetProperty(uint32_t name, int value) override;
    int SetProperty(uint32_t name, float value) override { return CUIControl::SetProperty(name, value); }
    bool ProcessMessage(const CUIMessage& m) override;
    void Update(uint32_t ms) override;
    void LoadMenu();
    int elapsed = 0, timer = 0;  // +0x2b0 / +0x2b4
    uint32_t nextMenu = 0;       // +0x2b8
    bool interrupt = false;      // +0x2bc
};

class CUIMenu {
public:
    explicit CUIMenu(uint32_t crc);
    bool ReadCSVFile(const char* name);
    int SetProperty(uint32_t name, const CVariant& v);
    int SetPropertyFromCSVString(const char* line);  // CPropertiesInterface::SetPropertyFromCSVString
    bool ProcessMessage(const CUIMessage& m);
    void Update(uint32_t ms);
    void Render();
    void SetFocusControl(CUIControl* c);
    CUIControl* FindControl(uint32_t crc) const;  // GetControl
    CUIControl* Focus() const { return m_focus; }
    void CallHelperFunction(uint32_t crc);
    void FreeAllVideoControls();
    uint32_t Crc() const { return m_crc; }
    bool IsBlocking() const;
    bool ShowsBack() const;
    bool HitBack(ui::Vec2 point) const;
    // QoL (touch, ui_kbm.h): the legend entry drawn at a point: 0..3 the A / B / X / Y legends, 4 / 5 the port's L1 / R1
    // ones, -1 none
    bool LegendShown(int i) const;
    int LegendAt(ui::Vec2 point) const;
    // the rectangle (UI units) of legend entry i (0..5 as LegendAt) as drawn: the glyph and its text, or on touch and
    // with the keyboard / mouse the button (RenderButtonLegend, ui::kbm::ButtonLegend); false when the entry is not shown
    bool LegendRect(int i, float* x, float* y, float* w, float* h) const;
    uint32_t LegendLabel(int i) const;  // its text id
    void RenderButtonLegend();
    // QoL (touch, mouse): the legend's Select button on a text entry page that is not a CUITextEditControl (the
    // WarriorSpy chat's key page): finishes the entry (its OK) instead of pressing the focused key again
    std::function<void()> touchAccept;
    // QoL: that page's keyboard typing (ui_kbm.h): a character, Backspace ('\b') or 0 (clear)
    std::function<void(char32_t)> typeKey;
    uint32_t typeLine = 0;  // the control that shows what was typed on it
    void AddQuitButton();
    void ApplyShellLayout();

    std::vector<std::pair<uint32_t, std::unique_ptr<CUIControl>>> controls;  // +0x14 (name, control), count +0x114
    uint32_t backMenu = 0, defaultControl = 0;  // +0x120 / +0x124
    uint32_t backFunction = 0, startFunction = 0, updateFunction = 0;  // +0x128 / +0x12c / +0x130
    uint32_t renderFunction = 0, timeOutFunction = 0;  // +0x134 / +0x138
    float timeOutTime = 0, timeOutTimer = 0;  // +0x13c / +0x140
    struct Legend { float x, y; };
    // +0x144.. A, B, X, Y, L (D-pad left), R (D-pad right)
    Legend legend[6] = {{0.28f, 0.83f}, {0.61f, 0.83f}, {0.28f, 0.78f}, {0.61f, 0.78f}, {0.63f, 0.8f}, {0.63f, 0.8f}};
    uint32_t legendText[6] = {};  // +0x174..
    CUIIcon3D legendIcon[6];      // +0x190.. (0xf0 apart)
    uint8_t legendOn = 0, legendOff = 0;  // +0x730 GlobalButtonLegend / +0x731 GlobalButtonLegendOff
    // The port's own L1 / R1 legend (the profile menu's WarriorSpy cross-save): text ids, 0 hides; drawn one row
    // above X / Y in their columns
    uint32_t shoulderText[2] = {};
    CUIIcon3D bitmap;            // +0x740
    float bitmapLeft = 0, bitmapTop = 0, bitmapW = 1, bitmapH = 1;  // +0x8f0..+0x8fc
    float alpha = 1.0f;          // +0x900
    int blockingType = 1;        // +0x904 BackBufferState
    bool hidden = false;         // +0x909

private:
    uint32_t m_crc;
    CUIControl* m_focus = nullptr;  // +0x830
};

// Port: the message boxes' darkening overlay, SHELL_popup_bg over the whole 4:3 frame (drawn across a wide output)
bool IsPopupOverlayImage(const CUIImageControl& image);
// Port: a picture over the whole frame that has a wide one (ui/our_art.h WidePicture): the deploy menus' map.
bool IsWideBackdrop(const CUIImageControl& image);

class CUIMenuManager {
public:
    void ShellInit(bool inShell);  // in ui/shell.cpp
    bool IsBlocking() const { return m_flags & 1; }  // 0x4904a8
    // +4: set by SetupPauseMenu; MissionHandler::Process then runs ProcessGame once more (the frame under the menu)
    bool processGameOnce = false;
    // FreeLevel reloads the ELF's data and zeroes .bss / .sbss (redo_ctors): the next level's Get makes a new manager
    void ResetForLevel();
    CUIMenu* LaunchMenu(uint32_t crc, int p2 = 0, int p3 = 0, int p4 = 1, std::shared_ptr<CUIMenu> native = {});
    void GoBackAMenu(bool zoom);
    void RefreshCurrMenu();
    void ClearMenuStack();
    CUIMenu* GetCurrMenu() const { return m_current; }
    uint32_t GetCurrentMenuCRC() const { return m_index >= 0 ? m_stack[m_index] : 0; }
    int GetMenuCount() const { return m_count; }
    CUIControl* FindControl(uint32_t crc) const;
    void SetFocus(uint32_t controlCrc);
    void SetEnable(uint32_t controlCrc, bool on);
    void ShellUpdate(uint32_t ms);
    void ShellProcess();
    bool ProcessMessage(const CUIMessage& m);
    void SetFlags(uint32_t f) { m_flags |= f; }
    void ClearFlags(uint32_t f) { m_flags &= ~f; }
    uint32_t Flags() const { return m_flags; }
    void RestoreDefaults();
    void GoBackToOneOf(uint32_t a, uint32_t b, uint32_t c, uint32_t d);
    bool IsActive() const { return m_current != nullptr; }
    bool IsMenuOnStack(uint32_t crc) const;
    void Submit();  // Render: the active menus bottom-up
    // Port: whether a shown menu has the message boxes' darkening overlay (SHELL_popup_bg over the whole frame)
    bool PopupOverlayShown() const;
    bool WideBackdropShown() const;  // the wide picture covers the sides: no side bars
    void Hide(uint32_t controlCrc, bool on);

private:
    CUIMenu* CreateMenu(uint32_t crc);
    void Release(int i);  // frees m_menus[i]
    static constexpr int kStack = 16;
    CUIMenu* m_current = nullptr;                // +0xc
    uint32_t m_flags = 0;                        // +0x10
    uint32_t m_stack[kStack] = {};               // +0x20
    std::shared_ptr<CUIMenu> m_menus[kStack];    // +0x60 (the original's reference counts)
    std::shared_ptr<CUIMenu> m_currentRef;
    bool m_active[kStack + 1] = {};              // +0xa0
    int m_count = 0, m_index = -1;               // +0xb0 / +0xb4
    bool m_savedInputEnable = true;              // +0x1c
    std::vector<std::shared_ptr<CUIMenu>> m_dead;  // menus released while their code still runs (freed per frame)
    int m_nestedFrames = 0;
public:
    void CollectGarbage() { m_dead.clear(); }
    // Frames run from inside menu code (MMI_ProcessMenu / ProcessMenuAndWait: a control's or a box's callback that
    // waits, e.g. ReadProfileInfo's "Loading" boxes): the code that started them is still on the stack, so the menus
    // released meanwhile stay until a frame that is not nested (ShellProcess).
    class NestedFrames {
    public:
        NestedFrames();
        ~NestedFrames();
        NestedFrames(const NestedFrames&) = delete;
        NestedFrames& operator=(const NestedFrames&) = delete;
    };
};
CUIMenuManager* MenuManager();

// CUIInputManagerImp: the pads -> menu messages, once per frame.
class CUIInputManager {
public:
    void Update(float dt, bool mapZoomActive = false);
    void FocusChange();
    bool Held(int msg) const;  // whether the direction that sent kMsgUp .. kMsgRight is still held
    bool enabled = true;

private:
    void UpdateAnalog();
    void UpdateDigital(bool mapZoomActive);
    void SendMessage(int msg, bool mapZoomActive = false);
    uint8_t m_state[16] = {};
    bool m_focusChange = false;  // +0x11
    int m_stickY = 0, m_stickX = 0;  // gp-0x7400 / -0x73fc
    int m_l1 = 0, m_r1 = 0;          // gp-0x73f8 / -0x73f4
};
CUIInputManager* UIInputManager();
// FreeLevel's data reload for the UI singletons and flags (a new CUIMenuManagerImplement / CUIInputManagerImp,
// g_IsInGame and g_PauseBackground back to 0)
void ResetUIForLevel();

// g_IsInGame 0x70dee4: set by the mission loop (FUN_0016ccd0) before MissionHandler::Process runs, cleared by RunLevel;
// CUIInputManagerImp::SendMessage opens the pause menu on Start only while it is set.
extern int g_IsInGame;
// g_PauseBackground 0x70e45c: MissionHandler::Render sets it at the end of a frame with a menu up (or MenuManager +4)
// and takes XBVideo's snapshot of that frame; from then on CUIMenu::Render draws the snapshot darkened (0x5f / 0x80)
// in place of its CUIIcon3D backdrop. ExitPauseMenu and Main's level start clear it (PCSX2: 0 -> 1 on Start, 0 again
// after Triangle closes the pause menu).
extern int g_PauseBackground;
// The in-game pause menu (ui/shell.cpp, CUIFunctionHelper): SetupPauseMenu 0x1c9740, ExitPauseMenu 0x1cb148,
// IsInPauseMenu 0x1c9668
void SetupPauseMenu(bool launch);
void ExitPauseMenu();
bool IsInPauseMenu();

// The prototypes ControlTemplate.csv fills (CUIControlManager::ObtainPrototype); null for an unknown class.
CUIControl* ObtainPrototype(uint32_t classCRC);
void ResetPrototypes();

// HUDWordWrap 0x1fd118 (the static controls' word wrap)
std::vector<std::u16string> HUDWordWrap(const Font& font, const std::u16string& text, int width);

// Hooks into the shell helpers (ui/shell.cpp): the CSV function names.
bool CallMenuHelper(uint32_t crc);       // CUIMenu::CallHelperFunction's switch
bool CallControlHelper(uint32_t crc, CUIControl* c);  // CUIControl::CallHelperFunction's switch
bool CallFunctionalButton(uint32_t crc, CUIFunctionalButton* b);  // CUIFunctionalButton's Function switch
namespace ui { const char16_t* ShellString(uint32_t key); }
