#include "fswth/script/triggers/CCinematicKilledTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCinematicKilledTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CCinematicKilledTrigger::CreateInstance, "CCinematicKilledTrigger");

CTrigger CCinematicKilledTrigger::CreateTrigger(int uniqueID) {
    return CTrigger(new CCinematicKilledTrigger(uniqueID));
}

CCinematicKilledTrigger::CCinematicKilledTrigger(int uniqueID) : CTriggerExpression(true), _uniqueID(uniqueID) {}

void CCinematicKilledTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI16(_uniqueID); break;
    case LSP_LOAD: _uniqueID = pStream->ReadI16(); break;
    default: break;
    }
}

bool CCinematicKilledTrigger::Update(float fDelta) {
    return CCinematicManager::Get().WasCinematicKilled(_uniqueID);
}

CCinematicKilledTrigger::CCinematicKilledTrigger() : CTriggerExpression(true), _uniqueID() {}  // inlined

void CCinematicKilledTrigger::Clear() {}

CExpression *CCinematicKilledTrigger::CreateInstance(CBitStream *pStream) {
    return new CCinematicKilledTrigger();
}

CRC CCinematicKilledTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
