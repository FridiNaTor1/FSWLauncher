#include "fswth/hud/hudstate/HUDStatePrecision.h"

#include "fswth/ai/CAIBreachManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDOrder.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Messages.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

// Is this the corner of a wall the camera can lean around?
static bool IsAtCorner(const ZeroVector3 &pos, CAICell *pCell, ZeroVector3 *&pVert, CAICellEdge *&pEdge, bool &bHigh) {
    CAICellmap::TPosCode code;
    return CAICellmap::Get().GetEdgeDataNearPoint(pos, nullptr, pCell, nullptr, &pVert, nullptr, nullptr, &pEdge,
                   &code, &bHigh, nullptr) &&
            code == CAICellmap::POS_CORNER;
}

// Which shoulder the camera looks over: the one on the open side of the corner the soldier stands at.
static void DetermineShoulder(CCore *pCore, const ZeroVector3 &front) {
    CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
    if (!pAISoldier || (pAISoldier->_FormationPos != 2 && pAISoldier->_FormationPos != 3))
        return;

    const ZeroVector3 feetPos = pAISoldier->GetFeetPos();
    ZeroVector3 pos = static_cast<int>(pAISoldier->_Role) == 3 ? pAISoldier->GetTeam()->GetLeader()->GetFeetPos()
                                                               : feetPos;
    CAICell *pCell = CAICellmap::Get().GetCell(pos, nullptr, 2.0f);
    ZeroVector3 *pVert = nullptr;
    CAICellEdge *pEdge = nullptr;
    bool bHigh = false;
    if (!IsAtCorner(pos, pCell, pVert, pEdge, bHigh)) {
        const ZeroVector3 front2D = front.GetNormalizeXZ();
        const ZeroVector3 side(-front.z * 0.2f, 0.0f, front.x * 0.2f);
        if (!IsAtCorner(pos + side, nullptr, pVert, pEdge, bHigh) &&
                !IsAtCorner(pos - side, nullptr, pVert, pEdge, bHigh) &&
                !IsAtCorner(pos + front2D, nullptr, pVert, pEdge, bHigh))
            return;
    }
    if (!pEdge)
        return;

    ZeroVector3 nearest;
    const ZeroVector3 vert = *pVert;
    ZeroPointRayDistance(vert, feetPos, feetPos + front * 10.0f, nearest);
    if (Distance(nearest, vert) > 5.0f)
        return;
    ZeroVector3 normal = pEdge->GetNormal();
    ZeroVector3 direction(front.x, 0.0f, front.z);
    direction.Normalize();
    if (direction.Dot(normal) < CAITuning::Get().CORNERFIRE_THRESHDOT &&
            CAISoldierFireAction::ComputeAroundCornerTarget(pEdge, bHigh, direction, normal, 100.0f))
        g_CameraManager->_CameraPrecisionFire._bLeftShoulder = !bHigh;
}

static bool CanEnterPrecision() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr) {
        CSoldier *pSoldier = pAISoldier->_pSoldier->GetSoldier();
        if ((pSoldier && pSoldier->_pCarriedBody) || pAISoldier->IsVehicleGunner() ||
                pAISoldier->_pSoldier->IsMoving())
            return false;
        CAITeam *pTeam = pAISoldier->GetTeam();
        if (pTeam && pTeam->FinishingMove())
            return false;
        CWeapon *pWeapon = pAISoldier->GetWeapon();
        if (pWeapon && pWeapon->IsMounted())
            return false;
    }
    return !CHUDCmd::Get().IsBusyIndicatorShowing();
}

void HUDStatePrecision::EnterSuperstate() {
    _bEarlyBailOut = true;
    if (!CanEnterPrecision()) {
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    _bEarlyBailOut = false;

    g_HUDCursorPrecisionFire->Reset();
    g_HUDCursorPrecisionFire->SetDirection(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___);
    CWeapon *pWeapon = HUDUtil::GetCurrentWeapon();
    g_HUDCursorPrecisionFire->SetWeaponType(pWeapon ? pWeapon->_Type : WEAPON_NONE);
    g_HUDCursorPrecisionFire->_RenderDistance = s_PrecisionDistanceSoldier;
    g_HUDCursorPrecisionFire->SetVisible(true);
    g_HUDCursorPrecisionFire->_State = HUD_PRECISION_STATE_WAIT_FOR_SOLDIER;
    HUDOrder::SoldierPrecisionFire(MSoldierPrecisionFire::ENTER);

    const ZeroMatrix &cameraMat = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
    g_CameraManager->_CameraPrecisionFire._bLeftShoulder = false;
    DetermineShoulder(CHUDCmd::Get().GetViewedCore(), cameraMat.front___);
    g_CameraManager->_CameraPrecisionFire.Activate(cameraMat, g_HUDCursorPrecisionFire->GetTargetConeTan());

    if (g_CameraManager->IsGameplayFlybyInProgress())
        g_CameraManager->CutFlyby();
    g_CameraManager->_CameraInterpolate.BeginInterpolation(g_CameraManager->GetViewedCamera(),
            &g_CameraManager->_CameraPrecisionFire, g_CameraTune._PrecisionInterpTime, true);
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, CAMERA_ID_INTERPOLATE);
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_ID_PRECISION_FIRE);
    _bHumanTransparencies = CHuman::GetTransparencies();
    CHuman::SetTransparencies(false);
}

void HUDStatePrecision::ExitSuperstate() {
    if (!_bEarlyBailOut) {
        if (!g_HUDCursorPrecisionFire->IsShooting())
            HUDOrder::SoldierPrecisionFire(MSoldierPrecisionFire::CANCEL);
        g_HUDCursorPrecisionFire->SetVisible(false);
        g_CameraManager->_CameraPrecisionFire.Deactivate();
        g_CameraManager->ClearTargetPoint();
        const ZeroVector3 &front = g_CameraManager->_CameraPrecisionFire._WorldMat.front___;
        g_CameraManager->_CameraMain.CutTo(Zero_atan2(front.z, front.x));
        g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_ID_NONE);
        g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_TRANSITION, CAMERA_ID_NONE);
        CHuman::SetTransparencies(_bHumanTransparencies);
    }
    _bEarlyBailOut = false;
}

void HUDStatePrecision::Update(float dt) {}

HUDStatePrecision::HUDStatePrecision() {
    _bHumanTransparencies = false;
    _bEarlyBailOut = false;
}

HUDStatePrecision::~HUDStatePrecision() {}

HUDSuperstate HUDStatePrecision::GetSuperstate() const {
    return HUD_SUPERSTATE_PRECISION;
}

void HUDStatePrecision::Enter() {}

void HUDStatePrecision::Exit() {}

CRC HUDStatePrecision::GetStateName() {
    return CRC("HUDStatePrecision");
}

}  // namespace fswth
