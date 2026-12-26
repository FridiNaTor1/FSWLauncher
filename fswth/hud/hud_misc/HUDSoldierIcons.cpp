#include "fswth/hud/hud_misc/HUDSoldierIcons.h"

#include <algorithm>
#include <iterator>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIRulesHelper.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/CHUDBusyIndicator.h"
#include "fswth/hud/hud_misc/CHUDActorData.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/xact.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

static constexpr float s_IconSize = 20.0f;
static constexpr float s_DeathTime = 3.0f;
static constexpr float s_StatusStep = 1.0f / 30.0f;
static constexpr ZeroColor s_White(255, 255, 255, 0);
static constexpr ZeroColor s_EnemyColor(0xa0, 0x20, 0x20, 0xff);
static constexpr ZeroColor s_EngagedColor(0xa0, 0xa0, 0x20, 0xff);

// Slots of _statusBuffer. Engaged: 3 to 6, for up to three men more than one
enum : int {
    STATUS_NONE, STATUS_DEAD, STATUS_SUPPRESSED, STATUS_ENGAGED, STATUS_LOST = 7, STATUS_COUNT,
};

static void Show(HUDStandardIcon &icon) {
    icon.SetVisible(true);
    icon.Submit();
}

static void ShowName(HUDSoldierIcons &icons, const CPlayer *pPlayer, const CFaction *pFaction) {
    str::Copy(icons._wszPlayerName, pPlayer->_playerName, std::size(icons._wszPlayerName));
    Show(icons._Name);
    icons._Name.SetTextLabel(icons._wszPlayerName, CRC("console"));
    if (pFaction)
        icons._Name.SetColor(ZeroColor(static_cast<uint32_t>(pFaction->_Color)), false);
    icons._Name.SetAlpha(1.0f);
}

void HUDSoldierIcons::Setup(CHUDActorData *pActorData) {
    _pActorData = pActorData;
    _Indicator.Setup(DISPLAY_TYPE_NONE, false);
    _Indicator.SetScreenDims(ZeroPoint<float>(s_IconSize, s_IconSize));
    _Indicator.SetJustifyFlags(0x42);
    _Indicator.SetVisible(false);
    _Indicator.SetShadow(true);

    _Status.Setup(DISPLAY_TYPE_NONE, false);
    _Status.SetScreenOffset(ZeroPoint<float>(0.0f, -s_IconSize));
    _Status.SetScreenDims(ZeroPoint<float>(s_IconSize, s_IconSize));
    _Status.SetJustifyFlags(0x42);
    _Status.SetVisible(false);
    _Status.SetShadow(true);

    _Shield.Setup(DISPLAY_TYPE_SHIELD, DISPLAY_TYPE_SHIELD_BACK, DISPLAY_TYPE_NONE);
    _Shield.SetScreenDims(ZeroPoint<float>(s_IconSize, s_IconSize));
    _Shield.SetJustifyFlags(0x42);
    _Shield.SetMeterMode(METERMODE_TOP_TO_BOTTOM);
    _Shield.SetVisible(false);

    _Name.Setup(DISPLAY_TYPE_NONE, false);
    _Name.SetScreenOffset(ZeroPoint<float>(0.0f, -2.0f * s_IconSize));
    _Name.SetJustifyFlags(0x42);
    _Name.SetVisible(false);
    _Name.SetUseTextLabel(true);
    _Name.SetShadow(true);
    _fDeathAlpha = s_DeathTime;
}

void HUDSoldierIcons::Clear() {
    _curStatus = -1;
    std::fill(std::begin(_statusBuffer), std::end(_statusBuffer), 0);
    _statusTime = 0.0f;
    _pActorData = nullptr;
    _Indicator.Cleanup();
    _Status.Cleanup();
    _Shield.Cleanup();
    _Name.Cleanup();
    _fDeathAlpha = s_DeathTime;
}

void HUDSoldierIcons::Update(float dt) {
    _Indicator.SetVisible(false);
    _Status.SetVisible(false);
    _Shield.SetVisible(false);
    CAIActor *pActor = _pActorData ? _pActorData->GetAIActor() : nullptr;
    if (!pActor || CRulesManager::Get()._Difficulty == DIFFICULTY_IRON || g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE)
        return;
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if ((CHUDCmd::Get()._Flags & 0x1000) || CScriptManager::Get()._bGameOver || !pViewed)
        return;
    if (!pActor->IsHostileTo(static_cast<int>(pViewed->GetSide())))
        UpdateFriendly(dt);
    else if (pActor->_pCore->_eType != CCore::CT_CIVILIAN)
        UpdateOpFor(dt);
}

