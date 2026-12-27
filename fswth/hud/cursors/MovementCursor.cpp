#include "fswth/hud/cursors/MovementCursor.h"

#include <algorithm>

#include "engine/once.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAISoldierActivateObject.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/CursorUtil.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"
#include "fswth/hud/hud_indicators/HUDFormationIndicator.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDFloodFill.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/hud/hudstate/HUDStateTeamMovementCursor.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateTalkBubble.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

static const float WIDESCREEN_ICON_TWEAK = 0.18f;

float g_HACK_MAX_TARGET_DIST = 15.0f;
ZeroPoint<int> g_HACKLastMousePos;
CMovementCursor::CIconInfo CMovementCursor::s_IconInfo[20] = {
        {"Move/Terrain", "[n/a]", ""}, {"Move/Wall", "Breach Wall", ""}, {"Move/Corner", "[n/a]", ""},
        {"Move/Door", "Breach Door", ""}, {"Move/Window", "[n/a]", ""}, {"Move/Cover", "[n/a]", ""},
        {"Move/Stairs", "Follow Stairs", ""}, {"Move/Wall", "Breach Wall", ""}, {"", "", ""}, {"", "", ""}, {"", "",
                ""},
        {"", "", ""}, {"", "", ""}, {"", "", ""}, {"", "", ""}, {"", "", ""}, {"", "", ""}, {"", "", ""}, {"", "", ""},
        {"", "", ""},
};
local_players::PerPlayer<bool> g_bOpenCursorAtSoldier;
local_players::PerPlayer<bool> g_bCursorWaitUntilDownReleased;
struct CursorTypes {
    TCursorType nearBody = MOVEMENT_CURSOR_TYPE;
    TCursorType shown = MOVEMENT_CURSOR_TYPE;
};
static local_players::PerPlayer<CursorTypes> s_CursorTypes;
static ZeroMaterial *s_pMaterial;
static CRC SPAWN_NODE_SCORE_ZONE("GameObject.ScoreZone");
static CRC SPAWN_NODE_DESPAWN("GameObject.DespawnNode");

static ZeroMaterial *GetMaterial() {
    if (!s_pMaterial)
        s_pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC(), AttribData(0x9f4u), 0, nullptr, 0));
    return s_pMaterial;
}

// The first move after it was let go: from where it is, or from the soldier if it is out of the picture
static bool TakeUpAgain(CMovementCursor &cursor) {
    if ((s_UIOpt & LSTICK_CURSOR_RESET_UIOPT) && cursor._Offscreen != CMovementCursor::ONSCREEN) {
        if (cursor._bFormOrientState) {
            cursor._bFormOrientState = false;
            cursor._bUseFormOrient = false;
        }
        CHUDCmd::Get().ClearFlag(CHUDCmd::FORM_ORIENT);
        cursor.SetActiveState(CMovementCursor::INACTIVE_ACTST);
    }
    if (cursor._State != CMovementCursor::MOVEMENT_ACTST)
        cursor.SetActiveState(CMovementCursor::MOVEMENT_ACTST);
    return !cursor._bFormOrientState;
}

// Puts the cursor on the ground at pos if it is allowed there and somebody sees it
static bool TryPosition(CMovementCursor &cursor, ZeroVector3 pos, ZeroVector3 normal) {
    CAICellmap &map = CAICellmap::Get();
    CAICell *pCell = map.GetCell(pos, nullptr, 2.0f);
    if (!pCell || !pCell->IsCursorOK())
        return false;
    ZeroVector3 free;
    ZeroList<ZeroVector3> list;
    if (map.FreeCircleFromClosedEdges(pos, 0.5f, free, pCell, &list, true, CHUDCmd::Get()._pViewedCore, true))
        pos = free;
    if (!CPhysicsManager::Get().TraceLineNoDyn(ZeroVector3(pos.x, pos.y + 1.5f, pos.z),
                ZeroVector3(pos.x, pos.y - 1.5f, pos.z), &pos, &normal, false))
        return false;
    pCell = map.GetCell(pos, nullptr, 2.0f);
    if (!pCell || !pCell->IsCursorOK() || !cursor.IsVisibleFromAnySoldier(pos, pos.y) ||
            !cursor.IsWithinConstraints(pos))
        return false;
    cursor._PresentLocationData._WorldPos = pos;
    cursor._PresentLocationData._Normal = normal;
    cursor._PresentLocationData._pCell = pCell;
    cursor._LastVisiblePos = pos;
    cursor.UpdateLogicalPosition();
    return true;
}

// Where stairs were pointed at: their end that is nearest to the camera, half a metre off them
static bool LeaveStairs(const CMovementCursor &cursor, ZeroVector3 &pos, ZeroVector3 &normal, CAICell *&pCell) {
    const ZeroVector3 eye(cursor._CamMat.posit___);
    CAICellEdge *pNearest = nullptr;
    float nearest = 1e10f;
    for (int i = 0; i < pCell->GetEdgeCount(); i++) {
        CAICellEdge *pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
        if (!pEdge || !pEdge->GetOtherCell() || pEdge->GetOtherIndex() == 0xff)
            continue;
        CAICellEdge *pOther = pEdge->GetOtherCell()->GetEdge(pEdge->GetOtherIndex());
        if (!pOther || !pOther->IsStairs())
            continue;
        for (const ZeroVector3 &end : {pEdge->GetV1(), pEdge->GetV2()}) {
            const float distance = (end - eye).GetLengthSq();
            if (distance < nearest) {
                nearest = distance;
                pNearest = pEdge;
            }
        }
    }
    if (!pNearest)
        return false;
    const ZeroVector3 along = pNearest->GetV2() - pNearest->GetV1(), unit = along.GetNormalize();
    pos = pNearest->GetV1() + along * 0.5f + ZeroVector3(-unit.z, unit.y, unit.x) * 0.5f;
    pos.y = pNearest->GetOtherCell()->GetPlane();
    if (!CPhysicsManager::Get().TraceLineNoDyn(ZeroVector3(pos.x, pos.y + 1.5f, pos.z),
                ZeroVector3(pos.x, pos.y - 1.5f, pos.z), &pos, &normal, false))
        return false;
    pCell = CAICellmap::Get().GetCell(pos, nullptr, 2.0f);
    return pCell != nullptr;
}

// As in the PC version: onto the ground below what the pointer shows. A place the cursor may not have leaves it where
// it is, and one without cells draws it nearer.
static void PutAtPointer(CMovementCursor &cursor) {
    ZeroVector3 from, way;
    mission_mouse::GetPointerRay(from, way);
    const float length = (cursor._Mode == CMovementCursor::MODE_TARGET ? 15.0f : s_MaxCursorDist) + 5.0f;
    CHavokUtils::CCastResult result(3);
    if (!CHavokUtils::CastRay(from, from + way * length, result, HK_LAYER_RAYCAST_DEFAULT, 0))
        return;
    const ZeroVector3 before = result._kPoint - way * 0.5f;
    if (!CHavokUtils::CastRay(before, before - ZeroVector3(0.0f, 5.0f, 0.0f), result, HK_LAYER_RAYCAST_DEFAULT, 0))
        return;
    ZeroVector3 pos = result._kPoint, normal = result._kNormal;
    CAICellmap &map = CAICellmap::Get();
    CAICell *pCell = map.GetCell(pos, nullptr, 2.0f);
    if (!pCell) {
        cursor.AttemptMoveTo(pos);
        return;
    }
    if (!pCell->IsCursorOK() || (pCell->IsStairs() && !LeaveStairs(cursor, pos, normal, pCell)))
        return;
    ZeroVector3 free;
    ZeroList<ZeroVector3> list;
    if (map.FreeCircleFromClosedEdges(pos, 0.5f, free, pCell, &list, true, CHUDCmd::Get()._pViewedCore, true))
        pos = free;
    if (!CPhysicsManager::Get().TraceLineNoDyn(ZeroVector3(pos.x, pos.y + 1.5f, pos.z),
                ZeroVector3(pos.x, pos.y - 1.5f, pos.z), &pos, &normal, false))
        return;
    pCell = map.GetCell(pos, nullptr, 2.0f);
    if (!pCell)
        return;
    if (!pCell->IsCursorOK()) {
        cursor.AttemptMoveTo(pos);
        return;
    }
    cursor._PresentLocationData._WorldPos = pos;
    cursor._PresentLocationData._Normal = normal;
    cursor._PresentLocationData._pCell = pCell;
    cursor._LastVisiblePos = pos;
}

static CAISoldier *GetViewedSoldier() {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

// The team or half of a team that the cursor is there for
static CAITeam *GetCursorTeam() {
    const HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    CAITeam *pTeam = CAIManager::Get()._teamHandleManager.FindAITeam(state._TeamSel);
    if (pTeam && state._BuddyTeamSel != BUDDY_TEAM_NONE)
        pTeam = pTeam->_pBuddyTeams[state._BuddyTeamSel];
    return pTeam;
}

// Again where something hides it, in the background colour and not over what stands before it already
static void BeginHidden(ZeroVideo *pVideo) {
    pVideo->OverrideState(ZERO_RENDERSTATE_ZFUNC, 0x204);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILENABLE, 1);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILFUNC, 0x202);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILREF, 0);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILMASK, CSceneManager::Get()._nFigureMask);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILPASS, 0x1e00);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILFAIL, 0x1e00);
    pVideo->OverrideState(ZERO_RENDERSTATE_STENCILZFAIL, 0x1e00);
}

static void EndHidden(ZeroVideo *pVideo) {
    for (ZeroRenderStateType state : {ZERO_RENDERSTATE_STENCILZFAIL, ZERO_RENDERSTATE_STENCILFAIL,
            ZERO_RENDERSTATE_STENCILPASS, ZERO_RENDERSTATE_STENCILMASK,
                 ZERO_RENDERSTATE_STENCILREF, ZERO_RENDERSTATE_STENCILFUNC, ZERO_RENDERSTATE_STENCILENABLE,
                 ZERO_RENDERSTATE_ZFUNC})
        pVideo->ClearOverride(state);
}

static void UpdateTargetList(CMovementCursor &cursor) {
    if (cursor._bTargetListValid)
        return;
    cursor._TargetList.RemoveAll();
    CAIManager::Get().GetHumanTargetList(cursor._TargetList);
    cursor._bTargetListValid = true;
}

