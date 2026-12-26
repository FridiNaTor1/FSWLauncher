#include "fswth/hud/dpadguide/CHUDDPad.h"

#include <algorithm>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/main/Constants.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/xact.h"
#include "fswth/script/behaviors/opfor_behaviors/CRecruitment.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/utility/SmoothCD.h"

namespace fswth {

static const float UNDER_FIRE_COUNTER_RESET = 1.0f;
static const float hackScale = 0.95f;
static const float frameRealEstate = 0.225f;
static const int maxOpacity = 40;
static const bool bOpforTest = false;
bool g_bHACKTrainingFillAmmo;

static ZeroPoint<float> Scaled(const ZeroPoint<float> &value, const ZeroPoint<float> &scale) {
    return ZeroPoint<float>(value.x * scale.x, value.y * scale.y);
}

static ZeroPoint<float> At(const ZeroPoint<float> &offset, const ZeroPoint<float> &scale, const ZeroPoint<float> &base) {
    return ZeroPoint<float>(offset.x * scale.x + base.x, offset.y * scale.y + base.y);
}

static bool UsesSquadInterface() {
    const CFaction *pFaction =
            CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return pFaction && pFaction->_bUseSquadInterface;
}

static CAISoldier *ViewedSoldier() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

CHUDDPad &CHUDDPad::Get() {
    static local_players::PerPlayer<CHUDDPad> singleton;
    return *singleton;
}

void CHUDDPad::Submit(ZeroCamera *pCam) {
    const CHUDCmd &cmd = CHUDCmd::Get();
    if (_hide || (cmd._Flags & 0x800) || ((s_UIOpt >> 0xe) & 1) || g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE ||
            !cmd._pViewedCore) {
        _DangerFrameAlpha = 0;
        _fCE = _fCEvel = _fCECount = _fCECountVel = 0.0f;
        return;
    }
    BuildCEMeter();
    _DangerFrameAlpha = std::clamp(_DangerFrameAlpha, 0, maxOpacity);
    if (_DangerFrameAlpha < 1)
        return;
    // From the picture's own edges, which lie beside the 4:3 screen in a wider one and above it in a narrower one
    const float left = 0.5f - GetScreenWide() * 0.5f, right = 1.0f - left;
    const float top = 0.5f - GetScreenTall() * 0.5f, bottom = 1.0f - top;
    const float in = frameRealEstate;
    const ZeroVector2 uvs[3] = {ZeroVector2(0.0f, 0.0f), ZeroVector2(1.0f, 1.0f), ZeroVector2(0.5f, 0.5f)};
    const ZeroVector2 pts[10] = {
        ZeroVector2(left, top), ZeroVector2(right, top), ZeroVector2(right - in, top + in),
        ZeroVector2(right, bottom), ZeroVector2(right - in, bottom - in), ZeroVector2(left, bottom),
        ZeroVector2(left + in, bottom - in), ZeroVector2(left, top), ZeroVector2(left + in, top + in),
        ZeroVector2(right - in, top + in),
    };
    const unsigned char alpha = static_cast<unsigned char>(_DangerFrameAlpha);
    const ZeroColor edge(0xff, 0x00, 0x00, alpha), clear(0xff, 0x00, 0x00, 0x00);
    const ZeroColor colors[10] = {edge, edge, clear, edge, clear, edge, clear, edge, clear, clear};
    for (int i = 0; i < 8; i++)
        _DangerFrame.Submit(pCam, pts[i], pts[i + 1], pts[i + 2], uvs[0], uvs[1], uvs[2], colors[i], colors[i + 1],
                colors[i + 2], 0.0f);
}

CHUDDPad::CHUDDPad() {
    Cleanup();
}

CHUDDPad::~CHUDDPad() {}

void CHUDDPad::Initialise() {
    _state = UsesSquadInterface() ? HUD_DPAD_STATE_ROLES : HUD_DPAD_STATE_INDIVIDUALS;
    _Team = CRC();
    _panelTeam = eDPadLocator_N;
    _hide = false;
    _iconBuddyTeam1Button.Setup(HUD_ICON_BLACK_BUTTON, true);
    _iconBuddyTeam1Button._Icon._RenderOrder = 1;
    _iconBuddyTeam2Button.Setup(HUD_ICON_WHITE_BUTTON, true);
    _iconBuddyTeam2Button._Icon._RenderOrder = 1;
    _iconPosseAction.Setup(HUD_RADAR_ICON_ARROW, true);
    _iconPosseAction._Icon._RenderOrder = 1;
    for (int i = 0; i < 4; i++) {
        auto &dir = _iconDirNWSE[i];
        dir._Back.Setup(HUD_DPAD_ICON_DIR_BACK, true);
        dir._Back._Icon._RenderOrder = 3;
        dir._Center.Setup(HUD_CE_BACKKGROUND, true);
        dir._Center._Icon._RenderOrder = 2;
        dir._Name.Setup(static_cast<TIconDisplayType>(HUD_DPAD_ICON_ROLE_TL + i), true);
        dir._Name._Icon._RenderOrder = 4;
        dir._Link.Setup(HUD_CE_BACKKGROUND, true);
        dir._Link._Icon._RenderOrder = 0;
        dir._Link._Icon._Color = s_HUDSelectedColor;
        dir._Link._Icon._bShadow = 1;
    }
    _iconDirNWSE[eDPadLocator_N]._Link._Icon._HUDJustifyFlags = 0x42;
    _iconDirNWSE[eDPadLocator_S]._Link._Icon._HUDJustifyFlags = 0x12;
    _iconDirNWSE[eDPadLocator_W]._Link._Icon._HUDJustifyFlags = 0x24;
    _iconDirNWSE[eDPadLocator_E]._Link._Icon._HUDJustifyFlags = 0x21;
    _iconRadio.Setup(HUD_DPAD_ICON_RADIO, true);
    _iconAirStrike.Setup(UsesSquadInterface() ? HUD_DPAD_ICON_AIRSTRIKE : HUD_DPAD_ICON_POSSE, true);
    _iconAirStrikeNum.Setup(DISPLAY_TYPE_NONE, true);
    _iconC4.Setup(HUD_DPAD_ICON_C4, true);
    _iconWeapon._Meter.Setup(nullptr);
    g_HUDIconManager->Add(&_iconWeapon._Meter);
    _iconWeapon._JustifyFlags = 0x44;
    _iconWeapon._Meter._RenderOrder = 1;
    _iconWeapon._Back._RenderOrder = 1;
    _iconWeapon._Empty._RenderOrder = 1;
    _iconWeapon._MeterMode = METERMODE_RIGHT_TO_LEFT;
    _iconWeapon.UpdateIcons();
    _iconWeaponText.Setup(DISPLAY_TYPE_NONE, true);
    _iconWeaponText._Icon._bUseTextLabel = 1;
    _iconWeaponText._Icon._HUDJustifyFlags = 0x41;
    _iconWeaponText._Icon._RenderOrder = 2;
    _iconInfoCapLeft.Setup(HUD_DPAD_ICON_INFO_CAP, true);
    _iconInfoCapLeft._Icon._HUDJustifyFlags = 0x21;
    _iconInfoCenter.Setup(HUD_DPAD_ICON_INFO_CENTER, true);
    _iconInfoCenter._Icon._HUDJustifyFlags = 0x21;
    _iconInfoCapRight.Setup(HUD_DPAD_ICON_INFO_CAP, true);
    _iconInfoCapRight.MirrorUVsHorizontally();
    _iconInfoCapRight._Icon._HUDJustifyFlags = 0x21;
    _iconTeamText.Setup(DISPLAY_TYPE_NONE, true);
    _iconTeamText._Icon._HUDJustifyFlags = 0x21;
    _iconTeamText._Icon._bUseTextLabel = 1;
    _iconTeamText._Icon._RenderOrder = 1;
    _iconAmmoText.Setup(DISPLAY_TYPE_NONE, true);
    _iconAmmoText._Icon._HUDJustifyFlags = 0x44;
    _iconAmmoText._Icon._bUseTextLabel = 1;
    _iconAmmoText._Icon._RenderOrder = 1;
    _iconActionButton.Setup(HUD_RADAR_ICON_ACTION, true);
    _iconActionButton._Icon._RenderOrder = 1;
    _LeftBracket.Setup(HUD_CE_FRAME_LEFT, true);
    _LeftBracket._Icon._RenderOrder = 1;
    _LeftBracket._Icon._HUDJustifyFlags = 0x22;
    _RightBracket.Setup(HUD_CE_FRAME_RIGHT, true);
    _RightBracket._Icon._RenderOrder = 1;
    _RightBracket._Icon._HUDJustifyFlags = 0x44;
    _Background.Setup(HUD_CE_BACKKGROUND, true);
    _Background._Icon._RenderOrder = 0;
    _Background._Icon._HUDJustifyFlags = 0x22;
    _fTeamFadeTime = 0.0f;
    _fTouchShift = 0.0f;
    _bRadioActive = false;
    _fRadioPulseTime = 0.0f;
    _bAirStrikeActive = false;
    _fAirStrikePulseTime = 0.0f;
    _bLastSplit = false;
    _prevCE = _fCE = _fCEvel = _fCEPulse = _fCECount = _fCECountVel = 0.0f;
    _fExplosionDamageTimer = 0.0f;
    _DangerFrame.Load("WHITE");
    _DangerFrameAlpha = 0;
    _fUnderFireCounter = UNDER_FIRE_COUNTER_RESET;
    HideIcons();
}

void CHUDDPad::Cleanup() {
    for (auto &individual : _Individuals) {
        individual._bUsed = false;
        individual._pCore = nullptr;
        individual._Alpha = 0;
        individual._Icon = DISPLAY_TYPE_NONE;
        individual._bInGroup = true;
        individual._bPosseHold = false;
    }
    _bSelectLocked = false;
    for (HUDStandardIcon *pIcon : {&_iconBuddyTeam1Button, &_iconBuddyTeam2Button, &_iconPosseAction})
        pIcon->Cleanup();
    for (auto &dir : _iconDirNWSE) {
        dir._Back.Cleanup();
        dir._Center.Cleanup();
        dir._Name.Cleanup();
        dir._Link.Cleanup();
    }
    for (HUDStandardIcon *pIcon : {&_iconRadio, &_iconAirStrike, &_iconAirStrikeNum, &_iconC4, &_iconInfoCapLeft,
            &_iconInfoCapRight, &_iconInfoCenter})
        pIcon->Cleanup();
    _iconWeapon.Cleanup();
    for (HUDStandardIcon *pIcon : {&_iconWeaponText, &_iconTeamText, &_iconAmmoText})
        pIcon->Cleanup();
    _weaponIconCRC = CRC();
    _DangerFrame.Cleanup();
    _fExplosionDamageTimer = 0.0f;
}

void CHUDDPad::Update(float dt, CRC team) {
    HideIcons();
    _Background._Icon._bVisible = 1;
    ZeroColor color = s_HUD_CE_BackgroundColor;
    const CHUDCmd &cmd = CHUDCmd::Get();
    if (!cmd._BusyIndicator._bShow)
        color.a = static_cast<unsigned char>(color.a * g_HUDContextSensitiveDisplay->_Alpha);
    _Background._Icon._Color = color;
    if (_hide || (cmd._Flags & 0x800) || ((s_UIOpt >> 0xe) & 1) || g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE ||
            !cmd._pViewedCore || CReplayManager::Get()._pPlaybackData)
        return;
    _Team = team;
    _fPictureTime = std::min(_fPictureTime + dt, 0.5f);
    _nPictures = static_cast<int>(_fPictureTime * 30.0f);
    _fPictureTime -= static_cast<float>(_nPictures) / 30.0f;
    UpdateState(dt);
    UpdateIconProperties(dt);
    UpdateInventory(dt);
    UpdateCEMeter(dt);
    UpdateIconPulse(dt);
    if (CRulesManager::Get()._Difficulty == DIFFICULTY_IRON)
        _iconAmmoText._Icon._bVisible = 0;
}

void CHUDDPad::UpdateTeam(CRC teamCRC) {
    _Team = teamCRC;
}

void CHUDDPad::UpdateState(float dt) {
    TPanelLocators panel = _panelTeam;
    if (_state == HUD_DPAD_STATE_ROLES) {
        if (CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(_Team, false)) {
            for (int i = 0; i < 4; i++) {
                auto &dir = _iconDirNWSE[i];
                dir._Back._Icon._Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
                dir._Back._Icon._bVisible = 1;
                dir._Name._Icon._pTexGroup = CHUDTexGroups::Get().GetTexGroup(DISPLAY_TYPE_DEAD);
                dir._Name._Icon._Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
                dir._Name._Icon._bVisible =
                        pTeam->_pHUDTeamData->_bStartingRoles[GetLocatorRole(static_cast<TPanelLocators>(i))];
                dir._Name._Icon._bShadow = 0;
                dir._Center._Icon._Color = i < 2 ? s_HUDBuddy1Color : s_HUDBuddy2Color;
                dir._Center._Icon._bVisible = 1;
                dir._Link._Icon._bVisible = 0;
            }
            ZeroList<CCore *> soldiers;
            pTeam->GetSoldiersDeep(soldiers, false);
            for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
                CAISoldier *pSoldier =
                        pNode->info && pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
                if (!pSoldier || pSoldier->IsOut())
                    continue;
                const TPanelLocators i = GetRoleLocator(pSoldier->GetStartingRole());
                HUDIcon &icon = _iconDirNWSE[i]._Name._Icon;
                icon._Color = i >= eDPadLocator_S ? s_HUDBuddy2TextColor : s_HUDBuddy1TextColor;
                icon._pTexGroup =
                        CHUDTexGroups::Get().GetTexGroup(static_cast<TIconDisplayType>(HUD_DPAD_ICON_ROLE_TL + static_cast<int>(i)));
                icon._bVisible = 1;
            }
        }
        panel = _panelTeam;
        _lastPanel = _panelTeam;
    } else if (_state == HUD_DPAD_STATE_INDIVIDUALS) {
        const ZeroPoint<float> scale = GetAspectScale(), base = Scaled(HUDUtil::AtLeft(s_HUDDPadLoc), GetAspectOffset());
        const auto setColor = [](HUDIcon &icon, ZeroColor color) {
            color.a = icon._Color.a;
            icon._Color = color;
        };
        for (int i = 0; i < 4; i++) {
            auto &individual = _Individuals[i];
            auto &dir = _iconDirNWSE[i];
            const ZeroPoint<float> pos = At(s_HUDWholeTeamSoldierOffset[i], scale, base);
            const ZeroPoint<float> dims = Scaled(s_HUDDirLocSize, scale);
            if (individual._bUsed)
                individual._Alpha = 0xff;
            else if (individual._Alpha > 0)
                individual._Alpha = std::max(individual._Alpha - 5 * _nPictures, 0);
            setColor(dir._Back._Icon, ZeroColor(0xff, 0xff, 0xff, 0xff));
            dir._Back._Icon._bVisible = 1;
            dir._Back._Icon._Pos = pos;
            dir._Back._Icon._Dims = dims;
            dir._Name._Icon._pTexGroup =
                    CHUDTexGroups::Get().GetTexGroup(static_cast<TIconDisplayType>(HUD_DPAD_ICON_INDIVIDUAL_A + i));
            dir._Name._Icon._Color = s_HUDBuddy2TextColor;
            dir._Name.SetAlpha(static_cast<float>(individual._Alpha) * 0.003921569f);
            dir._Name._Icon._bVisible = 1;
            dir._Name._Icon._Pos = pos;
            dir._Name._Icon._Dims = dims;
            dir._Name._Icon._bShadow = 0;
            setColor(dir._Center._Icon, s_HUDBuddy2Color);
            dir._Center._Icon._bVisible = 1;
            dir._Center._Icon._Pos = pos;
            dir._Center._Icon._Dims = dims;
            if (individual._bInGroup)
                dir._Link._Icon._bVisible = 1;
        }
        panel = _panelIndividual;
    }
    if (!CHUDCmd::Get()._pViewedCore)
        return;
    if (panel < eDPadLocator_S && UsesSquadInterface())
        _iconDirNWSE[panel]._Name._Icon._bShadow = 1;
    _iconDirNWSE[panel]._Center._Icon._Color = s_HUDSelectedColor;
}

