#include "fswth/hud/hud_misc/HUDTeamDataManager.h"

#include "fswth/ai/actors/CAITeam.h"

namespace fswth {

HUDTeamDataManager g_HUDTeamDataManager;

void HUDTeamDataManager::Update(float dt) {
    for (auto *pNode = _TeamDataList.GetNext(); pNode != &_TeamDataList; pNode = pNode->GetNext())
        pNode->GetObject()->Update(dt);
}

void HUDTeamDataManager::RegisterTeam(CAITeam *pAITeam) {
    HUDTeamData *pData = new HUDTeamData;
    pData->Setup(pAITeam);
    pData->_ListNode.LinkBefore(&_TeamDataList);
    pAITeam->_pHUDTeamData = pData;
}

void HUDTeamDataManager::UnregisterTeam(CAITeam *pAITeam) {
    if (pAITeam->_pHUDTeamData) {
        pAITeam->_pHUDTeamData->Cleanup();
        delete pAITeam->_pHUDTeamData;
    }
    pAITeam->_pHUDTeamData = nullptr;
}

void HUDTeamDataManager::Cleanup() {}

HUDTeamDataManager::HUDTeamDataManager() {}

}  // namespace fswth