// The soldier stands where he sees it and the point lies where it is used
static bool IsUsable(const CMovementCursor::CUseObject &object, const ZeroVector3 &vPos, CAIActor *pActor) {
    if (object._pActivateArea)
        return object._pActivateArea->PointInside(vPos, nullptr) &&
                (!object._pViewArea || object._pViewArea->PointInside(pActor->GetWorldPos(), nullptr));
    return (pActor->GetWorldPos() - object._vCenter).GetLength() <= object._fViewRadius &&
            (vPos - object._vCenter).GetLength() <= object._fObjectRadius;
}

// The same, for one who may use it and on the same floor
static bool IsOffered(const CMovementCursor::CUseObject &object, const ZeroVector3 &vPos, CAIActor *pActor) {
    // (the original asks the object first: whether a place for explosives is free goes through all men and messages)
    return IsUsable(object, vPos, pActor) && object._pUseObject->CanUseObject(pActor->_pCore) &&
            (!object._pActivateArea || object._pActivateArea->GetHeightDiff(vPos) <= 2.0f);
}

// He walks there first
static void QueueUse(CAIActor *pActor, const ZeroVector3 &vPos, CBaseObject *pObject) {
    CAISoldier *pSoldier = pActor->GetSoldierPtr();
    pSoldier->KillActions(true, nullptr, true, false, static_cast<TActionEndReason>(1));
    CAISoldierActivateObjectSetup setup(pSoldier, vPos, pObject);
    CAIActionHandle handle = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierActivateObject *>(nullptr),
            &setup);
    pSoldier->QueueAction(handle, AQT_DEFAULT, nullptr, false);
}

static void ReportDespawn(CAIActor *pActor) {
    CAIManager::Get().SendVO(VOMACROEVENT_DESPAWNED, ZeroVector3(0.0f, 0.0f, 0.0f), CAITeamHandle(), pActor->_pCore);
}

static int FindTrigger(CBoxTrigger *const *ppTriggers, int count, const CBoxTrigger *pBox) {
    for (int i = 0; i < count; i++)
        if (ppTriggers[i] == pBox)
            return i;
    return -1;
}

static int FindTriggerAt(CBoxTrigger *const *ppTriggers, int count, const ZeroVector3 &pos, CAIActor *pActor) {
    for (int i = 0; i < count; i++)
        if (ppTriggers[i]->PointInside(pos, pActor))
            return i;
    return -1;
}

static void SetMark(CUIAnimMesh &mesh, const ZeroVector3 &pos, ZeroColor color) {
    mesh.SetColor(ZeroColorValue(color));
    mesh._Stretch = ZeroVector3(s_LiveMarkWidth * 0.5f, s_LiveMarkHeight, s_LiveMarkWidth * 0.5f);
    mesh.SetPos(pos);
}

CMovementCursor::CMovementCursor()
    : _CamMat(GetIdentityMatrix()), _ProjMat(GetIdentityMatrix()), _pRenderCam(nullptr), _Front2D(1.0f, 0.0f, 0.0f),
      _Right2D(0.0f, 0.0f, 1.0f), _bFormOrientState(false), _bUseFormOrient(false), _FormOrient(0.0f, 0.0f, 0.0f),
      _Mode(MODE_MOVEMENT), _TeamAlpha(), _pMeshTargetYes(nullptr), _pMeshTargetNo(nullptr), _pMeshExitYes(nullptr),
      _pMeshExitNo(nullptr), _pMeshTempNoGo(nullptr), _pMeshPermNoGo(nullptr), _pMeshMove(nullptr),
      _DestinationMarkerSequence(0), _bBreachable(false), _pCurrEdge(nullptr),
      _PrevCSDType(HUD_CSD_TYPE_NONE) {
    _Trails.SetDecayFactor(6.0f);
    Clear();
    BuildLiveMarkerCircle();
}

CMovementCursor::~CMovementCursor() {}

void CMovementCursor::BuildLiveMarkerCircle() {
    for (int i = 0; i < 13; i++) {
        const float angle = static_cast<float>(i) * 0.5235988f;
        _LiveMarkerCircle[i] = ZeroVector3(Zero_cos(angle), 0.0f, Zero_sin(angle));
    }
}

void CMovementCursor::SetActiveState(CMovementCursor::TActiveState NewActiveState, ZeroVector3 InitialPos) {
    if (NewActiveState == _State)
        return;
    if (_State == INACTIVE_ACTST) {
        _CursorType = MOVEMENT_CURSOR_TYPE;
        _Mesh._Scale = 1.0f;
        _Mesh._ScaleTarget = 1.0f;
        _Trails.ClearTrails();
        ChooseInitialPosition(InitialPos, *g_bOpenCursorAtSoldier);
        _Mesh.SetPos(_PresentLocationData._WorldPos);
    }
    _State = NewActiveState;
    if (NewActiveState == INACTIVE_ACTST) {
        _Mesh._ScaleSpeed = s_CursorFadeOutSpeed;
        _Mesh._ScaleTarget = 0.0f;
        _Mesh._AlphaTarget = 0.0f;
        _bFormOrientState = false;
    } else {
        _Mesh._ScaleSpeed = s_CursorFadeInSpeed;
        _Mesh._ScaleTarget = 1.0f;
        _Mesh._AlphaTarget = s_CursorInactiveAlpha;
        if (NewActiveState == MOVEMENT_ACTST) {
            if (_Offscreen != ONSCREEN) {
                _Mesh.SetAlpha(0.0f);
                _Trails.ClearTrails();
            }
            _Mesh._AlphaTarget = 1.0f;
        }
    }
    _Mesh._AlphaFadeSpeed = _Mesh._AlphaTarget > _Mesh._Alpha ? s_CursorFadeInSpeed : s_CursorFadeOutSpeed;

    CUIAnimMesh &icon = _MeshIcon[_CursorType];
    if (_State == INACTIVE_ACTST) {
        icon._AlphaTarget = 0.0f;
        icon._ScaleTarget = 0.0f;
        return;
    }
    icon._AlphaTarget = _State == MOVEMENT_ACTST ? 1.0f : s_CursorInactiveAlpha;
    icon._ScaleTarget = s_MeshIconSize;
    if (IsAnyCASEVACType()) {
        if (_State != MOVEMENT_ACTST)
            icon._AlphaTarget = (s_CursorInactiveAlpha - 1.0f) * 0.5f + 1.0f;
        icon._ScaleTarget *= 0.5f;
    }
}

void CMovementCursor::SetMode(CMovementCursor::TCursorMode mode) {
    _Mode = mode;
}

void CMovementCursor::UpdateLogicalPosition() {
    _PresentLocationData._LogicalPos = _PresentLocationData._WorldPos;
}

ZeroVector3 CMovementCursor::GetPosition() {
    return _PresentLocationData._LogicalPos;
}

bool CMovementCursor::IsAtValidPos() {
    return _bAtValidPos;
}

CMovementCursor::CPortalInfo CMovementCursor::GetPortalInfo() {
    CPortalInfo info;
    info._bIsPortal = _CursorType == BREACH_DOOR_CURSOR_TYPE;
    info._pEdge = info._bIsPortal ? _pCurrEdge : nullptr;
    return info;
}

void CMovementCursor::HandleAxes(float x, float y, float dt) {
    HandleStickAxes(x, y, dt);
}

void CMovementCursor::HandleMouseAxes(float x, float y, float dt) {
    if (_State == RELEASABLE_ACTST && (x != 0.0f || y != 0.0f))
        TakeUpAgain(*this);
    if (_State != MOVEMENT_ACTST)
        x = y = 0.0f;
    _XInput = x * 1.5f;
    _YInput = y * 1.5f;
}

void CMovementCursor::HandleStickAxes(float x, float y, float dt) {
    const bool bMoved = std::fabs(x) > 0.5f || std::fabs(y) > 0.5f;
    bool bMove = false;
    if (_State == RELEASABLE_ACTST) {
        if (bMoved) {
            bMove = TakeUpAgain(*this);
            if (!bMove)
                HandleFormOrient(x, y);
        }
    } else if (_State == MOVEMENT_ACTST) {
        if (_bFormOrientState) {
            HandleFormOrient(x, y);
        } else {
            if (*g_bCursorWaitUntilDownReleased) {
                if (y > -0.5f)
                    *g_bCursorWaitUntilDownReleased = false;
                return;
            }
            bMove = true;
        }
    }
    _XInput = bMove ? x : 0.0f;
    _YInput = bMove ? y : 0.0f;
}

void CMovementCursor::SetLiveMarkers(const ZeroVector3 *Positions, int ArrayLen, const int *Roles) {
    if (ArrayLen <= 0)
        return;
    ArrayLen = std::min<int>(ArrayLen, CLiveMarker::MAX_MARKERS);
    g_HUDContextSensitiveDisplay->_HUDFormationIndicator.SetLiveMarkers(Positions, ArrayLen, Roles);
    _CurrentLiveMarker._NumMarkers = static_cast<unsigned char>(ArrayLen);
    for (int i = 0; i < ArrayLen; i++) {
        ZeroVector3 &pos = _CurrentLiveMarker._Pos[i], normal;
        pos = Positions[i];
        CursorUtil::FindGround(pos, 1.5f, 2.5f, pos, normal);
        _CurrentLiveMarker._Role[i] = i == ArrayLen - 1 ? CAISoldier::ROLE_TEAMLEADER : 0;
    }
}

