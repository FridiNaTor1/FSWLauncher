#include "fswth/script/triggers/CGPSTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CGPSTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CGPSTrigger::CreateInstance, "CGPSTrigger");

CTrigger CGPSTrigger::CreateTrigger() {
    return CTrigger(new CGPSTrigger());
}

bool CGPSTrigger::Update(float fDelta) {
    return player_view::Any([](const player_view::View &view) { return view.superstate == HUD_SUPERSTATE_GPS; });
}

CGPSTrigger::CGPSTrigger() : CTriggerExpression(true) {}  // inlined

void CGPSTrigger::Clear() {}

CExpression *CGPSTrigger::CreateInstance(CBitStream *pStream) {
    return new CGPSTrigger();
}

CRC CGPSTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
