#include "fswth/script/triggers/CSpawningDoneTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC CSpawningDoneTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CSpawningDoneTrigger::CreateInstance,
        "CSpawningDoneTrigger");

CTrigger CSpawningDoneTrigger::CreateTrigger(CRC pObserver) {
    return CTrigger(new CSpawningDoneTrigger(pObserver));
}

CTrigger CSpawningDoneTrigger::CreateTrigger(CCore *pObserver) {
    return CTrigger(new CSpawningDoneTrigger(pObserver));
}

CSpawningDoneTrigger::CSpawningDoneTrigger(CRC crcObserver)
    : CTriggerExpression(true), _pObserver(CSpawnManager::Get().GetCore(crcObserver)) {}

CSpawningDoneTrigger::CSpawningDoneTrigger(CCore *pObserver) : CTriggerExpression(true), _pObserver(pObserver) {}

bool CSpawningDoneTrigger::Update(float fDelta) {
    if (!_pObserver || !_pObserver->GetHumanScript())
        return false;
    CGroupMemberScript *pScript = _pObserver->GetHumanScript()->GetGroupMemberScript();
    return pScript && !pScript->IsSpawning();
}

void CSpawningDoneTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: SavePtr(pStream, _pObserver); break;
    case LSP_LOAD: _pObserver = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

CSpawningDoneTrigger::CSpawningDoneTrigger() : CTriggerExpression(true), _pObserver() {}  // inlined

void CSpawningDoneTrigger::Clear() {}

void CSpawningDoneTrigger::Reset() {}

CCore *CSpawningDoneTrigger::GetCore() const {
    return _pObserver;
}

CExpression *CSpawningDoneTrigger::CreateInstance(CBitStream *pStream) {
    return new CSpawningDoneTrigger();
}

CRC CSpawningDoneTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CSpawningDoneTrigger::GetDebugName() const {
    return "CSpawningDoneTrigger";
}

}  // namespace fswth