void CMovementCursor::Init() {
    _pMeshMove = LoadMesh(nullptr, CRC("cursor_amber"), false);
    _pMeshExitYes = LoadMesh(nullptr, CRC("UI_endLevel_yes"), false);
    _pMeshExitNo = LoadMesh(nullptr, CRC("UI_endLevel_no"), false);
    _pMeshTempNoGo = LoadMesh(nullptr, CRC("UI_level_no_go"), false);
    _pMeshPermNoGo = LoadMesh(nullptr, CRC("UI_endLevel_no"), false);
    _LiveMark.Load(CRC("cursor_yellow"));
    _TLLiveMark.Load(CRC("cursor_red"));
    _Mesh.SetRotation(ZeroVector3(0.0f, 1.0f, 0.0f), s_CursorRotSpeed);
    _Mesh.SetAlpha(0.0f);
    _Trails.ClearTrails();
    _pFont = CUIFont::GetFont(CRC("CONSOLE"));
    for (int i = 1; i < NUM_CURSOR_TYPES; i++) {
        const char *pFile = s_IconInfo[i]._MeshIconFile;
        if (!*pFile)
            continue;
        CUIAnimMesh &icon = _MeshIcon[i];
        icon.Load(CRC(pFile));
        icon._Scale = 0.0f;
        icon._ScaleTarget = 0.0f;
        icon.SetAlpha(0.0f);
        if (ZeroVideo::GetVideo()->_pCamera->GetAspectRatio() > 1.5f)
            icon._Stretch = ZeroVector3(0.85f, 1.1333333f, 0.85f);
    }
    _bTargetListValid = false;
    if (!local_players::Current())
        _bThirdAssetCanSecure = false;
    _PrevCSDType = HUD_CSD_TYPE_NONE;
}

void CMovementCursor::Clear() {
    const ZeroVector3 zero(0.0f, 0.0f, 0.0f);
    _PresentLocationData._WorldPos = _PresentLocationData._LogicalPos = zero;
    _PresentLocationData._Normal = ZeroVector3(0.0f, 1.0f, 0.0f);
    _PresentLocationData._pCell = nullptr;
    _LastVisiblePos = zero;
    _IconAlpha = 0;
    _CursorAlpha = 0;
    _State = INACTIVE_ACTST;
    _CursorType = MOVEMENT_CURSOR_TYPE;
    _OldCursorType = MOVEMENT_CURSOR_TYPE;
    _bAtValidPos = false;
    _IconOffset = zero;
    _XInput = 0.0f;
    _YInput = 0.0f;
    _pFont = nullptr;
    _Offscreen = ONSCREEN;
    _bTargetListValid = false;
    _pDeadOrInjured = nullptr;
    _pInteract = nullptr;
    _CamZoom = 1.0f;
    _pCASEVAC = nullptr;
    _axisInputX = 0.0f;
    _axisInputY = 0.0f;
    if (!local_players::Current())
        ClearShared();
}

void CMovementCursor::ClearShared() {
    _bLevelComplete = false;
    _InteractionCount = 0;
    for (CBoxTrigger *&pTrigger : _pConstraintTriggers)
        pTrigger = nullptr;
    _ConstraintCount = 0;
    _ExitCount = 0;
    _TempNoGoCount = 0;
    _PermNoGoCount = 0;
    _CinemaTriggerCount = 0;
    _TargetCount = 0;
    _bEnableSecure = true;
    _pSecurableSoldier = nullptr;
}

void CMovementCursor::Destroy() {
    for (ZeroObject **ppMesh : {&_pMeshMove, &_pMeshExitYes, &_pMeshExitNo, &_pMeshTempNoGo, &_pMeshPermNoGo}) {
        if (*ppMesh)
            (*ppMesh)->Release();
        *ppMesh = nullptr;
    }
    _Mesh._pMesh = nullptr;  // one of those above
    _LiveMark.CleanUp();
    _TLLiveMark.CleanUp();
    for (int i = 1; i < NUM_CURSOR_TYPES; i++)
        if (*s_IconInfo[i]._MeshIconFile)
            _MeshIcon[i].CleanUp();
    _TargetList.RemoveAll();
    if (!local_players::Current())
        _UseObjects.RemoveAll();
    if (s_pMaterial)
        s_pMaterial->Release();
    s_pMaterial = nullptr;
    Clear();
}

bool CMovementCursor::UpdateCameraInfo() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    _pRenderCam = pVideo->_pCamera;
    if (!_pRenderCam)
        return false;
    _CamMat = _pRenderCam->_WorldMtx;
    _ProjMat = _pRenderCam->GetProjMatrix();
    _CamZoom = g_CameraManager->GetViewedCamera()->_Zoom;
    return CursorUtil::GetUnitXZ(_CamMat.front___, _Front2D) && CursorUtil::GetUnitXZ(_CamMat.right___, _Right2D);
}

bool CMovementCursor::ProjectToScreen(ZeroVector3 WorldVec, ZeroVector3 &Dest) {
    if (_ProjMat.right___.x < 0.001f || _ProjMat.up___.y < 0.001f)
        return false;
    const ZeroVector3 way = WorldVec - ZeroVector3(_CamMat.posit___);
    const float depth = way.Dot(ZeroVector3(_CamMat.front___));
    if (depth < 0.01f)
        return false;
    Dest = ZeroVector3(way.Dot(ZeroVector3(_CamMat.right___)) / depth * _ProjMat.right___.x,
            way.Dot(ZeroVector3(_CamMat.up___)) / depth * _ProjMat.up___.y, 1.0f);
    return true;
}

// Zoomed in: where the camera looks. Else a bit ahead of the soldier, and at his feet if that is no place for it.
bool CMovementCursor::ChooseInitialPosition(ZeroVector3 InitialPos, bool bSoldierPos) {
    ZeroVector3 pos, normal;
    if (!bSoldierPos) {
        const ZeroMatrix &camera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
        const ZeroVector3 front(camera.front___), eye(camera.posit___);
        const bool bZoom = g_CameraManager->_CameraMain._bZoom;
        if (bZoom || g_CameraManager->IsMouseInput()) {
            CHavokUtils::CCastResult result(3);
            if (CHavokUtils::CastRay(eye, eye + front * (s_MaxCursorDist + 5.0f), result, HK_LAYER_RAYCAST_DEFAULT,
                    0)) {
                const ZeroVector3 before = result._kPoint - front.GetNormalize() * 0.5f;
                if (CHavokUtils::CastRay(before, before - ZeroVector3(0.0f, 5.0f, 0.0f), result,
                        HK_LAYER_RAYCAST_DEFAULT, 0) &&
                        TryPosition(*this, result._kPoint, result._kNormal))
                    return true;
            }
        }
        const ZeroVector3 ahead =
                InitialPos + front.GetNormalizeXZ() * (bZoom ? s_CursorZoomForwardDist : s_CursorForwardDist);
        if (CursorUtil::FindGround(ahead, 0.5f, 3.0f, pos, normal) && TryPosition(*this, pos, normal))
            return true;
    }
    if (!CursorUtil::FindGround(InitialPos, 0.5f, 3.0f, _PresentLocationData._WorldPos, _PresentLocationData._Normal))
        return false;
    _PresentLocationData._pCell = CAICellmap::Get().GetCell(_PresentLocationData._WorldPos, nullptr, 2.0f);
    if (!_PresentLocationData._pCell)
        return false;
    _LastVisiblePos = _PresentLocationData._WorldPos;
    UpdateLogicalPosition();
    return true;
}

void CMovementCursor::DetermineCursorType() {
    if (_Mode == MODE_TARGET) {
        _CursorType = MOVEMENT_CURSOR_TYPE;
        _pCurrEdge = nullptr;
    } else {
        DetermineEnviron();
        DetermineDeadOrInjured();
        DetermineInteraction();
    }
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (CAISoldier *pSoldier = GetViewedSoldier())
        if (pSoldier->_pVehicle && pSoldier->_pSoldier->_pCurrentWeapon &&
                pSoldier->_pSoldier->_pCurrentWeapon->IsMounted()) {
            _CursorType = MOVEMENT_CURSOR_TYPE;
            _pCurrEdge = nullptr;
            _pDeadOrInjured = nullptr;
        }
    _bAtValidPos = _PresentLocationData._pCell != nullptr;

    HUDCSDType type = HUD_CSD_TYPE_NONE;
    if (_State != INACTIVE_ACTST) {
        switch (_CursorType == AID_CURSOR_TYPE ? s_CursorTypes->nearBody : _CursorType) {
        case CORNER_CURSOR_TYPE: type = HUD_CSD_TYPE_CORNER; break;
        case WINDOW_CURSOR_TYPE: type = HUD_CSD_TYPE_WINDOW; break;
        case COVER_CURSOR_TYPE: type = HUD_CSD_TYPE_COVER; break;
        case STAIRS_CURSOR_TYPE: type = HUD_CSD_TYPE_STAIRS; break;
        case TEMP_NO_GO_CURSOR_TYPE: type = HUD_CSD_TYPE_NO_GO_TEMP; break;
        case PERM_NO_GO_CURSOR_TYPE: type = HUD_CSD_TYPE_NO_GO_PERM; break;
        default: break;
        }
    } else {
        bool bBodyToo = true;  // a body here is more important
        CBaseObject *pObject = nullptr;
        if (GetHighestPriorityUseObjectDescriptionKey(&pObject) != CRC()) {
            type = HUD_CSD_TYPE_SPECIAL_ACTION;
            if (pObject && pViewed && pViewed->_eType == CCore::CT_SOLDIER) {
                bBodyToo = pObject->_objectType < CBaseObject::FLAG_STAND;
                switch (pObject->_objectType) {
                case CBaseObject::CAP_SPAWN: {
                    type = HUD_CSD_TYPE_CAPTURE_SPAWN;
                    pObject->CanUseObject(pViewed);
                    const CRC key = pObject->GetDescriptionKey();
                    if (key == SPAWN_NODE_SCORE_ZONE)
                        type = HUD_CSD_TYPE_CAPTURE;
                    else if (key == SPAWN_NODE_DESPAWN)
                        type = HUD_CSD_TYPE_DESPAWN;
                    break;
                }
                case CBaseObject::EMPLACED_WEAP: type = HUD_CSD_TYPE_EMPLACED_WEAPON; break;
                case CBaseObject::FLAG_STAND:
                case CBaseObject::FLAG: type = HUD_CSD_TYPE_CAPTURE; break;
                case CBaseObject::EXPLOSIVE_TARGET: type = HUD_CSD_TYPE_DEMOLITION_TARGET; break;
                case CBaseObject::EXPLOSIVE: type = HUD_CSD_TYPE_ACQUIRE_EXPLOSIVES; break;
                default: break;
                }
            }
        }
        if (bBodyToo && _CursorType == AID_CURSOR_TYPE) {
            type = HUD_CSD_TYPE_BODY;
        } else if (type != HUD_CSD_TYPE_DEMOLITION_TARGET) {
            if (_CursorType == CASEVAC_CURSOR_TYPE)
                type = HUD_CSD_TYPE_CASEVAC_HEAL;
            else if (_CursorType == AMMO_CURSOR_TYPE)
                type = HUD_CSD_TYPE_CASEVAC_AMMO;
            else if (_CursorType == CASEVAC_AMMO_CURSOR_TYPE)
                type = HUD_CSD_TYPE_CASEVAC_HEAL_AMMO;
        }
    }
    g_HUDContextSensitiveDisplay->SetType(type == _PrevCSDType ? type : HUD_CSD_TYPE_NONE);
    _PrevCSDType = type;
}

