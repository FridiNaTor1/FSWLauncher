#include "fswth/script/triggers/COutOfAmmoTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC COutOfAmmoTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(COutOfAmmoTrigger::CreateInstance,
        "COutOfAmmoTrigger");

CTrigger COutOfAmmoTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new COutOfAmmoTrigger(pCore));
}

COutOfAmmoTrigger::COutOfAmmoTrigger(CCore *pCore) : CTriggerExpression(true), _pCore(pCore) {}

void COutOfAmmoTrigger::Clear() {
    _pCore = nullptr;
}

bool COutOfAmmoTrigger::Update(float fDelta) {
    const CAISoldier *pAISoldier = _pCore ? _pCore->GetAISoldier() : nullptr;
    CSoldier *pSoldier = pAISoldier && pAISoldier->_pSoldier ? pAISoldier->_pSoldier->GetSoldier() : nullptr;
    return pSoldier && pSoldier->IsOutOfAmmo();
}

void COutOfAmmoTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

uint32_t COutOfAmmoTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore);
}

COutOfAmmoTrigger::COutOfAmmoTrigger() : CTriggerExpression(true), _pCore() {}  // inlined

CExpression *COutOfAmmoTrigger::CreateInstance(CBitStream *pStream) {
    return new COutOfAmmoTrigger();
}

CRC COutOfAmmoTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *COutOfAmmoTrigger::GetDebugName() const {
    return "COutOfAmmoTrigger";
}

}  // namespace fswth
