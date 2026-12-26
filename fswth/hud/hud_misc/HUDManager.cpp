#include "fswth/hud/hud_misc/HUDManager.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/camera/CameraDefs.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/CHUDIncomingFireIndicator.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveIndicator.h"
#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDSafeAreaDisplay.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/hud/hud_misc/HUDTeamDataManager.h"
#include "fswth/hud/hud_util/CHUDFrame.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hud_util/HUDPanelManager.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputCallbackManager.h"
#include "fswth/input/InputSysDefs.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/input/InputLogical.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Constants.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/touch_buttons.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

[[maybe_unused]] static bool s_bLoadSave;
[[maybe_unused]] static CCore *s_pLoadedCore;
[[maybe_unused]] static CRC s_LoadedCRC;

void HUDManager::EarlySetup() {
    local_players::ForEach([] {
        CHUDCmd &command = CHUDCmd::Get();
        if (!command._bInitialized) {
            g_HUDStateMachine->SetDefaultState();
            command._bInitialized = true;
            command._bStickyZoom = false;
        }
    });
    s_bLoadSave = false;
}

bool HUDManager::IsEarlySetup() {
    return CHUDCmd::Get()._bInitialized;
}

// Of the current player. What all of them share is the first one's to set up, to keep going and to clean up
static void SetupPlayer() {
    if (!local_players::Current()) {
        HUDConfig.SetupUsingDefaults();
        CHUDTexGroups::Get().Initialize();
    }
    g_HUD->Setup();
    if (!local_players::Current()) {
        g_HUDSubtitleManager.Setup();
        g_TopMovieSubtitleManager.Setup();
        g_BottomMovieSubtitleManager.Setup();
    }
    g_HUDPanelManager->Setup();
    g_HUDIconManager->Setup();
    MovementCursor().Init();
    g_HUDContextSensitiveDisplay->Setup();
    g_HUDCursorVehicleMove->Init();
    CTargetCursor::Get().Setup();
    CHUDActorDataManager::Get().Cleanup();
    CHUDGPSManager::Get().Setup();
    CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"));
    HUDObjectiveBox->Setup();
    HUDObjectiveBox->SetFont(pFont);
    CHUDCmd::Get().InitHandlerSetup();
    g_HUDCursorPrecisionFire->Setup();
    g_HUDRadialMenu->Setup();
    g_HUDRadar->Setup();
    CHUDDPad::Get().Initialise();
    if (!local_players::Current())
        CHUDFrame::Setup();

    g_HUDSubtitleTicker.SetPos(s_HUD_SubtitleTickerPos);
    g_HUDSubtitleTicker.SetSpace(s_HUD_SubtitleTickerSpace);
    g_HUDSubtitleTicker.SetColor(s_HUD_SubtitleTickerColor);
    g_HUDSubtitleTicker.SetSpeed(s_HUD_SubtitleTickerSpeed);
    g_HUDSubtitleTicker.SetFont(pFont);
    g_HUDMessageTicker->SetPos(s_HUD_MessageTickerPos);
    g_HUDMessageTicker->SetSpace(s_HUD_MessageTickerSpace);
    g_HUDMessageTicker->SetColor(s_HUD_MessageTickerColor);
    g_HUDMessageTicker->SetSpeed(s_HUD_MessageTickerSpeed);
    g_HUDMessageTicker->SetFont(pFont);
    g_InputSysRumbleManager->_bRumbleEnabled2 = true;
}

void HUDManager::Setup() {
    split_screen::ForEachWindow(SetupPlayer);
}

// inlined
static void SetSpectatorFactionIfNone(CPlayer *pPlayer) {
    const CRC name = *CPlayerManager::Get()._spectatorFactionCRC;
    if (name == CRC() || name == FACTION_CLEAR)
        CPlayerManager::Get().SetSpectatorFactionName(pPlayer->_cFactionName);
}

static void ViewTeam(CAITeam *pTeam) {
    CAISoldier *pLeader = pTeam->GetLeader();
    if (!pLeader || !pLeader->_pSoldier)
        return;
    g_CameraManager->_CameraMain.SetReferenceObject(pLeader->_pSoldier, true);
    g_CameraManager->_CameraMain.CutToFacing(pLeader->_pSoldier->_WorldMtx.front___, CAMERA_SOLDIER_PAN_CORRECTION);
    g_HUD->SetTeam(pTeam, true, true);
}

