#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"

namespace fswth {

class CPhysicalVehicleMoveToPoint : public CPhysicalVehicleController {
public:
    enum TDrivingState : int {
        MTP_OFF = 1014726299, MTP_TURN_IN_PLACE = 188848170, MTP_MAX_GAS = -1768979911, MTP_BRAKING = -1806665762,
        MTP_STOP = -10298876,
    };
    enum TDebugSteer : int {
        OVERSTEERING = 1811292232, UNDERSTEERING = -1000810303,
    };
    enum TDebugThrottle : int {
        OVERTHROTTLE = 428165501, UNDERTHROTTLE = -1238650380, OVERBRAKE = 1997036910, UNDERBRAKE = -1024351974,
    };

    CPhysicalVehicleMoveToPoint(const CPhysicalVehicleMoveToPoint &) = default;
    CPhysicalVehicleMoveToPoint(CPhysicalVehicle *pPhysicalVehicle);
    virtual ~CPhysicalVehicleMoveToPoint();
    static bool LoadWeights();
    static void ConsoleSetup();
    virtual void Update(float fDeltaTime) override;
    void MoveToPoint(ZeroVector3 &vPoint, CAIPath &Path);
    void Stop();
    void TurnOff();
    virtual CPhysicalVehicleMoveToPoint *GetMoveToPointController() override;
    bool IsDriving();
    bool IsTurning();
    bool IsBraking();
    ZeroVector3 GetLookAhead(float fDist);
    virtual int GetAvoidancePoints(ZeroVector3 *paPoints, int maxPoints) override;
    virtual void DebugRender(ZeroCamera *pCamera) override;
    void SetState(CPhysicalVehicleMoveToPoint::TDrivingState state);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void IncrementThrottle(float fIncrement);
    void SetMinThrottle(float);
    float GetMinThrottle();
    const ZeroVector3 &GetLookAheadDest();
    void AccelTowardsVel(float dt);
    void ApplyAcceleration(float);
    void TurnToFace(ZeroVector3 &vDest);
    void GetDist();
    ZeroVector3 GetFront();
    ZeroVector3 GetRight();
    float GetMaxSpeed();
    float GetMaxSpeedBrakeDist();
    void GetTurnAngle();
    float GetBrakingDistance();
    float GetDesiredVelocityFromDistance();
    bool CheckBackup();
    void ReverseFront();
    float ChooseSpeedFromDistance(float dt);
    float ChooseSpeedFromTurn(float dt);
    float ChooseLowestSpeed(float fDeltaTime);
    bool ShouldTurnInPlace();
    void ProjectMeOnPath();
    void GetPathDistance();
    void Parametrize();
    void Drive(float dt);
    void Turn(float fDeltaTime);
    void TurnInPlace(float fDeltaTime);
    CPhysicalVehicleMoveToPoint &operator=(const CPhysicalVehicleMoveToPoint &) = default;

    ZeroVector3 _vDest;
    ZeroList<ZeroVector3> _vPathList;
    ZeroList<ZeroVector3>::Iterator _itCurrNode;
    ZeroList<ZeroVector3>::Iterator _itNextNode;
    ZeroVector3 _vMyPosOnPath;
    ZeroVector3 _vLookAhead;
    bool _bPathfind;
    bool _bFollowPath;
    bool _bBackup;
    float _fMinThrottle;
    float _fDesiredSpeed;
    float _fSpeed;
    float _fDist;
    float _fLastDist;
    float _fTurn;
    float _fLastTurn;
    CPhysicalVehicleMoveToPoint::TDrivingState _State;
    float _fThrottle;
    float _fSteer;
    float _fLastSpeed;
    float _fLastPos;
    float _fLastDistance;
    float _fLastVel;
    float _fLastLinVel;
    ZeroVector3 _vLastAngPos;
    float _dt;
    CPhysicalVehicleMoveToPoint::TDebugSteer _tSteerDebug;
    CPhysicalVehicleMoveToPoint::TDebugThrottle _tThrottleDebug;
    static float MAX_SPEED;
    static float MAX_SPEED_TURN_IN_PLACE;
    static float MAX_GAS_ACCEL;
    static float MAX_PRETTY_DECEL;
    static float MAX_BACKUP_DIST;
    static float BACKUP_ANGLE;
    static float MIN_LOOK_AHEAD;
    static float ACCEPTABLE_BRAKE_ANGLE;
    static float PROJECT_FUDGE_FACTOR;
    static float NO_BACKUP_ANGLE;
    static float DECEL_TIME;
    static float MAX_SPEED_BRAKE_DIST;
    static float BRAKE_MULTIPLIER;
    static float MAX_STEER_ANGLE;
    static float STEER_MULTIPLIER;
    static float ALMOST_THERE_STOP_TURNING;
    static float MIN_THROTTLE;
    static float STUCK_DIST;
    static float STUCK_DOT;
    static float STUCK_DETECT_TIME;
    static float STUCK_REV_TIME;
    static float STUCK_DECEL_TIME;
    static float STUCK_MAX_TIME;
};

}  // namespace fswth
