#include "fswth/script/triggers/CVehicleStreamTrigger.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC CVehicleStreamTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CVehicleStreamTrigger::CreateInstance, "CVehicleStreamTrigger");

CTrigger CVehicleStreamTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CVehicleStreamTrigger(pCore));
}

CVehicleStreamTrigger::CVehicleStreamTrigger(CCore *pCore) : CTriggerExpression(true), _pCore(pCore) {}

bool CVehicleStreamTrigger::Update(float fDelta) {
    const CEntityScript *pScript = CEntityScript::FindEntityScriptByID(
            CVehicleScript::FindEntityIDByCRC(_pCore->_cCoreName));
    CVehicle *pVehicle = pScript ? static_cast<CAIVehicle *>(pScript->_pActor)->GetVehicle() : nullptr;
    return pVehicle && pVehicle->IsMoving();
}

void CVehicleStreamTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

CVehicleStreamTrigger::CVehicleStreamTrigger() : CTriggerExpression(true), _pCore() {}  // inlined

void CVehicleStreamTrigger::Clear() {}

CExpression *CVehicleStreamTrigger::CreateInstance(CBitStream *pStream) {
    return new CVehicleStreamTrigger();
}

CRC CVehicleStreamTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CVehicleStreamTrigger::GetDebugName() const {
    return "CVehicleStreamTrigger";
}

}  // namespace fswth