bool CMovementCursor::IsCurrentlyOverExitBox() {
    return IsLevelExit(_PresentLocationData._WorldPos) && _bLevelComplete;
}

// Of the mesh, with each picture: a copy where it is; its new place, from the next step on; and it never shrinks
void CMovementCursor::LeaveMark() {
    _Trails.RecordTrail(_Mesh._Mat, _Mesh._Alpha);
    if (_State == MOVEMENT_ACTST)
        _Mesh.SetPos(_PresentLocationData._WorldPos);
    _Mesh._Scale = 1.0f;
    _Mesh._ScaleTarget = 1.0f;
}

static void SubmitHeld(CUIAnimMesh &mesh, ZeroCamera *pCam) {
    const late_camera::HeldCursor held;
    mesh.Submit(pCam);
}

void CMovementCursor::Submit(ZeroCamera *pCam) {
    if (!pCam)
        return;
    UpdateCameraInfo();
    if (_Mode == MODE_MOVEMENT && (_State != INACTIVE_ACTST || _IconAlpha || _CursorAlpha)) {
        const int steps = static_cast<int>(_fFadeTime * 30.0f);
        _fFadeTime -= static_cast<float>(steps) / 30.0f;
        const int alpha = _CursorAlpha + steps * (_State == INACTIVE_ACTST ? -s_FadeOutSpeed : s_FadeInSpeed);
        const bool bFull = (_State == MOVEMENT_ACTST || _State == INACTIVE_ACTST) && _bAtValidPos;
        _CursorAlpha = static_cast<unsigned char>(std::clamp(alpha, 0, bFull ? 255 : 128));
        if (_bAtValidPos)
            SubmitLiveMarker(pCam, _CurrentLiveMarker, false);
    }
    const ZeroVector3 pos = _State == MOVEMENT_ACTST ? _PresentLocationData._WorldPos : _Mesh._Pos;
    if (_State == MOVEMENT_ACTST)
        late_camera::HoldCursor(pos, _PresentLocationData._Normal);
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (CAIActor *pActor = _Mode == MODE_MOVEMENT && pViewed ? pViewed->_pActor : nullptr) {
        if (IsLevelExit(pos)) {
            _Mesh._pMesh = _bLevelComplete ? _pMeshExitYes : _pMeshExitNo;
            _Mesh.SetColor(ZeroColorValue(_bLevelComplete ? s_ExitYesColor : s_ExitNoColor));
        } else if (_CursorType != AID_CURSOR_TYPE && IsTempNoGo(pos, pActor)) {
            _Mesh._pMesh = _pMeshTempNoGo;
            _Mesh.SetColor(ZeroColorValue(s_TempNoGoColor));
        } else if (_CursorType != AID_CURSOR_TYPE && IsPermNoGo(pos, pActor)) {
            _Mesh._pMesh = _pMeshPermNoGo;
            _Mesh.SetColor(ZeroColorValue(s_PermNoGoColor));
        } else {
            const bool bSpecial = IsInManualTrigger(pos, pActor) || IsNearUseObject(pos, pActor);
            _Mesh._pMesh = _pMeshMove;
            _Mesh.SetColor(bSpecial ? ZeroColorValue(0.11764707f, 0.11764707f, 1.0f, 0.5019608f)
                                    : ZeroColorValue(s_CursorMeshFgColor));
            _Procedural._Mat = _Mesh._Mat;
            _Procedural.SetAlpha(_Mesh._Alpha);
            const late_camera::HeldCursor held;
            _Procedural.Submit(pCam);
        }
    }
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    SubmitHeld(_Mesh, pCam);
    _Trails.Submit(pCam, _Mesh);
    BeginHidden(pVideo);
    _Mesh.SetColor(ZeroColorValue(s_CursorMeshBgColor));
    SubmitHeld(_Mesh, pCam);
    EndHidden(pVideo);
    LeaveMark();

    // Where the teams that are on their way go to
    if (_Mode != MODE_MOVEMENT)
        return;
    for (CLiveMarker &marker : _DestinationMarkers) {
        if (!marker._NumMarkers)
            continue;
        CAITeam *pTeam = CAIManager::Get()._teamHandleManager.FindAITeam(marker._TeamHandle);
        if (pTeam && pTeam->_pHUDTeamData && pTeam->_pHUDTeamData->IsFlag(HUD_TEAM_FLAG_EN_ROUTE)) {
            SubmitLiveMarker(pCam, marker, true);
        } else {
            marker._TeamHandle = CAITeamHandle();
            marker._NumMarkers = 0;
        }
    }
}

// In a room: marks at its windows and doors
void CMovementCursor::SubmitExtraIndoorVisuals(ZeroCamera *pCam, bool bShowMesh) {
    const ZeroVector3 pos = _PresentLocationData._LogicalPos;
    for (auto *pRoom = CAIRoomManager::Get()._Rooms.GetFirst(); pRoom; pRoom = pRoom->GetNext()) {
        const auto *pCell = pRoom->info._Cells.GetFirst();
        while (pCell && pCell->info != _PresentLocationData._pCell)
            pCell = pCell->GetNext();
        if (!pCell)
            continue;
        for (const ZeroList<CAICellEdge *> *pList : {&pRoom->info._Windows, &pRoom->info._Portals})
            for (auto *pEdge = pList->GetFirst(); pEdge; pEdge = pEdge->GetNext()) {
                ZeroVector3 places[3];
                const int count = GetSnapPos(pEdge->info, places, 3);
                for (int i = 0; i < count; i++) {
                    const float dx = places[i].x - pos.x, dz = places[i].z - pos.z;
                    const bool bHere = dx * dx + dz * dz < 0.0001f;
                    SetMark(_LiveMark, places[i], bHere ? ZeroColor(255, 255, 255, 220) : ZeroColor(200, 200, 200,
                            180));
                    _LiveMark.SetRotation(ZeroVector3(0.0f, 1.0f, 0.0f), 0.0f);
                    _LiveMark._Angle = ZeroTime::GetVisTime()._fCurrentTime * (bHere ? 13.0f : 0.5f);
                    _LiveMark.Update(0.0f);
                    _LiveMark.Submit(pCam);
                }
            }
        _LiveMark._Angle = 0.0f;
        return;
    }
}

// None of the icons has a mesh, so this draws nothing
void CMovementCursor::SubmitCameraRelative(ZeroCamera *pCam) {
    const float flash = GetHUDAlpha(HUD_FLASH_ICON);
    for (int i = 1; i < NUM_CURSOR_TYPES; i++) {
        CUIAnimMesh &icon = _MeshIcon[i];
        const float alpha = icon._Alpha;
        icon._Alpha = std::clamp(alpha * flash, 0.0f, 1.0f);
        icon.Submit(pCam);
        icon._Alpha = std::clamp(alpha, 0.0f, 1.0f);
    }
}

void CMovementCursor::AddLiveMarkerCircle(ZeroVertexRecord &rec, ZeroVector3 &center, float radius, ZeroColor &color) {
    for (int i = 0; i < 12; i++)
        for (int k = 0; k < 2; k++) {
            rec.AddVertexPos(center + _LiveMarkerCircle[i + k] * radius);
            rec.AddVertexColor(color);
        }
}

// Where the men will stand; the team leader's mark has its own colour
void CMovementCursor::SubmitLiveMarker(ZeroCamera *pCam, CMovementCursor::CLiveMarker &marker, bool bDestMarkers) {
    const int count = std::min<int>(marker._NumMarkers, 4);
    if (!count)
        return;
    ZeroVector3 places[4];
    ZeroRenderDescriptor desc;
    desc.format = 0x10;
    desc.primitive = ZERO_PRIMITIVE_LINELIST;
    desc.vertexCount = count * 24;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    const float alpha = bDestMarkers ? s_CursorInactiveAlpha : _Mesh._Alpha;
    const auto isLeader = [&marker](int i) { return marker._Role[i] == CAISoldier::ROLE_TEAMLEADER; };
    for (int i = 0; i < count; i++) {
        ZeroVector3 normal;
        places[i] = marker._Pos[i];
        CursorUtil::FindGround(places[i], 0.5f, 1.5f, places[i], normal);
        ZeroColor color = isLeader(i) ? s_LiveMarkTLColor : s_LiveMarkColor;
        color.a = static_cast<unsigned char>(alpha * 255.0f);
        AddLiveMarkerCircle(rec, places[i], s_LiveMarkWidth * 0.5f, color);
    }
    desc.Unlock();
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMatrix identity = GetIdentityMatrix();
    pVideo->SetMatrices(&identity, 1);
    pVideo->Render(desc, GetMaterial());
    const auto submit = [&](int i, ZeroColor color) {
        CUIAnimMesh &mesh = isLeader(i) ? _TLLiveMark : _LiveMark;
        SetMark(mesh, places[i], color);
        mesh.Update(0.0f);
        mesh.Submit(pCam);
    };
    for (int i = 0; i < count; i++) {
        ZeroColor color = isLeader(i) ? s_LiveMarkTLColor : s_LiveMarkColor;
        color.a = static_cast<unsigned char>(color.a * alpha);
        submit(i, color);
    }
    BeginHidden(pVideo);
    for (int i = 0; i < count; i++)
        submit(i, s_CursorMeshBgColor);
    EndHidden(pVideo);
}

CMovementCursor::CLiveMarker *CMovementCursor::FindDestinationMarker(CAITeamHandle TeamHandle, BuddyTeam buddyTeam) {
    for (CLiveMarker &marker : _DestinationMarkers)
        if (marker._TeamHandle == TeamHandle && marker._BuddyTeam == buddyTeam)
            return &marker;
    return nullptr;
}

