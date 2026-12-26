#include "fswth/script/behaviors/scriptbehaviors/CAutoSave.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CDiskSpaceManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAutoSave> g_CAutoSave("[CAutoSaveDescriptor]");
[[maybe_unused]] static CRC crcOnActivateCallback = RegisterScriptAction<CAutoSave>(&CAutoSave::OnActivateCallback,
        CRC("CAutoSave::OnActivateCallback"));

CAutoSave::CAutoSave() {}

void CAutoSave::OnPreActivate(bool bActivated) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && difficulty == DIFFICULTY_HARD)
        return;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return;
    if (!bActivated)
        return;
    if (_bUseTrigger)
        CreateScriptAction(this, crcOnActivateCallback, SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr),
                _fActivateDelay);
    else
        CreateScriptAction(this, crcOnActivateCallback, CManualTrigger::GetTrueTrigger(), _fActivateDelay);
}

bool CAutoSave::OnActivateCallback() {
    if (CRulesManager::Get()._Difficulty == DIFFICULTY_IRON && CLoadSaveManager::Get()._bHasSaved)
        return false;
    CTrigger tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    if (_bUseTrigger && (!tCondition.IsCreated() || !tCondition.Evaluate()))
        return true;
    if (!ReadyToSave())
        return true;
    OnActivate(true);
    return false;
}

bool CAutoSave::ReadyToSave() {
    if (CScriptManager::Get()._bGameOver)
        return false;
    const CKillCam *pKillCam = CCinematicManager::Get()._KillCam;
    if (pKillCam->_DeadGuys.GetCount() >= 1 || pKillCam->_pPairsToAdd.GetCount() >= 1)
        return false;
    for (auto *node = CProjectileManager::Get()._kProjectiles.GetFirst(); node; node = node->next)
        if (node->info->IsDangerous())
            return false;
    if (CExplosionTrigger::_Explosions.GetCount() >= 1 || CAirstrikeChopper::Get()._State != STATE_OFF)
        return false;
    // Nobody holds a grenade and nobody of the player's side is under fire.
    const CRC crcFaction = CFactionManager::Get()._crcSinglePlayerFaction;
    ZeroList<CCore *> cores;
    CAIManager::Get().GetHumanTargetList(cores);
    for (auto *node = cores.GetFirst(); node; node = node->next) {
        CAISoldier *pSoldier = node->info->_pActor ? node->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        if (pSoldier->GetGrenadePtr())
            return false;
        if (node->info->_cFaction == crcFaction && pSoldier->_RulesHelper._bShieldActive && !pSoldier->IsOut())
            return false;
    }
    return true;
}

void CAutoSave::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    uint32_t shortby = 0;
    bool bNoSpace = false;
    if (!CDiskSpaceManager::Get().HasSpace(20, shortby)) {
        bool bCanUndo = false;
        if (!CProfileManager::_pProfileManager->HasSave(CSettings::_pSettings->_currentCampaign, bCanUndo))
            bNoSpace = true;
    }
    // The original only pretends as soon as there is another player. All machines go through it, one writes.
    const bool bTogether = CNetState::Get().IsSession();
    const bool bFake = bNoSpace || (bTogether && !coop_save::IsWriter()) || CReplayManager::Get()._pPlaybackData;
    if (bTogether || CProfileManager::_pProfileManager->_saveDefault ||
            str::CompareNoCase(CProfileManager::_pProfileManager->_currentProfile._name.GetString(),
                    g_DefaultProfile.GetString()))
        CSettings::_pSettings->Save(false, bFake);
}

void CAutoSave::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
}

CScriptAction *CAutoSave::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
