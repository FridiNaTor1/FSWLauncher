#include "fswth/hud/hud_indicators/HUDRadar.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/CHUDActorData.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/ui/UICompass.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/utility/SmoothCD.h"

namespace fswth {

static ZeroPoint<float> IconDims = ZeroPoint<float>(16.0f, 16.0f);
static constexpr float s_TouchAround = 12.0f;
static ZeroColor s_bgColor = ZeroColor(0x60606060);
static ZeroColor s_enemyColor = ZeroColor(0xc0c01a00);
static ZeroColor s_neutralColor = ZeroColor(0xff323232);
static ZeroColor s_FlashColor = ZeroColor(0xffffffff);
local_players::PerPlayer<HUDRadar> g_HUDRadar;
static wchar s_ReinforcementsBuffer[128];
static wchar s_ActionBuffer[128];
static wchar s_CallInBuffer[128];

// The original's screen is always 4:3; the round map has the same size on a wider one.
static float GetRadarWidth() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    return std::min(static_cast<float>(pVideo->_Width), static_cast<float>(pVideo->_Height) * 4.0f / 3.0f);
}

static const ZeroList<CCore *> &GetControlledCores() {
    CPlayerManager &players = CPlayerManager::Get();
    return g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE ? players.GetLocalPlayer()->_controlledCoreList
                                                           : *players._SpectatorControlList;
}

static void Join(wchar (&dest)[128], const wchar *pFirst, const wchar *pSecond) {
    unsigned int n = 0;
    for (const wchar *p : {pFirst, pSecond})
        while (p && *p && n < 127)
            dest[n++] = *p++;
    dest[n] = 0;
}

static void SetPickAction(const wchar *pName, bool bReturn) {
    Join(s_ActionBuffer, LocationGetString(bReturn ? "Radar.Pick.return" : "Radar.Pick.select"), pName);
}

static bool IsViewedTeam(const CAITeamHandle &team) {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = pViewed ? pViewed->GetAISoldier() : nullptr;
    return pSoldier && pSoldier->GetTeamHandle() == team;
}

static int GetGroupIndex(const CRC &group) {
    CFactionManager &factions = CFactionManager::Get();
    return group == factions.GetLocalAlpha() ? 0 : group == factions.GetLocalBravo() ? 1 :
            group == factions.GetLocalCharlie() ? 2 : group == factions.GetLocalDelta() ? 3 : -1;
}

// What the menu says about the unit that is chosen
static void DescribeSelection(CAITeam *pTeam, const CAITeamHandle &handle, CCore *pVehicleCore) {
    const bool bSquad = CPlayerManager::Get().IsSquadControls();
    CHUDCmd &cmd = CHUDCmd::Get();
    if (pTeam && bSquad) {
        CRC key;
        if (pTeam->GetRoot() != pTeam && pTeam->GetRoot()->IsFullySplit() && pTeam->GetLeader()) {
            char name[32];
            std::snprintf(name, sizeof(name), ".BuddyTeam%d", pTeam->GetLeader()->GetBuddyTeamIndex() + 1);
            key = CalcLowerCRC(name, cmd.GetUITeamKeyShort(pTeam, 0).crc);
        } else {
            key = cmd.GetUITeamKeyLong(pTeam, 0);
        }
        SetPickAction(LocationGetString(key), IsViewedTeam(handle));
    } else if (pTeam && pTeam->GetLeader()) {
        SetPickAction(HUDSoldierDisplayName(pTeam->GetLeader()->_pSoldier), IsViewedTeam(handle));
    } else if (pVehicleCore) {
        const bool bViewed = cmd._pViewedCore == pVehicleCore;
        if (!bSquad) {
            SetPickAction(LocationGetString("code.vehicles.bmp"), bViewed);
            return;
        }
        // (Nothing for the first group: the original's too)
        const int group = GetGroupIndex(pVehicleCore->GetVehicle()->_crcGroup);
        if (group > 0)
            SetPickAction(LocationGetString(cmd.GetUITeamKeyLong(nullptr, group)), bViewed);
    }
}

static float GetDistanceXZSq(const ZeroVector3 &a, const ZeroVector3 &b) {
    const float x = a.x - b.x, z = a.z - b.z;
    return x * x + z * z;
}

static bool IsBuddyTeamReady(CAIBuddyTeam *pTeam) {
    if (!pTeam || !pTeam->GetLeader() || pTeam->GetLeader()->IsOut())
        return false;
    CGroupMemberScript *pScript = pTeam->GetLeader()->_pCore->GetGroupMemberScript();
    return !pScript->IsDespawning() && !pScript->IsSpawning();
}

static bool IsMouseIn(float x0, float x1, float y0, float y1) {
    const CUIPoint &mouse = CUIInputSystem::Get()._mousepos;
    const float x = static_cast<float>(mouse.x), y = static_cast<float>(mouse.y);
    return x0 <= x && x <= x1 && y0 <= y && y <= y1;
}

static bool IsMouseOn(const ZeroPoint<float> &pos, float right) {
    return IsMouseIn(pos.x - IconDims.x * 0.5f, pos.x + IconDims.x * right, pos.y - IconDims.y * 0.5f,
            pos.y + IconDims.y * 0.5f);
}

static ZeroColor Mix(ZeroColor a, ZeroColor b) {
    return ZeroColor((a.r + b.r) / 2, (a.g + b.g) / 2, (a.b + b.b) / 2, (a.a + b.a) / 2);
}

static void SubmitBlip(HUDStandardIcon &icon) {
    icon.SetVisible(true);
    icon.SetManagedIcon(false);
    icon.SetShadow(true);
    icon.SetShadowDist(1);
    icon.Submit();
}

static TIconDisplayType GetVehicleIcon(const CVehicle *pVehicle) {
    const CRC &type = pVehicle->_pPhysicalVehicle->_pData->_crcType;
    if (type == CRC(0x16ecbc8e))
        return HUD_RADAR_ICON_UNIT_BMP;
    return type == CRC(0x5c6a5881) ? HUD_RADAR_ICON_UNIT_APC : HUD_RADAR_ICON_UNIT_PERSONNELCARRIER;
}

static bool IsControllable(CAISoldier *pSoldier) {
    CAITeam *pTeam = pSoldier->GetTeam();
    if (CPlayerManager::Get().IsSquadControls())
        return pTeam && (pTeam->IsAlpha() || pTeam->IsBravo() || pTeam->IsCharlie() || pTeam->IsDelta());
    return static_cast<int>(CHUDDPad::Get().GetIndividual(pSoldier->_pCore)) < 4;
}

