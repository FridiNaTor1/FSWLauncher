#include "fswth/script/triggers/CCinematicPausedTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCinematicPausedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CCinematicPausedTrigger::CreateInstance, "CCinematicPausedTrigger");

CTrigger CCinematicPausedTrigger::CreateTrigger(int uniqueID) {
    return CTrigger(new CCinematicPausedTrigger(uniqueID));
}

CCinematicPausedTrigger::CCinematicPausedTrigger(int uniqueID) : CTriggerExpression(true), _uniqueID(uniqueID) {}

void CCinematicPausedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI16(_uniqueID); break;
    case LSP_LOAD: _uniqueID = pStream->ReadI16(); break;
    default: break;
    }
}

bool CCinematicPausedTrigger::Update(float fDelta) {
    return false;
}

CCinematicPausedTrigger::CCinematicPausedTrigger() : CTriggerExpression(true), _uniqueID() {}  // inlined

void CCinematicPausedTrigger::Clear() {}

CExpression *CCinematicPausedTrigger::CreateInstance(CBitStream *pStream) {
    return new CCinematicPausedTrigger();
}

CRC CCinematicPausedTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
