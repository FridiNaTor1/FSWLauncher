#include "fswth/script/triggers/CCinematicTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCinematicTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCinematicTrigger::CreateInstance,
        "CCinematicTrigger");

CTrigger CCinematicTrigger::CreateTrigger(int uniqueID) {
    return CTrigger(new CCinematicTrigger(uniqueID));
}

CCinematicTrigger::CCinematicTrigger(int uniqueID) : CTriggerExpression(true), _uniqueID(uniqueID) {}

void CCinematicTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI16(_uniqueID); break;
    case LSP_LOAD: _uniqueID = pStream->ReadI16(); break;
    default: break;
    }
}

bool CCinematicTrigger::Update(float fDelta) {
    return !CCinematicManager::Get().FindPlayingOrQueuedCinematic(_uniqueID, nullptr);
}

CCinematicTrigger::CCinematicTrigger() : CTriggerExpression(true), _uniqueID() {}  // inlined

void CCinematicTrigger::Clear() {}

CExpression *CCinematicTrigger::CreateInstance(CBitStream *pStream) {
    return new CCinematicTrigger();
}

CRC CCinematicTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
