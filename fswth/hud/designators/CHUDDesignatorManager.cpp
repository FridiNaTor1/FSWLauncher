#include "fswth/hud/designators/CHUDDesignatorManager.h"

#include <algorithm>
#include <array>
#include <span>

#include "engine/once.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

CHUDDesignatorManager &CHUDDesignatorManager::Get() {
    return *fsw::Once([]() -> auto & {
        static local_players::PerPlayer<CHUDDesignatorManager> singleton;
        return singleton;
    });
}

CHUDDesignatorManager::CHUDDesignatorManager() : _DesignatorCount(0) {
    Cleanup();
}

CHUDDesignatorManager::~CHUDDesignatorManager() {}

void CHUDDesignatorManager::Setup() {}

void CHUDDesignatorManager::Cleanup() {
    for (int i = 0; i < _DesignatorCount; i++) {
        _Designator[i].Cleanup();
        _DesignatorIcon[i].Cleanup();
    }
    Clear();
}

void CHUDDesignatorManager::Clear() {
    _DesignatorCount = 0;  // inlined
    _bSoldierMode = false;
    _bZoom = false;
    _pThirdAssetDesignator = nullptr;
    _LeftSideListCount = 0;
    _RightSideListCount = 0;
}

void CHUDDesignatorManager::SetSoldierMode(bool value) {
    _bSoldierMode = value;  // inlined
}

void CHUDDesignatorManager::NotifyZoom(bool bZoom) {
    _bZoom = bZoom;
}

CHUDDesignator *CHUDDesignatorManager::CreateDesignator() {
    if (_DesignatorCount >= TOTAL_DESIGNATOR_COUNT)
        return nullptr;
    _Designator[_DesignatorCount].Cleanup();
    return &_Designator[_DesignatorCount++];
}

void CHUDDesignatorManager::DynamicCreateDesignator(CAISoldier *pAISoldier) {
    if (CHUDDesignator *pDesignator = pAISoldier ? CreateDesignator() : nullptr) {
        pDesignator->SetAISoldier(pAISoldier);
        pDesignator->_Anim._Vis._TextColor = s_RINameColor;
    }
}

static bool IsLocalPlayers(const CCore *pCore) {
    // While a save of other players is read the local one is not known yet; HUDManager::Setup comes after them.
    const CPlayer *pPlayer = pCore->_pControllingPlayer, *pLocal = CPlayerManager::Get().GetLocalPlayer();
    return pPlayer && pLocal && pPlayer->_cFactionName == pLocal->_cFactionName;
}

void CHUDDesignatorManager::AddVehicle(CCore *pCore) {
    if (!IsLocalPlayers(pCore) || !pCore->GetAIVehicle())
        return;
    for (int i = 0; i < _DesignatorCount; i++)
        if (_Designator[i].GetAIVehicle() == pCore->GetAIVehicle())
            return;
    if (CHUDDesignator *pDesignator = CreateDesignator()) {
        pDesignator->_Type = CHUDDesignator::TYPE_VEHICLE;
        pDesignator->SetAIVehicle(pCore->GetAIVehicle());
        pDesignator->_Anim._Vis._TextColor = s_RINameColor;
    }
}

void CHUDDesignatorManager::AddTeam(CAITeam *pTeam) {
    if (!pTeam)
        return;
    for (int i = 0; i < _DesignatorCount; i++)
        if (_Designator[i].GetAITeam() == pTeam)
            return;
    if (CHUDDesignator *pDesignator = CreateDesignator()) {
        pDesignator->_Type = CHUDDesignator::TYPE_TEAM;
        pDesignator->SetAITeam(pTeam);
        pDesignator->_Anim._Vis._TextColor = s_RINameColor;
    }
}

void CHUDDesignatorManager::AddSoldier(CCore *pCore) {
    if (!IsLocalPlayers(pCore))
        return;
    for (int i = 0; i < _DesignatorCount; i++) {
        if (_Designator[i].GetAISoldier() && _Designator[i].GetAISoldier() == pCore->GetAISoldier())
            return;
        if (_Designator[i].GetAIVehicle() && _Designator[i].GetAIVehicle() == pCore->GetAIVehicle())
            return;
    }
    CAISoldier *pSoldier = pCore->GetAISoldier();
    if (!pSoldier || !pSoldier->_pSoldier->GetSoldier())
        return;
    CHUDDesignator *pDesignator = CreateDesignator();
    if (!pDesignator)
        return;
    pDesignator->SetAISoldier(pSoldier);
    pDesignator->_Anim._Vis._TextColor = s_RINameColor;
    if (CAITeam *pTeam = pSoldier->GetTeam()) {
        AddTeam(pTeam);
        AddTeam(pTeam->_pBuddyTeams[0]);
        AddTeam(pTeam->_pBuddyTeams[1]);
    }
}