void HUDRadar::Setup() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float width = GetRadarWidth();
    _Backdrop.SetDisplayType(HUD_RADAR_ICON_SCREEN);
    _Backdrop.SetManagedIcon(false);
    _Backdrop.SetScreenPos(ZeroPoint<float>(static_cast<float>(pVideo->_Width) * 0.5f,
            static_cast<float>(pVideo->_Height) * 0.5f));
    _Backdrop.SetScreenDims(ZeroPoint<float>(width, width));
    _Backdrop.SetJustifyFlags(0x22);
    _Backdrop._Icon._Color = ZeroColor(255, 255, 255, 0);
    _Backdrop.SetBorder(true);
    if (const unsigned int points = DetermineMaxSpawnPoints())
        _SpawnPointArray.Init(new CSpawnPoint[points], points, 0);
    const unsigned int blips = _SpawnPointArray.GetMaxSize() + 0x30;
    _Blip.Init(new HUDStandardIcon[blips], blips, 0);
    _inputX = 0.0f;
    _inputY = 0.0f;
    _buttonCount = 0;
    _selectedSpawnIndex = 0;
    for (RadarButton &button : _buttonList)
        button = RadarButton();
    _bBlockSpawn = false;
    _fBlockSpawnTimer = 0.0f;
}

void HUDRadar::Cleanup() {
    _Backdrop.Cleanup();
    _SpawnPointArray.DeleteDataAndCleanup();
    _Blip.DeleteDataAndCleanup();
    _spawnMapData.Cleanup();
    _spawnCharacterList.RemoveAll();
    _bBlockSpawn = false;
    _fBlockSpawnTimer = 0.0f;
    Clear();
}

bool HUDRadar::SquadsRemaining() {
    for (const auto *pNode = GetControlledCores().GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAIVehicle *pVehicle = pNode->info->GetAIVehicle();
        if (pVehicle && !pVehicle->IsOut())
            return true;
    }
    const CAISquad *pSquad = CAIManager::Get().GetSquad(CFactionManager::Get().GetLocalPlayerFactionCRC());
    return pSquad && pSquad->_Teams.GetCount() > 0;
}


void HUDRadar::Update(float dt) {
    if (_selectCharacterTimer >= 0.0f)
        _selectCharacterTimer -= dt;
    const bool bSquads = SquadsRemaining();
    if (_bEnabled && !_bOpenLocked) {
        _TimeSinceEnabled += dt;
        if (_TimeSinceEnabled > 0.5f) {
            if (!_bVisible) {
                CCore *pViewed = CHUDCmd::Get()._pViewedCore;
                if (pViewed || !bSquads)
                    SelectCore(pViewed);
                CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_RADAR_MENU;
            }
            _bVisible = true;
        }
    }
    if (CAITeam *pTeam = _pSelectedTeam.GetAITeam())
        if (!pTeam->_pLeaderAI || !pTeam->_pLeaderAI->GetAISoldier())
            _pSelectedTeam = pTeam->GetRoot()->FindHandle();
    HandleAxes();
    UpdateRadius(dt);
    const float alpha = _bVisible ? 1.0f : 0.0f, step = dt * 4.0f;
    if (Zero_abs(alpha - _Alpha) > step)
        _Alpha += alpha < _Alpha ? -step : step;
    else
        _Alpha = alpha;
    if (_Alpha < 0.003921569f)
        return;
    ZeroVector3 center = _WorldCenter;
    if (_Mode == HUD_RADAR_MODE_SPAWN_POINTS) {
        if (const CSpawnPoint *pPoint = GetSelectedSpawnPoint())
            center = pPoint->_Pos;
    } else if (_Mode == HUD_RADAR_MODE_TEAM_SWITCH) {
        CAITeam *pTeam = _pSelectedTeam.GetAITeam();
        if (pTeam && pTeam->GetLeader())
            center = pTeam->GetLeader()->_Pos;
        else if (_pSelectedVehicleCore && _pSelectedVehicleCore->GetAIVehicle())
            center = _pSelectedVehicleCore->GetAIVehicle()->GetWorldPos();
    }
    if ((_WorldCenter - center).GetLengthSq() >= 0.05f) {
        _WorldCenter = SmoothCD(_WorldCenter, center, _selectionMoveVel, 0.5f, dt);
    } else {
        _WorldCenter = center;
        _selectionMoveVel = ZeroVector3(0.0f, 0.0f, 0.0f);
    }
    UpdateCachedValues();
    // The part of the map that lies under the round screen, turned with the camera
    const CHUDGPSManager &gps = CHUDGPSManager::Get();
    const ZeroVector3 south = gps._NorthVec * -1.0f;
    ZeroVector3 corner = gps._MapCenter - south * gps._MapExtents.z - gps._EastVec * gps._MapExtents.x;
    corner.y = 0.0f;
    const float radius = s_RadarScreenBackdropRadius / s_RadarScreenVisibleRadius * _Radius;
    const ZeroVector3 right = _Right2D * radius, front = _Front2D * radius;
    const ZeroVector3 places[4] = {_WorldCenter - right - front, _WorldCenter - right + front,
            _WorldCenter + right + front, _WorldCenter + right - front};
    ZeroPoint<float> uvs[4];
    for (int i = 0; i < 4; i++) {
        ZeroVector3 way = places[i] - corner;
        way.y = 0.0f;
        uvs[i].x = way.Dot(gps._EastVec) / (gps._MapExtents.x * 2.0f);
        uvs[i].y = way.Dot(south) / (gps._MapExtents.z * 2.0f);
    }
    _Backdrop.SetUVs(uvs, false);
    _Backdrop.SetRenderOrder(10);
    _Backdrop.SetAlpha(_Alpha);
    _Backdrop.Submit();
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    const int tickets = pPlayer->GetTicketCount();
    if (g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT) {
        s_ReinforcementsBuffer[0] = 0;
    } else {
        wchar number[16];
        const std::string text = std::to_string(tickets);
        std::copy(text.c_str(), text.c_str() + text.size() + 1, number);
        Join(s_ReinforcementsBuffer, LocationGetString("Radar.reinforcements"),
                tickets == -1 ? LocationGetString("Radar.unlimited") : number);
    }
    const CFaction *pFaction = CFactionManager::Get().GetFaction(pPlayer->_cFactionName);
    if (pFaction && pFaction->_bUseSquadInterface)
        Join(s_ReinforcementsBuffer, LocationGetString("Radar.RadarMap"), nullptr);
    CUIGlobals &globals = CUIGlobals::Get();
    globals.SetRadarMenuHeading(s_ReinforcementsBuffer);
    if (_Mode == HUD_RADAR_MODE_SPAWN_POINTS) {
        const CSpawnPoint *pPoint = GetSelectedSpawnPoint();
        if (tickets < 1 && tickets != -1) {
            globals.SetCallInString(LocationGetString("Radar.Spawn.notickets"));
        } else if (_spawnCharacterList.GetCount() <= 0) {
            globals.SetCallInString(LocationGetString("Radar.Spawn.noroom"));
        } else if (_bBlockSpawn) {
            _fBlockSpawnTimer -= dt;
            if (_fBlockSpawnTimer <= 0.0f) {
                _fBlockSpawnTimer = 0.0f;
                _bBlockSpawn = false;
            }
            globals.SetCallInString(LocationGetString("Radar.Spawn.blocked"));
        } else if (pPoint && pPoint->_pSpawnMapNode && _curCharacterSel >= 0 &&
                _curCharacterSel < _spawnCharacterList.GetCount()) {
            if (CCore *pCore = _spawnCharacterList.GetNth(_curCharacterSel)->info._pCore) {
                const std::string key = std::string("charnames.display.") + pCore->GetDisplayName();
                const wchar *pName = LocationGetString(key.c_str());
                LocationFormatStringArray(s_CallInBuffer, 128, LocationGetString("Radar.Spawn.select"), &pName, 1);
                globals.SetCallInString(s_CallInBuffer);
            } else {
                globals.SetCallInString(LocationGetString("Radar.Spawn.noroom"));
            }
        }
    } else if (_Mode == HUD_RADAR_MODE_TEAM_SWITCH) {
        if (!g_InputSysManager->_LogicalDigital[0x34]._bLogical)
            g_HUDStateMachine->SetDefaultState();
        DescribeSelection(_pSelectedTeam.GetAITeam(), _pSelectedTeam, _pSelectedVehicleCore);
        globals.SetRadarMenuAction(s_ActionBuffer);
    }
    _Blip.SetSize(0);
    if (_bEnabled) {
        CHUDDPad::Get()._hide = true;
        CUICompass::Get()._bEnable = false;
    }
    _buttonCount = 0;
    UpdateUnitIcons(dt);
    UpdateSpawnIcons(dt);
    if (CRulesManager::Get()._Difficulty != DIFFICULTY_IRON)
        UpdateEnemyIcons(dt);
}

