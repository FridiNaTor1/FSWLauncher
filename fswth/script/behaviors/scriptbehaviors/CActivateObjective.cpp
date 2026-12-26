#include "fswth/script/behaviors/scriptbehaviors/CActivateObjective.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateObjective> g_CActivateObjective("[CActivateObjectiveDescriptor]");
[[maybe_unused]] static CRC crcOnActivateObjective = RegisterScriptAction<CActivateObjective>(&CActivateObjective::OnActivateObjective, CRC("CActivateObjective::OnActivateObjective"));
[[maybe_unused]] static CRC crcOnDeactivateObjective = RegisterScriptAction<CActivateObjective>(&CActivateObjective::OnDeactivateObjective, CRC("CActivateObjective::OnDeactivateObjective"));

CActivateObjective::CActivateObjective() {
    _bDisableAllPrevious = true;
    _bUseTriggerList = false;
    _bObjectiveAdded = false;
    _bObjectiveActivated = false;
    _bSecondary = false;
    _bUpdate = false;
    _pCore = nullptr;
    _pLocator = nullptr;
}

void CActivateObjective::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase(sToken, "UseTriggerList"))
        _bUseTriggerList = GetInt(buf) == 1;
    else if (!str::CompareNoCase(sToken, "trigger"))
        ParseTriggerItem(buf, _lActivateTriggerList, _lActivateBooleanList);
    else if (!str::CompareNoCase(sToken, "Objective"))
        _crcObjective = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "Description"))
        _crcDescription = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "ShortDescription"))
        _crcShortDescription = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "tObjectiveState"))
        _crcStateTrigger = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "DisableAllPrevious"))
        _bDisableAllPrevious = GetInt(buf) == 1;
    else if (!str::CompareNoCase(sToken, "Group"))
        _crcGroupOwner = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "GenericString"))
        _DisableObjectiveList.Append(GetCRC(buf));
    else if (!str::CompareNoCase(sToken, "Secondary"))
        _bSecondary = GetInt(buf) == 1;
    else if (!str::CompareNoCase(sToken, "bUpdate"))
        _bUpdate = GetInt(buf) == 1;
}

void CActivateObjective::Setup() {
    if (_crcObjective == CRC("<None>"))
        return;
    // Somebody or something of the mission; or only a place
    _pCore = CSpawnManager::Get().GetCore(_crcObjective);
    if (!_pCore) {
        _pLocator = CScriptManager::Get().GetLocator(_crcObjective);
        if (!_pLocator)
            return;
    }
    CObjectiveManager::Get()._ObjectiveList.Append(this);
    _bObjectiveAdded = true;
}

void CActivateObjective::OnActivate(bool bActivated) {
    Setup();
    if (_bUseTriggerList)
        _tActivateTrigger = SetupTriggerFromParsed(_lActivateTriggerList, _lActivateBooleanList, nullptr);
    else
        _tActivateTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnActivateObjective, _tActivateTrigger, 0.0f);
}

void CActivateObjective::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bObjectiveActivated);
    } else if (pass == LSP_LOAD) {
        if (IsActive())
            Setup();
        _bObjectiveActivated = pStream->ReadBit();
    }
}

bool CActivateObjective::OnDeactivateObjective() {
    SetObjectiveActive(false);
    CreateScriptAction(this, crcOnActivateObjective, _tActivateTrigger, 0.0f);
    return false;
}

bool CActivateObjective::OnActivateObjective() {
    if (_bDisableAllPrevious) {
        CObjectiveManager::Get().DeActivateAllObjectives();
    } else {
        for (auto *node = _DisableObjectiveList.GetFirst(); node; node = node->next)
            CObjectiveManager::Get().DeActivateObjective(node->info);
    }
    if (_bObjectiveAdded) {
        SetObjectiveActive(true);
        if (_bUpdate)
            CreateScriptAction(this, crcOnDeactivateObjective, !_tActivateTrigger, 0.0f);
    }
    return false;
}

CRC CActivateObjective::GetObjectiveID() {
    return id;
}

ZeroVector3 CActivateObjective::GetObjectivePos() {
    if (_pCore) {
        if (_pCore->_pActor)
            return _pCore->_pActor->GetFeetPos();
    } else if (_pLocator) {
        return _pLocator->GetPosition();
    }
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

bool CActivateObjective::IsObjectiveActive() {
    if (_pCore && _pCore->_coreState != CCore::CSTATE_ACTIVE)
        return false;
    return _bObjectiveActivated;
}

void CActivateObjective::SetObjectiveActive(bool bActive) {
    if (_bObjectiveActivated == bActive)
        return;
    _bObjectiveActivated = bActive;
    if (_crcStateTrigger != CRC("<None>"))
        CManualTrigger::SetManualTrigger(_crcStateTrigger, bActive, CRC());
}

CRC CActivateObjective::GetObjectiveDescription() {
    return _crcDescription;
}

CRC CActivateObjective::GetObjectiveShortDescription() {
    return _crcShortDescription;
}

CRC CActivateObjective::GetObjectiveGroup() {
    return _crcGroupOwner;
}

bool CActivateObjective::IsObjectiveSecondary() {
    return _bSecondary;
}

bool CActivateObjective::CanSee(CCore *pCore) {
    return GetObjectiveGroup() == CRC("Any") ||
            CGroupManager::Get().GroupDefContainsCore(pCore, GetObjectiveGroup());
}

CScriptAction *CActivateObjective::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