void CHUDDPad::UpdateInventory(float dt) {
    if (_state == HUD_DPAD_STATE_ROLES) {
        UpdateInfoBar(dt);
        return;
    }
    if (_state != HUD_DPAD_STATE_INDIVIDUALS)
        return;
    const CCore *pCore = _Individuals[_panelIndividual]._pCore;
    if (!pCore || !pCore->_pActor)
        return;
    if (const CAITeam *pTeam = pCore->_pActor->GetTeam())
        _Team = pTeam->_Label;
    UpdateInfoBar(dt);
}

void CHUDDPad::UpdateIconProperties(float dt) {
    ZeroPoint<float> scale = GetAspectScale();
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroPoint<float> screen(static_cast<float>(pVideo->_Width) * 0.0015625f,
            static_cast<float>(pVideo->_Height) * 0.0020833334f);
    ZeroPoint<float> base = Scaled(HUDUtil::AtLeft(s_HUDDPadLoc), screen);
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = ViewedSoldier();
    const auto place = [&](HUDStandardIcon &icon, const ZeroPoint<float> &offset, const ZeroPoint<float> &size) {
        icon._Icon._Pos = At(offset, scale, base);
        icon._Icon._Dims = Scaled(size, scale);
    };
    const bool bSquad = UsesSquadInterface() && !bOpforTest;
    const auto getOffset = [&](int i) {
        return bSquad ? (i < 2 ? s_HUDBuddyTeam1Offset : s_HUDBuddyTeam2Offset) + s_HUDBuddyTeamBuddyOffset[i]
                      : s_HUDWholeTeamSoldierOffset[i];
    };
    _fTouchShift = 0.0f;
    if (mission_touch::IsActive()) {
        // For fingers as the first game's: larger, in the picture's corner. The weapon beside it makes room if it must
        const float size = 1.3f, middleX = static_cast<float>(pVideo->_Width) * 0.5f, middleY = static_cast<float>(pVideo->_Height) * 0.5f;
        const float weapon = std::min(s_HUDWeaponOffset.x - s_HUDWeaponSize.x, s_HUDInfoBarLoc.x) * scale.x + base.x;
        float left = 0.0f, right = 0.0f, bottom = 0.0f;
        for (int i = 0; i < 4; i++) {
            left = std::min(left, getOffset(i).x - s_HUDDirLocSize.x * 0.5f);
            right = std::max(right, getOffset(i).x + s_HUDDirLocSize.x * 0.5f);
            bottom = std::max(bottom, getOffset(i).y + s_HUDDirLocSize.y * 0.5f);
        }
        scale = ZeroPoint<float>(scale.x * size, scale.y * size);
        const float margin = static_cast<float>(pVideo->_Height) * GetScreenTall() * 0.02f;
        base = ZeroPoint<float>(middleX * (1.0f - GetScreenWide()) + margin - left * scale.x,
                middleY * (1.0f + GetScreenTall()) - margin - bottom * scale.y);
        _fTouchShift = std::max(base.x + right * scale.x + margin - weapon, 0.0f);
    }
    for (int i = 0; i < 4; i++) {
        auto &dir = _iconDirNWSE[i];
        const ZeroPoint<float> offset = getOffset(i);
        place(dir._Back, offset, s_HUDDirLocSize);
        place(dir._Name, offset, s_HUDDirLocSize);
        place(dir._Center, offset, s_HUDDirLocSize);
        place(dir._Link, ZeroPoint<float>(0.0f, 0.0f), s_HUDDirLocSize);
    }
    if (pSoldier) {
        _iconBuddyTeam1Button._Icon._bVisible = 1;
        _iconBuddyTeam2Button._Icon._bVisible = 1;
    }
    if (bSquad) {
        place(_iconBuddyTeam1Button, s_HUDBuddyTeam1Offset, s_HUDBuddyTeamSize);
        place(_iconBuddyTeam2Button, s_HUDBuddyTeam2Offset, s_HUDBuddyTeamSize);
    } else {
        const ZeroPoint<float> sideways(s_HUDLinkDims.y, s_HUDLinkDims.x);
        _iconDirNWSE[eDPadLocator_N]._Link._Icon._Dims = s_HUDLinkDims;
        _iconDirNWSE[eDPadLocator_S]._Link._Icon._Dims = s_HUDLinkDims;
        _iconDirNWSE[eDPadLocator_W]._Link._Icon._Dims = sideways;
        _iconDirNWSE[eDPadLocator_E]._Link._Icon._Dims = sideways;
        place(_iconBuddyTeam1Button, ZeroPoint<float>(0.0f, 0.0f), s_HUDBuddyTeamSize);
        const bool bPosse = CRecruitment::HasPosse(pViewed);
        _iconBuddyTeam2Button._Icon._bVisible = bPosse;
        _iconPosseAction._Icon._bVisible = bPosse;
        if (bPosse) {
            const ZeroPoint<float> size(s_HUDBuddyTeamSize.x * 0.8f, s_HUDBuddyTeamSize.y * 0.8f);
            const ZeroPoint<float> middle = s_HUDWholeTeamSoldierOffset[3] + s_HUDWholeTeamSoldierOffset[2];
            const float half = size.y * 0.5f;
            place(_iconBuddyTeam2Button, ZeroPoint<float>(middle.x, middle.y - half), size);
            place(_iconPosseAction, ZeroPoint<float>(middle.x, middle.y + half), size);
            TIconDisplayType action = HUD_DPAD_ICON_POSSE_MOVE;
            if (MovementCursor()._State == CMovementCursor::INACTIVE_ACTST)
                action = GetIndividualPosseHold(pViewed) ? HUD_DPAD_ICON_POSSE_FOLLOW : HUD_DPAD_ICON_POSSE_HOLD;
            _iconPosseAction.SetDisplayType(action);
        }
    }

    const ZeroColor grey(0x80, 0x80, 0x80, 0xff), white(0xff, 0xff, 0xff, 0xff);
    place(_iconRadio, s_HUDRadioOffset, s_HUDRadioSize);
    _iconRadio._Icon._Color = CReportingManager::_View->_visibleReports < 2 ? grey : white;
    if (pViewed)
        _iconRadio._Icon._bVisible = 1;
    place(_iconAirStrike, s_HUDAirStrikeOffset, s_HUDAirStrikeSize);
    const CWeapon *pWeapon = pSoldier ? pSoldier->GetWeapon() : nullptr;
    _iconAirStrike._Icon._Color = _iconAirStrikeNum._Icon._Color = pWeapon && pWeapon->_pLaserAim ? white : grey;
    place(_iconC4, s_HUDC4Offset, s_HUDC4Size);
    _iconC4._Icon._Color = s_HUDGroup2Color;
    if (pViewed && pViewed->_pStorage) {
        CPhysicalObject *pCharge = pViewed->_pStorage->GetObject(CBaseObject::EXPLOSIVE);
        if (pCharge && pCharge->GetInventoryDescKey() != CRC() && pCharge->GetInventoryDescKey() != NO_VALUE)
            _iconC4._Icon._bVisible = 1;
    }

    // air strikes left, or for the other side the reserves
    int strikes = 0;
    if (const CFaction *pFaction = CFactionManager::Get().GetLocalPlayerFaction()) {
        if (UsesSquadInterface()) {
            strikes = CAirstrikeChopper::Get().GetNumAirstrikes(pFaction->_crcFactionName);
            _iconAirStrikeNum._Icon._bUseTextLabel = strikes > 1;
        } else {
            strikes = pFaction->_iReserves;
            _iconAirStrikeNum._Icon._bUseTextLabel = strikes > 0;
        }
    }
    _iconAirStrikeNum._Icon._Pos =
            ZeroPoint<float>(s_HUDAirStrikeSize.x * scale.x * 0.75f + s_HUDAirStrikeOffset.x * scale.x + base.x,
                    s_HUDAirStrikeOffset.y * scale.y + base.y);
    if (strikes > 0) {
        char text[16];
        std::snprintf(text, sizeof text, "%d", strikes);
        str::Copy(_airStrikeCount, text, 8);
        _iconAirStrikeNum.SetTextLabel(_airStrikeCount, CRC("console"));
        if (pViewed) {
            _iconAirStrike._Icon._bVisible = 1;
            _iconAirStrikeNum._Icon._bVisible = 1;
        }
    }

    if (pSoldier) {
        MovementCursor().DetermineCursorType();
        if (MovementCursor().GetHighestPriorityUseObjectDescriptionKey(nullptr) != CRC()) {
            if (MovementCursor()._State != CMovementCursor::INACTIVE_ACTST) {
                _iconActionButton.SetDisplayType(HUD_RADAR_ICON_HOLDACTION);
                _iconActionButton._Icon._bVisible = 1;
            } else {
                _iconActionButton.SetDisplayType(HUD_RADAR_ICON_ACTION);
                if (g_HUDStateMachine->_pState == &g_HUDStateMachine->_HUDStateTeamInactive)
                    _iconActionButton._Icon._bVisible = 1;
            }
        }
    }

    const ZeroPoint<float> meter = Scaled(HUDUtil::AtRight(s_HUD_CE_BackgroundPos), screen);
    const auto placeOnMeter = [&](HUDStandardIcon &icon, const ZeroPoint<float> &offset, const ZeroPoint<float> &size) {
        icon._Icon._Pos = At(offset, scale, meter);
        icon._Icon._Dims = Scaled(size, scale);
    };
    if (pViewed) {
        placeOnMeter(_iconActionButton, s_HUD_CE_ActionIconPos, s_HUD_CE_ActionIconDims);
        _iconActionButton._Icon._Color = white;
    }
    placeOnMeter(_LeftBracket, s_HUD_CE_LeftBracketPos, s_HUD_CE_LeftBracketDims);
    _LeftBracket._Icon._Color = s_HUDGroup5Color;
    placeOnMeter(_RightBracket, s_HUD_CE_RightBracketPos, s_HUD_CE_RightBracketDims);
    _RightBracket._Icon._Color = s_HUDGroup5Color;
    placeOnMeter(_Background, ZeroPoint<float>(0.0f, 0.0f), s_HUD_CE_BackgroundDims);
    UpdateIconPulse(dt);  // and once more from Update: the pulses run at double speed
}

