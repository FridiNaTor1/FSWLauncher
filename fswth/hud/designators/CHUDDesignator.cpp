#include "fswth/hud/designators/CHUDDesignator.h"

#include <algorithm>
#include <cstdio>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

static const float VISIBLE_ZONE = 0.5f;
static const float VerticalOffset = 84.0f;

CHUDDesignator::CHUDDesignator() : _Type(TYPE_INDIVIDUAL), _Flags(NO_FLAGS), _pCore(nullptr) {}

CHUDDesignator::~CHUDDesignator() {}

void CHUDDesignator::Cleanup() {
    *this = CHUDDesignator();
}

void CHUDDesignator::SetFlag(CHUDDesignator::TFlags flag, bool b) {
    _Flags = b ? _Flags | flag : _Flags & ~flag;  // inlined
}

void CHUDDesignator::ClearFlag(CHUDDesignator::TFlags flag) {
    _Flags &= ~flag;  // inlined
}

bool CHUDDesignator::IsFlag(CHUDDesignator::TFlags flag) {
    return (_Flags & flag) != 0;  // inlined
}

void CHUDDesignator::SetType(CHUDDesignator::TType value) {
    _Type = value;  // inlined
}

CHUDDesignator::TType CHUDDesignator::GetType() {
    return _Type;  // inlined
}

void CHUDDesignator::SetAISoldier(CAISoldier *pAISoldier) {
    _pCore = pAISoldier ? pAISoldier->_pCore : nullptr;  // inlined
}

void CHUDDesignator::SetAIVehicle(CAIVehicle *pAIVehicle) {
    _pCore = pAIVehicle ? pAIVehicle->_pCore : nullptr;  // inlined
}

CAISoldier *CHUDDesignator::GetAISoldier() {
    return _pCore ? _pCore->GetAISoldier() : nullptr;  // inlined
}

CAIVehicle *CHUDDesignator::GetAIVehicle() {
    return _pCore ? _pCore->GetAIVehicle() : nullptr;  // inlined
}

CAITeam *CHUDDesignator::GetAITeam() {
    return _hAITeam.GetAITeam();  // inlined
}

const CHUDDesignatorAnim &CHUDDesignator::GetAnim() const {
    return _Anim;  // inlined
}

CHUDDesignatorAnim &CHUDDesignator::GetAnim() {
    return _Anim;  // inlined
}

void CHUDDesignator::UpdateDeltaT(float dt) {
    _Anim.Update(dt);  // inlined
}

void CHUDDesignator::SetAITeam(CAITeam *pAITeam) {
    _hAITeam = CAIManager::Get()._teamHandleManager.FindAITeamHandle(pAITeam);
}

void CHUDDesignator::PerFrameUpdate(ZeroCamera *pCam, CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bSoldierMode,
        bool bZoom) {
    UpdateText(pCam, pAIActor, bSoldierMode);
    UpdatePos(pCam);
}

// Keeps what is outside 8/10 of the screen on that border, on the line to its middle.
static TScreenEdge s_ProjectToScreen(ZeroCamera *pCam, const ZeroVector3 &WorldPos, ZeroPoint<float> &outPoint) {
    const float limit = 0.8f;
    const ZeroMatrix &proj = pCam->GetProjMatrix(), &world = pCam->_WorldMtx;
    const ZeroVector3 position = world.posit___, front = world.front___, up = world.up___, right = world.right___;
    const ZeroVector3 to = WorldPos - position;
    const float inverse = 1.0f / std::max(front.Dot(to), 0.1f);
    float y = proj.up___.y * inverse * up.Dot(to), x = proj.right___.x * inverse * right.Dot(to);
    TScreenEdge edge = WITHIN_BOUNDARIES_SE;
    if (y < -limit || y > limit) {
        edge = y > limit ? TOP_EDGE_SE : BOTTOM_EDGE_SE;
        const float scale = (y > limit ? limit : -limit) / y;
        x *= scale;
        y *= scale;
    }
    if (x < -limit || x > limit) {
        edge = x > limit ? RIGHT_EDGE_SE : LEFT_EDGE_SE;
        const float scale = (x > limit ? limit : -limit) / x;
        x *= scale;
        y *= scale;
    }
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    outPoint.x = (x * GetScreenWide() + 1.0f) * static_cast<float>(pVideo->_Width) * 0.5f;
    outPoint.y = (1.0f - y * GetScreenTall()) * static_cast<float>(pVideo->_Height) * 0.5f;
    return edge;
}

