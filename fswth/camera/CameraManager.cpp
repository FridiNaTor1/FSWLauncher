#include "fswth/camera/CameraManager.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/camera/CameraAfterEffects.h"
#include "fswth/camera/CameraDefs.h"
#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "render/gpu.h"

namespace fswth {

local_players::PerPlayer<CameraManager> g_CameraManager;

bool CameraManager::Setup() {
    *g_bDoNotUseCameraDT = false;
    bool bOk = true;
    for (Camera *pCamera : _pCamera)
        bOk &= pCamera->Setup();
    _CameraMain._ViewRadius = g_CameraTune._DefaultRadius;
    ZeroVideo::GetVideo()->GetCamera()->SetZoom(DEG2RAD * 80.0f, 0.1f, skyInfo.visibilityRange, 1.0f);
    SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_MAIN);
    _inputX = 0.0f;
    _inputY = 0.0f;
    return bOk;
}

void CameraManager::Cleanup() {
    for (Camera *pCamera : _pCamera)
        pCamera->Cleanup();
    Clear();
}

void CameraManager::Update(float dt) {
    if (_bCheckPauseRestore && IsPauseRestoreDone()) {
        _bCheckPauseRestore = false;
        EndPauseRestore();
    }
    const CameraViewType type = DetermineViewType(CHUDCmd::Get().GetViewedCore());
    SetViewTypeParams(type);
    SetAtWindow(type == CAMERA_VIEW_TYPE_WINDOW);
    HandleAxes(_inputX, _inputY, dt);
    _inputX = 0.0f;
    _inputY = 0.0f;
    for (Camera *pCamera : _pCamera)
        pCamera->Update(dt);
    g_CameraAfterEffects->Update(dt);
}

// For the pictures between two steps: true if the camera did not move to where it is now but was put there. How the many
// ways to do that come here can't be told, but no motion begins with a leap: more than a metre, 25 degrees or a quarter of
// the zoom at once, and three times what it was in the step before. Another camera that takes over (a view, a film's next
// shot) and does not begin where the old one was is one at half of that.
static bool IsCut(const ZeroMatrix &now, float zoom, int camera) {
    struct Last {
        ZeroMatrix matrix;
        float zoom, way, turn;
        int camera = -1;
    };
    static local_players::PerPlayer<Last> players;
    auto &[last, lastZoom, lastWay, lastTurn, lastCamera] = *players;
    const ZeroVector3 way = now.posit___ - last.posit___;
    const float moved = way.GetLength();
    const float turned = std::acos(std::clamp(
            std::min(now.front___.Dot(last.front___), now.up___.Dot(last.up___)), -1.0f, 1.0f)) * (180.0f / 3.14159265f);
    const float scale = camera == lastCamera ? 1.0f : 0.5f;
    const bool cut = lastCamera < 0 || moved > std::max(1.0f * scale, lastWay * 3.0f) ||
            turned > std::max(25.0f * scale, lastTurn * 3.0f) || std::fabs(zoom - lastZoom) > 0.25f * lastZoom;
    last = now;
    lastZoom = zoom;
    lastWay = cut ? 0.0f : moved;
    lastTurn = cut ? 0.0f : turned;
    lastCamera = camera;
    return cut;
}

// The picture's camera, and the ears
void CameraManager::VisUpdate(float dt) {
    ZeroCamera *pVideoCamera = ZeroVideo::GetVideo()->GetCamera();
    if (!pVideoCamera)
        return;
    ZeroMatrix matrix;
    GetViewedCamera()->GetAfterEffectsMatrix(matrix);
    if (ZeroTime::GetSimTime()._bPaused && GetViewedCameraID() == CAMERA_ID_ANIMATED && _CameraQueueCount >= 2) {
        // a film camera stands on its last picture while the game is paused
        matrix = _CameraQueue[0];
    } else {
        _CameraQueue[0] = _CameraQueue[1];
        _CameraQueue[1] = matrix;
        if (_CameraQueueCount < 2)
            _CameraQueueCount++;
    }
    pVideoCamera->SetLocalMatrix(matrix);
    pVideoCamera->SetZoom(GetViewedCamera()->_Zoom);
    float pan, tilt;
    late_camera::GetMargin(pan, tilt);
    pVideoCamera->SetCullMargin(pan, tilt);
    pVideoCamera->UpdatePosition(dt);
    if (IsCut(matrix, GetViewedCamera()->_Zoom, GetViewedCameraID()))
        split_screen::Cut();
    late_camera::EndStep();
    CSoundEngine::Get().SetListener(matrix, ZeroVector3());
}

