#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"
#include "fswth/camera/CameraDocuCam.h"
#include "fswth/camera/CameraPhysics.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CameraMain : public Camera {
public:
    struct CCamInfo {
        CCamInfo(ZeroVector3, float, float, float, float, float, float);
        CCamInfo();

        ZeroVector3 _RefPos;
        float _Radius;
        float _Azimuth;
        float _Inclination;
        float _VertOffset;
        float _PanOffset;
        float _SideOffset;
    };

    CameraMain(const CameraMain &) = default;
    CameraMain();
    virtual ~CameraMain();
    virtual void Update(float dt) override;
    virtual void Cleanup() override;
    void Follow(float AzimuthFactor, float InclinFactor, float dt);
    void PreUpdate(float EntireFrameDuration);
    void UpdateStep(float dt);
    void SetReferenceObject(ZeroObject *pObject, bool bUseAttachmentPoint);
    ZeroObject *GetReferenceObject() const;
    void SetFollowObject(ZeroObject *pObject, float FollowFactor, bool bCut);
    ZeroObject *GetFollowObject() const;
    void SetCinematicZoom(float ZoomTarget, float Duration);
    void SetLookatOffsets(float LinearOffset, float TiltAngleOffset);
    void RestoreLookatOffsets();
    void SetVerticalOffset(float Offset, float Duration);
    virtual void SetWorldMatrix(const ZeroMatrix &Mat) override;
    void HandleAxes(float x, float y, float dt);
    void HandleMouseAxes(float x, float y, float dt);
    void HandleStickAxes(float x, float y, float dt);
    void SetAzimuth(float);
    float GetAzimuth() const;
    void SetViewRadius(float);
    float GetViewRadius() const;
    virtual void CutTo(float Pan) override;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void SetRotation(float);
    bool IsPauseRestoreComplete();
    void UpdateMotion(float dt);
    void UpdateSteadycam(float dt);
    void UpdateAngularMotion(float dt);
    void CalcTargetInfo(CameraMain::CCamInfo &CamInfo);
    ZeroVector3 CalcSimpleOffset(const CameraMain::CCamInfo &CamInfo);
    ZeroVector3 CalcSimpleTarget(const CameraMain::CCamInfo &);
    void CalcCollision(CameraMain::CCamInfo &CamInfo);
    bool CalcAutolook(CameraMain::CCamInfo &CamInfo);
    float GetSideOffset();
    ZeroVector3 GetRefPos();
    // For the pictures' newer camera (runtime/late_camera): what the mouse's way turns, and the camera at other angles
    void GetMouseTurn(float x, float y, float &Azimuth, float &Inclination) const;
    void GetOrbit(float Azimuth, float Inclination, bool bWalls, ZeroMatrix &Matrix);
    virtual void Clear() override;
    CameraMain &operator=(const CameraMain &) = default;

    CCameraPhysics _Physics;
    CameraDocuCam _RunFX;
    ZeroObject *_pReference;
    ZeroObject *_pReferenceHelmet;
    ZeroObject *_pPrevReference;
    float _SavedAzimuth;
    ZeroObject *_pFollowObject;
    float _FollowFactor;
    float _Azimuth;
    float _AzimuthVel;
    float _Inclination;
    float _InclinationVel;
    float _Radius;
    float _ViewRadius;
    bool _bInertia;
    float _VerticalOffset;
    float _VerticalOffsetTarget;
    float _VerticalOffsetSpeed;
    float _CinematicSpaceOffset;
    float _PauseRestoreAzimuth;
    bool _bPauseRestore : 1;
    float _FrameDT;
    ZeroVector3 _CurrReferencePos;
    ZeroVector3 _OldReferencePos;
    ZeroVector3 _ReferenceVel;
    ZeroVector3 _FilteredRef;
    CameraMain::CCamInfo _StartFrameCamInfo;
    float _XInput;
    float _CinematicZoomTarget;
    float _CinematicZoomSpeed;
    bool _bOffsetsSaved;
    float _SavedLookatVertOffset;
    float _SavedTiltOffset;
    float _Rotation;
};

}  // namespace fswth