void HUDRadar::SetEnable(bool bEnabled) {
    if (bEnabled == _bEnabled)
        return;
    _bEnabled = bEnabled;
    if (_bOpenLocked && _bDefaultLocked) {
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    _bZoom = false;
    CMenuSystem *pMenus = *CMenuSystem::_pMenuSystem;
    if (bEnabled) {
        CCore *pViewed = CHUDCmd::Get()._pViewedCore;
        _pSelectedTeam.Clear();
        _pCurrentVehicleCore = pViewed && pViewed->_eType == CCore::CT_VEHICLE ? pViewed : nullptr;
        _pSelectedVehicleCore = _pCurrentVehicleCore;
        _bPrevStickCentered = false;
        UpdateCachedValues();
        CAITeam *pTeam = g_HUD->GetTeam();
        if (pTeam && pTeam->_Soldiers.GetCount() > 0 && pTeam->GetLeader())
            _WorldCenter = pTeam->GetLeader()->GetWorldPos();
        else if (_pCurrentVehicleCore && _pCurrentVehicleCore->GetAIVehicle())
            _WorldCenter = _pCurrentVehicleCore->GetAIVehicle()->GetWorldPos();
        else
            _WorldCenter = CHUDGPSManager::Get().GetMapCenter();
        const bool bSquad = CPlayerManager::Get().IsSquadControls();
        if (pTeam || _pCurrentVehicleCore || SquadsRemaining() || g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE) {
            SetMode(HUD_RADAR_MODE_TEAM_SWITCH);
            if (bSquad && CUIControllerSettings::Get().GetToggleAB()) {
                SelectCore(nullptr);
                CFactionManager &factions = CFactionManager::Get();
                SelectTeamTest(factions.GetLocalAlpha());
                SelectTeamTest(factions.GetLocalBravo());
                SelectTeamTest(factions.GetLocalCharlie());
                SelectTeamTest(factions.GetLocalDelta());
            } else {
                SelectTeamNearScreenCenter();
            }
        } else if (!bSquad) {
            SetMode(HUD_RADAR_MODE_SPAWN_POINTS);
            g_HUD->SetHUDStateCaptureFocus(CRC("SPAWN_COMMON"));
            pMenus->_MenuRequest = CMenuSystem::REQUEST_RADAR_MENU;
            _bVisible = true;
            _TimeSinceEnabled = 0.0f;
            return;
        } else {
            _bEnabled = false;
            _bVisible = false;
            g_HUDStateMachine->SetDefaultState();
        }
    }
    if (!_bEnabled && _bVisible) {
        _bVisible = false;
        pMenus->ActivateInGameShell(false, false);
        CHUDDPad::Get()._hide = false;
        CUICompass::Get()._bEnable = true;
    }
    _TimeSinceEnabled = 0.0f;
}

void HUDRadar::SetMode(HUDRadarMode Mode) {
    if (Mode == _Mode)
        return;
    _Mode = Mode;
    if (Mode == HUD_RADAR_MODE_SPAWN_POINTS) {
        g_HUD->SetHUDStateCaptureFocus(CRC("SPAWN_COMMON"));
        UpdateCachedValues();
        SelectInitialSpawnPoint();
    } else if (Mode == HUD_RADAR_MODE_TEAM_SWITCH) {
        g_HUD->SetHUDStateCaptureFocus(CRC("RADAR_COMMON"));
        g_InputSysManager->_LogicalDigital[0x34]._bLogical = true;
    }
}

void HUDRadar::SelectTeamNearScreenCenter() {
    const ZeroMatrix &camera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
    const ZeroVector3 eye = camera.posit___, front = camera.front___;
    _pSelectedTeam.Clear();
    _pSelectedVehicleCore = nullptr;
    const bool bSquad = CPlayerManager::Get().IsSquadControls();
    CFactionManager &factions = CFactionManager::Get();
    float best = -1.1f;
    for (const auto *pNode = GetControlledCores().GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *pCore = pNode->info;
        if (!pCore->_pActor || pCore->_pActor->IsOut())
            continue;
        if (pCore->_eType == CCore::CT_VEHICLE) {
            CAIVehicle *pVehicle = pCore->GetAIVehicle();
            if (!pVehicle || pVehicle->IsDead())
                continue;
            const float angle = (pVehicle->GetWorldPos() - eye).GetNormalize().Dot(front);
            if (bSquad && HUDFacade::FindUserVehicle(factions.GetLocalAlpha()) != pCore &&
                    HUDFacade::FindUserVehicle(factions.GetLocalBravo()) != pCore &&
                    HUDFacade::FindUserVehicle(factions.GetLocalCharlie()) != pCore &&
                    HUDFacade::FindUserVehicle(factions.GetLocalDelta()) != pCore)
                continue;
            if (angle > best && pCore != _pCurrentVehicleCore) {
                best = angle;
                _pSelectedTeam.Clear();
                _pSelectedVehicleCore = pCore;
            }
        } else if (CAISoldier *pSoldier = pCore->GetAISoldier()) {
            CAITeam *pTeam = pSoldier->GetTeam();
            if (!pTeam)
                continue;
            CAISoldier *pLeader = pTeam->GetLeader();
            const float angle = ((pLeader ? pLeader : pSoldier)->GetWorldPos() - eye).GetNormalize().Dot(front);
            if (!IsControllable(pSoldier))
                continue;
            if (angle > best) {
                best = angle;
                _pSelectedTeam = pTeam->FindHandle();
            }
        }
    }
    if (!_pSelectedVehicleCore && !_pSelectedTeam.GetAITeam()) {
        _pSelectedTeam = g_HUD->GetTeamHandle();
        _pSelectedVehicleCore = _pCurrentVehicleCore;
    }
}

unsigned int HUDRadar::DetermineMaxSpawnPoints() {
    unsigned int count = 0;
    for (const auto *pNode = CSpawnManager::Get()._SpawnNodeList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const int locators = pNode->info._pPath->_kLocatorList.GetCount();
        count += locators < 3 ? 1 : locators - 2;
    }
    return count;
}

void HUDRadar::SelectInitialSpawnPoint() {
    float best = 1e+20f;
    _selectedSpawnIndex = -1;
    for (unsigned int i = 0; i < _SpawnPointArray.GetSize(); i++) {
        const float distance = GetDistanceXZSq(_SpawnPointArray[i]._Pos, _WorldCenter);
        if (distance < best) {
            best = distance;
            _selectedSpawnIndex = i;
        }
    }
    SetupIconList();
}

bool HUDRadar::ClickSelection() {
    if (_bOpenLocked)
        return false;
    // The pointer stands on it; a finger takes the nearest one around it
    const RadarButton *pButton = nullptr;
    const bool bTouch = mission_touch::IsActive();
    const float around = bTouch ? s_TouchAround : 0.0f;
    float nearest = 1e10f;
    for (int i = 0; i < _buttonCount && (bTouch || !pButton); i++) {
        const RadarButton &button = _buttonList[i];
        const bool bUnit = button._type == RadarButtonTeamIcon ? button._team.GetAITeam() != nullptr
                : button._type == RadarButtonVehicleIcon ? button._pCore != nullptr
                : button._type == RadarButtonSpawnPoint && button._spawnPointIndex >= 0;
        if (!bUnit || !IsMouseIn(button._min.x - around, button._max.x + around, button._min.y - around, button._max.y + around))
            continue;
        const CUIPoint &mouse = CUIInputSystem::Get()._mousepos;
        const float away = std::hypot((button._min.x + button._max.x) * 0.5f - static_cast<float>(mouse.x),
                (button._min.y + button._max.y) * 0.5f - static_cast<float>(mouse.y));
        if (away < nearest) {
            nearest = away;
            pButton = &button;
        }
    }
    if (!pButton)
        return false;
    if (pButton->_type == RadarButtonTeamIcon) {
        _pSelectedVehicleCore = nullptr;
        _pCurrentVehicleCore = nullptr;
        _pSelectedTeam = pButton->_team;
    } else if (pButton->_type == RadarButtonVehicleIcon) {
        _pSelectedVehicleCore = pButton->_pCore;
        _pCurrentVehicleCore = pButton->_pCore;
        _pSelectedTeam.Clear();
    } else {
        _selectedSpawnIndex = pButton->_spawnPointIndex;
        _selectCharacterTimer = 0.0f;
    }
    return true;
}

bool HUDRadar::ChangeSelection(const ZeroVector3 &Dir) {
    if (_bOpenLocked)
        return false;
    // The nearest straight ahead, or else the nearest that is not quite to the side
    float straight = 1e+20f, side = 1e+20f;
    if (_Mode != HUD_RADAR_MODE_TEAM_SWITCH) {
        const CSpawnPoint *pSelected = _Mode == HUD_RADAR_MODE_SPAWN_POINTS ? GetSelectedSpawnPoint() : nullptr;
        if (!pSelected)
            return false;
        const CRC faction = CFactionManager::Get().GetLocalPlayerFactionCRC();
        // (The original looks to the side only when the point straight ahead is the first of the list, so never)
        int best = -1;
        for (unsigned int i = 0; i < _SpawnPointArray.GetSize(); i++) {
            const CSpawnPoint &point = _SpawnPointArray[i];
            if (static_cast<int>(i) == _selectedSpawnIndex ||
                    !point._pSpawnMapNode->_pSpawnNode->FactionCanSpawnHere(faction))
                continue;
            const float distance = GetDistanceXZSq(point._Pos, pSelected->_Pos);
            if (distance < straight && (point._Pos - pSelected->_Pos).GetNormalizeXZ().Dot(Dir) > 0.8f) {
                straight = distance;
                best = i;
            }
        }
        if (best >= 0)
            _selectedSpawnIndex = best;
        _selectCharacterTimer = 0.0f;
        _bBlockSpawn = false;
        SetupIconList();
        return true;
    }
    ZeroVector3 from = _WorldCenter;
    CAITeam *pSelected = _pSelectedTeam.GetAITeam();
    if (pSelected && pSelected->_pLeaderAI && pSelected->_pLeaderAI->GetAISoldier())
        from = pSelected->_pLeaderAI->GetAISoldier()->GetWorldPos();
    else if (!pSelected && _pSelectedVehicleCore && _pSelectedVehicleCore->GetAIVehicle())
        from = _pSelectedVehicleCore->GetAIVehicle()->GetWorldPos();
    CCore *pStraightVehicle = nullptr, *pSideVehicle = nullptr;
    CAITeam *pStraightTeam = nullptr, *pSideTeam = nullptr;
    for (const auto *pNode = GetControlledCores().GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *pCore = pNode->info;
        if (!pCore->_pActor || pCore->_pActor->IsOut())
            continue;
        CAITeam *pTeam = nullptr;
        ZeroVector3 pos;
        if (pCore->_eType == CCore::CT_VEHICLE) {
            CAIVehicle *pVehicle = pCore->GetAIVehicle();
            if (!pVehicle || pCore == _pSelectedVehicleCore || pVehicle->IsDead() || !IsCorePlayerControllable(pCore))
                continue;
            pos = pVehicle->GetWorldPos();
        } else {
            CAISoldier *pSoldier = pCore->GetAISoldier();
            if (!pSoldier || !IsCorePlayerControllable(pCore))
                continue;
            CGroupMemberScript *pScript = pCore->GetGroupMemberScript();
            if (pScript && (pScript->IsSpawning() || pScript->IsDespawning()))
                continue;
            pTeam = pSoldier->GetTeam();
            if (!pTeam)
                continue;
            pos = (pTeam->GetLeader() ? pTeam->GetLeader() : pSoldier)->GetWorldPos();
        }
        const float distance = GetDistanceXZSq(pos, from);
        const float angle = (pos - from).GetNormalizeXZ().Dot(Dir);
        if (distance < straight && angle > 0.8f) {
            straight = distance;
            if (pTeam) {
                pStraightTeam = pTeam;  // (a vehicle that was found before still goes first)
            } else {
                pStraightVehicle = pCore;
                pStraightTeam = nullptr;
            }
        } else if (!pStraightTeam && distance < side && angle > 0.2f) {
            side = distance;
            if (pTeam) {
                pSideTeam = pTeam;
            } else {
                pSideVehicle = pCore;
                pSideTeam = nullptr;
            }
        }
    }
    CCore *pVehicle = pStraightVehicle || pStraightTeam ? pStraightVehicle : pSideVehicle;
    CAITeam *pTeam = pStraightTeam ? pStraightTeam : pSideTeam;
    if (!pVehicle && !pTeam)
        return false;
    _pCurrentVehicleCore = pVehicle;
    _pSelectedVehicleCore = pVehicle;
    if (pVehicle)
        _pSelectedTeam.Clear();
    else
        _pSelectedTeam = pTeam->FindHandle();
    return true;
}

void HUDRadar::HandleAxes() {
    const float x = _inputX, y = _inputY;
    _inputX = 0.0f;
    _inputY = 0.0f;
    if (std::hypot(x, y) < 0.8f) {
        _bPrevStickCentered = true;
        return;
    }
    if (_bPrevStickCentered && !_bOpenLocked) {
        ZeroVector3 dir = _Right2D * x + _Front2D * y;
        dir.NormalizeXZ();
        if (!_bVisible) {
            _bVisible = true;
            CCore *pViewed = CHUDCmd::Get()._pViewedCore;
            if (pViewed || !SquadsRemaining())
                SelectCore(pViewed);
            CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_RADAR_MENU;
        }
        CSoundEngine::Get().Play(ChangeSelection(dir) ? UI_SELECT_SOUND : UI_DENY_SOUND);
    }
    _bPrevStickCentered = false;
}

void HUDRadar::UpdateCachedValues() {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroVector3 front = pVideo->_pCamera->_WorldMtx.front___;
    _Front2D = front.GetNormalizeXZ();
    _Right2D = ZeroVector3(-_Front2D.z, 0.0f, _Front2D.x);
    const float scale = GetRadarWidth() * s_RadarScreenVisibleRadius / _Radius;
    _Scale = ZeroPoint<float>(scale, scale);
    _SpawnPointArray.SetSize(0);
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    _spawnMapData.UpdateNodeList(pPlayer);
    for (const auto *pNode = _spawnMapData._spawnNodeList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CSpawnMapNode *pMapNode = pNode->info;
        const CLocator *pLocator = pMapNode && pMapNode->_pSpawnNode ?
                pMapNode->_pSpawnNode->_pPath->GetLocator(0) : nullptr;
        if (!pLocator)
            continue;
        if (_SpawnPointArray.IsFull())
            break;
        CSpawnPoint &point = _SpawnPointArray.Append();
        point._Pos = pLocator->_position;
        point._pSpawnMapNode = pMapNode;
        point._Index = -1;
    }
    const int count = _SpawnPointArray.GetSize();
    if (_selectedSpawnIndex >= count)
        _selectedSpawnIndex = count - 1;
}

void HUDRadar::UpdateRadius(float dt) {
    const float target = _bZoom ? s_RadarWorldRadiusMin : CHUDGPSManager::Get().GetMapExtents().x * 1.66f;
    const float change = target - _Radius;
    if (change > 0.05f)
        _Radius = std::min((dt * 5.0f + 1.0f) * _Radius, target);
    else if (change < -0.05f)
        _Radius = std::max(_Radius - dt * _Radius * 5.0f, target);
}

bool HUDRadar::IsVisible(const ZeroVector3 &WorldPos) {
    return GetDistanceXZSq(WorldPos, _WorldCenter) <= _Radius * _Radius;
}

ZeroPoint<float> HUDRadar::CalcScreenPos(const ZeroVector3 &WorldPos) {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroVector3 way = WorldPos - _WorldCenter;
    return ZeroPoint<float>(static_cast<float>(pVideo->_Width >> 1) + _Right2D.Dot(way) * _Scale.x,
            static_cast<float>(pVideo->_Height >> 1) - _Front2D.Dot(way) * _Scale.y);
}

void HUDRadar::Clear() {
    _pCurrentVehicleCore = nullptr;
    _pSelectedTeam.Clear();
    _pSelectedVehicleCore = nullptr;
    _selectedSpawnIndex = 0;
    _bEnabled = false;
    _bVisible = false;
    _bPrevStickCentered = false;
    _Alpha = 0.0f;
    _FlashAlpha = 0.0f;
    _bFlashOn = false;
    _TimeSinceEnabled = 0.0f;
    _Radius = s_RadarWorldRadiusMin;
    _inputX = 0.0f;
    _inputY = 0.0f;
    _WorldCenter = ZeroVector3(0.0f, 0.0f, 0.0f);
    _Front2D = ZeroVector3(1.0f, 0.0f, 0.0f);
    _Right2D = ZeroVector3(0.0f, 0.0f, 1.0f);
    _Scale = ZeroPoint<float>(0.0f, 0.0f);
    _bZoom = false;
    _selectCharacterTimer = 0.0f;
    _selectionMoveVel = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bOpenLocked = false;
    _bDefaultLocked = false;
}

void HUDRadar::SetInput(float x, float y) {
    if (x != 0.0f)
        _inputX = x;
    if (y != 0.0f)
        _inputY = y;
}

// Chooses the unit of a group unless one is chosen or the player has that one already.
void HUDRadar::SelectTeamTest(CRC test) {
    if (_pCurrentVehicleCore || _pSelectedTeam.GetAITeam())
        return;
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CRC current;
    if (pViewed) {
        if (const CVehicle *pVehicle = pViewed->GetVehicle())
            current = pVehicle->_crcGroup;
        else if (pViewed->_pCurrentGroup)
            current = pViewed->_pCurrentGroup->_crcGroupName;
    }
    if (test == current)
        return;
    const CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(test, false);
    if (pTeam && !pTeam->IsOut() && pTeam->GetLeader() && pTeam->GetLeader()->_pCore->_pControllingPlayer == pPlayer) {
        if (pTeam->_bSplit) {
            pTeam = IsBuddyTeamReady(pTeam->_pBuddyTeams[0])   ? pTeam->_pBuddyTeams[0]
                    : IsBuddyTeamReady(pTeam->_pBuddyTeams[1]) ? pTeam->_pBuddyTeams[1]
                                                               : nullptr;
        } else {
            CGroupMemberScript *pScript = pTeam->GetLeader()->_pCore->GetGroupMemberScript();
            if (pScript->IsDespawning() || pScript->IsSpawning())
                pTeam = nullptr;
        }
        if (pTeam)
            _pSelectedTeam = pTeam->FindHandle();
        return;
    }
    CCore *pVehicleCore = HUDFacade::FindUserVehicle(test);
    if (pVehicleCore && pVehicleCore->GetAIVehicle() && !pVehicleCore->GetAIVehicle()->IsOut() &&
            pVehicleCore->_pControllingPlayer == pPlayer) {
        _pCurrentVehicleCore = pVehicleCore;
        _pSelectedVehicleCore = pVehicleCore;
    }
}

void HUDRadar::UpdateUnitIcons(float dt) {
    if (_Mode == HUD_RADAR_MODE_TEAM_SWITCH) {
        const float target = _bFlashOn && (_pSelectedTeam.GetAITeam() || _pSelectedVehicleCore) ? 1.0f : 0.0f;
        if (HUDLinearUpdate(_FlashAlpha, target, 6.0f, dt))
            _bFlashOn = !_bFlashOn;
    }
    for (const auto *pNode = GetControlledCores().GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *pCore = pNode->info;
        if (!pCore->_pActor || pCore->_pActor->IsOut())
            continue;
        if (pCore->_eType == CCore::CT_VEHICLE) {
            CAIVehicle *pVehicle = pCore->GetAIVehicle();
            if (!pVehicle || !pVehicle->GetVehicle() || pVehicle->IsDead())
                continue;
        } else {
            CAISoldier *pSoldier = pCore->GetAISoldier();
            if (!pSoldier || !pSoldier->IsLeader())
                continue;
        }
        if (IsCorePlayerControllable(pCore))
            SubmitUnit(pCore);
    }
}

void HUDRadar::UpdateSpawnIcons(float dt) {
    const bool bSpawnPoints = _Mode == HUD_RADAR_MODE_SPAWN_POINTS;
    if (bSpawnPoints && HUDLinearUpdate(_FlashAlpha, _bFlashOn && GetSelectedSpawnPoint() ? 1.0f : 0.0f, 6.0f, dt))
        _bFlashOn = !_bFlashOn;
    if (!GetSelectedSpawnPoint())
        SelectInitialSpawnPoint();
    CFactionManager &factions = CFactionManager::Get();
    for (unsigned int i = 0; i < _SpawnPointArray.GetSize(); i++) {
        const CSpawnPoint &point = _SpawnPointArray[i];
        if (!IsVisible(point._Pos))
            continue;
        const CSpawnNode &node = *point._pSpawnMapNode->_pSpawnNode;
        const bool bOwn = node._eStatus == CSpawnNode::ACTIVE && node._cOwnerFaction != NO_FACTION &&
                (node._cOwnerFaction == ANY_FACTION || node._cOwnerFaction == factions.GetLocalPlayerFactionCRC());
        ZeroColor color = s_neutralColor;
        if (bOwn) {
            const CFaction *pFaction = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
            if (!pFaction)
                pFaction = factions.GetFaction(CRC("FirstFaction"));
            if (pFaction)
                color = ZeroColor(static_cast<uint32_t>(pFaction->_Color));
        }
        float alpha = _Alpha;
        int order = 12;
        ZeroPoint<float> pos = CalcScreenPos(point._Pos);
        if (!bSpawnPoints) {
            color = Mix(color, s_bgColor);
            order = 11;
        } else if (static_cast<int>(i) == _selectedSpawnIndex) {
            alpha = _FlashAlpha * _Alpha * 0.66f;
            order = 14;
        } else if (IsMouseOn(pos, 0.5f)) {
            color = ZeroColor(255, 255, 255, 255);
            alpha = 1.0f;
            order = 14;
        }
        HUDStandardIcon *pIcon = AddBlip();
        HUDStandardIcon *pCircle = AddBlip();
        if (!pIcon || !pCircle)
            return;
        pIcon->SetScreenPos(ZeroPoint<float>(pos.x, pos.y - 5.0f));
        pIcon->SetScreenDims(IconDims * 0.75f);
        pIcon->SetRenderOrder(order - 1);
        pIcon->SetDisplayType(HUD_RADAR_ICON_SPAWN);
        pCircle->SetScreenPos(pos);
        pCircle->SetScreenDims(IconDims * 1.65f);
        pCircle->SetRenderOrder(order);
        pCircle->SetDisplayType(HUD_GPS_ICON_OBJECTIVE);
        for (HUDStandardIcon *p : {pIcon, pCircle}) {
            p->_Icon._Color = color;
            p->SetAlpha(alpha);
            SubmitBlip(*p);
        }
        if (bSpawnPoints && bOwn)
            if (RadarButton *pButton = AddButton(*pCircle, 0.5f, RadarButtonSpawnPoint))
                pButton->_spawnPointIndex = i;
    }
}

bool HUDRadar::IsCorePlayerControllable(CCore *pCore) {
    if (g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE)
        return true;
    if (CAISoldier *pSoldier = pCore->GetAISoldier())
        return pSoldier->GetTeam() && IsControllable(pSoldier);
    if (!pCore->GetAIVehicle())
        return false;
    if (CPlayerManager::Get().IsSquadControls())
        return GetGroupIndex(pCore->GetVehicle()->_crcGroup) >= 0;
    return static_cast<int>(CHUDDPad::Get().GetIndividual(pCore)) < 4;
}

void HUDRadar::SetupIconList() {
    _SmoothCDMoveVel = 0.0f;
    if (const CSpawnPoint *pPoint = GetSelectedSpawnPoint()) {
        _spawnCharacterList.RemoveAll();
        _spawnMapData.GetCharacterList(pPoint->_pSpawnMapNode, _spawnCharacterList);
        _curCharacterSel = _spawnCharacterList.GetCount() > 0 ? 0 : -1;
    }
}

void HUDRadar::SelectSpawnCharacter(int dir) {
    if (_selectCharacterTimer > 0.0f || _bBlockSpawn)
        return;
    const int last = _spawnCharacterList.GetCount() - 1;
    const int index = _curCharacterSel + dir;
    _curCharacterSel = index < 0 ? 0 : index > last ? last : index;
    _selectCharacterTimer = 0.2f;
}

bool HUDRadar::SpawnSelectedCharacter() {
    if (!CanSpawnCharacter())
        return false;
    const CSpawnPoint *pPoint = GetSelectedSpawnPoint();
    const auto *pNode = _spawnCharacterList.GetNth(_curCharacterSel);
    CCore *pCore = pNode ? pNode->info._pCore : nullptr;
    CSpawnEncounter *pEncounter = pNode ? pNode->info._pSpawnEncounter : nullptr;
    CSpawnNode *pSpawnNode = pPoint->_pSpawnMapNode->_pSpawnNode;
    if (!pCore || !pEncounter || !pEncounter->MP_CanSpawn() || !pSpawnNode->CoreCanSpawnHere(pCore))
        return false;
    CNetCommands::Get().SendSpawn(pEncounter->_encounterName, pCore->_cCoreName, pSpawnNode->_pPath->_crcName,
            pPoint->_Index);
    return true;
}

void HUDRadar::UpdateEnemyIcons(float dt) {
    CHUDActorDataManager &data = CHUDActorDataManager::Get();
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!data._Count || !pViewed)
        return;
    for (CHUDActorData *pData = data.GetActorDataHeadHostile(); pData; pData = pData->GetNextHostile()) {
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
        if (!pActor || time >= 30.0f || !pActor->IsHostileTo(pViewed->GetSide()))
            continue;
        TIconDisplayType type = pActor->GetSoldierPtr() ? HUD_RADAR_ICON_UNIT_SOLDIER : DISPLAY_TYPE_NONE;
        if (CAIVehicle *pAIVehicle = pActor->GetVehiclePtr()) {
            const CVehicle *pVehicle = pAIVehicle->GetVehicle();
            if (!pVehicle || !pVehicle->_pPhysicalVehicle)
                continue;
            type = GetVehicleIcon(pVehicle);
            if (type == HUD_RADAR_ICON_UNIT_PERSONNELCARRIER)
                type = DISPLAY_TYPE_NONE;
        }
        HUDStandardIcon *pIcon = AddBlip();
        if (!pIcon)
            return;
        pIcon->SetScreenPos(CalcScreenPos(pos));
        pIcon->SetRenderOrder(11);
        pIcon->SetDisplayType(type);
        pIcon->_Icon._Color = s_enemyColor;
        pIcon->SetAlpha(_Alpha);
        SubmitBlip(*pIcon);
    }
}

