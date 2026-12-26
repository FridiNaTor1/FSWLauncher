#include "fswth/objects/havok/CPhysicalVehicle.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/debug/DebugDraw.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CPhysicalVehicleData.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamPlayer.h"
#include "fswth/objects/havok/CPhysicalVehicleSuspension.h"
#include "fswth/objects/havok/CPhysicalVehicleSteering.h"
#include "fswth/objects/havok/CPhysicalVehicleWheelCollide.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

bool s_bDebugDisplay;
bool s_bDebugController;

CPhysicalVehicle::CPhysicalVehicle(CVehicle *pVehicle)
    : _pVehicle(pVehicle), _pData(nullptr), _pBody(nullptr), _pVehicleInstance(nullptr), _pVehicleAction(nullptr),
      _pCollisionListener(nullptr), _fMaxSpeed(1000.0f), _pController(nullptr), _bIsPinnedByActivation(false),
      _fInactiveTimer(0.0f) {}

CPhysicalVehicle::~CPhysicalVehicle() {
    Destroy();
    if (_pCollisionListener) {
        _pBody->removeCollisionListener(_pCollisionListener);
        delete _pCollisionListener;
    }
    CHavokManager &kManager = CHavokManager::Get();
    if (_pVehicleInstance) {
        kManager.DetachPhantom(static_cast<CPhysicalVehicleWheelCollide *>(_pVehicleInstance->m_wheelCollide.get())->m_phantom);
        Disable();
        _pVehicleInstance->removeReference();
        _pVehicleAction->removeReference();
    }
    delete _pController;
    if (_pBody) {
        CHavokUtils::UnPin(_pBody);
        _pBody->removeReference();
    }
}

void CPhysicalVehicle::Create(CPhysicalVehicleData *pData, CHavokBody *pBody) {
    _pData = pData;
    _pBody = pBody;
    pBody->addReference();
    _pVehicleInstance = new hkVehicleInstance(pBody);
    CHavokUtils::SetEntityFilterLayer(pBody, HK_LAYER_VEHICLE);
    pBody->setCenterOfMassLocal(hkVector4(pData->_localCenterOfMass));
    pBody->setMass(pData->_fMass);

    hkVehicleInstance &kInstance = *_pVehicleInstance;
    kInstance.m_data = std::make_unique<hkVehicleData>();
    kInstance.m_driverInput = std::make_unique<hkVehicleDefaultAnalogDriverInput>();
    kInstance.m_steering = std::make_unique<CPhysicalVehicleSteering>();
    kInstance.m_engine = std::make_unique<hkVehicleDefaultEngine>();
    kInstance.m_transmission = std::make_unique<hkVehicleDefaultTransmission>();
    kInstance.m_brake = std::make_unique<hkVehicleDefaultBrake>();
    kInstance.m_suspension = std::make_unique<CPhysicalVehicleSuspension>();
    kInstance.m_aerodynamics = std::make_unique<hkVehicleDefaultAerodynamics>();
    kInstance.m_velocityDamper = std::make_unique<hkVehicleDefaultVelocityDamper>();
    auto pCollide = std::make_unique<CPhysicalVehicleWheelCollide>();
    CPhysicalVehicleWheelCollide *pWheelCollide = pCollide.get();
    kInstance.m_wheelCollide = std::move(pCollide);
    SetupVehicleData();
    // (The original also keeps tyre marks here, which only its developers' drawing shows)
    SetupComponents(false);
    pWheelCollide->m_wheelCollisionFilterInfo = pBody->getCollidable()->m_collisionFilterInfo;
    kInstance.m_deviceStatus = std::make_unique<hkVehicleDriverInputAnalogStatus>();
    kInstance.m_deviceStatus->m_handbrakeButtonPressed = true;
    kInstance.init();

    CHavokManager &kManager = CHavokManager::Get();
    kManager.AttachPhantom(pWheelCollide->m_phantom);
    kManager.AttachAction(_pVehicleInstance);
    _pVehicleAction = new CPhysicalVehicleAction(this);
    kManager.AttachAction(_pVehicleAction);
    pBody->activate();
    _pCollisionListener = new CPhysicalVehicleCollisionListener(_pVehicle);
    pBody->addCollisionListener(_pCollisionListener);
}

