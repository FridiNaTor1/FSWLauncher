#include "fswth/script/triggers/CBordersActiveTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

const CRC CBordersActiveTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CBordersActiveTrigger::CreateInstance, "CBordersActiveTrigger");

CTrigger CBordersActiveTrigger::CreateTrigger() {
    return CTrigger(new CBordersActiveTrigger());
}

bool CBordersActiveTrigger::Update(float fDelta) {
    return CCinematicManager::Get()._Border > 0.0f;
}

CBordersActiveTrigger::CBordersActiveTrigger() : CTriggerExpression(true) {}  // inlined

void CBordersActiveTrigger::Clear() {}

CExpression *CBordersActiveTrigger::CreateInstance(CBitStream *pStream) {
    return new CBordersActiveTrigger();
}

CRC CBordersActiveTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