void CHUDDesignator::UpdateStatusIndividual(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode) {
    CAISoldier *pSoldier = GetAISoldier();
    if (!pSoldier) {
        ClearFlag(ACTIVE);
        return;
    }
    CHuman *pHuman = pSoldier->_pSoldier;
    SetFlag(ACTIVE, pHuman->_DmgState < DMG_IMMOBILE);
    if (!IsFlag(ACTIVE) || _Anim.IsFlag(CHUDDesignatorAnim::FLASH_DURATION_VALID))
        return;
    const bool bOnScreen = IsFlag(DESIGNATOR_WITHIN_BOUNDARIES);
    bool bShow = pSoldier == pAIActor && bSoldierMode;
    if (!bZoom && pCurrAITeam && pSoldier->GetTeam() && pSoldier->GetTeam()->GetRoot() == pCurrAITeam && bOnScreen)
        bShow = true;
    if (_Anim.IsFlag(CHUDDesignatorAnim::ALWAYSON) && bOnScreen)
        bShow = true;
    if (bShow && !(pSoldier == pAIActor && bSoldierMode)) {
        const int width = ZeroVideo::GetVideo()->_Width;
        const int fromMiddle = std::abs(_Anim._Vis._ScreenPos.x - width / 2);
        if (fromMiddle > static_cast<int>(static_cast<float>(width) * VISIBLE_ZONE * 0.5f))
            bShow = false;
    }
    if (bShow && !(pHuman->_Flags & ZeroObject::FLAG_HIDDEN) && !pHuman->IsRidingInVehicle()) {
        _Anim.ClearFlag(CHUDDesignatorAnim::HIDE);
        return;
    }
    _Anim.EndFlash();
    _Anim.SetFlag(CHUDDesignatorAnim::HIDE, true);
    _Anim.ClearFlag(CHUDDesignatorAnim::ALWAYSON);
}

void CHUDDesignator::UpdateStatusVehicle(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode) {
    CAIVehicle *pVehicle = GetAIVehicle();
    SetFlag(ACTIVE, pVehicle && pVehicle != pAIActor);
    if (!IsFlag(ACTIVE))
        return;
    const bool bShow = !bZoom && !bSoldierMode;
    if (!bShow)
        _Anim.EndFlash();
    _Anim.SetFlag(CHUDDesignatorAnim::HIDE, !bShow);
    _Anim.SetFlag(CHUDDesignatorAnim::ALWAYSON, bShow);
    _Anim._Vis._ArrowColor = _Anim._Vis._TextColor;
}

void CHUDDesignator::UpdateStatusTeam(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode) {
    CAITeam *pTeam = GetAITeam();
    if (!pTeam) {
        ClearFlag(ACTIVE);
        return;
    }
    CFactionManager &factions = CFactionManager::Get();
    const CFaction *pLocal = factions.GetLocalPlayerFaction();
    CAITeam *pRoot = pTeam->GetRoot();
    if (pRoot && pRoot->_bSplit && !pRoot->_bBuddiesMoved)
        SetFlag(ACTIVE, pTeam != pCurrAITeam && pRoot == pTeam && pRoot->GetSoldierCount(true) >= 1);
    else
        SetFlag(ACTIVE, pTeam != pCurrAITeam && pTeam->_Soldiers.GetCount() >= 1);
    if (!IsFlag(ACTIVE))
        return;
    if (pTeam->_pLeaderAI)
        if (const CAISoldier *pLeader = pTeam->_pLeaderAI->GetAISoldier())
            _pCore = pLeader->_pCore;
    bool bShow = !bZoom && !bSoldierMode;
    if (pAIActor && pAIActor->_pCore->_cFaction != pLocal->_crcFactionName)
        bShow = false;
    if (const CFaction *pFaction = pCurrAITeam ? factions.GetFaction(pCurrAITeam) : nullptr)
        if (pFaction->_crcFactionName != pLocal->_crcFactionName)
            bShow = false;
    if (!bShow)
        _Anim.EndFlash();
    _Anim.SetFlag(CHUDDesignatorAnim::HIDE, !bShow);
    _Anim.SetFlag(CHUDDesignatorAnim::ALWAYSON, bShow);
    _Anim._Vis._ArrowColor = _Anim._Vis._TextColor;
}

