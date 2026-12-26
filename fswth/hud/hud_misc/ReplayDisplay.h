#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

class CReplayDisplay {
public:
    static CReplayDisplay &Get();
    void Setup();
    void Cleanup();
    virtual void Update(float dt);
    virtual void SetActiveState(bool bActive);
    virtual void Submit(ZeroCamera *pCam);
    virtual bool IsActive();
    void SetupInput();
    void SetFreezeCountdown(int);
    static void InputDigitalEventCallback(InputEventDigital &Event);
    static void InputAnalogEventCallback(InputEventAnalog &Event);
    void SetUserQuit(bool);
    bool GetUserQuit();
    bool WantQuitToShell();
    bool WantRestart();
    void ViewNextSoldier();
    void ToggleFullscreen();
    void Pause();
    void Restart();
    void JumpTime_On();
    void JumpTime_Off();
    void Quit(bool flag, bool bUserQuit);
    void OpenRadar();
    void CloseRadar();
    bool IsRadarOpen();
    bool IsReplayPaused();
    void SetReplayPaused(bool);
    bool ReplayPlayPause(bool pause);
    CReplayDisplay();
    ~CReplayDisplay();

    InputCapture _InputCapture;
    int _FreezeCountdown;
    CUIIcon *_pIndicator[6];
    ZeroPoint<float> _startPos;
    ZeroPoint<float> _endPos;
    float _thickNess;
    int _nextJump;
    CCore *_pViewedCore;
    CReplayMenu *_pBackgroundDisplay;
    bool _bXAICamera;
    bool _bActive;
    bool _bWantQuitToShell;
    bool _bWantRestart;
    bool _bRadarOpen;
    bool _bReplayPaused;
    bool _bHideDisplay;
    bool _bUserQuit;
};

}  // namespace fswth