void CHUDDPad::UpdateInfoBar(float dt) {
    if (_LastTeam == CRC())
        _LastTeam = _Team;
    // the old team's name fades out before the new one's fades in
    CRC cShown = _Team;
    if (_Team != _LastTeam) {
        if (_fTeamFadeTime > 0.0f) {
            _fTeamFadeTime -= s_HUDTeamSwitchFadeOutTime == 0.0f ? 1.0f : dt / s_HUDTeamSwitchFadeOutTime;
            cShown = _LastTeam;
        }
        if (_fTeamFadeTime <= 0.0f) {
            _fTeamFadeTime = 0.0f;
            _LastTeam = _Team;
            cShown = _Team;
        }
    }
    if (_Team == _LastTeam)
        _fTeamFadeTime += s_HUDTeamSwitchFadeUpTime == 0.0f ? 1.0f : dt / s_HUDTeamSwitchFadeUpTime;
    _fTeamFadeTime = std::clamp(_fTeamFadeTime, 0.0f, 1.0f);

    CUIFont *pFont = CUIFont::GetFont(CRC("console"));
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(cShown, false);
    CWeapon *pWeapon = GetWeapon();
    CAIVehicle *pVehicle = pCore && pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
    if (!pCore || (!pVehicle && !pTeam))
        return;
    _iconInfoCapLeft._Icon._bVisible = 1;
    _iconInfoCenter._Icon._bVisible = 1;
    _iconInfoCapRight._Icon._bVisible = 1;
    _iconTeamText._Icon._bVisible = 1;
    if (pWeapon) {
        _iconAmmoText._Icon._bVisible = 1;
        _iconWeapon._Meter._bVisible = 1;
        _iconWeapon._Back._bVisible = 1;
        _iconWeapon._Empty._bVisible = 1;
        if (pWeapon->_pParams->precisionType != static_cast<PRECISIONFIRE_TYPE>(-1))
            _iconWeaponText._Icon._bVisible = 1;
    }

    static wchar ammoString[16];
    ammoString[0] = 0;
    CAISoldier *pSoldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    const bool bSquad = UsesSquadInterface();
    int group = 0;
    if (bSquad && pVehicle) {
        CFactionManager &factions = CFactionManager::Get();
        const CRC cGroup = pVehicle->GetVehicle()->_crcGroup;
        if (cGroup == factions.GetLocalAlpha())
            group = 0;
        else if (cGroup == factions.GetLocalBravo())
            group = 1;
        else if (cGroup == factions.GetLocalCharlie())
            group = 2;
        else if (cGroup == factions.GetLocalDelta())
            group = 3;
    }
    CRC cName;
    if (pTeam && pTeam->GetRoot() && pTeam->GetRoot()->IsFullySplit()) {
        if (pSoldier) {
            char suffix[32];
            std::snprintf(suffix, sizeof suffix, ".BuddyTeam%d", pSoldier->GetBuddyTeamIndex() + 1);
            cName = CHUDCmd::Get().GetUITeamKeyShort(pTeam, 0);
            cName.Append(suffix);
        }
    } else {
        cName = CHUDCmd::Get().GetUITeamKeyLong(pTeam, group);
    }
    wchar name[256] = {};
    if (bSquad) {
        str::Copy(name, LocationGetString(cName), 0x80);
        if (pSoldier)
            str::Append(name, LocationCurrLanguage() == LANGUAGE_FRENCH ? u" : " : u": ", 256);
    }
    if (pSoldier) {
        if (pSoldier->_pSoldier)
            str::Append(name, LocationGetString(HUDSoldierDisplayNameKey(pSoldier->_pSoldier)), 256);
    } else if (pVehicle && !CPlayerManager::Get().IsSquadControls()) {
        str::Append(name, LocationGetString("code.vehicles.bmp"), 256);
    }
    if (pCore->_pStorage && pSoldier) {
        CPhysicalObject *pFlag = pCore->_pStorage->GetObject(CBaseObject::FLAG);
        if (pFlag && pFlag->GetInventoryDescKey() != CRC() && pFlag->GetInventoryDescKey() != NO_VALUE) {
            str::Append(name, u" ( ", 256);
            str::Append(name, LocationGetString(pFlag->GetInventoryDescKey()), 256);
            str::Append(name, u" )", 256);
        }
    }
    if (pSoldier) {
        const int ammo = GetAmmoCount();
        char text[16] = "";
        if (ammo >= 0)
            std::snprintf(text, sizeof text, "%d%%", ammo);
        str::Copy(ammoString, text, 16);
    }

    const ZeroPoint<float> scale = GetAspectScale();
    const ZeroPoint<float> base = Scaled(HUDUtil::AtLeft(s_HUDDPadLoc), GetAspectOffset()) + ZeroPoint<float>(_fTouchShift, 0.0f);
    const float nameWidth = static_cast<float>(pFont->GetWidth(name, true, -1));
    const ZeroPoint<float> cap = Scaled(s_HUDInfoBarCapSize, scale);
    const ZeroPoint<float> left = At(s_HUDInfoBarLoc, scale, base);
    _iconInfoCapLeft._Icon._Pos = left;
    _iconInfoCapLeft._Icon._Dims = cap;
    _iconInfoCapLeft._Icon._Color = s_HUDGroup1Color;
    const float centre = left.x + cap.x;
    _iconInfoCenter._Icon._Pos = ZeroPoint<float>(centre, left.y);
    _iconInfoCenter._Icon._Dims = ZeroPoint<float>(nameWidth, cap.y);
    _iconInfoCenter._Icon._Color = s_HUDGroup1Color;
    _iconInfoCapRight._Icon._Pos = ZeroPoint<float>(centre + nameWidth, left.y);
    _iconInfoCapRight._Icon._Dims = cap;
    _iconInfoCapRight._Icon._Color = s_HUDGroup1Color;
    _iconTeamText.SetTextLabel(name, CRC("console"));
    _iconTeamText._Icon._Pos = ZeroPoint<float>(centre, left.y - 1.0f);
    _iconTeamText._Icon._Color = s_HUDGroup3Color;
    _iconTeamText.SetAlpha(_fTeamFadeTime);
    if (!pWeapon)
        return;

    const CWeaponParams &params = *pWeapon->_pParams;
    if (params.bulletType == AMMO_NONE)
        _iconAmmoText.SetTextLabel("", CRC("console"));
    else
        _iconAmmoText.SetTextLabel(ammoString, CRC("console"));
    const float textY = left.y - cap.y * 0.35f;
    _iconAmmoText._Icon._Pos = ZeroPoint<float>(
            s_HUDWeaponOffset.x * scale.x * 0.9f + base.x - static_cast<float>(_iconAmmoText.GetTextWidth()), textY);
    _iconAmmoText._Icon._Color = s_HUDGroup2Color;
    if (params.icon != _weaponIconCRC) {
        _weaponIconCRC = params.icon;
        _iconWeapon.Setup(_weaponIconCRC, _weaponIconCRC, CRC());
    }
    _iconWeapon.SetScreenPos(At(s_HUDWeaponOffset, scale, base));
    _iconWeapon.SetScreenDims(Scaled(s_HUDWeaponSize, scale));
    _iconWeapon._Meter._Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
    _iconWeapon._Back._Color = ZeroColor(0x00, 0x00, 0x00, 0xff);
    _iconWeapon._Empty._Color = ZeroColor(0x00, 0x00, 0x00, 0xff);
    char projectiles[16] = "";
    if (pSoldier && params.projectileType != AMMO_NONE) {
        if (const int count = GetProjectileCount(pWeapon); count <= 20)
            std::snprintf(projectiles, sizeof projectiles, "%d", count);
        _iconWeapon.SetMeterPercentage(pWeapon->_Ammo[1] > 0 ? 1.0f : 0.0f);
    }
    if (params.bulletType != AMMO_NONE)
        _iconWeapon.SetMeterPercentage(static_cast<float>(pWeapon->_Ammo[0]) / static_cast<float>(params.clipSize));
    _iconWeaponText.SetTextLabel(projectiles, CRC("console"));
    _iconWeaponText._Icon._Pos = ZeroPoint<float>(s_HUDWeaponOffset.x * scale.x * 0.3f + base.x, textY);
    _iconWeaponText._Icon._Color = s_HUDGroup2Color;
}

