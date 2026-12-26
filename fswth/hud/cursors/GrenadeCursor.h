#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum THUDGrenadeCursorState : int {
    HUD_GRENADE_CURSOR_STATE_INACTIVE, HUD_GRENADE_CURSOR_STATE_FREE, HUD_GRENADE_CURSOR_STATE_LOCKED,
    HUD_GRENADE_CURSOR_STATE_RELEASABLE,
};

class CGrenadeCursor {
public:
    static CGrenadeCursor &Get();
    void Cleanup();
    void Update(float dt);
    void UpdateArc();
    void SetActiveState(bool bActive, CAISoldier *pAISoldier);
    void Submit(ZeroCamera *pCam);
    bool IsActive();
    void SetSideOffset(TUISideOffset);
    const ZeroVector3 &GetOrigin() const;
    const ZeroVector3 &GetDirection() const;
    const ZeroVector3 &GetTarget() const;
    TUISideOffset GetSideOffset() const;
    bool IsHighToss() const;
    void HandleAxes(CRC, float, float);
    void HandleMouseAxes(CRC, float, float, float);
    void HandleStickAxes(CRC, float, float, float);
    void SetSelectedGrenade(GRENADE_TYPE GrenadeType);
    void SetState(THUDGrenadeCursorState state);
    THUDGrenadeCursorState GetState() const;
    void SetLineDrive(bool);
    GRENADE_TYPE GetGrenadetype();
    void SetToggleAxis(bool);
    bool IsToggleAxis() const;
    bool IsValid() const;
    void SetAngle(float fAngle);
    void SetSpeed(float fSpeed);
    void SetSpeedLimits();
    void SetPower(float fPower);
    void SetAzimuth(float Azimuth);
    void DetermineSideOffset();
    void RenderPath(ZeroCamera *pCamera, ZeroVector3 *pEntries, int nEntries);
    CGrenadeCursor(const CGrenadeCursor &) = default;
    CGrenadeCursor();
    ~CGrenadeCursor() = default;
    CGrenadeCursor &operator=(const CGrenadeCursor &) = default;

    bool _bActive;
    CHuman *_pHuman;
    CAISoldier *_pAISoldier;
    int _eType;
    float _fAngle;
    float _fMinAngle;
    float _fMaxAngle;
    float _fSpeed;
    float _fMinSpeed;
    float _fMaxSpeed;
    float _fPower;
    ZeroColorValue _kStartColor;
    ZeroColorValue _kEndColor;
    int _nStepEntries;
    ZeroVector3 _aStepEntries[64];
    ZeroVector3 _kLastOrigin;
    ZeroVector3 _kLastDirection;
    ZeroVector3 _kLastTarget;
    bool _bLastWasHighToss;
    TUISideOffset _eSideOffset;
    GRENADE_TYPE _GrenadeType;
    float _Azimuth;
    ZeroVector3 _Direction2D;
    THUDGrenadeCursorState _State;
    bool _bLineDrive;
    bool _bToggleAxis : 1;
};

}  // namespace fswth
