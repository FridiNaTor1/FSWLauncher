#include "fswth/hud/hudstate/HUDStateGPS.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UICompass.h"

namespace fswth {

[[maybe_unused]] static float GPS_FLYIN_WAIT = 3.0f;
static local_players::PerPlayer<bool> s_bTransparencies;

void HUDStateGPS::EnterSuperstate() {
    g_CameraManager->_CameraMain._bZoom = false;
    g_HUDIconManager->_bEnable = false;
    CHUDDesignatorManager::Get()._bZoom = true;
    CHUDDPad::Get()._hide = true;
    CUICompass::Get()._bEnable = false;
    *s_bTransparencies = CHuman::GetTransparencies();
    CHuman::SetTransparencies(false);
}

void HUDStateGPS::ExitSuperstate() {
    CCore *pGPSCore = CHUDCmd::Get()._pGPSCore;
    g_CameraManager->_CameraBlend._pBlendToMat = nullptr;
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY_OVERRIDE, CAMERA_ID_NONE);

    if (pGPSCore) {
        CAISoldier *pAISoldier = pGPSCore->GetAISoldier();
        if (pAISoldier && pAISoldier->_pSoldier && pAISoldier->_pSoldier->GetSoldier()) {
            CSoldier *pSoldier = pGPSCore->GetSoldier();
            pSoldier->_HideHead = false;
            pSoldier->_HideHeadDelay = 2;
            pSoldier->UpdateWorldMatrix(true);
        }
    }
    g_HUDIconManager->_bEnable = true;
    CHUDDesignatorManager::Get()._bZoom = false;
    CHUDDPad::Get()._hide = false;
    CUICompass::Get()._bEnable = true;

    if (CReportingManager::_View->_bQueuedMessage) {
        CReportingManager::_View->_bQueuedMessage = false;
        CNetCommands::Get().SendReportCommand(CReportingManager::_View->_QueuedIndex, CReportingManager::_View->_QueuedCRC);
    } else if (CCore *pCore = CHUDCmd::Get().GetViewedCore()) {
        if (CAISoldier *pAISoldier = pCore->GetAISoldier())
            CNetCommands::Get().SendSoldierGPSOrderEnd(pAISoldier);
    }
    CHuman::SetTransparencies(*s_bTransparencies);

    if (!CReplayManager::Get()._pPlaybackData) {
        CObjectiveManager::_View->_bSeenRequest = false;
        CObjectiveManager::_View->_bSeen = false;
    }
    CReportingManager::_View->_bSeenRequest = false;
    CReportingManager::_View->_bSeen = false;
}

HUDStateGPS::HUDStateGPS() {}

HUDStateGPS::~HUDStateGPS() {}

HUDSuperstate HUDStateGPS::GetSuperstate() const {
    return HUD_SUPERSTATE_GPS;
}

void HUDStateGPS::Enter() {}

void HUDStateGPS::Update(float dt) {}

void HUDStateGPS::Exit() {}

void HUDStateGPS::SetInputMap() {}

void HUDStateGPS::ReleaseInputMap() {}

void HUDStateGPS::HandleButton(THUDButtonEvent Event, int ButtonID) {}

void HUDStateGPS::HandleInputTick(unsigned int dtMS) {}

CRC HUDStateGPS::GetStateName() {
    return CRC("HUDStateGPS");
}

}  // namespace fswth