void CHUDDPad::UpdateIconPulse(float dt) {
    const float pulse = s_HUDIconPulseTime > 0.0f ? dt / s_HUDIconPulseTime : dt;
    if (_bRadioActive) {
        _fRadioPulseTime = std::max(_fRadioPulseTime - pulse, 0.0f);
        _iconRadio._Icon._Color = GetPulseColor(ZeroColor(0xff, 0xff, 0xff, 0xff), s_HUDGroup3Color, _fRadioPulseTime);
    }
    if (_bAirStrikeActive) {
        _fAirStrikePulseTime = std::max(_fAirStrikePulseTime - pulse, 0.0f);
        _iconAirStrike._Icon._Color = GetPulseColor(s_HUDGroup2Color, s_HUDGroup3Color, _fAirStrikePulseTime);
    }
    _fUnderFireCounter -= dt;
    if (_fUnderFireCounter <= 0.0f)
        _fUnderFireCounter = UNDER_FIRE_COUNTER_RESET;
    if (_fExplosionDamageTimer > 0.0f)
        _fExplosionDamageTimer -= dt;
    if (_fExplosionDamageTimer < 0.0f)
        _fExplosionDamageTimer = 0.0f;
    const bool bFlash = _fUnderFireCounter <= 0.2f;
    const auto danger = [](HUDIcon &icon) {
        const unsigned char alpha = icon._Color.a;
        icon._Color = s_HUDDangerColor;
        icon._Color.a = alpha;
    };
    if (_state == HUD_DPAD_STATE_ROLES) {
        if (CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(_Team, false)) {
            ZeroList<CCore *> soldiers;
            pTeam->GetSoldiersDeep(soldiers, false);
            for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
                CAISoldier *pSoldier =
                        pNode->info && pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
                if (!pSoldier || !bFlash)
                    continue;
                auto &dir = _iconDirNWSE[GetRoleLocator(pSoldier->GetStartingRole())];
                if (pSoldier->_RulesHelper._Shield <= 0.0f)
                    danger(dir._Center._Icon);
                else if (!pSoldier->IsOut() && !pSoldier->_bMoving &&
                         CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, true) == COVERAGE_NONE)
                    danger(dir._Name._Icon);
            }
        }
    } else if (_state == HUD_DPAD_STATE_INDIVIDUALS) {
        for (int i = 0; i < 4; i++) {
            const auto &individual = _Individuals[i];
            CAISoldier *pSoldier = individual._bUsed && individual._pCore && individual._pCore->_pActor
                                           ? individual._pCore->_pActor->GetSoldierPtr()
                                           : nullptr;
            if (!pSoldier || !pSoldier->_RulesHelper._bUnderFire)
                continue;
            if (pSoldier->_RulesHelper._Shield <= 0.0f && bFlash)
                danger(_iconDirNWSE[GetRoleLocator(pSoldier->GetStartingRole())]._Center._Icon);
            else if (!pSoldier->IsOut() && !pSoldier->_bMoving)
                danger(_iconDirNWSE[i]._Name._Icon);
        }
    }
    if (bFlash && ViewedSoldier() && GetAmmoCount() < 1)
        _iconAmmoText._Icon._Color = s_HUDDangerColor;
    if (_prevCE < 0.5f && _fCE >= 0.5f)
        _fUnderFireCounter = 0.2f;
    if ((_fExplosionDamageTimer > 0.0f || _fCE >= 0.5f) && _fUnderFireCounter <= 0.2f) {
        _LeftBracket._Icon._Color = s_HUDDangerColor;
        _RightBracket._Icon._Color = s_HUDDangerColor;
        _DangerFrameAlpha = maxOpacity;
        return;
    }
    // (in the original int(maxOpacity * dt))
    _DangerFrameAlpha = std::max(std::clamp(_DangerFrameAlpha, 0, maxOpacity) - _nPictures * (maxOpacity / 30), 0);
}