void CameraManager::Pause(bool bPause) {
    if (bPause == _bPaused)
        return;
    _bPaused = bPause;
    float rotation = 0.0f;
    if (_bPaused) {
        rotation = g_CameraTune._PauseCamRotationSpeed;
        if (static_cast<int>(CRandomManager::Get().GetCameraRand().GetRand(100)) >=
                g_CameraTune._PauseCamLeftProbability)
            rotation = 0.0f - rotation;
        _MainPauseAzimuth = _CameraMain._Azimuth;
        _VehiclePausePan = _CameraVehicle._PanTarget;
    }
    _CameraMain._Rotation = rotation;
    _CameraVehicle._Rotation = rotation;
}

bool CameraManager::IsPauseRestoreDone() {
    switch (GetViewedCameraID()) {
    case CAMERA_ID_MAIN:
        return _CameraMain.IsPauseRestoreComplete();
    case CAMERA_ID_VEHICLE:
        return _CameraVehicle.IsPauseRestoreComplete();
    default:
        return true;
    }
}

void CameraManager::BeginPauseRestore() {
    _CameraMain._PauseRestoreAzimuth = _MainPauseAzimuth;
    _CameraMain._bPauseRestore = true;
    _CameraVehicle._PanTarget = _VehiclePausePan;
}

void CameraManager::EndPauseRestore() {
    _CameraMain._PauseRestoreAzimuth = 0.0f;
    _CameraMain._bPauseRestore = false;
}

void CameraManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    static const int CAMERA_ID_BIT_SIZE = std::bit_width(static_cast<unsigned int>(CAMERA_ID_COUNT - 1));
    _CameraMain.LoadSave(pStream, pass);
    _CameraVehicle.LoadSave(pStream, pass);
    _CameraBlend.LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        for (int i = 0; i < CAMERA_STACK_INDEX_COUNT; i++) {
            const bool bPasses = i == CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE ||
                    i == CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION || _CameraStack[i] == CAMERA_ID_DEATH;
            pStream->WriteBits(bPasses ? CAMERA_ID_NONE : _CameraStack[i], CAMERA_ID_BIT_SIZE);
        }
    } else if (pass == LSP_LOAD) {
        for (CameraID &id : _CameraStack)
            id = static_cast<CameraID>(pStream->ReadBits(CAMERA_ID_BIT_SIZE));
        DetermineStackIndex();
    }
}

CameraID CameraManager::RemapCameraID(CameraID ID) const {
    return ID == CAMERA_ID_VIEWED ? GetViewedCameraID() : ID;
}

void CameraManager::SetCamera(CameraStackIndex Index, CameraID ID) {
    _CameraStack[Index] = RemapCameraID(ID);
    DetermineStackIndex();
}

Camera *CameraManager::GetCamera(CameraID ID) const {
    return _pCamera[RemapCameraID(ID)];
}

CameraID CameraManager::GetCameraID(const Camera *pCamera) const {
    for (int i = CAMERA_ID_NONE; i < CAMERA_ID_COUNT; i++) {
        if (_pCamera[i] == pCamera)
            return static_cast<CameraID>(i);
    }
    return CAMERA_ID_NONE;
}

