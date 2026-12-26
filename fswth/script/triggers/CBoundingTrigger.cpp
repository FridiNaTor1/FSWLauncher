#include "fswth/script/triggers/CBoundingTrigger.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CBoundingTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CBoundingTrigger::CreateInstance,
        "CBoundingTrigger");

CTrigger CBoundingTrigger::CreateTrigger(CRC team) {
    return CTrigger(new CBoundingTrigger(team));
}

CBoundingTrigger::CBoundingTrigger(CRC team)
    : CTriggerExpression(true), _Team(team), _hTeam(CAIManager::Get()._teamHandleManager.FindAITeam(team)) {}

void CBoundingTrigger::Clear() {
    _Team = 0;
    _hTeam._hID._iID = 0;
}

bool CBoundingTrigger::Update(float fDelta) {
    return false;
}

void CBoundingTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteCRC(_Team); break;
    case LSP_LOAD: _Team = pStream->ReadCRC(); break;
    default: break;
    }
}

CBoundingTrigger::CBoundingTrigger() : CTriggerExpression(true), _Team(), _hTeam() {}  // inlined

CExpression *CBoundingTrigger::CreateInstance(CBitStream *pStream) {
    return new CBoundingTrigger();
}

CRC CBoundingTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CBoundingTrigger::GetDebugName() const {
    return "CBoundingTrigger";
}

}  // namespace fswth
