#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum InputKeyEventType : int {
    INPUT_KEY_EVENT_DOWN, INPUT_KEY_EVENT_UP,
};

class InputKeyCapture {
public:
    InputKeyCapture(const InputKeyCapture &) = default;
    InputKeyCapture();
    ~InputKeyCapture() = default;
    InputKeyCapture *GetPrev() const;
    InputKeyCapture *GetNext() const;
    void LinkAfter(InputKeyCapture *);
    void LinkBefore(InputKeyCapture *);
    void Unlink();
    bool IsLinked() const;
    bool IsUnlinked() const;
    InputKeyCapture &operator=(const InputKeyCapture &) = default;

    void (*_pKeyEventCallback)(InputKeyEvent &);
    InputKeyCapture *_pPrev;
    InputKeyCapture *_pNext;
};

struct InputKeyEvent {
    InputKeyEventType _Type;
    InputKeyCapture *_pCapture;
    unsigned char _Char;
    unsigned char _RepeatCount;
    unsigned char _VirtualKey;
    bool _bShift : 1;
    bool _bCtrl : 1;
    bool _bAlt : 1;
    bool _bCapsLock : 1;
    bool _bNumLock : 1;
    bool _bScrollLock : 1;
};

class CMenuSystem {
public:
    enum RequestType : int {
        REQUEST_NONE, REQUEST_PAUSE_MENU, REQUEST_REPORTING_MENU, REQUEST_OBJECTIVES_MENU, REQUEST_SCORE_MENU,
        REQUEST_INGAMELOBBY_MENU, REQUEST_HINT_MENU, REQUEST_CONTROLLERLOST_MENU, REQUEST_NETWORKCABLELOST_MENU,
        REQUEST_INGAME_VIDEO_MENU, REQUEST_RADAR_MENU, REQUEST_SPAWN_MENU, REQUEST_SAVING_MENU,
        REQUEST_GAMEFAILEDMSG_MENU, REQUEST_REPLAYQUIT,
    };
    enum CueType : int {
        eNone, eActionCue, eSelectCue, eMovieCue, eSpeechCue, eMusicCue, eEffectsCue, eRejectCue, eCueCount,
    };

    static CMenuSystem &Get();
    static void Init();
    static void Cleanup();
    static void CleanupShell();
    void SetupCaptures();
    void ReleaseCaptures();
    void CleanLastMenu();
    void Update(int dt);
    void Render(ZeroCamera *pCam);
    void RenderSafeArea(ZeroCamera *pCam);
    void LoadMenus(const char *filename);
    void CreateMenus();
    void CreateErrorMenu();
    void ActivateInGameShell(bool bActivate, bool bGrabInput);
    void LaunchMenu(CRC);
    void SetShellActive(bool flag, bool bGrabInput);
    void SetInGame(bool flag);
    void SetInGameShell(bool flag);
    void RequestMenu(CMenuSystem::RequestType);
    void SetWasBkgdActiveBefore(bool flag);
    bool IsShellActive();
    bool IsInGame();
    bool GetInGameShell();
    static bool IsInited();
    bool WasBkgdActiveBefore();
    static bool IsBkgdAnimating();
    CMenuSystem::RequestType GetMenuRequest() const;
    bool HasInput() const;
    void PostProcess();
    bool PlaySound(CMenuSystem::CueType type);
    bool QueryAndClearEvent(CUIInputSystem::TEvents type, CMenuSystem::CueType cuetype);
    bool QueryEvent(CUIInputSystem::TEvents type, bool clearflag, CMenuSystem::CueType cuetype);
    static void InputDigitalEventCallback(InputEventDigital &Event);
    void SetCueOverrideType(CMenuSystem::CueType);
    static void HandleKeyEvent(InputKeyEvent &Event);
    CMenuSystem();
    ~CMenuSystem();
    static void SetupUpdateRegistry();

    InputCapture _InputCapture;
    InputCapture _AttractModeCapture;
    CMenuSystem::RequestType _MenuRequest;
    bool _bShellActive;
    bool _bIsInGame;
    bool _bIsInGameShell;
    bool _bActivateInGameReporting;
    bool _bBkgdWasActiveBefore;
    CRC _cues[8];
    CMenuSystem::CueType _cueOverrideType;
    bool _bMenuValid;
    enetstate _menuState;
    bool _bHasInput;
    std::vector<CUIInputSystem::TEvents> _Early;  // presses on the pause page before it was there
    static InputKeyCapture _InputKeyCapture;
    static local_players::PerShell<CMenuSystem *> _pMenuSystem;
    static bool _bBkgdIsAnimating;
};

extern bool g_bShowSafeAreaOutline;

}  // namespace fswth