// A free one, else the oldest
CMovementCursor::CLiveMarker *CMovementCursor::CreateDestinationMarker(CAITeamHandle TeamHandle, BuddyTeam buddyTeam) {
    CLiveMarker *pMarker = &_DestinationMarkers[0];
    for (CLiveMarker &marker : _DestinationMarkers) {
        if (!marker._NumMarkers) {
            pMarker = &marker;
            break;
        }
        if (marker._Sequence <= pMarker->_Sequence)
            pMarker = &marker;
    }
    pMarker->_TeamHandle = TeamHandle;
    pMarker->_BuddyTeam = buddyTeam;
    pMarker->_Sequence = ++_DestinationMarkerSequence;
    return pMarker;
}

ZeroVector3 CMovementCursor::CalcVel() {
    // It sticks to corners, doors and the like
    const float scale = _CursorType == MOVEMENT_CURSOR_TYPE ||
            _CursorType == WALL_CURSOR_TYPE ? 1.0f : s_StickyCursorScale;
    return CursorUtil::StickVelocity(_PresentLocationData._WorldPos, _CamMat.posit___, _Right2D, _XInput, _YInput,
            scale);
}

void CMovementCursor::HandleFormOrient(float x, float y) {
    const bool bX = HUDCutDeadZone(x), bY = HUDCutDeadZone(y);
    if (!bX && !bY)
        return;
    const ZeroVector3 way = _PresentLocationData._WorldPos - ZeroVector3(_CamMat.posit___);
    const float across = way.GetLengthXZ();
    const float unit = across > 0.0001f ? 1.0f / across : 1.0f;
    const ZeroVector3 orient(_Right2D.x * x + way.x * unit * y, 0.0f, _Right2D.z * x + way.z * unit * y);
    CursorUtil::GetUnitXZ(orient, _FormOrient);
    _bUseFormOrient = true;
}

void CMovementCursor::AttemptMoveTo(ZeroVector3 EndPoint) {
    const float PosY = _PresentLocationData._WorldPos.y;
    ApplyLimits(EndPoint, PosY);
    CLocationData dest = _PresentLocationData;
    if (MoveTo(EndPoint, dest) && IsAcceptable(dest._WorldPos, PosY))
        _PresentLocationData = dest;
}

bool CMovementCursor::MoveTo(ZeroVector3 EndPoint, CMovementCursor::CLocationData &Dest) {
    CLocationData dest = _PresentLocationData;
    if (!CursorUtil::Walk(dest._WorldPos, dest._pCell, dest._Normal, EndPoint, 0.5f, 0.245f, false))
        return false;
    Dest = dest;
    return true;
}

void CMovementCursor::ApplyLimits(ZeroVector3 &Pos, float PosY) {
    ZeroVector3 soldier = GetSoldierPos();
    soldier.y = 0.0f;
    CursorUtil::LimitDist(soldier, Pos, _Mode == MODE_TARGET ? g_HACK_MAX_TARGET_DIST : s_MaxCursorDist);
    CursorUtil::LimitMinDist(ZeroVector3(_CamMat.posit___.x, 0.0f, _CamMat.posit___.z), Pos, s_MinCamDist);
    if (IsVisibleFromAnySoldier(Pos, PosY))
        _LastVisiblePos = Pos;
    else
        CursorUtil::LimitDist(_LastVisiblePos, Pos, s_OutOfSightDist);
    Pos.y = 0.0f;
}

void CMovementCursor::PushCamera(float dt) {
    _CamZoom = std::max(_CamZoom, 1e-06f);
    // Far from the camera it keeps the middle between the place on the map and the one on the ground in the picture
    ZeroVector3 place = _PresentLocationData._WorldPos;
    if ((_PresentLocationData._LogicalPos - ZeroVector3(_CamMat.posit___)).GetLengthXZSq() > 4.0f)
        place = (_PresentLocationData._LogicalPos + place) * 0.5f;
    const int side = CursorUtil::PushCamera(place, _CamMat.posit___, _Front2D, _Right2D, _CamZoom,
            (s_UIOpt & CURSOR_DRAG_CAM_UIOPT) && _State == MOVEMENT_ACTST, dt);
    if (side != 2)
        _Offscreen = side < 0 ? OFFSCREEN_LEFT : side > 0 ? OFFSCREEN_RIGHT : ONSCREEN;
}

bool CMovementCursor::IsAcceptable(const ZeroVector3 &Pos, float PosY) {
    if (!IsWithinConstraints(Pos))
        return false;
    // The height counts from zero in the original too
    const ZeroVector3 soldier = GetSoldierPos();
    const ZeroVector3 way(Pos.x - soldier.x, Pos.y, Pos.z - soldier.z);
    if (!way.IsShorterThan(s_MaxCursorDist + 0.049f))
        return false;
    return IsVisibleFromAnySoldier(Pos, PosY) || (Pos - _LastVisiblePos).IsShorterThan(s_OutOfSightDist + 0.049f);
}

bool CMovementCursor::IsVisibleFromAnySoldier(const ZeroVector3 &Pos, float PosY) {
    const ZeroVector3 pos(Pos.x, PosY + 1.5f, Pos.z);
    if (CursorUtil::IsLineFree(_CamMat.posit___, pos))
        return true;
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(_SelectedTeam, false);
    if (!pTeam)
        return false;
    const auto sees = [&](const ZeroList<CCore *> &soldiers) {
        for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext())
            if (CAISoldier *pSoldier = pNode->info->GetAISoldier())
                if (IsVisbleFrom(pSoldier, pos))
                    return true;
        return false;
    };
    if (pTeam->_Soldiers.GetCount())
        return sees(pTeam->_Soldiers);
    for (CAIBuddyTeam *pBuddies : pTeam->_pBuddyTeams)
        if (pBuddies && sees(pBuddies->_Soldiers))
            return true;
    return false;
}

bool CMovementCursor::IsVisbleFrom(CAISoldier *pSoldier, const ZeroVector3 &TestPos) {
    return CursorUtil::IsLineFree(pSoldier->GetEyePos(false, true), TestPos);
}

// One who lies close to the cursor and can be carried away
bool CMovementCursor::DetermineDeadOrInjured() {
    const CCASEVACManager &casevac = CCASEVACManager::Get();
    if (_bEnableSecure && (casevac._bActivateCasevac || casevac._CASEVACHereList.GetCount() > 0)) {
        UpdateTargetList(*this);
        CAISoldier *pViewed = GetViewedSoldier();
        if (!CAIManager::Get().GetTeamByCRC(_SelectedTeam, false) || !pViewed)
            return false;
        if (CPlayerManager::Get().IsSquadControls()) {
            CFactionManager &factions = CFactionManager::Get();
            CFaction *pFaction = factions.GetFaction(pViewed);
            const ZeroVector3 &cursor = _PresentLocationData._WorldPos;
            for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->GetNext()) {
                CCore *pCore = pNode->info;
                CAISoldier *pSoldier = pCore->GetAISoldier();
                if (!pSoldier || !pSoldier->_bActive || !pSoldier->IsKOd() || pSoldier->_bSecure ||
                        pSoldier->IsCarried())
                    continue;
                if (factions.GetFaction(pSoldier) != pFaction && pCore != _pSecurableSoldier)
                    continue;
                const ZeroVector3 pos = pSoldier->GetWorldPos();
                if (std::fabs(pos.y - cursor.y) < 1.5f &&
                        ZeroVector3(pos.x - cursor.x, 0.0f, pos.z - cursor.z).IsShorterThan(s_DeadOrInjuredRadius)) {
                    s_CursorTypes->nearBody = _CursorType;
                    _pDeadOrInjured = pCore;
                    _CursorType = AID_CURSOR_TYPE;
                    return true;
                }
            }
        }
    }
    _pDeadOrInjured = nullptr;
    return false;
}

// Somebody to talk to
bool CMovementCursor::DetermineInteraction() {
    if (_CursorType == MOVEMENT_CURSOR_TYPE || _CursorType == WALL_CURSOR_TYPE) {
        UpdateTargetList(*this);
        const ZeroVector3 &cursor = _PresentLocationData._WorldPos;
        for (auto *pNode = _TargetList.GetFirst(); pNode; pNode = pNode->GetNext()) {
            CAISoldier *pSoldier = pNode->info->GetAISoldier();
            if (!pSoldier || !pSoldier->_bActive)
                continue;
            const CInteraction *pEnd = _Interactions + _InteractionCount;
            if (std::find_if(_Interactions, _Interactions + _InteractionCount,
                        [pSoldier](const CInteraction &i) { return i.soldier == pSoldier; }) == pEnd)
                continue;
            const ZeroVector3 pos = pSoldier->GetWorldPos();
            const float dx = pos.x - cursor.x, dz = pos.z - cursor.z;
            if (std::fabs(pos.y - cursor.y) < 1.5f && dx * dx + dz * dz < s_CursorInteractDist * s_CursorInteractDist) {
                _pInteract = pSoldier;
                _CursorType = INTERACT_CURSOR_TYPE;
                return true;
            }
        }
    }
    _pInteract = nullptr;
    return false;
}