void CHUDDPad::UpdateCEMeter(float dt) {
    CAISoldier *pViewed = ViewedSoldier();
    CAITeam *pTeam = pViewed ? pViewed->GetTeam() : nullptr;
    if (!pTeam) {
        _fCE = _fCEvel = _fCECount = _fCECountVel = _fCEPulse = 0.0f;
        return;
    }
    _fExplosionDamageTimer = 0.0f;
    if (const CAITeam *pRoot = pTeam->GetRoot(); pRoot->_bSplit && !pRoot->_bBuddiesMoved)
        pTeam = pTeam->GetRoot();
    ZeroList<CCore *> soldiers;
    pTeam->GetSoldiersDeep(soldiers, false);
    int guns = 0;
    float shield = 1.0f;
    for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAISoldier *pSoldier = pNode->info && pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier->IsOut())
            continue;
        shield = std::min(shield, pSoldier->_RulesHelper._Shield);
        int sectors = pSoldier->_RulesHelper._InTeamSectorCount;
        if (pSoldier->GetRulesHelperRoot()._State == CAIRulesHelper::STATE_SUPPRESSED)
            sectors = 4;
        guns = std::min(std::max(guns, sectors), 4);
    }
    const auto spring = [dt](float &value, float &velocity, float target, float smoothTime) {
        value = SmoothCD(value, target, velocity, smoothTime, dt);
        if (Zero_abs(value - target) < 0.005f) {
            velocity = 0.0f;
            value = target;
        }
    };
    spring(_fCECount, _fCECountVel, s_HUD_CE_GunCountPercent[guns], 0.75f);
    const float target = ((1.0f - _fCECount) * (1.0f - shield) + _fCECount) * hackScale;
    _prevCE = _fCE;
    spring(_fCE, _fCEvel, target, 0.01f);
    _fCEPulse = 0.0f;
    _LeftBracket._Icon._Color = s_HUDGroup5Color;
    _RightBracket._Icon._Color = s_HUDGroup5Color;
    _LeftBracket._Icon._bVisible = 1;
    _RightBracket._Icon._bVisible = 1;
}