// The camera goes to the GPS the soldier takes in the right hand
void CameraManager::BeginGPSFlyin(ZeroObject *pSoldier) {
    if (!pSoldier || CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) || CScriptManager::Get()._bGameOver)
        return;
    const CCore *pCore = CHUDCmd::Get()._pGPSCore;
    CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
    if (!pAISoldier)
        return;
    CAITeam *pTeam = pAISoldier->GetTeam();
    if (pTeam && pTeam->_pHUDTeamData) {
        const CHUDGPSManager &gps = CHUDGPSManager::Get();
        const ZeroVector3 front = NormalizeXZ(ZeroVideo::GetVideo()->GetCamera()->_WorldMtx.front___);
        const float angle = Zero_acos(gps._NorthVec.Dot(front));
        pTeam->_pHUDTeamData->_GPS._cameraAngle = gps._EastVec.Dot(front) > 0.0f ? angle : 6.283f - angle;
    }
    if (pAISoldier->_pSoldier != pSoldier)
        return;
    const ZeroObject *pHand = static_cast<ZeroObject *>(pSoldier->ZeroBaseNode::Find(CRC("Right_Grab_Bone")));
    if (!pHand)
        return;
    static const float BLEND_FACTOR_VEL = 1000.0f, BLEND_FACTOR_FINAL = 1000.0f, ZOOM_TARGET = 2.0f, ZOOM_TIME = 0.0f;
    _CameraBlend.BeginBlend(GetViewedCamera()->_WorldMat, &pHand->_WorldMtx, BLEND_FACTOR_VEL, BLEND_FACTOR_FINAL,
            true);
    _CameraBlend.BeginZoom(1.0f, ZOOM_TARGET, ZOOM_TIME);
    SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_ID_BLEND);
}

void CameraManager::BlendCamMoveTo(ZeroVector3 Pos, ZeroVector3 Lookat, float Factor, float Zoom,
        float ZoomDuration) {
    static local_players::PerPlayer<ZeroMatrix> followed;  // the blend camera follows it
    ZeroMatrix &m = *followed;
    const ZeroVector3 front = Normalize(Lookat - Pos);
    const ZeroVector3 right = Normalize(front.Cross(ZeroVector3(0.0f, 1.0f, 0.0f)));
    m.front___ = ZeroVector4(front, 0.0f);
    m.right___ = ZeroVector4(right, 0.0f);
    m.up___ = ZeroVector4(Normalize(right.Cross(front)), 0.0f);
    m.posit___ = ZeroVector4(Pos, 1.0f);
    _CameraBlend.BeginBlend(GetViewedCamera()->_WorldMat, &m, Factor, 50.0f, false);
    if (Zoom > 1e-06f)
        _CameraBlend.BeginZoom(_CameraBlend._Zoom, Zoom, ZoomDuration);
    SetCamera(CAMERA_STACK_INDEX_CINEMATIC, CAMERA_ID_BLEND);
}

void CameraManager::HandleAxes(float x, float y, float dt) {
    switch (GetViewedCameraID()) {
    case CAMERA_ID_MAIN:
        _CameraMain.HandleAxes(x, y, dt);
        break;
    case CAMERA_ID_WINDOW:
        _CameraWindow.HandleAxes(x, y, dt);
        break;
    case CAMERA_ID_VEHICLE:
        _CameraVehicle.HandleAxes(x, y, dt);
        break;
    default:
        break;
    }
}

