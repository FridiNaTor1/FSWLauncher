#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CameraVehicle : public Camera {
public:
    CameraVehicle(const CameraVehicle &) = default;
    CameraVehicle();
    virtual ~CameraVehicle();
    virtual void Update(float dt) override;
    void CutToStraightOn(ZeroObject *pVehicle, const ZeroVector3 &RefPos);
    void CutTo(ZeroObject *pVehicle, float Pan, float Tilt);
    void SetVehicle(ZeroObject *);
    ZeroObject *GetVehicle() const;
    void HandleAxes(float x, float y, float dt);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void SetRotation(float);
    bool IsPauseRestoreComplete() const;
    ZeroVector3 GetReferencePos(bool bUpdateCache);
    void UpdateRadius(float dt);
    void UpdateWorldMat();
    ZeroMatrix Place(float Pan, float Tilt);
    virtual void Clear() override;
    CameraVehicle &operator=(const CameraVehicle &) = default;

    ZeroObject *_pVehicle;
    ZeroVector3 _FilteredVehiclePos;
    float _Pan;
    float _PanTarget;
    float _Tilt;
    float _TiltTarget;
    float _Radius;
    float _RadiusTarget;
    float _Rotation;
};

}  // namespace fswth