void CPhysicalVehicle::Destroy() {
    delete _pData;
    _pData = nullptr;
}

void CPhysicalVehicle::Reset() {
    UNPORTED("CPhysicalVehicle::Reset");  // inlined: no body in the exe
}

void CPhysicalVehicle::Enable() {
    CHavokManager &kManager = CHavokManager::Get();
    if (_pVehicleInstance && !_pVehicleInstance->m_world)
        kManager.AttachAction(_pVehicleInstance);
    if (_pVehicleAction && !_pVehicleAction->m_world)
        kManager.AttachAction(_pVehicleAction);
}

void CPhysicalVehicle::Disable() {
    CHavokManager &kManager = CHavokManager::Get();
    if (_pVehicleInstance && _pVehicleInstance->m_world)
        kManager.DetachAction(_pVehicleInstance);
    if (_pVehicleAction && _pVehicleAction->m_world)
        kManager.DetachAction(_pVehicleAction);
}

void CPhysicalVehicle::SetInput(const CPhysicalVehicleInput &input) {
    hkVehicleDriverInputAnalogStatus &kStatus = *_pVehicleInstance->m_deviceStatus;
    kStatus.m_positionX = input._steer * 0.016666668f;
    kStatus.m_positionY = input._throttle * -0.033333335f;
    kStatus.m_handbrakeButtonPressed = input._bHandbrake;
    kStatus.m_reverseButtonPressed = false;
    if (!input._bTurbo)
        kStatus.m_positionY *= 0.4f;
    if (std::fabs(kStatus.m_positionY) > 0.01f)
        _pBody->activate();
    _input = input;
}

CPhysicalVehicleInput CPhysicalVehicle::GetInput() {
    return _input;
}

void CPhysicalVehicle::Update(float fDeltaTime) {
    if (_pBody->isFixed() && _pVehicle->_eVehicleState != VEHICLE_STATE_DEAD) {
        _pVehicle->Kill();
        return;
    }
    if (!_pBody->isActive() && !(_pVehicle->_Flags & 2))
        _fInactiveTimer += fDeltaTime;
    else
        _fInactiveTimer = 0.0f;
    if (!_pController) {
        if (_fInactiveTimer > 4.0f && _pVehicle->_eVehicleState != VEHICLE_STATE_DEAD)
            Pin();
        return;
    }
    if (_pVehicle->_eVehicleState == VEHICLE_STATE_DISABLED || _pVehicle->_eVehicleState == VEHICLE_STATE_DEAD) {
        CPhysicalVehicleInput kStop;
        kStop.SetHandbrake(1.0f);
        SetInput(kStop);
        SetController(nullptr);
        return;
    }
    if (!_pController->GetMoveToPointController())
        UnPin();
    _pController->Update(fDeltaTime);
}

void CPhysicalVehicle::SetGravity(const ZeroVector3 &gravity) {
    _pVehicleInstance->m_data->m_gravity = hkVector4(gravity);
}

void CPhysicalVehicle::SetupVehicleData() {
    hkVehicleData &kData = *_pVehicleInstance->m_data;
    kData.m_gravity = hkVector4(0.0f, CHavokManager::Get().GetHKWorld()->m_gravity.y, 0.0f);
    kData.m_chassisOrientation.m_col0 = hkVector4(0.0f, 1.0f, 0.0f);
    kData.m_chassisOrientation.m_col1 = hkVector4(1.0f, 0.0f, 0.0f);
    kData.m_chassisOrientation.m_col2 = hkVector4(0.0f, 0.0f, 1.0f);
    kData.m_frictionEqualizer = 0.5f;
    kData.m_torquePitchFactor = 0.5f;
    kData.m_torqueYawFactor = 0.35f;
    kData.m_torqueRollFactor = 0.25f;
    kData.m_extraTorqueFactor = -0.5f;
    kData.m_maxVelocityForPositionalFriction = 10.0f;
    kData.m_chassisUnitInertiaYaw = 1.0f;
    kData.m_chassisUnitInertiaRoll = 0.4f;
    kData.m_chassisUnitInertiaPitch = 1.0f;
    kData.m_numWheels = 4;
    kData.m_wheelParams.resize(4);
    for (int i = 0; i < kData.m_numWheels; i++) {
        const CPhysicalVehicleData::WheelPair &kPair = _pData->_wheelPairArray[i / 2];
        hkVehicleData::WheelComponentParams &kWheel = kData.m_wheelParams[i];
        kWheel.m_axle = i > 1;
        kWheel.m_friction = kPair._fWheelFriction;
        kWheel.m_radius = kPair._fWheelRadius;
        kWheel.m_width = kPair._fWheelWidth;
        kWheel.m_mass = kPair._fWheelMass;
        kWheel.m_viscosityFriction = 0.05f;
        kWheel.m_maxFriction = kWheel.m_friction * 2.0f;
        kWheel.m_forceFeedbackMultiplier = 0.1f;
        kWheel.m_maxContactBodyAcceleration = kData.m_gravity.length3() * 2.0f;
    }
}

