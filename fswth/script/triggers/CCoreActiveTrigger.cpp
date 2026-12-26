#include "fswth/script/triggers/CCoreActiveTrigger.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCoreActiveTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCoreActiveTrigger::CreateInstance,
        "CCoreActiveTrigger");

CTrigger CCoreActiveTrigger::CreateTrigger(CCore *pCore, bool bAvailableOnly) {
    return CTrigger(new CCoreActiveTrigger(pCore, bAvailableOnly));
}

CCoreActiveTrigger::CCoreActiveTrigger(CCore *pCore, bool bAvailableOnly)
    : CTriggerExpression(true), _pCore(pCore), _bAvailableOnly(bAvailableOnly) {}

bool CCoreActiveTrigger::Update(float fDelta) {
    if (!_pCore || _pCore->_coreState != CCore::CSTATE_ACTIVE)
        return false;
    if (!_bAvailableOnly)
        return true;
    CGroupMemberScript *pScript = _pCore->GetGroupMemberScript();
    return pScript && !pScript->IsSpawning() && _pCore->_pActor && !_pCore->_pActor->IsOut();
}

void CCoreActiveTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE: pStream->WriteBit(_bAvailableOnly); break;
    case LSP_LOAD: _bAvailableOnly = pStream->ReadBit(); break;
    default: break;
    }
}

void CCoreActiveTrigger::Clear() {
    _pCore = nullptr;
}

CCoreActiveTrigger::CCoreActiveTrigger() : CTriggerExpression(true), _pCore(), _bAvailableOnly() {}  // inlined

CExpression *CCoreActiveTrigger::CreateInstance(CBitStream *pStream) {
    return new CCoreActiveTrigger();
}

CRC CCoreActiveTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCoreActiveTrigger::GetDebugName() const {
    return "CCoreActiveTrigger";
}

}  // namespace fswth
