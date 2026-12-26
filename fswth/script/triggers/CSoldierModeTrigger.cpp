#include "fswth/script/triggers/CSoldierModeTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CSoldierModeTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CSoldierModeTrigger::CreateInstance,
        "CSoldierModeTrigger");

CTrigger CSoldierModeTrigger::CreateTrigger() {
    return CTrigger(new CSoldierModeTrigger());
}

bool CSoldierModeTrigger::Update(float fDelta) {
    return player_view::Any([](const player_view::View &view) { return view.superstate == HUD_SUPERSTATE_SOLDIER; });
}

CSoldierModeTrigger::CSoldierModeTrigger() : CTriggerExpression(true) {}  // inlined

void CSoldierModeTrigger::Clear() {}

CExpression *CSoldierModeTrigger::CreateInstance(CBitStream *pStream) {
    return new CSoldierModeTrigger();
}

CRC CSoldierModeTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