void HUDSoldierIcons::UpdateOpFor(float dt) {
    _Indicator.SetVisible(false);
    _Status.SetVisible(false);
    _Shield.SetVisible(false);
    _Name.SetVisible(false);
    CAIActor *pActor = _pActorData ? _pActorData->GetAIActor() : nullptr;
    CCore *pCore = pActor ? pActor->_pCore : nullptr;
    if (!pCore)
        return;
    const CHUDActorData::CTeamInfo &best = _pActorData->_TeamInfo[_pActorData->GetBestKnownTeam()];
    ZeroVector3 pos = best._LastKnownPos;
    pos.y += 0.75f;
    _Status.SetWorldPos(pos);
    _Status.SetScreenDims(ZeroPoint<float>(s_IconSize, s_IconSize));
    ZeroPoint<float> uvs[4] = {{0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}};
    _Status.SetUVs(uvs, true);
    _Indicator.SetWorldPos(pos);
    _Name.SetWorldPos(pos);
    _Indicator.SetDisplayType(DISPLAY_TYPE_ARROW);
    Show(_Indicator);
    _Indicator.SetColor(s_EnemyColor, false);

    const float unseenAlpha = 1.0f -
            std::clamp(best._TimeSinceLastVisible / HUDConfig.Float(HUD_CFG_FLT_ENEMY_INVIS_LIFETIME), 0.0f, 1.0f);
    int status = STATUS_NONE;
    if (_pActorData->_bDead) {
        status = STATUS_DEAD;
    } else if (best._TimeSinceLastVisible >= 1.0f) {
        status = STATUS_LOST;
        _Status.SetColor(s_White, true);
        Show(_Status);
        _Status.SetAlpha(unseenAlpha);
        _Indicator.SetAlpha(unseenAlpha);
        _Shield.SetAlpha(unseenAlpha);
    } else {
        CAIRulesHelper &rules = pActor->GetRulesHelperRoot();
        if (rules._State == CAIRulesHelper::STATE_SUPPRESSED || rules._bPotShot)
            status = STATUS_SUPPRESSED;
        else if (rules.IsEngaged())
            status = STATUS_ENGAGED + std::clamp(rules._InTeamSectorCount - 1, 0, 3);
        const CAISoldier *pSoldier = pCore->GetAISoldier();
        if (CNetState::Get().IsMultiplayer() &&
                ((pSoldier && pSoldier->_Role == CAISoldier::ROLE_TEAMLEADER) || pCore->GetAIVehicle())) {
            const CPlayer *pPlayer = pCore->_pControllingPlayer;
            if (pPlayer && pPlayer->_bInGame)
                ShowName(*this, pPlayer, CFactionManager::Get().GetFaction(pPlayer->_cFactionName));
        }
    }

    // The status shown changes only when another one held longer: one step for each of the original's pictures
    for (_statusTime = std::min(_statusTime + dt, 0.5f); _statusTime >= s_StatusStep; _statusTime -= s_StatusStep) {
        for (int &count : _statusBuffer)
            count = std::max(count - 1, 0);
        if (status > STATUS_NONE && status < STATUS_COUNT)
            _statusBuffer[status] = std::min(_statusBuffer[status] + 2, 20);
    }
    if (_curStatus < 0 || _statusBuffer[status] >= _statusBuffer[_curStatus])
        _curStatus = status;

    switch (_curStatus) {
    case STATUS_DEAD: {
        _fDeathAlpha -= dt;
        const float alpha = std::min(_fDeathAlpha * 0.5f, 1.0f);
        _Status.SetColor(s_White, true);
        _Status.SetAlpha(alpha);
        _Indicator.SetAlpha(alpha);
        _Status.SetDisplayType(DISPLAY_TYPE_DEAD_SKULL);
        Show(_Status);
        break;
    }
    case STATUS_SUPPRESSED:
        _Indicator.SetColor(s_EngagedColor, false);
        _Status.SetColor(s_EngagedColor, false);
        _Status.SetDisplayType(DISPLAY_TYPE_SUPPRESSED);
        Show(_Status);
        break;
    case STATUS_ENGAGED:
    case STATUS_ENGAGED + 1:
    case STATUS_ENGAGED + 2:
    case STATUS_ENGAGED + 3: {
        _Indicator.SetColor(s_EngagedColor, false);
        _Status.SetColor(s_EngagedColor, false);
        const int count = _curStatus - STATUS_ENGAGED;
        if (count > 0) {
            // One bar for each man that fires at him
            uvs[1].y = static_cast<float>(count);
            _Status.SetUVs(uvs, true);
            _Status.SetScreenDims(ZeroPoint<float>(s_IconSize, static_cast<float>(count) * 0.25f * s_IconSize));
            _Status.SetDisplayType(DISPLAY_TYPE_ENGAGED);
            Show(_Status);
        }
        break;
    }
    case STATUS_LOST:
        _Status.SetColor(s_White, true);
        _Status.SetDisplayType(DISPLAY_TYPE_LAST_VISIBLE);
        Show(_Status);
        _Status.SetAlpha(unseenAlpha);
        _Indicator.SetAlpha(unseenAlpha);
        _Shield.SetAlpha(unseenAlpha);
        break;
    default: break;
    }

    // Seen by the viewed team itself: full strength. Known to somebody else: faint
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    bool bKnownToViewed = false;
    if (pViewed) {
        if (CAISoldier *pViewedSoldier = pViewed->GetAISoldier(); pViewedSoldier && pViewedSoldier->GetTeam())
            bKnownToViewed =
                    _pActorData->_TeamInfo[CHUDActorData::GetIndexFromCRC(pViewedSoldier->GetTeam()->_Label)]._bKnown;
        if (!bKnownToViewed && pViewed->GetAIVehicle())
            bKnownToViewed =
                    _pActorData->_TeamInfo[CHUDActorData::GetIndexFromCRC(pViewed->GetAIVehicle()->GetVehicle()->_crcGroup)]
                            ._bKnown;
    }
    if (bKnownToViewed || best._bKnown) {
        float alpha = bKnownToViewed ? 1.0f : 0.35f;
        if (_pActorData->_bDead)
            alpha = std::min(alpha, _fDeathAlpha * 0.5f);
        _Indicator.SetAlpha(alpha);
        _Status.SetAlpha(alpha);
    }
    if (pCore->GetAIVehicle()) {
        _Indicator.SetVisible(false);
        _Status.SetVisible(false);
        _Shield.SetVisible(false);
    }
}

