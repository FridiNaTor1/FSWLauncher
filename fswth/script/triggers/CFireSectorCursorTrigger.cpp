#include "fswth/script/triggers/CFireSectorCursorTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CFireSectorCursorTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CFireSectorCursorTrigger::CreateInstance, "CFireSectorCursorTrigger");

CTrigger CFireSectorCursorTrigger::CreateTrigger() {
    return CTrigger(new CFireSectorCursorTrigger());
}

bool CFireSectorCursorTrigger::Update(float fDelta) {
    return player_view::Any([](const player_view::View &view) { return view.Has(player_view::TARGET_CURSOR); });
}

CFireSectorCursorTrigger::CFireSectorCursorTrigger() : CTriggerExpression(true) {}  // inlined

void CFireSectorCursorTrigger::Clear() {}

CExpression *CFireSectorCursorTrigger::CreateInstance(CBitStream *pStream) {
    return new CFireSectorCursorTrigger();
}

CRC CFireSectorCursorTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
