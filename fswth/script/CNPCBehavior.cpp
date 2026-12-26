#include "fswth/script/CNPCBehavior.h"

#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/strings.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CCoreActiveTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The script of a man; a vehicle's is not looked at.
static CHumanScript *ManScript(CCore *pCore) {
    if (pCore->_eType != CCore::CT_CIVILIAN && pCore->_eType != CCore::CT_SOLDIER)
        return nullptr;
    return static_cast<CHumanScript *>(pCore->_pScript);
}

[[maybe_unused]] static CRC crcOnRecreate = RegisterScriptAction<CNPCBehavior>(&CNPCBehavior::OnRecreate,
        CRC("CNPCBehavior::OnRecreate"));
[[maybe_unused]] static CRC crcOnActivate = RegisterScriptAction<CNPCBehavior>(&CNPCBehavior::Activate,
        CRC("CNPCBehavior::Activate"));

CNPCBehavior::CNPCBehavior() {
    _pCore = nullptr;
    _bReactivate = false;
    _bInvincible = false;
    _bInited = false;
}

void CNPCBehavior::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCore);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBit(_bInited);
        pStream->WriteBit(_bInvincible);
        pStream->WriteBit(_bReactivate);
        break;
    case LSP_LOAD:
        _bInited = pStream->ReadBit();
        _bInvincible = pStream->ReadBit();
        _bReactivate = pStream->ReadBit();
        break;
    default:
        break;
    }
}

CCore *CNPCBehavior::GetCore() {
    return _pCore;
}

void CNPCBehavior::SetCore(CCore *pCore) {
    _pCore = pCore;
}

bool CNPCBehavior::OnRecreate() {
    if (IsActive())
        return true;
    _bInited = false;
    OnPreActivate(true);
    return false;
}

void CNPCBehavior::Reset() {
    _bActivated = true;
    _bInited = false;
    const CTrigger trigger = CCoreActiveTrigger::CreateTrigger(_pCore, false);
    KillScriptAction(this, crcOnActivate, true);
    CreateScriptAction(this, crcOnActivate, trigger, 0.0f);
}

bool CNPCBehavior::Activate() {
    if (!_pCore)
        return false;
    if (_pCore->_pActor && _pCore->_pActor->GetSoldierPtr()) {
        OnActivate(true);
        return false;
    }
    if (_pCore->_iSpawnValue < 1 && _pCore->_iNumberOfDeaths < 1) {
        CSpawnManager::Get().SpawnCore(_pCore);
        CreateScriptAction(this, crcOnActivate, CCoreActiveTrigger::CreateTrigger(_pCore, false), 0.0f);
    }
    return false;
}

void CNPCBehavior::OnActivate(bool bActivated) {
    if (!_bInited) {
        _bActivated = bActivated;
        if (bActivated)
            Setup();
        if (_pCore) {
            CHumanScript *pScript = ManScript(_pCore);
            if (pScript->_pActor)
                pScript->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
            if (pScript->GetNPCBehavior())
                pScript->GetNPCBehavior()->Kill();
            pScript->SetBehavior(this);
            _bInited = true;
        }
    }
    if (_pCore)
        _pCore->_pActor->GetSoldierPtr()->_bInvisible = false;
    if (_bReactivate)
        CreateScriptAction(this, crcOnRecreate, CScriptManager::Get().CreateTrigger(_crcReactivateTrigger), 0.0f);
    if (!_pCore)
        return;
    if (!bActivated && _pCore->_coreState == CCore::CSTATE_ACTIVE) {
        CSpawnManager::Get().DespawnCore(_pCore);
        return;
    }
    ManScript(_pCore)->SetActive(true);
    ManScript(_pCore)->SetInvincibility(_bInvincible);
    _pCore->_pActor->GetSoldierPtr()->_ThreatTracker.SetThreatLock(false, nullptr);
}

bool CNPCBehavior::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CNPCBehavior::Kill() {
    KillAllScriptActions(this);
    if (CAIActor *pActor = ManScript(_pCore)->_pActor)
        pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    SetActive(false);
}

bool CNPCBehavior::ChangeBehavior(ScriptID NewScript) {
    if (!NewScript.IsValid())
        return false;
    CScript *pScript = CScript::FindScript(NewScript);
    if (CBehavior *pBehavior = pScript->GetBehavior()) {
        pBehavior->Reset();
        return true;
    }
    pScript->OnActivate(true);
    return false;
}

void CNPCBehavior::OnPreActivate(bool bActivated) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return;
    if (!bActivated)
        return;
    if (!_pCore) {
        _pCore = CSpawnManager::Get().GetCore(_cUnitName);
        if (!_pCore)
            return;
    }
    CTrigger tCoreSpawned = _pCore->_iSpawnValue < 1 ? CManualTrigger::CreateTrigger(true, true, CRC())
                                                     : CCoreActiveTrigger::CreateTrigger(_pCore, false);
    if (_bUseTrigger) {
        CTrigger tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
        CreateScriptAction(this, crcOnActivate, tCondition && tCoreSpawned, _fActivateDelay);
    } else {
        CreateScriptAction(this, crcOnActivate, tCoreSpawned, _fActivateDelay);
    }
}

void CNPCBehavior::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase(sToken, "Unit")) {
        _cUnitName = GetCRC(buf);
        _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    } else if (!str::CompareNoCase("ReactTrigger", sToken)) {
        _crcReactivateTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("Reactivation", sToken)) {
        _bReactivate = GetInt(buf) != 0;
    } else if (!str::CompareNoCase("Invincible", sToken)) {
        _bInvincible = GetInt(buf) != 0;
    }
}

void CNPCBehavior::CopyTriggerData(const ZeroList<CRC> &sourceTriggerList, const ZeroList<char> &sourceBoolList,
        ZeroList<CRC> &destTriggerList, ZeroList<char> &destBoolList) {
    for (auto *pNode = sourceTriggerList.first; pNode; pNode = pNode->next)
        destTriggerList.Append(pNode->info);
    for (auto *pNode = sourceBoolList.first; pNode; pNode = pNode->next)
        destBoolList.Append(pNode->info);
}

CNPCBehavior *CNPCBehavior::CreateBehavior(char *, char *, char *) {
    UNPORTED_RETURN("CNPCBehavior::CreateBehavior", CNPCBehavior *);  // inlined
}

const char *CNPCBehavior::GetDebugName() const {
    return "CNPCBehavior";
}

}  // namespace fswth