void HUDRadar::SetSpawnBlock(bool bBlock) {
    _bBlockSpawn = bBlock;
    _fBlockSpawnTimer = bBlock ? 2.0f : 0.0f;
}

HUDRadar::CSpawnPoint *HUDRadar::GetSelectedSpawnPoint() {
    if (_selectedSpawnIndex < 0 || _selectedSpawnIndex >= static_cast<int>(_SpawnPointArray.GetSize()))
        return nullptr;
    return &_SpawnPointArray[_selectedSpawnIndex];
}

bool HUDRadar::GetEnable() const {
    return _bEnabled;  // inlined
}

bool HUDRadar::GetVisible() const {
    return _bVisible;  // inlined
}

HUDRadarMode HUDRadar::GetMode() const {
    return _Mode;  // inlined
}

CAITeam *HUDRadar::GetSelectedTeam() const {
    return _pSelectedTeam.GetAITeam();  // inlined
}

CCore *HUDRadar::GetSelectedVehicleCore() const {
    return _pSelectedVehicleCore;  // inlined
}

void HUDRadar::SetZoom(bool value) {
    _bZoom = value;  // inlined
}

int HUDRadar::GetSelectedSpawnCharacter() {
    return _curCharacterSel;  // inlined
}

void HUDRadar::SetDefaultLocked(bool value) {
    _bDefaultLocked = value;  // inlined
}

