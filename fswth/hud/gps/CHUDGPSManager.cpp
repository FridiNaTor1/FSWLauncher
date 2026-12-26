#include "fswth/hud/gps/CHUDGPSManager.h"

#include "engine/once.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/gps/CHUDGPS.h"
#include "fswth/hud/gps/CHUDGPSVis.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_misc/HUDTeamDataManager.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

static HUDTeamData *GetTeamData(CSoldier *pSoldier) {
    CAITeam *pTeam = pSoldier && pSoldier->_pAISoldier ? pSoldier->_pAISoldier->GetTeam() : nullptr;
    return pTeam ? pTeam->GetRoot()->_pHUDTeamData : nullptr;
}

CHUDGPSManager &CHUDGPSManager::Get() {
    return *fsw::Once([]() -> auto & {
        static local_players::PerPlayer<CHUDGPSManager> singleton;
        return singleton;
    });
}

bool CHUDGPSManager::Setup() {
    LoadMesh(&_GPSAsset, CRC("UI_GPSMap_01"), false);
    _GPSAsset.SetLocalMatrix(GetIdentityMatrix());
    _GPSAsset.UpdateWorldMatrix(true);
    _pLocatorNW = static_cast<ZeroObject *>(_GPSAsset.Find(CRC("HUD_GPS_locator_NW")));
    _pLocatorNE = static_cast<ZeroObject *>(_GPSAsset.Find(CRC("HUD_GPS_locator_NE")));
    _pLocatorSE = static_cast<ZeroObject *>(_GPSAsset.Find(CRC("HUD_GPS_locator_SE")));
    if (ZeroVideo *pVideo = ZeroVideo::GetVideo())
        _pVertexColorMaterial = pVideo->CreateMaterial(
                ZeroMaterialDesc(CRC("GPSVertexColorMaterial"), AttribData(0x514u), 0, nullptr, 0));
    _pFont = CUIFont::GetFont(CRC("CONSOLE"));
    for (HUDCircularListNode<HUDTeamData> *pNode = g_HUDTeamDataManager._TeamDataList._pNext;
            pNode != &g_HUDTeamDataManager._TeamDataList; pNode = pNode->_pNext) {
        CHUDGPS &gps = pNode->_pObject->_GPS;
        if (gps._pGPSAsset)
            gps._pGPSAsset->Release();  // the original loses it
        gps._pGPSAsset = CloneAsset();
    }
    _bInitialized = true;
    return _pLocatorNW && _pLocatorNE && _pLocatorSE;
}

ZeroObject *CHUDGPSManager::CloneAsset() {
    ZeroObject *pClone = static_cast<ZeroObject *>(_GPSAsset.CreateClone());
    pClone->PostProcess(&_GPSAsset);
    return pClone;
}

void CHUDGPSManager::SetupMapArea(WLDBoxTrigger *pTrigger) {
    const ZeroMatrix &m = pTrigger->matrix;
    _NorthVec = ZeroVector3(-m.right___.x, 0.0f, -m.right___.z);
    _EastVec = ZeroVector3(m.front___.x, 0.0f, m.front___.z);
    _MapCenter = ZeroVector3(m.posit___.x, 0.0f, m.posit___.z);
    _MapExtents = ZeroVector3(pTrigger->scaleX, 0.0f, pTrigger->scaleZ);
}

void CHUDGPSManager::Cleanup() {
    for (HUDCircularListNode<HUDTeamData> *pNode = g_HUDTeamDataManager._TeamDataList._pNext;
            pNode != &g_HUDTeamDataManager._TeamDataList; pNode = pNode->_pNext)
        pNode->_pObject->_GPS.Cleanup();
    if (_pVertexColorMaterial)
        _pVertexColorMaterial->Release();
    if (_GPSAsset.child)
        _GPSAsset.child->Detach();
    Clear();
}

