#include "fswth/script/triggers/CMovementCursorActiveTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CMovementCursorActiveTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CMovementCursorActiveTrigger::CreateInstance, "CMovementCursorActiveTrigger");

CTrigger CMovementCursorActiveTrigger::CreateTrigger() {
    return CTrigger(new CMovementCursorActiveTrigger());
}

bool CMovementCursorActiveTrigger::Update(float fDelta) {
    return player_view::Any([](const player_view::View &view) { return view.Has(player_view::MOVE_CURSOR); });
}

CMovementCursorActiveTrigger::CMovementCursorActiveTrigger() : CTriggerExpression(true) {}  // inlined

void CMovementCursorActiveTrigger::Clear() {}

CExpression *CMovementCursorActiveTrigger::CreateInstance(CBitStream *pStream) {
    return new CMovementCursorActiveTrigger();
}

CRC CMovementCursorActiveTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