void CPhysicalVehicle::SetupComponents(bool bSuspensionOnly) {
    hkVehicleInstance &kInstance = *_pVehicleInstance;
    const hkVehicleData &kData = *kInstance.m_data;
    if (!bSuspensionOnly) {
        SetupComponent(kData, *kInstance.m_driverInput);
        SetupComponent(kData, static_cast<CPhysicalVehicleSteering &>(*kInstance.m_steering));
        SetupComponent(kData, *kInstance.m_engine);
        SetupComponent(kData, *kInstance.m_transmission);
        SetupComponent(kData, *kInstance.m_brake);
    }
    SetupComponent(kData, static_cast<CPhysicalVehicleSuspension &>(*kInstance.m_suspension));
    if (!bSuspensionOnly) {
        SetupComponent(kData, *kInstance.m_aerodynamics);
        SetupComponent(kData, *kInstance.m_velocityDamper);
    }
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, hkVehicleDefaultAnalogDriverInput &driverInput) {
    driverInput.m_slopeChangePointX = 0.7f;
    driverInput.m_initialSlope = 0.5f;
    driverInput.m_deadZone = 0.0f;
    driverInput.m_autoReverse = true;
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, CPhysicalVehicleSteering &steering) {
    steering.m_doesWheelSteer.resize(data.m_numWheels);
    steering.m_invertedSteer.resize(data.m_numWheels);
    steering.m_maxSteeringAngle = _pData->_fMaxSteeringAngleDegrees * 0.017453292f;
    steering.m_maxSpeedFullSteeringAngle = _pData->_fTopSpeed * 0.2675f;
    for (int i = 0; i < data.m_numWheels; i++) {
        steering.m_doesWheelSteer[i] = _pData->_bIsTank || i < 2;
        steering.m_invertedSteer[i] = _pData->_bIsTank && i > 1;
    }
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, hkVehicleDefaultEngine &engine) {
    engine.m_maxTorque = _pData->_fEngineMaxTorque;
    engine.m_minRPM = 1000.0f;
    engine.m_optRPM = 5500.0f;
    engine.m_maxRPM = _pData->_fEngineMaxRPM;
    engine.m_torqueFactorAtMinRPM = 0.8f;
    engine.m_torqueFactorAtMaxRPM = 0.8f;
    engine.m_resistanceFactorAtMinRPM = 0.05f;
    engine.m_resistanceFactorAtOptRPM = 0.1f;
    engine.m_resistanceFactorAtMaxRPM = 0.3f;
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, hkVehicleDefaultTransmission &transmission) {
    transmission.m_downshiftRPM = 3500.0f;
    transmission.m_upshiftRPM = 6500.0f;
    transmission.m_primaryTransmissionRatio = hkVehicleDefaultTransmission::calculatePrimaryTransmissionRatio(
            _pData->_fTopSpeed, _pData->_wheelPairArray[0]._fWheelRadius, _pData->_fEngineMaxRPM);
    transmission.m_clutchDelayTime = 0.0f;
    transmission.m_reverseGearRatio = 1.0f;
    transmission.m_gearsRatio = {2.0f, 1.5f, 1.0f, 0.75f};
    transmission.m_wheelsTorqueRatio.resize(data.m_numWheels);
    for (int i = 0; i < data.m_numWheels; i++)
        transmission.m_wheelsTorqueRatio[i] = static_cast<float>(i / 2) * 0.05f + 0.2f;
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, hkVehicleDefaultBrake &brake) {
    brake.m_wheelBrakingProperties.resize(data.m_numWheels);
    for (int i = 0; i < data.m_numWheels; i++) {
        brake.m_wheelBrakingProperties[i].m_maxBreakingTorque = 1500.0f;
        brake.m_wheelBrakingProperties[i].m_minPedalInputToBlock = 0.9f;
        brake.m_wheelBrakingProperties[i].m_isConnectedToHandbrake = i >= data.m_numWheels - 2;
    }
    brake.m_wheelsMinTimeToBlock = 1000.0f;
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, CPhysicalVehicleSuspension &suspension) {
    suspension.m_wheelParams.resize(data.m_numWheels);
    suspension.m_wheelSpringParams.resize(data.m_numWheels);
    for (int i = 0; i < data.m_numWheels; i++) {
        const CPhysicalVehicleData::WheelPair &kPair = _pData->_wheelPairArray[i / 2];
        suspension.m_wheelParams[i].m_length = kPair._fExtraSpringLength + kPair._fSpringLength;
        suspension.m_wheelParams[i].m_hardpointCs = hkVector4(kPair._hardPointPos[i & 1]);
        suspension.m_wheelParams[i].m_directionCs = hkVector4(0.0f, -1.0f, 0.0f);
        suspension.m_wheelSpringParams[i].m_strength = kPair._fSpringStrength;
        suspension.m_wheelSpringParams[i].m_dampingCompression = kPair._fSpringDampingCompression;
        suspension.m_wheelSpringParams[i].m_dampingRelaxation = kPair._fSpringDampingRelaxation;
    }
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, hkVehicleDefaultAerodynamics &aerodynamics) {
    aerodynamics.m_airDensity = 1.3f;
    aerodynamics.m_frontalArea = 1.0f;
    aerodynamics.m_dragCoefficient = 0.7f;
    aerodynamics.m_liftCoefficient = -0.3f;
    aerodynamics.m_extraGravityws = hkVector4(0.0f, -5.0f, 0.0f);
}

