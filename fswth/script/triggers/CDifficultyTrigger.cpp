#include "fswth/script/triggers/CDifficultyTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CDifficultyTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CDifficultyTrigger::CreateInstance,
        "CDifficultyTrigger");

CTrigger CDifficultyTrigger::CreateTrigger(bool bEasy, bool bHard, bool bCheat) {
    return CTrigger(new CDifficultyTrigger(bEasy, bHard, bCheat));
}

CDifficultyTrigger::CDifficultyTrigger(bool bTriggerEasy, bool bTriggerHard, bool bTriggerCheat)
    : CTriggerExpression(true), _bMatch() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    const bool easy = difficulty == DIFFICULTY_EASY;
    const bool hard = difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON;
    if ((bTriggerEasy && easy) || (bTriggerHard && hard) || (bTriggerCheat && CScriptManager::Get()._bCheatFlag))
        _bMatch = true;
}

bool CDifficultyTrigger::Update(float fDelta) {
    return _bMatch;
}

void CDifficultyTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteBit(_bMatch);
    else if (pass == LSP_LOAD)
        _bMatch = pStream->ReadBit();
}

CDifficultyTrigger::CDifficultyTrigger() : CTriggerExpression(true), _bMatch() {}  // inlined

void CDifficultyTrigger::Clear() {}

CExpression *CDifficultyTrigger::CreateInstance(CBitStream *pStream) {
    return new CDifficultyTrigger();
}

CRC CDifficultyTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CDifficultyTrigger::GetDebugName() const {
    return "CDifficultyTrigger";
}

}  // namespace fswth
