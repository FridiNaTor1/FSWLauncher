#include "fswth/script/triggers/CIdleTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CIdleTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CIdleTrigger::CreateInstance,
        "CIdleTrigger");

CTrigger CIdleTrigger::CreateTrigger(CCore *pCore, bool bIncludeCustomIdles) {
    return CTrigger(new CIdleTrigger(pCore, bIncludeCustomIdles));
}

CIdleTrigger::CIdleTrigger(CCore *pCore, bool bIncludeCustomIdles)
    : CTriggerExpression(true), _pCore(pCore), _bIncludeCustomIdles(bIncludeCustomIdles) {}

void CIdleTrigger::Clear() {
    _pCore = nullptr;
    _bIncludeCustomIdles = true;
}

bool CIdleTrigger::Update(float fDelta) {
    if (_pCore->_coreState != CCore::CSTATE_ACTIVE)
        return false;
    CHuman *pHuman = nullptr;
    switch (_pCore->_eType) {
    case CCore::CT_CIVILIAN: pHuman = _pCore->GetCivilian(); break;
    case CCore::CT_SOLDIER: pHuman = _pCore->GetSoldier(); break;
    case CCore::CT_VEHICLE: return _pCore->GetVehicle()->IsIdle();
    default: return false;
    }
    if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE)
        return true;
    return _bIncludeCustomIdles && (pHuman->IsCustomIdle() || pHuman->IsCinematicIdle());
}

void CIdleTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE: pStream->WriteBit(_bIncludeCustomIdles); break;
    case LSP_LOAD: _bIncludeCustomIdles = pStream->ReadBit(); break;
    default: break;
    }
}

uint32_t CIdleTrigger::HashState() const {
    return CExpression::HashState() ^ _pCore->_cCoreName.GetCRC();
}

CIdleTrigger::CIdleTrigger() : CTriggerExpression(true), _pCore(), _bIncludeCustomIdles(true) {}  // inlined

CExpression *CIdleTrigger::CreateInstance(CBitStream *pStream) {
    return new CIdleTrigger();
}

CRC CIdleTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CIdleTrigger::GetDebugName() const {
    return "CIdleTrigger";
}

}  // namespace fswth