void CPhysicalVehicle::SetupComponent(const hkVehicleData &data, hkVehicleDefaultVelocityDamper &velocityDamper) {
    velocityDamper.m_normalSpinDamping = 1.0f;
    velocityDamper.m_collisionSpinDamping = 0.0f;
    velocityDamper.m_collisionThreshold = 4.0f;
}

void CPhysicalVehicle::Pin() {
    if (_bIsPinnedByActivation)
        return;
    CHavokUtils::Pin(_pBody);
    _bIsPinnedByActivation = true;
}

void CPhysicalVehicle::UnPin() {
    if (!_bIsPinnedByActivation)
        return;
    CHavokUtils::UnPin(_pBody);
    _bIsPinnedByActivation = false;
    _fInactiveTimer = 0.0f;
}

void CPhysicalVehicle::SetMaxSpeed(float fMaxSpeed) {
    _fMaxSpeed = fMaxSpeed;
}

float CPhysicalVehicle::GetMaxSpeed() const {
    return _fMaxSpeed;
}

// As in the original: this is the factor from km/h, not to it
ZeroVector3 CPhysicalVehicle::GetLinearVelocityKMH() {
    return GetLinearVelocity().GetScale(0.2777778f);
}

ZeroVector3 CPhysicalVehicle::GetLinearVelocity() {
    return _pBody->getLinearVelocity().zero3();
}

void CPhysicalVehicle::SetLinearVelocity(const ZeroVector3 &linVel) {
    _pBody->setLinearVelocity(hkVector4(linVel));
}

ZeroVector4 CPhysicalVehicle::GetAngularVelocity() {
    const hkVector4 &kVelocity = _pBody->getAngularVelocity();
    return ZeroVector4(kVelocity.x, kVelocity.y, kVelocity.z, kVelocity.w);
}

void CPhysicalVehicle::SetAngularVelocity(const ZeroVector4 &angVel) {
    _pBody->setAngularVelocity(hkVector4(angVel.x, angVel.y, angVel.z, angVel.w));
}

int CPhysicalVehicle::GetNumWheelPairs() const {
    return 2;
}

float CPhysicalVehicle::GetRadius() const {
    return 2.0f;
}

CVehicle *CPhysicalVehicle::GetVehicle() const {
    return _pVehicle;
}

hkVehicleInstance *CPhysicalVehicle::GetVehicleInstance() const {
    return _pVehicleInstance;
}

