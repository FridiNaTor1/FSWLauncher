#include "fswth/script/triggers/CFlankedTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC CFlankedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CFlankedTrigger::CreateInstance,
        "CFlankedTrigger");

CTrigger CFlankedTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CFlankedTrigger(pCore));
}

CFlankedTrigger::CFlankedTrigger(CCore *pCore)
    : CTriggerExpression(true), _pCore(pCore), _fUpdateCounter(0.4f), _fUpdateInterval(0.4f), _pThreatCore() {}

void CFlankedTrigger::Clear() {
    _fUpdateInterval = 0.4f;
    _fUpdateCounter = 0.4f;
    _pCore = nullptr;
    _pThreatCore = nullptr;
}

bool CFlankedTrigger::Update(float fDelta) {
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    if (!pSoldier)
        return false;
    _fUpdateCounter -= fDelta;
    if (_fUpdateCounter <= 0.0f) {
        _fUpdateCounter = _fUpdateInterval;
        _pThreatCore = pSoldier->GetFlankedBy();
        if (_pThreatCore)
            return true;
    }
    _pThreatCore = nullptr;
    return false;
}

void CFlankedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

uint32_t CFlankedTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore);
}

CFlankedTrigger::CFlankedTrigger()
    : CTriggerExpression(true), _pCore(), _fUpdateCounter(0.4f), _fUpdateInterval(0.4f), _pThreatCore() {}  // inlined

CExpression *CFlankedTrigger::CreateInstance(CBitStream *pStream) {
    return new CFlankedTrigger();
}

CRC CFlankedTrigger::GetTypeID() const {
    return _crcTrigger;
}

CCore *CFlankedTrigger::GetCore() const {
    return _pThreatCore;
}

const char *CFlankedTrigger::GetDebugName() const {
    return "CFlankedTrigger";
}

}  // namespace fswth
