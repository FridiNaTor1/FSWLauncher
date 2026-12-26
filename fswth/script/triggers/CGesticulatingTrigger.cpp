#include "fswth/script/triggers/CGesticulatingTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

const CRC CGesticulatingTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CGesticulatingTrigger::CreateInstance, "CGesticulatingTrigger");

CTrigger CGesticulatingTrigger::CreateTrigger(EntityID kID) {
    if (const CEntityScript *pScript = CEntityScript::FindEntityScriptByID(kID)) {
        if (!pScript->_pActor)
            return CTrigger();
        if (CAISoldier *pSoldier = pScript->_pActor->GetSoldierPtr())
            return CTrigger(new CGesticulatingTrigger(pSoldier));
    }
    return CManualTrigger::CreateTrigger(false, true, CRC());
}

CGesticulatingTrigger::CGesticulatingTrigger(CAISoldier *pAISoldier)
    : CTriggerExpression(true), _pAISoldier(pAISoldier) {}

void CGesticulatingTrigger::Clear() {
    _pAISoldier = nullptr;
}

bool CGesticulatingTrigger::Update(float fDelta) {
    const CAIGesticulator &gesticulator = _pAISoldier->_Gesticulator;
    return !gesticulator._pParent->IsDead() && !gesticulator._pParent->IsKOd() &&
           gesticulator._State != CAIGesticulator::STATE_IDLE;
}

void CGesticulatingTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pAISoldier); break;
    case LSP_LINK_LOAD: _pAISoldier = static_cast<CAISoldier *>(LoadPtr(pStream)); break;
    default: break;
    }
}

uint32_t CGesticulatingTrigger::HashState() const {
    return CExpression::HashState() ^ (_pAISoldier ? _pAISoldier->HashState() : 0);
}

CGesticulatingTrigger::CGesticulatingTrigger() : CTriggerExpression(true), _pAISoldier() {}  // inlined

CExpression *CGesticulatingTrigger::CreateInstance(CBitStream *pStream) {
    return new CGesticulatingTrigger();
}

CRC CGesticulatingTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CGesticulatingTrigger::GetDebugName() const {
    return "CGesticulatingTrigger";
}

}  // namespace fswth