// Closer than SlideRadius the camera slides over and keeps its direction; farther away it flies or cuts
void CameraManager::SwitchGameplayViewTo(ZeroObject *pObject, float SlideRadius) {
    if (!pObject) {
        if (_CameraMain._pReference) {
            _CameraMain._pReference = nullptr;
            _CameraMain._pReferenceHelmet = nullptr;
        }
        _CameraWindow.Deactivate();
        _CameraVehicle._pVehicle = nullptr;
        return;
    }
    if (GetViewedCameraID() == CAMERA_ID_MAIN && pObject == _CameraMain._pReference)
        return;
    if (GetViewedCameraID() == CAMERA_ID_WINDOW && pObject == _CameraWindow._pSoldier)
        return;
    _CameraVehicle._pVehicle = nullptr;
    CameraDummy from;
    from.CopyBaseClassData(*GetViewedCamera());
    const CCore *pCore = CHUDCmd::Get().GetViewedCore();
    const CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
    _bAtWindow = pAISoldier && pAISoldier->_pSoldier == pObject && pAISoldier->_PositionCode == CAICellmap::POS_WINDOW;
    Camera *pTo;
    if (_bAtWindow) {
        _CameraWindow.Activate(GetViewedCamera()->_WorldMat);
        pTo = &_CameraWindow;
    } else {
        _CameraMain.SetReferenceObject(pObject, true);
        pTo = &_CameraMain;
    }
    const ZeroVector3 position = from._WorldMat.posit___;
    const ZeroVector3 way = ZeroVector3(pObject->_WorldMtx.posit___) - position;
    CameraFlyby::TFlyby flyby = CameraFlyby::CUT;
    bool bSlide = false;
    if (way.GetLengthXZ() < SlideRadius) {
        pTo->CutToFacing(from._WorldMat.front___, 0.0f);
        CHavokUtils::CCastResult result(3);
        bSlide = !CHavokUtils::CastRay(position, pTo->_WorldMat.posit___, result, HK_LAYER_RAYCAST_DEFAULT, 0);
    }
    if (bSlide) {
        flyby = CameraFlyby::SLIDE_FLYBY;
    } else {
        pTo->CutToFacing(pObject->_WorldMtx.front___, CAMERA_SOLDIER_PAN_CORRECTION);
        flyby = CameraFlyby::RecommendFlyby(from._WorldMat, pTo->_WorldMat, g_CameraTune._FlybyVeryCloseDist,
                g_CameraTune._FlybySectorRadius, g_CameraTune._FlybyCutRadius);
        if (flyby == CameraFlyby::CUT || flyby == CameraFlyby::TURN_THEN_CUT)
            pTo->CutToFacing(way, 0.0f);
    }
    SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, _bAtWindow ? CAMERA_ID_WINDOW : CAMERA_ID_MAIN);
    if (flyby != CameraFlyby::CUT)
        _CameraFlyby.BeginFlyby(&from, pTo, pObject, CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, flyby);
}

CameraViewType CameraManager::DetermineViewType(CCore *pCore) {
    if (!pCore || CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) || CScriptManager::Get()._bGameOver)
        return CAMERA_VIEW_TYPE_MAIN;
    if (pCore->_eType == CCore::CT_SOLDIER) {
        const CAISoldier *pAISoldier = pCore->GetAISoldier();
        if (pAISoldier && pAISoldier->_bInCinematicSpace)
            return CAMERA_VIEW_TYPE_CINEMATIC_SPACE;
        CSoldier *pSoldier = pCore->GetSoldier();
        if (pSoldier && pSoldier->IsRidingInVehicle())
            return CAMERA_VIEW_TYPE_RIDEALONG;
        if (pAISoldier && pAISoldier->_PositionCode == CAICellmap::POS_WINDOW)
            return CAMERA_VIEW_TYPE_WINDOW;
    } else if (pCore->_eType == CCore::CT_VEHICLE) {
        return CAMERA_VIEW_TYPE_VEHICLE;
    }
    return CAMERA_VIEW_TYPE_MAIN;
}

void CameraManager::SetViewTypeParams(CameraViewType ViewType) {
    _CameraMain._ViewRadius = g_CameraTune._DefaultRadius;
    _CameraMain._CinematicSpaceOffset = 0.0f;
    if (ViewType == CAMERA_VIEW_TYPE_CINEMATIC_SPACE) {
        if (_bTEMPUseCinematicSpaceParams) {
            _CameraMain._ViewRadius = g_CameraTune._CinematicSpaceRadius;
            _CameraMain._CinematicSpaceOffset = g_CameraTune._CinematicSpaceVertOffset;
        }
    } else if (ViewType == CAMERA_VIEW_TYPE_RIDEALONG) {
        _CameraMain._ViewRadius = g_CameraTune._DefaultRadius * 3.0f;
    }
}

