#include "fswth/script/triggers/CPickUpTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CPickUpTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CPickUpTrigger::CreateInstance,
        "CPickUpTrigger");

CTrigger CPickUpTrigger::CreateTrigger(EntityID kID) {
    return CTrigger(new CPickUpTrigger(kID));
}

CPickUpTrigger::CPickUpTrigger(EntityID kID) : CMsgExpression(true), _kID(kID) {}

void CPickUpTrigger::HandleMessage(MPickedUpMessage &msg) {
    if (CEntityScript::FindEntityIDByActor(msg._pCore->_pActor) == _kID)
        Set(true);
}

void CPickUpTrigger::ClearMessage(MActionsKilled *msg) {}

void CPickUpTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        const CEntityScript *pScript = CEntityScript::FindEntityScriptByID(_kID);
        pStream->WriteCRC(pScript ? pScript->id : CRC());
    } else if (pass == LSP_LOAD) {
        _kID = CHumanScript::FindEntityIDByCRC(pStream->ReadCRC());
    }
}

CPickUpTrigger::CPickUpTrigger() : CMsgExpression(true), _kID() {}  // inlined

void CPickUpTrigger::Clear() {}

CExpression *CPickUpTrigger::CreateInstance(CBitStream *pStream) {
    return new CPickUpTrigger();
}

CRC CPickUpTrigger::GetTypeID() const {
    return _crcTrigger;
}

EntityID CPickUpTrigger::GetEntity() const {
    return _kID;
}

const char *CPickUpTrigger::GetDebugName() const {
    return "CPickUpTrigger";
}

}  // namespace fswth
