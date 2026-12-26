#include "fswth/script/CBehaviorVehicle.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/triggers/CDownTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CRC crcOnDownCallback = RegisterScriptAction<CBehaviorVehicle>(&CBehaviorVehicle::OnDownCallback, CRC("CBehaviorVehicle::OnDownCallback"));

CBehaviorVehicle::CBehaviorVehicle() {
    _bInited = false;
    _pCore = nullptr;
}

void CBehaviorVehicle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bInited);
        CLoadSave::SavePtr(pStream, _pCore);
    } else if (pass == LSP_LOAD) {
        _bInited = pStream->ReadBit();
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
    }
}

void CBehaviorVehicle::SetCore(CCore *pCore) {
    _pCore = pCore;
}

CCore *CBehaviorVehicle::GetCore() {
    return _pCore;
}

void CBehaviorVehicle::Reset() {
    _bActivated = true;
    _bInited = false;
    OnActivate(true);
}

void CBehaviorVehicle::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    if (!_bInited && _pCore->GetVehicleScript()) {
        CVehicleScript *const pScript = _pCore->GetVehicleScript();
        pScript->KillAIActions();
        if (CBehaviorVehicle *const pOld = pScript->GetVehicleBehavior())
            pOld->Kill();
        pScript->SetBehavior(this);
        _bInited = true;
    }
    if (_pCore->GetVehicleScript()) {
        _pCore->GetVehicleScript()->SetActive(bActivated);
        if (bActivated)
            CreateScriptAction(this, crcOnDownCallback, CDownTrigger::CreateTrigger(_pCore), 0.0f);
    }
}

bool CBehaviorVehicle::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return _pCore != nullptr;
}

void CBehaviorVehicle::Kill() {
    KillAllScriptActions(this);
    _pCore->GetVehicleScript()->KillAIActions();
}

bool CBehaviorVehicle::OnDownCallback() {
    return OnDown();
}

bool CBehaviorVehicle::OnDown() {
    Kill();
    return false;
}

void CBehaviorVehicle::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
}

bool CBehaviorVehicle::ChangeBehavior(ScriptID NewScript) {
    if (!NewScript.IsValid())
        return false;
    CScript *const pNew = CScript::FindScript(NewScript);
    if (!pNew)
        return false;
    CVehicleScript *const pScript = _pCore->GetVehicleScript();
    pScript->KillAIActions();
    Kill();
    pScript->SetBehavior(static_cast<CBehaviorVehicle *>(pNew));
    pNew->SetActive(true);
    return true;
}

void CBehaviorVehicle::CopyTriggerData(const ZeroList<CRC> &sourceTriggerList, const ZeroList<char> &sourceBoolList,
        ZeroList<CRC> &destTriggerList, ZeroList<char> &destBoolList) {
    for (auto *node = sourceTriggerList.first; node; node = node->next)
        destTriggerList.Append(node->info);
    for (auto *node = sourceBoolList.first; node; node = node->next)
        destBoolList.Append(node->info);
}

CScriptAction *CBehaviorVehicle::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CBehaviorVehicle::GetDebugName() const {
    return "CBehaviorVehicle";
}

}  // namespace fswth