// What is there: supplies and medics, a save point, a place that is off limits, or the kind of edge close to it
void CMovementCursor::DetermineEnviron() {
    _CursorType = MOVEMENT_CURSOR_TYPE;
    _pCurrEdge = nullptr;
    const ZeroVector3 &pos = _PresentLocationData._WorldPos;
    CAITeam *pTeam = GetCursorTeam();
    if (pTeam) {
        _pCASEVAC = CCASEVACManager::Get().Find(pTeam, pos);
        if (_pCASEVAC) {
            const bool bAmmo = _pCASEVAC->CanRefillTeam(pTeam), bHeal = _pCASEVAC->CanHeal(pTeam);
            if (bAmmo || bHeal) {
                _CursorType = !bAmmo ? CASEVAC_CURSOR_TYPE : bHeal ? CASEVAC_AMMO_CURSOR_TYPE : AMMO_CURSOR_TYPE;
                return;
            }
            _pCASEVAC = nullptr;
        }
    }
    const CSavePoint *pSavePoint = CSavePointManager::Get().GetSavePoint(pos, true);
    if (pSavePoint && pSavePoint->_bEnabled) {
        _CursorType = SAVE_POINT_CURSOR_TYPE;
        return;
    }
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (pTeam && pTeam->_pLeaderAI)
        if (CAISoldier *pLeader = pTeam->_pLeaderAI->GetAISoldier())
            pCore = pLeader->_pCore;
    if (pCore && pCore->_pActor) {
        if (IsTempNoGo(pos, pCore->_pActor)) {
            _CursorType = TEMP_NO_GO_CURSOR_TYPE;
            return;
        }
        if (IsPermNoGo(pos, pCore->_pActor)) {
            _CursorType = PERM_NO_GO_CURSOR_TYPE;
            return;
        }
    }

    CAICellEdge *pConnected = nullptr;
    CAICellmap::TPosCode code;
    bool bHighVertex;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(_PresentLocationData._LogicalPos, nullptr,
            _PresentLocationData._pCell, nullptr,
                nullptr, &pConnected, nullptr, &_pCurrEdge, &code, &bHighVertex, nullptr))
        return;
    if (_pCurrEdge && _pCurrEdge->IsCornerLink()) {
        _pCurrEdge = pConnected;
        bHighVertex = !bHighVertex;
    }
    HUDFormationIndicator &indicator = g_HUDContextSensitiveDisplay->_HUDFormationIndicator;
    indicator._bHighVertex = bHighVertex;
    indicator._pCellEdge = _pCurrEdge;
    if (_pCurrEdge)
        _bBreachable = _pCurrEdge->IsBreachable();
    switch (code) {
    case CAICellmap::POS_WALL:
        if (_pCurrEdge && (_pCurrEdge->IsLowCover() || _pCurrEdge->IsMedCover()))
            _CursorType = COVER_CURSOR_TYPE;
        break;
    case CAICellmap::POS_CORNER: _CursorType = CORNER_CURSOR_TYPE; break;
    case CAICellmap::POS_WINDOW: _CursorType = WINDOW_CURSOR_TYPE; break;
    case CAICellmap::POS_DOOR: _CursorType = DOOR_CURSOR_TYPE; break;
    case CAICellmap::POS_STAIRS: {
        _CursorType = STAIRS_CURSOR_TYPE;
        // Stairs on which one goes neither up nor down
        CAICell *pCell = _PresentLocationData._pCell;
        if (_pCurrEdge && _pCurrEdge->_pOtherCell && pCell &&
                std::fabs(_pCurrEdge->_pOtherCell->GetPlane() - pCell->GetPlane()) < 0.5f)
            _CursorType = DOOR_CURSOR_TYPE;
        break;
    }
    default: break;
    }
}

void CMovementCursor::Update(float dt) {
    _fFadeTime = std::min(_fFadeTime + dt, 0.5f);
    if (_State != INACTIVE_ACTST && CHUDCmd::Get()._BusyIndicator._bShow) {
        HUDFacade::ActivateMovementCursor(false);
        g_HUDStateMachine->SetDefaultState();
    }
    const bool bMouse = g_CameraManager->IsMouseInput() && _State != INACTIVE_ACTST;
    if (bMouse) {
        HandleStickAxes(0.0f, 0.0f, dt);
        mission_mouse::ScrollAtEdges(dt);
    } else {
        HandleStickAxes(_axisInputX, _axisInputY, dt);
    }
    _axisInputX = 0.0f;
    _axisInputY = 0.0f;
    _Mesh._Stretch = ZeroVector3(1.0f, 1.0f, 1.0f);
    _Mesh.SetRotation(ZeroVector3(0.0f, 1.0f, 0.0f), s_CursorRotSpeed);
    _Mesh.Update(dt);
    _Trails.SetDecayFactor(s_CursorTrailDecay);
    _Trails.Update(dt);
    for (int i = 1; i < NUM_CURSOR_TYPES; i++)
        _MeshIcon[i].Update(dt);
    if (!UpdateCameraInfo())
        return;
    if (_State == INACTIVE_ACTST) {
        // Keeps to the soldier, for what he can do where he stands
        CAISoldier *pSoldier = GetViewedSoldier();
        if (CCinematicManager::Get()._bCineractiveMode || !pSoldier || pSoldier->_pVehicle)
            return;
        CHuman *pHuman = CHUDCmd::Get()._pViewedCore->GetHuman();
        if (pHuman->IsEnteringVehicle() || pHuman->IsExitingVehicle() || pHuman->IsRidingInVehicle())
            return;
        ChooseInitialPosition(pSoldier->GetFeetPos(), true);
        DetermineCursorType();
        return;
    }
    if (bMouse) {
        if (mission_mouse::HasPointerMoved())
            PutAtPointer(*this);
        UpdateLogicalPosition();
    } else {
        AttemptMoveTo(_PresentLocationData._WorldPos + CalcVel() * dt);
        UpdateLogicalPosition();
        PushCamera(dt);
    }
    DetermineCursorType();
    TCursorType &oldType = s_CursorTypes->shown;
    if (oldType != _CursorType) {
        _MeshIcon[oldType]._AlphaTarget = 0.0f;
        _MeshIcon[oldType]._ScaleTarget = 0.0f;
        CUIAnimMesh &icon = _MeshIcon[_CursorType];
        icon._AlphaTarget = 1.0f;
        icon._ScaleTarget = s_MeshIconSize;
        ZeroVector3 pos = s_MeshIconPos;
        if (IsAnyCASEVACType()) {
            icon.SetColor(ZeroColorValue(0.6f, 0.6f, 0.6f, 1.0f));
            icon._ScaleTarget *= 0.5f;
            pos = pos * 2.0f;
            if (_CursorType == AMMO_CURSOR_TYPE)
                pos.y -= 0.72f;
            if (_CursorType == CASEVAC_AMMO_CURSOR_TYPE)
                pos.y -= 0.63f;
        }
        if (_pRenderCam->GetAspectRatio() > 1.5f)
            pos.z += WIDESCREEN_ICON_TWEAK;
        icon.SetPos(pos);
        icon.SetOrient(CUIAnimMesh::RollPitchYawQuat(s_MeshIconAngles.x, s_MeshIconAngles.z,
                _CursorType == STAIRS_CURSOR_TYPE ? 1.0f : s_MeshIconAngles.y));
        icon._AlphaFadeSpeed = s_MeshIconFadeSpeed;
        icon._ScaleSpeed = s_MeshIconFadeSpeed * s_MeshIconSize;
        oldType = _CursorType;
    }
    _XInput = 0.0f;
    _YInput = 0.0f;
}

void CMovementCursor::RecordDestinationMarkers(CAITeamHandle TeamHandle, BuddyTeam buddyTeam) {
    CLiveMarker *pMarker = FindDestinationMarker(TeamHandle, buddyTeam);
    if (!pMarker)
        pMarker = CreateDestinationMarker(TeamHandle, buddyTeam);
    const int all = _CurrentLiveMarker._NumMarkers;
    const int count = buddyTeam == BUDDY_TEAM_NONE ? all : std::min(all, 2);
    pMarker->_NumMarkers = static_cast<unsigned char>(count);
    for (int i = 0; i < count; i++) {
        pMarker->_Pos[i] = _CurrentLiveMarker._Pos[all - count + i];
        pMarker->_Role[i] = _CurrentLiveMarker._Role[all - count + i];
    }
}

CMovementCursor &MovementCursor() {
    return *fsw::Once([]() -> auto & {
        static local_players::PerPlayer<CMovementCursor> cursor;
        return cursor;
    });
}

void CMovementCursor::CProceduralMesh::Submit(ZeroCamera *pCam) {
    ZeroColor color = s_CursorMeshFgColor;
    color.a = 255;
    Submit(pCam, color);
}

void CMovementCursor::CProceduralMesh::Submit(ZeroCamera *pCam, ZeroColor color) {
    CursorUtil::SubmitStreak(*this, color, GetMaterial());
}

ZeroVector3 CMovementCursor::GetSoldierPos() {
    CAISoldier *pSoldier = GetViewedSoldier();
    return pSoldier ? pSoldier->GetWorldPos() : ZeroVector3(0.0f, 0.0f, 0.0f);
}

void CMovementCursor::AddInteraction(const char *name, CRC character, CActivateTalkBubble *script) {
    const EntityID id = CHumanScript::FindEntityIDByCRC(character);
    if (!id.IsValid() || !script || _InteractionCount == MAX_INTERACTIONS)
        return;
    CInteraction &interaction = _Interactions[_InteractionCount++];
    interaction.name = name ? CRC(name) : CRC();
    interaction.soldier = static_cast<CAISoldier *>(CEntityScript::FindEntityScriptByID(id)->_pActor);
    interaction.script = script;
}

void CMovementCursor::DelInteraction(const char *name) {
    const CRC crc = name ? CRC(name) : CRC();
    for (int i = 0; i < _InteractionCount; i++)
        if (_Interactions[i].name == crc) {
            _Interactions[i] = _Interactions[--_InteractionCount];
            return;
        }
}

void CMovementCursor::Interact(CAISoldier *pAISoldier) {
    if (!pAISoldier)
        return;
    for (int i = 0; i < _InteractionCount; i++)
        if (_Interactions[i].soldier == pAISoldier) {
            const CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(_SelectedTeam, false);
            _Interactions[i].script->OnCinematic(_Interactions[i].name, pTeam ? pTeam->_Label : CRC());
            return;
        }
}

void CMovementCursor::AddUseObject(CBaseObject *pObject, CBoxTrigger *pActivateArea, CBoxTrigger *pViewArea,
        bool bMoveToPos) {
    CUseObject object;
    object._pUseObject = pObject;
    object._pActivateArea = pActivateArea;
    object._pViewArea = pViewArea;
    object._bMoveFirst = bMoveToPos;
    _UseObjects.Append(object);
}

void CMovementCursor::AddUseObject(CBaseObject *pObject, float fObjectRadius, float fViewRadius,
        const ZeroVector3 &vCenter, bool bMoveToPos) {
    CUseObject object;
    object._pUseObject = pObject;
    object._fObjectRadius = fObjectRadius;
    object._fViewRadius = fViewRadius;
    object._vCenter = vCenter;
    object._bMoveFirst = bMoveToPos;
    _UseObjects.Append(object);
}