static void ViewVehicle(CCore *pCore) {
    CHUDCmd::Get().SetViewedCore(pCore, false, true, true, true);
}

// The player's first unit: the first team or vehicle of the first group of their slot, or of all they control.
static void ViewFirstUnit() {
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    if (!pPlayer)
        return;
    if (pPlayer->_bIsSpectator) {
        g_HUD->SetSpectatorMode(HUD_SPECTATOR_MODE_PERMANENT);
        CSettings &settings = CSettings::Get();
        const CamLevel &level = CCampaignManager::Get().GetCampaign(settings._currentCampaign).GetLevel(settings._currentLevel);
        CPlayerManager::Get().SetSpectatorFactionName(CRC(level.factions[0].name));
    } else {
        SetSpectatorFactionIfNone(pPlayer);
    }

    CFaction *pFaction = CFactionManager::Get().GetFaction(pPlayer->_cFactionName);
    if (pFaction && pFaction->_bUseSquadInterface) {
        auto *pSlotNode = pPlayer->_slotList.GetFirst();
        if (!pSlotNode || !pSlotNode->info)
            return;
        auto *pNameNode = pSlotNode->info->_GroupNames.GetFirst();
        if (!pNameNode)
            return;
        CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(pNameNode->info);
        if (CAITeam *pTeam = CGroupManager::Get().FindTeamByGroup(pNameNode->info)) {
            ViewTeam(pTeam);
        } else if (pGroup) {
            CCore *pVehicleCore = nullptr;
            for (auto *pNode = pGroup->_coreList.GetFirst(); pNode; pNode = pNode->GetNext())
                if (pNode->info->_eType == CCore::CT_VEHICLE)
                    pVehicleCore = pNode->info;
            if (pVehicleCore)
                ViewVehicle(pVehicleCore);
        }
        return;
    }

    while (true) {
        const ZeroList<CCore *> &cores = CPlayerManager::Get().GetViewableCoreList(g_HUD->IsSpectatorMode());
        for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext()) {
            CCore *pCore = pNode->info;
            CAISoldier *pAISoldier = pCore->GetAISoldier();
            if (pAISoldier && !pAISoldier->IsOut() && pAISoldier->GetTeam() && pAISoldier->GetTeam()->GetLeader()) {
                ViewTeam(pAISoldier->GetTeam());
                return;
            }
            if (pCore->_eType == CCore::CT_VEHICLE && !pCore->GetAIVehicle()->IsOut()) {
                ViewVehicle(pCore);
                return;
            }
        }
        if (g_HUD->IsSpectatorMode() || !CNetState::Get().IsMultiplayer())
            return;
        g_HUD->SetSpectatorMode(HUD_SPECTATOR_MODE_WAITING);
    }
}

void HUDManager::SetupFinalize() {
    split_screen::ForEachWindow(ViewFirstUnit);
}

// A save has the view of one player: of who leads that man
static void FinalizePlayer() {
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    const bool bOther = CNetState::Get().IsMultiplayer() ? !s_pLoadedCore || s_pLoadedCore->_pControllingPlayer != pPlayer :
                                                           local_players::Current() != 0;
    if (s_bLoadSave && bOther) {
        ViewFirstUnit();
    } else if (s_bLoadSave) {
        if (s_pLoadedCore)
            CHUDCmd::Get().SetViewedCore(s_pLoadedCore, false, true, true, true);
        else
            ViewFirstUnit();
        MovementCursor()._SelectedTeam = s_LoadedCRC;
    }
    if (pPlayer)
        SetSpectatorFactionIfNone(pPlayer);
}

void HUDManager::FinalizeLoad() {
    split_screen::ForEachWindow(FinalizePlayer);
}

