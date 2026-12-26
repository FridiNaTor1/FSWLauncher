#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"
#include "fswth/camera/CameraFlybyPhysics.h"

namespace fswth {

enum CameraStackIndex : int {
    CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION,
    CAMERA_STACK_INDEX_DEATH, CAMERA_STACK_INDEX_CINEMATIC, CAMERA_STACK_INDEX_REPLAY, CAMERA_STACK_INDEX_DEBUG,
    CAMERA_STACK_INDEX_COUNT,
};
enum CameraFlybyState : int {
    CAMERA_FLYBY_STATE_NONE, CAMERA_FLYBY_STATE_PRE_ALIGN, CAMERA_FLYBY_STATE_PRE_ALIGN_FOR_CUT,
    CAMERA_FLYBY_STATE_FLYBY, CAMERA_FLYBY_STATE_REVERSE_FLYBY, CAMERA_FLYBY_STATE_REVERSE_REALIGN,
    CAMERA_FLYBY_STATE_SLIDE,
};

class CameraFlyby : public Camera {
public:
    enum TFlyby : int {
        IMMEDIATE_FLYBY, SLIDE_FLYBY, TURN_THEN_FLY, REVERSE_FLBY, CUT, TURN_THEN_CUT,
    };
    enum TSector : int {
        FRONT, RIGHT_SIDE, RIGHT_REAR, REAR, LEFT_REAR, LEFT_SIDE, NUM_SECTORS,
    };
    enum TTurn : int {
        STRAIGHT, RIGHT_TURN, U_TURN, LEFT_TURN, NUM_TURNS,
    };

    CameraFlyby(const CameraFlyby &) = default;
    CameraFlyby();
    virtual ~CameraFlyby();
    virtual void Update(float dt) override;
    static CameraFlyby::TFlyby RecommendFlyby(const ZeroMatrix &m0, const ZeroMatrix &m1, float VeryCloseRadius,
            float SectorRadius, float CutRadius);
    void BeginFlyby(Camera *pInitialCamera, Camera *pFinalCamera, ZeroObject *pLookatObject,
            CameraStackIndex StackIndex, CameraFlyby::TFlyby Flyby);
    void StopFlyby();
    void CutToDestination();
    bool IsFlybyInProgress() const;
    void SetLookatObject(ZeroObject *);
    ZeroObject *GetLookatObject() const;
    Camera *GetDestinationCamera() const;
    void UpdateStep(float dt);
    bool ShouldBeginInterpolation();
    void BeginInterpolation();
    void UpdateMotion(float dt, bool bSkipLookat);
    void UpdateTeamState(float);
    void UpdateNormalFlyby(float dt);
    void UpdatePanTowards(float dt);
    void UpdatePanTowardsForCut(float dt);
    void UpdateFlyReverse(float dt);
    void UpdateReverseRealign(float dt);
    void UpdateSlide(float dt);
    static CameraFlyby::TSector CalcSector(const ZeroVector3 &Startpoint, const ZeroVector3 &FrontVec,
            const ZeroVector3 &Endpoint);
    static CameraFlyby::TTurn CalcTurn(const ZeroVector3 &StartFront, const ZeroVector3 &EndFront);
    bool IsTargetObscured(float MaxDistToCheck);
    bool CutPastObstruction();
    void AvoidWallsDuringPan();
    static bool ProvideClearance(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 &PointToClear);
    virtual void Clear() override;
    CameraFlyby &operator=(const CameraFlyby &) = default;

    CameraFlybyPhysics _Physics;
    ZeroObject *_pLookatObject;
    Camera *_pDestinationCamera;
    CameraFlybyState _State;
    CameraStackIndex _StackIndex;
    bool _bInterpolating : 1;
};

}  // namespace fswth
