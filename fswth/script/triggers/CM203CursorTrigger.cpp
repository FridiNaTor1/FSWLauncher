#include "fswth/script/triggers/CM203CursorTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CM203CursorTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CM203CursorTrigger::CreateInstance,
        "CM203CursorTrigger");

CTrigger CM203CursorTrigger::CreateTrigger() {
    return CTrigger(new CM203CursorTrigger());
}

bool CM203CursorTrigger::Update(float fDelta) {
    return player_view::Any([](const player_view::View &view) { return view.Has(player_view::TARGET_CURSOR_M203); });
}

CM203CursorTrigger::CM203CursorTrigger() : CTriggerExpression(true) {}  // inlined

void CM203CursorTrigger::Clear() {}

CExpression *CM203CursorTrigger::CreateInstance(CBitStream *pStream) {
    return new CM203CursorTrigger();
}

CRC CM203CursorTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