CPhysicalVehicleSteering *CPhysicalVehicle::GetSteering() const {
    return static_cast<CPhysicalVehicleSteering *>(_pVehicleInstance->m_steering.get());
}

ZeroMatrix CPhysicalVehicle::GetBodyMatrix() const {
    return convert(_pBody->getTransform());
}

void CPhysicalVehicle::SetBodyMatrix(const ZeroMatrix &m) {
    const ZeroVector3 kFront = ZeroVector3(m.front___).GetNormalize();
    ZeroVector3 kRight = m.right___;
    kRight = (kRight - kFront.GetScale(kRight.Dot(kFront))).GetNormalize();
    ZeroMatrix kMatrix(m);
    kMatrix.front___ = ZeroVector4(kFront, m.front___.w);
    kMatrix.right___ = ZeroVector4(kRight, m.right___.w);
    kMatrix.up___ = ZeroVector4(kRight.Cross(kFront), 0.0f);
    _pBody->setTransform(convert(kMatrix));
}

ZeroMatrix CPhysicalVehicle::GetWheelMatrix(int iWheelPair, int iSide) const {
    const int iWheel = iSide + iWheelPair * 2;
    const hkVehicleInstance::WheelInfo &kWheel = _pVehicleInstance->m_wheelsInfo[iWheel];
    if (std::fabs(kWheel.m_spinAxisCs.length3() - 1.0f) >= 0.009f)
        return GetIdentityMatrix();  // before the first step
    hkQuaternion kSpin, kRotation = _pBody->getRotation();
    kSpin.setAxisAngle(kWheel.m_spinAxisCs, 0.0f - kWheel.m_spinAngle);
    if (!_pData->_bIsTank)
        kRotation.setMul(hkQuaternion(kRotation), kWheel.m_steeringOrientationCs);
    kRotation.setMul(hkQuaternion(kRotation), kSpin);
    const hkVector4 kPosition =
            _pBody->getTransform().transform(_pVehicleInstance->m_suspension->m_wheelParams[iWheel].m_hardpointCs) +
            kWheel.m_suspensionDirectionWs * std::max(0.0f, kWheel.m_currentSuspensionLength);
    return ZeroMatrix(ZeroQuaternion(kRotation.m_vec.w, kRotation.m_vec.x, kRotation.m_vec.y, kRotation.m_vec.z),
            ZeroVector4(kPosition.zero3(), 1.0f));
}

// Wheels the physics doesn't know: they turn with the back wheel of their side and stand on what is below them
ZeroMatrix CPhysicalVehicle::GetExtraWheelMatrix(int iWheel) const {
    const ZeroMatrix kBody = GetBodyMatrix();
    CPhysicalVehicleData::ExtraWheel &kWheel = _pData->_extraWheelArray[iWheel];
    kWheel._currentWorldMatrix = GetWheelMatrix(1, kWheel._iSide);
    ZeroVector3 kPosition = kBody.TransformVector(kWheel._localPos);
    if (!kWheel._bStaticPos) {
        const ZeroVector3 kUp = kBody.up___;
        CHavokUtils::CCastResult kResult(1);
        if (CHavokUtils::CastRay(kPosition, kPosition - kUp, kResult, HK_LAYER_VEHICLE, 0))
            kPosition = kResult._kPoint + kUp.GetScale(kWheel._fRadius);
    }
    kWheel._currentWorldMatrix.posit___ = ZeroVector4(kPosition, 1.0f);
    return kWheel._currentWorldMatrix;
}

void CPhysicalVehicle::SetController(CPhysicalVehicleController *pController) {
    if (CPhysicalVehicleController *pOld = _pController) {
        _pController = nullptr;
        delete pOld;
    }
    _pController = pController;
}

void CPhysicalVehicle::NullController() {
    _pController = nullptr;
}

CPhysicalVehicleController *CPhysicalVehicle::GetController() const {
    return _pController;  // inlined
}

CPhysicalVehicleMoveToPoint *CPhysicalVehicle::GetMoveToPointController() const {
    return _pController ? _pController->GetMoveToPointController() : nullptr;  // inlined
}

CHavokBody *CPhysicalVehicle::GetBody() {
    return _pBody;  // inlined
}

