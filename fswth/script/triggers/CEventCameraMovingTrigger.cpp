#include "fswth/script/triggers/CEventCameraMovingTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/runtime/unported.h"

namespace fswth {

const CRC CEventCameraMovingTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CEventCameraMovingTrigger::CreateInstance, "CEventCameraMovingTrigger");

CTrigger CEventCameraMovingTrigger::CreateTrigger() {
    return CTrigger(new CEventCameraMovingTrigger());
}

bool CEventCameraMovingTrigger::Update(float fDelta) {
    return false;
}

CEventCameraMovingTrigger::CEventCameraMovingTrigger() : CTriggerExpression(true) {}  // inlined

void CEventCameraMovingTrigger::Clear() {}

CExpression *CEventCameraMovingTrigger::CreateInstance(CBitStream *pStream) {
    return new CEventCameraMovingTrigger();
}

CRC CEventCameraMovingTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
