#include "fswth/script/triggers/CMovingTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC CMovingTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CMovingTrigger::CreateInstance,
        "CMovingTrigger");

CTrigger CMovingTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CMovingTrigger(pCore));
}

CMovingTrigger::CMovingTrigger(CCore *pCore) : CTriggerExpression(true), _pCore(pCore) {}

void CMovingTrigger::Clear() {
    _pCore = nullptr;
}

bool CMovingTrigger::Update(float fDelta) {
    if (!_pCore)
        return false;
    if (const CAISoldier *pSoldier = _pCore->GetAISoldier())
        return pSoldier->_bMoving;
    CAIVehicle *pVehicle = _pCore->GetAIVehicle();
    return pVehicle && pVehicle->GetVehicle()->IsMoving();
}

void CMovingTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

uint32_t CMovingTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore);
}

CMovingTrigger::CMovingTrigger() : CTriggerExpression(true), _pCore() {}  // inlined

CExpression *CMovingTrigger::CreateInstance(CBitStream *pStream) {
    return new CMovingTrigger();
}

CRC CMovingTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CMovingTrigger::GetDebugName() const {
    return "CMovingTrigger";
}

}  // namespace fswth