static void CleanupPlayer() {
    if (!CHUDCmd::Get()._bInitialized)
        return;
    CPlayerManager::Get().SetSpectatorFactionName(CRC());
    HUDRadialPrototypeManager::Get()._PrototypeList.RemoveAll();
    g_HUDRadar->Cleanup();
    CHUDGPSManager::Get().Cleanup();
    CTargetCursor::Get().Cleanup();
    g_HUDCursorPrecisionFire->Cleanup();
    CHUDActorDataManager::Get().Cleanup();
    // The original leaves these with men of the mission that is gone, and asks them when the next one's men come
    CHUDDesignatorManager::Get().Cleanup();
    g_HUDCursorVehicleMove->Cleanup();
    g_HUDIconManager->Cleanup();
    g_HUDPanelManager->Cleanup();
    g_HUDRadialMenu->Cleanup();
    if (!local_players::Current())
        g_HUDSubtitleTicker.Clear();
    g_HUDMessageTicker->Clear();
    g_HUD->Cleanup();
    CHUDCmd::Get().Cleanup();
    CHUDDPad::Get().Cleanup();
    g_HUDContextSensitiveDisplay->Cleanup();
    MovementCursor().Destroy();
    if (!local_players::Current()) {
        CHUDFrame::Cleanup();
        CHUDTexGroups::Get().Cleanup();
        g_HUDSubtitleManager.Cleanup();
    }
    g_HUDStateMachine->Cleanup();
}

void HUDManager::Cleanup() {
    // The first one last: what is shared goes with them
    for (int player = local_players::Count() - 1; player >= 0; player--) {
        local_players::Scope scope(player);
        CleanupPlayer();
    }
}

void HUDManager::Update(float dt) {
    const bool bShared = !local_players::Current();
    CHUDCmd::Get().Update(dt);
    g_HUD->Update(dt);
    if (bShared)
        g_HUDSubtitleManager.Update(dt);
    CHUDActorDataManager::Get().Update(dt);
    g_HUDStateMachine->Update(dt);
    static const CRC cNoTeam("No Team");
    CAITeam *pTeam = g_HUD->GetTeam();
    CHUDDPad::Get().Update(dt, pTeam ? pTeam->_Label : cNoTeam);
    CHUDDesignatorManager::Get().Update(dt);
    CHUDGPSManager::Get().Update(dt);
    HUDObjectiveBox->Update(dt);
    CHUDIncomingFireIndMgr::Get().Update(dt);
    CTargetCursor::Get().Update(dt);
    g_HUDCursorPrecisionFire->Update(dt);
    if (bShared) {
        CCASEVACManager::Get().Update(dt);
        CSavePointManager::Get().Update(dt);
    }
    CHUDObjectiveIndicator::Get().Update(dt);
    g_HUDRadialMenu->Update(dt);
    if (bShared)
        g_HUDTeamDataManager.Update(dt);
    g_HUDRadar->Update(dt);
    g_HUDContextSensitiveDisplay->Update(dt);
    if (bShared)
        g_HUDSubtitleTicker.Update(dt);
    g_HUDMessageTicker->Update(dt);
}

void HUDManager::Submit() {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroCamera *pCam = pVideo->_pCamera;
    const bool bIronMan = CRulesManager::Get()._Difficulty == DIFFICULTY_IRON;
    CTargetCursor::Get().Submit(pCam);
    g_HUDCursorPrecisionFire->Submit(pCam);
    if (!bIronMan) {
        CCASEVACManager::Get().Submit(pCam);
        CHUDDesignatorManager::Get().Submit(pCam);
    }
    g_HUDCursorVehicleMove->Submit(pCam);
    CHUDObjectiveIndicator::Get().Render(pCam);
    g_HUDRadialMenu->Render(pCam);
    CHUDIncomingFireIndMgr::Get().Submit(pCam);
    g_HUDPanelManager->Submit();

    if (g_HUD->IsSpectatorMode() && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) &&
            !CScriptManager::Get()._bGameOver) {
        if (CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"))) {
            const wchar *pText = LocationGetString(g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT
                            ? CRC("code.spectator.permanent")
                            : CRC("code.spectator.temporary"));
            static const ZeroPoint<int> SPECTATOR_POS(320, 50);
            int width = 0, height = 0;
            pFont->CalcArea(pText, width, height, 0, -1);
            const int x = static_cast<int>(pVideo->_Width) * SPECTATOR_POS.x / 640 - width / 2;
            const int y = static_cast<int>(pVideo->_Height) * SPECTATOR_POS.y / 480;
            pFont->DrawEx(pText, static_cast<float>(x), static_cast<float>(y), width, height, ZeroColor::WHITE, 2,
                    ZeroColor(0xff000000), -1);
        }
    }
}

