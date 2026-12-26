#include "fswth/script/triggers/CFadingTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CFadingTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CFadingTrigger::CreateInstance,
        "CFadingTrigger");

CTrigger CFadingTrigger::CreateTrigger() {
    return CTrigger(new CFadingTrigger());
}

bool CFadingTrigger::Update(float fDelta) {
    return CCinematicManager::Get()._FadeTime != 0.0f;
}

CFadingTrigger::CFadingTrigger() : CTriggerExpression(true) {}  // inlined

void CFadingTrigger::Clear() {}

CExpression *CFadingTrigger::CreateInstance(CBitStream *pStream) {
    return new CFadingTrigger();
}

CRC CFadingTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
