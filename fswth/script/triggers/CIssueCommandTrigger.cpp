#include "fswth/script/triggers/CIssueCommandTrigger.h"

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CIssueCommandTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CIssueCommandTrigger::CreateInstance,
        "CIssueCommandTrigger");

CTrigger CIssueCommandTrigger::CreateTrigger(CScriptManager::TUIActionID command, CRC teamCRC, bool attempt) {
    return CTrigger(new CIssueCommandTrigger(command, teamCRC, attempt));
}

CIssueCommandTrigger::CIssueCommandTrigger(CScriptManager::TUIActionID command, CRC teamCRC, bool attempt)
    : CTriggerExpression(true), _Command(command), _Team(teamCRC), _bAttempt(attempt) {
    CScriptManager &scripts = CScriptManager::Get();
    scripts._bLockAbilityEnabled = true;
    scripts._bUILock[0] = false;
}

void CIssueCommandTrigger::Clear() {
    _Command = CScriptManager::BUTTON_NONE;
    _Team = CRC();
    _bAttempt = false;
}

bool CIssueCommandTrigger::Update(float fDelta) {
    const CScriptManager &scripts = CScriptManager::Get();
    if (_bAttempt ? _Command != scripts._CatchButtonAttempt
                  : _Command != scripts._CatchButton && _Command != scripts._CatchAnalog)
        return false;
    return !_Team.GetCRC() || player_view::Any([&](const player_view::View &view) {
        const CAITeam *pTeam = view.GetTeam();
        return pTeam && pTeam->_Label == _Team;
    });
}

void CIssueCommandTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteI8(_Command);
        pStream->WriteCRC(_Team);
        pStream->WriteBit(_bAttempt);
    } else if (pass == LSP_LOAD) {
        _Command = static_cast<CScriptManager::TUIActionID>(pStream->ReadI8());
        _Team = pStream->ReadCRC();
        _bAttempt = pStream->ReadBit();
    }
}

CIssueCommandTrigger::CIssueCommandTrigger() : CTriggerExpression(true), _Command(), _Team(), _bAttempt() {}  // inlined

CExpression *CIssueCommandTrigger::CreateInstance(CBitStream *pStream) {
    return new CIssueCommandTrigger();
}

CRC CIssueCommandTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CIssueCommandTrigger::GetDebugName() const {
    return "CIssueCommandTrigger";
}

}  // namespace fswth