CPhysicalVehicleData *CPhysicalVehicle::GetData() {
    return _pData;  // inlined
}

void CPhysicalVehicle::MoveToPoint(ZeroVector3 vPoint, CAIPath &Path) {
    if (!GetMoveToPointController())
        SetController(new CPhysicalVehicleMoveToPoint(this));
    GetMoveToPointController()->MoveToPoint(vPoint, Path);
}

void CPhysicalVehicle::StopIfSlow() {
    const hkVehicleDriverInputAnalogStatus &kStatus = *_pVehicleInstance->m_deviceStatus;
    if (std::fabs(kStatus.m_positionY) >= 0.05f || kStatus.m_handbrakeButtonPressed)
        return;
    const ZeroVector3 kVelocity = GetLinearVelocity();
    if (std::sqrt(kVelocity.z * kVelocity.z + kVelocity.x * kVelocity.x) * 3.6f <= 0.5f)
        SetLinearVelocity(ZeroVector3(kVelocity.x * 0.01f, kVelocity.y, kVelocity.z * 0.01f));
}

void CPhysicalVehicle::EnforceMaxSpeed() {
    const ZeroVector3 kVelocity = GetLinearVelocity();
    ZeroVector3 kFlat(kVelocity.x, 0.0f, kVelocity.z);
    if (std::sqrt(kFlat.x * kFlat.x + kFlat.z * kFlat.z) * 3.6f <= _fMaxSpeed * 1.01f)
        return;
    kFlat = kFlat.GetNormalize().GetScale(_fMaxSpeed * 0.2777778f);
    SetLinearVelocity(ZeroVector3(kFlat.x, kVelocity.y, kFlat.z));
}

void CPhysicalVehicle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _input.LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bIsPinnedByActivation);
        pStream->WriteF32(_fInactiveTimer);
        pStream->WriteBit(_pController != nullptr);
        if (_pController) {
            _pController->SaveControllerInitData(pStream);
            _pController->LoadSave(pStream, LSP_SAVE);
        }
    } else if (pass == LSP_LOAD) {
        _bIsPinnedByActivation = pStream->ReadBit();
        _fInactiveTimer = pStream->ReadF32();
        if (pStream->ReadBit()) {
            _pController = LoadControllerInitData(pStream);
            if (_pController)
                _pController->LoadSave(pStream, LSP_LOAD);
        }
    }
}

CPhysicalVehicleController *CPhysicalVehicle::LoadControllerInitData(CBitStream *pStream) {
    switch (pStream->ReadBits(8)) {
    case LOADSAVE_STREAMPLAYER: {
        char sFileName[256];
        pStream->ReadString(sFileName, sizeof(sFileName));
        return new CPhysicalVehicleStreamPlayer(this, sFileName, nullptr, true);
    }
    case LOADSAVE_MOVETOPOINT:
        return new CPhysicalVehicleMoveToPoint(this);
    default:
        return nullptr;
    }
}

void CPhysicalVehicle::ConsoleSetup() {
    ZeroConsole::Get().CreateVar("vehicle.physdisplay", &s_bDebugDisplay, nullptr);
    ZeroConsole::Get().CreateVar("vehicle.debugcontroller", &s_bDebugController, nullptr);
}

