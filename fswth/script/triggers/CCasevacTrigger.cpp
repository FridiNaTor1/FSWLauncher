#include "fswth/script/triggers/CCasevacTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCasevacTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCasevacTrigger::CreateInstance,
        "CCasevacTrigger");

CTrigger CCasevacTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CCasevacTrigger(pCore));
}

CCasevacTrigger::CCasevacTrigger(CCore *pCore) : CMsgExpression(true), _pCore(pCore), _bHasGuy(), _pGuy() {}

bool CCasevacTrigger::Update(float fDelta) {
    if (_bHasGuy && _pCore == _pGuy)
        return true;
    _pGuy = nullptr;
    _bHasGuy = false;
    return false;
}

void CCasevacTrigger::Clear() {
    _bHasGuy = false;
    _pGuy = nullptr;
}

void CCasevacTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pCore);
        SavePtr(pStream, _pGuy);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(LoadPtr(pStream));
        _pGuy = static_cast<CCore *>(LoadPtr(pStream));
        break;
    case LSP_SAVE: pStream->WriteBit(_bHasGuy); break;
    case LSP_LOAD: _bHasGuy = pStream->ReadBit(); break;
    default: break;
    }
}

void CCasevacTrigger::HandleMessage(MAICASEVAC &msg) {
    _pGuy = msg._pDeadOrInjured;
    _bHasGuy = true;
}

void CCasevacTrigger::ClearMessage(MActionsKilled *msg) {}

CCasevacTrigger::CCasevacTrigger() : CMsgExpression(true), _pCore(), _bHasGuy(), _pGuy() {}  // inlined

CExpression *CCasevacTrigger::CreateInstance(CBitStream *pStream) {
    return new CCasevacTrigger();
}

CRC CCasevacTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCasevacTrigger::GetDebugName() const {
    return "CCasevacTrigger";
}

}  // namespace fswth
