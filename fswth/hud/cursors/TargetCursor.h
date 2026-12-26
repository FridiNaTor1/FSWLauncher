#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/CHUDLaserTrail.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/network/CNetCommands.h"

namespace fswth {

enum THUDTargetCursorState : int {
    HUD_TARGET_CURSOR_STATE_INACTIVE, HUD_TARGET_CURSOR_STATE_FREE, HUD_TARGET_CURSOR_STATE_LOCKED,
    HUD_TARGET_CURSOR_STATE_RELEASABLE,
};
enum THUDTargetCursorType : int {
    HUD_TARGET_TEAM_POINT, HUD_TARGET_TEAM_SUPPRESS, HUD_TARGET_TEAM_BOUND, HUD_TARGET_M4_POINT,
    HUD_TARGET_M4_SUPPRESS, HUD_TARGET_SAW_POINT, HUD_TARGET_SAW_SUPPRESS, HUD_TARGET_RIDEALONG, HUD_TARGET_M4203,
    HUD_FACING, HUD_TARGET_CURSOR_COUNT,
};

class CTargetCursor {
public:
    static CTargetCursor &Get();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Submit(ZeroCamera *pCam);
    void SetActiveState(bool bActive);
    void SetState(THUDTargetCursorState);
    THUDTargetCursorState GetState() const;
    void SetTargetCursorType(THUDTargetCursorType);
    THUDTargetCursorType GetTargetCursorType() const;
    void SetTargetCursorAlpha(float);
    void SetPos(const ZeroVector3 &Pos);
    const ZeroVector3 &GetPos() const;
    const ZeroVector3 &GetFront() const;
    void SetAzimuth(const ZeroVector3 &);
    void SetAzimuth(float);
    float GetAzimuth() const;
    void SetInclination(const ZeroVector3 &Dir);
    void SetInclination(float);
    float GetInclination() const;
    void SetZoom(bool bZoom);
    void GetTargetPos(ZeroVector3 &OutPos);
    void GetTargetBoxInfo(CTargetBoxInfo &OutInfo);
    bool IsActive() const;
    float GetConeWidth() const;
    void HandleAxes(float x, float y);
    void HandleMouseAxes(float x, float y, float dt);
    void HandleStickAxes(float x, float y, float dt);
    CTargetCursor(const CTargetCursor &) = default;
    CTargetCursor();
    ~CTargetCursor();
    void UpdateTargetBoxInfo();
    void UpdateMat();
    void SubmitImage(ZeroCamera *);
    void SubmitAllHashmarks(ZeroCamera *);
    void SubmitHashmark(ZeroCamera *, float);
    void DetermineSideOffset();
    void Clear();
    CTargetCursor &operator=(const CTargetCursor &) = default;

    ZeroMatrix _Mat;
    bool _bHACKCameraAzimuthOnly;
    bool _bDebugDisplay;
    THUDTargetCursorType _TargetCursorType;
    bool _bActive;
    THUDTargetCursorState _State;
    float _Alpha;
    float _Azimuth;
    float _Inclination;
    ZeroVector3 _Pos;
    ZeroVector3 _ReferencePos;
    ZeroVector3 _TeamTargetOffset;
    float _TimeError;
    float _SpinAngle;
    bool _bZoom;
    TUISideOffset _SideOffset;
    CTargetBoxInfo _TargetBoxInfo;
    CHUDLaserTrail _LaserTrail;
};

}  // namespace fswth
