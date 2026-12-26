#include "fswth/script/triggers/CBusyTrigger.h"

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

const CRC CBusyTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CBusyTrigger::CreateInstance,
        "CBusyTrigger");

CTrigger CBusyTrigger::CreateTrigger(CCore *pCore, bool bTeam) {
    return CTrigger(new CBusyTrigger(pCore, bTeam));
}

CBusyTrigger::CBusyTrigger(CCore *pCore, bool bTeam) : CTriggerExpression(true), _pCore(pCore), _bTeam(bTeam) {}

void CBusyTrigger::Clear() {
    _pCore = nullptr;
    _bTeam = true;
}

bool CBusyTrigger::Update(float fDelta) {
    CAIActor *pActor = _pCore->_pActor;
    if (!pActor)
        return false;
    if (_bTeam) {
        CAITeam *pTeam = pActor->GetTeam();
        if (pTeam && pTeam->IsBusy())
            return true;
    }
    return pActor->IsBusy();
}

void CBusyTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    default: break;
    }
}

uint32_t CBusyTrigger::HashState() const {
    return CExpression::HashState() ^ _pCore->_cCoreName.GetCRC();
}

CBusyTrigger::CBusyTrigger() : CTriggerExpression(true), _pCore(), _bTeam(true) {}  // inlined

CExpression *CBusyTrigger::CreateInstance(CBitStream *pStream) {
    return new CBusyTrigger();
}

CRC CBusyTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CBusyTrigger::GetDebugName() const {
    return "CBusyTrigger";
}

}  // namespace fswth
