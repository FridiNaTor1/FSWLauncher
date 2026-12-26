#include "fswth/script/triggers/CGrenadeCursorTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CGrenadeCursorTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CGrenadeCursorTrigger::CreateInstance, "CGrenadeCursorTrigger");

CTrigger CGrenadeCursorTrigger::CreateTrigger() {
    return CTrigger(new CGrenadeCursorTrigger());
}

bool CGrenadeCursorTrigger::Update(float fDelta) {
    return player_view::Any([](const player_view::View &view) { return view.Has(player_view::GRENADE_CURSOR); });
}

CGrenadeCursorTrigger::CGrenadeCursorTrigger() : CTriggerExpression(true) {}  // inlined

void CGrenadeCursorTrigger::Clear() {}

CExpression *CGrenadeCursorTrigger::CreateInstance(CBitStream *pStream) {
    return new CGrenadeCursorTrigger();
}

CRC CGrenadeCursorTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