void CameraManager::SetAtWindow(bool bAtWindow) {
    if (bAtWindow == _bAtWindow)
        return;
    _bAtWindow = bAtWindow;
    if (_bAtWindow) {
        if (GetViewedCameraID() == CAMERA_ID_MAIN) {
            _CameraWindow.Activate(_pCamera[CAMERA_ID_MAIN]->_WorldMat);
            _CameraInterpolate.BeginInterpolation(GetViewedCamera(), &_CameraWindow, g_CameraTune._WindowInterpTime,
                    true);
            SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_WINDOW);
            SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, CAMERA_ID_INTERPOLATE);
            return;
        }
        if (_CameraFlyby.IsFlybyInProgress())
            _CameraFlyby.CutToDestination();
        _CameraWindow.Activate(GetViewedCamera()->_WorldMat);
        SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_WINDOW);
        return;
    }
    const CCore *pCore = CHUDCmd::Get().GetViewedCore();
    _CameraMain.SetReferenceObject(pCore ? pCore->GetSoldier() : nullptr, true);
    _CameraMain.CutToFacing(_CameraWindow._WorldMat.front___, 0.0f);
    _CameraWindow.Deactivate();
    _CameraInterpolate.BeginInterpolation(&_CameraWindow, &_CameraMain, g_CameraTune._WindowInterpTime, true);
    SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_MAIN);
    SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, CAMERA_ID_INTERPOLATE);
}

void CameraManager::SwitchViewToVehicle(ZeroObject *pVehicle) {
    if (_CameraMain._pReference) {
        _CameraMain._pReference = nullptr;
        _CameraMain._pReferenceHelmet = nullptr;
    }
    _bAtWindow = false;
    _CameraWindow.Deactivate();
    if (!pVehicle) {
        _CameraVehicle._pVehicle = nullptr;
        return;
    }
    if (pVehicle == _CameraVehicle._pVehicle)
        return;
    CameraDummy from;
    from.CopyBaseClassData(*GetViewedCamera());
    _CameraVehicle.CutToStraightOn(pVehicle, from._WorldMat.posit___);
    const CameraFlyby::TFlyby flyby = CameraFlyby::RecommendFlyby(from._WorldMat, _CameraVehicle._WorldMat,
            g_CameraTune._FlybyVeryCloseDist, g_CameraTune._FlybySectorRadius, g_CameraTune._FlybyCutRadius);
    SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_VEHICLE);
    if (flyby != CameraFlyby::CUT)
        _CameraFlyby.BeginFlyby(&from, &_CameraVehicle, pVehicle, CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, flyby);
}

void CameraManager::CutFlyby() {
    if (IsGameplayFlybyInProgress())
        _CameraFlyby.CutToDestination();
}

void CameraManager::SoldierDeleting(ZeroObject *pSoldier) {
    if (pSoldier && _CameraMain._pReference == pSoldier) {
        _CameraMain._pReference = nullptr;
        _CameraMain._pReferenceHelmet = nullptr;
    }
    if (_CameraMain._pFollowObject == pSoldier) {
        _CameraMain._pFollowObject = nullptr;
        _CameraMain._FollowFactor = 0.0f;
    }
    if (_CameraFlyby._pLookatObject == pSoldier)
        _CameraFlyby._pLookatObject = nullptr;
}

// The highest camera in the stack is the one on screen
void CameraManager::DetermineStackIndex() {
    int i = CAMERA_STACK_INDEX_DEBUG;
    while (i > CAMERA_STACK_INDEX_GAMEPLAY && _CameraStack[i] == CAMERA_ID_NONE)
        i--;
    _StackIndex = static_cast<CameraStackIndex>(i);
}

