#include "fswth/script/triggers/CCinematicLoadedTrigger.h"

#include "fswth/cinematics/CCinematic.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCinematicLoadedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CCinematicLoadedTrigger::CreateInstance, "CCinematicLoadedTrigger");

CTrigger CCinematicLoadedTrigger::CreateTrigger(int uniqueID) {
    return CTrigger(new CCinematicLoadedTrigger(uniqueID));
}

CCinematicLoadedTrigger::CCinematicLoadedTrigger(int uniqueID) : CTriggerExpression(true), _uniqueID(uniqueID) {}

void CCinematicLoadedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI16(_uniqueID); break;
    case LSP_LOAD: _uniqueID = pStream->ReadI16(); break;
    default: break;
    }
}

bool CCinematicLoadedTrigger::Update(float fDelta) {
    const CCinematic *pCinematic = CCinematicManager::Get().FindPlayingOrQueuedCinematic(_uniqueID, nullptr);
    return pCinematic && pCinematic->_pCinData->_bDone;
}

CCinematicLoadedTrigger::CCinematicLoadedTrigger() : CTriggerExpression(true), _uniqueID() {}  // inlined

void CCinematicLoadedTrigger::Clear() {}

CExpression *CCinematicLoadedTrigger::CreateInstance(CBitStream *pStream) {
    return new CCinematicLoadedTrigger();
}

CRC CCinematicLoadedTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
