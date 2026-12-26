#include "fswth/script/triggers/CCoverTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCoverTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCoverTrigger::CreateInstance,
        "CCoverTrigger");

CTrigger CCoverTrigger::CreateTrigger(CCore *pCore, float fCoverLevel) {
    return CTrigger(new CCoverTrigger(pCore, fCoverLevel));
}

CCoverTrigger::CCoverTrigger(CCore *pCore, float fCoverLevel)
    : CTriggerExpression(true), _pCore(pCore), _fCoverLevel(fCoverLevel) {}

void CCoverTrigger::Clear() {
    _pCore = nullptr;
    _fCoverLevel = 0.0f;
}

void CCoverTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE: pStream->WriteF32(_fCoverLevel); break;
    case LSP_LOAD: _fCoverLevel = pStream->ReadF32(); break;
    default: break;
    }
}

bool CCoverTrigger::Update(float delta) {
    CHumanScript *pScript = _pCore->GetHumanScript();
    CAISoldier *pSoldier = pScript ? pScript->GetSoldierPtr() : nullptr;
    CCoverZone *pZone = pSoldier && pSoldier->_pCellEdge ? pSoldier->_pCellEdge->GetCoverZone() : nullptr;
    return pZone && pZone->GetHealth() * 100.0f < _fCoverLevel;
}

CCoverTrigger::CCoverTrigger() : CTriggerExpression(true), _pCore(), _fCoverLevel() {}  // inlined

CExpression *CCoverTrigger::CreateInstance(CBitStream *pStream) {
    return new CCoverTrigger();
}

CRC CCoverTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCoverTrigger::GetDebugName() const {
    return "CCoverTrigger";
}

}  // namespace fswth
