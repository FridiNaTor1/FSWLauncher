#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/CameraBlend.h"
#include "fswth/camera/CameraDeath.h"
#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/camera/CameraDummy.h"
#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraFreeFlight.h"
#include "fswth/camera/CameraInterpolate.h"
#include "fswth/camera/CameraMain.h"
#include "fswth/camera/CameraPrecisionFire.h"
#include "fswth/camera/CameraVehicle.h"
#include "fswth/camera/CameraWindow.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum CameraID : int {
    CAMERA_ID_VIEWED = -1, CAMERA_ID_NONE, CAMERA_ID_MAIN, CAMERA_ID_WINDOW, CAMERA_ID_PRECISION_FIRE,
    CAMERA_ID_VEHICLE, CAMERA_ID_FLYBY, CAMERA_ID_INTERPOLATE, CAMERA_ID_BLEND, CAMERA_ID_REPLAY_FREE,
    CAMERA_ID_DEBUG_FREE, CAMERA_ID_DEBUG_VEHICLE, CAMERA_ID_ANIMATED, CAMERA_ID_DEATH, CAMERA_ID_COUNT,
};
enum CameraViewType : int {
    CAMERA_VIEW_TYPE_MAIN, CAMERA_VIEW_TYPE_CINEMATIC_SPACE, CAMERA_VIEW_TYPE_WINDOW, CAMERA_VIEW_TYPE_VEHICLE,
    CAMERA_VIEW_TYPE_RIDEALONG,
};

class CameraManager {
public:
    CameraManager(const CameraManager &) = default;
    CameraManager();
    ~CameraManager();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void VisUpdate(float dt);
    void Pause(bool bPause);
    bool IsPaused() const;
    bool IsPauseRestoreDone();
    void BeginPauseRestore();
    void EndPauseRestore();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CameraID RemapCameraID(CameraID ID) const;
    void SetCamera(CameraStackIndex Index, CameraID ID);
    CameraID GetStackCameraID(CameraStackIndex) const;
    CameraStackIndex GetStackIndex() const;
    CameraID GetViewedCameraID() const;
    Camera *GetCamera(CameraID ID) const;
    Camera *GetViewedCamera() const;
    CameraID GetCameraID(const Camera *pCamera) const;
    float GetZoom(CameraID) const;
    void BeginGPSFlyin(ZeroObject *pSoldier);
    void BlendCamMoveTo(ZeroVector3, ZeroVector3, float, float, float);
    void HandleAxes(float x, float y, float dt);
    void SoldierDeleting(ZeroObject *pSoldier);
    void SwitchGameplayViewTo(ZeroObject *pObject, float SlideRadius);
    void SwitchViewToVehicle(ZeroObject *pVehicle);
    CameraViewType DetermineViewType(CCore *pCore);
    void SetViewTypeParams(CameraViewType ViewType);
    void SetAtWindow(bool bAtWindow);
    bool IsAtWindow() const;
    bool IsGameplayFlybyInProgress() const;
    void CutFlyby();
    void SetTargetPoint(const ZeroVector3 &, const ZeroVector3 &, float);
    void SetTargetPoint(const ZeroVector3 &);
    void ClearTargetPoint();
    bool IsTargetPointValid() const;
    const ZeroVector3 &GetTargetPoint() const;
    void SetInputX(float);
    void SetInputY(float);
    void SetMouseInput(bool);
    bool IsMouseInput() const;
    void DetermineStackIndex();
    void Clear();
    CameraManager &operator=(const CameraManager &) = default;

    CameraDummy _CameraDummy;
    CameraMain _CameraMain;
    CameraWindow _CameraWindow;
    CameraPrecisionFire _CameraPrecisionFire;
    CameraVehicle _CameraVehicle;
    CameraFlyby _CameraFlyby;
    CameraInterpolate _CameraInterpolate;
    CameraBlend _CameraBlend;
    CameraFreeFlight _CameraReplayFree;
    CameraFreeFlight _CameraDebugFree;
    CameraDebugVehicle _CameraDebugVehicle;
    CameraDummy _CameraAnimated;
    CameraDeath _CameraDeath;
    bool _bTEMPUseCinematicSpaceParams;
    float _inputX;
    float _inputY;
    Camera *_pCamera[13];
    CameraID _CameraStack[7];
    CameraStackIndex _StackIndex;
    ZeroMatrix _CameraQueue[2];
    int _CameraQueueCount;
    ZeroVector3 _TargetPoint;
    float _MainPauseAzimuth;
    float _VehiclePausePan;
    bool _bTargetPointValid : 1;
    bool _bMouseInput : 1;
    bool _bPaused : 1;
    bool _bAtWindow : 1;
    bool _bCheckPauseRestore : 1;
};

extern local_players::PerPlayer<CameraManager> g_CameraManager;

}  // namespace fswth