void CHUDDesignatorManager::DefensiveSuppression(CRC cTeam) {
    const CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(cTeam, false);
    if (!pTeam)
        return;
    for (int i = 0; i < _DesignatorCount; i++)
        if (_Designator[i].GetAITeam() == pTeam)
            _Designator[i]._Anim.FlashColor(HUDConfig.Color(HUD_CFG_COLOR_INFO_TEXT_FLASH), 1.0f);
}

void CHUDDesignatorManager::IncomingFire(CRC cTeam) {
    const CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(cTeam, false);
    if (!pTeam)
        return;
    for (int i = 0; i < _DesignatorCount; i++)
        if (_Designator[i].GetAITeam() == pTeam)
            _Designator[i]._Anim.FlashColor(
                    HUDConfig.Color(HUD_CFG_COLOR_INFO_TEXT_FLASH), HUDConfig.Float(HUD_CFG_FLT_INFO_FLASH_TIME));
}

void CHUDDesignatorManager::SetupThirdAssetDesignator(CAITeam *pAITeam) {
    if (!pAITeam || _pThirdAssetDesignator)
        return;
    _pThirdAssetDesignator = CreateDesignator();
    if (!_pThirdAssetDesignator)
        return;
    _pThirdAssetDesignator->_Type = CHUDDesignator::TYPE_TEAM;
    _pThirdAssetDesignator->SetAITeam(pAITeam);
    _pThirdAssetDesignator->_Anim._Vis._TextColor = s_RINameColor;
}

void CHUDDesignatorManager::ClearThirdAssetDesignator() {
    if (_pThirdAssetDesignator) {
        CHUDDesignatorAnim &anim = _pThirdAssetDesignator->_Anim;
        anim.EndFlash();
        anim.ClearFlag(CHUDDesignatorAnim::ALWAYSON);
        anim.SetFlag(CHUDDesignatorAnim::HIDE, true);
        anim._Vis._ArrowColor = ZeroColor(0x00, 0x00, 0x00, 0x00);
        anim._Vis._TextColor = ZeroColor(0x00, 0x00, 0x00, 0x00);
        _pThirdAssetDesignator->SetAITeam(nullptr);
    }
    _pThirdAssetDesignator = nullptr;
}

void CHUDDesignatorManager::Update(float dt) {
    for (int i = 0; i < _DesignatorCount; i++) {
        _Designator[i]._Anim.Update(dt);
        const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
        if (!pViewed)
            continue;
        CAIActor *pActor = pViewed->_pActor;
        CAITeam *pTeam = pActor ? pActor->GetTeam() : nullptr;
        // the two modes go in the other way round than the function names them, as in the original
        if (!_Designator[i].UpdateStatus(pTeam, pActor, _bSoldierMode, _bZoom))
            _Designator[i--] = _Designator[--_DesignatorCount];
    }
}

// The names beyond the sides of the picture make a list in the order of the teams. The original lists them as they
// appeared, which a loaded save doesn't know any more (notes/th/RE.md).
static int GetPlace(CHUDDesignator &designator) {
    if (designator._Type == CHUDDesignator::TYPE_TEAM) {
        CAITeam *pTeam = designator.GetAITeam();
        CAITeam *pRoot = pTeam ? pTeam->GetRoot() : nullptr;
        return pRoot ? 3 * pTeam->GetTeamIndex() + (pTeam == pRoot ? 0 : pTeam == pRoot->_pBuddyTeams[0] ? 1 : 2) : 15;
    }
    return designator._Type == CHUDDesignator::TYPE_VEHICLE ? 16 : 17;  // men have no list
}

void CHUDDesignatorManager::Submit(ZeroCamera *pCam) {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!pViewed)
        return;
    _RightSideListCount = 0;
    _LeftSideListCount = 0;
    std::array<int, TOTAL_DESIGNATOR_COUNT> order, place;
    for (int i = 0; i < _DesignatorCount; i++) {
        order[i] = i;
        place[i] = GetPlace(_Designator[i]);
    }
    if (!AsOriginal())
        std::ranges::stable_sort(order.begin(), order.begin() + _DesignatorCount, {}, [&](int i) { return place[i]; });
    for (const int i : std::span(order).first(_DesignatorCount)) {
        CHUDDesignator &designator = _Designator[i];
        designator._Anim._Vis._DesignatorIcon = &_DesignatorIcon[i];
        designator.UpdateText(pCam, pViewed->_pActor, _bSoldierMode);
        designator.UpdatePos(pCam);
        if (!designator._Anim.IsFlag(CHUDDesignatorAnim::HIDE))
            designator._Anim._Vis.Submit(pCam);
    }
}

}  // namespace fswth
