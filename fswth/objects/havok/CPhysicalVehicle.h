#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/Vehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleInput.h"

namespace fswth {

class CPhysicalVehicleCollisionListener : public hkCollisionListener {
public:
    CPhysicalVehicleCollisionListener(const CPhysicalVehicleCollisionListener &) = default;
    CPhysicalVehicleCollisionListener(CVehicle *);
    virtual void contactPointAddedCallback(hkContactPointAddedEvent &kEvent) override;
    virtual void contactPointConfirmedCallback(hkContactPointConfirmedEvent &) override;
    virtual void contactPointRemovedCallback(hkContactPointRemovedEvent &) override;
    CPhysicalVehicleCollisionListener &operator=(const CPhysicalVehicleCollisionListener &) = default;

    CVehicle *_pMe;
};

class CPhysicalVehicleAction : public hkUnaryAction {
public:
    CPhysicalVehicleAction(CPhysicalVehicle *);
    virtual ~CPhysicalVehicleAction();
    virtual void applyAction(const hkStepInfo &stepInfo) override;

    CPhysicalVehicle *_pVehicle;
};

class CPhysicalVehicle {
public:
    CPhysicalVehicle(const CPhysicalVehicle &) = delete;
    CPhysicalVehicle(CVehicle *pVehicle);
    virtual ~CPhysicalVehicle();
    void Create(CPhysicalVehicleData *pData, CHavokBody *pBody);
    void Destroy();
    void Reset();
    void Enable();
    void Disable();
    void SetInput(const CPhysicalVehicleInput &input);
    CPhysicalVehicleInput GetInput();
    void Update(float fDeltaTime);
    void SetGravity(const ZeroVector3 &gravity);
    CHavokBody *GetBody();
    void Pin();
    void UnPin();
    void SetMaxSpeed(float fMaxSpeed);
    float GetMaxSpeed() const;
    ZeroVector3 GetLinearVelocityKMH();
    ZeroVector3 GetLinearVelocity();
    void SetLinearVelocity(const ZeroVector3 &linVel);
    ZeroVector4 GetAngularVelocity();
    void SetAngularVelocity(const ZeroVector4 &angVel);
    int GetNumWheelPairs() const;
    void SetBodyMatrix(const ZeroMatrix &m);
    CVehicle *GetVehicle() const;
    hkVehicleInstance *GetVehicleInstance() const;
    ZeroMatrix GetBodyMatrix() const;
    ZeroMatrix GetWheelMatrix(int iWheelPair, int iSide) const;
    ZeroMatrix GetExtraWheelMatrix(int iWheel) const;
    CPhysicalVehicleSteering *GetSteering() const;
    void SetController(CPhysicalVehicleController *pController);
    void NullController();
    CPhysicalVehicleController *GetController() const;
    CPhysicalVehicleMoveToPoint *GetMoveToPointController() const;
    CPhysicalVehicleData *GetData();
    float GetRadius() const;
    void SetupComponents(bool bSuspensionOnly);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CPhysicalVehicleController *LoadControllerInitData(CBitStream *pStream);
    void DebugRender(ZeroCamera *pCam);
    static void ConsoleSetup();
    void MoveToPoint(ZeroVector3, CAIPath &);
    void StopIfSlow();
    void EnforceMaxSpeed();
    void SetupVehicleData();
    void SetupComponent(const hkVehicleData &data, hkVehicleDefaultVelocityDamper &velocityDamper);
    void SetupComponent(const hkVehicleData &data, hkVehicleDefaultAerodynamics &aerodynamics);
    void SetupComponent(const hkVehicleData &data, CPhysicalVehicleSuspension &suspension);
    void SetupComponent(const hkVehicleData &data, hkVehicleDefaultBrake &brake);
    void SetupComponent(const hkVehicleData &data, hkVehicleDefaultTransmission &transmission);
    void SetupComponent(const hkVehicleData &data, hkVehicleDefaultEngine &engine);
    void SetupComponent(const hkVehicleData &data, CPhysicalVehicleSteering &steering);
    void SetupComponent(const hkVehicleData &data, hkVehicleDefaultAnalogDriverInput &driverInput);

    CVehicle *_pVehicle;
    CPhysicalVehicleData *_pData;
    CHavokBody *_pBody;
    hkVehicleInstance *_pVehicleInstance;
    CPhysicalVehicleAction *_pVehicleAction;
    CPhysicalVehicleCollisionListener *_pCollisionListener;
    float _fMaxSpeed;
    CPhysicalVehicleController *_pController;
    CPhysicalVehicleInput _input;
    bool _bIsPinnedByActivation;
    float _fInactiveTimer;
};

extern bool s_bDebugDisplay;     // each vehicle's DebugRender
extern bool s_bDebugController;  // its driver's

}  // namespace fswth
