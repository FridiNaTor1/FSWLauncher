#include "fswth/script/behaviors/npcbehaviors/CNPCPickup.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPickupAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CNPCPickup> g_CNPCPickup("[CPickupDescriptor]");
[[maybe_unused]] static CRC crcOnPickup = RegisterScriptAction<CNPCPickup>(&CNPCPickup::OnPickup,
        CRC("CNPCPickup::OnPickup"));
[[maybe_unused]] static CRC crcOnMoveToDrop = RegisterScriptAction<CNPCPickup>(&CNPCPickup::OnMoveToDrop,
        CRC("CNPCPickup::OnMoveToDrop"));
[[maybe_unused]] static CRC crcOnDrop = RegisterScriptAction<CNPCPickup>(&CNPCPickup::OnDrop,
        CRC("CNPCPickup::OnDrop"));
[[maybe_unused]] static CRC crcOnFinished = RegisterScriptAction<CNPCPickup>(&CNPCPickup::OnFinished,
        CRC("CNPCPickup::OnFinished"));

CNPCPickup::CNPCPickup() {
    _cTargetName = CRC();
    _cNewScript = CRC();
    // Unset in the original
    _bPickup = false;
    _bDrop = false;
}

bool CNPCPickup::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CNPCPickup::OnActivate(bool bActivated) {
    CNPCBehavior::OnActivate(bActivated);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    if (_bPickup)
        CreateScriptAction(this, crcOnPickup, !tBusy, 0.0f);
    else if (_bDrop)
        CreateScriptAction(this, crcOnMoveToDrop, !tBusy, 0.0f);
}

bool CNPCPickup::OnPickup() {
    const CEntityScript *pTarget = CEntityScript::FindEntityScriptByID(CHumanScript::FindEntityIDByCRC(_cTargetName));
    if (!pTarget || !_pCore || !_pCore->_pActor)
        return false;
    CCore *pBody = pTarget->_pActor ? pTarget->_pActor->_pCore : nullptr;
    if (!pBody)
        return true;
    CAISoldierPickupActionSetup setup(_pCore->GetAISoldier(), pBody, false);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPickupAction *>(nullptr), &setup);
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(actionH))
        return true;
    _pCore->GetAISoldier()->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CTrigger tAction = CActionTrigger::CreateTrigger(actionH);
    CreateScriptAction(this, _bDrop ? crcOnMoveToDrop : crcOnFinished, CCondition(tAction), 0.0f);
    return false;
}

bool CNPCPickup::OnMoveToDrop() {
    const CLocator *pLocator = CScriptManager::Get().GetLocator(_cLocation);
    if (!pLocator)
        return false;
    _pCore->GetHumanScript()->MoveAndPath(pLocator, -1.0f, MOVE_RUN, IDLE_STD, false);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, crcOnDrop, !tBusy, 0.0f);
    return false;
}

bool CNPCPickup::OnDrop() {
    if (!_pCore || !_pCore->_pActor)
        return false;
    CAISoldierPickupActionSetup setup(_pCore->GetAISoldier(), _pCore->GetSoldier()->_pCarriedBody, true);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPickupAction *>(nullptr), &setup);
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(actionH))
        return true;
    _pCore->GetAISoldier()->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CTrigger tAction = CActionTrigger::CreateTrigger(actionH);
    CreateScriptAction(this, crcOnFinished, CCondition(tAction), 0.0f);
    return false;
}

bool CNPCPickup::OnFinished() {
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cNewScript))
        ChangeBehavior(pScript->_ID);
    return false;
}

void CNPCPickup::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Pickup", sToken))
        _bPickup = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
    else if (!str::CompareNoCase("Drop", sToken))
        _bDrop = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Location", sToken))
        _cLocation = GetCRC(buf);
    else if (!str::CompareNoCase("FinishedScript", sToken))
        _cNewScript = GetCRC(buf);
}

CScriptAction *CNPCPickup::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