void HUDRadar::SetOpenLocked(bool value) {
    _bOpenLocked = value;  // inlined
}

bool HUDRadar::GetDefaultLocked() {
    return _bDefaultLocked;  // inlined
}

bool HUDRadar::GetOpenLocked() {
    return _bOpenLocked;  // inlined
}

bool HUDRadar::CanSelectSpawn() {
    return GetSelectedSpawnPoint() != nullptr;  // inlined
}

bool HUDRadar::CanSpawnCharacter() {
    const CSpawnPoint *pPoint = GetSelectedSpawnPoint();  // inlined
    return pPoint && !_bBlockSpawn && pPoint->_pSpawnMapNode && _spawnCharacterList.GetCount() > 0;
}

CSpawnMapData &HUDRadar::GetSpawnMapData() {
    return _spawnMapData;  // inlined
}

HUDRadar::RadarButton::RadarButton()
    : _min(0.0f, 0.0f), _max(0.0f, 0.0f), _type(RadarButtonInvalid), _pCore(nullptr),
            _spawnPointIndex(-1) {}  // inlined

HUDRadar::HUDRadar()
    : _Mode(HUD_RADAR_MODE_TEAM_SWITCH), _bBlockSpawn(false), _fBlockSpawnTimer(0.0f), _curCharacterSel(0),
      _SmoothCDMoveVel(0.0f), _buttonCount(0) {
    Clear();
}

