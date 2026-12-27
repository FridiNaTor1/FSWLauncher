#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDPanel.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum HUDPrecisionState : int {
    HUD_PRECISION_STATE_INACTIVE, HUD_PRECISION_STATE_WAIT_FOR_SOLDIER, HUD_PRECISION_STATE_ZOOM,
    HUD_PRECISION_STATE_LOCKED, HUD_PRECISION_STATE_SHOOTING,
};

class HUDCursorPrecisionFire {
public:
    HUDCursorPrecisionFire(const HUDCursorPrecisionFire &) = default;
    HUDCursorPrecisionFire();
    ~HUDCursorPrecisionFire();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Submit(ZeroCamera *pCam);
    void Reset();
    void SetVisible(bool bVisible);
    bool IsVisible() const;
    void SetWeaponType(WEAPON_TYPE type);
    WEAPON_TYPE GetWeaponType() const;
    void SetDirection(const ZeroVector3 &Dir);
    void HandleAxes(float x, float y);
    void HandleMouseAxes(float x, float y, float dt);
    // Where the mouse has the aim after so much more way: as in _Panel, but seen from the camera's place
    bool GetLateAim(float x, float y, ZeroMatrix &Matrix) const;
    void HandleStickAxes(float x, float y, float dt);
    ZeroVector3 CalcDirection() const;
    float GetTargetConeTan() const;
    float GetAccuracySpeed() const;
    bool IsLockedOn() const;
    bool IsShooting() const;
    void UpdateMat();
    void UpdateTimeLimit(float dt);
    void Clear();
    HUDCursorPrecisionFire &operator=(const HUDCursorPrecisionFire &) = default;

    ZeroMatrix _Mat;
    float _Azimuth;
    float _Inclination;
    float _Alpha;
    float _Accuracy;
    float _RenderDistance;
    HUDPrecisionState _State;
    bool _bVehicle : 1;
    bool _bHasFired : 1;
    ZeroTexGroup *_pTexGroup[37];
    HUDPanel _Panel;
    HUDPanel _Dot;
    ZeroVector3 _LastReorientDirection;
    uint32_t _EnterTurn;  // ours: the net turn that takes the order to aim along
    float _LimitTimer;
    float _FinalViewTimer;
    WEAPON_TYPE _WeaponType;
    bool _bVisible : 1;
};

extern local_players::PerPlayer<HUDCursorPrecisionFire> g_HUDCursorPrecisionFire;

}  // namespace fswth
