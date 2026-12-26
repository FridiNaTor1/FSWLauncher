#include "fswth/script/triggers/CDeathImminentTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CDeathImminentTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CDeathImminentTrigger::CreateInstance, "CDeathImminentTrigger");

CTrigger CDeathImminentTrigger::CreateTrigger(CCore *pCore, float fTimeLeft) {
    return CTrigger(new CDeathImminentTrigger(pCore, fTimeLeft));
}

CDeathImminentTrigger::CDeathImminentTrigger(CCore *pCore, float fTimeLeft)
    : CTriggerExpression(true), _fTimeLeft(fTimeLeft), _pCore(pCore) {}

bool CDeathImminentTrigger::Update(float fDelta) {
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    if (!pSoldier)
        return false;
    const CAIRulesHelper &rules = pSoldier->_RulesHelper;
    return rules._fAverageShieldDelta < 0.0f && rules._Shield / (rules._fAverageShieldDelta * -1.0f) <= _fTimeLeft;
}

void CDeathImminentTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE: pStream->WriteF32(_fTimeLeft); break;
    case LSP_LOAD: _fTimeLeft = pStream->ReadF32(); break;
    default: break;
    }
}

CDeathImminentTrigger::CDeathImminentTrigger() : CTriggerExpression(true), _fTimeLeft(), _pCore() {}  // inlined

void CDeathImminentTrigger::Clear() {}

void CDeathImminentTrigger::Reset() {}

CExpression *CDeathImminentTrigger::CreateInstance(CBitStream *pStream) {
    return new CDeathImminentTrigger();
}

CRC CDeathImminentTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CDeathImminentTrigger::GetDebugName() const {
    return "CDeathImminentTrigger";
}

}  // namespace fswth
