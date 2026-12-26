#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/UIMesh.h"
#include "fswth/hud/hud_util/UIMeshTrails.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class HUDCursorVehicleMove {
public:
    enum TActiveState : int {
        INACTIVE_ACTST, MOVEMENT_ACTST, LOCKED_ACTST, RELEASABLE_ACTST,
    };
    enum TOffscreen : int {
        ONSCREEN, OFFSCREEN_LEFT, OFFSCREEN_RIGHT,
    };
    struct CLocationData;
    class CProceduralMesh;
    struct CLocationData {
        ZeroVector3 _WorldPos;
        CAICell *_pCell;
    };
    class CProceduralMesh : public CUIAnimMesh {
    public:
        CProceduralMesh(const HUDCursorVehicleMove::CProceduralMesh &) = default;
        CProceduralMesh();
        ~CProceduralMesh();
        virtual void Submit(ZeroCamera *pCam, ZeroColor);
        virtual void Submit(ZeroCamera *pCam) override;
        bool Load(const char *);
        CProceduralMesh &operator=(const CProceduralMesh &) = default;
    };

    HUDCursorVehicleMove(const HUDCursorVehicleMove &) = default;
    HUDCursorVehicleMove();
    ~HUDCursorVehicleMove();
    void Init();
    void Cleanup();
    void Update(float dt);
    void Submit(ZeroCamera *pCam);
    void LeaveMark();
    HUDCursorVehicleMove::TActiveState GetActiveState();
    void SetActiveState(HUDCursorVehicleMove::TActiveState NewActiveState, ZeroVector3);
    ZeroVector3 GetPosition();
    CAICell *GetCell();
    bool IsActive();
    bool IsAtValidPos() const;
    HUDCursorVehicleMove::TOffscreen GetOffscreen();
    void SetVehiclePos(ZeroVector3);
    const ZeroVector3 &GetVehiclePos() const;
    void SetInputX(float);
    void SetInputY(float);
    void HandleAxes(float x, float y, float dt);
    void HandleMouseAxes(float x, float y, float dt);
    void HandleStickAxes(float x, float y, float dt);
    bool UpdateCameraInfo();
    bool ChooseInitialPosition(ZeroVector3);
    ZeroVector3 CalcVel();
    void AttemptMoveTo(ZeroVector3);
    bool MoveTo(ZeroVector3, HUDCursorVehicleMove::CLocationData &);
    void ApplyLimits(ZeroVector3 &Pos, float PosY);
    void PushCamera(float dt);
    bool IsAcceptable(const ZeroVector3 &Pos, float PosY);
    bool IsVisibleFromCamera(const ZeroVector3 &Pos, float PosY);
    void Clear();
    HUDCursorVehicleMove &operator=(const HUDCursorVehicleMove &) = default;

    ZeroMatrix _CamMat;
    ZeroMatrix _ProjMat;
    ZeroVector3 _Front2D;
    ZeroVector3 _Right2D;
    float _CamZoom;
    HUDCursorVehicleMove::CLocationData _PresentLocationData;
    ZeroVector3 _LastVisiblePos;
    HUDCursorVehicleMove::TActiveState _State;
    unsigned char _CursorAlpha;
    HUDCursorVehicleMove::CProceduralMesh _Procedural;
    CUIAnimMesh _Mesh;
    ZeroObject *_pMeshMove;
    CUIMeshTrails _Trails;
    bool _bAtValidPos;
    float _XInput;
    float _YInput;
    CUIFont *_pFont;
    HUDCursorVehicleMove::TOffscreen _Offscreen;
    ZeroVector3 _VehiclePos;
    float _AxisInputX;
    float _AxisInputY;
    static float FREE_RADIUS;
};

extern local_players::PerPlayer<HUDCursorVehicleMove> g_HUDCursorVehicleMove;

}  // namespace fswth
