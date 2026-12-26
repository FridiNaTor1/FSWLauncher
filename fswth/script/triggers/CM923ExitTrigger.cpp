#include "fswth/script/triggers/CM923ExitTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CM923ExitTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CM923ExitTrigger::CreateInstance,
        "CM923ExitTrigger");

CTrigger CM923ExitTrigger::CreateTrigger(CHuman *pSoldier) {
    return CTrigger(new CM923ExitTrigger(pSoldier));
}

CM923ExitTrigger::CM923ExitTrigger(CHuman *pSoldier) : CTriggerExpression(true), _pPerson(pSoldier) {}

void CM923ExitTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE)
        SavePtr(pStream, _pPerson);
    else if (pass == LSP_LINK_LOAD)
        _pPerson = static_cast<CHuman *>(LoadPtr(pStream));
}

bool CM923ExitTrigger::Update(float fDelta) {
    return !_pPerson || !_pPerson->IsExitingVehicle();
}

CM923ExitTrigger::CM923ExitTrigger() : CTriggerExpression(true), _pPerson() {}  // inlined

CExpression *CM923ExitTrigger::CreateInstance(CBitStream *pStream) {
    return new CM923ExitTrigger();
}

CRC CM923ExitTrigger::GetTypeID() const {
    return _crcTrigger;
}

void CM923ExitTrigger::Clear() {
    _pPerson = nullptr;
}

}  // namespace fswth