HUDRadar::~HUDRadar() {
    _SpawnPointArray.DeleteDataAndCleanup();
    _Blip.DeleteDataAndCleanup();
}

void HUDRadar::SelectCore(CCore *pCore) {
    _pCurrentVehicleCore = nullptr;
    _pSelectedVehicleCore = nullptr;
    _pSelectedTeam.Clear();
    if (!pCore)
        return;
    CAISoldier *pSoldier = pCore->GetAISoldier();
    if (pSoldier && pSoldier->GetTeam()) {
        _pSelectedTeam = pSoldier->GetTeam()->FindHandle();
    } else if (pCore->_eType == CCore::CT_VEHICLE) {
        _pCurrentVehicleCore = pCore;
        _pSelectedVehicleCore = pCore;
    }
}

HUDStandardIcon *HUDRadar::AddBlip() {
    if (_Blip.IsFull())
        return nullptr;
    HUDStandardIcon &icon = _Blip.Append();
    icon.Cleanup();
    icon.SetScreenDims(IconDims);
    return &icon;
}

HUDRadar::RadarButton *HUDRadar::AddButton(const HUDStandardIcon &icon, float right, RadarButtonType type) {
    if (_buttonCount >= static_cast<int>(std::size(_buttonList)))
        return nullptr;
    RadarButton &button = _buttonList[_buttonCount++];
    button._min = ZeroPoint<float>(icon._Icon._Pos.x - icon._Icon._Dims.x * 0.5f, icon._Icon._Pos.y - icon._Icon._Dims.y * 0.5f);
    button._max = ZeroPoint<float>(icon._Icon._Pos.x + icon._Icon._Dims.x * right,
            icon._Icon._Pos.y + icon._Icon._Dims.y * 0.5f);
    button._type = type;
    return &button;
}