// False once there is nobody left to point at.
bool CHUDDesignator::UpdateStatus(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode) {
    if (_Type == TYPE_INDIVIDUAL)
        UpdateStatusIndividual(pCurrAITeam, pAIActor, bZoom, bSoldierMode);
    else if (_Type == TYPE_TEAM)
        UpdateStatusTeam(pCurrAITeam, pAIActor, bZoom, bSoldierMode);
    else if (_Type == TYPE_VEHICLE)
        UpdateStatusVehicle(pCurrAITeam, pAIActor, bZoom, bSoldierMode);
    if (!IsFlag(ACTIVE)) {
        _Anim.EndFlash();
        _Anim.SetFlag(CHUDDesignatorAnim::HIDE, true);
        _Anim.ClearFlag(CHUDDesignatorAnim::ALWAYSON);
    }
    if (_Type == TYPE_INDIVIDUAL)
        return GetAISoldier() && !GetAISoldier()->IsOut();
    if (_Type == TYPE_VEHICLE)
        return GetAIVehicle() && !GetAIVehicle()->IsOut();
    CAITeam *pTeam = GetAITeam();
    if (!pTeam)
        return false;
    CAITeam *pRoot = pTeam->GetRoot();
    int count = pRoot->_Soldiers.GetCount();
    for (CAIBuddyTeam *pBuddies : pRoot->_pBuddyTeams)
        if (pBuddies)
            count += pBuddies->GetSoldierCount(false);
    return count > 0;
}

void CHUDDesignator::UpdatePos(ZeroCamera *pCam) {
    if (!IsFlag(ACTIVE))
        return;
    ZeroVector3 pos(0.0f, 0.0f, 0.0f);
    if (_Type == TYPE_INDIVIDUAL) {
        if (CAISoldier *pSoldier = GetAISoldier())
            pos = pSoldier->GetWorldPos();
    } else if (_Type == TYPE_TEAM) {
        CAITeam *pTeam = GetAITeam();
        if (CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr) {
            if (pLeader->_pVehicle)
                pos = pLeader->_pVehicle->_WorldMtx.posit___;
            else
                pos = pLeader->GetWorldPos();
        }
    } else if (CAIVehicle *pVehicle = GetAIVehicle()) {
        pos = pVehicle->GetWorldPos();
    }
    pos.y += s_RINameOffset;
    ZeroPoint<float> screen(0.0f, 0.0f);
    const TScreenEdge edge = s_ProjectToScreen(pCam, pos, screen);
    int y = static_cast<int>(screen.y + 0.5f);
    CHUDDesignatorManager &manager = CHUDDesignatorManager::Get();
    // teams and vehicles beyond the sides make a list there
    if (edge == WITHIN_BOUNDARIES_SE)
        SetFlag(DESIGNATOR_WITHIN_BOUNDARIES, true);
    else if (edge == LEFT_EDGE_SE && _Type != TYPE_INDIVIDUAL)
        y = static_cast<int>(VerticalOffset + static_cast<float>(manager._LeftSideListCount++) * 20.0f);
    else if (edge == RIGHT_EDGE_SE && _Type != TYPE_INDIVIDUAL)
        y = static_cast<int>(VerticalOffset + static_cast<float>(manager._RightSideListCount++) * 20.0f);
    _Anim._Vis._ScreenPos = ZeroPoint<int>(static_cast<int>(screen.x + 0.5f), y - 10);
    _Anim._Vis._Place = pos;
    _Anim._Vis._bPlace = edge == WITHIN_BOUNDARIES_SE;
    _Anim._Vis._Direction = edge == TOP_EDGE_SE      ? HUD_DESIGNATOR_UP
                            : edge == RIGHT_EDGE_SE ? HUD_DESIGNATOR_RIGHT
                            : edge == LEFT_EDGE_SE  ? HUD_DESIGNATOR_LEFT
                                                    : HUD_DESIGNATOR_DOWN;
}

