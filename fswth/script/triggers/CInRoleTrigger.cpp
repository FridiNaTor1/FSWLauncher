#include "fswth/script/triggers/CInRoleTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CInRoleTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CInRoleTrigger::CreateInstance,
        "CInRoleTrigger");

CTrigger CInRoleTrigger::CreateTrigger(CRC cSoldier, CRC cRole) {
    return CTrigger(new CInRoleTrigger(cSoldier, cRole));
}

CInRoleTrigger::CInRoleTrigger(CRC cSoldier, CRC cRole)
    : CTriggerExpression(true), _pSoldier(CSpawnManager::Get().GetCore(cSoldier)), _iRole(), _cRole(cRole) {
    switch (cRole.GetCRC()) {
    case 0x7643b11a: _iRole = CAISoldier::ROLE_RIFLEMAN; break;
    case 0x4f4c5682: _iRole = CAISoldier::ROLE_GRENADIER; break;
    case 0x52f3e3ec: _iRole = CAISoldier::ROLE_AUTORIFLEMAN; break;
    case 0x69e3bc5a: _iRole = CAISoldier::ROLE_TEAMLEADER; break;
    }
}

bool CInRoleTrigger::Update(float fDelta) {
    CAISoldier *pSoldier = _pSoldier ? _pSoldier->GetAISoldier() : nullptr;
    if (!pSoldier || pSoldier->IsOut())
        return false;
    return pSoldier->_Role == _iRole || _pSoldier == CScript::FindWildcard(_cRole);
}

void CInRoleTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE:
        SavePtr(pStream, _pSoldier);
        pStream->WriteI8(_iRole);
        pStream->WriteCRC(_cRole);
        break;
    case LSP_LOAD:
        _pSoldier = static_cast<CCore *>(LoadPtr(pStream));
        _iRole = static_cast<signed char>(pStream->ReadI8());
        _cRole = pStream->ReadCRC();
        break;
    default: break;
    }
}

CInRoleTrigger::CInRoleTrigger() : CTriggerExpression(true), _pSoldier(), _iRole(), _cRole() {}  // inlined

void CInRoleTrigger::Clear() {}

void CInRoleTrigger::Reset() {}

CExpression *CInRoleTrigger::CreateInstance(CBitStream *pStream) {
    return new CInRoleTrigger();
}

CRC CInRoleTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CInRoleTrigger::GetDebugName() const {
    return "CInRoleTrigger";
}

}  // namespace fswth
