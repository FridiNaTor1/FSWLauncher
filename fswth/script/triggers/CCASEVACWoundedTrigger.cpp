#include "fswth/script/triggers/CCASEVACWoundedTrigger.h"

#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCASEVACWoundedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CCASEVACWoundedTrigger::CreateInstance, "CCASEVACWoundedTrigger");

CTrigger CCASEVACWoundedTrigger::CreateTrigger(int CASEVACID) {
    return CTrigger(new CCASEVACWoundedTrigger(CASEVACID));
}

CCASEVACWoundedTrigger::CCASEVACWoundedTrigger(int CASEVACID) : CTriggerExpression(true), _CASEVACID(CASEVACID) {}

bool CCASEVACWoundedTrigger::Update(float fDelta) {
    const CCASEVAC *pCasevac = _CASEVACID >= 0 ? CCASEVACManager::Get().GetCasevac(_CASEVACID) : nullptr;
    return pCasevac && pCasevac->_InjuredList.GetFirst() && pCasevac->_InjuredList.GetFirst()->info;
}

void CCASEVACWoundedTrigger::Clear() {
    _CASEVACID = -1;
}

void CCASEVACWoundedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI32(_CASEVACID); break;
    case LSP_LOAD: _CASEVACID = pStream->ReadI32(); break;
    default: break;
    }
}

CCASEVACWoundedTrigger::CCASEVACWoundedTrigger() : CTriggerExpression(true), _CASEVACID(-1) {}  // inlined

CExpression *CCASEVACWoundedTrigger::CreateInstance(CBitStream *pStream) {
    return new CCASEVACWoundedTrigger();
}

CRC CCASEVACWoundedTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCASEVACWoundedTrigger::GetDebugName() const {
    return "CCASEVACWoundedTrigger";
}

}  // namespace fswth
