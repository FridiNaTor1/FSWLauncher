#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

struct InputEventAnalog {
    InputEventAnalog(int, int, unsigned short, InputCapture *);
    InputEventAnalog();
    ~InputEventAnalog() = default;

    int _PhysicalID;
    int _DeviceID;
    unsigned short _AnalogID;
    InputCapture *_pCapture;
};

class HUDRadialMenu {
public:
    enum THUDRadialImage : int {
        HUD_RI_SELECTED, HUD_RI_DISABLED, HUD_RI_DESELECTED, HUD_RI_DEFAULT, HUD_RI_NUM_IMAGES,
    };
    enum Direction : int {
        DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT, DIR_NUM_DIRS, DIR_CENTER = 4, DIR_NUM_DIRS_INCL_CENTER,
    };
    struct DirInfo {
        float _fUpSize;
        ZeroStrT<128> _text;
        bool _bCurrent;
        bool _bEnabled;
        RadialAction *_pActionList;
    };

    HUDRadialMenu(const HUDRadialMenu &) = default;
    HUDRadialMenu();
    ~HUDRadialMenu();
    void Cleanup();
    bool IsValid() const;
    bool Setup();
    void Update(float dt);
    void Render(ZeroCamera *pCam);
    void SetDirText(HUDRadialMenu::Direction eDir, const wchar *pszText);
    void SetDirChoice(HUDRadialMenu::Direction, unsigned int);
    void SetDirActionList(HUDRadialMenu::Direction, RadialAction *);
    void SetDirEnable(HUDRadialMenu::Direction eDir, bool bEnabled);
    void SetDirOpts(HUDRadialMenu::Direction Dir, const wchar *Text, RadialAction *pActionList, bool bEnabled);
    void RequestDefaultDir(HUDRadialMenu::Direction Dir);
    void SetDefaultDir(HUDRadialMenu::Direction);
    void DeselectDir(HUDRadialMenu::Direction eDir);
    void SetEnable(bool bEnabled);
    void SetReEnable(bool);
    bool GetEnable() const;
    void SetVisible(bool bVisible);
    bool GetVisible() const;
    void Reset();
    void SetButtonID(InputMap *pMap, int PhysicalID, int DeviceID);
    void SetButtonMonitor(bool);
    bool GetButtonMonitor();
    bool IsButtonMonitor() const;
    bool IsDirEnabled(HUDRadialMenu::Direction eDir);
    bool SetSelectionMode(int);
    int GetSelectionMode() const;
    void SetPrototype(RadialPrototype *);
    RadialPrototype *GetPrototype();
    void ExecuteRadialActionList(CRC, int, int, int);
    void Enter();
    void Exit();
    void Cancel();
    void Toggle();
    void UserSelectDir(HUDRadialMenu::Direction Dir);
    static void InputDigitalEventCallback(InputEventDigital &Event);
    static void InputAnalogEventCallback(InputEventAnalog &Event);
    static void InputTickCallback(unsigned int dtMS);
    void SetCurrentDir(HUDRadialMenu::Direction eDir);
    void SetDesiredDir(HUDRadialMenu::Direction eDir);
    void RenderPart(ZeroCamera *, int, HUDRadialMenu::THUDRadialImage, const ZeroVector2 &, const ZeroVector2, float);
    void RenderChoice(ZeroCamera *, HUDRadialMenu::Direction, HUDRadialMenu::THUDRadialImage, const ZeroVector2 &,
            const ZeroVector2, float);
    void Clear();
    HUDRadialMenu &operator=(const HUDRadialMenu &) = default;

    HUDStandardIcon _Text[4][4];
    HUDStandardIcon _Images[4][4];
    HUDStandardIcon _CenterImages[4];
    HUDStandardIcon _CenterText;
    HUDRadialMenu::DirInfo _aDirInfo[5];
    InputCapture _InputCapture;
    float _fTimeSinceSelect;
    float _fTimeDisplayed;
    float _TimeSinceEnabled;
    int _SelectionMode;
    int _desiredDirCount;
    HUDRadialMenu::Direction _eDesiredDir;
    HUDRadialMenu::Direction _eCurrentDir;
    HUDRadialMenu::Direction _DefaultDir;
    bool _bEnabled : 1;
    bool _bReEnabled : 1;
    bool _bVisible : 1;
    bool _bStickHasBeenInCenter : 1;
    bool _bStickCenterWait : 1;
    bool _bInitialized : 1;
    bool _bMonitorButton : 1;
    bool _bInputFrameLock : 1;
    bool _bDirChange : 1;
    float _fadeOutAlpha;
    float _fadeOutVel;
    RadialPrototype *_Prototype;
};

extern float RADIAL_FADE_OUT_TIME;
extern local_players::PerPlayer<HUDRadialMenu> g_HUDRadialMenu;

}  // namespace fswth
