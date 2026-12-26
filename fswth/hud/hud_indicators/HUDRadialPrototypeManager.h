#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum PrototypeCallbackItemType : int {
    eRadialDirectionSetupCB, eRadialChoiceVisibleCB, eRadialEnterCB, eRadialExitCB, eRadialDefaultCB, eRadialCancelCB,
    eRadialTextCB,
};
enum RadialMode : int {
    RADIAL_MODE_HOLD, RADIAL_MODE_TOGGLE,
};

struct RadialAction {
    CRC _action;
    CRC _param;
};

class PrototypeCallback {
public:
    void (*GetRadialDirectionSetupCB())(RadialPrototype *, HUDRadialMenu::Direction);
    bool (*GetRadialChoiceVisibleCB())(RadialPrototype *);
    bool (*GetRadialEnterCB())(RadialPrototype *);
    void (*GetRadialExitCB())(RadialPrototype *);
    bool (*GetRadialDefaultCB())(RadialPrototype *);
    void (*GetRadialCancelCB())(RadialPrototype *);
    void (*GetRadialTextCB())(RadialPrototype *, HUDRadialMenu::Direction, wchar *);

    CRC _Name;
    void *_pPtr;
    PrototypeCallbackItemType _eType;
};

class RadialPrototype {
public:
    struct RadialDirection {
        RadialAction _ActionList[8];
        char _locStr[64];
        bool (*_pVisibleCB)(RadialPrototype *);
        void (*_pTextCB)(RadialPrototype *, HUDRadialMenu::Direction, wchar *);
        bool (*_pDefaultCB)(RadialPrototype *);
        void (*_pDirectionSetupCB)(RadialPrototype *, HUDRadialMenu::Direction);
    };

    RadialPrototype(const RadialPrototype &) = default;
    RadialPrototype();
    ~RadialPrototype() = default;
    void SetOpenLocked(bool);
    void SetDefaultLocked(bool);
    void SetAltLocked(bool);
    bool GetOpenLocked();
    bool GetDefaultLocked();
    bool GetAltLocked();
    RadialPrototype &operator=(const RadialPrototype &) = default;

    CRC _Name;
    bool (*_pEnterCB)(RadialPrototype *);
    void (*_pExitCB)(RadialPrototype *);
    void (*_pCancelCB)(RadialPrototype *);
    CRC _ToggleRadial;
    RadialMode _Mode;
    RadialAction _SelectActionList[8];
    RadialAction _SelectAlt1ActionList[8];
    RadialAction _SelectAlt2ActionList[8];
    RadialPrototype::RadialDirection _radialDir[5];
    HUDRadialMenu::Direction _defaultDir;
    bool _bButtonMonitor;
    unsigned char _bDefaultLocked : 1;
    unsigned char _bOpenLocked : 1;
    unsigned char _bAltLocked : 1;
    unsigned char _bUnused : 5;
};

class RegisterHUDRadialPrototypeCallback {
public:
    RegisterHUDRadialPrototypeCallback(CRC, void *, PrototypeCallbackItemType);
    RegisterHUDRadialPrototypeCallback();
};

class HUDRadialPrototypeManager {
public:
    typedef ZeroList<RadialPrototype> RadialPrototypeList;
    typedef ZeroList<PrototypeCallback> RadialPrototypeCallbackList;

    HUDRadialPrototypeManager(const HUDRadialPrototypeManager &) = default;
    HUDRadialPrototypeManager();
    ~HUDRadialPrototypeManager();
    static HUDRadialPrototypeManager &Get();
    void Setup();
    void Cleanup();
    RadialPrototype *GetPrototype(CRC);
    PrototypeCallback *GetPrototypeCallback(CRC);
    void AddNewPrototypeCallback(PrototypeCallback &prototypeCallback);
    HUDRadialPrototypeManager &operator=(const HUDRadialPrototypeManager &) = default;

    ZeroList<RadialPrototype> _PrototypeList;
    // For every player's prototypes. The callbacks register while the program starts, on Windows before this one's turn
    inline static constinit ZeroList<PrototypeCallback> _CallbackList;
};