void HUDSoldierIcons::UpdateFriendly(float dt) {
    _Indicator.SetVisible(false);
    _Status.SetVisible(false);
    _Shield.SetVisible(false);
    _Name.SetVisible(false);
    CAIActor *pActor = _pActorData ? _pActorData->GetAIActor() : nullptr;
    CCore *pCore = pActor ? pActor->_pCore : nullptr;
    if (!pCore)
        return;
    const CAITeam *pCurrent = HUDFacade::GetCurrentTeam();
    CAITeam *pTeam = pActor->GetTeam();
    const bool bCurrentTeam = pCurrent && pTeam && pCurrent->_Label == pTeam->GetRoot()->_Label;
    CAISoldier *pSoldier = pCore->GetAISoldier();
    if (pSoldier && pSoldier->IsDefensiveSuppressing() && !bCurrentTeam && pSoldier->GetTeam())
        CHUDDesignatorManager::Get().DefensiveSuppression(pSoldier->GetTeam()->GetRoot()->_Label);
    if (!_pActorData->_TeamInfo[1]._bKnown)
        return;
    ZeroVector3 pos = pSoldier && pSoldier->_pVehicle ? ZeroVector3(pSoldier->_pVehicle->_WorldMtx.posit___) : pActor->GetWorldPos();
    pos.y += 0.75f;
    _Name.SetWorldPos(pos);
    _Status.SetWorldPos(pos);
    _Shield.SetWorldPos(pos);
    if (CNetState::Get().IsMultiplayer() && ((pSoldier && pSoldier->IsLeader()) || pCore->GetAIVehicle())) {
        const CPlayer *pPlayer = pCore->_pControllingPlayer;
        if (pPlayer && pPlayer != CPlayerManager::Get().GetLocalPlayer() && pPlayer->_bInGame) {
            const CFaction *pFaction = CFactionManager::Get().GetFaction(pPlayer->_cFactionName);
            bool bShow = true;
            // With the squad interface only the squad's own vehicles carry a name
            if (pFaction && pFaction->_bUseSquadInterface && pCore->GetAIVehicle()) {
                const CRC group = pCore->GetAIVehicle()->GetVehicle()->_crcGroup;
                bShow = group == pFaction->_alphaGroup || group == pFaction->_bravoGroup || group == pFaction->_charlieGroup ||
                        group == pFaction->_deltaGroup;
            }
            if (bShow)
                ShowName(*this, pPlayer, CFactionManager::Get().GetFaction(pActor));
        }
    }
    if (!bCurrentTeam)
        return;
    if (_pActorData->_bDead) {
        _Status.SetDisplayType(DISPLAY_TYPE_DEAD_SKULL);
        Show(_Status);
    }
    if (pCore->GetAIVehicle()) {
        _Indicator.SetVisible(false);
        _Status.SetVisible(false);
        _Shield.SetVisible(false);
    }
}

HUDSoldierIcons::HUDSoldierIcons() : _wszPlayerName{} {
    Clear();
}

HUDSoldierIcons::~HUDSoldierIcons() {
    Clear();
}

}  // namespace fswth
