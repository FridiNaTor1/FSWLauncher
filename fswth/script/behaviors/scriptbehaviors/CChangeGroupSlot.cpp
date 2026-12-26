#include "fswth/script/behaviors/scriptbehaviors/CChangeGroupSlot.h"

#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CChangeGroupSlot> g_CChangeGroupSlot("[CChangeGroupSlotDescriptor]");

CChangeGroupSlot::CChangeGroupSlot() {
    _bAdd = false;
}

void CChangeGroupSlot::OnActivate(bool) {
    if (!_bAdd) {
        const CGroupDefinition *pDef = CGroupManager::Get().GetGroupDefinition(_cGroup);
        for (auto *node = pDef->_coreList.GetFirst(); node; node = node->next)
            HUDFacade::CoreIncapacitated(node->info, true);
    }
    // The group leaves every slot and every faction.
    for (auto *node = CFactionManager::Get()._slotList.GetFirst(); node; node = node->next)
        if (node->info)
            node->info->_GroupNames.Remove(_cGroup);
    for (auto *node = CFactionManager::Get()._factionList.GetFirst(); node; node = node->next) {
        CFaction *pFaction = node->info;
        if (!pFaction)
            continue;
        for (CRC *pGroup : {&pFaction->_alphaGroup, &pFaction->_bravoGroup, &pFaction->_charlieGroup,
                     &pFaction->_deltaGroup})
            if (*pGroup == _cGroup)
                *pGroup = CRC();
    }
    if (!_bAdd) {
        CPlayerManager::Get().UpdateAllControlLists();
        CCreateAITrigger::ForceUpdate();
        return;
    }
    CSlot *pSlot = CFactionManager::Get().GetSlot(_cSlot);
    if (pSlot)
        pSlot->_GroupNames.Append(_cGroup);
    CFaction *pFaction = CFactionManager::Get().GetFaction(pSlot);
    if (_cFireTeam == CRC("Alpha"))
        pFaction->_alphaGroup = _cGroup;
    else if (_cFireTeam == CRC("Bravo"))
        pFaction->_bravoGroup = _cGroup;
    else if (_cFireTeam == CRC("Charlie"))
        pFaction->_charlieGroup = _cGroup;
    else if (_cFireTeam == CRC("Delta"))
        pFaction->_deltaGroup = _cGroup;
    const CGroupDefinition *pDef = CGroupManager::Get().GetGroupDefinition(_cGroup);
    for (auto *node = pDef->_coreList.GetFirst(); node; node = node->next)
        node->info->_cFaction = pFaction->_crcFactionName;
    CPlayerManager::Get().UpdateAllControlLists();
    CGroupManager::Get().CreateGroup(_cGroup);
    for (auto *node = pDef->_coreList.GetFirst(); node; node = node->next)
        HUDFacade::SoldierSpawned(node->info, false);
    CCreateAITrigger::ForceUpdate();
}

void CChangeGroupSlot::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Add", sToken))
        _bAdd = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Slot", sToken))
        _cSlot = GetCRC(buf);
    else if (!str::CompareNoCase("Group", sToken))
        _cGroup = GetCRC(buf);
    else if (!str::CompareNoCase("FireTeam", sToken))
        _cFireTeam = GetCRC(buf);
}

CScriptAction *CChangeGroupSlot::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
