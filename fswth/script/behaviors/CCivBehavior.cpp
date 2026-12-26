#include "fswth/script/behaviors/CCivBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/behaviors/CCreateSpawnEncounter.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CRC crcOnActivateCallback = RegisterScriptAction<CBehavior>(&CCivBehavior::OnActivateCallback, CRC("CCivBehavior::OnActivateCallback"));

CCivBehavior::CCivBehavior() {
    _EntityCount = 0;
    _pEntity = nullptr;
    _bDisrupt = false;
    _bReactions = true;
    _bEmotions = true;
}

CCivBehavior::~CCivBehavior() {
    if (_EntityCount > 0)
        delete[] _pEntity;
}

bool CCivBehavior::Setup() {
    if (_pEntity)
        return true;
    if (CCore *pCore = CSpawnManager::Get().GetCore(_crcName)) {
        _EntityCount = 1;
        _pEntity = new CCivilianCore *[1];
        _pEntity[0] = static_cast<CCivilianCore *>(pCore);
        return true;
    }
    CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(_crcName);
    if (!pGroup) {
        CCreateSpawnEncounter *pEncounter =
                dynamic_cast<CCreateSpawnEncounter *>(CScriptManager::Get().GetScript(_crcName));
        if (pEncounter)
            pGroup = CGroupManager::Get().GetGroupDefinition(pEncounter->_cGroupName);
    }
    if (!pGroup)
        return true;
    _EntityCount = pGroup->_coreList.GetCount();
    if (_EntityCount > 0) {
        _pEntity = new CCivilianCore *[_EntityCount];
        int i = 0;
        for (auto *n = pGroup->_coreList.GetFirst(); n; n = n->next)
            _pEntity[i++] = static_cast<CCivilianCore *>(n->info);
    }
    return true;
}

void CCivBehavior::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
}

void CCivBehavior::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _crcName = GetCRC(buf);
    else if (!str::CompareNoCase("Reactions", sToken))
        _bReactions = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Emotions", sToken))
        _bEmotions = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Disrupt", sToken))
        _bDisrupt = GetInt(buf) != 0;
}

bool CCivBehavior::Start() {
    for (int i = 0; i < _EntityCount; i++) {
        CCivilianCore *pCore = _pEntity[i];
        CCivBehavior *pBehavior = this;
        if (pCore->_pScript) {
            // The original takes any script here for one of a civilian.
            CCivilianScript *pScript = pCore->GetHumanScript() ? pCore->GetHumanScript()->GetCivilianScript() : nullptr;
            if (!pScript)
                continue;
            pScript->SetCivBehavior(this);
            pBehavior = pScript->_StateData.u._pCivBehavior;
        }
        if (pCore->_eType == CCore::CT_CIVILIAN)
            pCore->_pBehavior = pBehavior;
    }
    return true;
}

bool CCivBehavior::Finished() {
    for (int i = 0; i < _EntityCount; i++) {
        CCivilianCore *pCore = _pEntity[i];
        CHumanScript *pHuman = pCore->GetHumanScript();
        if (CCivilianScript *pScript = pHuman ? pHuman->GetCivilianScript() : nullptr)
            pScript->RemoveCivBehavior(this);
        if (pCore->_eType == CCore::CT_CIVILIAN && pCore->_pBehavior == this)
            pCore->_pBehavior = nullptr;
    }
    return true;
}

bool CCivBehavior::Finished(ScriptID NewScript) {
    bool ret = false;
    if (NewScript.IsValid()) {
        if (CScript *pScript = CScript::FindScript(NewScript)) {
            pScript->SetActive(false);
            pScript->SetActive(true);
            ret = true;
        }
    }
    return Finished() && ret;
}

CCivilianCore *CCivBehavior::GetEntity(int i) {
    return i >= 0 && i < _EntityCount ? _pEntity[i] : nullptr;
}

CEntityScript *CCivBehavior::GetEntityScript(int i) {
    CCivilianCore *pCore = GetEntity(i);
    return pCore && pCore->_coreState == CCore::CSTATE_ACTIVE ? static_cast<CEntityScript *>(pCore->_pScript) : nullptr;
}

CHumanScript *CCivBehavior::GetHumanScript(int i) {
    return GetEntityScript(i) ? _pEntity[i]->GetHumanScript() : nullptr;
}

CCivilianScript *CCivBehavior::GetCivilianScript(int i) {
    CHumanScript *pScript = GetHumanScript(i);
    return pScript ? pScript->GetCivilianScript() : nullptr;
}

int CCivBehavior::GetIndex(CRC crcName) {
    for (int i = 0; i < _EntityCount; i++) {
        if (_pEntity[i]->_pActor && _pEntity[i]->_cCoreName == crcName)
            return i;
    }
    return -1;
}

CScriptAction *CCivBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CCivBehavior::AttachCivilian(CCore *pCore) {}

void CCivBehavior::DetachCivilian(CCore *pCore) {}

bool CCivBehavior::AllowsEmotions() {
    return _bEmotions;  // inlined
}

bool CCivBehavior::AllowsReactions() {
    return _bReactions;  // inlined
}

CCivIdle *CCivBehavior::GetCivIdle() {
    return nullptr;
}

bool CCivBehavior::HasCustomThreatMask() {
    return false;
}

int CCivBehavior::GetCustomThreatMask() {
    return 0;
}

bool CCivBehavior::IsDisruptable() {
    return _bDisrupt;  // inlined
}

CTrigger CCivBehavior::GetIdle() {
    UNPORTED_RETURN("CCivBehavior::GetIdle", CTrigger);  // inlined
}

CTrigger CCivBehavior::GetAllIdle() {
    UNPORTED_RETURN("CCivBehavior::GetAllIdle", CTrigger);  // inlined
}

CTrigger CCivBehavior::GetBusy() {
    UNPORTED_RETURN("CCivBehavior::GetBusy", CTrigger);  // inlined
}

CTrigger CCivBehavior::GetAllBusy() {
    UNPORTED_RETURN("CCivBehavior::GetAllBusy", CTrigger);  // inlined
}

int CCivBehavior::GetEntityCount() {
    return _EntityCount;  // inlined
}

}  // namespace fswth