void CMovementCursor::RemoveUseObject(CBaseObject *pObject) {
    for (auto *pNode = _UseObjects.GetFirst(); pNode;) {
        auto *pNext = pNode->GetNext();
        if (pNode->info._pUseObject == pObject)
            _UseObjects.Remove(pNode);
        pNode = pNext;
    }
}

bool CMovementCursor::IsNearUseObject(const ZeroVector3 &vPos, CAIActor *pActor) {
    if (!pActor || !pActor->GetTeam() || !pActor->_pCore)
        return false;
    for (auto *pNode = _UseObjects.GetFirst(); pNode; pNode = pNode->GetNext())
        if (IsOffered(pNode->info, vPos, pActor))
            return true;
    return false;
}

void CMovementCursor::GetUseObjectList(const ZeroVector3 &vPos, CAIActor *pActor,
        ZeroList<CMovementCursor::CUseObject *> &useList) {
    if (!pActor)
        return;
    for (auto *pNode = _UseObjects.GetFirst(); pNode; pNode = pNode->GetNext())
        if (IsOffered(pNode->info, vPos, pActor))
            useList.Append(&pNode->info);
}

void CMovementCursor::AddActivateManualTrigger(CBoxTrigger *box, CRC cManualTrigger) {
    CCursorManualTrigger trigger;
    trigger._tBox = box;
    trigger._cManualTrigger = cManualTrigger;
    _ActivateManualTriggers.Append(trigger);
}

void CMovementCursor::ActivateManualTriggers(const ZeroVector3 &vPos, CAIActor *pActor) {
    for (auto *pNode = _ActivateManualTriggers.GetFirst(); pNode;) {
        auto *pNext = pNode->GetNext();
        if (pNode->info._tBox->PointInside(vPos, pActor)) {
            CManualTrigger::SetManualTrigger(
                    pNode->info._cManualTrigger, true, pActor && pActor->_pCore ? pActor->_pCore->_cCoreName : CRC());
            _ActivateManualTriggers.Remove(pNode);
        }
        pNode = pNext;
    }
}

bool CMovementCursor::ActivateUseObjects(const ZeroVector3 &vPos, CAIActor *pActor) {
    if (!pActor || !pActor->GetSoldierPtr())
        return false;
    bool bUsed = false, bQueued = false;
    for (auto *pNode = _UseObjects.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CUseObject &object = pNode->info;
        if (!IsUsable(object, vPos, pActor))
            continue;
        if (object._bMoveFirst && !bQueued) {
            QueueUse(pActor, vPos, object._pUseObject);
            bQueued = true;
            if (!object._pActivateArea && object._pUseObject->_objectType == CBaseObject::CAP_SPAWN)
                ReportDespawn(pActor);
        } else if (object._bMoveFirst && object._pActivateArea) {
            continue;  // he can walk to one only
        } else {
            object._pUseObject->UseObject(pActor->_pCore);
        }
        bUsed = true;
    }
    return bUsed;
}

bool CMovementCursor::ActivateUseObject(int id, const ZeroVector3 &vPos, CAIActor *pActor) {
    if (!pActor || !pActor->GetSoldierPtr())
        return false;
    bool bUsed = false;
    for (auto *pNode = _UseObjects.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CUseObject &object = pNode->info;
        if (object._pUseObject->_iID != id || !IsUsable(object, vPos, pActor))
            continue;
        if (object._bMoveFirst)
            QueueUse(pActor, vPos, object._pUseObject);
        else
            object._pUseObject->UseObject(pActor->_pCore);
        if (!object._pActivateArea && object._pUseObject->_objectType == CBaseObject::CAP_SPAWN)
            ReportDespawn(pActor);
        bUsed = true;
    }
    return bUsed;
}

bool CMovementCursor::IsInManualTrigger(const ZeroVector3 &vPos, CAIActor *pActor) {
    for (auto *pNode = _ActivateManualTriggers.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info._tBox->PointInside(vPos, pActor))
            return true;
    return false;
}

void CMovementCursor::AddExitTrigger(CBoxTrigger *box) {
    if (_ExitCount < MAX_EXIT_TRIGGERS)
        _ExitTriggers[_ExitCount++] = box;
}

void CMovementCursor::AddTempNoGoTrigger(CBoxTrigger *box, CRC crcCinematic, bool bCommon, bool bCharlieOnly) {
    if (_TempNoGoCount == MAX_TEMP_NO_GO_TRIGGERS)
        return;
    _crcTempNoGoCinematic[_TempNoGoCount] = crcCinematic;
    _bTempNoGoCommonCinematic[_TempNoGoCount] = bCommon;
    _bTempNoGoCharlieOnly[_TempNoGoCount] = bCharlieOnly;
    _TempNoGoTriggers[_TempNoGoCount++] = box;
}

void CMovementCursor::AddPermNoGoTrigger(CBoxTrigger *box, CRC crcCinematic, bool bCommon) {
    if (_PermNoGoCount == MAX_PERM_NO_GO_TRIGGERS)
        return;
    _crcPermNoGoCinematic[_PermNoGoCount] = crcCinematic;
    _bPermNoGoCommonCinematic[_PermNoGoCount] = bCommon;
    _PermNoGoTriggers[_PermNoGoCount++] = box;
}

void CMovementCursor::AddCinemaTrigger(CBoxTrigger *box, int cid) {
    if (_CinemaTriggerCount == MAX_CINEMA_TRIGGERS)
        return;
    _CinemaTriggersCID[_CinemaTriggerCount] = cid;
    _CinemaTriggers[_CinemaTriggerCount++] = box;
}

void CMovementCursor::AddTargetTrigger(CBoxTrigger *box) {
    if (_TargetCount < MAX_TARGET_TRIGGERS)
        _TargetTriggers[_TargetCount++] = box;
}

void CMovementCursor::RemoveExitTrigger(CBoxTrigger *pBox) {
    const int i = FindTrigger(_ExitTriggers, _ExitCount, pBox);
    if (i >= 0)
        _ExitTriggers[i] = _ExitTriggers[--_ExitCount];
}

void CMovementCursor::RemoveActivateManualTrigger(CBoxTrigger *pBox) {
    for (auto *pNode = _ActivateManualTriggers.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info._tBox == pBox) {
            _ActivateManualTriggers.Remove(pNode);
            return;
        }
}

void CMovementCursor::RemoveTempNoGoTrigger(CBoxTrigger *pBox) {
    const int i = FindTrigger(_TempNoGoTriggers, _TempNoGoCount, pBox);
    if (i < 0)
        return;
    const int last = --_TempNoGoCount;
    _TempNoGoTriggers[i] = _TempNoGoTriggers[last];
    _crcTempNoGoCinematic[i] = _crcTempNoGoCinematic[last];
    _bTempNoGoCommonCinematic[i] = _bTempNoGoCommonCinematic[last];
    _bTempNoGoCharlieOnly[i] = _bTempNoGoCharlieOnly[last];
}

void CMovementCursor::RemovePermNoGoTrigger(CBoxTrigger *pBox) {
    const int i = FindTrigger(_PermNoGoTriggers, _PermNoGoCount, pBox);
    if (i < 0)
        return;
    const int last = --_PermNoGoCount;
    _PermNoGoTriggers[i] = _PermNoGoTriggers[last];
    _crcPermNoGoCinematic[i] = _crcPermNoGoCinematic[last];
    _bPermNoGoCommonCinematic[i] = _bPermNoGoCommonCinematic[last];
}

void CMovementCursor::RemoveCinemaTrigger(CBoxTrigger *pBox) {
    const int i = FindTrigger(_CinemaTriggers, _CinemaTriggerCount, pBox);
    if (i < 0)
        return;
    const int last = --_CinemaTriggerCount;
    _CinemaTriggers[i] = _CinemaTriggers[last];
    _CinemaTriggersCID[i] = _CinemaTriggersCID[last];
}

// The original takes the last one by the number of the cinema triggers, by mistake
void CMovementCursor::RemoveTargetTrigger(CBoxTrigger *pBox) {
    const int i = FindTrigger(_TargetTriggers, _TargetCount, pBox);
    if (i >= 0)
        _TargetTriggers[i] = _TargetTriggers[--_TargetCount];
}

void CMovementCursor::LevelComplete(bool complete) {
    _bLevelComplete = true;
}

bool CMovementCursor::IsLevelExit(const ZeroVector3 &pos) {
    return FindTriggerAt(_ExitTriggers, _ExitCount, pos, nullptr) >= 0;
}

bool CMovementCursor::IsTempNoGo(const ZeroVector3 &pos, CAIActor *pActor) {
    return FindTriggerAt(_TempNoGoTriggers, _TempNoGoCount, pos, pActor) >= 0;
}

bool CMovementCursor::IsPermNoGo(const ZeroVector3 &pos, CAIActor *pActor) {
    return FindTriggerAt(_PermNoGoTriggers, _PermNoGoCount, pos, pActor) >= 0;
}

bool CMovementCursor::IsTempNoGo(const ZeroVector3 &pos, CRC &crcCinematic, bool &bCommon, CAIActor *pActor) {
    const int i = FindTriggerAt(_TempNoGoTriggers, _TempNoGoCount, pos, pActor);
    if (i < 0)
        return false;
    crcCinematic = _crcTempNoGoCinematic[i];
    bCommon = _bTempNoGoCommonCinematic[i];
    return true;
}

bool CMovementCursor::IsPermNoGo(const ZeroVector3 &pos, CRC &crcCinematic, bool &bCommon, CAIActor *pActor) {
    const int i = FindTriggerAt(_PermNoGoTriggers, _PermNoGoCount, pos, pActor);
    if (i < 0)
        return false;
    crcCinematic = _crcPermNoGoCinematic[i];
    bCommon = _bPermNoGoCommonCinematic[i];
    return true;
}

bool CMovementCursor::IsCinematic(const ZeroVector3 &pos, int &cid, CAIActor *pActor) {
    const int i = FindTriggerAt(_CinemaTriggers, _CinemaTriggerCount, pos, pActor);
    if (i < 0)
        return false;
    cid = _CinemaTriggersCID[i];
    return true;
}

bool CMovementCursor::IsLevelComplete() {
    return _bLevelComplete;
}

