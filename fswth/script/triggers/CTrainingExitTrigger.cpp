#include "fswth/script/triggers/CTrainingExitTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CTrainingExitTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CTrainingExitTrigger::CreateInstance,
        "CTrainingExitTrigger");

CTrigger CTrainingExitTrigger::CreateTrigger() {
    return CTrigger(new CTrainingExitTrigger());
}

bool CTrainingExitTrigger::Update(float fDelta) {
    return CScriptManager::Get()._CatchButton == CScriptManager::BUTTON_MOVEORDER &&
           player_view::Any([](const player_view::View &view) { return view.Has(player_view::MOVE_CURSOR_EXIT); });
}

CTrainingExitTrigger::CTrainingExitTrigger() : CTriggerExpression(true) {}  // inlined

void CTrainingExitTrigger::Clear() {}

CExpression *CTrainingExitTrigger::CreateInstance(CBitStream *pStream) {
    return new CTrainingExitTrigger();
}

CRC CTrainingExitTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
