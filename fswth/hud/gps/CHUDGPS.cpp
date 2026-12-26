#include "fswth/hud/gps/CHUDGPS.h"

#include <algorithm>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/CHUDActorData.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/SmoothCD.h"

namespace fswth {

float HUDGPS_ZOOM_SCALE_MIN = 2.0f;
float HUDGPS_ZOOM_SCALE_MAX = 8.0f;
float HUDGPS_PAN_X_MIN = -0.2f;
float HUDGPS_PAN_X_MAX = 0.2f;
float HUDGPS_PAN_Y_MIN = -0.2f;
float HUDGPS_PAN_Y_MAX = 0.24f;
static ZeroPoint<float> HUD_GPS_HELP_ICON_DIMS = ZeroPoint<float>(0.2f, 0.2f);
ZeroColor CHUDGPS::HUDFriendlyColor = ZeroColor(0xff000000);
ZeroColor CHUDGPS::HUDEnemyColor = ZeroColor(0xff8c1010);
ZeroColor CHUDGPS::HUDNeutralColor = ZeroColor(0xff10a010);
ZeroColor CHUDGPS::HUDObjectiveColor = ZeroColor(0xff1010a0);
ZeroColor CHUDGPS::HUDCasevacColor = ZeroColor(0xff8c1010);
ZeroColor CHUDGPS::HUDSoldierDownColor = ZeroColor(0xff8c1010);
ZeroColor CHUDGPS::HUDSavePointColor = ZeroColor(0xff8c9420);
ZeroColor CHUDGPS::HUDLargeCircleColor = ZeroColor(0xff8c9420);
bool g_HACKGPSNoBravo;
bool g_GPSScalableIcons;
static ZeroList<CHUDGPSIconInfo *> g_IconList;
static ZeroList<CHUDGPSIconInfo *> g_dynamicIconList;
// In metres of the map; the original fills them in CHUDGPS::Setup
ZeroPoint<float> HUD_GPS_IconDims[24] = {{6.25f, 6.25f}, {6.25f, 6.25f}, {7.5f, 7.5f}, {6.25f, 6.25f}, {7.5f, 7.5f},
        {5.0f, 5.0f}, {4.0f, 4.0f}, {6.25f, 6.25f}, {5.0f, 5.0f}, {5.0f, 5.0f}, {0.0f, 0.0f}, {6.25f, 6.25f}, {6.25f,
        6.25f}, {6.25f, 6.25f}, {6.25f, 6.25f}, {6.25f, 6.25f}, {6.25f, 6.25f}, {6.25f, 6.25f}, {6.25f, 6.25f},
        {6.25f, 6.25f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {7.5f, 7.5f}, {16.0f, 16.0f}};

static float GetZoomScale(float ZoomLevel) {
    return (HUDGPS_ZOOM_SCALE_MAX - HUDGPS_ZOOM_SCALE_MIN) * ZoomLevel + HUDGPS_ZOOM_SCALE_MIN;
}

static bool IsSquadInterface() {
    const CFaction *pFaction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return pFaction && pFaction->_bUseSquadInterface;
}

static THUDGPSIcon GetVehicleIcon(const CVehicle *pVehicle) {
    const CRC &type = pVehicle->_pPhysicalVehicle->_pData->_crcType;
    if (type == CRC(0x16ecbc8e))
        return HUD_GPS_BMP;
    return type == CRC(0x5c6a5881) ? HUD_GPS_APC : HUD_GPS_PERSONNELCARRIER;
}

ZeroPoint<float> CHUDGPSIconInfo::GetScreenPos(float ZoomLevel) {
    const ZeroPoint<float> dims = GetScreenDims(ZoomLevel);
    if (_pParent) {
        // _Pos is a place on the parent: 0 to 1 from its top left
        const ZeroPoint<float> parentDims = _pParent->GetScreenDims(ZoomLevel);
        ZeroPoint<float> pos = _pParent->GetScreenPos(ZoomLevel);
        pos.x += parentDims.x * _Pos.x;
        pos.y += parentDims.y * _Pos.z;
        if (_Pos.x <= 0.0f)
            pos.x -= dims.x;
        else if (_Pos.x < 1.0f)
            pos.x -= dims.x * 0.5f;
        if (_Pos.z <= 0.0f)
            pos.y -= dims.y;
        else if (_Pos.z < 1.0f)
            pos.y -= dims.y * 0.5f;
        return pos;
    }
    ZeroPoint<float> pos = CHUDGPSVis::TransformWorldToGPSScreen(_Pos);
    if (_JustifyFlags & 2)
        pos.x -= dims.x * 0.5f;
    else if (_JustifyFlags & 4)
        pos.x -= dims.x;
    if (_JustifyFlags & 0x20)
        pos.y -= dims.y * 0.5f;
    else if (_JustifyFlags & 0x40)
        pos.y -= dims.y;
    return pos;
}

ZeroPoint<float> CHUDGPSIconInfo::GetScreenDims(float ZoomLevel) {
    const ZeroVector3 &extents = CHUDGPSManager::Get().GetMapExtents();
    ZeroPoint<float> dims = _Dims * (1.0f / std::min(extents.x, extents.z));
    if (g_GPSScalableIcons)
        dims *= HUDGPS_ZOOM_SCALE_MIN / GetZoomScale(ZoomLevel);
    return dims;
}

bool CHUDGPS::Setup() {
    if (!_Vis.Setup())
        return false;
    if (CHUDGPSManager::Get().IsValid()) {
        _pGPSAsset = CHUDGPSManager::Get().CloneAsset();
        _pGPSAsset->SetLocalMatrix(GetIdentityMatrix());
        _pGPSAsset->UpdateWorldMatrix(true);
    }
    _Vis.SetIconDims(HUD_GPS_HELP_ICON_DIMS);
    _cameraAngle = 0.0f;
    _pHuman = nullptr;
    return true;
}

void CHUDGPS::Cleanup() {
    if (_pParent && _pGPSAsset)
        _pGPSAsset->Detach();
    _pParent = nullptr;
    _pHuman = nullptr;
    if (_pGPSAsset)
        _pGPSAsset->Release();
    _pGPSAsset = nullptr;
    if (_bGPSInitialized) {
        MissionCleanup();
        _bGPSInitialized = false;
    }
    _Vis.Cleanup();
}

void CHUDGPS::MissionCleanup() {
    g_IconList.DeleteAll();
    g_dynamicIconList.DeleteAll();
}

void CHUDGPS::Submit(ZeroCamera *pCam, ZeroObject *pGPSAsset, ZeroMaterial *pMaterial, CUIFont *pFont,
        HUDTeamData *pHUDTeamData) {
    if (!_Vis.IsFlag(CHUDGPSVis::VISIBLE) || !pGPSAsset || !_pParent || !_bGPSInitialized)
        return;
    pGPSAsset->SetLocalMatrix(_pParent->_WorldMtx);
    pGPSAsset->UpdateWorldMatrix(true);
    SubmitMap(pCam, pMaterial, pHUDTeamData);
}

void CHUDGPS::Update(float dt) {
    _CamPosOffset = SmoothCD(_CamPosOffset, _DesiredCamPosOffset, _CamPosOffsetVel, 0.25f, dt);
    const ZeroVector2 left(_CamPosOffset.x - _DesiredCamPosOffset.x, _CamPosOffset.y - _DesiredCamPosOffset.y);
    if (left.x * left.x + left.y * left.y < 0.001f) {
        _CamPosOffsetVel = ZeroVector2(0.0f, 0.0f);
        _CamPosOffset = _DesiredCamPosOffset;
    }
    _ZoomLevel = SmoothCD(_ZoomLevel, _DesiredZoomLevel, _ZoomLevelVel, 0.65f, dt);
    if (std::fabs(_ZoomLevel - _DesiredZoomLevel) < 0.001f) {
        _ZoomLevelVel = 0.0f;
        _ZoomLevel = _DesiredZoomLevel;
    }
    _ZoomLevel = std::clamp(_ZoomLevel, 0.0f, 1.0f);
    _CamPosOffset.x = std::clamp(_CamPosOffset.x, HUDGPS_PAN_X_MIN * 0.4f, HUDGPS_PAN_X_MAX * 0.4f);
    _CamPosOffset.y = std::clamp(_CamPosOffset.y, HUDGPS_PAN_Y_MIN * 0.4f, HUDGPS_PAN_Y_MAX * 0.4f);
    if (!_Vis.IsFlag(CHUDGPSVis::VISIBLE) || !_pParent) {
        if (_bGPSInitialized) {
            _ZoomLevel = 0.0f;
            _CamPosOffset = ZeroVector2(0.0f, 0.0f);
        }
        _bGPSInitialized = false;
        return;
    }
    if (!_bGPSInitialized) {
        _CamPosOffsetVel = ZeroVector2(0.0f, 0.0f);
        _CamPosOffset = ZeroVector2(0.0f, 0.0f);
        _DesiredCamPosOffset = ZeroVector2(0.0f, 0.0f);
        _ZoomLevelVel = 0.0f;
        _ZoomLevel = 0.0f;
        _DesiredZoomLevel = 0.0f;
        InitializeIcons();
        UpdateDynamicIcons();
        _bGPSInitialized = true;
        return;
    }
    UpdateDynamicIcons();
    if (!_pHuman || !_pHuman->_pAISoldier || _pHuman->_pAISoldier->_pCore != CHUDCmd::Get()._pViewedCore ||
            g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroCamera *pCamera = pVideo->_pCamera;
    if (g_HUDStateMachine->_pState == &g_HUDStateMachine->_HUDStateGPS) {
        g_CameraManager->_CameraBlend._Zoom = GetZoomScale(_ZoomLevel);
        g_CameraManager->_CameraBlend._ZoomTarget = g_CameraManager->_CameraBlend._Zoom;
    }
    ZeroMatrix view = pVideo->_mViewMatrix;
    view.posit___.z += _CamPosOffset.x;
    view.posit___.y += _CamPosOffset.y;
    pVideo->SetViewMatrix(view);
    pCamera->UpdateWorldMatrix(true);
}

void CHUDGPS::UpdateDynamicIcons() {
    g_dynamicIconList.DeleteAll();
    InitializeReporting(HUDObjectiveColor);
    InitializeObjectives(HUDObjectiveColor);
}

// The map's place in the world: from its north west corner along its north and its east edge
ZeroMatrix CHUDGPS::CalcMat() {
    const CHUDGPSManager &gps = CHUDGPSManager::Get();
    if (!gps._pLocatorNW || !gps._pLocatorNE || !gps._pLocatorSE)
        return GetIdentityMatrix();
    const ZeroVector3 nw = gps._pLocatorNW->_WorldMtx.posit___;
    const ZeroVector3 ne = gps._pLocatorNE->_WorldMtx.posit___;
    const ZeroVector3 east = ne - nw, south = ZeroVector3(gps._pLocatorSE->_WorldMtx.posit___) - ne;
    const ZeroVector3 up = south.Cross(east);
    ZeroVector3 right = east.Cross(up);
    right.Normalize();
    ZeroMatrix mat;
    mat.front___ = ZeroVector4(east.x, east.y, east.z, 0.0f);
    mat.up___ = ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f);
    right = right * south.GetLength();
    mat.right___ = ZeroVector4(right.x, right.y, right.z, 0.0f);
    mat.posit___ = ZeroVector4(nw.x, nw.y, nw.z, 1.0f);
    return mat;
}

ZeroMatrix CHUDGPS::CalcTextMat(const ZeroMatrix &Reference, ZeroPoint<float> GPSDims) {
    ZeroVector3 up = Reference.up___, front = Reference.front___, right = Reference.right___;
    up.Normalize();
    front.Normalize();
    right.Normalize();
    ZeroMatrix mat;
    mat.front___ = ZeroVector4(up.x, up.y, up.z, 0.0f);
    mat.up___ = ZeroVector4(-right.x * GPSDims.x, -right.y * GPSDims.x, -right.z * GPSDims.x, 0.0f);
    mat.right___ = ZeroVector4(front.x * GPSDims.y, front.y * GPSDims.y, front.z * GPSDims.y, 0.0f);
    mat.posit___ = Reference.posit___;
    return mat;
}

void CHUDGPS::AttachToSoldier(CHuman *pHuman) {
    if (!_pGPSAsset)
        return;
    _pHuman = pHuman;
    if (!pHuman) {
        if (_pParent)
            _pGPSAsset->Detach();
        _pParent = nullptr;
    } else if (!_pParent) {
        _pParent = pHuman->Find("Left_Grab_Bone");
        if (_pParent)
            _pGPSAsset->Attach(_pParent);
    }
}

void CHUDGPS::ZoomControl(float analog) {
    if (_bGPSInitialized)
        _DesiredZoomLevel = analog * 0.4f;
}

void CHUDGPS::PanControl(float x, float y) {
    if (!_bGPSInitialized)
        return;
    // The original moves by this much for each of its pictures
    const float speed = (1.0f - _ZoomLevel * 0.5f) * 0.0066f * (ZeroTime::GetVisTime()._fCurrentStep / 0.033f);
    if (std::fabs(x) > 0.5f)
        _DesiredCamPosOffset.x -= speed * (x - (x < 0.0f ? -0.5f : 0.5f)) * 2.0f;
    if (std::fabs(y) > 0.5f)
        _DesiredCamPosOffset.y -= speed * (y - (y < 0.0f ? -0.5f : 0.5f)) * 2.0f;
    _DesiredCamPosOffset.x = std::clamp(_DesiredCamPosOffset.x, HUDGPS_PAN_X_MIN * 0.4f, HUDGPS_PAN_X_MAX * 0.4f);
    _DesiredCamPosOffset.y = std::clamp(_DesiredCamPosOffset.y, HUDGPS_PAN_Y_MIN * 0.4f, HUDGPS_PAN_Y_MAX * 0.4f);
}

CHUDGPS::CHUDGPS()
    : _pGPSAsset(nullptr), _cameraAngle(0.0f), _pParent(nullptr), _pHuman(nullptr), _ZoomLevel(0.0f),
      _DesiredZoomLevel(0.0f), _ZoomLevelVel(0.0f), _CamPosOffset(0.0f, 0.0f), _DesiredCamPosOffset(0.0f, 0.0f),
      _CamPosOffsetVel(0.0f, 0.0f), _bReportingMode(false), _bGPSInitialized(false) {}

void CHUDGPS::SubmitMap(ZeroCamera *pCam, ZeroMaterial *pMaterial, HUDTeamData *pHUDTeamData) {
    const ZeroMatrix mat = CalcMat();
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->SetMatrices(&mat, 1);
    pVideo->OverrideState(ZERO_RENDERSTATE_ZFUNC, 0x207);
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = pViewed ? pViewed->GetAISoldier() : nullptr;
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    if (pTeam && pTeam->_pLeaderAI && pTeam->_pLeaderAI->GetAISoldier()) {
        _Vis.SetIconColor(ZeroColor(255, 255, 0, 128));
        _Vis.SubmitCone(pCam, HUD_GPS_SOLID, pTeam->GetLeader()->GetWorldPos(), 0.1f, _cameraAngle, 0.86f);
    }
    for (const ZeroList<CHUDGPSIconInfo *> *pList : {&g_IconList, &g_dynamicIconList}) {
        for (const auto *pNode = pList->GetFirst(); pNode; pNode = pNode->GetNext()) {
            CHUDGPSIconInfo *pIcon = pNode->info;
            _Vis.SetIconColor(pIcon->_Color);
            _Vis.SetIconDims(pIcon->GetScreenDims(_ZoomLevel));
            _Vis.SubmitIcon(pCam, pIcon->_Icon, pIcon->GetScreenPos(_ZoomLevel), 0);
        }
    }
    pVideo->ClearOverride(ZERO_RENDERSTATE_ZBIAS);
    pVideo->ClearOverride(ZERO_RENDERSTATE_ZFUNC);
}

void CHUDGPS::InitializeIcons() {
    g_IconList.DeleteAll();
    InitializeFriendlySoldiers(HUDFriendlyColor);
    InitializeFriendlyVehicles(HUDFriendlyColor);
    InitializeDeadFriendlies(HUDSoldierDownColor);
    InitializeNonPlayerIcons();
    InitializeSavePoints(HUDSavePointColor);
    InitializeCasevac(HUDCasevacColor);
    InitializeSpawnPoints(HUDEnemyColor);
}

CHUDGPSIconInfo *CHUDGPS::CreateIcon(THUDGPSIcon icon, ZeroVector3 pos, ZeroColor color, ZeroPoint<float> dims,
        int justifyFlags, CHUDGPSIconInfo *pParent, bool bDynamic) {
    CHUDGPSIconInfo *pInfo = new CHUDGPSIconInfo;
    pInfo->_Icon = icon;
    pInfo->_Pos = pos;
    pInfo->_Color = color;
    pInfo->_Dims = dims;
    pInfo->_JustifyFlags = justifyFlags;
    pInfo->_pParent = pParent;
    (bDynamic ? g_dynamicIconList : g_IconList).Append(pInfo);
    return pInfo;
}

void CHUDGPS::InitializeFriendlySoldiers(ZeroColor &color) {
    ZeroList<CAITeamHandle> handles;
    const ZeroList<CCore *> &cores = CPlayerManager::Get().GetLocalPlayer()->_controlledCoreList;
    for (const auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAIActor *pActor = pNode->info->_pActor;
        if (!pActor || pActor->IsOut() || !pActor->GetTeam())
            continue;
        const CAITeamHandle handle = pActor->GetTeamHandle();
        if (handles.CalcIndex(handle) < 0)
            handles.Append(handle);
    }
    for (const auto *pNode = handles.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAITeam *pTeam = CAIManager::Get()._teamHandleManager.FindAITeam(pNode->info);
        if (!pTeam || !pTeam->_pLeaderAI || !pTeam->_pLeaderAI->GetAISoldier())
            continue;
        if (pTeam->_bSplit) {
            InitializeTeamIcon(color, pTeam->_pBuddyTeams[0]);
            InitializeTeamIcon(color, pTeam->_pBuddyTeams[1]);
        } else {
            InitializeTeamIcon(color, pTeam);
        }
    }
}

void CHUDGPS::InitializeTeamIcon(ZeroColor &color, CAITeam *pAITeam) {
    if (!pAITeam || !pAITeam->_pLeaderAI || !pAITeam->_pLeaderAI->GetAISoldier())
        return;
    int soldiers = pAITeam->_Soldiers.GetCount();
    for (CAIBuddyTeam *pBuddies : pAITeam->_pBuddyTeams)
        if (pBuddies)
            soldiers += pBuddies->GetSoldierCount(false);
    THUDGPSIcon icon = soldiers >= 3 ? HUD_GPS_FIRETEAM : soldiers == 2 ? HUD_GPS_BUDDYTEAM : HUD_GPS_SINGLESOLDIER;
    int down = 0;
    for (const auto *pNode = pAITeam->_Soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAISoldier *pSoldier = pNode->info->GetAISoldier();
        if (pSoldier && (pSoldier->IsDead() || pSoldier->IsKOd()))
            down++;
    }
    if (down == soldiers)
        return;
    THUDGPSIcon label = HUD_GPS_ICON_NONE;
    if (pAITeam->IsAlpha())
        label = HUD_GPS_LABELA;
    if (pAITeam->IsBravo())
        label = HUD_GPS_LABELB;
    if (pAITeam->IsCharlie())
        label = HUD_GPS_LABELC;
    if (pAITeam->IsDelta())
        label = HUD_GPS_LABELD;
    if (IsSquadInterface()) {
        if (label == HUD_GPS_ICON_NONE)
            return;
    } else {
        icon = static_cast<THUDGPSIcon>(static_cast<int>(HUD_GPS_OPFORA) + CHUDDPad::Get().GetIndividual(pAITeam->GetLeader()->_pCore));
        label = HUD_GPS_ICON_NONE;
    }
    const ZeroPoint<float> dims = HUD_GPS_IconDims[icon];
    CHUDGPSIconInfo *pParent = CreateIcon(icon, pAITeam->_pLeaderAI->GetAISoldier()->GetWorldPos(), color, dims, 0x22,
            nullptr, false);
    if (label != HUD_GPS_ICON_NONE)
        CreateIcon(label, ZeroVector3(1.0f, 0.0f, 0.5f), color, dims, 0x22, pParent, false);
}

void CHUDGPS::InitializeFriendlyVehicles(ZeroColor &color) {
    ZeroList<CCore *> vehicles;
    CAIManager::Get().GetVehicleTargetList(vehicles);
    CFactionManager &factions = CFactionManager::Get();
    for (const auto *pNode = vehicles.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAIVehicle *pAIVehicle = pNode->info->GetAIVehicle();
        CVehicle *pVehicle = pAIVehicle ? pAIVehicle->GetVehicle() : nullptr;
        if (!pVehicle || !pVehicle->_pAIVehicle ||
                factions.GetFactionCRC(pVehicle->_pAIVehicle) != factions.GetLocalPlayerFactionCRC())
            continue;
        THUDGPSIcon icon = GetVehicleIcon(pVehicle);
        THUDGPSIcon label = HUD_GPS_ICON_NONE;
        if (pVehicle->_crcGroup == factions.GetLocalAlpha())
            label = HUD_GPS_LABELA;
        else if (pVehicle->_crcGroup == factions.GetLocalBravo())
            label = HUD_GPS_LABELB;
        else if (pVehicle->_crcGroup == factions.GetLocalCharlie())
            label = HUD_GPS_LABELC;
        else if (pVehicle->_crcGroup == factions.GetLocalDelta())
            label = HUD_GPS_LABELD;
        if (IsSquadInterface()) {
            if (label == HUD_GPS_ICON_NONE)
                break;  // the original leaves out the vehicles after it too
        } else {
            icon = static_cast<THUDGPSIcon>(static_cast<int>(HUD_GPS_OPFORA) + CHUDDPad::Get().GetIndividual(pVehicle->_pAIVehicle->_pCore));
            label = HUD_GPS_ICON_NONE;
        }
        const ZeroPoint<float> dims = HUD_GPS_IconDims[icon];
        CHUDGPSIconInfo *pParent = CreateIcon(icon, pVehicle->_WorldMtx.posit___, color, dims, 0x22, nullptr, false);
        if (label != HUD_GPS_ICON_NONE)
            CreateIcon(label, ZeroVector3(1.0f, 0.0f, 0.5f), color, dims, 0x22, pParent, false);
    }
}

void CHUDGPS::InitializeDeadFriendlies(ZeroColor &color) {
    const ZeroList<CCore *> &dead = CScriptManager::Get()._DeadPeople;
    for (const auto *pNode = dead.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAISoldier *pAISoldier = pNode->info->GetAISoldier();
        CHumanScript *pScript = pAISoldier ? static_cast<CHumanScript *>(pAISoldier->_pCore->_pScript) : nullptr;
        if (!pScript || pScript->GetGroupMemberScript()->_eController != CEntityScript::CONTROLLER_HUMAN ||
                !pAISoldier->IsOut() || pAISoldier->_bSecure)
            continue;
        const CSoldier *pSoldier = pAISoldier->_pSoldier->GetSoldier();
        if (pSoldier && pSoldier->_bBody)
            continue;
        CreateIcon(HUD_GPS_OBJECTIVE, pAISoldier->GetFeetPos(), color, HUD_GPS_IconDims[HUD_GPS_OBJECTIVE], 0x22,
                nullptr,
                false);
    }
}

void CHUDGPS::InitializeNonPlayerIcons() {
    CHUDActorDataManager &data = CHUDActorDataManager::Get();
    if (!data._Count)
        return;
    for (CHUDActorData *pData = data.GetActorDataHeadHostile(); pData; pData = pData->GetNextHostile()) {
        // Where any team saw it last
        float time = 30.0f;
        ZeroVector3 pos(0.0f, 0.0f, 0.0f);
        for (int i = 1; i < CHUDActorData::ARRAY_SIZE; i++) {
            const CHUDActorData::CTeamInfo &info = pData->_TeamInfo[i];
            if (info._TimeSinceLastVisible < time) {
                time = info._TimeSinceLastVisible;
                pos = info._LastKnownPos;
            }
        }
        CAIActor *pActor = pData->_pCore ? pData->_pCore->_pActor : nullptr;
        if (!pActor || time >= 30.0f)
            continue;
        CAITeam *pTeam = pActor->GetTeam();
        if (pTeam && (pTeam->IsAlpha() || pTeam->IsBravo() || pTeam->IsCharlie() || pTeam->IsDelta()))
            continue;
        CCore *pViewed = CHUDCmd::Get()._pViewedCore;
        const ZeroColor color = !pViewed || pActor->IsHostileTo(pViewed->GetSide()) ? HUDEnemyColor : HUDFriendlyColor;
        THUDGPSIcon icon = pActor->GetSoldierPtr() ? HUD_GPS_SINGLESOLDIER : HUD_GPS_ICON_NONE;
        if (CAIVehicle *pAIVehicle = pActor->GetVehiclePtr()) {
            const CVehicle *pVehicle = pAIVehicle->GetVehicle();
            if (!pVehicle || !pVehicle->_pPhysicalVehicle)
                continue;
            icon = GetVehicleIcon(pVehicle);
        }
        CreateIcon(icon, pos, color, HUD_GPS_IconDims[icon], 0x22, nullptr, false);
    }
}

void CHUDGPS::InitializeObjectives(ZeroColor &color) {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CObjectiveManager &objectives = CObjectiveManager::Get();
    const ZeroPoint<float> dims = HUD_GPS_IconDims[HUD_GPS_OBJECTIVE];
    int index = 0;
    for (const auto *pNode = objectives._ObjectiveList.GetFirst(); pNode; pNode = pNode->GetNext(), index++) {
        CObjectiveManager::CObjective *pObjective = pNode->info;
        if (!pObjective->IsObjectiveActive() || !pObjective->CanSee(pViewed))
            continue;
        color.a = pObjective->IsObjectiveSecondary() ? 128 : 255;
        CHUDGPSIconInfo *pParent = CreateIcon(HUD_GPS_OBJECTIVE, pObjective->GetObjectivePos(), color, dims, 0x42,
                nullptr,
                true);
        if (objectives._View->_bObjectiveMode && CObjectiveManager::_View->_selectedIndex == index)
            CreateIcon(HUD_GPS_LARGECIRCLE, ZeroVector3(0.5f, 0.0f, 0.5f), HUDLargeCircleColor, dims * 2.0f, 0x42,
                    pParent,
                    true);
    }
}

void CHUDGPS::InitializeSavePoints(ZeroColor &color) {
    for (const auto *pNode = CSavePointManager::Get().GetFirst().GetNode(); pNode; pNode = pNode->GetNext()) {
        const CSavePoint *pPoint = pNode->info;
        if (pPoint->_bEnabled && pPoint->_pBox->_pScriptData)
            CreateIcon(HUD_GPS_OBJECTIVE, pPoint->_pBox->GetScriptData()->_Matrix.posit___, color,
                    HUD_GPS_IconDims[HUD_GPS_OBJECTIVE], 0x42, nullptr, false);
    }
}

void CHUDGPS::InitializeCasevac(ZeroColor &color) {
    for (const auto *pNode = CCASEVACManager::Get().GetFirst().GetNode(); pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCasevac = pNode->info;
        if (!pCasevac->_bEnabled)
            continue;
        CAISoldier *pMedic = pCasevac->_pMedic ? pCasevac->_pMedic->GetAISoldier() : nullptr;
        if ((pMedic && !pMedic->IsOut()) || pCasevac->_bAutoHeal || pCasevac->_pCasualtyDest) {
            const ZeroPoint<float> dims = HUD_GPS_IconDims[HUD_GPS_CASEVAC];
            CHUDGPSIconInfo *pParent = CreateIcon(HUD_GPS_CASEVAC, pCasevac->_Position, color, dims, 0x42, nullptr,
                    false);
            CreateIcon(HUD_GPS_CCP, ZeroVector3(1.0f, 0.0f, 0.5f), color, dims, 0x42, pParent, false);
        } else if (pCasevac->HasAmmoSource() || pCasevac->_bAutoRefill) {
            CreateIcon(HUD_GPS_SMALLARMS, pCasevac->_Position, color, HUD_GPS_IconDims[HUD_GPS_SMALLARMS], 0x22,
                    nullptr,
                    false);
        }
    }
}

void CHUDGPS::InitializeSpawnPoints(ZeroColor &color) {
    const ZeroPoint<float> dims = HUD_GPS_IconDims[HUD_GPS_OBJECTIVE];
    ZeroList<CSpawnNode> &nodes = CSpawnManager::Get()._SpawnNodeList;
    for (auto *pNode = nodes.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CSpawnNode &node = pNode->info;
        if (!node._bDestructible)
            continue;
        CHUDGPSIconInfo *pParent = CreateIcon(HUD_GPS_OBJECTIVE, node._pPath->GetLocator(0)->_position,
                ZeroColor(0, 0, 0, 255), dims, 0x42, nullptr, false);
        CreateIcon(HUD_GPS_CUBBYHOLE, ZeroVector3(0.5f, 0.0f, 0.25f), color, dims * 0.45f, 0x22, pParent, false);
        if (node._eStatus == CSpawnNode::DESTROYED)
            CreateIcon(HUD_GPS_CROSSOUT, ZeroVector3(0.5f, 0.0f, 0.5f), color, dims, 0x42, pParent, false);
    }
}

void CHUDGPS::InitializeReporting(ZeroColor &color) {
    ZeroList<ZeroVector3> selected, unselected;
    CReportingManager *pReports = CReportingManager::s_pReportingManager;
    pReports->GetWaypointLists(selected, unselected);
    const ZeroPoint<float> dims = HUD_GPS_IconDims[HUD_GPS_RADIO];
    const ZeroColor black(0, 0, 0, 255);
    for (const auto *pNode = selected.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CHUDGPSIconInfo *pParent = CreateIcon(HUD_GPS_RADIO, pNode->info, black, dims, 0x42, nullptr, true);
        if (pReports->_View->_bReportingMode)
            CreateIcon(HUD_GPS_LARGECIRCLE, ZeroVector3(0.5f, 0.0f, 0.5f), HUDLargeCircleColor, dims * 2.0f, 0x42,
                    pParent,
                    true);
    }
    for (const auto *pNode = unselected.GetFirst(); pNode; pNode = pNode->GetNext())
        CreateIcon(HUD_GPS_RADIO, pNode->info, black, dims, 0x42, nullptr, true);
}

void CHUDGPS::CenterOnLocation(ZeroVector3 &vec) {
    const ZeroPoint<float> pos = CHUDGPSVis::TransformWorldToGPSScreen(vec);
    _DesiredCamPosOffset.x = (HUDGPS_PAN_X_MAX - HUDGPS_PAN_X_MIN) * pos.x + HUDGPS_PAN_X_MIN;
    _DesiredCamPosOffset.y = (HUDGPS_PAN_Y_MAX - HUDGPS_PAN_Y_MIN) * pos.y + HUDGPS_PAN_Y_MIN;
}

const CHuman *CHUDGPS::GetSoldier() const {
    return _pHuman;  // inlined
}

CHUDGPSVis &CHUDGPS::GetVis() {
    return _Vis;  // inlined
}

CHUDGPSIconInfo::CHUDGPSIconInfo()
    : _Icon(HUD_GPS_ICON_NONE), _Pos(0.0f, 0.0f, 0.0f), _Dims(1.0f, 1.0f), _Color(0, 0, 0, 255), _JustifyFlags(0x22),
      _pParent(nullptr) {}  // inlined

}  // namespace fswth