bool CMovementCursor::IsTargetPos(const ZeroVector3 &pos) {
    return FindTriggerAt(_TargetTriggers, _TargetCount, pos, nullptr) >= 0;
}

void CMovementCursor::SetConstraintTriggers(CBoxTrigger **pTriggers, unsigned int TriggerCount) {
    _ConstraintCount = 0;
    if (TriggerCount > MAX_CONSTRAINT_TRIGGERS)
        return;
    for (unsigned int i = 0; i < TriggerCount; i++) {
        if (!pTriggers[i])
            return;
        _pConstraintTriggers[i] = pTriggers[i];
    }
    _ConstraintCount = TriggerCount;
}

void CMovementCursor::ClearConstraintTriggers() {
    _ConstraintCount = 0;
}

bool CMovementCursor::IsWithinConstraints(const ZeroVector3 &pos) const {
    return !_ConstraintCount || FindTriggerAt(_pConstraintTriggers, static_cast<int>(_ConstraintCount), pos,
            nullptr) >= 0;
}

// Places at the edge of a room: its middle, and beside a window or a door on both sides if there is wall
int CMovementCursor::GetSnapPos(CAICellEdge *pEdge, ZeroVector3 *pDestVecs, int maxVecs) {
    CAIManager &manager = CAIManager::Get();
    const ZeroVector3 from(_CamMat.posit___);
    const ZeroVector3 off = pEdge->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    int count = 0;
    pDestVecs[count] = (pEdge->_v1 + pEdge->_v2) * 0.5f + off;
    manager.SnapPoint(pDestVecs[count++], from);
    if (!pEdge->IsWindow() && !pEdge->IsDoor())
        return count;
    const ZeroVector3 way = (pEdge->_v2 - pEdge->_v1).GetNormalize();
    for (const ZeroVector3 &pos : {pEdge->_v1 + off - way, pEdge->_v2 + off + way}) {
        CAICellEdge *pNear = nullptr;
        if (count == maxVecs || !CAICellmap::Get().GetEdgeDataNearPoint(pos, nullptr, nullptr, nullptr, nullptr,
                nullptr, nullptr,
                                        &pNear, nullptr, nullptr, nullptr) || !pNear || (pNear->_typeBits & 0x200))
            continue;
        pDestVecs[count] = pos;
        manager.SnapPoint(pDestVecs[count++], from);
    }
    return count;
}

uint32_t CMovementCursor::GetHighestPriorityUseObject(const ZeroVector3 &pos, CAIActor *pActor) {
    ZeroList<CUseObject *> list;
    GetUseObjectList(pos, pActor, list);
    uint32_t id = 0xffffffff;
    int highest = -1;
    for (auto *pNode = list.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CBaseObject *pObject = pNode->info->_pUseObject;
        if (pObject->_objectType > highest) {
            highest = pObject->_objectType;
            id = static_cast<uint32_t>(pObject->_iID);
        }
    }
    return id;
}

CRC CMovementCursor::GetUseObjectDescriptionKey(int id, CBaseObject **ppOutObject) {
    if (ppOutObject)
        *ppOutObject = nullptr;
    CMultiplayerGameManager *pManager = CScriptManager::Get()._pMPGameManager;
    CBaseObject *pObject = pManager ? pManager->GetGameplayObject(id) : nullptr;
    if (!pObject)
        return CRC();
    if (ppOutObject)
        *ppOutObject = pObject;
    return pObject->GetDescriptionKey();
}

// What the team can do at the cursor
CRC CMovementCursor::GetHighestPriorityUseObjectDescriptionKey(CBaseObject **ppOutObject) {
    if (ppOutObject)
        *ppOutObject = nullptr;
    const HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    CAIManager &manager = CAIManager::Get();
    CAITeam *pTeam = manager._teamHandleManager.FindAITeam(state._TeamSel);
    pTeam = pTeam ? manager.GetTeamByCRC(pTeam->_Label, false) : nullptr;
    if (!pTeam)
        return CRC();
    CAISoldier *pSoldier = GetViewedSoldier();
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAITeam *pViewedTeam = pViewed && pViewed->_pActor ? pViewed->_pActor->GetTeam() : nullptr;
    if (pTeam != (pViewedTeam ? pViewedTeam->GetRoot() : nullptr)) {
        if (state._BuddyTeamSel != BUDDY_TEAM_NONE && pTeam->_pBuddyTeams[state._BuddyTeamSel])
            pTeam = pTeam->_pBuddyTeams[state._BuddyTeamSel];
        pSoldier = pTeam->_pLeaderAI ? pTeam->_pLeaderAI->GetAISoldier() : nullptr;
    }
    const int id = static_cast<int>(GetHighestPriorityUseObject(_PresentLocationData._LogicalPos, pSoldier));
    if (id >= 0) {
        CMultiplayerGameManager *pManager = CScriptManager::Get()._pMPGameManager;
        const CBaseObject *pObject = pManager ? pManager->GetGameplayObject(id) : nullptr;
        if (pObject && pObject->_objectType >= CBaseObject::FLAG_STAND)
            return GetUseObjectDescriptionKey(id, ppOutObject);
    }
    if (_pDeadOrInjured && !pTeam->GetRoot()->GetBuddyTeamDragPtr() && pTeam->GetLeader() &&
            !pTeam->AllCarryingDeep()) {
        if (CCASEVACManager::Get()._CASEVACHereList.GetCount() > 0)
            return CRC("code.radial.move.casevachere");
        CFactionManager &factions = CFactionManager::Get();
        CAISoldier *pDown = _pDeadOrInjured->GetAISoldier();
        return pDown && factions.GetFaction(pDown) == factions.GetLocalPlayerFaction() ? CRC("code.radial.move.pickup")
                                                                                      : CRC("code.radial.move.pickupother");
    }
    if (_CursorType == AMMO_CURSOR_TYPE)
        return CRC("code.radial.move.resupply");
    if (IsAnyCASEVACType())
        return CRC("code.radial.move.casevac");
    return id >= 0 ? GetUseObjectDescriptionKey(id, ppOutObject) : CRC();
}

CMovementCursor::TActiveState CMovementCursor::GetActiveState() {
    return _State;  // inlined
}

CMovementCursor::TCursorMode CMovementCursor::GetMode() {
    return _Mode;  // inlined
}

void CMovementCursor::ForcePosition(const ZeroVector3 &pos) {
    _PresentLocationData._WorldPos = pos;  // inlined
    UpdateLogicalPosition();
}

bool CMovementCursor::UseFormationDir() {
    return _bUseFormOrient;  // inlined
}

ZeroVector3 CMovementCursor::GetFormationDir() {
    return _FormOrient;  // inlined
}

CAICell *CMovementCursor::GetCell() {
    return _PresentLocationData._pCell;  // inlined
}

bool CMovementCursor::IsActive() {
    return _State != INACTIVE_ACTST;  // inlined
}

CCore *CMovementCursor::GetDeadOrInjured() {
    return _pDeadOrInjured;  // inlined
}

CAISoldier *CMovementCursor::GetInteract() {
    return _pInteract;  // inlined
}

bool CMovementCursor::IsCASEVAC() {
    return _CursorType == CASEVAC_CURSOR_TYPE;  // inlined
}

TCursorType CMovementCursor::GetCursorType() {
    return _CursorType;  // inlined
}

CMovementCursor::TOffscreen CMovementCursor::GetOffscreen() {
    return _Offscreen;  // inlined
}

void CMovementCursor::SetSelectedTeam(CRC value) {
    _SelectedTeam = value;  // inlined
}

CRC CMovementCursor::GetSelectedTeam() {
    return _SelectedTeam;  // inlined
}

void CMovementCursor::SetFormOrientState(bool value) {
    _bFormOrientState = value;  // inlined
}

void CMovementCursor::ReacquireSoldierList() {
    _bTargetListValid = false;  // inlined
}

void CMovementCursor::EnableSecure(bool value) {
    _bEnableSecure = value;  // inlined
}

void CMovementCursor::EnableThirdAssetSecuring(bool value) {
    _bThirdAssetCanSecure = value;  // inlined
}

void CMovementCursor::SetSecurable(CCore *value) {
    _pSecurableSoldier = value;  // inlined
}

CCore *CMovementCursor::GetSecurable() const {
    return _pSecurableSoldier;  // inlined
}

bool CMovementCursor::IsIndoors() {
    return _PresentLocationData._pCell && _PresentLocationData._pCell->IsIndoor();  // inlined
}

void CMovementCursor::SetInputX(float value) {
    _axisInputX = value;  // inlined
}

void CMovementCursor::SetInputY(float value) {
    _axisInputY = value;  // inlined
}

void CMovementCursor::UpdateIcons(float dt) {}

CMovementCursor::CProceduralMesh::CProceduralMesh() {}

bool CMovementCursor::CProceduralMesh::Load(const char *) {
    return true;  // inlined
}

CMovementCursor::CIconInfo::CIconInfo() : CIconInfo("", "", "") {}

CMovementCursor::CIconInfo::CIconInfo(const char *MoveText, const char *ActionText, const char *MeshIconFile)
    : _MoveText(MoveText), _ActionText(ActionText), _MeshIconFile(MeshIconFile) {}

CMovementCursor::CIconInfo::~CIconInfo() {}

CMovementCursor::CLiveMarker::CLiveMarker() : _Role(), _Sequence(0), _BuddyTeam(BUDDY_TEAM_NONE), _NumMarkers(0) {}

CMovementCursor::CUseObject::CUseObject()
    : _pUseObject(nullptr), _pViewArea(nullptr), _pActivateArea(nullptr), _fObjectRadius(0.0f), _fViewRadius(0.0f),
      _vCenter(0.0f, 0.0f, 0.0f), _bMoveFirst(false) {}

void CMovementCursor::SetActiveState(CMovementCursor::TActiveState NewActiveState) {
    SetActiveState(NewActiveState, GetSoldierPos());
}

bool CMovementCursor::IsAnyCASEVACType() {
    return _CursorType == CASEVAC_CURSOR_TYPE || _CursorType == CASEVAC_AMMO_CURSOR_TYPE ||
            _CursorType == AMMO_CURSOR_TYPE;
}

CMovementCursor::CProceduralMesh::~CProceduralMesh() {}

}  // namespace fswth