void CHUDDPad::SetRadioActive(bool bActive, bool bPulse) {
    _iconRadio._Icon._bVisible = bActive;
    _bRadioActive = bActive;
    if (bActive && bPulse)
        _fRadioPulseTime = static_cast<float>(s_HUDIconPulseCount);
}

void CHUDDPad::SetAirStrikeActive(bool bActive, bool bPulse) {
    _bAirStrikeActive = bActive;
    if (bActive && bPulse)
        _fAirStrikePulseTime = static_cast<float>(s_HUDIconPulseCount);
}

CHUDDPad::TPanelLocators CHUDDPad::GetRoleLocator(CAISoldier::TRole role) {
    switch (role) {
    case CAISoldier::ROLE_RIFLEMAN: return eDPadLocator_S;
    case CAISoldier::ROLE_GRENADIER: return eDPadLocator_W;
    case CAISoldier::ROLE_AUTORIFLEMAN: return eDPadLocator_E;
    default: return eDPadLocator_N;
    }
}

CAISoldier::TRole CHUDDPad::GetLocatorRole(CHUDDPad::TPanelLocators locator) {
    switch (locator) {
    case eDPadLocator_E: return CAISoldier::ROLE_AUTORIFLEMAN;
    case eDPadLocator_S: return CAISoldier::ROLE_RIFLEMAN;
    case eDPadLocator_W: return CAISoldier::ROLE_GRENADIER;
    default: return CAISoldier::ROLE_TEAMLEADER;
    }
}

