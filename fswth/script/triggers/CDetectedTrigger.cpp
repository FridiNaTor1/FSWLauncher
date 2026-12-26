#include "fswth/script/triggers/CDetectedTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC CDetectedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CDetectedTrigger::CreateInstance,
        "CDetectedTrigger");

CTrigger CDetectedTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CDetectedTrigger(pCore));
}

CDetectedTrigger::CDetectedTrigger(CCore *pCore) : CTriggerExpression(true), _pCore(pCore) {}

void CDetectedTrigger::Clear() {
    _pCore = nullptr;
}

bool CDetectedTrigger::Update(float fDelta) {
    if (!_pCore->_pActor)
        return false;
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    CAIVehicle *pVehicle = _pCore->GetAIVehicle();
    // Reported once: the next update after it was true takes the mark away
    if (Evaluate()) {
        if (pSoldier)
            pSoldier->_pSoldier->_bDetected = false;
        else if (pVehicle)
            pVehicle->GetVehicle()->_bDetected = false;
        return false;
    }
    if (pSoldier)
        return pSoldier->_pSoldier->_bDetected;
    return pVehicle && pVehicle->GetVehicle()->_bDetected;
}

void CDetectedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

uint32_t CDetectedTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore);
}

CDetectedTrigger::CDetectedTrigger() : CTriggerExpression(true), _pCore() {}  // inlined

CExpression *CDetectedTrigger::CreateInstance(CBitStream *pStream) {
    return new CDetectedTrigger();
}

CRC CDetectedTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CDetectedTrigger::GetDebugName() const {
    return "CDetectedTrigger";
}

}  // namespace fswth