void CHUDGPSManager::Submit(ZeroCamera *pCam) {
    if (!_pVertexColorMaterial)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->OverrideState(ZERO_RENDERSTATE_FOGENABLE, 0);
    for (HUDCircularListNode<HUDTeamData> *pNode = g_HUDTeamDataManager._TeamDataList._pNext;
            pNode != &g_HUDTeamDataManager._TeamDataList; pNode = pNode->_pNext)
        pNode->_pObject->_GPS.Submit(pCam, &_GPSAsset, _pVertexColorMaterial, _pFont, pNode->_pObject);
    pVideo->ClearOverride(ZERO_RENDERSTATE_FOGENABLE);
}

void CHUDGPSManager::Update(float dt) {
    for (HUDCircularListNode<HUDTeamData> *pNode = g_HUDTeamDataManager._TeamDataList._pNext;
            pNode != &g_HUDTeamDataManager._TeamDataList; pNode = pNode->_pNext)
        pNode->_pObject->_GPS.Update(dt);
}

void CHUDGPSManager::GrabGPS(CSoldier *pSoldier) {
    if (HUDTeamData *pData = GetTeamData(pSoldier)) {
        pData->_GPS.AttachToSoldier(pSoldier);
        pData->_GPS._Vis.SetFlag(CHUDGPSVis::VISIBLE, true);
    }
}

void CHUDGPSManager::ReleaseGPS(CSoldier *pSoldier) {
    if (HUDTeamData *pData = GetTeamData(pSoldier)) {
        pData->_GPS.AttachToSoldier(nullptr);
        pData->_GPS._Vis.ClearFlag(CHUDGPSVis::VISIBLE);
    }
}

void CHUDGPSManager::Clear() {
    _NorthVec = ZeroVector3(0.0f, 0.0f, -1.0f);
    _EastVec = ZeroVector3(1.0f, 0.0f, 0.0f);
    _MapCenter = ZeroVector3(0.0f, 0.0f, 0.0f);
    _MapExtents = ZeroVector3(200.0f, 0.0f, 200.0f);
    _pVertexColorMaterial = nullptr;
    _pFont = nullptr;
    _pLocatorNW = nullptr;
    _pLocatorNE = nullptr;
    _pLocatorSE = nullptr;
    _bInitialized = false;
}

bool CHUDGPSManager::IsGPSCameraEnabled() {
    const CHUDCmd &cmd = CHUDCmd::Get();
    return cmd._pGPSCore == cmd._pViewedCore && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE;
}

bool CHUDGPSManager::IsValid() const {
    return _bInitialized;  // inlined
}

void CHUDGPSManager::HandleMouseAxes(CHUDCmd &cmd, THUDAxes Axes, float x, float y, float dt) {}

void CHUDGPSManager::HandleStickAxes(CHUDCmd &cmd, THUDAxes Axes, float x, float y, float dt) {}

ZeroMaterial *CHUDGPSManager::GetVertexColorMaterial() {
    return _pVertexColorMaterial;  // inlined
}

const ZeroVector3 &CHUDGPSManager::GetNorthVec() const {
    return _NorthVec;  // inlined
}

const ZeroVector3 &CHUDGPSManager::GetEastVec() const {
    return _EastVec;  // inlined
}

const ZeroVector3 &CHUDGPSManager::GetMapCenter() const {
    return _MapCenter;  // inlined
}

const ZeroVector3 &CHUDGPSManager::GetMapExtents() const {
    return _MapExtents;  // inlined
}

ZeroObject *CHUDGPSManager::GetLocatorNW() const {
    return _pLocatorNW;  // inlined
}

ZeroObject *CHUDGPSManager::GetLocatorNE() const {
    return _pLocatorNE;  // inlined
}

ZeroObject *CHUDGPSManager::GetLocatorSE() const {
    return _pLocatorSE;  // inlined
}

CHUDGPSManager::CHUDGPSManager() {
    Clear();  // inlined
}

CHUDGPSManager::~CHUDGPSManager() {}

}  // namespace fswth
