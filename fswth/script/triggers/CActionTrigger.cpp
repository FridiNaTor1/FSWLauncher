#include "fswth/script/triggers/CActionTrigger.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CActionTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CActionTrigger::CreateInstance,
        "CActionTrigger");

CTrigger CActionTrigger::CreateTrigger(CAIActionHandle &actionH) {
    return CTrigger(new CActionTrigger(actionH));
}

CActionTrigger::CActionTrigger(CAIActionHandle &actionH) : CTriggerExpression(true), _ActionH(actionH) {}

void CActionTrigger::Clear() {
    _ActionH._ID = 0;
}

bool CActionTrigger::Update(float fDelta) {
    const CAIAction *pAction = CAIResourceManager::Get().GetActionPtrFromHandle(_ActionH);
    return !pAction || pAction->_bFinished;
}

void CActionTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteI32(_ActionH._ResourceIndex);
        pStream->WriteI32(_ActionH._ID);
    } else if (pass == LSP_LOAD) {
        _ActionH._ResourceIndex = pStream->ReadI32();
        _ActionH._ID = pStream->ReadI32();
    }
}

uint32_t CActionTrigger::HashState() const {
    return CExpression::HashState();
}

CActionTrigger::CActionTrigger() : CTriggerExpression(true), _ActionH() {}  // inlined

CExpression *CActionTrigger::CreateInstance(CBitStream *pStream) {
    return new CActionTrigger();
}

CRC CActionTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CActionTrigger::GetDebugName() const {
    return "CActionTrigger";
}

}  // namespace fswth