bool DefaultVisibleCallback(RadialPrototype *prototype);
bool HotMoveVisibleCallback(RadialPrototype *prototype);
bool FaceVisibleCallback(RadialPrototype *prototype);
bool ReloadVisibleCallback(RadialPrototype *prototype);
bool CoverVisibleCallback(RadialPrototype *prototype);
bool FallbackVisibleCallback(RadialPrototype *prototype);
bool SetFallbackVisibleCallback(RadialPrototype *prototype);
bool PickBuddyTeamA1VisibleCallback(RadialPrototype *prototype);
bool PickBuddyTeamA2VisibleCallback(RadialPrototype *prototype);
bool PickBuddyTeamB1VisibleCallback(RadialPrototype *prototype);
bool PickBuddyTeamB2VisibleCallback(RadialPrototype *prototype);
bool PickMoveFireTeamAlphaVisibleCallback(RadialPrototype *prototype);
bool PickMoveFireTeamBravoVisibleCallback(RadialPrototype *prototype);
bool PickMoveFireTeamCharlieVisibleCallback(RadialPrototype *prototype);
bool PickMoveFireTeamDeltaVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamAlphaVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamBravoVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamCharlieVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamDeltaVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamOpForAVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamOpForBVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamOpForCVisibleCallback(RadialPrototype *prototype);
bool PickFireTeamOpForDVisibleCallback(RadialPrototype *prototype);
bool FireSectorSuppressionVisibleCallback(RadialPrototype *prototype);
bool FireSectorBuddyTeam1VisibleCallback(RadialPrototype *prototype);
bool FireSectorBuddyTeam2VisibleCallback(RadialPrototype *prototype);
bool PickFireOrderVisibleCallback(RadialPrototype *prototype);
bool FragVisibleCallback(RadialPrototype *prototype);
bool SmokeVisibleCallback(RadialPrototype *prototype);
bool DefaultEnterCallback(RadialPrototype *prototype);
bool FireSectorEnterCallback(RadialPrototype *prototype);
bool NoMoveEnterCallback(RadialPrototype *prototype);
void DefaultExitCallback(RadialPrototype *prototype);
void KeepStateExitCallback(RadialPrototype *prototype);
void PickMoveExitCallback(RadialPrototype *prototype);
void PickMoveFireTeamExitCallback(RadialPrototype *prototype);
bool EnabledDefaultCallback(RadialPrototype *prototype);
bool DisabledDefaultCallback(RadialPrototype *prototype);
bool NoMoveDefaultCallback(RadialPrototype *prototype);
bool MoveHotDefaultCallback(RadialPrototype *prototype);
bool MoveTightDefaultCallback(RadialPrototype *prototype);
bool PickFragDefaultCallback(RadialPrototype *prototype);
bool PickSmokeDefaultCallback(RadialPrototype *prototype);
bool PickTeamDefault(CRC);
bool PickFireTeamAlphaDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamBravoDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamCharlieDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamDeltaDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveAlphaDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveBravoDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveCharlieDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveDeltaDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveOpForADefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveOpForBDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveOpForCDefaultCallback(RadialPrototype *prototype);
bool PickFireTeamMoveOpForDDefaultCallback(RadialPrototype *prototype);
bool CancelDefaultCallback(RadialPrototype *prototype);
bool TakeCoverDefaultCallback(RadialPrototype *prototype);
void DefaultCancelCallback(RadialPrototype *prototype);
void PickMoveCancelCallback(RadialPrototype *prototype);
void DefaultDirectionSetupCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir);
void PickMoveTightCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir);
void PickMoveHotCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir);
void PickMoveDragScoutCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir);
void PickMoveSpecialActionCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir);
void NoMoveSpecialActionCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir);
void DefaultTextCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);
void FragTextCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);
void SmokeTextCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);
void OpforTextACallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);
void OpforTextBCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);
void OpforTextCCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);
void OpforTextDCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut);

extern const int32_t nSizesLSPInterpolation;

}  // namespace fswth