void HUDManager::SubmitCameraRelative() {
    ZeroCamera *pCam = ZeroVideo::GetVideo()->_pCamera;
    const bool bIronMan = CRulesManager::Get()._Difficulty == DIFFICULTY_IRON;
    HUDSafeAreaDisplay::Submit(pCam);
    touch_buttons::Submit();
    g_HUDIconManager->Submit();
    if (!CHUDCmd::Get().IsFlag(CHUDCmd::HIDE_DPAD_GUIDES) && !(s_UIOpt & 0x4000)) {
        CHUDCmd::Get()._BusyIndicator.Submit(pCam);
        CHUDDPad::Get().Submit(pCam);
    }
    HUDObjectiveBox->Submit(pCam, bIronMan);
}

void HUDManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, CHUDCmd::Get().GetViewedCore());
        pStream->WriteCRC(MovementCursor()._SelectedTeam);
    } else if (pass == LSP_LINK_LOAD) {
        s_bLoadSave = true;
        s_pLoadedCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        s_LoadedCRC = pStream->ReadCRC();
    }
}

void HUDManager::InputDigitalEventCallback(InputEventDigital &Event) {
    const InputLogicalDigital &item = Event._pCapture->_LogicalDigital[Event._DigitalID];
    if (CHUDCmd::Get().IsRequestingGPS() == 0.0f && (Event._Type & item._Event)) {
        bool (*pTest)() = InputCallbackManager::Get().GetTestActionCB(item._Action);
        if (pTest && pTest() && g_LogicalDigitalIDMap[Event._DigitalID]._fn)
            Event._bChanged = g_LogicalDigitalIDMap[Event._DigitalID]._fn(Event._PhysicalID, Event._DeviceID,
                    Event._DigitalID, item._Param, false, 0.0f);
    }
    if (Event._Type & 1) {
        if (Event._DigitalID == 0x54)
            CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_PAUSE_MENU;
        else if (Event._DigitalID == 0x55 && !g_HUD->IsSpectatorMode())
            CHUDCmd::Get().RequestReportingMode();
    }
}

void HUDManager::InputAnalogEventCallback(InputEventAnalog &Event) {
    const InputLogicalAnalog &item = Event._pCapture->_LogicalAnalog[Event._AnalogID];
    const float value = static_cast<float>(item._Value) * mission_mouse::AxisScale(Event._DeviceID);
    bool (*pTest)() = InputCallbackManager::Get().GetTestActionCB(item._Action);
    if (pTest && pTest() && g_LogicalAnalogIDMap[Event._AnalogID]._fn)
        g_LogicalAnalogIDMap[Event._AnalogID]._fn(Event._PhysicalID, Event._DeviceID, Event._AnalogID, item._Param,
                true, value);
}

// The zoom follows its button, except while it sticks or a precision shot is aimed.
void HUDManager::InputTickCallback(unsigned int dtMS) {
    const bool bZoom = g_CameraManager->_CameraMain._bZoom;
    const bool bButton = g_InputSysManager->_LogicalDigital[0x42]._bPhysical;
    HUDState *pState = g_HUDStateMachine->GetState();
    if (!bZoom && bButton) {
        CHUDCmd::Get()._bStickyZoom = false;
        HUDFacade::RequestZoom(true, false);
    } else if (bZoom && !bButton && pState != &g_HUDStateMachine->_HUDStatePrecision &&
            pState != &g_HUDStateMachine->_HUDStateVehiclePrecision && !CHUDCmd::Get()._bStickyZoom) {
        HUDFacade::RequestZoom(false, false);
    }
    if (!g_CameraManager->_CameraMain._bZoom)
        CHUDCmd::Get()._bStickyZoom = false;
}

}  // namespace fswth