void CHUDDPad::SetSelectedSoldier(CAISoldier::TRole role) {
    _lastPanel = _panelTeam;
    _panelTeam = GetRoleLocator(role);
}

void CHUDDPad::SetSelectedIndividual(CCore *pCore, bool bAddOnFail) {
    for (bool bAdd = bAddOnFail && pCore;; bAdd = false) {
        for (int i = 0; i < 4; i++) {
            if (_Individuals[i]._bUsed && _Individuals[i]._pCore == pCore) {
                _panelIndividual = static_cast<TPanelLocators>(i);
                return;
            }
        }
        if (!bAdd)
            return;
        AddIndividual(pCore);
    }
}

void CHUDDPad::SetSelectedIndividual(CHUDDPad::TPanelLocators dir) {
    if (_Individuals[dir]._bUsed && _Individuals[dir]._pCore)
        _panelIndividual = dir;
}

CCore *CHUDDPad::GetSelectedIndividual() const {
    return _Individuals[_panelIndividual]._pCore;
}

void CHUDDPad::AddIndividual(CCore *pCore) {
    for (const auto &individual : _Individuals)
        if (individual._bUsed && individual._pCore == pCore)
            return;
    for (int i = 0; i < 4; i++) {
        if (_Individuals[i]._bUsed)
            continue;
        _Individuals[i]._bUsed = true;
        _Individuals[i]._pCore = pCore;
        _Individuals[i]._Icon = static_cast<TIconDisplayType>(HUD_DPAD_ICON_INDIVIDUAL_A + i);
        return;
    }
}

void CHUDDPad::RemoveIndividual(CCore *pCore) {
    for (auto &individual : _Individuals) {
        if (individual._pCore != pCore)
            continue;
        individual._bUsed = false;
        individual._pCore = nullptr;
        individual._bInGroup = true;
        individual._bPosseHold = false;
        return;
    }
}

int CHUDDPad::GetAmmoCount() {
    if (g_bHACKTrainingFillAmmo)
        return 100;
    const CWeapon *pWeapon = GetWeapon();
    if (!pWeapon)
        return 0;
    CInventory *pInventory = pWeapon->_pInventory;
    const AMMO_TYPE type = pWeapon->_pParams->bulletType;
    const int count = pInventory->GetCount(type);
    const int max = type == AMMO_NONE ? 0 : pInventory->_MaxCount[type];
    return count < max ? std::clamp((count * 100 + max / 2) / max, 0, 100) : 100;
}

int CHUDDPad::GetProjectileCount(CWeapon *pWeapon) {
    if (g_bHACKTrainingFillAmmo)
        return 100;
    return pWeapon ? pWeapon->_pInventory->GetCount(pWeapon->_pParams->projectileType) : 0;
}

CWeapon *CHUDDPad::GetWeapon() {
    const CAISoldier *pSoldier = ViewedSoldier();
    return pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->_pPrimaryWeapon : nullptr;
}

ZeroColor CHUDDPad::GetPulseColor(const ZeroColor &start, const ZeroColor &pulse, float fTime) {
    const float f = (Zero_cos(fTime * 6.28318f) + 1.0f) * 0.5f;
    const auto mix = [f](unsigned char a, unsigned char b) {
        return static_cast<unsigned char>(
                std::clamp(static_cast<float>(a - b) * f + static_cast<float>(b), 0.0f, 255.0f));
    };
    ZeroColor result;
    result.r = mix(start.r, pulse.r);
    result.g = mix(start.g, pulse.g);
    result.b = mix(start.b, pulse.b);
    result.a = mix(start.a, pulse.a);
    return result;
}

void CHUDDPad::HideIcons() {
    for (HUDStandardIcon *pIcon : {&_iconBuddyTeam1Button, &_iconBuddyTeam2Button, &_iconPosseAction, &_iconRadio,
            &_iconAirStrike, &_iconAirStrikeNum, &_iconC4, &_iconInfoCapLeft, &_iconInfoCapRight, &_iconInfoCenter,
            &_iconWeaponText, &_iconTeamText, &_iconAmmoText, &_iconActionButton, &_LeftBracket, &_RightBracket})
        pIcon->_Icon._bVisible = 0;
    for (auto &dir : _iconDirNWSE)
        dir._Back._Icon._bVisible = dir._Center._Icon._bVisible = dir._Name._Icon._bVisible =
                dir._Link._Icon._bVisible = 0;
    _iconWeapon._Meter._bVisible = _iconWeapon._Back._bVisible = _iconWeapon._Empty._bVisible = 0;
}

CHUDDPad::TPanelLocators CHUDDPad::GetIndividual(CCore *individual) const {
    for (int i = 0; i < 4; i++)
        if (_Individuals[i]._pCore == individual)
            return static_cast<TPanelLocators>(i);
    return eDPadPanelLocatorCount;
}