void HUDRadar::SubmitUnit(CCore *pCore) {
    HUDStandardIcon *pIcon = AddBlip();
    if (!pIcon)
        return;
    CAIVehicle *pAIVehicle = pCore->_eType == CCore::CT_VEHICLE ? pCore->GetAIVehicle() : nullptr;
    CAISoldier *pSoldier = pAIVehicle ? nullptr : pCore->GetAISoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    const ZeroVector3 worldPos = pCore->_pActor->GetWorldPos();
    const bool bTeamSwitch = _Mode == HUD_RADAR_MODE_TEAM_SWITCH;
    if (IsVisible(worldPos)) {
        CFactionManager &factions = CFactionManager::Get();
        const CFaction *pFaction = pAIVehicle ? factions.GetFaction(pAIVehicle) : factions.GetFaction(pTeam);
        ZeroColor color(pFaction ? static_cast<uint32_t>(pFaction->_Color) : 0xffffffffu);
        float alpha = _Alpha;
        int order = 12;
        ZeroPoint<float> pos = CalcScreenPos(worldPos);
        if (!bTeamSwitch) {
            color = Mix(s_neutralColor, s_bgColor);
            order = 11;
        } else if (pAIVehicle ? pCore == _pSelectedVehicleCore :
                _pSelectedTeam && _pSelectedTeam->GetLeader() && pSoldier->GetTeamHandle() == _pSelectedTeam) {
            if (!pAIVehicle)
                color = Mix(color, s_FlashColor);
            alpha = _FlashAlpha * _Alpha;
            order = 14;
        } else if (IsMouseOn(pos, 1.5f)) {
            color = ZeroColor(255, 255, 255, 255);
            alpha = 1.0f;
            order = 14;
        }
        const bool bSquad = pFaction && pFaction->_bUseSquadInterface;
        const auto place = [&](HUDStandardIcon &icon) {
            icon.SetScreenPos(pos);
            icon._Icon._Color = color;
            icon.SetAlpha(alpha);
            icon.SetRenderOrder(order);
        };
        place(*pIcon);
        if (pAIVehicle)
            pIcon->SetDisplayType(bSquad ? GetVehicleIcon(pAIVehicle->GetVehicle()) : HUD_RADAR_ICON_UNIT_OPFOR_TANK_BMP);
        else if (!pTeam)
            pIcon->SetDisplayType(HUD_RADAR_ICON_UNIT_FIRETEAM);
        else if (bSquad)
            pIcon->SetDisplayType(pTeam->GetSoldierCount(true) == 1 ? HUD_RADAR_ICON_UNIT_SOLDIER :
                    pTeam->IsBuddyTeam() ? HUD_RADAR_ICON_UNIT_BUDDYTEAM : HUD_RADAR_ICON_UNIT_FIRETEAM);
        else if (pTeam->GetLeader())
            pIcon->Setup(static_cast<CSoldierCore *>(pTeam->GetLeader()->_pCore)->_cImageName, false);
        else
            pIcon->SetDisplayType(HUD_RADAR_ICON_UNIT_FIRETEAM);
        HUDStandardIcon *pLabel = pTeam || pAIVehicle ? AddBlip() : nullptr;
        if (pLabel) {
            pos.x += IconDims.x;
            place(*pLabel);
            pLabel->SetVisible(true);
            if (bSquad && pAIVehicle) {
                // (By which group has a vehicle at all, not by this one's group: the original's too)
                const CRC groups[4] = {pFaction->_alphaGroup, pFaction->_bravoGroup, pFaction->_charlieGroup,
                        pFaction->_deltaGroup};
                for (int i = 0; i < 4; i++) {
                    if (HUDFacade::FindUserVehicle(groups[i])) {
                        pLabel->SetDisplayType(static_cast<TIconDisplayType>(HUD_LABEL_ICON_A + i));
                        break;
                    }
                }
            } else if (bSquad) {
                if (pTeam->IsAlpha())
                    pLabel->SetDisplayType(HUD_LABEL_ICON_A);
                else if (pTeam->IsBravo())
                    pLabel->SetDisplayType(HUD_LABEL_ICON_B);
                else if (pTeam->IsCharlie())
                    pLabel->SetDisplayType(HUD_LABEL_ICON_C);
                else if (pTeam->IsDelta())
                    pLabel->SetDisplayType(HUD_LABEL_ICON_D);
            } else if (g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE) {
                CCore *pLeader = pAIVehicle ? pAIVehicle->GetVehicle()->_pAIVehicle->_pCore : pTeam->GetLeader()->_pCore;
                pLabel->SetDisplayType(static_cast<TIconDisplayType>(
                        static_cast<int>(HUD_DPAD_ICON_INDIVIDUAL_A) + CHUDDPad::Get().GetIndividual(pLeader)));
            } else {
                pLabel->SetVisible(false);
            }
            pLabel->SetManagedIcon(false);
            pLabel->SetShadow(true);
            pLabel->SetShadowDist(1);
            pLabel->Submit();
        }
    } else {
        ZeroVector3 way = worldPos - _WorldCenter;
        way.NormalizeXZ();
        const ZeroPoint<float> pos =
                CalcScreenPos(ZeroVector3(_WorldCenter.x + way.x * _Radius, _WorldCenter.y, _WorldCenter.z + way.z * _Radius));
        const ZeroVideo *pVideo = ZeroVideo::GetVideo();
        pIcon->SetScreenPos(pos);
        pIcon->SetDisplayType(HUD_RADAR_ICON_ARROW);
        pIcon->SetOrientation(Zero_atan2(pos.y - static_cast<float>(pVideo->_Height >> 1),
                pos.x - static_cast<float>(pVideo->_Width >> 1)));
        pIcon->SetAlpha(_Alpha * (bTeamSwitch ? 1.0f : 0.66f));
        pIcon->SetRenderOrder(12);
    }
    SubmitBlip(*pIcon);
    if (!bTeamSwitch || (!pAIVehicle && !IsVisible(worldPos)))
        return;
    if (RadarButton *pButton = AddButton(*pIcon, 1.5f, pAIVehicle ? RadarButtonVehicleIcon : RadarButtonTeamIcon)) {
        if (pAIVehicle)
            pButton->_pCore = pCore;
        else if (pTeam)
            pButton->_team = pTeam->FindHandle();
    }
}

}  // namespace fswth
