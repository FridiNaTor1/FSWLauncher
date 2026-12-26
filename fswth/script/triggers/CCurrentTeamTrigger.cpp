#include "fswth/script/triggers/CCurrentTeamTrigger.h"

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCurrentTeamTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCurrentTeamTrigger::CreateInstance,
        "CCurrentTeamTrigger");

CTrigger CCurrentTeamTrigger::CreateTrigger(CRC teamCRC) {
    return CTrigger(new CCurrentTeamTrigger(teamCRC));
}

CCurrentTeamTrigger::CCurrentTeamTrigger(CRC teamCRC) : CTriggerExpression(true), _Team(teamCRC) {}

void CCurrentTeamTrigger::Clear() {
    _Team = 0;
}

bool CCurrentTeamTrigger::Update(float fDelta) {
    if (_Team.GetCRC())
        return true;
    return player_view::Any([&](const player_view::View &view) {
        const CAITeam *pTeam = view.GetTeam();
        return pTeam && pTeam->_Label == _Team;
    });
}

void CCurrentTeamTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteCRC(_Team); break;
    case LSP_LOAD: _Team = pStream->ReadCRC(); break;
    default: break;
    }
}

CCurrentTeamTrigger::CCurrentTeamTrigger() : CTriggerExpression(true), _Team() {}  // inlined

CExpression *CCurrentTeamTrigger::CreateInstance(CBitStream *pStream) {
    return new CCurrentTeamTrigger();
}

CRC CCurrentTeamTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCurrentTeamTrigger::GetDebugName() const {
    return "CCurrentTeamTrigger";
}

}  // namespace fswth
