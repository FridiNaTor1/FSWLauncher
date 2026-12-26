#include "fswth/script/triggers/CCASEVACFreeTrigger.h"

#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCASEVACFreeTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCASEVACFreeTrigger::CreateInstance,
        "CCASEVACFreeTrigger");

CTrigger CCASEVACFreeTrigger::CreateTrigger(int CASEVACID) {
    return CTrigger(new CCASEVACFreeTrigger(CASEVACID));
}

CCASEVACFreeTrigger::CCASEVACFreeTrigger(int CASEVACID) : CTriggerExpression(true), _CASEVACID(CASEVACID) {}

bool CCASEVACFreeTrigger::Update(float fDelta) {
    CCASEVAC *pCasevac = _CASEVACID >= 0 ? CCASEVACManager::Get().GetCasevac(_CASEVACID) : nullptr;
    if (!pCasevac)
        return true;
    if (pCasevac->_RefCount >= 2)
        return false;
    return !pCasevac->HasMedic() || (!pCasevac->_bMedicActive && pCasevac->_InjuredList.GetCount() < 1);
}

void CCASEVACFreeTrigger::Clear() {
    _CASEVACID = -1;
}

void CCASEVACFreeTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI32(_CASEVACID); break;
    case LSP_LOAD: _CASEVACID = pStream->ReadI32(); break;
    default: break;
    }
}

CCASEVACFreeTrigger::CCASEVACFreeTrigger() : CTriggerExpression(true), _CASEVACID(-1) {}  // inlined

CExpression *CCASEVACFreeTrigger::CreateInstance(CBitStream *pStream) {
    return new CCASEVACFreeTrigger();
}

CRC CCASEVACFreeTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCASEVACFreeTrigger::GetDebugName() const {
    return "CCASEVACFreeTrigger";
}

}  // namespace fswth
