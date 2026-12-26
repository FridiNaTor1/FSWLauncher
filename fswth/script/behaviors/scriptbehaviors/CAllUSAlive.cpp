#include "fswth/script/behaviors/scriptbehaviors/CAllUSAlive.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CReplacements.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAllUSAlive> g_CAllUSAlive("[CAllUSAliveDescriptor]");
CRC crcOnUpdateTrigger = RegisterScriptAction<CAllUSAlive>(&CAllUSAlive::OnUpdateTrigger,
        CRC("CAllUSAlive::OnUpdateTrigger"));

CAllUSAlive::CAllUSAlive() {
    _bUseTriggerList = false;
    _crcTriggerName = CRC();
    _bEasy = false;
    _bHard = false;
    _bCheat = false;
    _bHasReplacements = true;
}

void CAllUSAlive::OnActivate(bool active) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return;
    if (_bUseTriggerList)
        _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    else
        _tActivate = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnUpdateTrigger, _tActivate, 0.0f);
}

bool CAllUSAlive::CheckGroup(CRC cGroup) {
    const CGroupDefinition *pDef = CGroupManager::Get().GetGroupDefinition(cGroup);
    if (!pDef)
        return true;
    for (auto *node = pDef->_coreList.GetFirst(); node; node = node->next) {
        CAISoldier *pSoldier = node->info->_pActor ? node->info->_pActor->GetSoldierPtr() : nullptr;
        if (pSoldier && pSoldier->IsOut())
            return false;
    }
    return true;
}

bool CAllUSAlive::CheckReplacements() {
    CRC crcGroup("Replacements");
    if (const CReplacements *pReplacements =
                    CReplacements::FindReplacements(CFactionManager::Get()._crcSinglePlayerFaction)) {
        if (!pReplacements->_bActivated)
            return false;
        crcGroup = pReplacements->_cGroup;
    }
    if (const CGroupDefinition *pDef = CGroupManager::Get().GetGroupDefinition(crcGroup))
        for (auto *node = pDef->_coreList.GetFirst(); node; node = node->next)
            if (!node->info->_iNumberOfDeaths)
                return true;
    return false;
}

bool CAllUSAlive::OnUpdateTrigger() {
    CFactionManager &factions = CFactionManager::Get();
    const bool bAlive = CheckGroup(factions.GetUSAlpha()) && CheckGroup(factions.GetUSBravo()) &&
            CheckGroup(factions.GetUSCharlie()) && CheckGroup(factions.GetUSDelta());
    CManualTrigger::SetManualTrigger(_crcTriggerName, bAlive, CRC());
    return true;
}

void CAllUSAlive::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("UseTriggerList", sToken))
        _bUseTriggerList = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("ManualTrigger", sToken))
        _crcTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("Easy", sToken))
        _bEasy = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Hard", sToken))
        _bHard = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Cheat", sToken))
        _bCheat = GetInt(buf) != 0;
}

CScriptAction *CAllUSAlive::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
