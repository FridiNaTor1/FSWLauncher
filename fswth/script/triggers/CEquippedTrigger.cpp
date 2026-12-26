#include "fswth/script/triggers/CEquippedTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CEquippedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CEquippedTrigger::CreateInstance,
        "CEquippedTrigger");

CTrigger CEquippedTrigger::CreateTrigger(CCore *pCore, CRC crcWeapon) {
    return CTrigger(new CEquippedTrigger(pCore, crcWeapon));
}

CEquippedTrigger::CEquippedTrigger(CCore *pCore, CRC crcWeapon)
    : CTriggerExpression(true), _pCore(pCore), _crcWeapon(crcWeapon) {}

void CEquippedTrigger::Clear() {
    _pCore = nullptr;
    _crcWeapon = 0;
}

bool CEquippedTrigger::Update(float fDelta) {
    const CAISoldier *pSoldier = _pCore->GetAISoldier();
    const CWeapon *pWeapon = pSoldier ? pSoldier->_pSoldier->_pCurrentWeapon : nullptr;
    return pWeapon && pWeapon->id == _crcWeapon;
}

void CEquippedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE: pStream->WriteCRC(_crcWeapon); break;
    case LSP_LOAD: _crcWeapon = pStream->ReadCRC(); break;
    default: break;
    }
}

uint32_t CEquippedTrigger::HashState() const {
    return CExpression::HashState() ^ _crcWeapon.GetCRC() ^ HashCore(_pCore);
}

CEquippedTrigger::CEquippedTrigger() : CTriggerExpression(true), _pCore(), _crcWeapon() {}  // inlined

CExpression *CEquippedTrigger::CreateInstance(CBitStream *pStream) {
    return new CEquippedTrigger();
}

CRC CEquippedTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CEquippedTrigger::GetDebugName() const {
    return "CEquippedTrigger";
}

}  // namespace fswth