void CameraManager::Clear() {
    _pCamera[CAMERA_ID_NONE] = &_CameraDummy;
    _pCamera[CAMERA_ID_MAIN] = &_CameraMain;
    _pCamera[CAMERA_ID_WINDOW] = &_CameraWindow;
    _pCamera[CAMERA_ID_PRECISION_FIRE] = &_CameraPrecisionFire;
    _pCamera[CAMERA_ID_VEHICLE] = &_CameraVehicle;
    _pCamera[CAMERA_ID_FLYBY] = &_CameraFlyby;
    _pCamera[CAMERA_ID_INTERPOLATE] = &_CameraInterpolate;
    _pCamera[CAMERA_ID_BLEND] = &_CameraBlend;
    _pCamera[CAMERA_ID_REPLAY_FREE] = &_CameraReplayFree;
    _pCamera[CAMERA_ID_DEBUG_FREE] = &_CameraDebugFree;
    _pCamera[CAMERA_ID_DEBUG_VEHICLE] = &_CameraDebugVehicle;
    _pCamera[CAMERA_ID_ANIMATED] = &_CameraAnimated;
    _pCamera[CAMERA_ID_DEATH] = &_CameraDeath;
    for (CameraID &id : _CameraStack)
        id = CAMERA_ID_NONE;
    _StackIndex = CAMERA_STACK_INDEX_GAMEPLAY;
    _TargetPoint.Set(0.0f, 0.0f, 0.0f);
    _MainPauseAzimuth = 0.0f;
    _VehiclePausePan = 0.0f;
    _bTEMPUseCinematicSpaceParams = true;
    _bTargetPointValid = false;
    _bCheckPauseRestore = false;
    _bAtWindow = false;
    _bPaused = false;
    _bMouseInput = false;
    _CameraQueueCount = 0;
}

bool CameraManager::IsPaused() const {
    return _bPaused;  // inlined
}

CameraID CameraManager::GetStackCameraID(CameraStackIndex Index) const {
    return _CameraStack[Index];
}

CameraStackIndex CameraManager::GetStackIndex() const {
    return _StackIndex;  // inlined
}

CameraID CameraManager::GetViewedCameraID() const {
    return _CameraStack[_StackIndex];
}

Camera *CameraManager::GetViewedCamera() const {
    return _pCamera[GetViewedCameraID()];
}

float CameraManager::GetZoom(CameraID ID) const {
    return GetCamera(ID)->GetZoom();
}

bool CameraManager::IsAtWindow() const {
    return _bAtWindow;  // inlined
}

bool CameraManager::IsGameplayFlybyInProgress() const {
    return _StackIndex == CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION && _CameraFlyby.IsFlybyInProgress();
}

void CameraManager::SetTargetPoint(const ZeroVector3 &Pos, const ZeroVector3 &Dir, float Distance) {
    SetTargetPoint(Pos + Dir * Distance);
}

void CameraManager::SetTargetPoint(const ZeroVector3 &value) {
    _TargetPoint = value;
    _bTargetPointValid = true;
}

void CameraManager::ClearTargetPoint() {
    _TargetPoint.Set(0.0f, 0.0f, 0.0f);
    _bTargetPointValid = false;
}

bool CameraManager::IsTargetPointValid() const {
    return _bTargetPointValid;  // inlined
}

const ZeroVector3 &CameraManager::GetTargetPoint() const {
    return _TargetPoint;  // inlined
}

void CameraManager::SetInputX(float value) {
    _inputX = value;  // inlined
}

void CameraManager::SetInputY(float value) {
    _inputY = value;  // inlined
}

void CameraManager::SetMouseInput(bool value) {
    _bMouseInput = value;  // inlined
}

bool CameraManager::IsMouseInput() const {
    return _bMouseInput;  // inlined
}

CameraManager::CameraManager() {
    Clear();
}

CameraManager::~CameraManager() {}

}  // namespace fswth