void CHUDDesignator::UpdateText(ZeroCamera *pCam, CAIActor *pAIActor, bool bSoldierMode) {
    if (!IsFlag(ACTIVE))
        return;
    CHUDDesignatorVis &vis = _Anim._Vis;
    vis._bUseIcon = false;
    CHUDCmd &cmd = CHUDCmd::Get();
    CFactionManager &factions = CFactionManager::Get();
    const bool bSquad = CPlayerManager::Get().IsSquadControls();
    if (_Type == TYPE_INDIVIDUAL) {
        CAISoldier *pSoldier = GetAISoldier();
        const CFaction *pFaction = pSoldier ? factions.GetFaction(pSoldier) : nullptr;
        if (!pFaction || pFaction->_crcFactionName != CPlayerManager::Get().GetLocalPlayer()->_cFactionName)
            return;
        vis._ArrowColor = ZeroColor(0x00, 0x00, 0x00, 0x00);
        if (!bSquad)
            return;
        if (pSoldier == pAIActor && bSoldierMode) {
            vis._TextKey = cmd.GetUIRoleKeyLong(pSoldier);
            _Anim.ClearFlag(CHUDDesignatorAnim::HIDE);
            _Anim.SetFlag(CHUDDesignatorAnim::ALWAYSON, true);
            vis._ArrowColor = vis._TextColor;
        } else {
            vis._TextKey = cmd.GetUIRoleKeyShort(pSoldier);
            _Anim.ClearFlag(CHUDDesignatorAnim::ALWAYSON);
        }
        return;
    }
    CRC cKey;
    if (_Type == TYPE_TEAM) {
        CAITeam *pTeam = GetAITeam();
        if (!pTeam)
            return;
        CAISoldier *pLeader = pTeam->GetLeader();
        if (!bSquad) {
            if (!pLeader || !vis._DesignatorIcon)
                return;
            const CHUDDPad::TPanelLocators i = CHUDDPad::Get().GetIndividual(pLeader->_pCore);
            if (i < CHUDDPad::eDPadPanelLocatorCount) {
                vis._bUseIcon = true;
                vis._DesignatorIcon->SetDisplayType(
                        static_cast<TIconDisplayType>(HUD_DPAD_ICON_INDIVIDUAL_A + static_cast<int>(i)));
            } else {
                _Anim.SetFlag(CHUDDesignatorAnim::HIDE, true);
            }
            return;
        }
        const CAITeam *pRoot = pTeam->GetRoot();
        if (!pRoot || !pRoot->_bSplit || !pRoot->_bBuddiesMoved) {
            cKey = cmd.GetUITeamKeyLong(pTeam, 0);
        } else if (pLeader) {
            char suffix[32];
            std::snprintf(suffix, sizeof suffix, ".BuddyTeam%d", pLeader->GetBuddyTeamIndex() + 1);
            cKey = cmd.GetUITeamKeyShort(pTeam, 0);
            cKey.Append(suffix);
        }
    } else {
        CAIVehicle *pVehicle = GetAIVehicle();
        if (!pVehicle)
            return;
        if (!bSquad) {
            if (!vis._DesignatorIcon)
                return;
            vis._bUseIcon = true;
            vis._DesignatorIcon->SetDisplayType(static_cast<TIconDisplayType>(
                    HUD_DPAD_ICON_INDIVIDUAL_A + static_cast<int>(CHUDDPad::Get().GetIndividual(_pCore))));
            return;
        }
        const CRC cGroup = pVehicle->GetVehicle()->_crcGroup;
        int group = 4;
        if (cGroup == factions.GetLocalAlpha())
            group = 0;
        else if (cGroup == factions.GetLocalBravo())
            group = 1;
        else if (cGroup == factions.GetLocalCharlie())
            group = 2;
        else if (cGroup == factions.GetLocalDelta())
            group = 3;
        cKey = cmd.GetUITeamKeyLong(nullptr, group);
    }
    vis._TextKey = cKey;
    _Anim.SetFlag(CHUDDesignatorAnim::HIDE, cKey == CRC());
}

}  // namespace fswth