// The body's box, and for each wheel its spring, a cross in its plane and the ground below it. The tyre marks the original
// also draws belong to a part of the physics that no vehicle of the game has.
void CPhysicalVehicle::DebugRender(ZeroCamera *) {
    const ZeroMatrix kBody = GetBodyMatrix();
    const ZeroVector3 &e = _pData->_halfExtents;
    for (const float y : {-e.y, e.y}) {
        const ZeroVector3 corners[4] = {ZeroVector3(e.x, y, -e.z), ZeroVector3(e.x, y, e.z), ZeroVector3(-e.x, y, e.z),
                ZeroVector3(-e.x, y, -e.z)};
        for (int i = 0; i < 4; i++)
            Debug::Line(kBody.TransformVector(corners[i]), kBody.TransformVector(corners[(i + 1) % 4]), ZeroColor::RED, true);
    }
    const ZeroVector3 kUp(kBody.up___), kRight(kBody.right___);
    for (int iSide = 0; iSide < 2; iSide++) {
        for (int iPair = 0; iPair < 2; iPair++) {
            const CPhysicalVehicleData::WheelPair &kPair = _pData->_wheelPairArray[iPair];
            const ZeroVector3 kHardPoint = kBody.TransformVector(kPair._hardPointPos[iSide]);
            Debug::Line(kHardPoint, kHardPoint - kUp * (kPair._fSpringLength + kPair._fExtraSpringLength), ZeroColor::BLUE, true);
            const ZeroMatrix kWheel = GetWheelMatrix(iPair, iSide);
            const ZeroVector3 kCenter = ZeroVector3(kWheel.posit___) + kRight * (iSide ? 0.01f : -0.01f);
            const ZeroVector3 a = ZeroVector3(kWheel.front___) * kPair._fWheelRadius;
            const ZeroVector3 b = ZeroVector3(kWheel.up___) * kPair._fWheelRadius;
            Debug::Line(kCenter + b - a, kCenter - b + a, ZeroColor::WHITE, true);
            Debug::Line(kCenter + b + a, kCenter - b - a, ZeroColor::WHITE, true);
            CHavokUtils::CCastResult kResult(1);
            if (CHavokUtils::CastRay(kCenter, kCenter - kUp * 2.0f, kResult, HK_LAYER_VEHICLE, 0))
                Debug::Line(kCenter, kResult._kPoint, ZeroColor::GREEN, true);
        }
    }
}

CPhysicalVehicleCollisionListener::CPhysicalVehicleCollisionListener(CVehicle *pMe) : _pMe(pMe) {}  // inlined

// What the car runs into
void CPhysicalVehicleCollisionListener::contactPointAddedCallback(hkContactPointAddedEvent &kEvent) {
    const auto Body = [](const hkCdBody &kCdBody) {
        return static_cast<CHavokBody *>(static_cast<hkEntity *>(kCdBody.getRootCollidable()->m_owner));
    };
    CHavokBody *pMine = _pMe->_pRigidBody, *pOther = Body(kEvent.m_bodyB);
    if (pOther == pMine)
        pOther = Body(kEvent.m_bodyA);
    ZeroObject *pReference = pOther ? pOther->_pReference : nullptr;
    if (!pReference || !pReference->IsTypeID(CGameObject::GetRttiTypeID()))
        return;
    CGameObject *pObject = static_cast<CGameObject *>(pReference);
    ZeroObject *pRoot = CHavokUtils::FindRootObject(pObject);
    const hkMotion *pMotion = pMine->getStoredDynamicMotion(), *pOtherMotion = pOther->getStoredDynamicMotion();
    const float fMassInv = (pMotion ? pMotion : pMine->getMotion())->m_inertiaAndMassInv.w;
    const float fRatio = (pOtherMotion ? pOtherMotion->m_inertiaAndMassInv.w : 0.1f) / fMassInv;
    const float fForce = std::fabs(kEvent.m_projectedVelocity) * fRatio;
    if (fForce > 50.0f)
        CHavokUtils::ActivateExplosion(pRoot);
    else if (fForce > 10.0f)
        CHavokUtils::ActivateBullet(pRoot);
    else if (fRatio < 1.0f || fForce < 1.0f)
        return;
    if (pObject->_lCurrentHealth < 0)
        return;
    const int lDamage = static_cast<short>(std::clamp(fForce, 0.0f, 32767.0f));
    if (CPropManager::Get().QueuePropDamage(pObject, DAMAGE_NORMAL, lDamage, kEvent.m_contactPoint->m_position.zero3(),
                DAMAGE_ST_TANKCRUSH, nullptr))
        kEvent.m_accept = false;
}

void CPhysicalVehicleCollisionListener::contactPointConfirmedCallback(hkContactPointConfirmedEvent &) {}

void CPhysicalVehicleCollisionListener::contactPointRemovedCallback(hkContactPointRemovedEvent &) {}

CPhysicalVehicleAction::CPhysicalVehicleAction(CPhysicalVehicle *pVehicle)
    : hkUnaryAction(pVehicle->_pBody), _pVehicle(pVehicle) {}  // inlined

CPhysicalVehicleAction::~CPhysicalVehicleAction() {}

void CPhysicalVehicleAction::applyAction(const hkStepInfo &stepInfo) {
    _pVehicle->StopIfSlow();
    _pVehicle->EnforceMaxSpeed();
}

}  // namespace fswth