void CHUDDPad::ToggleInGroup(CCore *pCore) {
    if (const TPanelLocators i = GetIndividual(pCore); i < eDPadPanelLocatorCount)
        _Individuals[i]._bInGroup = !_Individuals[i]._bInGroup;
}

void CHUDDPad::TogglePosseOrder(CCore *pCore) {
    if (const TPanelLocators i = GetIndividual(pCore); i < eDPadPanelLocatorCount)
        _Individuals[i]._bPosseHold = !_Individuals[i]._bPosseHold;
}

bool CHUDDPad::IsIndividualInGroup(CCore *pCore) {
    const TPanelLocators i = GetIndividual(pCore);
    return i < eDPadPanelLocatorCount && _Individuals[i]._bInGroup;
}

bool CHUDDPad::GetIndividualPosseHold(CCore *pCore) {
    const TPanelLocators i = GetIndividual(pCore);
    return i < eDPadPanelLocatorCount && _Individuals[i]._bPosseHold;
}

// for someone who is not one of the four the original reads and writes one entry past the end
void CHUDDPad::SetIndividualPosseHold(CCore *pCore, bool bHold) {
    if (const TPanelLocators i = GetIndividual(pCore); i < eDPadPanelLocatorCount)
        _Individuals[i]._bPosseHold = bHold;
}

void CHUDDPad::GetGroupList(ZeroList<CCore *> &cores) {
    for (const auto &individual : _Individuals)
        if (individual._bInGroup && individual._pCore)
            cores.Append(individual._pCore);
}

void CHUDDPad::BuildCEMeter() {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!pViewed || (pViewed->_pActor && pViewed->_pActor->GetVehiclePtr()))
        return;
    // the texture's quarter ring turns about uv0; the screen's x axis is squeezed by the picture's shape
    ZeroVector2 uvArm(s_HUD_CE_uvStart.x - s_HUD_CE_uv0.x, s_HUD_CE_uvStart.y - s_HUD_CE_uv0.y);
    uvArm.SetLength(uvArm.GetLength() * 1.5f);
    const float squeeze = 1.3333334f / ZeroVideo::GetVideo()->_pCamera->GetAspectRatio() * GetScreenWide() / GetScreenTall();
    const ZeroPoint<float> scale = GetAspectScale(), offset = GetAspectOffset();
    const ZeroPoint<float> pos = At(s_HUD_CE_RightBracketPos, scale, Scaled(HUDUtil::AtRight(s_HUD_CE_BackgroundPos), offset));
    const ZeroPoint<float> dims = Scaled(s_HUD_CE_RightBracketDims, scale);
    const auto onScreen = [&](const ZeroVector2 &uv) {
        return ZeroVector2(uv.x * dims.x + pos.x - dims.x, uv.y * dims.y + pos.y - dims.y);
    };
    const ZeroVector2 centre = onScreen(s_HUD_CE_uv0), start = onScreen(s_HUD_CE_uvStart),
                      end = onScreen(s_HUD_CE_uvEnd);
    ZeroVector2 arm(start.x - centre.x, start.y - centre.y);
    const ZeroVector2 endArm(end.x - centre.x, end.y - centre.y);
    const float sweep = -Zero_acos(arm.GetNormalize().Dot(endArm.GetNormalize()));
    arm.SetLength(arm.GetLength() * 1.5f);

    HUD_VERTEX verts[32];
    int count = 0;
    const auto add = [&](float angle, const ZeroColor &color) {
        const float c = Zero_cos(angle), s = Zero_sin(angle);
        verts[count]._pos = ZeroVector2((c * arm.x - s * arm.y) * squeeze + centre.x, s * arm.x + c * arm.y + centre.y);
        verts[count]._uv =
                ZeroVector2(c * uvArm.x - s * uvArm.y + s_HUD_CE_uv0.x, s * uvArm.x + c * uvArm.y + s_HUD_CE_uv0.y);
        verts[count++]._col = color;
    };
    const auto begin = [&](const ZeroColor &color) {
        verts[0] = {centre, s_HUD_CE_uv0, color};
        verts[1] = {ZeroVector2(centre.x + arm.x, centre.y + arm.y),
                ZeroVector2(s_HUD_CE_uv0.x + uvArm.x, s_HUD_CE_uv0.y + uvArm.y), color};
        count = 2;
    };
    const float step = 0.05f;
    float param = 0.0f;
    bool bAny = false;
    begin(ZeroColor(0xff, 0xff, 0x00, 0xff));
    if (_fCECount > 0.01f) {
        do {  // yellow to red over the part the number of guns makes
            param = std::min(param + step, _fCECount);
            add(param * sweep, ZeroColor(0xff, static_cast<unsigned char>((1.0f - param / _fCECount) * 255.0f), 0x00, 0xff));
        } while (param < _fCECount);
        bAny = true;
    }
    if (_fCE > param) {
        do {
            param = std::min(param + step, _fCE);
            add(param * sweep, ZeroColor(0xff, 0x00, 0x00, 0xff));
        } while (param < _fCE);
    } else if (!bAny) {
        return;
    }
    if (param < 1.0f)
        add(std::min(param + step, 1.0f) * sweep, ZeroColor(0xff, 0x00, 0x00, 0x00));
    g_HUDIconManager->SubmitFan(verts, count, CHUDTexGroups::Get().GetTexGroup(HUD_CE_FRAME_FILL));

    if (_fCECount <= 0.01f)
        return;  // the original draws a fan without a triangle then
    begin(_RightBracket._Icon._Color);
    param = 0.0f;
    do {
        param = std::min(param + step, _fCECount);
        add((param + step) * sweep, _RightBracket._Icon._Color);
    } while (param < _fCECount);
    g_HUDIconManager->SubmitFan(verts, count, CHUDTexGroups::Get().GetTexGroup(HUD_CE_FRAME_TICKS));
}

void CHUDDPad::SetState(THUDDPadGuideState value) {
    _state = value;  // inlined
}

void CHUDDPad::SetTeamPanel(CHUDDPad::TPanelLocators panel) {
    _panelTeam = panel;  // inlined
}

CCore *CHUDDPad::GetIndividual(CHUDDPad::TPanelLocators dir) const {
    return _Individuals[dir]._pCore;  // inlined
}

void CHUDDPad::Hide(bool bHide) {
    _hide = bHide;  // inlined
}

void CHUDDPad::SetSelectLocked(bool value) {
    _bSelectLocked = value;  // inlined
}

bool CHUDDPad::GetSelectLocked() {
    return _bSelectLocked;  // inlined
}

void CHUDDPad::SetExplosionDamageTimer(float value) {
    _fExplosionDamageTimer = value;  // inlined
}

}  // namespace fswth
